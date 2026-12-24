#pragma once

// GLOW and EDGE on the near path, plus GLOW's two sends into the space: a gentle exciter and a subtle
// octave-up shimmer. At 12 o'clock the near path is untouched and both sends are exactly zero.

#include "DspCommon.h"
#include "Oversampler.h"
#include "Travel.h"

namespace aetheris
{
    // 3 o'clock on the dial, as a knob position. Shimmer is off at and below it.
    constexpr double shimmerStart = 0.5 + 0.5 * 90.0 / 144.0;

    // Silent up to 3 o'clock, about -14 dB at 4 o'clock and -11 dB at the end.
    inline double shimmerGain(double knob) noexcept
    {
        const double x = std::min(1.0, std::max(0.0, (knob - shimmerStart) / (1.0 - shimmerStart)));
        return std::pow(10.0, -11.0 / 20.0) * std::sqrt(x * x * (3.0 - 2.0 * x));
    }

    class Tone
    {
    public:
        void prepare(double newSampleRate)
        {
            sr = newSampleRate;
            window = 0.06 * sr;
            for (auto& s : shift) s.prepare(static_cast<int>(window) + 16);
            const auto coef = [this](double seconds) { return static_cast<float>(1.0 - std::exp(-1.0 / (seconds * sr))); };
            fastUp = coef(0.001); fastDown = coef(0.03); slowUp = coef(0.03); slowDown = coef(0.2);
            bandCoef = coef(0.01); glide = coef(0.02);
        }

        void reset(double glowKnob, double edgeKnob, double bodyKnob = 0.5)
        {
            for (int c = 0; c < 2; ++c)
            {
                shift[c].clear();
                over[c].reset();
                for (auto* f : { &air[c], &ex1[c], &ex2[c], &pre1[c], &pre2[c], &high[c], &low[c], &round[c], &presence[c], &weight250[c] }) f->reset();
                round[c].setCutoff(3500, sr); presence[c].setCutoff(3000, sr); weight250[c].setCutoff(250, sr);
                air[c].setCutoff(5000, sr); ex1[c].setCutoff(3000, sr); ex2[c].setCutoff(3000, sr);
                pre1[c].setCutoff(10000, sr); pre2[c].setCutoff(10000, sr);
                high[c].setCutoff(2500, sr); low[c].setCutoff(7000, sr);
                dc[c].reset(); dc[c].setCutoff(20, sr);
            }
            fast = slow = bandPower = fullPower = 0.0f;
            phase = 0.0;
            lastGlow = -1.0;
            setKnobs(glowKnob, edgeKnob, bodyKnob);
            roundNow = roundTarget; liftNow = liftTarget; weightNow = weightTarget;
            airNow = airTarget; exciteNow = exciteTarget; shimmerNow = shimmerTarget; edgeNow = edgeTarget;
        }

        void setKnobs(double glowKnob, double edgeKnob, double bodyKnob = 0.5) noexcept
        {
            if (glowKnob == lastGlow && edgeKnob == lastEdge && bodyKnob == lastBody) return;
            lastBody = bodyKnob;
            const double b = signedTravel(bodyKnob), x = signedTravel(edgeKnob);
            roundTarget = static_cast<float>(std::min(1.0, std::max(0.0, -x)));
            liftTarget = static_cast<float>(std::pow(10.0, 5.0 * std::max(0.0, x) / 20.0) - 1.0);
            weightTarget = static_cast<float>(std::pow(10.0, (b < 0 ? 5.0 * b : 3.0 * b) / 20.0) - 1.0);
            lastGlow = glowKnob; lastEdge = edgeKnob;
            const double g = signedTravel(glowKnob);
            airTarget = static_cast<float>(std::pow(10.0, (g < 0 ? 3.0 * g : 2.0 * g) / 20.0) - 1.0);
            exciteTarget = static_cast<float>(std::max(0.0, g));
            shimmerTarget = static_cast<float>(shimmerGain(glowKnob));
            edgeTarget = static_cast<float>(signedTravel(edgeKnob));
        }

        // near: the source after EDGE and the air shelf. body: the source after EDGE only (feeds movement and
        // space). send: what GLOW adds into the space.
        void process(const float in[2], float near[2], float body[2], float send[2]) noexcept
        {
            airNow += glide * (airTarget - airNow);
            exciteNow += glide * (exciteTarget - exciteNow);
            shimmerNow += glide * (shimmerTarget - shimmerNow);
            edgeNow += glide * (edgeTarget - edgeNow);
            roundNow += glide * (roundTarget - roundNow);
            liftNow += glide * (liftTarget - liftNow);
            weightNow += glide * (weightTarget - weightNow);

            // One detector for both sides, so the stereo image holds still.
            const float peak = std::max(std::abs(in[0]), std::abs(in[1]));
            fast += (peak > fast ? fastUp : fastDown) * (peak - fast);
            slow += (peak > slow ? slowUp : slowDown) * (peak - slow);
            float edgeGain = 1.0f;
            if (std::abs(edgeNow) > 1.0e-4f)
            {
                const float attack = std::min(1.0f, std::max(0.0f, 20.0f * std::log10((fast + 1.0e-6f) / (slow + 1.0e-6f)) / 6.0f));
                edgeGain = std::pow(10.0f, attack * edgeNow * (edgeNow < 0 ? 12.0f : 7.0f) / 20.0f);
            }

            float edged[2], band[2], bp = 0.0f, fp = 0.0f;
            for (int c = 0; c < 2; ++c)
            {
                edged[c] = in[c] * edgeGain;

                // EDGE also rounds the top off to the left and brings it forward to the right.
                edged[c] += roundNow * (round[c].process(edged[c]) - edged[c]);
                edged[c] += liftNow * (edged[c] - presence[c].process(edged[c]));
                band[c] = low[c].process(edged[c] - high[c].process(edged[c]));
                bp += band[c] * band[c];
                fp += edged[c] * edged[c];
            }

            // With EDGE to the right, 2.5 to 7 kHz is pulled down when it dominates, to guard against harshness.
            bandPower += bandCoef * (bp - bandPower);
            fullPower += bandCoef * (fp - fullPower);
            float cut = 0.0f;
            if (edgeNow > 1.0e-4f)
            {
                const float excess = 10.0f * std::log10((bandPower + 1.0e-12f) / (fullPower + 1.0e-12f)) + 6.0f;
                const float cutDb = std::min(6.0f, std::max(0.0f, excess)) * std::min(1.0f, edgeNow);
                cut = 1.0f - std::pow(10.0f, -cutDb / 20.0f);
            }

            const bool shimmering = shimmerNow > 1.0e-5f || shimmerTarget > 0.0f;
            const bool exciting = exciteNow > 1.0e-5f || exciteTarget > 0.0f;
            const double weight = shimmering ? std::sin(3.14159265358979323846 * phase) : 0.0;
            const double other = phase < 0.5 ? phase + 0.5 : phase - 0.5;

            for (int c = 0; c < 2; ++c)
            {
                body[c] = edged[c] - band[c] * cut;
                near[c] = body[c] + airNow * (body[c] - air[c].process(body[c]));
                near[c] += weightNow * weight250[c].process(near[c]);      // BODY: leaner or fuller

                float excited = 0.0f, up = 0.0f;
                if (exciting)
                {
                    float top = body[c] - ex1[c].process(body[c]);
                    top -= ex2[c].process(top);
                    double x, y;
                    over[c].up(top, x, y);
                    const auto shape = [](double v) { return std::tanh(3.0 * v) / 3.0 + 0.35 * v * v; };
                    excited = dc[c].process(static_cast<float>(over[c].down(shape(x), shape(y))));
                }

                // Octave up: two read heads half a window apart, closing on the write point, cross-faded.
                shift[c].write(pre2[c].process(pre1[c].process(body[c])));
                if (shimmering)
                    up = static_cast<float>(weight * weight) * shift[c].read(static_cast<float>((1.0 - phase) * window + 2.0))
                       + static_cast<float>(1.0 - weight * weight) * shift[c].read(static_cast<float>((1.0 - other) * window + 2.0));

                send[c] = (exciting ? exciteNow * excited : 0.0f) + (shimmering ? shimmerNow * up : 0.0f);
            }

            phase += 1.0 / window;
            if (phase >= 1.0) phase -= 1.0;
        }

    private:
        double sr = 48000.0, window = 2880.0, phase = 0.0, lastGlow = -1.0, lastEdge = -1.0, lastBody = 0.5;
        OnePole round[2], presence[2], weight250[2];
        float roundNow = 0, roundTarget = 0, liftNow = 0, liftTarget = 0, weightNow = 0, weightTarget = 0;
        DelayLine shift[2];
        HalfBand over[2];
        OnePole air[2], ex1[2], ex2[2], pre1[2], pre2[2], high[2], low[2];
        DcBlocker dc[2];
        float fast = 0, slow = 0, bandPower = 0, fullPower = 0;
        float fastUp = 0, fastDown = 0, slowUp = 0, slowDown = 0, bandCoef = 0, glide = 0;
        float airNow = 0, airTarget = 0, exciteNow = 0, exciteTarget = 0, shimmerNow = 0, shimmerTarget = 0, edgeNow = 0, edgeTarget = 0;
    };
}
