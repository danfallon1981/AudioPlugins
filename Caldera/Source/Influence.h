#pragma once

// The influence matrix: twelve directional relationships between Heat, Mass and Pressure.
//
// Each of the three primaries has a negative state and a positive state, and each state
// reaches the other two primaries. 3 controls x 2 states x 2 targets = 12 hooks. A hook is
// one source state colouring one target. The hooks are asymmetric: each has its own ratio.
//
//   hook  source state      target     hook  source state      target
//    1    Fracture (Heat-)  Mass        7    Erosion (Mass-)   Pressure
//    2    Combustion (Heat+) Mass       8    Compaction (Mass+) Pressure
//    3    Fracture          Pressure    9    Implosion (Press-) Heat
//    4    Combustion        Pressure   10    Rupture (Press+)  Heat
//    5    Erosion           Heat       11    Implosion         Mass
//    6    Compaction        Heat       12    Rupture           Mass
//
// A strength says how much of a hook's designed size is present. 1 is the designed size.
//
//   strength = ratio x e(source)^2 x ventScale x ventSide x targetGate, limited to 1.5
//
//   e(source)    effect travel of the source knob (0 at 12 o'clock, 1 at 80% of turn, 1.30 at the end)
//   ventScale    0.25 + 0.75 x e(Vent)^2: the hooks are subtle with Vent centred and fully present as it opens
//   ventSide     1 + 0.4 x e(Vent) for a hook whose source state sits on Vent's side (negative states
//                with Vent left, positive states with Vent right), 1 - 0.4 x e(Vent) for the others,
//                never below 0.2
//   targetGate   min(1, e(target) / 0.5): a hook colours what its target is doing, so it fades in over
//                the first 40% of the target's travel and is exactly 0 with the target at 12 o'clock
//
// Rules, all tested (Tests/dsp/influence_test.cpp):
//   - Only the side the source is turned to counts. A negative-state hook is exactly 0 with its
//     source at or right of 12 o'clock, and a positive-state hook is exactly 0 at or left of it.
//   - No chains. A strength depends on its own source knob, its own target knob and Vent. No strength
//     is an input to another, and none comes from the audio.
//   - Smooth. There are no thresholds, so a knob move never steps a strength.
//   - Each module smooths its own strengths with a 50 ms one-pole.
//   - Strength 0 means the hook is off, and off means bit for bit the same output as without it.
//
// This file uses only the C++ standard library.

#include "Travel.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace caldera
{
    constexpr double influenceLimit = 1.5;
    constexpr double ventScaleFloor = 0.25;
    constexpr double ventSideAmount = 0.4;
    constexpr double ventSideFloor = 0.2;
    constexpr double targetGateTravel = 0.5;

    enum class Primary { heat, mass, pressure };

    struct HookDefinition
    {
        const char* name;
        Primary source;
        bool negativeState;      // true for Fracture, Erosion, Implosion
        Primary target;
        double ratio;            // tune by ear
    };

    // Numbered 1 to 12 in section 9 of the reference. Index 0 is hook 1.
    constexpr std::array<HookDefinition, 12> influenceHooks { {
        { "Fracture to Mass",    Primary::heat,     true,  Primary::mass,     0.8 },
        { "Combustion to Mass",  Primary::heat,     false, Primary::mass,     1.0 },
        { "Fracture to Pressure",   Primary::heat,     true,  Primary::pressure, 0.6 },
        { "Combustion to Pressure", Primary::heat,     false, Primary::pressure, 1.0 },
        { "Erosion to Heat",     Primary::mass,     true,  Primary::heat,     1.0 },
        { "Compaction to Heat",  Primary::mass,     false, Primary::heat,     0.7 },
        { "Erosion to Pressure", Primary::mass,     true,  Primary::pressure, 0.7 },
        { "Compaction to Pressure", Primary::mass,  false, Primary::pressure, 1.0 },
        { "Implosion to Heat",   Primary::pressure, true,  Primary::heat,     0.8 },
        { "Rupture to Heat",     Primary::pressure, false, Primary::heat,     1.0 },
        { "Implosion to Mass",   Primary::pressure, true,  Primary::mass,     1.0 },
        { "Rupture to Mass",     Primary::pressure, false, Primary::mass,     0.8 },
    } };

    struct InfluenceStrengths
    {
        std::array<double, 12> hook {};     // hook[0] is hook 1

        double operator[](size_t number) const noexcept { return hook[number - 1]; }   // by the reference's number, 1 to 12
    };

    inline double influencePosition(double knob) noexcept
    {
        return 2.0 * std::max(0.0, std::min(1.0, knob)) - 1.0;
    }

    inline double ventScale(double ventKnob) noexcept
    {
        const double e = effectTravel(std::abs(influencePosition(ventKnob)));
        return ventScaleFloor + (1.0 - ventScaleFloor) * e * e;
    }

    // negativeState says whether the hook's source is a negative state (left of 12 o'clock).
    inline double ventSideWeight(double ventKnob, bool negativeState) noexcept
    {
        const double p = influencePosition(ventKnob);
        const double e = effectTravel(std::abs(p));
        const bool matches = negativeState ? p < 0.0 : p > 0.0;

        if (p == 0.0)
            return 1.0;

        return std::max(ventSideFloor, 1.0 + (matches ? ventSideAmount : -ventSideAmount) * e);
    }

    inline double targetGate(double targetKnob) noexcept
    {
        const double e = effectTravel(std::abs(influencePosition(targetKnob)));
        return std::min(1.0, e / targetGateTravel);
    }

    // Knobs are panel positions, 0 to 1, with 0.5 at 12 o'clock.
    inline InfluenceStrengths computeInfluences(double heatKnob, double massKnob, double pressureKnob, double ventKnob) noexcept
    {
        InfluenceStrengths out;

        const auto knobOf = [&](Primary p) { return p == Primary::heat ? heatKnob : (p == Primary::mass ? massKnob : pressureKnob); };

        for (size_t i = 0; i < influenceHooks.size(); ++i)
        {
            const HookDefinition& h = influenceHooks[i];
            const double p = influencePosition(knobOf(h.source));

            // Only the side the source is turned to counts.
            if (h.negativeState ? ! (p < 0.0) : ! (p > 0.0))
                continue;

            const double e = effectTravel(std::abs(p));
            const double strength = h.ratio * e * e * ventScale(ventKnob) * ventSideWeight(ventKnob, h.negativeState)
                                  * targetGate(knobOf(h.target));

            out.hook[i] = std::min(influenceLimit, strength);
        }

        return out;
    }
}
