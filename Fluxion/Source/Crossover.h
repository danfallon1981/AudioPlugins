#pragma once

// A three-band split with phase-compensated Linkwitz-Riley 4th-order filters, so
// that the three bands add back up to a signal with flat magnitude (an allpass
// version of the input). Used by Heat's Fracture and, later, by Mass.
//
//   low   below the lower corner
//   mid   between the corners
//   high  above the upper corner
//
// The split is nested: the upper corner divides the signal in two, the lower
// corner divides the low part again, and the high part goes through the lower
// corner's low-pass plus high-pass, which together are an allpass, so every
// band sees the same phase. Each LR4 filter is two Butterworth biquads in series.
//
// One instance per channel. This file uses only the C++ standard library.

#include <cmath>

namespace fluxion
{
    class Crossover3
    {
    public:
        void prepare(double sampleRate, double lowerHz, double upperHz) noexcept
        {
            design(lowerHz, sampleRate, lowB, highB);
            design(lowerHz, sampleRate, lowC, highC);
            design(upperHz, sampleRate, lowA, highA);
            reset();
        }

        // Moves the corners without clearing the filters, so they can wander while audio plays.
        void retune(double sampleRate, double lowerHz, double upperHz) noexcept
        {
            design(lowerHz, sampleRate, lowB, highB);
            design(lowerHz, sampleRate, lowC, highC);
            design(upperHz, sampleRate, lowA, highA);
        }

        void reset() noexcept
        {
            for (int i = 0; i < 2; ++i)
            {
                lowA[i].clear(); highA[i].clear();
                lowB[i].clear(); highB[i].clear();
                lowC[i].clear(); highC[i].clear();
            }
        }

        void process(double x, double& low, double& mid, double& high) noexcept
        {
            const double l3 = lowA[1].process(lowA[0].process(x));
            const double h3 = highA[1].process(highA[0].process(x));

            low = lowB[1].process(lowB[0].process(l3));
            mid = highB[1].process(highB[0].process(l3));
            high = lowC[1].process(lowC[0].process(h3)) + highC[1].process(highC[0].process(h3));
        }

    private:
        struct Biquad
        {
            double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
            double z1 = 0, z2 = 0;

            void clear() noexcept { z1 = z2 = 0.0; }

            double process(double x) noexcept
            {
                const double y = b0 * x + z1;
                z1 = b1 * x - a1 * y + z2;
                z2 = b2 * x - a2 * y;
                return y;
            }
        };

        static void design(double hz, double fs, Biquad (&lp)[2], Biquad (&hp)[2]) noexcept
        {
            const double k = std::tan(3.14159265358979323846 * hz / fs);
            const double q = 0.7071067811865476;
            const double norm = 1.0 / (1.0 + k / q + k * k);

            for (int i = 0; i < 2; ++i)
            {
                lp[i].b0 = k * k * norm;
                lp[i].b1 = 2.0 * lp[i].b0;
                lp[i].b2 = lp[i].b0;
                lp[i].a1 = 2.0 * (k * k - 1.0) * norm;
                lp[i].a2 = (1.0 - k / q + k * k) * norm;

                hp[i].b0 = norm;
                hp[i].b1 = -2.0 * norm;
                hp[i].b2 = norm;
                hp[i].a1 = lp[i].a1;
                hp[i].a2 = lp[i].a2;
            }
        }

        Biquad lowA[2], highA[2], lowB[2], highB[2], lowC[2], highC[2];
    };
}
