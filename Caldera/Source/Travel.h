#pragma once

// How far a knob has turned against how much effect it gives.
//
// Copied from Driftloom's Travel.h with more headroom. Caldera is meant to hit
// harder than Driftloom, so the top fifth of the knob goes 30% past the designed
// far end instead of 25%.
//
// Every module describes its behaviour at an "effect travel" from 0 (12 o'clock)
// to 1 (the designed far end), and a little beyond 1 (up to 1.30) as headroom.
// This function turns the knob's own travel, 0 to 1 either side of 12 o'clock,
// into that effect travel:
//
//   knob 60%  gives effect 0.80
//   knob 80%  gives effect 1.00, the designed far end
//   knob 100% gives effect 1.30, 30% further
//
// The curve is a smooth monotone cubic through (0, 0), (0.6, 0.8), (0.8, 1.0)
// and (1.0, 1.30). Driftloom's curve ends at 1.25. The two curves are identical
// up to 60% of turn. From 60% to 80% they differ by under 0.01, and above 80%
// Caldera's rises faster.
//
// This file uses only the C++ standard library.

#include <algorithm>
#include <cmath>

namespace caldera
{
    constexpr double effectTravelMax = 1.30;

    inline double effectTravel(double knobTravel) noexcept
    {
        constexpr double x[4] = { 0.0, 0.6, 0.8, 1.0 };
        constexpr double y[4] = { 0.0, 0.8, 1.0, effectTravelMax };

        // Tangents from the secants (harmonic mean inside, the secant at the ends),
        // which keeps the curve rising everywhere. Secants: 1.3333, 1.0, 1.5.
        constexpr double m[4] = { 1.3333333333333333, 1.1428571428571428, 1.2, 1.5 };

        const double k = std::max(0.0, std::min(1.0, knobTravel));
        const int i = k < 0.6 ? 0 : (k < 0.8 ? 1 : 2);

        const double h = x[i + 1] - x[i];
        const double t = (k - x[i]) / h;
        const double t2 = t * t, t3 = t2 * t;

        return (2.0 * t3 - 3.0 * t2 + 1.0) * y[i] + (t3 - 2.0 * t2 + t) * h * m[i]
             + (-2.0 * t3 + 3.0 * t2) * y[i + 1] + (t3 - t2) * h * m[i + 1];
    }

    // A size that grows geometrically from centre to far (gentle near 12 o'clock),
    // then continues in a straight line past far, by the same amount per unit
    // of travel, so the headroom adds about 30% of the centre-to-far distance.
    inline double travelSize(double centre, double far, double u) noexcept
    {
        return u <= 1.0 ? centre * std::pow(far / centre, u) : far + (far - centre) * (u - 1.0);
    }
}
