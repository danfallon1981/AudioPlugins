#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================

namespace
{
    // Level below which the clipper does nothing, so quiet signals stay clean.
    constexpr float softClipThreshold = 0.7f;

    // Gain at or below this many dB is treated as silence.
    constexpr float silenceDb = -59.9f;

    float softClip(float x) noexcept
    {
        const float magnitude = std::abs(x);

        if (magnitude <= softClipThreshold)
            return x;

        const float headroom = 1.0f - softClipThreshold;

        const float shaped =
            softClipThreshold
            + headroom * std::tanh((magnitude - softClipThreshold) / headroom);

        return std::copysign(shaped, x);
    }

    // Algorithms are numbered (selector A * 3) + selector B, from 0 to 8.
    // These four use the reflekta processor. The rest use the dungeon.
    bool usesReflekta(int algorithm) noexcept
    {
        return algorithm == 1 || algorithm == 5 || algorithm == 6 || algorithm == 8;
    }

    // Soft saturation. More gain drives it harder, with the level brought
    // back down a little so it does not get much louder.
    float saturate(float x, float drive) noexcept
    {
        return std::tanh(drive * x) / std::pow(drive, 0.35f);
    }

    juce::String bipolarToText(float value)
    {
        const int percent = juce::roundToInt((value * 2.0f - 1.0f) * 100.0f);

        return juce::String(percent > 0 ? "+" : "")
             + juce::String(percent) + "%";
    }

    float bipolarFromText(const juce::String& text)
    {
        const float percent =
            text.retainCharacters("0123456789.-+").getFloatValue();

        return juce::jlimit(0.0f, 1.0f, (percent / 100.0f + 1.0f) * 0.5f);
    }

    juce::String percentToText(float value)
    {
        return juce::String(juce::roundToInt(value * 100.0f)) + "%";
    }

    float percentFromText(const juce::String& text)
    {
        const float percent =
            text.retainCharacters("0123456789.-").getFloatValue();

        return juce::jlimit(0.0f, 1.0f, percent / 100.0f);
    }

    juce::String semitonesToText(float value)
    {
        const float semitones = (value - 0.5f) * 48.0f;

        return juce::String(semitones > 0.05f ? "+" : "")
             + juce::String(semitones, 1) + " st";
    }

    float semitonesFromText(const juce::String& text)
    {
        const float semitones =
            text.retainCharacters("0123456789.-+").getFloatValue();

        return juce::jlimit(0.0f, 1.0f, semitones / 48.0f + 0.5f);
    }

    juce::String mixToText(float value)
    {
        return juce::String(juce::roundToInt(value * 100.0f)) + "% wet";
    }

    // The generator knob is shaped so the first part of its travel is very
    // quiet, which makes a slow fade-in easy. Full travel is about -1 dB.
    constexpr float generatorMaxGain = 0.9f;

    float generatorKnobToGain(float knob) noexcept
    {
        return generatorMaxGain * knob * knob;
    }

    juce::String generatorLevelToText(float value)
    {
        if (value < 0.001f)
            return "-inf";

        return juce::String(
            juce::Decibels::gainToDecibels(generatorKnobToGain(value)), 1) + " dB";
    }

    float generatorLevelFromText(const juce::String& text)
    {
        if (text.containsIgnoreCase("inf"))
            return 0.0f;

        const float db = text.retainCharacters("0123456789.-+").getFloatValue();
        const float gain = juce::Decibels::decibelsToGain(db);

        return juce::jlimit(0.0f, 1.0f, std::sqrt(gain / generatorMaxGain));
    }

    // The drift speed knob runs from one cycle in about 5.5 minutes to one
    // cycle in 2.5 seconds, on an exponential curve.
    constexpr float driftSlowestHz = 0.003f;
    constexpr float driftFastestHz = 0.4f;

    float driftSpeedToHz(float knob) noexcept
    {
        return driftSlowestHz
             * std::pow(driftFastestHz / driftSlowestHz, knob);
    }

    juce::String driftSpeedToText(float knob)
    {
        return juce::String(driftSpeedToHz(knob), 3) + " Hz";
    }

    float driftSpeedFromText(const juce::String& text)
    {
        const float hz = text.retainCharacters("0123456789.").getFloatValue();

        if (hz <= driftSlowestHz)
            return 0.0f;

        return juce::jlimit(
            0.0f, 1.0f,
            std::log(hz / driftSlowestHz) / std::log(driftFastestHz / driftSlowestHz));
    }

    // Envelope times.
    //   Attack:  0 ms to 20 s. Fine steps at the short end, long reach at the top.
    //   Decay:   1 ms to 60 s, on an exponential curve.
    //   Release: 1 ms to 60 s, on an exponential curve.
    constexpr float attackMaxSeconds = 20.0f;
    constexpr float attackCurve = 20000.0f;
    constexpr float longestSeconds = 60.0f;
    constexpr float shortestSeconds = 0.001f;

    float envAttackSeconds(float k) noexcept
    {
        return attackMaxSeconds * (std::pow(attackCurve, k) - 1.0f) / (attackCurve - 1.0f);
    }

    float envAttackKnob(float seconds) noexcept
    {
        seconds = juce::jlimit(0.0f, attackMaxSeconds, seconds);

        return std::log(1.0f + seconds * (attackCurve - 1.0f) / attackMaxSeconds)
             / std::log(attackCurve);
    }

    float envLongSeconds(float k) noexcept
    {
        return shortestSeconds * std::pow(longestSeconds / shortestSeconds, k);
    }

    float envLongKnob(float seconds) noexcept
    {
        seconds = juce::jlimit(shortestSeconds, longestSeconds, seconds);

        return std::log(seconds / shortestSeconds)
             / std::log(longestSeconds / shortestSeconds);
    }

    float envDecaySeconds(float k) noexcept { return envLongSeconds(k); }
    float envReleaseSeconds(float k) noexcept { return envLongSeconds(k); }

    // Shows 0.00 ms, 1.00 ms, 12.5 ms, 250 ms, 2.50 s, 20.0 s.
    juce::String secondsToText(float seconds)
    {
        const float milliseconds = seconds * 1000.0f;

        if (milliseconds < 10.0f)
            return juce::String(milliseconds, 2) + " ms";

        if (milliseconds < 100.0f)
            return juce::String(milliseconds, 1) + " ms";

        if (milliseconds < 1000.0f)
            return juce::String(juce::roundToInt(milliseconds)) + " ms";

        if (seconds < 10.0f)
            return juce::String(seconds, 2) + " s";

        return juce::String(seconds, 1) + " s";
    }

    // Reads a time such as "250 ms" or "1.5 s".
    float textToSeconds(const juce::String& text)
    {
        const float value = text.retainCharacters("0123456789.").getFloatValue();

        return text.containsIgnoreCase("ms") ? value * 0.001f : value;
    }

    juce::String decibelsToText(float value)
    {
        if (value <= silenceDb)
            return "-inf";

        return juce::String(value, 1) + " dB";
    }

    float decibelsFromText(const juce::String& text)
    {
        if (text.containsIgnoreCase("inf"))
            return -60.0f;

        return text.retainCharacters("0123456789.-+").getFloatValue();
    }
}

//==============================================================================

OortAudioProcessor::OortAudioProcessor()
    : AudioProcessor(
        BusesProperties()
            .withInput("Input", juce::AudioChannelSet::stereo(), true)
            .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "OORT_STATE", createParameterLayout())
{
    inputDbParam = apvts.getRawParameterValue("INPUT");
    outputDbParam = apvts.getRawParameterValue("OUTPUT");

    timeParam = apvts.getRawParameterValue("TIME");
    formParam = apvts.getRawParameterValue("FORM");
    feedParam = apvts.getRawParameterValue("FEED");
    cellParam = apvts.getRawParameterValue("CELL");
    seedParam = apvts.getRawParameterValue("SEED");
    mixParam = apvts.getRawParameterValue("MIX");

    basisParam = apvts.getRawParameterValue("BASIS");
    spanParam = apvts.getRawParameterValue("SPAN");
    warpParam = apvts.getRawParameterValue("WARP");
    morphParam = apvts.getRawParameterValue("MORPH");
    scanParam = apvts.getRawParameterValue("SCAN");
    fieldParam = apvts.getRawParameterValue("FIELD");
    fuseParam = apvts.getRawParameterValue("FUSE");
    selectorAParam = apvts.getRawParameterValue("SEL_A");
    selectorBParam = apvts.getRawParameterValue("SEL_B");
    vcaSourceParam = apvts.getRawParameterValue("VCA_SRC");
    generatorLevelParam = apvts.getRawParameterValue("GEN_LEVEL");
    generatorWaveParam = apvts.getRawParameterValue("GEN_WAVE");
    subParam = apvts.getRawParameterValue("SUB");
    envOnParam = apvts.getRawParameterValue("ENV_ON");
    envAttackParam = apvts.getRawParameterValue("ENV_A");
    envDecayParam = apvts.getRawParameterValue("ENV_D");
    envSustainParam = apvts.getRawParameterValue("ENV_S");
    envReleaseParam = apvts.getRawParameterValue("ENV_R");

    morphCvParam = apvts.getRawParameterValue("MORPH_CV");
    basisCvParam = apvts.getRawParameterValue("BASIS_CV");
    fieldCvParam = apvts.getRawParameterValue("FIELD_CV");
    timeCvParam = apvts.getRawParameterValue("TIME_CV");
    formCvParam = apvts.getRawParameterValue("FORM_CV");
    driftDepthParam = apvts.getRawParameterValue("DRIFT");
    driftSpeedParam = apvts.getRawParameterValue("DRIFT_SPEED");

    startTimerHz(30);
}

//==============================================================================

juce::AudioProcessorValueTreeState::ParameterLayout
OortAudioProcessor::createParameterLayout()
{
    using Float = juce::AudioParameterFloat;
    using Attributes = juce::AudioParameterFloatAttributes;

    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    const juce::NormalisableRange<float> knobRange(0.0f, 1.0f);

    // Knobs with a neutral position at 12 o'clock. Shown as -100% to +100%.
    auto addBipolar = [&](const char* id, const char* name)
    {
        layout.add(std::make_unique<Float>(
            juce::ParameterID { id, 1 },
            name,
            knobRange,
            0.5f,
            Attributes()
                .withStringFromValueFunction(
                    [](float v, int) { return bipolarToText(v); })
                .withValueFromStringFunction(
                    [](const juce::String& t) { return bipolarFromText(t); })));
    };

    // Knobs that scan from zero upwards. Shown as 0% to 100%.
    auto addUnipolar = [&](const char* id, const char* name, float defaultValue)
    {
        layout.add(std::make_unique<Float>(
            juce::ParameterID { id, 1 },
            name,
            knobRange,
            defaultValue,
            Attributes()
                .withStringFromValueFunction(
                    [](float v, int) { return percentToText(v); })
                .withValueFromStringFunction(
                    [](const juce::String& t) { return percentFromText(t); })));
    };

    // Generator
    layout.add(std::make_unique<Float>(
        juce::ParameterID { "BASIS", 1 },
        "Tune",
        knobRange,
        0.5f,
        Attributes()
            .withStringFromValueFunction(
                [](float v, int) { return semitonesToText(v); })
            .withValueFromStringFunction(
                [](const juce::String& t) { return semitonesFromText(t); })));

    addBipolar("SPAN", "Spread");
    addBipolar("WARP", "Modulate");
    addUnipolar("MORPH", "Timbre", 0.0f);
    addUnipolar("SCAN", "Mutate", 0.0f);
    addUnipolar("SEED", "Seed", 0.0f);
    addBipolar("FUSE", "Texture");
    addBipolar("FIELD", "Shade");

    // Processor
    addUnipolar("TIME", "Time", 0.5f);
    addUnipolar("FORM", "Diffuse", 0.0f);
    addBipolar("FEED", "Feedback");
    addBipolar("CELL", "Skew");

    layout.add(std::make_unique<Float>(
        juce::ParameterID { "MIX", 1 },
        "Mix",
        knobRange,
        0.5f,
        Attributes()
            .withStringFromValueFunction(
                [](float v, int) { return mixToText(v); })
            .withValueFromStringFunction(
                [](const juce::String& t) { return percentFromText(t); })));

    // Attenuverters for the five CV destinations. 12 o'clock is zero.
    addBipolar("MORPH_CV", "Timbre CV");
    addBipolar("BASIS_CV", "Tune CV");
    addBipolar("FIELD_CV", "Shade CV");
    addBipolar("TIME_CV", "Time CV");
    addBipolar("FORM_CV", "Diffuse CV");

    // Slow drift. Depth zero leaves every algorithm exactly as it was.
    addUnipolar("DRIFT", "Drift Depth", 0.0f);

    layout.add(std::make_unique<Float>(
        juce::ParameterID { "DRIFT_SPEED", 1 },
        "Drift Speed",
        knobRange,
        0.5f,
        Attributes()
            .withStringFromValueFunction(
                [](float v, int) { return driftSpeedToText(v); })
            .withValueFromStringFunction(
                [](const juce::String& t) { return driftSpeedFromText(t); })));

    // Input and output volume. Unity (0 dB) sits at 12 o'clock.
    auto makeDbRange = [](float minDb, float maxDb)
    {
        juce::NormalisableRange<float> range(minDb, maxDb, 0.1f);
        range.setSkewForCentre(0.0f);
        return range;
    };

    layout.add(std::make_unique<Float>(
        juce::ParameterID { "INPUT", 1 },
        "Input",
        makeDbRange(-60.0f, 30.0f),
        0.0f,
        Attributes()
            .withStringFromValueFunction(
                [](float v, int) { return decibelsToText(v); })
            .withValueFromStringFunction(
                [](const juce::String& t) { return decibelsFromText(t); })));

    layout.add(std::make_unique<Float>(
        juce::ParameterID { "OUTPUT", 1 },
        "Output",
        makeDbRange(-60.0f, 12.0f),
        0.0f,
        Attributes()
            .withStringFromValueFunction(
                [](float v, int) { return decibelsToText(v); })
            .withValueFromStringFunction(
                [](const juce::String& t) { return decibelsFromText(t); })));

    // The two three-position switches. Each combination is one algorithm.
    layout.add(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { "SEL_A", 1 },
        "Selector A",
        juce::StringArray { "1", "2", "3" },
        0));

    layout.add(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { "SEL_B", 1 },
        "Selector B",
        juce::StringArray { "1", "2", "3" },
        0));

    // What the GEN source plays. Algo is the selected algorithm's own
    // oscillators. The others are plain tones, available in every algorithm.
    layout.add(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { "GEN_WAVE", 1 },
        "Generator Wave",
        juce::StringArray { "Algo", "Sine", "Square", "Saw", "Noise" },
        0));

    // Sub oscillator, one octave below the generator pitch.
    layout.add(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { "SUB", 1 }, "Sub Oscillator", false));

    // Generator envelope. Off by default, so the generator drones as before.
    layout.add(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { "ENV_ON", 1 }, "Generator ADSR", false));

    const auto addEnvelopeTime = [&](const char* id, const char* name,
                                     float defaultKnob,
                                     float (*seconds)(float),
                                     float (*knob)(float))
    {
        layout.add(std::make_unique<Float>(
            juce::ParameterID { id, 1 },
            name,
            knobRange,
            defaultKnob,
            Attributes()
                .withStringFromValueFunction(
                    [seconds](float v, int) { return secondsToText(seconds(v)); })
                .withValueFromStringFunction(
                    [knob](const juce::String& t) { return knob(textToSeconds(t)); })));
    };

    addEnvelopeTime("ENV_A", "Generator Attack", 0.15f, envAttackSeconds, envAttackKnob);
    addEnvelopeTime("ENV_D", "Generator Decay", 0.45f, envDecaySeconds, envLongKnob);
    addUnipolar("ENV_S", "Generator Sustain", 0.7f);
    addEnvelopeTime("ENV_R", "Generator Release", 0.5f, envReleaseSeconds, envLongKnob);

    // Where the VCA gets its control signal. Open matches the hardware
    // with nothing patched in. Placeholder until the VCA is built.
    layout.add(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { "VCA_SRC", 1 },
        "VCA Source",
        juce::StringArray { "Open", "MIDI", "Audio" },
        0));

    // How loud the oscillators are. Starts silent, so Oort can be used as
    // an effect, and the generator can be faded in slowly.
    layout.add(std::make_unique<Float>(
        juce::ParameterID { "GEN_LEVEL", 1 },
        "Generator Level",
        knobRange,
        0.0f,
        Attributes()
            .withStringFromValueFunction(
                [](float v, int) { return generatorLevelToText(v); })
            .withValueFromStringFunction(
                [](const juce::String& t) { return generatorLevelFromText(t); })));

    // One on/off button per choice, for mapping to keys or MIDI notes.
    const auto addTrigger = [&](const char* id, const char* name)
    {
        layout.add(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID { id, 1 }, name, false));
    };

    addTrigger("SEL_A_1", "A Select 1");
    addTrigger("SEL_A_2", "A Select 2");
    addTrigger("SEL_A_3", "A Select 3");

    addTrigger("SEL_B_1", "B Select 1");
    addTrigger("SEL_B_2", "B Select 2");
    addTrigger("SEL_B_3", "B Select 3");

    addTrigger("VCA_1", "VCA Select Open");
    addTrigger("VCA_2", "VCA Select MIDI");
    addTrigger("VCA_3", "VCA Select Audio");

    addTrigger("GEN_WAVE_1", "Gen Select Algo");
    addTrigger("GEN_WAVE_2", "Gen Select Sine");
    addTrigger("GEN_WAVE_3", "Gen Select Square");
    addTrigger("GEN_WAVE_4", "Gen Select Saw");
    addTrigger("GEN_WAVE_5", "Gen Select Noise");

    return layout;
}

//==============================================================================

void OortAudioProcessor::prepareToPlay(double sampleRate, int)
{
    inputGain.reset(sampleRate, 0.02);
    outputGain.reset(sampleRate, 0.02);

    inputGain.setCurrentAndTargetValue(
        juce::Decibels::decibelsToGain(inputDbParam->load(), silenceDb));

    outputGain.setCurrentAndTargetValue(
        juce::Decibels::decibelsToGain(outputDbParam->load(), silenceDb));

    mixAmount.reset(sampleRate, 0.02);
    mixAmount.setCurrentAndTargetValue(mixParam->load());

    dungeon.prepare(sampleRate);
    reflekta.prepare(sampleRate);
    generator.prepare(sampleRate);
    shapePair.prepare(sampleRate);
    cluster.prepare(sampleRate);
    wavetable.prepare(sampleRate);
    clusterScan.prepare(sampleRate);
    simpleTone.prepare(sampleRate);
    sub.prepare(sampleRate);
    adsr.prepare(sampleRate);
    chorus.prepare(sampleRate);
    toneFilter.prepare(sampleRate);

    const auto coefficient = [sampleRate](double seconds)
    {
        return 1.0f - static_cast<float>(std::exp(-1.0 / (sampleRate * seconds)));
    };

    gateAttack = coefficient(0.003);
    gateRelease = coefficient(0.25);
    followAttack = coefficient(0.005);
    followRelease = coefficient(0.15);
    vcaSlew = coefficient(0.005);
    blendSlew = coefficient(0.03);

    {
        const int algorithm = static_cast<int>(selectorAParam->load()) * 3
                            + static_cast<int>(selectorBParam->load());

        const int wave = static_cast<int>(generatorWaveParam->load());

        weightA1B1 = (wave == 0 && algorithm == 0) ? 1.0f : 0.0f;
        weightA1B2 = (wave == 0 && algorithm == 1) ? 1.0f : 0.0f;
        weightA1B3 = (wave == 0 && algorithm == 2) ? 1.0f : 0.0f;
        weightWavetable = (wave == 0 && algorithm >= 3 && algorithm <= 5) ? 1.0f : 0.0f;
        weightClusterScan = (wave == 0 && algorithm >= 6) ? 1.0f : 0.0f;
        parallelSine = 0.0f;
        weightSine = wave == 1 ? 1.0f : 0.0f;
        weightSquare = wave == 2 ? 1.0f : 0.0f;
        weightSaw = wave == 3 ? 1.0f : 0.0f;
        weightNoise = wave == 4 ? 1.0f : 0.0f;
        weightSub = subParam->load() > 0.5f ? 1.0f : 0.0f;
        envelopeMix = envOnParam->load() > 0.5f ? 1.0f : 0.0f;
        noteOnPending = false;
        reflektaBlend = usesReflekta(algorithm) ? 1.0f : 0.0f;
        saturationAmount = 0.0f;
    }

    gateEnvelope = 0.0f;
    inputEnvelope = 0.0f;
    cvSignal = 0.0f;
    vcaGain = static_cast<int>(vcaSourceParam->load()) == 0 ? 1.0f : 0.0f;

    noteCount = 0;
    currentNote = 48;

    generatorLevel.reset(sampleRate, 0.02);
    generatorLevel.setCurrentAndTargetValue(0.0f);
}

bool OortAudioProcessor::isBusesLayoutSupported(
    const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    const auto& input = layouts.getMainInputChannelSet();

    return input == juce::AudioChannelSet::stereo() || input.isDisabled();
}

//==============================================================================

void OortAudioProcessor::processBlock(
    juce::AudioBuffer<float>& buffer,
    juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();

    // With no audio source selected in Live, start from silence.
    auto* inputBus = getBus(true, 0);

    if (inputBus == nullptr || ! inputBus->isEnabled())
        buffer.clear();

    inputGain.setTargetValue(
        juce::Decibels::decibelsToGain(inputDbParam->load(), silenceDb));

    outputGain.setTargetValue(
        juce::Decibels::decibelsToGain(outputDbParam->load(), silenceDb));

    mixAmount.setTargetValue(mixParam->load());

    // Knob positions for this block.
    const float morphKnob = morphParam->load();
    const float basisKnob = basisParam->load();
    const float fieldKnob = fieldParam->load();
    const float timeKnob = timeParam->load();
    const float formKnob = formParam->load();
    const float fuse = fuseParam->load();

    // Attenuverters. 12 o'clock is zero, clockwise adds the control signal
    // and counter-clockwise subtracts it.
    const float morphAttenuverter = 2.0f * morphCvParam->load() - 1.0f;
    const float basisAttenuverter = 2.0f * basisCvParam->load() - 1.0f;
    const float fieldAttenuverter = 2.0f * fieldCvParam->load() - 1.0f;
    const float timeAttenuverter = 2.0f * timeCvParam->load() - 1.0f;
    const float formAttenuverter = 2.0f * formCvParam->load() - 1.0f;

    // Which algorithm is selected, and what it uses.
    const int algorithm = juce::jlimit(0, 2, static_cast<int>(selectorAParam->load())) * 3
                        + juce::jlimit(0, 2, static_cast<int>(selectorBParam->load()));

    // GEN plays either the algorithm's own oscillators (Algo) or a plain tone.
    const int generatorWave = juce::jlimit(0, 4, static_cast<int>(generatorWaveParam->load()));
    const bool algorithmOscillators = generatorWave == 0;
    const bool generatorBuilt = ! algorithmOscillators || algorithm <= 8;
    const bool wantsReflekta = usesReflekta(algorithm);

    // FUSE means different things in different algorithms. In A1B2 it is
    // audio-rate delay modulation counter-clockwise and saturation clockwise.
    // In A1B1 it is chorus counter-clockwise and resonance clockwise.
    const bool fuseIsDrive = algorithm == 1;

    // In A1B3, FUSE is chorus counter-clockwise and noise modulation of the
    // oscillators clockwise.
    const bool fuseIsNoise = algorithm == 2;

    // The wavetable algorithms (A2B1 to A2B3) each use FUSE differently.
    //   A2B1  counter-clockwise: a parallel sine joins and the filter moves
    //         toward band-pass. Clockwise: chorus, then filter resonance.
    //   A2B2  chorus either way. Clockwise also adds filter resonance.
    //   A2B3  counter-clockwise: the oscillators modulate the delay times.
    //         Clockwise: each oscillator is wavefolded.
    const bool isWavetable = algorithm >= 3 && algorithm <= 5;

    // A3B1 to A3B3 share one FUSE: stereo chorus counter-clockwise, and
    // saturation (mix and gain, after the VCA) clockwise.
    const bool isClusterScan = algorithm >= 6;
    const bool hasSaturation = fuseIsDrive || isClusterScan;

    const float fuseLow = juce::jmax(0.0f, 1.0f - 2.0f * fuse);
    const float fuseHigh = juce::jmax(0.0f, 2.0f * fuse - 1.0f);

    // Processor settings that have no attenuverter.
    oort::ProcessorParams processorParams;
    processorParams.feed = feedParam->load();
    processorParams.cell = cellParam->load();
    processorParams.seed = seedParam->load();
    processorParams.audioMod = (fuseIsDrive || algorithm == 5) ? fuseLow : 0.0f;

    generatorLevel.setTargetValue(
        generatorBuilt ? generatorKnobToGain(generatorLevelParam->load()) : 0.0f);

    const float weightTargetSub = subParam->load() > 0.5f ? 1.0f : 0.0f;
    const float envelopeTarget = envOnParam->load() > 0.5f ? 1.0f : 0.0f;

    adsr.setTimes(envAttackSeconds(envAttackParam->load()),
                  envDecaySeconds(envDecayParam->load()),
                  envSustainParam->load(),
                  envReleaseSeconds(envReleaseParam->load()));

    const float weightTargetA1B1 = (algorithmOscillators && algorithm == 0) ? 1.0f : 0.0f;
    const float weightTargetA1B2 = (algorithmOscillators && algorithm == 1) ? 1.0f : 0.0f;
    const float weightTargetA1B3 = (algorithmOscillators && algorithm == 2) ? 1.0f : 0.0f;
    const float weightTargetWavetable = (algorithmOscillators && isWavetable) ? 1.0f : 0.0f;
    const float weightTargetClusterScan = (algorithmOscillators && isClusterScan) ? 1.0f : 0.0f;
    const float parallelSineTarget = algorithm == 3 ? 0.5f * fuseLow : 0.0f;
    const float weightTargetSine = generatorWave == 1 ? 1.0f : 0.0f;
    const float weightTargetSquare = generatorWave == 2 ? 1.0f : 0.0f;
    const float weightTargetSaw = generatorWave == 3 ? 1.0f : 0.0f;
    const float weightTargetNoise = generatorWave == 4 ? 1.0f : 0.0f;
    const float blendTarget = wantsReflekta ? 1.0f : 0.0f;
    const float saturationTarget = hasSaturation ? fuseHigh : 0.0f;

    oort::AnalogPairParams generatorParams;
    generatorParams.warp = warpParam->load();
    generatorParams.span = spanParam->load();
    generatorParams.scan = scanParam->load();
    generatorParams.seed = seedParam->load();
    generatorParams.noiseMod = fuseIsNoise ? fuseHigh : 0.0f;
    generatorParams.fold = algorithm == 5 ? fuseHigh : 0.0f;
    generatorParams.phaseMode = algorithm == 3 ? 0.0f : 1.0f;
    generatorParams.quantise = algorithm == 6 ? 1.0f : 0.0f;

    // BASIS transposes the played note by up to two octaves either way.
    float basisEffective = basisKnob;

    const auto updatePitch = [&]
    {
        const float semitones = static_cast<float>(currentNote)
                              + (basisEffective - 0.5f) * 48.0f;

        generatorParams.baseHz = 440.0f * std::exp2((semitones - 69.0f) / 12.0f);
        generator.setParameters(generatorParams);
        shapePair.setParameters(generatorParams);
        cluster.setParameters(generatorParams);
        wavetable.setParameters(generatorParams);
        clusterScan.setParameters(generatorParams);
        simpleTone.setFrequency(generatorParams.baseHz);
        sub.setFrequency(generatorParams.baseHz * 0.5f);
    };

    // Drift. At full depth and a full attenuverter, a destination can swing
    // by 35% of its range either way. BASIS and TIME cover a lot of ground,
    // so they get a smaller share. Order: MORPH, BASIS, FIELD, TIME, FORM.
    const float driftDepth = driftDepthParam->load();
    const float driftAmount = 0.35f * driftDepth * driftDepth;

    const double driftStep = 6.283185307179586
        * static_cast<double>(driftSpeedToHz(driftSpeedParam->load()))
        / getSampleRate();

    constexpr std::array<double, 5> driftRate { 1.00, 1.31, 0.77, 1.73, 0.57 };
    constexpr std::array<float, 5> driftScale { 1.0f, 0.06f, 1.0f, 0.4f, 1.0f };

    // The control signal and the drift move each of the five knobs. This is
    // applied every 32 samples, which is fast enough because the sections
    // below smooth every change.
    const auto updateControl = [&]
    {
        std::array<float, 5> drift {};

        if (driftAmount > 0.0f)
        {
            for (size_t i = 0; i < drift.size(); ++i)
                drift[i] = driftAmount * driftScale[i]
                         * (0.75f * static_cast<float>(std::sin(driftPhaseSlow[i]))
                            + 0.25f * static_cast<float>(std::sin(driftPhaseFast[i])));
        }

        const auto modulated = [this](float knob, float attenuverter, float driftValue)
        {
            return juce::jlimit(
                0.0f, 1.0f, knob + attenuverter * (cvSignal + driftValue));
        };

        generatorParams.morph = modulated(morphKnob, morphAttenuverter, drift[0]);
        basisEffective = modulated(basisKnob, basisAttenuverter, drift[1]);

        processorParams.time = modulated(timeKnob, timeAttenuverter, drift[3]);
        processorParams.form = modulated(formKnob, formAttenuverter, drift[4]);
        dungeon.setParameters(processorParams);
        reflekta.setParameters(processorParams);

        toneFilter.setParameters(modulated(fieldKnob, fieldAttenuverter, drift[2]),
                                 (hasSaturation || fuseIsNoise || algorithm == 5) ? 0.5f : fuse,
                                 algorithm == 3 ? fuseLow : 0.0f);

        updatePitch();
    };

    // Chorus: A1B2 and A2B3 have none. A2B1 has it clockwise. A2B2 has it
    // both ways. The rest have it counter-clockwise.
    float chorusMix = fuseLow;

    if (fuseIsDrive || algorithm == 5)
        chorusMix = 0.0f;
    else if (algorithm == 3)
        chorusMix = fuseHigh;
    else if (algorithm == 4)
        chorusMix = juce::jmax(fuseLow, fuseHigh);

    chorus.setMix(chorusMix);

    const int vcaSource = static_cast<int>(vcaSourceParam->load());

    // With nothing driving the VCA, a small steady offset is used instead, so
    // the attenuverters work as fine-tune controls. This matches the hardware.
    constexpr float openControlOffset = 0.1f;

    float inputPeak = 0.0f;
    float outputPeak = 0.0f;

    constexpr float halfPi = juce::MathConstants<float>::halfPi;

    auto midiIterator = midiMessages.begin();
    const auto midiEnd = midiMessages.end();

    for (int sample = 0; sample < numSamples; ++sample)
    {
        // MIDI notes, at their exact position in the block.
        bool pitchChanged = false;

        while (midiIterator != midiEnd
               && (*midiIterator).samplePosition <= sample)
        {
            if (handleMidiMessage((*midiIterator).getMessage()))
                pitchChanged = true;

            ++midiIterator;
        }

        // A new note restarts the generator envelope.
        if (noteOnPending)
        {
            adsr.trigger();
            noteOnPending = false;
        }

        // Each destination has its own slow wave, plus a second wave at an
        // unrelated rate that keeps the path from repeating exactly.
        constexpr double twoPi = 6.283185307179586;

        for (size_t i = 0; i < driftPhaseSlow.size(); ++i)
        {
            driftPhaseSlow[i] += driftStep * driftRate[i];
            driftPhaseFast[i] += driftStep * driftRate[i] * 2.31;

            if (driftPhaseSlow[i] > twoPi)
                driftPhaseSlow[i] -= twoPi;

            if (driftPhaseFast[i] > twoPi)
                driftPhaseFast[i] -= twoPi;
        }

        if ((sample & 31) == 0)
            updateControl();
        else if (pitchChanged)
            updatePitch();

        const float inGain = inputGain.getNextValue();
        const float outGain = outputGain.getNextValue();
        const float mix = mixAmount.getNextValue();

        // Input volume with soft clipping.
        const float left = softClip(buffer.getSample(0, sample) * inGain);

        const float right = numChannels > 1
            ? softClip(buffer.getSample(1, sample) * inGain)
            : left;

        inputPeak = juce::jmax(inputPeak, std::abs(left), std::abs(right));

        // Every source runs all the time. The selected one is the one heard,
        // and changing the selection is a short crossfade.
        weightA1B1 += blendSlew * (weightTargetA1B1 - weightA1B1);
        weightA1B2 += blendSlew * (weightTargetA1B2 - weightA1B2);
        weightA1B3 += blendSlew * (weightTargetA1B3 - weightA1B3);
        weightWavetable += blendSlew * (weightTargetWavetable - weightWavetable);
        parallelSine += blendSlew * (parallelSineTarget - parallelSine);
        weightClusterScan += blendSlew * (weightTargetClusterScan - weightClusterScan);
        weightSine += blendSlew * (weightTargetSine - weightSine);
        weightSquare += blendSlew * (weightTargetSquare - weightSquare);
        weightSaw += blendSlew * (weightTargetSaw - weightSaw);
        weightNoise += blendSlew * (weightTargetNoise - weightNoise);
        weightSub += blendSlew * (weightTargetSub - weightSub);
        envelopeMix += blendSlew * (envelopeTarget - envelopeMix);

        const float analogOut = generator.process();

        float shapeLeft = 0.0f;
        float shapeRight = 0.0f;
        float shapeModulator = 0.0f;
        shapePair.process(shapeLeft, shapeRight, shapeModulator);

        float clusterLeft = 0.0f;
        float clusterRight = 0.0f;
        cluster.process(clusterLeft, clusterRight);

        float tableLeft = 0.0f;
        float tableRight = 0.0f;
        float tableModulator = 0.0f;
        wavetable.process(tableLeft, tableRight, tableModulator);

        float scanLeft = 0.0f;
        float scanRight = 0.0f;
        clusterScan.process(scanLeft, scanRight);

        float toneSine = 0.0f;
        float toneSquare = 0.0f;
        float toneSaw = 0.0f;
        float noiseLeft = 0.0f;
        float noiseRight = 0.0f;
        simpleTone.process(toneSine, toneSquare, toneSaw, noiseLeft, noiseRight);

        const float level = generatorLevel.getNextValue();

        // The sub follows the generator pitch. The envelope runs all the time,
        // so switching it on in the middle of a note picks up where it is.
        const float subTone = sub.process() * 0.7f * weightSub;
        const float envelope = adsr.process(noteCount > 0);
        const float shaping = 1.0f + envelopeMix * (envelope - 1.0f);

        const float plainTone = toneSine * weightSine
                              + toneSquare * weightSquare
                              + toneSaw * weightSaw;

        const float generatedLeft =
            (analogOut * weightA1B1 + shapeLeft * weightA1B2
             + clusterLeft * weightA1B3 + tableLeft * weightWavetable + scanLeft * weightClusterScan
             + toneSine * parallelSine
             + plainTone + noiseLeft * weightNoise + subTone) * level * shaping;

        const float generatedRight =
            (analogOut * weightA1B1 + shapeRight * weightA1B2
             + clusterRight * weightA1B3 + tableRight * weightWavetable + scanRight * weightClusterScan
             + toneSine * parallelSine
             + plainTone + noiseRight * weightNoise + subTone) * level * shaping;

        // Generator and input audio are mixed, then chorus and filter.
        float chorusLeft = 0.0f;
        float chorusRight = 0.0f;
        chorus.process(left + generatedLeft, right + generatedRight,
                       chorusLeft, chorusRight);

        float filteredLeft = 0.0f;
        float filteredRight = 0.0f;
        toneFilter.process(chorusLeft, chorusRight,
                           filteredLeft, filteredRight);

        // Control signal. Open has none. MIDI follows the notes. Audio
        // follows the level of the input.
        const float gateTarget = noteCount > 0 ? 1.0f : 0.0f;

        gateEnvelope += (gateTarget > gateEnvelope ? gateAttack : gateRelease)
                      * (gateTarget - gateEnvelope);

        const float rectified = 0.5f * (std::abs(left) + std::abs(right));

        inputEnvelope += (rectified > inputEnvelope ? followAttack : followRelease)
                       * (rectified - inputEnvelope);

        float vcaTarget = 1.0f;

        if (vcaSource == 1)
            vcaTarget = gateEnvelope;
        else if (vcaSource == 2)
            vcaTarget = juce::jmin(1.0f, inputEnvelope * 4.0f);

        // The same signal opens the VCA and drives the five attenuverters.
        cvSignal = vcaSource == 0 ? openControlOffset : vcaTarget;

        vcaGain += vcaSlew * (vcaTarget - vcaGain);

        float dryLeft = filteredLeft * vcaGain;
        float dryRight = filteredRight * vcaGain;

        // Saturation sits after the VCA, so the VCA sets how hard the
        // processor is driven.
        saturationAmount += blendSlew * (saturationTarget - saturationAmount);

        if (saturationAmount > 0.0005f)
        {
            const float drive = 1.0f + 14.0f * saturationAmount * saturationAmount;

            dryLeft = saturate(dryLeft, drive);
            dryRight = saturate(dryRight, drive);
        }

        // Both processors run all the time too, so switching between them
        // is a crossfade, not a cut.
        reflektaBlend += blendSlew * (blendTarget - reflektaBlend);

        float dungeonLeft = 0.0f;
        float dungeonRight = 0.0f;
        dungeon.processSample(dryLeft, dryRight, dungeonLeft, dungeonRight);

        float reflektaLeft = 0.0f;
        float reflektaRight = 0.0f;
        reflekta.processSample(dryLeft, dryRight,
                               algorithm == 5 ? tableModulator : shapeModulator,
                               reflektaLeft, reflektaRight);

        const float wetLeft = dungeonLeft + reflektaBlend * (reflektaLeft - dungeonLeft);
        const float wetRight = dungeonRight + reflektaBlend * (reflektaRight - dungeonRight);

        // Equal-power blend between the signal and the processor.
        const float dryGain = std::cos(mix * halfPi);
        const float wetGain = std::sin(mix * halfPi);

        // Output volume with soft clipping.
        const float outLeft =
            softClip((dryLeft * dryGain + wetLeft * wetGain) * outGain);

        const float outRight =
            softClip((dryRight * dryGain + wetRight * wetGain) * outGain);

        outputPeak = juce::jmax(outputPeak, std::abs(outLeft), std::abs(outRight));

        buffer.setSample(0, sample, outLeft);

        if (numChannels > 1)
            buffer.setSample(1, sample, outRight);
    }

    inputLevel.store(inputPeak);
    outputLevel.store(outputPeak);
}

//==============================================================================

void OortAudioProcessor::pollSelectorTriggers()
{
    struct Group
    {
        const char* choiceId;
        int count;
        const char* triggerIds[5];
    };

    static const Group groups[] = {
        { "SEL_A",    3, { "SEL_A_1", "SEL_A_2", "SEL_A_3" } },
        { "SEL_B",    3, { "SEL_B_1", "SEL_B_2", "SEL_B_3" } },
        { "VCA_SRC",  3, { "VCA_1",   "VCA_2",   "VCA_3"   } },
        { "GEN_WAVE", 5, { "GEN_WAVE_1", "GEN_WAVE_2", "GEN_WAVE_3",
                           "GEN_WAVE_4", "GEN_WAVE_5" } }
    };

    for (const auto& group : groups)
    {
        for (int i = 0; i < group.count; ++i)
        {
            auto* pressed = apvts.getRawParameterValue(group.triggerIds[i]);

            if (pressed == nullptr || pressed->load() <= 0.5f)
                continue;

            if (auto* choice = apvts.getParameter(group.choiceId))
                choice->setValueNotifyingHost(
                    choice->convertTo0to1(static_cast<float>(i)));

            // Switch the button off again, ready for the next press.
            if (auto* trigger = apvts.getParameter(group.triggerIds[i]))
                trigger->setValueNotifyingHost(0.0f);
        }
    }
}

//==============================================================================

bool OortAudioProcessor::handleMidiMessage(const juce::MidiMessage& message)
{
    if (message.isNoteOn())
    {
        const int note = message.getNoteNumber();

        removeNote(note);

        // If the stack is full, drop the oldest note.
        if (noteCount == static_cast<int>(noteStack.size()))
        {
            for (size_t i = 1; i < noteStack.size(); ++i)
                noteStack[i - 1] = noteStack[i];

            --noteCount;
        }

        noteStack[static_cast<size_t>(noteCount)] = note;
        ++noteCount;
        currentNote = note;
        noteOnPending = true;

        return true;
    }

    if (message.isNoteOff())
    {
        removeNote(message.getNoteNumber());

        if (noteCount > 0)
        {
            currentNote = noteStack[static_cast<size_t>(noteCount - 1)];
            return true;
        }

        return false;
    }

    if (message.isAllNotesOff() || message.isAllSoundOff())
        noteCount = 0;

    return false;
}

void OortAudioProcessor::removeNote(int note)
{
    int kept = 0;

    for (int i = 0; i < noteCount; ++i)
    {
        if (noteStack[static_cast<size_t>(i)] != note)
        {
            noteStack[static_cast<size_t>(kept)] = noteStack[static_cast<size_t>(i)];
            ++kept;
        }
    }

    noteCount = kept;
}

//==============================================================================

juce::AudioProcessorEditor* OortAudioProcessor::createEditor()
{
    return new OortAudioProcessorEditor(*this);
}

void OortAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());

    copyXmlToBinary(*xml, destData);
}

void OortAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(
        getXmlFromBinary(data, sizeInBytes));

    if (xml != nullptr && xml->hasTagName(apvts.state.getType()))
        apvts.replaceState(juce::ValueTree::fromXml(*xml));
}

//==============================================================================

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new OortAudioProcessor();
}
