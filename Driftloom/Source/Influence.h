#pragma once

// The influence matrix: how each control borrows a little character from a neighbour.
//
// Six controls, twelve directional relationships. Each control has one source on
// its negative side and a different one on its positive side:
//
//   Primary  Negative side draws from  Positive side draws from
//   WANDER   TREMOR                    AGE
//   AGE      WANDER                    DUST
//   DUST     AGE                       PACE
//   TREMOR   WANDER                    ECHO
//   ECHO     TREMOR                    PACE
//   PACE     ECHO                      DUST
//
// The strength of a relationship is the product of two things:
//   depth   how far the primary control is turned, squared
//   source  how far the source control is turned, squared, with its sign
//
// Both use the knob's effect travel (Travel.h), so each reaches 1 at 80% of turn
// and goes on to 1.25 at the end. The product is limited to +/- 1.5, so the last
// fifth of the knob can push a relationship past its usual strength but not
// without limit.
//
//   A source at 12 o'clock gives exactly 0.
//   A primary at 12 o'clock gives exactly 0.
//   Only the side the primary is turned to counts: the other side gives 0.
//   The sign of the result is the sign of the source, which tells the hook
//   which character to borrow.
//   Strengths come from the raw knob positions only, never from another
//   strength, so there is no chain of influence and no loop.
//
// This file uses only the C++ standard library.

#include <algorithm>
#include <array>
#include <cmath>
#include "Travel.h"

namespace driftloom
{
    enum class Control : int { Wander = 0, Age, Dust, Tremor, Echo, Pace };

    // One entry per relationship: the primary, the side it is on, and the source.
    enum Relationship : int
    {
        WanderNegFromTremor = 0,
        WanderPosFromAge,
        AgeNegFromWander,
        AgePosFromDust,
        DustNegFromAge,
        DustPosFromPace,
        TremorNegFromWander,
        TremorPosFromEcho,
        EchoNegFromTremor,
        EchoPosFromPace,
        PaceNegFromEcho,
        PacePosFromDust,
        relationshipCount
    };

    struct RelationshipInfo
    {
        Control primary;
        bool positiveSide;      // true when the primary is turned to the right
        Control source;
    };

    constexpr std::array<RelationshipInfo, relationshipCount> relationshipTable
    {{
        { Control::Wander, false, Control::Tremor },
        { Control::Wander, true,  Control::Age },
        { Control::Age,    false, Control::Wander },
        { Control::Age,    true,  Control::Dust },
        { Control::Dust,   false, Control::Age },
        { Control::Dust,   true,  Control::Pace },
        { Control::Tremor, false, Control::Wander },
        { Control::Tremor, true,  Control::Echo },
        { Control::Echo,   false, Control::Tremor },
        { Control::Echo,   true,  Control::Pace },
        { Control::Pace,   false, Control::Echo },
        { Control::Pace,   true,  Control::Dust }
    }};

    constexpr double influenceLimit = 1.5;

    // knobs: the six controls as bipolar positions, -1 (7 o'clock) to +1 (5 o'clock),
    // in the order of the Control enum. Returns one strength per relationship.
    inline std::array<double, relationshipCount> computeInfluences(const std::array<double, 6>& knobs) noexcept
    {
        std::array<double, relationshipCount> result {};

        for (size_t r = 0; r < relationshipTable.size(); ++r)
        {
            const auto& info = relationshipTable[r];
            const double primary = knobs[static_cast<size_t>(info.primary)];
            const double source = knobs[static_cast<size_t>(info.source)];

            // Only the side the primary is turned to counts.
            if ((info.positiveSide && primary <= 0.0) || (! info.positiveSide && primary >= 0.0))
                continue;

            const double depth = effectTravel(std::abs(primary));
            const double reach = effectTravel(std::abs(source));
            const double value = depth * depth * reach * reach * (source < 0.0 ? -1.0 : 1.0);

            result[r] = std::max(-influenceLimit, std::min(influenceLimit, value));
        }

        return result;
    }
}
