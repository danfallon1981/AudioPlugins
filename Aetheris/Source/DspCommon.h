#pragma once

// Building blocks shared inside Aetheris.
// DelayLine and softClip are copied unchanged from Caldera (which took them from Driftloom and Oort) so the
// plugins behave the same. OnePole, DcBlocker and equalPowerMix are new. This file uses only the C++ standard library.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace aetheris
{
    //==========================================================================
    // Delay line with cubic interpolation. Read first, then write: a delay of
    // D samples returns the input from D samples ago.
    struct DelayLine
    {
        std::vector<float> data;
        int mask = 0;
        int writePosition = 0;

        void prepare(int minimumSize)
        {
            int size = 1;

            while (size < minimumSize)
                size <<= 1;

            data.assign(static_cast<size_t>(size), 0.0f);
            mask = size - 1;
            writePosition = 0;
        }

        void clear()
        {
            std::fill(data.begin(), data.end(), 0.0f);
            writePosition = 0;
        }

        void write(float x) noexcept
        {
            data[static_cast<size_t>(writePosition)] = x;
            writePosition = (writePosition + 1) & mask;
        }

        // Delay in samples, at least 2. Cubic interpolation.
        float read(float delay) const noexcept
        {
            const int whole = static_cast<int>(delay);
            const float t = delay - static_cast<float>(whole);

            const auto at = [this](int age)
            {
                return data[static_cast<size_t>((writePosition - age) & mask)];
            };

            const float newer = at(whole - 1);
            const float p0 = at(whole);
            const float p1 = at(whole + 1);
            const float older = at(whole + 2);

            const float c1 = 0.5f * (p1 - newer);
            const float c2 = newer - 2.5f * p0 + 2.0f * p1 - 0.5f * older;
            const float c3 = 0.5f * (older - newer) + 1.5f * (p0 - p1);

            return ((c3 * t + c2) * t + c1) * t + p0;
        }
    };

    // Leaves levels up to 0.7 alone, then rounds off towards 1.0.
    // Same curve as Oort's input and output stages.
    inline float softClip(float x) noexcept
    {
        constexpr float threshold = 0.7f;
        const float magnitude = std::abs(x);

        if (magnitude <= threshold)
            return x;

        const float headroom = 1.0f - threshold;

        return std::copysign(
            threshold + headroom * std::tanh((magnitude - threshold) / headroom),
            x);
    }

    //==========================================================================
    // First-order low-pass. Zero in gives exactly zero out.
    struct OnePole
    {
        float a = 1.0f;     // coefficient, 1 means no filtering
        float z = 0.0f;

        void setCutoff(double hz, double sampleRate) noexcept
        {
            const double limited = std::min(hz, sampleRate * 0.45);
            a = static_cast<float>(1.0 - std::exp(-2.0 * 3.14159265358979323846 * limited / sampleRate));
        }

        void reset() noexcept { z = 0.0f; }

        float process(float x) noexcept
        {
            z += a * (x - z);
            return z;
        }
    };

    // High-pass that removes DC and very low drift from a feedback loop.
    struct DcBlocker
    {
        float r = 0.998f;
        float x1 = 0.0f;
        float y1 = 0.0f;

        void setCutoff(double hz, double sampleRate) noexcept
        {
            r = static_cast<float>(std::exp(-2.0 * 3.14159265358979323846 * hz / sampleRate));
        }

        void reset() noexcept { x1 = y1 = 0.0f; }

        float process(float x) noexcept
        {
            const float y = x - x1 + r * y1;
            x1 = x;
            y1 = y;
            return y;
        }
    };

    // Equal-power blend of dry and wet. At 0 the dry gain is exactly 1 and the wet gain exactly 0.
    inline void equalPowerMix(float mix, float& dryGain, float& wetGain) noexcept
    {
        constexpr double halfPi = 1.57079632679489661923;
        const double m = std::min(1.0, std::max(0.0, static_cast<double>(mix)));

        dryGain = static_cast<float>(std::cos(m * halfPi));
        wetGain = static_cast<float>(std::sin(m * halfPi));
    }
}
