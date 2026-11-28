#pragma once

// Oort "dungeon" processor.
//
// Eight delay lines in a feedback network. FORM moves it from distinct
// echoes (every line the same length, no mixing between lines) to a dense,
// modulated wash (spread lengths, full mixing). A frequency shifter sits in
// each line's feedback path, so every repeat is shifted again.
//
// This file uses only the C++ standard library, so it can be tested outside
// the plugin.

#include "DspCommon.h"

namespace oort
{
    class DungeonProcessor
    {
    public:
        static constexpr std::size_t numLines = 8;

        void prepare(double newSampleRate)
        {
            sampleRate = newSampleRate;

            const int bufferSize =
                static_cast<int>(std::ceil(sampleRate * maxDelaySeconds)) + 16;

            for (auto& line : lines)
                line.prepare(bufferSize);

            maxLength = static_cast<float>(sampleRate * maxDelaySeconds);

            const double twoPi = 6.283185307179586;

            lengthSlew = 1.0f - static_cast<float>(
                std::exp(-1.0 / (sampleRate * 0.08)));

            paramSlew = 1.0f - static_cast<float>(
                std::exp(-1.0 / (sampleRate * 0.03)));

            const double dampFrequency = std::min(8000.0, sampleRate * 0.4);
            dampCoefficient = static_cast<float>(
                std::exp(-twoPi * dampFrequency / sampleRate));

            dcCoefficient = static_cast<float>(1.0 - twoPi * 15.0 / sampleRate);

            for (std::size_t i = 0; i < numLines; ++i)
            {
                const double rate = 0.11 + 0.063 * static_cast<double>(i);
                lfoIncrement[i] = twoPi * rate / sampleRate;
                lfoPhase[i] = 0.8 * static_cast<double>(i);
            }

            reset();
        }

        void reset()
        {
            for (auto& line : lines)
                line.clear();

            for (auto& shifter : shifters)
                shifter.reset();

            damp.fill(0.0f);
            dcInput.fill(0.0f);
            dcOutput.fill(0.0f);
            shiftPhase = 0.0;
            needsSnap = true;
        }

        // Call once per block.
        void setParameters(const DungeonParams& params) noexcept
        {
            targetForm = params.form;
            targetFeed = params.feed;
            targetCell = params.cell;

            // TIME scales every line: about 5 ms up to 1.3 seconds.
            const float timeMs = 5.0f * std::exp2(8.0f * params.time);
            const float baseLength =
                timeMs * 0.001f * static_cast<float>(sampleRate);

            // SEED scans through sets of random length offsets, crossfading
            // between neighbouring sets. Position zero leaves lengths alone.
            const float seedPosition = params.seed * 40.0f;
            const int seedIndex = static_cast<int>(seedPosition);
            const float fraction = seedPosition - static_cast<float>(seedIndex);
            const float eased = fraction * fraction * (3.0f - 2.0f * fraction);

            for (std::size_t i = 0; i < numLines; ++i)
            {
                const float a = seedPattern(seedIndex, static_cast<int>(i));
                const float b = seedPattern(seedIndex + 1, static_cast<int>(i));
                const float pattern = a + (b - a) * eased;

                // FORM spreads the line lengths apart.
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
                needsSnap = false;
            }
        }

        void processSample(float inputLeft, float inputRight,
                           float& outputLeft, float& outputRight) noexcept
        {
            const double twoPi = 6.283185307179586;

            formSmoothed += paramSlew * (targetForm - formSmoothed);
            feedSmoothed += paramSlew * (targetFeed - feedSmoothed);
            cellSmoothed += paramSlew * (targetCell - cellSmoothed);

            // FEED: noon is no feedback. Either side adds feedback.
            // Counter-clockwise feeds back the shifted signal on its own.
            // Clockwise mixes it half and half with the unshifted signal.
            const float feedBipolar = 2.0f * feedSmoothed - 1.0f;
            const float feedback =
                0.97f * std::pow(std::abs(feedBipolar), 0.75f);
            const float rawShare = feedBipolar > 0.0f ? 0.5f : 0.0f;

            // CELL: noon is no shift. Fine steps near the middle,
            // up to 1000 Hz either way.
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

            const float modulationDepth =
                formSmoothed * 0.0015f * static_cast<float>(sampleRate);

            float sumEven = 0.0f;
            float sumOdd = 0.0f;
            std::array<float, numLines> feedbackSignal {};

            for (std::size_t i = 0; i < numLines; ++i)
            {
                lengths[i] += lengthSlew * (targetLength[i] - lengths[i]);

                lfoPhase[i] += lfoIncrement[i];

                if (lfoPhase[i] > twoPi)
                    lfoPhase[i] -= twoPi;

                const float delay = std::clamp(
                    lengths[i]
                        + modulationDepth
                            * static_cast<float>(std::sin(lfoPhase[i])),
                    4.0f,
                    maxLength);

                const float delayed = lines[i].read(delay);

                // The output takes the line before damping, so the first
                // echo stays bright.
                if ((i & 1) == 0)
                    sumEven += delayed;
                else
                    sumOdd += delayed;

                // Damping in the feedback path only.
                damp[i] += (1.0f - dampCoefficient) * (delayed - damp[i]);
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

            // Spread lines add up less than identical ones, so lift the
            // level a little as FORM rises.
            const float makeup = 1.0f + formSmoothed;

            outputLeft = sumEven * makeup;
            outputRight = sumOdd * makeup;
        }

    private:
        static constexpr double maxDelaySeconds = 4.5;

        // Each line's length compared with the TIME value, at full FORM.
        static constexpr float lineRatios[numLines] = {
            1.00f, 1.07f, 1.19f, 1.31f, 1.47f, 1.63f, 1.83f, 2.03f
        };

        //======================================================================
        double sampleRate = 44100.0;
        float maxLength = 0.0f;

        float lengthSlew = 0.0f;
        float paramSlew = 0.0f;
        float dampCoefficient = 0.0f;
        float dcCoefficient = 0.999f;

        std::array<DelayLine, numLines> lines;
        std::array<HilbertPair, numLines> shifters;

        std::array<float, numLines> lengths {};
        std::array<float, numLines> targetLength {};
        std::array<float, numLines> damp {};
        std::array<float, numLines> dcInput {};
        std::array<float, numLines> dcOutput {};

        std::array<double, numLines> lfoPhase {};
        std::array<double, numLines> lfoIncrement {};

        double shiftPhase = 0.0;

        float targetForm = 0.0f, targetFeed = 0.5f, targetCell = 0.5f;
        float formSmoothed = 0.0f, feedSmoothed = 0.5f, cellSmoothed = 0.5f;

        bool needsSnap = true;
    };
}
