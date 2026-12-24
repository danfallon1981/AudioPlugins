#pragma once

// Filter gestures and the source stepping back. GLOW and TIDE move a low-pass and high-pass over the space and
// movement layers. DISTANCE sets how far the source recedes in the top half of MIX, and how dull it gets.

#include "DspCommon.h"
#include "Travel.h"

namespace aetheris
{
    // Level of the source at 100% wet, against DISTANCE effect: full when close, lower as the space opens.
    inline double sourceDb(double e) noexcept
    {
        if (e <= -1.0) return 0.0;
        if (e <= 0.0) return -8.0 * (e + 1.0);
        if (e <= 1.0) return -8.0 - 8.0 * e;
        return -16.0 - 16.0 * (e - 1.0);
    }

    class Gestures
    {
    public:
        static constexpr int controlStep = 32;

        void prepare(double newSampleRate) { sr = newSampleRate; }

        void reset(double glowKnob, double distanceKnob)
        {
            for (int c = 0; c < 2; ++c)
            {
                for (auto* f : { &lowA[c], &lowB[c], &highA[c], &highB[c], &far[c] }) f->reset();
            }
            glow = glowKnob; distance = distanceKnob; swing = 0.0; counter = 0;
            smoothedGlow = glow; smoothedDistance = distance;
            update(true);
        }

        void set(double glowKnob, double distanceKnob, double tideSwing) noexcept
        {
            glow = glowKnob; distance = distanceKnob; swing = tideSwing;
        }

        // wet: space and movement, filtered in place. source: the near path, returned as it sounds from further off.
        void process(float wet[2], const float source[2], float receded[2]) noexcept
        {
            if (counter == 0) update(false);
            counter = (counter + 1) % controlStep;
            level += glide * (levelTarget - level);
            dull += glide * (dullTarget - dull);

            for (int c = 0; c < 2; ++c)
            {
                const float low = lowB[c].process(lowA[c].process(wet[c]));
                const float a = low - highA[c].process(low);
                wet[c] = a - highB[c].process(a);
                receded[c] = level * (source[c] + dull * (far[c].process(source[c]) - source[c]));
            }
        }

    private:
        void update(bool jump) noexcept
        {
            const double k = jump ? 1.0 : 1.0 - std::exp(-controlStep / (0.05 * sr));
            smoothedGlow += k * (glow - smoothedGlow);
            smoothedDistance += k * (distance - smoothedDistance);
            const double g = signedTravel(smoothedGlow), e = signedTravel(smoothedDistance);

            // Ebb and GLOW left close the top, crest and GLOW right open it. The ebb also thins the lows.
            const double top = std::min(18000.0, std::max(1500.0, 11000.0 * std::pow(2.0, 1.3 * swing + g)));
            const double bottom = 30.0 * std::pow(2.0, 3.5 * std::max(0.0, -swing));

            for (int c = 0; c < 2; ++c)
            {
                lowA[c].setCutoff(top, sr); lowB[c].setCutoff(top, sr);
                highA[c].setCutoff(bottom, sr); highB[c].setCutoff(bottom, sr);
                far[c].setCutoff(5000.0, sr);
            }

            levelTarget = static_cast<float>(std::pow(10.0, sourceDb(e) / 20.0));
            dullTarget = static_cast<float>(std::min(1.0, std::max(0.0, e)));
            glide = static_cast<float>(1.0 - std::exp(-1.0 / (0.004 * sr)));
            if (jump) { level = levelTarget; dull = dullTarget; }
        }

        double sr = 48000.0, glow = 0.5, distance = 0.5, swing = 0.0, smoothedGlow = 0.5, smoothedDistance = 0.5;
        int counter = 0;
        OnePole lowA[2], lowB[2], highA[2], highB[2], far[2];
        float level = 1, levelTarget = 1, dull = 0, dullTarget = 0, glide = 0.01f;
    };
}
