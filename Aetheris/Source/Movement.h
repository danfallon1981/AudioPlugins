#pragma once

// FLOW: chorus and phaser beside the source. Returns only the movement layer, so the source stays untouched.
// Standard library only. Random walks step every 32 samples, counted in samples, so block size never matters.

#include "DspCommon.h"
#include "OrganicMod.h"
#include "Travel.h"
#include "Phase.h"

namespace aetheris
{
    struct FlowSettings { double chorusDb, depthMs, extraVoices, phaser, octaves, feedback, speed; };

    inline FlowSettings flowSettings(double e) noexcept
    {
        static constexpr double at[5] = { -1.25, -1.0, 0.0, 1.0, 1.25 };
        const auto lin = [e](const double (&v)[5])
        {
            int i = 0;
            while (i < 3 && e > at[i + 1]) ++i;
            const double t = std::min(1.0, std::max(0.0, (e - at[i]) / (at[i + 1] - at[i])));
            return v[i] + t * (v[i + 1] - v[i]);
        };

        return { lin({ -19, -18, -9, -5.5, -4.5 }),          // chorus level against the source
                 lin({ 0.25, 0.3, 1.2, 3.0, 3.4 }),      // chorus depth, each way
                 lin({ 0, 0, 1, 1, 1 }),                 // voices 3 and 4
                 lin({ 0, 0, 0.18, 0.60, 0.66 }),         // phaser level (-15 dB at centre, -3 dB at 5 o'clock)
                 lin({ 0.5, 0.5, 1.0, 2.3, 2.3 }),       // phaser sweep, octaves each way from 900 Hz
                 lin({ 0.0, 0.0, 0.1, 0.25, 0.3 }),      // phaser feedback
                 lin({ 0.7, 0.7, 1.0, 1.6, 1.8 }) };     // walk speed
    }

    class Movement
    {
    public:
        static constexpr int voices = 4, stages = 6, controlStep = 32;
        // Delay change per sample. 0.0143 keeps every voice within 25 cents.
        static constexpr double maxSlope = 0.0143;
        static constexpr double flangerStart = 0.5 + 0.5 * 90.0 / 144.0;   // 3 o'clock

        void prepare(double newSampleRate)
        {
            sr = newSampleRate;
            for (auto& d : delay)
                d.prepare(static_cast<int>(sr * 0.032) + 8);
            for (auto& d : flange)
                d.prepare(static_cast<int>(sr * 0.008) + 8);
        }

        void reset(std::uint64_t seed, double knob)
        {
            rng.reseed(seed ^ 0x5F10A3C7u);
            for (auto& d : delay) d.clear();
            for (int c = 0; c < 2; ++c)
            {
                for (auto& z : state[c]) z = 0.0f;
                last[c] = 0.0f;
                flange[c].clear();
                flangeWalk[c].reset();
                sweep[c].reset();
                for (int v = 0; v < voices; ++v) walk[c][v].reset();
            }
            smoothedKnob = target = knob;
            relation.reset(seed, relationTarget);
            counter = 0;
            largestSlope = 0.0;
            update(true);
        }

        void setFlow(double knob) noexcept { target = knob; }
        void setPhase(double dial) noexcept { relationTarget = dial; }

        // Tide swing: chorus depth moves 50% and the whole layer 4 dB each way at full depth.
        void setTide(double swing) noexcept { tide = swing; }

        void process(float inL, float inR, float& outL, float& outR) noexcept
        {
            if (counter == 0)
                update(false);
            counter = (counter + 1) % controlStep;

            const float in[2] = { inL, inR };
            float out[2];

            for (int v = 0; v < voices; ++v)
                gain[v] += glide * (gainTarget[v] - gain[v]);
            amount += glide * (amountTarget - amount);
            feedback += glide * (feedbackTarget - feedback);
            flangeAmount += glide * (flangeAmountTarget - flangeAmount);
            flangeFeedback += glide * (flangeFeedbackTarget - flangeFeedback);

            for (int c = 0; c < 2; ++c)
            {
                float chorus = 0.0f;
                for (int v = 0; v < voices; ++v)
                {
                    const double move = std::min(maxSlope, std::max(-maxSlope, (delayTarget[c][v] - delayNow[c][v]) * 0.002));
                    delayNow[c][v] += move;
                    largestSlope = std::max(largestSlope, std::abs(move));
                    chorus += gain[v] * delay[c].read(static_cast<float>(delayNow[c][v]));
                }
                delay[c].write(in[c]);

                coefficient[c] += glide * (coefficientTarget[c] - coefficient[c]);
                const float a = coefficient[c];
                float y = in[c] + feedback * last[c];
                for (int s = 0; s < stages; ++s)
                {
                    const float x = y;
                    y = a * x + state[c][s];
                    state[c][s] = x - a * y;
                }
                last[c] = y;

                // The square root keeps the phaser's average level the same as feedback changes.
                out[c] = chorus + amount * std::sqrt(1.0f - feedback * feedback) * y;

                // Flanger: a short swept delay with feedback, only in FLOW's upper range.
                flangeNow[c] += std::min(maxSlope, std::max(-maxSlope, (flangeTarget[c] - flangeNow[c]) * 0.002));
                const float back = flangeAmount > 1.0e-4f || flangeAmountTarget > 0.0f
                                       ? flange[c].read(static_cast<float>(flangeNow[c])) : 0.0f;
                flange[c].write(softClip(in[c] + flangeFeedback * back));
                out[c] += flangeAmount * back;
            }

            outL = out[0];
            outR = out[1];
        }

        double slopeSeen() const noexcept { return largestSlope; }

    private:
        void update(bool jump) noexcept
        {
            smoothedKnob += (jump ? 1.0 : 1.0 - std::exp(-controlStep / (0.05 * sr))) * (target - smoothedKnob);
            const auto s = flowSettings(signedTravel(smoothedKnob));
            static constexpr double baseMs[voices] = { 9.0, 13.0, 17.0, 23.0 };
            static constexpr double corner[voices] = { 0.15, 0.23, 0.31, 0.43 };
            relation.set(relationTarget);
            if (! jump) relation.step(controlStep / sr, s.speed);

            const double rise = std::pow(10.0, 4.0 * tide / 20.0);
            const double level = std::pow(10.0, s.chorusDb / 20.0) * rise;
            const double depthMs = s.depthMs * (1.0 + 0.5 * tide);
            const double together = std::sqrt(2.0 + 2.0 * s.extraVoices * s.extraVoices);

            for (int v = 0; v < voices; ++v)
                gainTarget[v] = static_cast<float>(level * (v < 2 ? 1.0 : s.extraVoices) / together);

            for (int c = 0; c < 2; ++c)
            {
                for (int v = 0; v < voices; ++v)
                {
                    walk[c][v].setCornerHz(corner[v] * s.speed * relation.hurry() * (c == 0 ? 1.0 : 1.13), controlStep / sr);
                    const double offset = relation.mix(v + c, std::tanh(walk[c][v].step(rng)));
                    delayTarget[c][v] = (baseMs[v] + (c == 0 ? 0.0 : 0.7) + depthMs * offset) * 0.001 * sr;
                }

                sweep[c].setCornerHz((c == 0 ? 0.11 : 0.137) * s.speed * relation.hurry(), controlStep / sr);
                const double octave = s.octaves * relation.mix(c, std::tanh(sweep[c].step(rng)));
                const double hz = std::min(4000.0, std::max(200.0, 900.0 * std::pow(2.0, octave)));
                const double t = std::tan(3.14159265358979323846 * hz / sr);
                coefficientTarget[c] = static_cast<float>((t - 1.0) / (t + 1.0));
            }

            amountTarget = static_cast<float>(s.phaser * rise);

            // In from 3 o'clock on the dial, full by the end.
            const double up = std::min(1.0, std::max(0.0, (smoothedKnob - flangerStart) / (1.0 - flangerStart)));
            flangeAmountTarget = static_cast<float>(0.48 * std::sqrt(up * up * (3.0 - 2.0 * up)) * rise);
            flangeFeedbackTarget = static_cast<float>(0.50 + 0.18 * up);
            for (int c = 0; c < 2; ++c)
            {
                flangeWalk[c].setCornerHz((c == 0 ? 0.09 : 0.117) * s.speed * relation.hurry(), controlStep / sr);
                flangeTarget[c] = (0.3 + 2.85 * (1.0 + relation.mix(c + 2, std::tanh(flangeWalk[c].step(rng))))) * 0.001 * sr;
            }
            feedbackTarget = static_cast<float>(s.feedback);
            glide = static_cast<float>(1.0 - std::exp(-1.0 / (0.004 * sr)));

            if (jump)
            {
                for (int c = 0; c < 2; ++c)
                {
                    coefficient[c] = coefficientTarget[c];
                    for (int v = 0; v < voices; ++v) delayNow[c][v] = delayTarget[c][v];
                    flangeNow[c] = flangeTarget[c];
                }
                for (int v = 0; v < voices; ++v) gain[v] = gainTarget[v];
                amount = amountTarget;
                feedback = feedbackTarget;
                flangeAmount = flangeAmountTarget;
                flangeFeedback = flangeFeedbackTarget;
            }
        }

        double tide = 0.0, relationTarget = 0.25;
        Relation relation;
        DelayLine flange[2];
        SmoothWalk flangeWalk[2];
        double flangeNow[2] {}, flangeTarget[2] {};
        float flangeAmount = 0, flangeAmountTarget = 0, flangeFeedback = 0, flangeFeedbackTarget = 0;
        double sr = 48000.0, target = 0.5, smoothedKnob = 0.5, largestSlope = 0.0;
        int counter = 0;
        Rng rng;
        DelayLine delay[2];
        SmoothWalk walk[2][voices], sweep[2];
        double delayNow[2][voices] {}, delayTarget[2][voices] {};
        float gain[voices] {}, gainTarget[voices] {};
        float state[2][stages] {}, last[2] {}, coefficient[2] {}, coefficientTarget[2] {};
        float amount = 0, amountTarget = 0, feedback = 0, feedbackTarget = 0, glide = 0.01f;
    };
}
