#pragma once

// Building blocks shared by Oort's two processors.
// This file uses only the C++ standard library.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace oort
{
    // Knob positions, each 0 to 1. 0.5 is 12 o'clock.
    // audioMod is the depth of audio-rate delay modulation, 0 to 1.
    struct ProcessorParams
    {
        float time = 0.5f;
        float form = 0.0f;
        float feed = 0.5f;
        float cell = 0.5f;
        float seed = 0.0f;
        float audioMod = 0.0f;
    };

    using DungeonParams = ProcessorParams;

    //==========================================================================
    // Repeatable pseudo-random number from two integers, 0 up to (not
    // including) 1.
    inline float hashToUnit(std::uint32_t a, std::uint32_t b) noexcept
    {
        std::uint32_t h = a * 0x9E3779B1u ^ b * 0x85EBCA6Bu;

        h ^= h >> 15;
        h *= 0x2C1B3C6Du;
        h ^= h >> 12;
        h *= 0x297A2D39u;
        h ^= h >> 15;

        return static_cast<float>(h & 0xFFFFFFu) / 16777216.0f;
    }

    // Set 0 returns the middle value for every line, which leaves line
    // lengths unchanged. Other sets give a repeatable random pattern.
    inline float seedPattern(int set, int line) noexcept
    {
        if (set == 0)
            return 0.5f;

        return hashToUnit(static_cast<std::uint32_t>(set),
                          static_cast<std::uint32_t>(line + 1));
    }

    // Leaves normal levels alone and rounds off anything above 0.8.
    inline float softLimit(float x) noexcept
    {
        const float magnitude = std::abs(x);

        if (magnitude <= 0.8f)
            return x;

        return std::copysign(
            0.8f + 0.2f * std::tanh((magnitude - 0.8f) / 0.2f), x);
    }

    // Three stages of paired rotations across eight lines. At angle 0
    // nothing mixes. At pi/4 every line feeds every other line. Each stage
    // is a rotation, so the total level never grows.
    inline void mixEightLines(std::array<float, 8>& v, float angle) noexcept
    {
        const float c = std::cos(angle);
        const float s = std::sin(angle);

        const auto rotate = [&](std::size_t a, std::size_t b)
        {
            const float x = v[a];
            const float y = v[b];

            v[a] = c * x + s * y;
            v[b] = c * y - s * x;
        };

        rotate(0, 1); rotate(2, 3); rotate(4, 5); rotate(6, 7);
        rotate(0, 2); rotate(1, 3); rotate(4, 6); rotate(5, 7);
        rotate(0, 4); rotate(1, 5); rotate(2, 6); rotate(3, 7);
    }

    //==========================================================================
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

    //==========================================================================
    // Schroeder allpass filter with a fixed whole-sample delay. With g at 0
    // it is a plain delay. As g rises it smears sound out in time.
    struct Allpass
    {
        std::vector<float> data;
        int mask = 0;
        int position = 0;
        int delay = 1;

        void prepare(int delaySamples)
        {
            delay = std::max(1, delaySamples);

            int size = 1;

            while (size < delay + 2)
                size <<= 1;

            data.assign(static_cast<size_t>(size), 0.0f);
            mask = size - 1;
            position = 0;
        }

        void clear()
        {
            std::fill(data.begin(), data.end(), 0.0f);
            position = 0;
        }

        float process(float x, float g) noexcept
        {
            const float delayed = data[static_cast<size_t>((position - delay) & mask)];
            const float w = x + g * delayed;

            data[static_cast<size_t>(position)] = w;
            position = (position + 1) & mask;

            return delayed - g * w;
        }
    };

    //==========================================================================
    // Two chains of allpass filters whose outputs sit 90 degrees apart.
    // Coefficients are Olli Niemitalo's 8-pole design.
    struct HilbertPair
    {
        struct Stage
        {
            float x1 = 0.0f, x2 = 0.0f, y1 = 0.0f, y2 = 0.0f;

            float process(float x, float coefficient) noexcept
            {
                const float y = coefficient * (x + y2) - x2;

                x2 = x1;
                x1 = x;
                y2 = y1;
                y1 = y;

                return y;
            }
        };

        std::array<Stage, 4> chainA {};
        std::array<Stage, 4> chainB {};
        float previousInput = 0.0f;

        void reset()
        {
            chainA.fill({});
            chainB.fill({});
            previousInput = 0.0f;
        }

        // Chain A runs one sample late. That puts chain B's output a
        // steady 90 degrees ahead of chain A's across the audio band.
        void process(float x, float& outA, float& outB) noexcept
        {
            float a = previousInput;
            previousInput = x;

            for (size_t s = 0; s < 4; ++s)
                a = chainA[s].process(a, coefficientsA[s]);

            float b = x;

            for (size_t s = 0; s < 4; ++s)
                b = chainB[s].process(b, coefficientsB[s]);

            outA = a;
            outB = b;
        }

        // Squares of the published coefficients.
        static constexpr float coefficientsA[4] = {
            0.6923878f * 0.6923878f,
            0.9360654322959f * 0.9360654322959f,
            0.9882295226860f * 0.9882295226860f,
            0.9987488452737f * 0.9987488452737f
        };

        static constexpr float coefficientsB[4] = {
            0.4021921162426f * 0.4021921162426f,
            0.8561710882420f * 0.8561710882420f,
            0.9722909545651f * 0.9722909545651f,
            0.9952884791278f * 0.9952884791278f
        };
    };
}
