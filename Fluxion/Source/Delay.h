#pragma once

// Stage 1 delay: one stereo delay with a safe feedback path. Later stages replace the single delay with the
// five frequency chains, but the timing and the feedback safety below carry over.
//
// Timing changes (Grid step or Sync/MS switch) crossfade between two read heads over 80 ms, so a jump from
// 1/4 to 4 bars never slides pitch. Smooth changes (tempo changes, the knob in MS mode) glide with a 150 ms
// smoother and a slope limit of 0.5 samples per sample, so the read position never reverses.
//
// The crossfade is linear, not equal-power. Both heads read the same feedback line, so their signals are
// partly the same, and a linear fade keeps the loop gain at or below the feedback gain.
//
// This file uses only the C++ standard library.

#include "Diffuse.h"
#include "DspCommon.h"
#include "HostClock.h"
#include "Oversampler.h"

namespace fluxion
{
    //==========================================================================
    // Feedback gain from the ENERGY knob (0 to 1, 0.5 at 12 o'clock):
    // 0.10 at the left end, 0.45 at the centre, 0.95 at the right end. Hard cap 0.96.
    constexpr float feedbackCap = 0.96f;

    inline float energyToFeedback(float knob) noexcept
    {
        const float k = std::min(1.0f, std::max(0.0f, knob));
        const float gain = k < 0.5f ? 0.45f - 0.35f * (0.5f - k) * 2.0f
                                    : 0.45f + 0.50f * (k - 0.5f) * 2.0f;

        return std::min(feedbackCap, gain);
    }

    //==========================================================================
    // The analogue side of CHARACTER: tanh(drive x (x + asym x^2)) / drive, 2x oversampled so the harmonics
    // it makes do not fold back. Small signals pass at unity gain, so a tiny drive is a near-perfect bypass,
    // and the asymmetry adds even harmonics. Switched off, it is skipped completely.
    struct AnalogueStage
    {
        HalfBand oversampler;
        double drive = 0.0;
        double asymmetry = 0.0;
        bool active = false;

        void set(double newDrive, double newAsymmetry) noexcept
        {
            drive = newDrive;
            asymmetry = newAsymmetry;
            active = newDrive > 1.0e-6;
        }

        void reset() noexcept { oversampler.reset(); }

        static double shape(double x, double drive, double asymmetry) noexcept
        {
            return std::tanh(drive * (x + asymmetry * x * x)) / drive;
        }

        float process(float x) noexcept
        {
            double even, odd;
            oversampler.up(static_cast<double>(x), even, odd);
            even = shape(even, drive, asymmetry);
            odd = shape(odd, drive, asymmetry);
            return static_cast<float>(oversampler.down(even, odd));
        }
    };

    //==========================================================================
    // Everything the feedback signal passes through before it returns to the line: a one-pole low-pass (8 kHz),
    // a tanh saturator, a 15 Hz DC blocker, the soft clip, then the gain. With the gain below 1 and every
    // stage at or below unity, the loop gain stays below 1 at every frequency.
    struct FeedbackPath
    {
        OnePole lowPass;
        AnalogueStage analogue;
        DcBlocker dcBlocker;
        DiffuseStage diffuse;

        void prepare(double sampleRate)
        {
            lowPass.setCutoff(8000.0, sampleRate);
            dcBlocker.setCutoff(15.0, sampleRate);
            diffuse.prepare(sampleRate);
            reset();
        }

        void reset() noexcept
        {
            lowPass.reset();
            analogue.reset();
            dcBlocker.reset();
            diffuse.reset();
        }

        float process(float x, float gain) noexcept
        {
            float y = lowPass.process(x);
            y = std::tanh(1.5f * y) / 1.5f;

            if (analogue.active)
                y = analogue.process(y);

            y = dcBlocker.process(y);
            y = diffuse.process(y);
            y = softClip(y);
            return y * gain;
        }
    };

    //==========================================================================
    class StereoDelay
    {
    public:
        static constexpr double crossfadeSeconds = 0.08;
        static constexpr double glideSeconds = 0.15;
        static constexpr double maxSlope = 0.5;          // samples per sample

        void prepare(double newSampleRate)
        {
            sampleRate = newSampleRate;
            maxDelaySamples = maxDelayMs * 0.001 * sampleRate;

            left.prepare(static_cast<int>(maxDelaySamples) + 8);
            right.prepare(static_cast<int>(maxDelaySamples) + 8);

            glideAlpha = 1.0 - std::exp(-1.0 / (glideSeconds * sampleRate));
            fadeStep = static_cast<float>(1.0 / (crossfadeSeconds * sampleRate));

            feedbackLeft.prepare(sampleRate);
            feedbackRight.prepare(sampleRate);
            diffuseLatency = static_cast<double>(DiffuseStage::latencySamples(sampleRate));
            reset();
        }

        // Empties the line and forgets the timing, so the next target is taken as it comes.
        void reset()
        {
            left.clear();
            right.clear();
            feedbackLeft.reset();
            feedbackRight.reset();
            initialised = false;
            fading = false;
            fade = 0.0f;
            active = 0;
            modLeft = modRight = modTargetLeft = modTargetRight = 0.0;
            modStepLeft = modStepRight = 0.0;
            modRamp = 0;
        }

        // CHARACTER. cross is the share of each side's feedback that goes to the other side (0 to 1): at 1 the
        // repeats ping-pong and the input goes to the left only, as a mono sum. lowPassHz is the loop low-pass.
        // drive and asymmetry set the analogue saturation (drive 0 is off). At cross 0, 8000 Hz and drive 0
        // the delay behaves exactly as it did before CHARACTER existed.
        void setCharacter(double cross, double lowPassHz, double drive, double asymmetry) noexcept
        {
            crossAmount = static_cast<float>(std::min(1.0, std::max(0.0, cross)));

            feedbackLeft.lowPass.setCutoff(lowPassHz, sampleRate);
            feedbackRight.lowPass.setCutoff(lowPassHz, sampleRate);
            feedbackLeft.analogue.set(drive, asymmetry);
            feedbackRight.analogue.set(drive, asymmetry);
        }

        // DIFFUSE, knob position -1 to +1. At 0 the diffusers are plain delays.
        void setDiffuse(double position) noexcept
        {
            feedbackLeft.diffuse.set(position);
            feedbackRight.diffuse.set(position);
        }

        // WANDER. Balance multiplies each side's feedback (at most 1, so the loop never grows). The offsets
        // move each side's read position, in samples, ramping to the new value over rampSamples.
        void setBalance(float leftGain, float rightGain) noexcept
        {
            balanceLeft = leftGain;
            balanceRight = rightGain;
        }

        void setModulation(double offsetLeft, double offsetRight, int rampSamples) noexcept
        {
            const double ramp = static_cast<double>(std::max(1, rampSamples));
            modTargetLeft = offsetLeft;
            modTargetRight = offsetRight;
            modStepLeft = (offsetLeft - modLeft) / ramp;
            modStepRight = (offsetRight - modRight) / ramp;
            modRamp = std::max(1, rampSamples);
        }

        // A new delay time in samples. crossfade true for a step change, false for a smooth change.
        void setTarget(double samples, bool crossfade) noexcept
        {
            const double target = clampDelay(samples);

            if (! initialised)
            {
                current[0] = current[1] = goal[0] = goal[1] = target;
                initialised = true;
                return;
            }

            if (fading)
            {
                goal[1 - active] = target;      // the incoming head follows the new time
                return;
            }

            if (crossfade && std::abs(target - goal[active]) > 0.5)
            {
                const int incoming = 1 - active;
                current[incoming] = goal[incoming] = target;
                fade = 0.0f;
                fading = true;
                return;
            }

            goal[active] = target;
        }

        // One stereo sample. The feedback gain should be smoothed by the caller.
        void process(float inLeft, float inRight, float feedbackGain, float& wetLeft, float& wetRight) noexcept
        {
            // The two heads move towards their goals, with a slope limit.
            // The positions are doubles: in floats the steps near the end of a glide are smaller than the
            // spacing between numbers, and the delay would stop a few samples short of its target.
            for (int head = 0; head < 2; ++head)
            {
                double step = (goal[head] - current[head]) * glideAlpha;
                step = std::min(maxSlope, std::max(-maxSlope, step));

                if (std::abs(goal[head] - current[head]) < 1.0e-6)
                    current[head] = goal[head];
                else
                    current[head] += step;
            }

            // WANDER's offsets, ramped between control steps. A target of exactly 0 lands on exactly 0.
            if (modRamp > 0)
            {
                modLeft += modStepLeft;
                modRight += modStepRight;

                if (--modRamp == 0)
                {
                    modLeft = modTargetLeft;
                    modRight = modTargetRight;
                }
            }

            // The wet output is read at the delay time. The feedback is read earlier by the time the diffusers
            // hold the signal back (less if the delay is shorter than that), so the repeats still land on the
            // Grid: the loop is (delay - lag) + diffuser latency.
            const int a = active;
            float readLeft = left.read(readPosition(current[a], modLeft));
            float readRight = right.read(readPosition(current[a], modRight));
            const double lagA = std::min(diffuseLatency, std::max(0.0, current[a] - 4.0));
            float tapLeft = left.read(readPosition(current[a] - lagA, modLeft));
            float tapRight = right.read(readPosition(current[a] - lagA, modRight));

            if (fading)
            {
                const int b = 1 - a;
                const float mixIn = fade;
                const double lagB = std::min(diffuseLatency, std::max(0.0, current[b] - 4.0));

                readLeft = readLeft * (1.0f - mixIn) + left.read(readPosition(current[b], modLeft)) * mixIn;
                readRight = readRight * (1.0f - mixIn) + right.read(readPosition(current[b], modRight)) * mixIn;
                tapLeft = tapLeft * (1.0f - mixIn) + left.read(readPosition(current[b] - lagB, modLeft)) * mixIn;
                tapRight = tapRight * (1.0f - mixIn) + right.read(readPosition(current[b] - lagB, modRight)) * mixIn;

                fade += fadeStep;

                if (fade >= 1.0f)
                {
                    active = b;
                    fading = false;
                    fade = 0.0f;
                }
            }

            wetLeft = readLeft;
            wetRight = readRight;

            // The line takes the input plus the processed feedback of what it just read. With CHARACTER to the
            // left, each side's feedback moves across to the other, and the input moves to the left as a mono sum.
            const float feedbackL = feedbackLeft.process(tapLeft, feedbackGain * balanceLeft);
            const float feedbackR = feedbackRight.process(tapRight, feedbackGain * balanceRight);

            const float x = crossAmount;
            const float keep = 1.0f - x;

            const float inL = keep * inLeft + x * 0.5f * (inLeft + inRight);
            const float inR = keep * inRight;

            left.write(inL + keep * feedbackL + x * feedbackR);
            right.write(inR + keep * feedbackR + x * feedbackL);
        }

        // For the tests.
        double currentDelay(int head) const noexcept { return current[head]; }
        bool isFading() const noexcept { return fading; }
        int activeHead() const noexcept { return active; }

    private:
        float readPosition(double delay, double offset) const noexcept
        {
            return static_cast<float>(std::min(maxDelaySamples, std::max(2.0, delay + offset)));
        }

        double clampDelay(double samples) const noexcept
        {
            return std::min(maxDelaySamples, std::max(2.0, samples));
        }

        DelayLine left, right;
        FeedbackPath feedbackLeft, feedbackRight;

        double sampleRate = 48000.0;
        double maxDelaySamples = 768000.0;

        double current[2] { 24000.0, 24000.0 };
        double goal[2] { 24000.0, 24000.0 };
        int active = 0;
        bool fading = false;
        float fade = 0.0f;
        bool initialised = false;
        float crossAmount = 0.0f;
        double diffuseLatency = 0.0;
        float balanceLeft = 1.0f, balanceRight = 1.0f;
        double modLeft = 0.0, modRight = 0.0, modTargetLeft = 0.0, modTargetRight = 0.0;
        double modStepLeft = 0.0, modStepRight = 0.0;
        int modRamp = 0;

        double glideAlpha = 0.0001;
        float fadeStep = 0.0003f;
    };
}
