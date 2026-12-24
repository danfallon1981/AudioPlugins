#pragma once

// The space engine: high-pass and low-pass, pre-delay, early reflections, four diffusers per side and an
// eight line feedback network. DISTANCE shapes all of it. Standard library only.
// Control values update every 32 samples, counted in samples, so every block size gives the same output.

#include "DspCommon.h"
#include "OrganicMod.h"
#include "Travel.h"

namespace aetheris
{
    struct SpaceSettings
    {
        double rt60, preDelayMs, levelDb, size, highPassHz, lowPassHz, early, late, modMs, diffusion;
    };

    inline SpaceSettings spaceSettings(double e) noexcept
    {
        static constexpr double at[5] = { -1.25, -1.0, 0.0, 1.0, 1.25 };
        const auto lin = [e](const double (&v)[5])
        {
            int i = 0;
            while (i < 3 && e > at[i + 1]) ++i;
            const double t = std::min(1.0, std::max(0.0, (e - at[i]) / (at[i + 1] - at[i])));
            return v[i] + t * (v[i + 1] - v[i]);
        };
        const auto geo = [&lin](const double (&v)[5])
        {
            const double logs[5] = { std::log(v[0]), std::log(v[1]), std::log(v[2]), std::log(v[3]), std::log(v[4]) };
            return std::exp(lin(logs));
        };

        return { geo({ 0.25, 0.3, 1.8, 14.0, 25.0 }),
                 lin({ 0, 0, 12, 50, 60 }),
                 lin({ -22, -22, -4, -1, 0 }),
                 lin({ 0.5, 0.55, 1.0, 1.7, 2.0 }),
                 geo({ 2000, 2000, 150, 350, 400 }),
                 geo({ 16000, 16000, 12000, 4500, 3500 }),
                 lin({ 1.0, 1.0, 0.7, 0.5, 0.5 }),
                 lin({ 0.15, 0.2, 1.0, 1.0, 1.0 }),
                 lin({ 0.1, 0.1, 0.35, 0.8, 1.0 }),
                 lin({ 0.5, 0.5, 0.62, 0.7, 0.7 }) };
    }

    // Calibration measured on pink noise, so that the space sits at its target level below the source.
    inline double levelTrimDb(double e) noexcept
    {
        static constexpr double at[7] = { -1.25, -1.0, -0.5, 0.0, 0.5, 1.0, 1.25 };
        static constexpr double db[7] = { 9.0, 8.9, 6.9, 5.8, 7.0, 8.5, 8.8 };
        int i = 0;
        while (i < 5 && e > at[i + 1]) ++i;
        const double t = std::min(1.0, std::max(0.0, (e - at[i]) / (at[i + 1] - at[i])));
        return db[i] + t * (db[i + 1] - db[i]);
    }

    // Schroeder allpass with a whole-sample delay.
    struct Allpass
    {
        std::vector<float> data;
        size_t pos = 0;

        void prepare(int length) { data.assign(static_cast<size_t>(std::max(1, length)), 0.0f); pos = 0; }
        void clear() { std::fill(data.begin(), data.end(), 0.0f); pos = 0; }

        float process(float x, float g) noexcept
        {
            const float d = data[pos];
            const float w = x + g * d;
            data[pos] = w;
            if (++pos == data.size()) pos = 0;
            return d - g * w;
        }
    };

    class Space
    {
    public:
        static constexpr int lines = 8, controlStep = 32, taps = 8;

        void prepare(double newSampleRate)
        {
            sr = newSampleRate;
            static constexpr double diffMs[2][4] = { { 4.7, 3.6, 12.7, 9.3 }, { 5.1, 3.3, 11.9, 9.9 } };

            for (int c = 0; c < 2; ++c)
            {
                pre[c].prepare(static_cast<int>(sr * 0.12) + 8);
                for (int i = 0; i < 4; ++i)
                    diffuser[c][i].prepare(static_cast<int>(diffMs[c][i] * 0.001 * sr));
            }

            for (auto& l : line)
                l.prepare(static_cast<int>(sr * (0.0733 * 2.0 + 0.004)) + 8);
        }

        void reset(std::uint64_t seed, double knob)
        {
            rng.reseed(seed);
            for (int c = 0; c < 2; ++c)
            {
                pre[c].clear();
                for (auto& d : diffuser[c]) d.clear();
                hp[c].reset();
                lp[c].reset();
            }

            for (int i = 0; i < lines; ++i)
            {
                line[i].clear();
                damp[i].reset();
                dc[i].reset();
                dc[i].setCutoff(5.0, sr);
                walk[i].reset();
                walk[i].setCornerHz(0.13 + 0.05 * i, controlStep / sr);
            }

            smoothedKnob = target = knob;
            smoothedGlow = glowTarget;
            smoothedBody = bodyTarget;
            for (auto& b : bass) b.reset();
            counter = 0;
            update(true);
        }

        void setDistance(double knob) noexcept { target = knob; }

        // GLOW sets how long the top lasts, BODY the lows, the early reflections and the diffusion.
        void setColour(double glowKnob, double bodyKnob) noexcept { glowTarget = glowKnob; bodyTarget = bodyKnob; }

        // Tide swing: the send into the space moves 6 dB each way, so a tail trails on through an ebb.
        void setTide(double swing) noexcept { tide = swing; }

        void process(float inL, float inR, float& outL, float& outR) noexcept
        {
            if (counter == 0)
                update(false);
            counter = (counter + 1) % controlStep;

            // Gains glide from one control step to the next.
            level += glide * (levelTarget - level);
            earlyGain += glide * (earlyTarget - earlyGain);
            lateGain += glide * (lateTarget - lateGain);
            preNow += slope(preTarget - preNow);
            send += glide * (sendTarget - send);

            const float in[2] = { inL * send, inR * send };
            float early[2], diffused[2];

            for (int c = 0; c < 2; ++c)
            {
                float x = in[c] - hp[c].process(in[c]);
                x = lp[c].process(x);
                pre[c].write(x);

                static constexpr float tapMs[2][taps] = { { 3.1f, 5.3f, 7.9f, 10.7f, 13.9f, 17.3f, 21.1f, 24.7f },
                                                          { 3.7f, 6.1f, 8.3f, 11.9f, 14.3f, 18.7f, 21.9f, 25.0f } };
                float sum = 0.0f, gain = 0.5f;
                for (int t = 0; t < taps; ++t)
                {
                    const double d = preNow + tapMs[c][t] * 0.001 * sr * sizeNow + 2.0;
                    sum += (t < 4 ? 1.0f : tapUpper) * (t % 3 == 1 ? -gain : gain) * pre[c].read(static_cast<float>(d));
                    gain *= 0.82f;
                }

                // BODY: taps 5 to 8 drop out to the left, eight more come in to the right.
                static constexpr float moreMs[2][taps] = { { 4.2f, 6.6f, 9.1f, 12.4f, 15.6f, 19.2f, 22.6f, 23.9f },
                                                           { 4.7f, 7.2f, 9.8f, 13.1f, 16.4f, 19.9f, 23.1f, 24.4f } };
                if (tapMore > 0.0f)
                {
                    float g = 0.35f;
                    for (int t = 0; t < taps; ++t)
                    {
                        const double d = preNow + moreMs[c][t] * 0.001 * sr * sizeNow + 2.0;
                        sum += tapMore * (t % 3 == 2 ? -g : g) * pre[c].read(static_cast<float>(d));
                        g *= 0.85f;
                    }
                }
                early[c] = sum * tapNorm;

                float y = pre[c].read(static_cast<float>(preNow + 2.0));
                for (int i = 0; i < 4; ++i)
                    y = diffuser[c][i].process(y, diffusion);
                diffused[c] = y;
            }

            float v[lines], total = 0.0f;

            for (int i = 0; i < lines; ++i)
            {
                delayNow[i] += slope(delayTarget[i] - delayNow[i]);
                const float read = line[i].read(static_cast<float>(delayNow[i]));
                const float low = damp[i].process(read);

                // Separate gains below and above 3.5 kHz: the top decays twice as fast.
                const float y = dc[i].process(gainLow[i] * low + gainHigh[i] * (read - low));
                v[i] = y + bassExtra[i] * bass[i].process(y);
                total += v[i];
            }

            float wetL = 0.0f, wetR = 0.0f;

            for (int i = 0; i < lines; ++i)
            {
                // Lossless (Householder) mixing, then the new input. Left feeds even lines, right odd.
                const float mixed = v[i] - total * (2.0f / lines);
                line[i].write(softClip(mixed + 0.5f * diffused[i & 1]));

                if (i & 1) wetR += (i & 2) ? -v[i] : v[i];
                else       wetL += (i & 2) ? -v[i] : v[i];
            }

            outL = level * (earlyGain * early[0] + lateGain * norm * wetL);
            outR = level * (earlyGain * early[1] + lateGain * norm * wetR);
        }

        double currentRt60() const noexcept { return settings.rt60; }

    private:
        // Delay times move at no more than 0.04 samples per sample, so size changes slide and never click.
        static double slope(double difference) noexcept
        {
            return std::min(0.04, std::max(-0.04, difference * 0.001));
        }

        void update(bool jump) noexcept
        {
            const double a = jump ? 1.0 : 1.0 - std::exp(-controlStep / (0.05 * sr));
            smoothedKnob += a * (target - smoothedKnob);
            if (jump) smoothedKnob = target;

            settings = spaceSettings(signedTravel(smoothedKnob));

            smoothedGlow += a * (glowTarget - smoothedGlow);
            smoothedBody += a * (bodyTarget - smoothedBody);
            if (jump) { smoothedGlow = glowTarget; smoothedBody = bodyTarget; }
            const double g = signedTravel(smoothedGlow), b = signedTravel(smoothedBody);
            const double topRatio = 0.5 + g * (g < 0 ? 0.25 : 0.35);      // 0.25, 0.5, 0.85
            const double lowRatio = std::max(0.2, 1.0 + b * (b < 0 ? 0.7 : 1.0));   // 0.3, 1.0, 2.0
            tapUpper = static_cast<float>(1.0 + std::max(-1.0, std::min(0.0, b)));
            tapMore = static_cast<float>(std::min(1.0, std::max(0.0, b)));

            // Keeps the early reflections' energy where it was at 12 o'clock.
            double whole = 0.0, on = 0.0, first = 0.25, extra = 0.1225;
            for (int t = 0; t < taps; ++t)
            {
                whole += first;
                on += first * (t < 4 ? 1.0 : double(tapUpper) * tapUpper) + extra * tapMore * tapMore;
                first *= 0.82 * 0.82;
                extra *= 0.85 * 0.85;
            }
            tapNorm = static_cast<float>(std::sqrt(whole / on));
            static constexpr double lineMs[lines] = { 29.7, 37.1, 41.1, 43.7, 53.0, 59.9, 66.7, 73.3 };
            double meanGain = 0.0;

            for (int i = 0; i < lines; ++i)
            {
                const double base = lineMs[i] * 0.001 * settings.size;
                const double move = softBound(0.5 * walk[i].step(rng), 1.0) * settings.modMs * 0.001;
                delayTarget[i] = (base + move) * sr;
                gainLow[i] = static_cast<float>(std::pow(10.0, -3.0 * base / settings.rt60));
                gainHigh[i] = static_cast<float>(std::pow(10.0, -3.0 * base / (settings.rt60 * topRatio)));
                meanGain += gainLow[i] / lines;
                bassExtra[i] = static_cast<float>(std::pow(10.0, -3.0 * base / (settings.rt60 * lowRatio))
                                                  / std::pow(10.0, -3.0 * base / settings.rt60) - 1.0);
                bass[i].setCutoff(450.0, sr);
                damp[i].setCutoff(3500.0, sr);
            }

            // Keeps the tail's steady level about the same whatever the decay time.
            norm = static_cast<float>(0.5 * std::sqrt(std::max(1.0e-4, 1.0 - meanGain * meanGain)));

            for (int c = 0; c < 2; ++c)
            {
                hp[c].setCutoff(settings.highPassHz, sr);
                lp[c].setCutoff(settings.lowPassHz, sr);
            }

            levelTarget = static_cast<float>(std::pow(10.0, (settings.levelDb + levelTrimDb(signedTravel(smoothedKnob)) + 4.0 * b) / 20.0));
            earlyTarget = static_cast<float>(settings.early);
            lateTarget = static_cast<float>(settings.late);
            preTarget = settings.preDelayMs * 0.001 * sr;
            diffusion = static_cast<float>(std::max(0.2, std::min(0.78, settings.diffusion + 0.1 * tide + b * (b < 0 ? 0.25 : 0.15))));
            sendTarget = static_cast<float>(std::pow(10.0, 6.0 * tide / 20.0));
            sizeNow += (jump ? 1.0 : 0.02) * (settings.size - sizeNow);
            glide = static_cast<float>(1.0 - std::exp(-1.0 / (0.005 * sr)));

            if (jump)
            {
                for (int i = 0; i < lines; ++i) delayNow[i] = delayTarget[i];
                level = levelTarget; earlyGain = earlyTarget; lateGain = lateTarget; preNow = preTarget; send = sendTarget;
            }
        }

        double sr = 48000.0, target = 0.5, smoothedKnob = 0.5, preNow = 0.0, preTarget = 0.0, sizeNow = 1.0;
        int counter = 0;
        SpaceSettings settings {};
        Rng rng;
        DelayLine pre[2], line[lines];
        Allpass diffuser[2][4];
        OnePole hp[2], lp[2], damp[lines];
        DcBlocker dc[lines];
        SmoothWalk walk[lines];
        double delayNow[lines] {}, delayTarget[lines] {};
        float gainLow[lines] {}, gainHigh[lines] {};
        float level = 0, levelTarget = 0, earlyGain = 0, earlyTarget = 0, lateGain = 0, lateTarget = 0;
        float norm = 0, diffusion = 0.6f, glide = 0.01f, send = 1, sendTarget = 1;
        double tide = 0.0, glowTarget = 0.5, bodyTarget = 0.5, smoothedGlow = 0.5, smoothedBody = 0.5;
        OnePole bass[lines];
        float bassExtra[lines] {}, tapUpper = 1, tapMore = 0, tapNorm = 1;
    };
}
