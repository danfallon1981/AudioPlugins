#pragma once

// Oversampling for the nonlinear stages, so the harmonics they make do not fold
// back into the audible range as aliasing.
//
// HalfBand is copied from Driftloom's Age.h: a two-path allpass half-band IIR
// filter with no latency in samples. Coefficients come from an optimisation:
// -3 dB at a quarter of the oversampled rate, flat to 0.21 of it, at least 63 dB
// down from 0.29 of it. Oversampler4 chains two of them for 4x.
//
// This file uses only the C++ standard library.

#include <array>
#include <cmath>

namespace aetheris
{
    //==========================================================================
    // 2x oversampling with two allpass paths (a half-band IIR filter).
    class HalfBand
    {
    public:
        // Takes one sample, gives two at twice the rate.
        void up(double x, double& even, double& odd) noexcept
        {
            even = x;
            odd = x;

            for (auto& s : upA)
                even = s.process(even);

            for (auto& s : upB)
                odd = s.process(odd);
        }

        // Takes two samples at twice the rate, gives one.
        double down(double even, double odd) noexcept
        {
            double a = even, b = previousOdd;

            for (auto& s : downA)
                a = s.process(a);

            for (auto& s : downB)
                b = s.process(b);

            previousOdd = odd;

            return 0.5 * (a + b);
        }

        void reset() noexcept
        {
            for (auto* group : { &upA, &upB, &downA, &downB })
                for (auto& s : *group)
                    s.x1 = s.y1 = 0.0;

            previousOdd = 0.0;
        }

    private:
        struct Section
        {
            double c;
            double x1 = 0, y1 = 0;

            double process(double x) noexcept
            {
                const double y = c * (x - y1) + x1;
                x1 = x;
                y1 = y;
                return y;
            }
        };

        static constexpr double a0c = 0.09201400349829628, a1c = 0.5845605671592142;
        static constexpr double b0c = 0.31717919361263025, b1c = 0.8542336489475184;

        std::array<Section, 2> upA { Section { a0c }, Section { a1c } };
        std::array<Section, 2> upB { Section { b0c }, Section { b1c } };
        std::array<Section, 2> downA { Section { a0c }, Section { a1c } };
        std::array<Section, 2> downB { Section { b0c }, Section { b1c } };
        double previousOdd = 0.0;
    };

    //==========================================================================
    // 4x: one half-band from the host rate to twice it, a second from twice to
    // four times. One instance per channel.
    class Oversampler4
    {
    public:
        // Takes one sample, gives four at four times the rate, in time order.
        void up(double x, std::array<double, 4>& out) noexcept
        {
            double even, odd;
            outer.up(x, even, odd);
            inner.up(even, out[0], out[1]);
            inner.up(odd, out[2], out[3]);
        }

        // Takes four samples at four times the rate, gives one.
        double down(const std::array<double, 4>& in) noexcept
        {
            const double even = inner.down(in[0], in[1]);
            const double odd = inner.down(in[2], in[3]);
            return outer.down(even, odd);
        }

        void reset() noexcept
        {
            outer.reset();
            inner.reset();
        }

    private:
        HalfBand outer, inner;
    };
}
