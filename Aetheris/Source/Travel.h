#pragma once
#include <algorithm>
#include <cmath>

// Knob travel, rebuilt from the table in the Driftloom reference: 20% of turn from 12 o'clock gives effect
// 0.275, 40% 0.55, 60% 0.80, 80% 1.00 and 100% 1.25. Monotone cubic between those points.
namespace aetheris
{
    inline double travel(double turn) noexcept
    {
        static constexpr double y[6] = { 0.0, 0.275, 0.55, 0.80, 1.00, 1.25 };
        static constexpr double m[6] = { 1.375, 1.375, 1.3125, 1.1111, 1.1111, 1.25 };   // slope per unit of turn

        const double x = std::min(1.0, std::max(0.0, turn)) * 5.0;
        const int i = std::min(4, static_cast<int>(x));
        const double t = x - i, t2 = t * t, t3 = t2 * t;

        return (2 * t3 - 3 * t2 + 1) * y[i] + (t3 - 2 * t2 + t) * m[i] * 0.2
             + (-2 * t3 + 3 * t2) * y[i + 1] + (t3 - t2) * m[i + 1] * 0.2;
    }

    // Knob 0..1 to signed effect, -1.25 to +1.25, zero at 12 o'clock.
    inline double signedTravel(double knob) noexcept
    {
        const double p = 2.0 * knob - 1.0;
        return std::copysign(travel(std::abs(p)), p);
    }
}
