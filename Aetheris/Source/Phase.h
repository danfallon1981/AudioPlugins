#pragma once

// PHASE: how the moving parts relate to each other. One turn of the dial, in quarters:
//   0     filled        every source follows one shared sweep together
//   0.25  left half     each source on its own path (the sound before PHASE existed)
//   0.5   outline       on their own paths and scattered: faster
//   0.75  right half    halfway back to the shared sweep, offset from each other
// Source i is offset by 360 degrees x dial x i. The dial has no ends: 1 is the same as 0.

#include "OrganicMod.h"

namespace aetheris
{
    class Relation
    {
    public:
        void reset(std::uint64_t seed, double dial)
        {
            rng.reseed(seed ^ 0x9A5E11u);
            drift.reset();
            target = theta = dial - std::floor(dial);
            angle = 0.0;
            shape();
        }

        void set(double dial) noexcept { target = dial - std::floor(dial); }

        // Call once per control step. speed follows the module's own movement speed.
        void step(double dt, double speed) noexcept
        {
            double way = target - theta;
            way -= std::floor(way + 0.5);                    // always the short way round
            theta += (1.0 - std::exp(-dt / 0.05)) * way;
            theta -= std::floor(theta);
            shape();

            // The shared sweep wanders in speed, so it never repeats.
            drift.setCornerHz(0.05, dt);
            angle += 6.283185307179586 * dt * 0.4 * speed * (1.0 + 0.35 * std::tanh(drift.step(rng)));
            if (angle > 6.283185307179586) angle -= 6.283185307179586;
        }

        // A source's own position (-1 to 1) pulled towards the shared sweep.
        double mix(int i, double own) const noexcept
        {
            if (common <= 0.0) return own;
            return own + common * (0.9 * std::sin(angle + 6.283185307179586 * theta * i) - own);
        }

        double hurry() const noexcept { return 1.0 + 2.0 * scatter; }

    private:
        void shape() noexcept
        {
            const double q = 4.0 * theta;                    // 0 to 4, one per quarter
            common = q < 1.0 ? 1.0 - q : q < 2.0 ? 0.0 : q < 3.0 ? 0.5 * (q - 2.0) : 0.5 + 0.5 * (q - 3.0);
            scatter = std::max(0.0, 1.0 - std::abs(q - 2.0));
        }

        double target = 0.25, theta = 0.25, angle = 0.0, common = 0.0, scatter = 0.0;
        Rng rng;
        SmoothWalk drift;
    };
}
