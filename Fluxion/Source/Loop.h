#pragma once

// LOOP: an independent capture and playback layer. It records either the incoming signal (Pre) or the main
// delay's output (Post), and plays the result back through its own processing as a third layer in the wet bus.
//
// Capture is quantised to the Grid, the way a DAW quantises clip launching. ON schedules the start at the next
// Grid boundary, OFF schedules the end at the next one after that, and playback begins at once. With no OFF the
// capture ends at four bars. This file holds the state machine, the buffer and the playback. Which sample a
// boundary falls on is decided outside (PluginProcessor.cpp), so this class does not know about tempo.
//
//   Idle            nothing recorded, or cleared
//   StartScheduled  ON pressed. Waiting for the next boundary. If a loop is playing it keeps playing until then.
//   Recording       writing audio
//   StopScheduled   OFF pressed. Recording until the next boundary.
//   Playback        the loop is playing
//
// Pressing ON during playback schedules a replacement capture at the next boundary. CLEAR stops playback
// (a 20 ms fade) and returns to Idle from any state.
//
// Playback goes through CHARACTER's analogue side and DIFFUSE, the same stages the delay chains use, and
// the result is also written back into the buffer by the amount of LOOP FEEDBACK:
//     buffer = old x (1 - feedback) + processed x feedback
// At 0% the buffer is never changed. With the stages at 12 o'clock the playback is the recording, exactly.
//
// This file uses only the C++ standard library.

#include "Chains.h"
#include "Delay.h"
#include "Diffuse.h"
#include "LayerStage.h"

namespace fluxion
{
    class LoopEngine
    {
    public:
        enum class State { Idle = 0, StartScheduled, Recording, StopScheduled, Playback };

        struct Controls
        {
            double volume = 1.0;        // linear gain
            double feedback = 0.0;      // 0 to 1
            double character = 0.0;     // -1 (left end) to +1 (right end)
            double diffuse = 0.0;       // -1 to +1
        };

        void prepare(double newSampleRate, double maxSeconds)
        {
            sampleRate = newSampleRate;
            capacity = static_cast<long>(maxSeconds * sampleRate);
            bufferLeft.assign(static_cast<size_t>(capacity), 0.0f);
            bufferRight.assign(static_cast<size_t>(capacity), 0.0f);

            stage.prepare(sampleRate);
            latency = stage.latency();

            const double controlRate = sampleRate / controlInterval;
            volumeSmoother.prepare(0.02, sampleRate);
            feedbackSmoother.prepare(0.03, sampleRate);
            characterSmoother.prepare(0.04, controlRate);
            diffuseSmoother.prepare(0.04, controlRate);
            stageMixSmoother.prepare(0.01, sampleRate);
            fadeStep = 1.0 / (0.02 * sampleRate);
            quickFadeStep = 1.0 / (0.001 * sampleRate);

            reset();
        }

        void reset() noexcept
        {
            state = State::Idle;
            length = 0;
            writeCount = 0;
            playPosition = 0;
            playing = false;
            fadeGain = 1.0;
            fadeRate = 0.0;
            replacing = false;
            counter = 0;
            stageOn = false;
            stageMixSmoother.snap(0.0);
            volumeSmoother.snap(controls.volume);
            feedbackSmoother.snap(controls.feedback);
            characterSmoother.snap(controls.character);
            diffuseSmoother.snap(controls.diffuse);
            stage.reset();
            std::fill(bufferLeft.begin(), bufferLeft.end(), 0.0f);
            std::fill(bufferRight.begin(), bufferRight.end(), 0.0f);
        }

        // Once per block.
        void setControls(const Controls& newControls, long newLimitSamples) noexcept
        {
            controls = newControls;
            limitSamples = std::min(capacity, std::max<long>(1, newLimitSamples));
        }

        //======================================================================
        // The buttons.

        void pressOn() noexcept
        {
            if (state == State::Idle || state == State::Playback)
                state = State::StartScheduled;
        }

        // OFF during Recording schedules the end. OFF while a start is still waiting cancels it.
        void pressOff() noexcept
        {
            if (state == State::Recording)
                state = State::StopScheduled;
            else if (state == State::StartScheduled)
                state = length > 0 && playing ? State::Playback : State::Idle;
        }

        void clear() noexcept
        {
            if (state == State::Recording || state == State::StopScheduled || ! playing)
            {
                playing = false;
                length = 0;
                writeCount = 0;
            }
            else
            {
                fadeRate = fadeStep;             // playing: fade out over 20 ms, then stop
                clearing = true;
            }

            state = State::Idle;
            replacing = false;
        }

        // The playback before the volume, for the Hold's Loop source. Zero when nothing is playing.
        float rawLeft() const noexcept { return lastRawLeft; }
        float rawRight() const noexcept { return lastRawRight; }

        State getState() const noexcept { return state; }
        bool isPlaying() const noexcept { return playing; }
        long loopLength() const noexcept { return length; }
        long playbackPosition() const noexcept { return playPosition; }
        long recordedSamples() const noexcept { return writeCount; }

        // What the processor must schedule: a boundary for the start, or for the stop.
        enum class Wanted { Nothing, Start, Stop };

        Wanted wanted() const noexcept
        {
            if (state == State::StartScheduled) return Wanted::Start;
            if (state == State::StopScheduled) return Wanted::Stop;
            return Wanted::Nothing;
        }

        //======================================================================
        // One stereo sample. boundary is true when the scheduled Grid boundary falls on this sample.
        // The loop's output is added to the wet signal by the caller.
        void process(float sourceLeft, float sourceRight, bool boundary, float& outLeft, float& outRight) noexcept
        {
            outLeft = outRight = 0.0f;
            lastRawLeft = lastRawRight = 0.0f;

            if (boundary)
            {
                if (state == State::StartScheduled)
                    startRecording();
                else if (state == State::StopScheduled)
                    finishRecording();
            }

            if (state == State::Recording || state == State::StopScheduled)
            {
                const long limit = std::min(limitSamples, capacity);

                if (writeCount >= limit)
                {
                    finishRecording();
                }
                else
                {
                    bufferLeft[static_cast<size_t>(writeCount)] = sourceLeft;
                    bufferRight[static_cast<size_t>(writeCount)] = sourceRight;
                    ++writeCount;
                }
            }

            if (! playing)
                return;

            // Control values, every 16 samples.
            if (counter == 0)
                updateStages();

            counter = (counter + 1) % controlInterval;

            const long slot = playPosition;
            float rawLeft = bufferLeft[static_cast<size_t>(slot)];
            float rawRight = bufferRight[static_cast<size_t>(slot)];

            float processedLeft = rawLeft, processedRight = rawRight;

            const double mix = stageMixSmoother.next(stageOn ? 1.0 : 0.0);

            if (stageOn || mix > 1.0e-4)
            {
                // The stages read ahead by their own latency, so their output lines up with the slot.
                const long ahead = (slot + lookahead) % length;
                const float readLeft = bufferLeft[static_cast<size_t>(ahead)];
                const float readRight = bufferRight[static_cast<size_t>(ahead)];

                float stageLeft = stage.process(0, readLeft);
                float stageRight = stage.process(1, readRight);

                processedLeft = static_cast<float>(rawLeft * (1.0 - mix) + stageLeft * mix);
                processedRight = static_cast<float>(rawRight * (1.0 - mix) + stageRight * mix);
            }

            // Written back by the amount of feedback. Ping-pong (CHARACTER to the left) swaps the sides a little
            // on each pass.
            const double feedback = feedbackSmoother.next(controls.feedback);

            if (feedback > 1.0e-6)
            {
                const double cross = characterSmoother.value < 0.0 ? -characterSmoother.value : 0.0;
                const float keep = static_cast<float>(1.0 - cross);
                const float swap = static_cast<float>(cross);

                const float writeLeft = softClip(keep * processedLeft + swap * processedRight);
                const float writeRight = softClip(keep * processedRight + swap * processedLeft);

                const float f = static_cast<float>(feedback);
                bufferLeft[static_cast<size_t>(slot)] = rawLeft * (1.0f - f) + writeLeft * f;
                bufferRight[static_cast<size_t>(slot)] = rawRight * (1.0f - f) + writeRight * f;
            }

            lastRawLeft = processedLeft;
            lastRawRight = processedRight;

            // Output: level, and a fade for clear and replace.
            const float gain = static_cast<float>(volumeSmoother.next(controls.volume) * fadeGain);

            outLeft = processedLeft * gain;
            outRight = processedRight * gain;

            if (fadeRate > 0.0)
            {
                fadeGain -= fadeRate;

                if (fadeGain <= 0.0)
                {
                    fadeGain = 1.0;
                    fadeRate = 0.0;
                    playing = false;
                    stageOn = false;
                    stageMixSmoother.snap(0.0);

                    // The old loop has gone, whether it was cleared or is being replaced.
                    if (clearing || replacing)
                        length = 0;

                    clearing = false;
                }
            }

            if (++playPosition >= length)
                playPosition = 0;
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

        void startRecording() noexcept
        {
            // A loop that is playing stops now, with a 1 ms fade. The recording writes from slot 0, so the new
            // loop replaces the old one.
            if (playing)
            {
                fadeRate = quickFadeStep;
                replacing = true;
            }

            writeCount = 0;
            state = State::Recording;
        }

        void finishRecording() noexcept
        {
            length = writeCount;
            replacing = false;
            clearing = false;

            if (length < 16)
            {
                // Too short to be a loop. (Short loops are fine: the stages read ahead round the loop.)
                length = 0;
                playing = false;
                state = State::Idle;
                return;
            }

            playPosition = 0;
            playing = true;
            fadeGain = 1.0;
            fadeRate = 0.0;
            clearing = false;
            lookahead = latency;
            counter = 0;
            stageOn = false;
            stageMixSmoother.snap(0.0);
            state = State::Playback;
        }

        // The processing for the loop is on when CHARACTER is to the right or DIFFUSE is off centre.
        void updateStages() noexcept
        {
            characterSmoother.next(controls.character);
            diffuseSmoother.next(controls.diffuse);

            const double a = std::max(0.0, characterSmoother.value);
            const double d = diffuseSmoother.value;
            const bool wanted = LayerStage::wanted(a, d);

            if (wanted && ! stageOn)
            {
                // Switching on: feed the stages the L samples that lead up to the slot, so the first output is right.
                stage.reset();
                stage.setParameters(a, d);

                for (long i = 0; i < latency; ++i)
                {
                    const long ahead = (playPosition + i) % length;
                    stage.process(0, bufferLeft[static_cast<size_t>(ahead)]);
                    stage.process(1, bufferRight[static_cast<size_t>(ahead)]);
                }

                stageOn = true;
            }
            else if (! wanted && stageOn)
            {
                stageOn = false;        // the mix fades the stages out over 10 ms
            }

            if (stageOn || stageMixSmoother.value > 1.0e-4)
                stage.setParameters(a, d);
        }

        double sampleRate = 48000.0;
        long capacity = 0;
        float lastRawLeft = 0.0f, lastRawRight = 0.0f;
        std::vector<float> bufferLeft, bufferRight;

        State state = State::Idle;
        Controls controls;
        long limitSamples = 1;
        long length = 0;
        long writeCount = 0;
        long playPosition = 0;
        long latency = 0;
        long lookahead = 0;
        bool playing = false;
        bool replacing = false;
        bool clearing = false;
        bool stageOn = false;
        int counter = 0;

        double fadeGain = 1.0, fadeRate = 0.0, fadeStep = 0.001, quickFadeStep = 0.02;

        SimpleSmoother volumeSmoother, feedbackSmoother, characterSmoother, diffuseSmoother, stageMixSmoother;

        LayerStage stage;
    };
}
