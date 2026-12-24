#pragma once

// GATE: a rhythmic gate on the wet signal, one cycle per Grid division, locked to the host position.
//
//   12 o'clock:  fully open. The gain is exactly 1.
//   left:        a square gate. Open for the first half of each cycle, closed for the second half.
//   right:       smooth, sine-like movement. Full open at the start of the cycle, lowest at the middle.
//
// Depth rises with distance from 12 o'clock (about 10% at a quarter of the travel, 100% at the ends), so the
// two sides only differ in shape. Square edges are smoothed over 2 ms. The dry signal is never gated.
// This file uses only the C++ standard library.

#include <algorithm>
#include <cmath>

namespace fluxion
{
    class Gate
    {
    public:
        void prepare(double newSampleRate) noexcept
        {
            sampleRate = newSampleRate;
            edgeAlpha = 1.0 - std::exp(-1.0 / (0.002 * sampleRate));
            depthAlpha = 1.0 - std::exp(-1.0 / (0.02 * sampleRate));
            reset();
        }

        void reset() noexcept
        {
            phase = 0.0;
            shaped = 1.0;
            depth = 0.0;
        }

        // Knob 0 to 1 to depth 0 to 1. About 10% at 25% of the travel (the exponent is 1.65).
        static double depthFromKnob(double knob) noexcept
        {
            const double d = std::min(1.0, std::abs(2.0 * std::min(1.0, std::max(0.0, knob)) - 1.0));
            return std::pow(d, 1.65);
        }

        // Once per block. When setPhase is true the cycle is locked to phaseStart (0 to 1); otherwise it carries
        // on from where it was (MS mode). increment is the cycle fraction per sample.
        void setBlock(bool setPhase, double phaseStart, double increment, double knob) noexcept
        {
            if (setPhase)
                phase = phaseStart - std::floor(phaseStart);

            phaseIncrement = increment;
            depthTarget = depthFromKnob(knob);
            square = knob < 0.5;
        }

        // The gain for the next sample, 0 to 1.
        float next() noexcept
        {
            depth += depthAlpha * (depthTarget - depth);

            if (std::abs(depthTarget - depth) < 1.0e-9)
                depth = depthTarget;

            // A phase that lands exactly on an edge (a cycle of a whole number of samples) must fall the same way
            // whatever the block size, so it is nudged by a billionth of a cycle, far above any rounding.
            double edgePhase = phase + 1.0e-9;
            edgePhase -= std::floor(edgePhase);

            const double open = square ? (edgePhase < 0.5 ? 1.0 : 0.0)
                                       : 0.5 + 0.5 * std::cos(6.283185307179586 * edgePhase);

            shaped += edgeAlpha * (open - shaped);

            phase += phaseIncrement;
            phase -= std::floor(phase);

            return static_cast<float>(1.0 - depth * (1.0 - shaped));
        }

        double currentDepth() const noexcept { return depth; }

    private:
        double sampleRate = 48000.0;
        double edgeAlpha = 0.01, depthAlpha = 0.001;
        double phase = 0.0, phaseIncrement = 0.0;
        double shaped = 1.0;
        double depth = 0.0, depthTarget = 0.0;
        bool square = true;
    };
}
