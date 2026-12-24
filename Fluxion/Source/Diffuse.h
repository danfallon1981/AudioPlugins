#pragma once

// DIFFUSE: frequency-dependent softening and spreading of the repeats. It sits inside each feedback path, so
// every repeat is a little more diffuse than the one before, and the first echo stays as it was. The same
// stage will be used for the Loop and Hold layers, so one control shapes all three.
//
// The signal is split at 400 Hz into a low band and a high band (Linkwitz-Riley, 4th order). Each band goes
// through two allpass diffusers, whose gain sets how far the band is spread.
//
//   left of 12 o'clock:   the low band is spread, and the high band is lowered by up to 1.5 dB, so the low
//                         end is warmer against crisp highs.
//   right of 12 o'clock:  the high band is spread and softened by a low-pass that slides from open to 2.5 kHz,
//                         while the low end stays tight.
//   12 o'clock:           both diffusers have a gain of 0, which makes them plain delays of the same length.
//
// Loop gain: the two LR4 bands add up in phase, so their sizes add up to exactly 1 at every frequency.
// The allpass diffusers keep each band's size, and the tilt and the low-pass can only lower it. The stage
// can therefore never have a gain above 1, so it cannot make a feedback loop unstable.
//
// Timing: the two diffusers hold the signal back by a fixed time (about 10 ms). The delay reads its feedback
// that much earlier (see Delay.h), so the repeats stay on the Grid.
//
// This file uses only the C++ standard library.

#include "DspCommon.h"

namespace fluxion
{
    constexpr double diffuseSplitHz = 400.0;
    constexpr double diffuseGainAtEnd = 0.7;         // allpass gain at the end of the knob
    constexpr double diffuseTiltDb = 2.0;            // high band lowered on the left
    constexpr double diffuseHighLowPassStartHz = 32000.0;     // above Nyquist: open
    constexpr double diffuseHighLowPassEndHz = 2500.0;

    // The two allpass delays, in seconds. Together they are the stage's fixed latency.
    constexpr double diffuseDelayOneSeconds = 0.0029;
    constexpr double diffuseDelayTwoSeconds = 0.0073;

    // Knob position -1 (left end) to +1 (right end) to how far each side is turned on, 0 to 1.
    struct DiffuseAmounts { double left; double right; };

    // The amounts rise a little faster than the knob (the power 0.8), so the middle of the travel is already
    // clearly diffuse. A tenth of the travel is 16% of the effect, half is 57%.
    inline DiffuseAmounts diffuseAmounts(double position) noexcept
    {
        const double p = std::min(1.0, std::max(-1.0, position));
        return { std::pow(std::max(0.0, -p), 0.8), std::pow(std::max(0.0, p), 0.8) };
    }

    //==========================================================================
    // Schroeder allpass: unit gain at every frequency. With a gain of 0 it is a plain delay of N samples.
    class Allpass
    {
    public:
        void prepare(int newLength)
        {
            length = std::max(1, newLength);
            memory.assign(static_cast<size_t>(length), 0.0f);
            index = 0;
        }

        void reset() noexcept { std::fill(memory.begin(), memory.end(), 0.0f); index = 0; }

        float process(float x, float gain) noexcept
        {
            const float old = memory[static_cast<size_t>(index)];
            const float written = x + gain * old;
            memory[static_cast<size_t>(index)] = written;

            if (++index >= length)
                index = 0;

            return -gain * written + old;
        }

    private:
        std::vector<float> memory;
        int length = 1;
        int index = 0;
    };

    //==========================================================================
    // A 2nd-order Butterworth section (Q = 1/sqrt 2) with low-pass and high-pass outputs. Two in a row are a
    // 4th-order Linkwitz-Riley filter.
    struct Butterworth2
    {
        double a1 = 0.0, a2 = 0.0, a3 = 0.0, k = 1.4142135623730951;
        double ic1 = 0.0, ic2 = 0.0;

        void set(double hz, double sampleRate) noexcept
        {
            const double g = std::tan(3.14159265358979323846 * std::min(hz, sampleRate * 0.45) / sampleRate);
            a1 = 1.0 / (1.0 + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
        }

        void reset() noexcept { ic1 = ic2 = 0.0; }

        // Returns the low-pass, and the high-pass through highOut.
        double process(double x, double& highOut) noexcept
        {
            const double v3 = x - ic2;
            const double v1 = a1 * ic1 + a2 * v3;
            const double v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0 * v1 - ic1;
            ic2 = 2.0 * v2 - ic2;

            highOut = x - k * v1 - v2;
            return v2;
        }
    };

    //==========================================================================
    class DiffuseStage
    {
    public:
        // The fixed latency of the stage in samples: both diffusers, at this sample rate.
        static int latencySamples(double sampleRate) noexcept
        {
            return delayOne(sampleRate) + delayTwo(sampleRate);
        }

        void prepare(double newSampleRate)
        {
            sampleRate = newSampleRate;

            lowCut.set(diffuseSplitHz, sampleRate);
            lowCut2.set(diffuseSplitHz, sampleRate);
            highCut2.set(diffuseSplitHz, sampleRate);

            lowAllpass[0].prepare(delayOne(sampleRate));
            lowAllpass[1].prepare(delayTwo(sampleRate));
            highAllpass[0].prepare(delayOne(sampleRate));
            highAllpass[1].prepare(delayTwo(sampleRate));

            set(0.0);
            reset();
        }

        void reset() noexcept
        {
            lowCut.reset(); lowCut2.reset(); highCut2.reset();
            lowAllpass[0].reset(); lowAllpass[1].reset();
            highAllpass[0].reset(); highAllpass[1].reset();
            highLowPass.reset();
        }

        // Knob position -1 to +1. Call at the control rate.
        void set(double position) noexcept
        {
            const DiffuseAmounts amount = diffuseAmounts(position);

            lowGain = static_cast<float>(diffuseGainAtEnd * amount.left);
            highGain = static_cast<float>(diffuseGainAtEnd * amount.right);
            tilt = static_cast<float>(std::pow(10.0, -diffuseTiltDb * amount.left / 20.0));

            // The low-pass is off exactly at 12 o'clock, and opens from there.
            if (amount.right <= 0.0)
            {
                highLowPass.a = 1.0f;
            }
            else
            {
                const double cutoff = diffuseHighLowPassStartHz
                    * std::pow(diffuseHighLowPassEndHz / diffuseHighLowPassStartHz, amount.right);
                highLowPass.setCutoff(cutoff, sampleRate);
            }
        }

        float process(float x) noexcept
        {
            // Split. The first section gives both the low-pass and the high-pass of the input. The second
            // section then filters each of them again, which makes both bands 4th-order.
            double firstHigh, unused, highSecond;
            const double firstLow = lowCut.process(static_cast<double>(x), firstHigh);
            const double lowDouble = lowCut2.process(firstLow, unused);
            highCut2.process(firstHigh, highSecond);

            float low = static_cast<float>(lowDouble);
            float high = static_cast<float>(highSecond);

            // Each band through its two diffusers. A gain of 0 leaves a plain delay.
            low = lowAllpass[1].process(lowAllpass[0].process(low, lowGain), lowGain);
            high = highAllpass[1].process(highAllpass[0].process(high, highGain), highGain);

            high = highLowPass.process(high) * tilt;

            return low + high;
        }

    private:
        static int delayOne(double sampleRate) noexcept { return static_cast<int>(std::lround(diffuseDelayOneSeconds * sampleRate)); }
        static int delayTwo(double sampleRate) noexcept { return static_cast<int>(std::lround(diffuseDelayTwoSeconds * sampleRate)); }

        double sampleRate = 48000.0;
        Butterworth2 lowCut, lowCut2, highCut2;
        Allpass lowAllpass[2], highAllpass[2];
        OnePole highLowPass;
        float lowGain = 0.0f, highGain = 0.0f, tilt = 1.0f;
    };
}
