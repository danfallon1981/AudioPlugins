#pragma once

// Timing for Fluxion: the Grid, the Sync/MS switch, the host tempo and position, and the boundary maths that
// Loop and Hold will use. This file uses only the C++ standard library.
//
// Grid has seventeen positions, eight each side of 12 o'clock (Sync mode). Every second position is one of
// the original nine. Between each pair sits the dotted value of the shorter one (1.5 times its length):
//
//   4 bars, 3 bars, 2 bars, 1.5 bars, 1 bar, 1/2d, 1/2, 1/4d, [1/4], 1/8d, 1/8, 1/16d, 1/16, 1/32d, 1/32, 1/64d, 1/64
//
// A bar is the host time signature's length. In MS mode the same knob is continuous and logarithmic:
// 500 ms at 12 o'clock, 8000 ms at the left end and 31.25 ms at the right end. Those are the Sync values
// at 120 BPM on every second position, so switching mode keeps the feel of the knob.

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace fluxion
{
    constexpr int gridSteps = 17;
    constexpr int gridCentre = 8;                 // 1/4 note
    constexpr double maxDelayMs = 16000.0;        // longest chain delay
    constexpr double referenceMs = 500.0;         // MS mode at 12 o'clock
    constexpr double fallbackBpm = 120.0;

    //==========================================================================
    // Sync mode

    // Knob position 0 to 1 to the nearest of the seventeen Grid positions, 0 (4 bars) to 16 (1/64).
    inline int gridIndexFromKnob(double knob) noexcept
    {
        const int index = static_cast<int>(std::lround(std::min(1.0, std::max(0.0, knob)) * (gridSteps - 1)));
        return std::min(gridSteps - 1, std::max(0, index));
    }

    inline double barQuarters(int numerator, int denominator) noexcept
    {
        if (numerator < 1 || denominator < 1)
            return 4.0;

        return static_cast<double>(numerator) * 4.0 / static_cast<double>(denominator);
    }

    // Length of a Grid position in quarter notes.
    inline double gridLengthQuarters(int index, double barLengthQuarters) noexcept
    {
        const double bar = barLengthQuarters;

        switch (std::min(gridSteps - 1, std::max(0, index)))
        {
            case 0:  return 4.0 * bar;
            case 1:  return 3.0 * bar;          // 1.5 x 2 bars
            case 2:  return 2.0 * bar;
            case 3:  return 1.5 * bar;
            case 4:  return bar;
            case 5:  return 3.0;                // dotted 1/2
            case 6:  return 2.0;
            case 7:  return 1.5;                // dotted 1/4
            case 8:  return 1.0;
            case 9:  return 0.75;               // dotted 1/8
            case 10: return 0.5;
            case 11: return 0.375;              // dotted 1/16
            case 12: return 0.25;
            case 13: return 0.1875;             // dotted 1/32
            case 14: return 0.125;
            case 15: return 0.09375;            // dotted 1/64
            default: return 0.0625;
        }
    }

    inline const char* gridName(int index) noexcept
    {
        static const char* const names[gridSteps] =
            { "4 bars", "3 bars", "2 bars", "1.5 bars", "1 bar", "1/2d", "1/2", "1/4d", "1/4",
              "1/8d", "1/8", "1/16d", "1/16", "1/32d", "1/32", "1/64d", "1/64" };

        return names[std::min(gridSteps - 1, std::max(0, index))];
    }

    inline double quartersToMs(double quarters, double bpm) noexcept
    {
        return quarters * 60000.0 / std::max(1.0, bpm);
    }

    //==========================================================================
    // MS mode

    // Knob 0 is 8000 ms, 0.5 is 500 ms, 1 is 31.25 ms. Four octaves each side.
    inline double gridMsFromKnob(double knob) noexcept
    {
        const double p = 2.0 * std::min(1.0, std::max(0.0, knob)) - 1.0;
        return referenceMs * std::pow(16.0, -p);
    }

    // A request longer than the maximum folds down by octaves until it fits.
    inline double foldDelayMs(double ms, double maximumMs = maxDelayMs) noexcept
    {
        while (ms > maximumMs)
            ms *= 0.5;

        return ms;
    }

    // The delay time for the current settings, in milliseconds.
    inline double delayMs(bool syncMode, double knob, double bpm, int numerator, int denominator) noexcept
    {
        const double ms = syncMode
            ? quartersToMs(gridLengthQuarters(gridIndexFromKnob(knob), barQuarters(numerator, denominator)), bpm)
            : gridMsFromKnob(knob);

        return foldDelayMs(ms);
    }

    //==========================================================================
    // Boundaries (used by Loop and Hold from Stage 4)

    // The next Grid boundary at or after a position, in quarter notes. A position exactly on a boundary
    // returns that boundary, so a press on the beat starts at once.
    inline double nextBoundary(double ppq, double lengthQuarters) noexcept
    {
        const double steps = ppq / lengthQuarters;
        const double rounded = std::round(steps);

        // Positions within a billionth of a boundary count as on it.
        if (std::abs(steps - rounded) < 1.0e-9)
            return rounded * lengthQuarters;

        return std::ceil(steps) * lengthQuarters;
    }

    inline double quartersToSamples(double quarters, double bpm, double sampleRate) noexcept
    {
        return quarters * 60.0 / std::max(1.0, bpm) * sampleRate;
    }

    //==========================================================================
    // What the host told us, or nothing.
    struct HostInfo
    {
        bool hasTempo = false;
        double bpm = fallbackBpm;
        bool hasTimeSignature = false;
        int numerator = 4;
        int denominator = 4;
        bool hasPosition = false;
        double ppq = 0.0;
        bool playing = false;
    };

    // One value set per block.
    struct BlockTime
    {
        double bpm = fallbackBpm;
        int numerator = 4;
        int denominator = 4;
        double ppqStart = 0.0;
        bool followingHost = false;     // false when the internal clock supplied the position
    };

    // Reads the host once per block. When the host is stopped, or gives no position, an internal clock runs
    // at the last known tempo (120 BPM if there never was one), so Loop and Hold still work.
    class HostClock
    {
    public:
        void prepare(double newSampleRate) noexcept
        {
            sampleRate = newSampleRate;
            reset();
        }

        void reset() noexcept
        {
            internalPpq = 0.0;
            lastBpm = fallbackBpm;
            lastNumerator = 4;
            lastDenominator = 4;
        }

        BlockTime begin(const HostInfo& host) noexcept
        {
            if (host.hasTempo && host.bpm > 1.0)
                lastBpm = host.bpm;

            if (host.hasTimeSignature && host.numerator > 0 && host.denominator > 0)
            {
                lastNumerator = host.numerator;
                lastDenominator = host.denominator;
            }

            BlockTime time;
            time.bpm = lastBpm;
            time.numerator = lastNumerator;
            time.denominator = lastDenominator;

            if (host.playing && host.hasPosition)
            {
                internalPpq = host.ppq;
                time.followingHost = true;
            }

            time.ppqStart = internalPpq;
            return time;
        }

        // Call after each block with its length.
        void end(int numSamples) noexcept
        {
            internalPpq += static_cast<double>(numSamples) / sampleRate * lastBpm / 60.0;
        }

        double position() const noexcept { return internalPpq; }

    private:
        double sampleRate = 48000.0;
        double internalPpq = 0.0;
        double lastBpm = fallbackBpm;
        int lastNumerator = 4;
        int lastDenominator = 4;
    };
}
