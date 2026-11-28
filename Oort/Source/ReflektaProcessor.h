#pragma once

// Oort "reflekta" processor.
//
// Same idea as the dungeon: eight delay lines, a frequency shifter in the
// feedback path, FORM moving from distinct echoes to a dense wash. The
// difference is in the character. Each line has two allpass diffusers inside
// its loop, so echoes smear into a smooth cloud instead of ringing like metal.
// The sound is darker and the line lengths sit closer together.
//
// An audio-rate signal can also modulate the delay times. In algorithm A1B2
// this is the oscillator pair's modulator.
//
// This file uses only the C++ standard library, so it can be tested outside
// the plugin.

#include "DspCommon.h"

namespace oort
{
    class ReflektaProcessor
    {
    public:
        static constexpr std::size_t numLines = 8;

        void prepare(double newSampleRate)
        {
            sampleRate = newSampleRate;

            const int bufferSize =
                static_cast<int>(std::ceil(sampleRate * maxDelaySeconds)) + 16;

            maxLength = static_cast<float>(sampleRate * maxDelaySeconds);

            for (std::size_t i = 0; i < numLines; ++i)
            {
                lines[i].prepare(bufferSize);

                // Allpass lengths differ per line, in milliseconds.
                const double firstMs = 1.7 + 0.5 * static_cast<double>(i);
                const double secondMs = 3.7 + 0.9 * static_cast<double>(i);

                const int firstSamples =
                    static_cast<int>(std::round(firstMs * 0.001 * sampleRate));

                const int secondSamples =
                    static_cast<int>(std::round(secondMs * 0.001 * sampleRate));

                firstAllpass[i].prepare(firstSamples);
                secondAllpass[i].prepare(secondSamples);

                allpassTotal[i] = static_cast<float>(firstSamples + secondSamples);
            }

            const double twoPi = 6.283185307179586;

            lengthSlew = 1.0f - static_cast<float>(
                std::exp(-1.0 / (sampleRate * 0.08)));

            paramSlew = 1.0f - static_cast<float>(
                std::exp(-1.0 / (sampleRate * 0.03)));

            const double dampFrequency = std::min(5000.0, sampleRate * 0.4);
            dampCoefficient = static_cast<float>(
                std::exp(-twoPi * dampFrequency / sampleRate));

            dcCoefficient = static_cast<float>(1.0 - twoPi * 15.0 / sampleRate);

            for (std::size_t i = 0; i < numLines; ++i)
            {
                const double rate = 0.09 + 0.057 * static_cast<double>(i);
                lfoIncrement[i] = twoPi * rate / sampleRate;
                lfoPhase[i] = 0.7 * static_cast<double>(i);
            }

            reset();
        }

        void reset()
        {
            for (std::size_t i = 0; i < numLines; ++i)
            {
                lines[i].clear();
                firstAllpass[i].clear();
                secondAllpass[i].clear();
                shifters[i].reset();
            }

            damp.fill(0.0f);
            dcInput.fill(0.0f);
            dcOutput.fill(0.0f);
            shiftPhase = 0.0;
            needsSnap = true;
        }

        // Call once per block, or more often.
        void setParameters(const ProcessorParams& params) noexcept
        {
            targetForm = params.form;
            targetFeed = params.feed;
            targetCell = params.cell;
            targetAudioMod = params.audioMod;

            // TIME scales every line: about 4 ms up to 1 second.
            const float timeMs = 4.0f * std::exp2(8.0f * params.time);
            const float baseLength =
                timeMs * 0.001f * static_cast<float>(sampleRate);

            const float seedPosition = params.seed * 40.0f;
            const int seedIndex = static_cast<int>(seedPosition);
            const float fraction = seedPosition - static_cast<float>(seedIndex);
            const float eased = fraction * fraction * (3.0f - 2.0f * fraction);

            for (std::size_t i = 0; i < numLines; ++i)
            {
                const float a = seedPattern(seedIndex, static_cast<int>(i));
                const float b = seedPattern(seedIndex + 1, static_cast<int>(i));
                const float pattern = a + (b - a) * eased;

                const float spread =
                    1.0f + (lineRatios[i] - 1.0f) * params.form;

                const float seedFactor = 1.0f + 0.5f * (2.0f * pattern - 1.0f);

                targetLength[i] = std::clamp(
                    baseLength * spread * seedFactor,
                    64.0f,
                    maxLength - 64.0f);
            }

            if (needsSnap)
            {
                lengths = targetLength;
                formSmoothed = targetForm;
                feedSmoothed = targetFeed;
                cellSmoothed = targetCell;
                audioModSmoothed = targetAudioMod;
                needsSnap = false;
            }
        }

        // audioMod is a signal between -1 and 1 that moves the delay times.
        void processSample(float inputLeft, float inputRight, float audioMod,
                           float& outputLeft, float& outputRight) noexcept
        {
            const double twoPi = 6.283185307179586;

            formSmoothed += paramSlew * (targetForm - formSmoothed);
            feedSmoothed += paramSlew * (targetFeed - feedSmoothed);
            cellSmoothed += paramSlew * (targetCell - cellSmoothed);
            audioModSmoothed += paramSlew * (targetAudioMod - audioModSmoothed);

            // FEED: noon is no feedback. Either side adds feedback.
            // Counter-clockwise feeds back the shifted signal on its own.
            // Clockwise mixes it half and half with the unshifted signal.
            const float feedBipolar = 2.0f * feedSmoothed - 1.0f;
            const float feedback =
                0.97f * std::pow(std::abs(feedBipolar), 0.75f);
            const float rawShare = feedBipolar > 0.0f ? 0.5f : 0.0f;

            // CELL: noon is no shift, up to 1000 Hz either way.
            const float shiftBipolar = 2.0f * cellSmoothed - 1.0f;
            const float shiftHz =
                1000.0f * shiftBipolar * shiftBipolar * shiftBipolar;

            shiftPhase += twoPi * static_cast<double>(shiftHz) / sampleRate;

            if (shiftPhase > twoPi)
                shiftPhase -= twoPi;
            else if (shiftPhase < -twoPi)
                shiftPhase += twoPi;

            const float shiftCos = static_cast<float>(std::cos(shiftPhase));
            const float shiftSin = static_cast<float>(std::sin(shiftPhase));

            const float rate = static_cast<float>(sampleRate);

            // Slow wander that grows with FORM, plus the audio-rate signal.
            const float slowDepth = formSmoothed * 0.002f * rate;
            const float audioDepth =
                audioModSmoothed * audioModSmoothed * 0.002f * rate;

            // The allpass diffusers fade in with FORM.
            const float diffusion = 0.72f * formSmoothed;

            const float minimumMain = 0.004f * rate;

            float sumEven = 0.0f;
            float sumOdd = 0.0f;
            std::array<float, numLines> feedbackSignal {};

            for (std::size_t i = 0; i < numLines; ++i)
            {
                lengths[i] += lengthSlew * (targetLength[i] - lengths[i]);

                lfoPhase[i] += lfoIncrement[i];

                if (lfoPhase[i] > twoPi)
                    lfoPhase[i] -= twoPi;

                // The allpasses are part of the loop, so the main delay is
                // what is left of the line length.
                const float mainDelay =
                    std::max(lengths[i] - allpassTotal[i], minimumMain);

                const float delay = std::clamp(
                    mainDelay
                        + slowDepth * static_cast<float>(std::sin(lfoPhase[i]))
                        + audioDepth * audioMod,
                    4.0f,
                    maxLength);

                const float delayed = lines[i].read(delay);

                const float diffused = secondAllpass[i].process(
                    firstAllpass[i].process(delayed, diffusion), diffusion);

                // The output takes the diffused signal before damping.
                if ((i & 1) == 0)
                    sumEven += diffused;
                else
                    sumOdd += diffused;

                // Damping in the feedback path only.
                damp[i] += (1.0f - dampCoefficient) * (diffused - damp[i]);
                const float damped = damp[i];

                float inPhase = 0.0f;
                float quadrature = 0.0f;
                shifters[i].process(damped, inPhase, quadrature);

                const float shifted = inPhase * shiftCos + quadrature * shiftSin;
                const float mixed = shifted + rawShare * (damped - shifted);

                // Remove DC so it cannot build up in the loop.
                const float blocked =
                    mixed - dcInput[i] + dcCoefficient * dcOutput[i];

                dcInput[i] = mixed;
                dcOutput[i] = blocked;

                feedbackSignal[i] = blocked * feedback;
            }

            mixEightLines(feedbackSignal, formSmoothed * 0.7853981634f);

            // Left feeds the even lines, right feeds the odd lines.
            for (std::size_t i = 0; i < numLines; ++i)
            {
                const float input = ((i & 1) == 0 ? inputLeft : inputRight) * 0.25f;
                lines[i].write(softLimit(input + feedbackSignal[i]));
            }

            const float makeup = 1.0f + formSmoothed;

            outputLeft = sumEven * makeup;
            outputRight = sumOdd * makeup;
        }

    private:
        static constexpr double maxDelaySeconds = 4.5;

        // Each line's length compared with the TIME value, at full FORM.
        // Closer together than the dungeon's, so the cloud fills in sooner.
        static constexpr float lineRatios[numLines] = {
            1.00f, 1.09f, 1.21f, 1.34f, 1.49f, 1.62f, 1.79f, 1.97f
        };

        double sampleRate = 44100.0;
        float maxLength = 0.0f;

        float lengthSlew = 0.0f;
        float paramSlew = 0.0f;
        float dampCoefficient = 0.0f;
        float dcCoefficient = 0.999f;

        std::array<DelayLine, numLines> lines;
        std::array<Allpass, numLines> firstAllpass;
        std::array<Allpass, numLines> secondAllpass;
        std::array<HilbertPair, numLines> shifters;

        std::array<float, numLines> allpassTotal {};
        std::array<float, numLines> lengths {};
        std::array<float, numLines> targetLength {};
        std::array<float, numLines> damp {};
        std::array<float, numLines> dcInput {};
        std::array<float, numLines> dcOutput {};

        std::array<double, numLines> lfoPhase {};
        std::array<double, numLines> lfoIncrement {};

        double shiftPhase = 0.0;

        float targetForm = 0.0f, targetFeed = 0.5f, targetCell = 0.5f;
        float targetAudioMod = 0.0f;
        float formSmoothed = 0.0f, feedSmoothed = 0.5f, cellSmoothed = 0.5f;
        float audioModSmoothed = 0.0f;

        bool needsSnap = true;
    };
}
