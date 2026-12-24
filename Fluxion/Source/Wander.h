#pragma once

// WANDER: slow, bounded, organic movement inside the feedback paths. The dry signal is never touched.
//
//   left of 12 o'clock:   timbre. The loop low-pass moves up to a quarter of an octave and the balance of
//                         the two sides of the feedback moves up to 1.5 dB, over several seconds.
//   right of 12 o'clock:  timing and detune. The delay time of each side moves by up to 6 ms with a hard
//                         slope limit of 0.173% (3 cents), so a repeat is never detuned by more than 3 cents
//                         per pass and the mean pitch stays at zero. Every pass through the loop adds its own.
//   12 o'clock:           a trace of timbre movement (4%), no timing movement at all.
//
// Every chain has its own random streams, seeded from the plugin's seed. Nothing repeats and nothing runs away.
// This file uses only the C++ standard library.

#include "OrganicMod.h"
#include <cmath>

namespace fluxion
{
    constexpr double wanderLowPassOctaves = 0.25;       // largest low-pass move, either way
    constexpr double wanderBalanceDb = 1.5;             // largest balance move, either way
    constexpr double wanderTimingSeconds = 0.006;       // largest delay offset, either way
    constexpr double wanderSlopeLimit = 0.001729;       // 3 cents: 1200 x log2(1 + 0.001729) = 3.0
    constexpr double wanderTimbreFloor = 0.04;          // timbre depth at 12 o'clock

    // Wander knob as -1 (left end) to +1 (right end).
    struct WanderDepths { double timbre; double timing; };

    inline WanderDepths wanderDepths(double position) noexcept
    {
        const double p = std::min(1.0, std::max(-1.0, position));
        const double left = std::max(0.0, -p);
        const double right = std::max(0.0, p);

        return { wanderTimbreFloor + (1.0 - wanderTimbreFloor) * left, std::pow(right, 1.5) };
    }

    struct WanderOutput
    {
        double lowPassOctaves = 0.0;
        double balanceDb = 0.0;
        double offsetLeftSeconds = 0.0;
        double offsetRightSeconds = 0.0;
    };

    class ChainWander
    {
    public:
        void prepare(double stepSeconds) noexcept
        {
            step = stepSeconds;

            lowPassWalk.setup(0.02, stepSeconds, 0.55, 1.0);          // about 8 s
            balanceWalk.setup(0.03, stepSeconds, 0.55, 1.0);          // about 5 s
            offsetLeft.setCornerHz(0.1, stepSeconds);                 // about 1.6 s
            offsetRight.setCornerHz(0.1, stepSeconds);
            reset();
        }

        void reseed(std::uint64_t seed) noexcept
        {
            rng.reseed(seed);
            reset();
        }

        void reset() noexcept
        {
            lowPassWalk.reset();
            balanceWalk.reset();
            offsetLeft.reset();
            offsetRight.reset();
            slewLeft = slewRight = 0.0;
        }

        // One control step. The depths come from wanderDepths().
        WanderOutput next(const WanderDepths& depths) noexcept
        {
            WanderOutput out;

            out.lowPassOctaves = wanderLowPassOctaves * depths.timbre * lowPassWalk.step(rng);
            out.balanceDb = wanderBalanceDb * depths.timbre * balanceWalk.step(rng);

            // The offsets are positions, so each moves smoothly, and a hard slope limit keeps the pitch change
            // of a pass under 3 cents whatever the walk does.
            const double targetLeft = softBound(0.3 * offsetLeft.step(rng), 1.0) * wanderTimingSeconds * depths.timing;
            const double targetRight = softBound(0.3 * offsetRight.step(rng), 1.0) * wanderTimingSeconds * depths.timing;
            const double largest = wanderSlopeLimit * step;

            slewLeft += std::min(largest, std::max(-largest, targetLeft - slewLeft));
            slewRight += std::min(largest, std::max(-largest, targetRight - slewRight));

            out.offsetLeftSeconds = slewLeft;
            out.offsetRightSeconds = slewRight;

            return out;
        }

    private:
        Rng rng;
        BoundedWalk lowPassWalk, balanceWalk;
        SmoothWalk offsetLeft, offsetRight;
        double slewLeft = 0.0, slewRight = 0.0;
        double step = 0.0003;
    };
}
