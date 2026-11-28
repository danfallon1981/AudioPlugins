#pragma once

// PACE: the movement and feel of time.
//
// Pace has no audio path of its own. It changes how the internal movement of
// the other modules relates to itself:
//
//   Movement streams (Wander's pitch movement, Tremor's level, balance and
//   timing) pass through a slew that rises with one time constant and falls
//   with another.
//     7 o'clock   rises in 400 ms, falls in 150 ms: movement arrives late
//                 and settles slowly. Heavy, behind itself.
//     12 o'clock  no slew. The natural movement, untouched.
//     5 o'clock   rises in 40 ms, falls in 400 ms: movement arrives quickly
//                 and lingers. Forward, eager.
//   The slew is scaled so each stream keeps its own size. Pace changes how
//   the movement feels, not how much of it there is.
//
//   Echo repeat spacing stretches by up to 2% per repeat at 7 o'clock and
//   shortens by up to 2% per repeat at 5 o'clock, so repeats drag or rush.
//
// Pace is not a tempo, a quantiser, a pitch control or a delay time.
// This file uses only the C++ standard library.

#include <algorithm>
#include <cmath>
#include "Travel.h"

namespace driftloom
{
    constexpr double paceTransparentSeconds = 0.001;   // slew time at the first hint of movement from centre
    constexpr double paceMaxStretch = 0.02;            // per repeat
    constexpr double paceCompensationLimit = 5.0;
    constexpr double paceMeanSeconds = 20.0;           // running mean taken off a slewed stream

    //==========================================================================
    // Knob position p, -1 (7 o'clock) to +1 (5 o'clock), 0 at 12 o'clock.
    struct PaceSettings
    {
        double attackSeconds;    // how long a rising stream takes to follow
        double releaseSeconds;   // how long a falling stream takes to follow
        double repeatStretch;    // change in echo spacing per repeat, +0.02 is longer
        bool active;             // false at 12 o'clock: no slew at all
    };

    inline PaceSettings paceMapping(double p) noexcept
    {
        p = std::max(-1.0, std::min(1.0, p));

        const double u = effectTravel(std::abs(p));   // 0 to 1.25, see Travel.h

        // Times move geometrically from nearly nothing, so the first part of the
        // travel from centre changes the feel only slightly.
        const double attackFar = p < 0.0 ? 0.400 : 0.040;
        const double releaseFar = p < 0.0 ? 0.150 : 0.400;

        PaceSettings s;
        s.attackSeconds = travelSize(paceTransparentSeconds, attackFar, u);
        s.releaseSeconds = travelSize(paceTransparentSeconds, releaseFar, u);
        s.repeatStretch = (p < 0.0 ? paceMaxStretch : -paceMaxStretch) * u;   // 2% at 80% of turn, 2.5% at the end
        s.active = u > 0.002;

        return s;
    }

    // A one-pole slew with time constant tau shrinks a stream with corner cornerHz.
    // This is the gain that puts its size back.
    inline double paceCompensation(double cornerHz, double tauSeconds) noexcept
    {
        return std::min(paceCompensationLimit, std::sqrt(1.0 + 6.283185307179586 * cornerHz * tauSeconds));
    }
}
