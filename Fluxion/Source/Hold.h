#pragma once

// HOLD: a second capture layer. A running ring records the chosen source all the time. Pressing Hold freezes
// the ring and repeats the last Grid division of it, so the repeat starts at once (a retroactive capture). The
// division is fixed when Hold is pressed and kept until it is released. Pressing again releases it: the repeat
// fades out over 50 ms and the ring starts recording again.
//
//   Source      Pre (the input), Post (the delay's output) or Loop (the loop's playback before its volume).
//   Volume      the repeat's level, like the Loop's.
//   Hold Length how much of the captured division repeats. 100% is all of it, and the window shortens on a
//               logarithmic curve down to 1 ms. The window is the most recent part of the capture. The capture
//               itself is never changed, so turning the knob back restores the sound. Each repeat crossfades
//               into the audio just before the window over 10% of the window (at least 0.5 ms), so the seam
//               has no click. Very short windows are granular or pitched textures.
//
// Like the Loop, the repeat goes through CHARACTER's analogue side and DIFFUSE (LayerStage.h), and is off with
// both at 12 o'clock, so the repeat is then the recording exactly. If less than a division of audio has been
// recorded since the last release (or since a source change), the capture is that shorter piece.
//
// This file uses only the C++ standard library.

#include "LayerStage.h"

namespace fluxion
{
    class HoldEngine
    {
    public:
        enum class State { Idle = 0, Holding, Releasing };

        struct Controls
        {
            double length = 1.0;        // 0 to 1
            double volume = 1.0;        // linear gain
            int source = 0;             // 0 Pre, 1 Post, 2 Loop
            double character = 0.0;     // -1 to +1
            double diffuse = 0.0;       // -1 to +1
        };

        void prepare(double newSampleRate, double maxSeconds)
        {
            sampleRate = newSampleRate;
            capacity = static_cast<long>(maxSeconds * sampleRate);
            ringLeft.assign(static_cast<size_t>(capacity), 0.0f);
            ringRight.assign(static_cast<size_t>(capacity), 0.0f);

            stage.prepare(sampleRate);
            latency = stage.latency();

            minimumWindow = std::max<long>(16, static_cast<long>(0.001 * sampleRate));
            minimumFade = std::max<long>(4, static_cast<long>(0.0005 * sampleRate));
            fadeInStep = 1.0 / (0.002 * sampleRate);
            fadeOutStep = 1.0 / (0.05 * sampleRate);

            const double controlRate = sampleRate / controlInterval;
            volumeSmoother.prepare(0.02, sampleRate);
            windowSmoother.prepare(0.03, controlRate);
            characterSmoother.prepare(0.04, controlRate);
            diffuseSmoother.prepare(0.04, controlRate);
            stageMixSmoother.prepare(0.01, sampleRate);

            reset();
        }

        void reset() noexcept
        {
            state = State::Idle;
            writePosition = 0;
            validBehind = 0;
            freezeEnd = 0;
            captured = 0;
            window = 1;
            position = 0;
            fadeGain = 0.0;
            counter = 0;
            stageOn = false;
            stageMixSmoother.snap(0.0);
            windowSmoother.snap(0.0);
            volumeSmoother.snap(controls.volume);
            characterSmoother.snap(controls.character);
            diffuseSmoother.snap(controls.diffuse);
            lastSource = controls.source;
            stage.reset();
            std::fill(ringLeft.begin(), ringLeft.end(), 0.0f);
            std::fill(ringRight.begin(), ringRight.end(), 0.0f);
        }

        void setControls(const Controls& newControls) noexcept
        {
            controls = newControls;

            // Audio from another source is not a continuation of what is in the ring.
            if (controls.source != lastSource)
            {
                validBehind = 0;
                lastSource = controls.source;
            }
        }

        // Captures the last lengthSamples of the ring (or less, if less has been recorded) and starts repeating.
        void press(long lengthSamples) noexcept
        {
            if (state == State::Holding)
                return;

            const long length = std::min({ lengthSamples, validBehind, capacity - 2 * minimumWindow });

            if (length < minimumWindow)
                return;

            captured = length;
            freezeEnd = writePosition;
            position = 0;

            // The window starts at the length Hold Length asks for, so pressing never swoops.
            window = windowFor(controls.length, captured, minimumWindow);
            windowSmoother.snap(std::log(static_cast<double>(window)));
            counter = 0;
            stageOn = false;
            stageMixSmoother.snap(0.0);
            stage.reset();

            // From a release in progress the level carries on upwards, so there is no step.
            if (state == State::Idle)
                fadeGain = 0.0;

            state = State::Holding;
        }

        void release() noexcept
        {
            if (state == State::Holding)
            {
                state = State::Releasing;
                validBehind = 0;            // recording resumes at the frozen point: nothing behind it follows on
            }
        }

        State getState() const noexcept { return state; }
        long capturedLength() const noexcept { return captured; }
        long windowLength() const noexcept { return window; }
        long recordedBehind() const noexcept { return validBehind; }

        //======================================================================
        // One stereo sample. The three sources are all given; the chosen one is recorded.
        void process(float preLeft, float preRight, float postLeft, float postRight, float loopLeft, float loopRight,
                     float& outLeft, float& outRight) noexcept
        {
            outLeft = outRight = 0.0f;

            // Record, unless frozen.
            if (state != State::Holding)
            {
                const int s = controls.source;
                ringLeft[static_cast<size_t>(writePosition)] = s == 0 ? preLeft : (s == 1 ? postLeft : loopLeft);
                ringRight[static_cast<size_t>(writePosition)] = s == 0 ? preRight : (s == 1 ? postRight : loopRight);

                if (++writePosition >= capacity)
                    writePosition = 0;

                validBehind = std::min(validBehind + 1, capacity);
            }

            if (state == State::Idle)
                return;

            if (counter == 0)
                updateControls();

            counter = (counter + 1) % controlInterval;

            float left = windowSample(ringLeft, position);
            float right = windowSample(ringRight, position);

            const double mix = stageMixSmoother.next(stageOn ? 1.0 : 0.0);

            if (stageOn || mix > 1.0e-4)
            {
                const float stageLeft = stage.process(0, left);
                const float stageRight = stage.process(1, right);
                left = static_cast<float>(left * (1.0 - mix) + stageLeft * mix);
                right = static_cast<float>(right * (1.0 - mix) + stageRight * mix);
            }

            const float gain = static_cast<float>(fadeGain * volumeSmoother.next(controls.volume));
            outLeft = left * gain;
            outRight = right * gain;

            if (++position >= window)
                position = 0;

            if (state == State::Holding)
            {
                fadeGain = std::min(1.0, fadeGain + fadeInStep);
            }
            else
            {
                fadeGain -= fadeOutStep;

                if (fadeGain <= 0.0)
                {
                    fadeGain = 0.0;
                    state = State::Idle;
                    stageOn = false;
                }
            }
        }

        // The window length for a Hold Length knob and a captured length, in samples. Geometric: the full length at
        // 100%, one millisecond at 0%.
        static long windowFor(double knob, long capturedLength, long minimum) noexcept
        {
            const double x = std::min(1.0, std::max(0.0, knob));
            const double lo = static_cast<double>(std::min(minimum, capturedLength));
            const double hi = static_cast<double>(capturedLength);
            return std::max<long>(1, std::lround(std::exp(x * std::log(hi) + (1.0 - x) * std::log(lo))));
        }

    private:
        static constexpr int controlInterval = 16;

        struct SimpleSmoother
        {
            double value = 0.0, alpha = 0.01;
            void prepare(double seconds, double rate) noexcept { alpha = 1.0 - std::exp(-1.0 / (seconds * rate)); }
            void snap(double v) noexcept { value = v; }

            double next(double target) noexcept
            {
                value += alpha * (target - value);

                if (std::abs(target - value) < 1.0e-9)
                    value = target;

                return value;
            }
        };

        long ringIndex(long index) const noexcept
        {
            long i = index % capacity;
            return i < 0 ? i + capacity : i;
        }

        // The repeat at a position in the window, with the seam crossfade.
        float windowSample(const std::vector<float>& ring, long q) const noexcept
        {
            const long start = freezeEnd - window;
            const long fade = std::min(window / 2, std::max(minimumFade, window / 10));
            const float x = ring[static_cast<size_t>(ringIndex(start + q))];

            if (q < window - fade)
                return x;

            // Into the audio just before the window, so the next repeat joins on without a step.
            const double a = static_cast<double>(q - (window - fade) + 1) / static_cast<double>(fade);
            const float y = ring[static_cast<size_t>(ringIndex(start + q - window))];
            return static_cast<float>(x * (1.0 - a) + y * a);
        }

        void updateControls() noexcept
        {
            // The window follows Hold Length smoothly, so turning the knob slides rather than steps.
            const double target = std::log(static_cast<double>(windowFor(controls.length, captured, minimumWindow)));
            double smoothed = windowSmoother.next(target);

            // Within a hundredth of a percent of the target counts as there, so a window at rest is exactly its length.
            if (std::abs(smoothed - target) < 1.0e-4)
            {
                smoothed = target;
                windowSmoother.snap(target);
            }

            const long newWindow = std::max<long>(1, std::lround(std::exp(smoothed)));

            window = std::min(newWindow, captured);

            if (position >= window)
                position %= window;

            characterSmoother.next(controls.character);
            diffuseSmoother.next(controls.diffuse);

            const double a = std::max(0.0, characterSmoother.value);
            const double d = diffuseSmoother.value;

            if (LayerStage::wanted(a, d) && ! stageOn)
            {
                // Switching on: feed the stage the audio that leads up to this point of the repeat.
                stage.reset();
                stage.setParameters(a, d);

                for (long i = latency; i >= 1; --i)
                {
                    const long q = ((position - i) % window + window) % window;
                    stage.process(0, windowSample(ringLeft, q));
                    stage.process(1, windowSample(ringRight, q));
                }

                stageOn = true;
            }
            else if (! LayerStage::wanted(a, d) && stageOn)
            {
                stageOn = false;
            }

            if (stageOn || stageMixSmoother.value > 1.0e-4)
                stage.setParameters(a, d);
        }

        double sampleRate = 48000.0;
        long capacity = 0;
        std::vector<float> ringLeft, ringRight;

        State state = State::Idle;
        Controls controls;
        int lastSource = 0;
        long writePosition = 0;
        long validBehind = 0;
        long freezeEnd = 0;
        long captured = 0;
        long window = 1;
        long position = 0;
        long latency = 0;
        long minimumWindow = 48, minimumFade = 24;
        double fadeGain = 0.0, fadeInStep = 0.01, fadeOutStep = 0.0004;
        int counter = 0;
        bool stageOn = false;

        SimpleSmoother volumeSmoother, windowSmoother, characterSmoother, diffuseSmoother, stageMixSmoother;
        LayerStage stage;
    };
}
