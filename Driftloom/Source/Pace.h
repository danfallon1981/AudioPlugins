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
//
// Two of the influence hooks live here because they act on the movement streams Pace shapes:
//
//   MovementEcho   Pace turned negative borrows from Echo. The slewed movement is heard again a
//                  little later, as a fainter copy of itself, so it arrives behind itself.
//                  Echo short gives a close copy (0.30 s), Echo long a distant one (1.2 s).
//   MovementGrain  Pace turned positive borrows from Dust. Fine, quick nudges are added to the
//                  movement. Dust crackle gives sparse sudden nudges that rise at once and fade
//                  in 0.18 s, Dust hiss gives a continuous quick fidget (about 6 Hz).
//
// Both do exactly nothing at 0 and draw nothing from their random generators until they are on.
// This file uses only the C++ standard library.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include "OrganicMod.h"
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

    //==========================================================================
    // Influence from Echo (Pace turned negative): the movement is heard again, later and fainter.
    // One instance per movement stream. Call process() once per control step.
    //
    //   n runs -1.5 to +1.5 and does exactly nothing at 0 (the output is the input, bit for bit).
    //   Negative n (Echo short): a close copy, about 0.30 s behind.
    //   Positive n (Echo long):  a distant copy, about 1.2 s behind.
    //   The copy's share is 0.30 per unit of n (0.45 at 1.5). The mix is equal-power, so a stream
    //   that changes quickly keeps its size. A slow stream, which the copy resembles, grows by up
    //   to 25% at n = 1.
    //   The delay itself wanders by about 12% (a smooth random walk), so the copy never lands at a
    //   fixed distance and the movement gains no regular pattern.
    constexpr double paceEchoShareAtOne = 0.30;
    constexpr double paceEchoCloseSeconds = 0.30;
    constexpr double paceEchoFarSeconds = 1.20;
    constexpr double paceEchoWobble = 0.12;
    constexpr double paceEchoWobbleHz = 0.25;

    class MovementEcho
    {
    public:
        void prepare(double stepSecondsIn, std::uint64_t seedIn)
        {
            stepSeconds = stepSecondsIn;
            coef = 1.0 - std::exp(-stepSeconds / 0.05);
            size = static_cast<size_t>(std::ceil(paceEchoFarSeconds * (1.0 + 2.0 * paceEchoWobble) / stepSeconds)) + 8;   // the longest delay the wobble allows, plus a margin
            history.assign(size, 0.0);
            wobble.setCornerHz(paceEchoWobbleHz, stepSeconds);
            reset(seedIn);
        }

        void reset(std::uint64_t seed) noexcept
        {
            std::fill(history.begin(), history.end(), 0.0);
            write = 0;
            rng.reseed(seed);
            wobble.reset();
            smoothed = target;
            delaySteps = 0.0;
        }

        void setInfluence(double n) noexcept { target = std::max(-1.5, std::min(1.5, n)); }

        double process(double x) noexcept
        {
            history[write] = x;
            write = (write + 1) % size;

            smoothed += coef * (target - smoothed);

            if (std::abs(smoothed) < 1.0e-6)
                return x;

            const double mag = std::abs(smoothed);
            const double base = smoothed > 0.0 ? paceEchoFarSeconds : paceEchoCloseSeconds;
            const double w = wobble.step(rng);
            const double seconds = base * (1.0 + paceEchoWobble * std::max(-2.0, std::min(2.0, w)));

            // Glide the delay so it can never step.
            const double wanted = std::max(1.0, std::min(static_cast<double>(size) - 4.0, seconds / stepSeconds));
            delaySteps = delaySteps <= 0.0 ? wanted : delaySteps + 0.2 * (wanted - delaySteps);

            // Read delaySteps steps back, interpolating linearly. history[write - 1] is x itself.
            const double pos = delaySteps;
            const size_t whole = static_cast<size_t>(pos);
            const double frac = pos - static_cast<double>(whole);
            const double a = history[(write + size - 1 - whole % size) % size];
            const double b = history[(write + size - 2 - whole % size) % size];
            const double delayed = a + frac * (b - a);

            const double share = std::min(0.45, paceEchoShareAtOne * mag);
            const double theta = std::asin(std::min(1.0, share));

            return std::cos(theta) * x + share * delayed;
        }

    private:
        std::vector<double> history;
        size_t size = 1, write = 0;
        double stepSeconds = 0.0007, coef = 0.01;
        double target = 0.0, smoothed = 0.0, delaySteps = 0.0;
        Rng rng;
        SmoothWalk wobble;
    };

    //==========================================================================
    // Influence from Dust (Pace turned positive): fine, quick nudges in the movement.
    // step() returns a value in stream units to add to a movement stream (streams have a standard
    // deviation of 1 before their own size is applied). One instance per module.
    //
    //   n runs -1.5 to +1.5 and does exactly nothing at 0.
    //   Positive n (Dust hiss): a continuous quick fidget, a smooth random signal with a 6 Hz
    //     corner and a standard deviation of 0.35 per unit of n.
    //   Negative n (Dust crackle): sparse sudden nudges, 2 per second per unit of n, each rising
    //     at once (5 ms) and fading in 0.18 s, 1.0 stream unit per unit of n, random direction,
    //     and soft-limited to 2.5 stream units.
    constexpr double paceGrainFidgetHz = 6.0;
    constexpr double paceGrainFidgetSize = 0.35;
    constexpr double paceGrainKickRate = 2.0;
    constexpr double paceGrainKickSize = 1.0;
    constexpr double paceGrainKickFade = 0.18;
    constexpr double paceGrainKickRise = 0.005;
    constexpr double paceGrainKickCap = 2.5;           // no nudge, however many pile up, goes past this

    class MovementGrain
    {
    public:
        void prepare(double stepSecondsIn, std::uint64_t seedIn)
        {
            stepSeconds = stepSecondsIn;
            coef = 1.0 - std::exp(-stepSeconds / 0.05);
            fidget.setCornerHz(paceGrainFidgetHz, stepSeconds);
            reset(seedIn);
        }

        void reset(std::uint64_t seed) noexcept
        {
            rng.reseed(seed);
            fidget.reset();
            smoothed = target;
            kick = envelope = 0.0;
        }

        void setInfluence(double n) noexcept { target = std::max(-1.5, std::min(1.5, n)); }

        double step() noexcept
        {
            smoothed += coef * (target - smoothed);

            if (std::abs(smoothed) < 1.0e-6)
            {
                kick = envelope = 0.0;
                return 0.0;
            }

            const double mag = std::abs(smoothed);

            if (smoothed > 0.0)
            {
                kick = envelope = 0.0;
                return paceGrainFidgetSize * mag * fidget.step(rng);
            }

            if (PoissonEvents::step(rng, PoissonEvents::probability(paceGrainKickRate * mag, stepSeconds)))
                kick += paceGrainKickSize * mag * (rng.uniform() < 0.5 ? -1.0 : 1.0) * std::exp(0.4 * rng.gaussian());

            kick *= std::exp(-stepSeconds / paceGrainKickFade);
            envelope += (kick - envelope) * (1.0 - std::exp(-stepSeconds / paceGrainKickRise));

            return softBound(envelope, paceGrainKickCap);
        }

    private:
        double stepSeconds = 0.0007, coef = 0.01;
        double target = 0.0, smoothed = 0.0, kick = 0.0, envelope = 0.0;
        Rng rng;
        SmoothWalk fidget;
    };
}
