#pragma once

// Oort generator and tone-shaping sections.
//
//   AnalogPair   - algorithm A1B1: two analogue-style oscillators
//   WaveshapePair - algorithm A1B2: phase-modulated waveshaping pair
//   ClusterBank  - algorithm A1B3: six sine oscillators in a cluster
//   WavetableBank - algorithms A2B1 to A2B3: four wavetable oscillators
//   ClusterScan  - algorithms A3B1 to A3B3: four oscillators scanning clusters
//   SimpleTone   - plain sine, square, saw and noise for the GEN source
//   SubOscillator - a sine one octave below the played note
//   Adsr         - envelope for the generator
//   StereoChorus - FUSE, counter-clockwise half
//   StereoFilter - FIELD, plus FUSE clockwise half
//
// This file uses only the C++ standard library, so it can be tested outside
// the plugin.

#include "DspCommon.h"

namespace oort
{
    constexpr float twoPiFloat = 6.28318530718f;

    // Removes the step from a sawtooth or pulse edge to cut aliasing.
    inline float polyBlep(float t, float dt) noexcept
    {
        if (t < dt)
        {
            t /= dt;
            return t + t - t * t - 1.0f;
        }

        if (t > 1.0f - dt)
        {
            t = (t - 1.0f) / dt;
            return t * t + t + t + 1.0f;
        }

        return 0.0f;
    }

    //==========================================================================
    // Knob positions, each 0 to 1, except baseHz.
    struct AnalogPairParams
    {
        float baseHz = 130.81f;
        float warp = 0.5f;
        float span = 0.5f;
        float morph = 0.0f;
        float scan = 0.0f;
        float seed = 0.0f;       // used by the cluster bank
        float noiseMod = 0.0f;   // 0 to 1, used by the cluster bank
        float fold = 0.0f;       // 0 to 1, used by the wavetable bank
        float phaseMode = 0.0f;  // wavetable bank: 0 bit depth, 1 phase modulation
        float quantise = 0.0f;   // cluster scan: 1 snaps pitches to a major scale
    };

    // Algorithm A1B1. A carrier and a modulator oscillator.
    //
    //   WARP  counter-clockwise: exponential cross-modulation
    //         clockwise: ring modulation level
    //   SPAN  modulator tuning relative to the carrier
    //   MORPH carrier waveform, pulse to saw to sine
    //   SCAN  modulator waveform, pulse to saw to sine
    class AnalogPair
    {
    public:
        void prepare(double newSampleRate)
        {
            sampleRate = static_cast<float>(newSampleRate);
            slew = 1.0f - std::exp(-1.0f / (sampleRate * 0.008f));
            knobSlew = 1.0f - std::exp(-1.0f / (sampleRate * 0.02f));
            reset();
        }

        void reset()
        {
            carrierPhase = 0.0f;
            modulatorPhase = 0.25f;
            previousCarrier = 0.0f;
            previousModulator = 0.0f;
            needsSnap = true;
        }

        void setParameters(const AnalogPairParams& params) noexcept
        {
            targetHz = std::clamp(params.baseHz, 5.0f, sampleRate * 0.4f);
            targetWarp = params.warp;
            targetSpan = params.span;
            targetMorph = params.morph;
            targetScan = params.scan;

            if (needsSnap)
            {
                hz = targetHz;
                warp = targetWarp;
                span = targetSpan;
                morph = targetMorph;
                scan = targetScan;
                needsSnap = false;
            }
        }

        float process() noexcept
        {
            hz += slew * (targetHz - hz);
            warp += knobSlew * (targetWarp - warp);
            span += knobSlew * (targetSpan - span);
            morph += knobSlew * (targetMorph - morph);
            scan += knobSlew * (targetScan - scan);

            // WARP: noon is neutral.
            const float warpBipolar = 2.0f * warp - 1.0f;
            const float fmOctaves =
                warpBipolar < 0.0f ? 3.0f * std::pow(-warpBipolar, 1.5f) : 0.0f;
            const float ringAmount = warpBipolar > 0.0f ? warpBipolar : 0.0f;

            // SPAN: noon is unison. Fine steps near the middle,
            // up to two octaves either way.
            const float spanBipolar = 2.0f * span - 1.0f;
            const float spanSemitones =
                24.0f * spanBipolar * std::abs(spanBipolar);

            const float modulatorBaseHz = hz * std::exp2(spanSemitones / 12.0f);

            // Each oscillator bends the other's pitch, one sample late.
            const float carrierHz =
                hz * std::exp2(fmOctaves * previousModulator);

            const float modulatorHz =
                modulatorBaseHz * std::exp2(0.5f * fmOctaves * previousCarrier);

            const float carrierStep = std::clamp(carrierHz / sampleRate, 0.0f, 0.45f);
            const float modulatorStep = std::clamp(modulatorHz / sampleRate, 0.0f, 0.45f);

            carrierPhase += carrierStep;
            modulatorPhase += modulatorStep;

            if (carrierPhase >= 1.0f)
                carrierPhase -= 1.0f;

            if (modulatorPhase >= 1.0f)
                modulatorPhase -= 1.0f;

            const float carrier = wave(carrierPhase, carrierStep, morph);
            const float modulator = wave(modulatorPhase, modulatorStep, scan);

            previousCarrier = carrier;
            previousModulator = modulator;

            // Both oscillators are heard. Ring modulation replaces them
            // as WARP goes clockwise.
            const float plain = 0.5f * (carrier + modulator);
            const float ring = carrier * modulator;

            return 0.8f * (plain + ringAmount * (ring - plain));
        }

    private:
        // Pulse at 0, saw at 0.5, sine at 1, crossfaded in between.
        static float wave(float phase, float step, float scanPosition) noexcept
        {
            float pulse = phase < 0.5f ? 1.0f : -1.0f;
            pulse += polyBlep(phase, step);

            float shifted = phase + 0.5f;

            if (shifted >= 1.0f)
                shifted -= 1.0f;

            pulse -= polyBlep(shifted, step);
            pulse *= 0.6f;

            const float saw = 2.0f * phase - 1.0f - polyBlep(phase, step);
            const float sine = std::sin(twoPiFloat * phase);

            if (scanPosition < 0.5f)
            {
                const float t = scanPosition * 2.0f;
                return pulse + t * (saw - pulse);
            }

            const float t = (scanPosition - 0.5f) * 2.0f;
            return saw + t * (sine - saw);
        }

        float sampleRate = 44100.0f;
        float slew = 0.0f;
        float knobSlew = 0.0f;

        float carrierPhase = 0.0f;
        float modulatorPhase = 0.25f;
        float previousCarrier = 0.0f;
        float previousModulator = 0.0f;

        float targetHz = 130.81f, hz = 130.81f;
        float targetWarp = 0.5f, warp = 0.5f;
        float targetSpan = 0.5f, span = 0.5f;
        float targetMorph = 0.0f, morph = 0.0f;
        float targetScan = 0.0f, scan = 0.0f;

        bool needsSnap = true;
    };

    //==========================================================================
    // Algorithm A1B2. A sine modulator bends the phase of a carrier, and the
    // carrier is shaped by a mix of harmonics that can be scanned and
    // randomised. The modulator is not heard directly. It is also handed out
    // so the processor can use it to modulate its delay times.
    //
    //   WARP  noon: no modulation. Either side raises the modulation index.
    //         counter-clockwise adds feedback on the modulator,
    //         clockwise adds feedback on the carrier
    //   SPAN  carrier tuning against the modulator. Clockwise also detunes
    //         the left and right carriers in opposite directions
    //   MORPH scans the carrier's shape, sine up to a bright mix of harmonics
    //   SCAN  steps through randomised sets of shapes. Position zero is a
    //         plain set (saw-like, square-like, bright)
    class WaveshapePair
    {
    public:
        static constexpr int numHarmonics = 16;

        void prepare(double newSampleRate)
        {
            sampleRate = static_cast<float>(newSampleRate);
            slew = 1.0f - std::exp(-1.0f / (sampleRate * 0.008f));
            knobSlew = 1.0f - std::exp(-1.0f / (sampleRate * 0.02f));
            reset();
        }

        void reset()
        {
            modulatorPhase = 0.0f;
            carrierPhase = { 0.0f, 0.25f };
            previousModulator = 0.0f;
            previousCarrier = { 0.0f, 0.0f };
            coefficients.fill(0.0f);
            coefficients[0] = 1.0f;
            controlCounter = 0;
            needsSnap = true;
        }

        void setParameters(const AnalogPairParams& params) noexcept
        {
            targetHz = std::clamp(params.baseHz, 5.0f, sampleRate * 0.4f);
            targetWarp = params.warp;
            targetSpan = params.span;
            targetMorph = params.morph;
            targetScan = params.scan;

            if (needsSnap)
            {
                hz = targetHz;
                warp = targetWarp;
                span = targetSpan;
                morph = targetMorph;
                scan = targetScan;
                updateCoefficients(true);
                needsSnap = false;
            }
        }

        void process(float& left, float& right, float& modulatorOut) noexcept
        {
            hz += slew * (targetHz - hz);
            warp += knobSlew * (targetWarp - warp);
            span += knobSlew * (targetSpan - span);
            morph += knobSlew * (targetMorph - morph);
            scan += knobSlew * (targetScan - scan);

            if (++controlCounter >= 32)
            {
                controlCounter = 0;
                updateCoefficients(false);
            }

            // WARP: noon is neutral. Both sides raise the index.
            const float warpBipolar = 2.0f * warp - 1.0f;
            const float warpAmount = std::abs(warpBipolar);
            const float index = 8.0f * std::pow(warpAmount, 1.7f);
            const float modulatorFeedback = warpBipolar < 0.0f ? 1.5f * warpAmount : 0.0f;
            const float carrierFeedback = warpBipolar > 0.0f ? 1.5f * warpAmount : 0.0f;

            // SPAN: noon is the same pitch. Up to two octaves either way.
            // Clockwise also pulls left and right apart, up to 40 cents each.
            const float spanBipolar = 2.0f * span - 1.0f;
            const float spanSemitones = 24.0f * spanBipolar * std::abs(spanBipolar);
            const float spreadCents =
                spanBipolar > 0.0f ? 40.0f * spanBipolar * spanBipolar : 0.0f;

            const float carrierHz = hz * std::exp2(spanSemitones / 12.0f);
            const float leftHz = carrierHz * std::exp2(-spreadCents / 1200.0f);
            const float rightHz = carrierHz * std::exp2(spreadCents / 1200.0f);

            // Modulator.
            modulatorPhase = wrap(modulatorPhase
                                  + std::clamp(hz / sampleRate, 0.0f, 0.45f));

            const float modulator = std::sin(
                twoPiFloat * modulatorPhase + modulatorFeedback * previousModulator);

            previousModulator = modulator;

            // Carriers, one per side.
            const float steps[2] = {
                std::clamp(leftHz / sampleRate, 0.0f, 0.45f),
                std::clamp(rightHz / sampleRate, 0.0f, 0.45f)
            };

            float outputs[2] = { 0.0f, 0.0f };

            for (size_t side = 0; side < 2; ++side)
            {
                carrierPhase[side] = wrap(carrierPhase[side] + steps[side]);

                const float angle = twoPiFloat * carrierPhase[side]
                                  + index * modulator
                                  + carrierFeedback * previousCarrier[side];

                const float shaped = std::clamp(
                    shape(std::cos(angle), std::sin(angle)) * normalise,
                    -1.2f, 1.2f);

                previousCarrier[side] = shaped;
                outputs[side] = 0.8f * shaped;
            }

            left = outputs[0];
            right = outputs[1];
            modulatorOut = modulator;
        }

    private:
        static float wrap(float phase) noexcept
        {
            return phase - std::floor(phase);
        }

        // Sum of a(k) * sin(k * angle) for k = 1 to 16, using Chebyshev
        // polynomials of the second kind, so no sine is needed for each
        // harmonic. With sizes of 1/k this is a sawtooth.
        float shape(float cosine, float sine) const noexcept
        {
            const float twoX = 2.0f * cosine;

            float previous = 1.0f;
            float current = twoX;
            float sum = coefficients[0];

            for (size_t k = 1; k < static_cast<size_t>(numHarmonics); ++k)
            {
                sum += coefficients[k] * current;

                const float next = twoX * current - previous;
                previous = current;
                current = next;
            }

            return sum * sine;
        }

        // Size of harmonic number h (1 to 16) in shape 0 to 3 of a set.
        // Shape 0 is always a sine. Higher shapes are brighter.
        static float harmonicSize(int set, int shape, int h) noexcept
        {
            if (shape == 0)
                return h == 1 ? 1.0f : 0.0f;

            const float number = static_cast<float>(h);

            if (set == 0)
            {
                if (shape == 1)
                    return 1.0f / number;                          // saw-like

                if (shape == 2)
                    return (h & 1) != 0 ? 1.0f / number : 0.0f;    // square-like

                return 1.0f / std::sqrt(number);                   // bright
            }

            if (h == 1)
                return 1.0f;

            const float random = 2.0f * hashToUnit(
                static_cast<std::uint32_t>(set * 7 + shape),
                static_cast<std::uint32_t>(h)) - 1.0f;

            const float rolloff = std::pow(number, -(1.6f - 0.4f * static_cast<float>(shape)));

            return 1.5f * random * rolloff;
        }

        void updateCoefficients(bool jump) noexcept
        {
            const float shapePosition = morph * 3.0f;
            const int shapeA = std::min(static_cast<int>(shapePosition), 2);
            const float shapeFraction = shapePosition - static_cast<float>(shapeA);

            const float setPosition = scan * 24.0f;
            const int setA = static_cast<int>(setPosition);
            const float setFraction = setPosition - static_cast<float>(setA);
            const float setEased = setFraction * setFraction * (3.0f - 2.0f * setFraction);

            // Harmonics too high for the carrier pitch would alias, so fade
            // them out.
            const float limit = std::clamp(
                0.45f * sampleRate / std::max(hz, 1.0f), 1.0f,
                static_cast<float>(numHarmonics));

            std::array<float, numHarmonics> target {};

            for (int k = 0; k < numHarmonics; ++k)
            {
                const int h = k + 1;

                const auto blend = [&](int set)
                {
                    const float a = harmonicSize(set, shapeA, h);
                    const float b = harmonicSize(set, shapeA + 1, h);
                    return a + shapeFraction * (b - a);
                };

                const float first = blend(setA);
                const float second = blend(setA + 1);

                const float taper = std::clamp(limit - static_cast<float>(k), 0.0f, 1.0f);

                target[static_cast<size_t>(k)] =
                    (first + setEased * (second - first)) * taper;
            }

            for (size_t k = 0; k < static_cast<size_t>(numHarmonics); ++k)
            {
                coefficients[k] = jump
                    ? target[k]
                    : coefficients[k] + 0.35f * (target[k] - coefficients[k]);
            }

            // Scale so the loudest point of the shape is exactly 1. The
            // shape only depends on the carrier angle, so this holds
            // whatever the modulation does.
            float peak = 0.001f;

            for (int j = 0; j < 64; ++j)
            {
                const float angle = twoPiFloat * static_cast<float>(j) / 64.0f;
                peak = std::max(peak, std::abs(shape(std::cos(angle), std::sin(angle))));
            }

            normalise = 1.0f / peak;
        }

        float sampleRate = 44100.0f;
        float slew = 0.0f;
        float knobSlew = 0.0f;

        float modulatorPhase = 0.0f;
        std::array<float, 2> carrierPhase { 0.0f, 0.25f };
        float previousModulator = 0.0f;
        std::array<float, 2> previousCarrier { 0.0f, 0.0f };

        std::array<float, numHarmonics> coefficients {};
        float normalise = 1.0f;
        int controlCounter = 0;

        float targetHz = 130.81f, hz = 130.81f;
        float targetWarp = 0.5f, warp = 0.5f;
        float targetSpan = 0.5f, span = 0.5f;
        float targetMorph = 0.0f, morph = 0.0f;
        float targetScan = 0.0f, scan = 0.0f;

        bool needsSnap = true;
    };

    //==========================================================================
    // Algorithm A1B3. Six sine oscillators spread around the played note as a
    // cluster, with their pitches taken from a set of tunings.
    //
    //   WARP  counter-clockwise: each oscillator feeds back on its own phase
    //         clockwise: each oscillator bends the pitch of the next one
    //   SPAN  counter-clockwise: the cluster closes toward one pitch
    //         clockwise: it opens up to three times wider and also spreads
    //         left to right
    //   MORPH scans through four tunings: a near-unison thicket, two stacked
    //         chords, and a quarter-tone cluster
    //   SEED  moves each oscillator by a repeatable random amount. Position
    //         zero leaves the tuning alone
    //   SCAN  blends toward ring modulation between neighbouring oscillators
    //   noiseMod (FUSE clockwise) jitters each oscillator's pitch with its
    //         own filtered noise
    class ClusterBank
    {
    public:
        static constexpr size_t numOscillators = 6;

        void prepare(double newSampleRate)
        {
            sampleRate = static_cast<float>(newSampleRate);
            slew = 1.0f - std::exp(-1.0f / (sampleRate * 0.008f));
            knobSlew = 1.0f - std::exp(-1.0f / (sampleRate * 0.02f));
            seedSlew = 1.0f - std::exp(-1.0f / (sampleRate * 0.06f));

            // Noise is low-passed at 600 Hz, then scaled back up so it has
            // about the same size whatever the sample rate.
            const float a = std::exp(-twoPiFloat * 600.0f / sampleRate);
            noiseCoefficient = 1.0f - a;
            noiseGain = 1.0f / (0.5774f * std::sqrt((1.0f - a) / (1.0f + a)));

            reset();
        }

        void reset()
        {
            for (size_t i = 0; i < numOscillators; ++i)
            {
                // Spaced by the golden ratio. Evenly spaced phases would cancel
                // to silence when the cluster closes to one pitch.
                const float spaced = static_cast<float>(i) * 0.381966f;
                phase[i] = spaced - std::floor(spaced);
                previous[i] = 0.0f;
                noiseState[i] = 0x2545F491u + static_cast<std::uint32_t>(i) * 0x9E3779B9u;
                noiseValue[i] = 0.0f;
            }

            controlCounter = 0;
            needsSnap = true;
        }

        void setParameters(const AnalogPairParams& params) noexcept
        {
            targetHz = std::clamp(params.baseHz, 5.0f, sampleRate * 0.4f);
            targetWarp = params.warp;
            targetSpan = params.span;
            targetMorph = params.morph;
            targetScan = params.scan;
            targetSeed = params.seed;
            targetNoise = params.noiseMod;

            if (needsSnap)
            {
                hz = targetHz;
                warp = targetWarp;
                span = targetSpan;
                morph = targetMorph;
                scan = targetScan;
                seed = targetSeed;
                noise = targetNoise;
                updateTuning();
                needsSnap = false;
            }
        }

        void process(float& left, float& right) noexcept
        {
            hz += slew * (targetHz - hz);
            warp += knobSlew * (targetWarp - warp);
            span += knobSlew * (targetSpan - span);
            morph += knobSlew * (targetMorph - morph);
            scan += knobSlew * (targetScan - scan);
            seed += seedSlew * (targetSeed - seed);
            noise += knobSlew * (targetNoise - noise);

            if (++controlCounter >= 32)
            {
                controlCounter = 0;
                updateTuning();
            }

            // WARP: noon is neutral.
            const float warpBipolar = 2.0f * warp - 1.0f;
            const float feedback = warpBipolar < 0.0f ? 2.0f * -warpBipolar : 0.0f;
            const float crossOctaves =
                warpBipolar > 0.0f ? 1.5f * std::pow(warpBipolar, 1.5f) : 0.0f;

            const float noiseOctaves = 0.25f * noise * noise;

            std::array<float, numOscillators> output {};

            for (size_t i = 0; i < numOscillators; ++i)
            {
                float exponent = 0.0f;

                // Each oscillator bends the pitch of the next one.
                if (crossOctaves > 0.0f)
                    exponent += crossOctaves * previous[(i + numOscillators - 1) % numOscillators];

                if (noiseOctaves > 0.0f)
                    exponent += noiseOctaves * noiseGain * noiseValue[i];

                float frequency = hz * ratio[i];

                if (std::abs(exponent) > 1.0e-5f)
                    frequency *= std::exp2(exponent);

                phase[i] += std::clamp(frequency / sampleRate, 0.0f, 0.45f);

                if (phase[i] >= 1.0f)
                    phase[i] -= 1.0f;

                output[i] = std::sin(twoPiFloat * phase[i] + feedback * previous[i]);

                // Advance this oscillator's noise.
                noiseState[i] ^= noiseState[i] << 13;
                noiseState[i] ^= noiseState[i] >> 17;
                noiseState[i] ^= noiseState[i] << 5;

                const float white =
                    static_cast<float>(noiseState[i]) / 2147483648.0f - 1.0f;

                noiseValue[i] += noiseCoefficient * (white - noiseValue[i]);
            }

            float plainLeft = 0.0f, plainRight = 0.0f;
            float ringLeft = 0.0f, ringRight = 0.0f;

            for (size_t i = 0; i < numOscillators; ++i)
            {
                previous[i] = output[i];

                // Ring modulation with the neighbouring oscillator.
                const float ring = output[i] * output[(i + 1) % numOscillators];

                plainLeft += gainLeft[i] * output[i];
                plainRight += gainRight[i] * output[i];
                ringLeft += gainLeft[i] * ring;
                ringRight += gainRight[i] * ring;
            }

            constexpr float level = 0.5f / 2.449f;      // 0.5 / sqrt(6)

            left = softLimit(level * (plainLeft + scan * (1.4f * ringLeft - plainLeft)));
            right = softLimit(level * (plainRight + scan * (1.4f * ringRight - plainRight)));
        }

    private:
        // Tunings in semitones above the played note.
        static constexpr float tunings[4][numOscillators] = {
            { 0.0f, 0.10f, -0.10f, 0.20f, -0.20f, 0.30f },   // near-unison
            { 0.0f, 7.0f, 12.0f, 14.0f, 19.0f, 24.0f },      // open stack
            { 0.0f, 3.0f, 7.0f, 10.0f, 14.0f, 17.0f },       // minor stack
            { 0.0f, 0.5f, 1.0f, 1.5f, 2.0f, 2.5f }           // quarter-tone cluster
        };

        // Where each oscillator sits left to right when SPAN opens the field.
        static constexpr float panPositions[numOscillators] = {
            -1.0f, 1.0f, -0.6f, 0.6f, -0.25f, 0.25f
        };

        void updateTuning() noexcept
        {
            // MORPH scans the four tunings, crossfading their pitches.
            const float morphPosition = morph * 3.0f;
            const int tuningA = std::min(static_cast<int>(morphPosition), 2);
            const float tuningFraction = morphPosition - static_cast<float>(tuningA);
            const float tuningEased =
                tuningFraction * tuningFraction * (3.0f - 2.0f * tuningFraction);

            // SEED scans sets of random offsets, up to 5 semitones either way.
            const float seedPosition = seed * 40.0f;
            const int seedSet = static_cast<int>(seedPosition);
            const float seedFraction = seedPosition - static_cast<float>(seedSet);
            const float seedEased =
                seedFraction * seedFraction * (3.0f - 2.0f * seedFraction);

            // SPAN: noon keeps the tuning. Counter-clockwise closes it up.
            // Clockwise opens it up to three times wider, and spreads it.
            const float spanBipolar = 2.0f * span - 1.0f;
            const float spread = spanBipolar < 0.0f ? 1.0f + spanBipolar
                                                    : 1.0f + 2.0f * spanBipolar;
            const float stereo = spanBipolar > 0.0f ? spanBipolar : 0.0f;

            for (size_t i = 0; i < numOscillators; ++i)
            {
                const float a = tunings[tuningA][i];
                const float b = tunings[tuningA + 1][i];

                const float randomA = seedPattern(seedSet, static_cast<int>(i));
                const float randomB = seedPattern(seedSet + 1, static_cast<int>(i));
                const float random = randomA + seedEased * (randomB - randomA);

                const float semitones =
                    (a + tuningEased * (b - a) + 5.0f * (2.0f * random - 1.0f)) * spread;

                ratio[i] = std::exp2(semitones / 12.0f);

                // Equal-power placement between left and right.
                const float angle = (panPositions[i] * stereo + 1.0f) * 0.7853981634f;

                gainLeft[i] = std::cos(angle);
                gainRight[i] = std::sin(angle);
            }
        }

        float sampleRate = 44100.0f;
        float slew = 0.0f, knobSlew = 0.0f, seedSlew = 0.0f;
        float noiseCoefficient = 0.0f, noiseGain = 1.0f;

        std::array<float, numOscillators> phase {};
        std::array<float, numOscillators> previous {};
        std::array<float, numOscillators> ratio {};
        std::array<float, numOscillators> gainLeft {};
        std::array<float, numOscillators> gainRight {};
        std::array<std::uint32_t, numOscillators> noiseState {};
        std::array<float, numOscillators> noiseValue {};

        int controlCounter = 0;

        float targetHz = 130.81f, hz = 130.81f;
        float targetWarp = 0.5f, warp = 0.5f;
        float targetSpan = 0.5f, span = 0.5f;
        float targetMorph = 0.0f, morph = 0.0f;
        float targetScan = 0.0f, scan = 0.0f;
        float targetSeed = 0.0f, seed = 0.0f;
        float targetNoise = 0.0f, noise = 0.0f;

        bool needsSnap = true;
    };

    //==========================================================================
    // Algorithms A2B1, A2B2 and A2B3. Four oscillators that each read the same
    // wavetable, with their own pitch and their own scan position.
    //
    // A wavetable here is a row of 8 shapes, each a mix of up to 32 harmonics.
    // 25 rows are built in. Row 0 is a planned journey (sine, triangle, saw,
    // square, vowel, bright, hollow, bell). Rows 1 to 24 are repeatable random
    // journeys. A scan position between two shapes crossfades their harmonics.
    //
    //   WARP  counter-clockwise, A2B1: continuous bit depth reduction
    //         counter-clockwise, A2B2 and A2B3: each oscillator phase-modulates
    //         the next one
    //         clockwise: each oscillator bends the pitch of the next one
    //   SPAN  counter-clockwise: pitch and waveform spread (the four pitches
    //         move toward 0, 7, 12 and 19 semitones, the four scan positions
    //         move apart)
    //         clockwise: finer pitch spread, plus left to right spread
    //   MORPH scans the wavetable
    //   SEED  moves each oscillator's pitch and scan position by a repeatable
    //         random amount. Position zero leaves them alone
    //   SCAN  steps through the rows (the base wavetable set)
    //   fold  (FUSE clockwise in A2B3) folds each oscillator's own output
    //
    // At noon the four pitches differ by a few cents so they beat slowly.
    class ClusterScan;

    class WavetableBank
    {
        friend class ClusterScan;

    public:
        static constexpr size_t numOscillators = 4;
        static constexpr int numHarmonics = 32;
        static constexpr int numFrames = 8;
        static constexpr int numSets = 25;     // set 0 plus 24 random sets

        void prepare(double newSampleRate)
        {
            sampleRate = static_cast<float>(newSampleRate);
            slew = 1.0f - std::exp(-1.0f / (sampleRate * 0.008f));
            knobSlew = 1.0f - std::exp(-1.0f / (sampleRate * 0.02f));
            seedSlew = 1.0f - std::exp(-1.0f / (sampleRate * 0.06f));

            buildTables();
            reset();
        }

        void reset()
        {
            for (size_t i = 0; i < numOscillators; ++i)
            {
                // Golden-ratio spacing, so the four never cancel completely.
                const float spaced = static_cast<float>(i) * 0.381966f;
                phase[i] = spaced - std::floor(spaced);
                previous[i] = 0.0f;
                coefficients[i].fill(0.0f);
                coefficients[i][0] = 1.0f;
                normalise[i] = 1.0f;
            }

            controlCounter = 0;
            needsSnap = true;
        }

        void setParameters(const AnalogPairParams& params) noexcept
        {
            targetHz = std::clamp(params.baseHz, 5.0f, sampleRate * 0.4f);
            targetWarp = params.warp;
            targetSpan = params.span;
            targetMorph = params.morph;
            targetScan = params.scan;
            targetSeed = params.seed;
            targetFold = params.fold;
            targetPhaseMode = params.phaseMode;

            if (needsSnap)
            {
                hz = targetHz;
                warp = targetWarp;
                span = targetSpan;
                morph = targetMorph;
                scan = targetScan;
                seed = targetSeed;
                fold = targetFold;
                phaseMode = targetPhaseMode;
                updateTuning(true);
                needsSnap = false;
            }
        }

        // modulatorOut is the four oscillators added together, for the
        // processor's audio-rate delay modulation.
        void process(float& left, float& right, float& modulatorOut) noexcept
        {
            hz += slew * (targetHz - hz);
            warp += knobSlew * (targetWarp - warp);
            span += knobSlew * (targetSpan - span);
            morph += knobSlew * (targetMorph - morph);
            scan += knobSlew * (targetScan - scan);
            seed += seedSlew * (targetSeed - seed);
            fold += knobSlew * (targetFold - fold);
            phaseMode += knobSlew * (targetPhaseMode - phaseMode);

            if (++controlCounter >= 32)
            {
                controlCounter = 0;
                updateTuning(false);
            }

            // WARP: noon is neutral.
            const float warpBipolar = 2.0f * warp - 1.0f;
            const float negative = warpBipolar < 0.0f ? -warpBipolar : 0.0f;
            const float crossOctaves =
                warpBipolar > 0.0f ? 1.5f * std::pow(warpBipolar, 1.5f) : 0.0f;

            const float phaseIndex = 3.5f * std::pow(negative, 1.5f) * phaseMode;
            const float crush = negative * (1.0f - phaseMode);

            // 16 bits at the start of the travel, down to 2 bits at the end.
            float crushLevels = 0.0f;

            if (crush > 0.002f)
            {
                const float bits = 2.0f + 14.0f * (1.0f - crush) * (1.0f - crush);
                crushLevels = std::exp2(bits - 1.0f);
            }

            const float foldGain = 1.0f + 6.0f * fold;
            const float foldBlend = std::min(1.0f, fold * 5.0f);

            std::array<float, numOscillators> raw {};
            float sumLeft = 0.0f, sumRight = 0.0f;
            float sumAll = 0.0f;

            for (size_t i = 0; i < numOscillators; ++i)
            {
                const float neighbour = previous[(i + numOscillators - 1) % numOscillators];

                float frequency = hz * ratio[i];

                if (crossOctaves > 0.0f)
                    frequency *= std::exp2(crossOctaves * neighbour);

                phase[i] += std::clamp(frequency / sampleRate, 0.0f, 0.45f);

                if (phase[i] >= 1.0f)
                    phase[i] -= 1.0f;

                const float angle = twoPiFloat * phase[i] + phaseIndex * neighbour;

                const float shaped = std::clamp(
                    shape(i, std::cos(angle), std::sin(angle)) * normalise[i],
                    -1.2f, 1.2f);

                raw[i] = shaped;

                float out = shaped;

                if (foldBlend > 0.0f)
                {
                    const float folded = std::sin(1.5707963f * foldGain * out);
                    out += foldBlend * (folded - out);
                }

                if (crushLevels > 0.0f)
                    out = std::round(out * crushLevels) / crushLevels;

                sumLeft += gainLeft[i] * out;
                sumRight += gainRight[i] * out;
                sumAll += out;
            }

            for (size_t i = 0; i < numOscillators; ++i)
                previous[i] = raw[i];

            constexpr float level = 0.4f;

            left = softLimit(level * sumLeft);
            right = softLimit(level * sumRight);
            modulatorOut = std::clamp(0.4f * sumAll, -1.0f, 1.0f);
        }

    private:
        // Pitch offsets in semitones.
        static constexpr float baseCents[numOscillators] = { 0.0f, 5.0f, -7.0f, 11.0f };
        static constexpr float stackSemitones[numOscillators] = { 0.0f, 7.0f, 12.0f, 19.0f };
        static constexpr float fineSemitones[numOscillators] = { 0.0f, 0.5f, -0.75f, 1.25f };
        static constexpr float scanSpread[numOscillators] = { 0.0f, 1.0f, 2.0f, 3.0f };
        static constexpr float panPositions[numOscillators] = { -1.0f, 1.0f, -0.45f, 0.45f };

        // Size of harmonic h (1 to 32) in shape f of set s.
        static float harmonicSize(int set, int frame, int h) noexcept
        {
            const float n = static_cast<float>(h);
            const bool odd = (h & 1) != 0;

            if (set == 0)
            {
                switch (frame)
                {
                    case 0: return h == 1 ? 1.0f : 0.0f;                         // sine
                    case 1: return odd ? 1.0f / (n * n) : 0.0f;                  // triangle
                    case 2: return 1.0f / n;                                     // saw
                    case 3: return odd ? 1.0f / n : 0.0f;                        // square
                    case 4:                                                      // vowel
                    {
                        const float a = (n - 5.0f) / 1.6f;
                        const float b = (n - 12.0f) / 2.2f;
                        return (h == 1 ? 0.5f : 0.0f) + std::exp(-0.5f * a * a)
                             + 0.35f * std::exp(-0.5f * b * b);
                    }
                    case 5: return 1.0f / std::sqrt(n);                          // bright
                    case 6: return odd ? (h == 1 ? 0.5f : 0.0f)                  // hollow
                                       : 1.0f / std::pow(n, 0.7f);
                    default:                                                     // bell
                    {
                        const float root = std::round(std::sqrt(n));
                        return (root * root == n) ? 1.0f / std::sqrt(n) : 0.0f;
                    }
                }
            }

            if (h == 1)
                return 1.0f;

            const float random = 2.0f * hashToUnit(
                static_cast<std::uint32_t>(set * 31 + frame * 7 + 1),
                static_cast<std::uint32_t>(h)) - 1.0f;

            const float rolloff = std::pow(n, -(2.0f - 0.25f * static_cast<float>(frame)));

            return (frame == 0 ? 0.8f : 1.5f) * random * rolloff;
        }

        void buildTables() noexcept
        {
            for (int s = 0; s < numSets; ++s)
                for (int f = 0; f < numFrames; ++f)
                    for (int h = 0; h < numHarmonics; ++h)
                        tables[static_cast<size_t>(s)][static_cast<size_t>(f)][static_cast<size_t>(h)]
                            = harmonicSize(s, f, h + 1);
        }

        // Sum of a(k) * sin(k * angle), by Chebyshev polynomials of the
        // second kind. Works for any angle, so phase modulation is fine.
        float shape(size_t osc, float cosine, float sine) const noexcept
        {
            const auto& c = coefficients[osc];
            const float twoX = 2.0f * cosine;

            float prev = 1.0f;
            float current = twoX;
            float sum = c[0];

            for (size_t k = 1; k < static_cast<size_t>(numHarmonics); ++k)
            {
                sum += c[k] * current;

                const float next = twoX * current - prev;
                prev = current;
                current = next;
            }

            return sum * sine;
        }

        static float reflect(float position) noexcept
        {
            const float top = static_cast<float>(numFrames - 1);
            float m = std::fmod(position, 2.0f * top);

            if (m < 0.0f)
                m += 2.0f * top;

            return m > top ? 2.0f * top - m : m;
        }

        void updateTuning(bool jump) noexcept
        {
            // SCAN: crossfade between neighbouring sets, eased.
            const float setPosition = scan * static_cast<float>(numSets - 1);
            const int setA = std::min(static_cast<int>(setPosition), numSets - 2);
            const float setFraction = setPosition - static_cast<float>(setA);
            const float setEased = setFraction * setFraction * (3.0f - 2.0f * setFraction);

            for (size_t f = 0; f < static_cast<size_t>(numFrames); ++f)
                for (size_t k = 0; k < static_cast<size_t>(numHarmonics); ++k)
                {
                    const float a = tables[static_cast<size_t>(setA)][f][k];
                    const float b = tables[static_cast<size_t>(setA + 1)][f][k];
                    blended[f][k] = a + setEased * (b - a);
                }

            // SEED: 40 repeatable sets of offsets. Set 0 is neutral.
            const float seedPosition = seed * 40.0f;
            const int seedSet = static_cast<int>(seedPosition);
            const float seedFraction = seedPosition - static_cast<float>(seedSet);
            const float seedEased = seedFraction * seedFraction * (3.0f - 2.0f * seedFraction);

            // SPAN.
            const float spanBipolar = 2.0f * span - 1.0f;
            const float closed = spanBipolar < 0.0f ? -spanBipolar : 0.0f;
            const float open = spanBipolar > 0.0f ? spanBipolar : 0.0f;
            const float stereo = open;

            const float warpBipolar = 2.0f * warp - 1.0f;
            const float crossOctaves =
                warpBipolar > 0.0f ? 1.5f * std::pow(warpBipolar, 1.5f) : 0.0f;

            const float centre = morph * static_cast<float>(numFrames - 1);

            for (size_t i = 0; i < numOscillators; ++i)
            {
                const int line = static_cast<int>(i);

                const auto pattern = [&](int offset)
                {
                    const float a = seedPattern(seedSet, line + offset);
                    const float b = seedPattern(seedSet + 1, line + offset);
                    return 2.0f * (a + seedEased * (b - a)) - 1.0f;
                };

                const float semitones = baseCents[i] * 0.01f
                                      + closed * stackSemitones[i]
                                      + std::pow(open, 1.5f) * fineSemitones[i]
                                      + 5.0f * pattern(0);

                ratio[i] = std::exp2(semitones / 12.0f);

                const float position = reflect(
                    centre + closed * scanSpread[i] + 3.5f * pattern(8));

                const int frameA = std::min(static_cast<int>(position), numFrames - 2);
                const float frameFraction = position - static_cast<float>(frameA);

                // Harmonics too high for this pitch would alias, so fade them.
                const float frequency = std::max(hz * ratio[i], 1.0f)
                                      * std::exp2(crossOctaves);

                const float limit = std::clamp(
                    0.45f * sampleRate / frequency, 1.0f,
                    static_cast<float>(numHarmonics));

                for (size_t k = 0; k < static_cast<size_t>(numHarmonics); ++k)
                {
                    const float a = blended[static_cast<size_t>(frameA)][k];
                    const float b = blended[static_cast<size_t>(frameA + 1)][k];
                    const float taper = std::clamp(limit - static_cast<float>(k), 0.0f, 1.0f);
                    const float target = (a + frameFraction * (b - a)) * taper;

                    coefficients[i][k] = jump
                        ? target
                        : coefficients[i][k] + 0.35f * (target - coefficients[i][k]);
                }

                // Scale so the loudest point of this shape is exactly 1.
                float peak = 0.001f;

                for (int j = 0; j < 48; ++j)
                {
                    const float angle = twoPiFloat * static_cast<float>(j) / 48.0f;
                    peak = std::max(peak, std::abs(shape(i, std::cos(angle), std::sin(angle))));
                }

                normalise[i] = 1.0f / peak;

                const float pan = (panPositions[i] * stereo + 1.0f) * 0.7853981634f;
                gainLeft[i] = std::cos(pan);
                gainRight[i] = std::sin(pan);
            }
        }

        float sampleRate = 44100.0f;
        float slew = 0.0f, knobSlew = 0.0f, seedSlew = 0.0f;

        std::array<std::array<std::array<float, numHarmonics>, numFrames>, numSets> tables {};
        std::array<std::array<float, numHarmonics>, numFrames> blended {};
        std::array<std::array<float, numHarmonics>, numOscillators> coefficients {};
        std::array<float, numOscillators> normalise {};

        std::array<float, numOscillators> phase {};
        std::array<float, numOscillators> previous {};
        std::array<float, numOscillators> ratio { 1.0f, 1.0f, 1.0f, 1.0f };
        std::array<float, numOscillators> gainLeft { 0.7071f, 0.7071f, 0.7071f, 0.7071f };
        std::array<float, numOscillators> gainRight { 0.7071f, 0.7071f, 0.7071f, 0.7071f };

        int controlCounter = 0;

        float targetHz = 130.81f, hz = 130.81f;
        float targetWarp = 0.5f, warp = 0.5f;
        float targetSpan = 0.5f, span = 0.5f;
        float targetMorph = 0.0f, morph = 0.0f;
        float targetScan = 0.0f, scan = 0.0f;
        float targetSeed = 0.0f, seed = 0.0f;
        float targetFold = 0.0f, fold = 0.0f;
        float targetPhaseMode = 0.0f, phaseMode = 0.0f;

        bool needsSnap = true;
    };

    //==========================================================================
    // Algorithms A3B1, A3B2 and A3B3. Four oscillators that scan through eight
    // cluster positions. Each position gives every oscillator a pitch offset
    // and a wave, so scanning moves the pitches and the timbres together. The
    // waves come from the same wavetable sets as the wavetable bank.
    //
    //   WARP  counter-clockwise: each oscillator phase-modulates the next
    //         clockwise: each oscillator bends the pitch of the next one
    //   SPAN  noon: the four oscillators sit on one pitch. Clockwise fans the
    //         cluster upward, counter-clockwise fans it downward, up to 1.5
    //         times the position's offsets. Clockwise also spreads left to
    //         right. In A3B1 the pitches are snapped to a major scale
    //   MORPH scans the eight cluster positions, crossfading pitch and wave
    //   SEED  moves each oscillator's pitch and wave by a repeatable random
    //         amount. Position zero leaves them alone
    //   SCAN  steps through the wavetable sets the waves are taken from
    class ClusterScan
    {
    public:
        static constexpr size_t numOscillators = 4;
        static constexpr int numHarmonics = WavetableBank::numHarmonics;
        static constexpr int numFrames = WavetableBank::numFrames;
        static constexpr int numSets = WavetableBank::numSets;
        static constexpr int numPositions = 8;

        // Nearest note of a major scale, in semitones from the root.
        static float snapToMajor(float semitones) noexcept
        {
            static constexpr float degrees[8] = { 0.0f, 2.0f, 4.0f, 5.0f, 7.0f, 9.0f, 11.0f, 12.0f };

            const float octave = std::floor(semitones / 12.0f);
            const float within = semitones - 12.0f * octave;

            float best = 0.0f;
            float bestDistance = 1000.0f;

            for (const float degree : degrees)
            {
                const float distance = std::abs(within - degree);

                if (distance < bestDistance)
                {
                    bestDistance = distance;
                    best = degree;
                }
            }

            return 12.0f * octave + best;
        }

        void prepare(double newSampleRate)
        {
            sampleRate = static_cast<float>(newSampleRate);
            slew = 1.0f - std::exp(-1.0f / (sampleRate * 0.008f));
            knobSlew = 1.0f - std::exp(-1.0f / (sampleRate * 0.02f));
            seedSlew = 1.0f - std::exp(-1.0f / (sampleRate * 0.06f));

            // Pitch glide, applied every 32 samples. It also smooths the
            // jumps when SPAN snaps to a new scale note.
            pitchSlew = 1.0f - std::exp(-32.0f / (sampleRate * 0.015f));

            for (int s = 0; s < numSets; ++s)
                for (int f = 0; f < numFrames; ++f)
                    for (int h = 0; h < numHarmonics; ++h)
                        tables[static_cast<size_t>(s)][static_cast<size_t>(f)][static_cast<size_t>(h)]
                            = WavetableBank::harmonicSize(s, f, h + 1);

            reset();
        }

        void reset()
        {
            for (size_t i = 0; i < numOscillators; ++i)
            {
                const float spaced = static_cast<float>(i) * 0.381966f;
                phase[i] = spaced - std::floor(spaced);
                previous[i] = 0.0f;
                coefficients[i].fill(0.0f);
                coefficients[i][0] = 1.0f;
                normalise[i] = 1.0f;
                glidedSemitones[i] = 0.0f;
            }

            controlCounter = 0;
            needsSnap = true;
        }

        void setParameters(const AnalogPairParams& params) noexcept
        {
            targetHz = std::clamp(params.baseHz, 5.0f, sampleRate * 0.4f);
            targetWarp = params.warp;
            targetSpan = params.span;
            targetMorph = params.morph;
            targetScan = params.scan;
            targetSeed = params.seed;
            quantise = params.quantise > 0.5f;

            if (needsSnap)
            {
                hz = targetHz;
                warp = targetWarp;
                span = targetSpan;
                morph = targetMorph;
                scan = targetScan;
                seed = targetSeed;
                updateTuning(true);
                needsSnap = false;
            }
        }

        void process(float& left, float& right) noexcept
        {
            hz += slew * (targetHz - hz);
            warp += knobSlew * (targetWarp - warp);
            span += knobSlew * (targetSpan - span);
            morph += knobSlew * (targetMorph - morph);
            scan += knobSlew * (targetScan - scan);
            seed += seedSlew * (targetSeed - seed);

            if (++controlCounter >= 32)
            {
                controlCounter = 0;
                updateTuning(false);
            }

            // WARP: noon is neutral.
            const float warpBipolar = 2.0f * warp - 1.0f;
            const float negative = warpBipolar < 0.0f ? -warpBipolar : 0.0f;
            const float phaseIndex = 3.5f * std::pow(negative, 1.5f);
            const float crossOctaves =
                warpBipolar > 0.0f ? 1.5f * std::pow(warpBipolar, 1.5f) : 0.0f;

            std::array<float, numOscillators> raw {};
            float sumLeft = 0.0f, sumRight = 0.0f;

            for (size_t i = 0; i < numOscillators; ++i)
            {
                const float neighbour = previous[(i + numOscillators - 1) % numOscillators];

                float frequency = hz * ratio[i];

                if (crossOctaves > 0.0f)
                    frequency *= std::exp2(crossOctaves * neighbour);

                phase[i] += std::clamp(frequency / sampleRate, 0.0f, 0.45f);

                if (phase[i] >= 1.0f)
                    phase[i] -= 1.0f;

                const float angle = twoPiFloat * phase[i] + phaseIndex * neighbour;

                raw[i] = std::clamp(
                    shape(i, std::cos(angle), std::sin(angle)) * normalise[i],
                    -1.2f, 1.2f);

                sumLeft += gainLeft[i] * raw[i];
                sumRight += gainRight[i] * raw[i];
            }

            for (size_t i = 0; i < numOscillators; ++i)
                previous[i] = raw[i];

            constexpr float level = 0.3f;

            left = softLimit(level * sumLeft);
            right = softLimit(level * sumRight);
        }

    private:
        // Pitch offset in semitones, and wave (a shape number 0 to 7), for
        // each oscillator at each cluster position.
        static constexpr float offsets[numPositions][numOscillators] = {
            { 0.0f, 4.0f, 7.0f, 12.0f },      // major triad
            { 0.0f, 3.0f, 7.0f, 10.0f },      // minor seventh
            { 0.0f, 5.0f, 7.0f, 12.0f },      // suspended
            { 0.0f, 7.0f, 14.0f, 19.0f },     // stacked fifths
            { 0.0f, 2.0f, 7.0f, 9.0f },       // added ninth and sixth
            { 0.0f, 1.0f, 6.0f, 11.0f },      // tense
            { 0.0f, 12.0f, 19.0f, 24.0f },    // octaves and a fifth
            { 0.0f, 0.5f, 12.0f, 12.5f }      // quarter-tone pairs
        };

        static constexpr float waves[numPositions][numOscillators] = {
            { 0.0f, 1.0f, 0.0f, 2.0f },
            { 1.0f, 2.0f, 3.0f, 1.0f },
            { 2.0f, 3.0f, 4.0f, 2.0f },
            { 3.0f, 4.0f, 5.0f, 3.0f },
            { 4.0f, 5.0f, 6.0f, 4.0f },
            { 5.0f, 6.0f, 7.0f, 5.0f },
            { 6.0f, 7.0f, 4.0f, 6.0f },
            { 7.0f, 5.0f, 2.0f, 7.0f }
        };

        static constexpr float baseCents[numOscillators] = { 0.0f, 5.0f, -7.0f, 11.0f };
        static constexpr float panPositions[numOscillators] = { -1.0f, 1.0f, -0.45f, 0.45f };

        float shape(size_t osc, float cosine, float sine) const noexcept
        {
            const auto& c = coefficients[osc];
            const float twoX = 2.0f * cosine;

            float prev = 1.0f;
            float current = twoX;
            float sum = c[0];

            for (size_t k = 1; k < static_cast<size_t>(numHarmonics); ++k)
            {
                sum += c[k] * current;

                const float next = twoX * current - prev;
                prev = current;
                current = next;
            }

            return sum * sine;
        }

        static float reflect(float position) noexcept
        {
            const float top = static_cast<float>(numFrames - 1);
            float m = std::fmod(position, 2.0f * top);

            if (m < 0.0f)
                m += 2.0f * top;

            return m > top ? 2.0f * top - m : m;
        }

        // Size of harmonic k at a wave position that can fall between shapes.
        float waveHarmonic(float position, size_t k) const noexcept
        {
            const float clamped = std::clamp(position, 0.0f, static_cast<float>(numFrames - 1));
            const int a = std::min(static_cast<int>(clamped), numFrames - 2);
            const float fraction = clamped - static_cast<float>(a);

            const float x = blended[static_cast<size_t>(a)][k];
            const float y = blended[static_cast<size_t>(a + 1)][k];

            return x + fraction * (y - x);
        }

        void updateTuning(bool jump) noexcept
        {
            // SCAN: the wavetable set, crossfading between neighbours.
            const float setPosition = scan * static_cast<float>(numSets - 1);
            const int setA = std::min(static_cast<int>(setPosition), numSets - 2);
            const float setFraction = setPosition - static_cast<float>(setA);
            const float setEased = setFraction * setFraction * (3.0f - 2.0f * setFraction);

            for (size_t f = 0; f < static_cast<size_t>(numFrames); ++f)
                for (size_t k = 0; k < static_cast<size_t>(numHarmonics); ++k)
                {
                    const float a = tables[static_cast<size_t>(setA)][f][k];
                    const float b = tables[static_cast<size_t>(setA + 1)][f][k];
                    blended[f][k] = a + setEased * (b - a);
                }

            // MORPH: which two cluster positions, and how far between them.
            const float morphPosition = morph * static_cast<float>(numPositions - 1);
            const int positionA = std::min(static_cast<int>(morphPosition), numPositions - 2);
            const float positionFraction = morphPosition - static_cast<float>(positionA);
            const float eased = positionFraction * positionFraction * (3.0f - 2.0f * positionFraction);

            // SEED: 40 repeatable sets. Set 0 is neutral.
            const float seedPosition = seed * 40.0f;
            const int seedSet = static_cast<int>(seedPosition);
            const float seedFraction = seedPosition - static_cast<float>(seedSet);
            const float seedEased = seedFraction * seedFraction * (3.0f - 2.0f * seedFraction);

            // SPAN: noon is one pitch. Either side fans the cluster out.
            const float spanBipolar = 2.0f * span - 1.0f;
            const float factor = 1.5f * spanBipolar * std::abs(spanBipolar);
            const float stereo = spanBipolar > 0.0f ? spanBipolar : 0.0f;

            const float warpBipolar = 2.0f * warp - 1.0f;
            const float crossOctaves =
                warpBipolar > 0.0f ? 1.5f * std::pow(warpBipolar, 1.5f) : 0.0f;

            for (size_t i = 0; i < numOscillators; ++i)
            {
                const int line = static_cast<int>(i);
                const size_t a = static_cast<size_t>(positionA);

                const auto pattern = [&](int offset)
                {
                    const float x = seedPattern(seedSet, line + offset);
                    const float y = seedPattern(seedSet + 1, line + offset);
                    return 2.0f * (x + seedEased * (y - x)) - 1.0f;
                };

                const float clusterOffset =
                    offsets[a][i] + eased * (offsets[a + 1][i] - offsets[a][i]);

                float semitones = factor * clusterOffset + 5.0f * pattern(0);

                if (quantise)
                    semitones = snapToMajor(semitones);

                glidedSemitones[i] = jump
                    ? semitones
                    : glidedSemitones[i] + pitchSlew * (semitones - glidedSemitones[i]);

                ratio[i] = std::exp2((glidedSemitones[i] + baseCents[i] * 0.01f) / 12.0f);

                // The wave comes from the two neighbouring positions, each
                // moved by SEED, and the two are crossfaded.
                const float seedWave = 3.5f * pattern(8);
                const float waveA = reflect(waves[a][i] + seedWave);
                const float waveB = reflect(waves[a + 1][i] + seedWave);

                const float frequency = std::max(hz * ratio[i], 1.0f) * std::exp2(crossOctaves);

                const float limit = std::clamp(
                    0.45f * sampleRate / frequency, 1.0f,
                    static_cast<float>(numHarmonics));

                for (size_t k = 0; k < static_cast<size_t>(numHarmonics); ++k)
                {
                    const float x = waveHarmonic(waveA, k);
                    const float y = waveHarmonic(waveB, k);
                    const float taper = std::clamp(limit - static_cast<float>(k), 0.0f, 1.0f);
                    const float target = (x + eased * (y - x)) * taper;

                    coefficients[i][k] = jump
                        ? target
                        : coefficients[i][k] + 0.35f * (target - coefficients[i][k]);
                }

                float peak = 0.001f;

                for (int j = 0; j < 48; ++j)
                {
                    const float angle = twoPiFloat * static_cast<float>(j) / 48.0f;
                    peak = std::max(peak, std::abs(shape(i, std::cos(angle), std::sin(angle))));
                }

                normalise[i] = 1.0f / peak;

                const float pan = (panPositions[i] * stereo + 1.0f) * 0.7853981634f;
                gainLeft[i] = std::cos(pan);
                gainRight[i] = std::sin(pan);
            }
        }

        float sampleRate = 44100.0f;
        float slew = 0.0f, knobSlew = 0.0f, seedSlew = 0.0f, pitchSlew = 0.0f;

        std::array<std::array<std::array<float, numHarmonics>, numFrames>, numSets> tables {};
        std::array<std::array<float, numHarmonics>, numFrames> blended {};
        std::array<std::array<float, numHarmonics>, numOscillators> coefficients {};
        std::array<float, numOscillators> normalise {};

        std::array<float, numOscillators> phase {};
        std::array<float, numOscillators> previous {};
        std::array<float, numOscillators> glidedSemitones {};
        std::array<float, numOscillators> ratio { 1.0f, 1.0f, 1.0f, 1.0f };
        std::array<float, numOscillators> gainLeft { 0.7071f, 0.7071f, 0.7071f, 0.7071f };
        std::array<float, numOscillators> gainRight { 0.7071f, 0.7071f, 0.7071f, 0.7071f };

        int controlCounter = 0;
        bool quantise = false;

        float targetHz = 130.81f, hz = 130.81f;
        float targetWarp = 0.5f, warp = 0.5f;
        float targetSpan = 0.5f, span = 0.5f;
        float targetMorph = 0.0f, morph = 0.0f;
        float targetScan = 0.0f, scan = 0.0f;
        float targetSeed = 0.0f, seed = 0.0f;

        bool needsSnap = true;
    };

    //==========================================================================
    // Plain test-tone source: sine, square, saw and noise, all running at once
    // so the plugin can crossfade between them. Pitch follows the played note.
    class SimpleTone
    {
    public:
        void prepare(double newSampleRate)
        {
            sampleRate = static_cast<float>(newSampleRate);
            slew = 1.0f - std::exp(-1.0f / (sampleRate * 0.008f));
            reset();
        }

        void reset()
        {
            phase = 0.0f;
            noiseStateLeft = 0x12345678u;
            noiseStateRight = 0x9E3779B9u;
            needsSnap = true;
        }

        void setFrequency(float newHz) noexcept
        {
            targetHz = std::clamp(newHz, 5.0f, sampleRate * 0.4f);

            if (needsSnap)
            {
                hz = targetHz;
                needsSnap = false;
            }
        }

        // Each output is already scaled to a similar loudness.
        void process(float& sine, float& square, float& saw,
                     float& noiseLeft, float& noiseRight) noexcept
        {
            hz += slew * (targetHz - hz);

            const float step = std::clamp(hz / sampleRate, 0.0f, 0.45f);

            phase += step;

            if (phase >= 1.0f)
                phase -= 1.0f;

            float shifted = phase + 0.5f;

            if (shifted >= 1.0f)
                shifted -= 1.0f;

            sine = 0.8f * std::sin(twoPiFloat * phase);

            square = 0.5f * ((phase < 0.5f ? 1.0f : -1.0f)
                             + polyBlep(phase, step)
                             - polyBlep(shifted, step));

            saw = 0.7f * (2.0f * phase - 1.0f - polyBlep(phase, step));

            noiseLeft = 0.7f * nextNoise(noiseStateLeft);
            noiseRight = 0.7f * nextNoise(noiseStateRight);
        }

    private:
        // White noise, from a small repeatable random number generator.
        static float nextNoise(std::uint32_t& state) noexcept
        {
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;

            return static_cast<float>(state) / 2147483648.0f - 1.0f;
        }

        float sampleRate = 44100.0f;
        float slew = 0.0f;
        float phase = 0.0f;
        float targetHz = 130.81f, hz = 130.81f;
        std::uint32_t noiseStateLeft = 0x12345678u;
        std::uint32_t noiseStateRight = 0x9E3779B9u;
        bool needsSnap = true;
    };

    //==========================================================================
    // A sine one octave below whatever pitch it is given.
    class SubOscillator
    {
    public:
        void prepare(double newSampleRate)
        {
            sampleRate = static_cast<float>(newSampleRate);
            slew = 1.0f - std::exp(-1.0f / (sampleRate * 0.008f));
            reset();
        }

        void reset()
        {
            phase = 0.0f;
            needsSnap = true;
        }

        void setFrequency(float newHz) noexcept
        {
            targetHz = std::clamp(newHz, 2.5f, sampleRate * 0.2f);

            if (needsSnap)
            {
                hz = targetHz;
                needsSnap = false;
            }
        }

        float process() noexcept
        {
            hz += slew * (targetHz - hz);

            phase += hz / sampleRate;

            if (phase >= 1.0f)
                phase -= 1.0f;

            return 0.8f * std::sin(twoPiFloat * phase);
        }

    private:
        float sampleRate = 44100.0f;
        float slew = 0.0f;
        float phase = 0.0f;
        float targetHz = 65.4f, hz = 65.4f;
        bool needsSnap = true;
    };

    //==========================================================================
    // Attack is a straight ramp. Decay and release curve downward, which is
    // how most envelopes sound natural. Sustain follows its knob.
    class Adsr
    {
    public:
        void prepare(double newSampleRate)
        {
            sampleRate = static_cast<float>(newSampleRate);
            reset();
        }

        void reset()
        {
            stage = Stage::idle;
            level = 0.0f;
        }

        void setTimes(float attackSeconds, float decaySeconds,
                      float sustain, float releaseSeconds) noexcept
        {
            attackStep = 1.0f / (std::max(attackSeconds, 0.0005f) * sampleRate);

            // Reach about 99% of the way in the stated time.
            // expm1 keeps these accurate when the times are very long.
            decayCoefficient = -std::expm1(-4.6f / (std::max(decaySeconds, 0.001f) * sampleRate));
            releaseCoefficient = -std::expm1(-4.6f / (std::max(releaseSeconds, 0.001f) * sampleRate));

            sustainLevel = std::clamp(sustain, 0.0f, 1.0f);
        }

        // A new note restarts the attack from wherever the level is now.
        void trigger() noexcept { stage = Stage::attack; }

        float process(bool gate) noexcept
        {
            if (gate)
            {
                if (stage == Stage::idle)
                    stage = Stage::attack;
            }
            else if (stage != Stage::idle && stage != Stage::release)
            {
                stage = Stage::release;
            }

            switch (stage)
            {
                case Stage::attack:
                    level += attackStep;

                    if (level >= 1.0f)
                    {
                        level = 1.0f;
                        stage = Stage::decay;
                    }
                    break;

                case Stage::decay:
                    level += decayCoefficient * (sustainLevel - level);

                    if (std::abs(level - sustainLevel) < 1.0e-4f)
                    {
                        level = sustainLevel;
                        stage = Stage::sustain;
                    }
                    break;

                case Stage::sustain:
                    level += decayCoefficient * (sustainLevel - level);
                    break;

                case Stage::release:
                    level -= releaseCoefficient * level;

                    if (level < 1.0e-4f)
                    {
                        level = 0.0f;
                        stage = Stage::idle;
                    }
                    break;

                case Stage::idle:
                    break;
            }

            return level;
        }

    private:
        enum class Stage { idle, attack, decay, sustain, release };

        float sampleRate = 44100.0f;
        Stage stage = Stage::idle;
        float level = 0.0f;
        float attackStep = 0.01f;
        float decayCoefficient = 0.001f;
        float releaseCoefficient = 0.001f;
        float sustainLevel = 0.7f;
    };

    //==========================================================================
    // Short modulated delays that thicken and widen the signal.
    class StereoChorus
    {
    public:
        void prepare(double newSampleRate)
        {
            sampleRate = static_cast<float>(newSampleRate);

            int size = 1;
            const int needed = static_cast<int>(sampleRate * 0.06f);

            while (size < needed)
                size <<= 1;

            for (auto& line : lines)
            {
                line.assign(static_cast<size_t>(size), 0.0f);
            }

            mask = size - 1;
            slew = 1.0f - std::exp(-1.0f / (sampleRate * 0.02f));
            reset();
        }

        void reset()
        {
            for (auto& line : lines)
                std::fill(line.begin(), line.end(), 0.0f);

            writePosition = 0;
            mix = targetMix;
        }

        // 0 is dry, 1 is the full chorus.
        void setMix(float newMix) noexcept { targetMix = newMix; }

        void process(float inLeft, float inRight,
                     float& outLeft, float& outRight) noexcept
        {
            mix += slew * (targetMix - mix);

            lines[0][static_cast<size_t>(writePosition)] = inLeft;
            lines[1][static_cast<size_t>(writePosition)] = inRight;

            if (mix < 0.0001f)
            {
                advance();
                outLeft = inLeft;
                outRight = inRight;
                return;
            }

            float wet[2] = { 0.0f, 0.0f };

            for (size_t channel = 0; channel < 2; ++channel)
            {
                float sum = 0.0f;

                for (size_t voice = 0; voice < 2; ++voice)
                {
                    const size_t index = channel * 2 + voice;

                    const float lfo = std::sin(phase[index]);

                    const float delay =
                        (baseMs[voice] + depthMs * lfo) * 0.001f * sampleRate;

                    sum += read(lines[channel], delay);
                }

                wet[channel] = sum * 0.5f;
            }

            outLeft = inLeft * (1.0f - 0.4f * mix) + wet[0] * 0.6f * mix;
            outRight = inRight * (1.0f - 0.4f * mix) + wet[1] * 0.6f * mix;

            advance();
        }

    private:
        void advance() noexcept
        {
            writePosition = (writePosition + 1) & mask;

            for (size_t i = 0; i < phase.size(); ++i)
            {
                phase[i] += twoPiFloat * rateHz[i] / sampleRate;

                if (phase[i] > twoPiFloat)
                    phase[i] -= twoPiFloat;
            }
        }

        float read(const std::vector<float>& line, float delay) const noexcept
        {
            const int whole = static_cast<int>(delay);
            const float fraction = delay - static_cast<float>(whole);

            const float a = line[static_cast<size_t>((writePosition - whole) & mask)];
            const float b = line[static_cast<size_t>((writePosition - whole - 1) & mask)];

            return a + fraction * (b - a);
        }

        float sampleRate = 44100.0f;
        float slew = 0.0f;
        float mix = 0.0f;
        float targetMix = 0.0f;

        std::array<std::vector<float>, 2> lines;
        int mask = 0;
        int writePosition = 0;

        // Two voices per channel. Right runs out of step with left.
        static constexpr float depthMs = 2.5f;
        static constexpr float baseMs[2] = { 11.0f, 17.0f };
        static constexpr float rateHz[4] = { 0.37f, 0.53f, 0.43f, 0.61f };

        std::array<float, 4> phase { 0.0f, 1.6f, 3.1f, 4.7f };
    };

    //==========================================================================
    // FIELD sweeps a filter's centre frequency. Noon leaves the sound alone.
    // Counter-clockwise closes a low-pass. Clockwise closes a high-pass.
    // FUSE clockwise adds resonance and moves toward a band-pass shape.
    class StereoFilter
    {
    public:
        void prepare(double newSampleRate)
        {
            sampleRate = static_cast<float>(newSampleRate);
            slew = 1.0f - std::exp(-1.0f / (sampleRate * 0.02f));
            reset();
        }

        void reset()
        {
            for (auto& s : state)
                s = {};

            field = targetField;
            fuse = targetFuse;
            band = targetBand;
        }

        // bandMorph (0 to 1) moves the shape toward band-pass without
        // adding resonance. It only acts where the filter is working.
        void setParameters(float newField, float newFuse, float newBandMorph = 0.0f) noexcept
        {
            targetField = newField;
            targetFuse = newFuse;
            targetBand = newBandMorph;
        }

        void process(float inLeft, float inRight,
                     float& outLeft, float& outRight) noexcept
        {
            field += slew * (targetField - field);
            fuse += slew * (targetFuse - fuse);
            band += slew * (targetBand - band);

            const float fieldBipolar = 2.0f * field - 1.0f;
            const float amount = std::abs(fieldBipolar);
            const bool lowPass = fieldBipolar < 0.0f;

            const float cutoff = lowPass
                ? 18000.0f * std::pow(40.0f / 18000.0f, amount)
                : 20.0f * std::pow(8000.0f / 20.0f, amount);

            const float resonance = std::max(0.0f, 2.0f * fuse - 1.0f);
            const float q = 0.707f + 9.3f * resonance * resonance;
            const float shape = std::min(1.0f, 0.7f * resonance + band);

            const float g = std::tan(
                3.14159265f * std::min(cutoff, sampleRate * 0.45f) / sampleRate);

            const float k = 1.0f / q;
            const float a1 = 1.0f / (1.0f + g * (g + k));
            const float a2 = g * a1;
            const float a3 = g * a2;

            // The filter fades in over the first part of the knob travel,
            // so noon is completely clean.
            const float wet = std::min(1.0f, amount * 12.0f);

            const float inputs[2] = { inLeft, inRight };
            float outputs[2] = { inLeft, inRight };

            for (size_t channel = 0; channel < 2; ++channel)
            {
                auto& s = state[channel];

                const float v3 = inputs[channel] - s.s2;
                const float v1 = a1 * s.s1 + a2 * v3;
                const float v2 = s.s2 + a2 * s.s1 + a3 * v3;

                s.s1 = 2.0f * v1 - s.s1;
                s.s2 = 2.0f * v2 - s.s2;

                const float lowOut = v2;
                const float bandOut = k * v1;
                const float highOut = inputs[channel] - k * v1 - v2;

                const float main = lowPass ? lowOut : highOut;
                const float filtered = main + shape * (bandOut - main);

                outputs[channel] = inputs[channel]
                                 + wet * (filtered - inputs[channel]);
            }

            outLeft = outputs[0];
            outRight = outputs[1];
        }

    private:
        struct State
        {
            float s1 = 0.0f;
            float s2 = 0.0f;
        };

        float sampleRate = 44100.0f;
        float slew = 0.0f;

        float targetField = 0.5f, field = 0.5f;
        float targetFuse = 0.5f, fuse = 0.5f;
        float targetBand = 0.0f, band = 0.0f;

        std::array<State, 2> state {};
    };
}
