#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================

namespace
{
    // Gain at or below this many dB is treated as silence, as in Oort and Driftloom.
    constexpr float silenceDb = -59.9f;

    // INPUT runs further than Driftloom's, since drive suits input gain.
    constexpr float inputMaxDb = 24.0f;
    constexpr float outputMaxDb = 12.0f;

    float dbToGain(float db) noexcept
    {
        return db <= silenceDb ? 0.0f : juce::Decibels::decibelsToGain(db);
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

    juce::String decibelsToText(float value)
    {
        if (value <= silenceDb)
            return "-inf";

        return juce::String(value, 1) + " dB";
    }

    float decibelsFromText(const juce::String& text, float maxDb)
    {
        if (text.containsIgnoreCase("inf"))
            return -60.0f;

        return juce::jlimit(
            -60.0f, maxDb,
            text.retainCharacters("0123456789.-+").getFloatValue());
    }

    juce::String mixToText(float value)
    {
        return juce::String(juce::roundToInt(value * 100.0f)) + "% wet";
    }

    float mixFromText(const juce::String& text)
    {
        const float percent =
            text.retainCharacters("0123456789.-").getFloatValue();

        return juce::jlimit(0.0f, 1.0f, percent / 100.0f);
    }
}

//==============================================================================

CalderaAudioProcessor::CalderaAudioProcessor()
    : AudioProcessor(BusesProperties()
          .withInput("Input", juce::AudioChannelSet::stereo(), true)
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "CALDERA_STATE", createParameterLayout())
{
    heatParam = apvts.getRawParameterValue("HEAT");
    massParam = apvts.getRawParameterValue("MASS");
    pressureParam = apvts.getRawParameterValue("PRESSURE");
    ventParam = apvts.getRawParameterValue("VENT");

    inputDbParam = apvts.getRawParameterValue("INPUT");
    outputDbParam = apvts.getRawParameterValue("OUTPUT");
    mixParam = apvts.getRawParameterValue("MIX");

    // A new instance gets its own seed. Saved projects bring theirs back.
    seed.store(juce::Random::getSystemRandom().nextInt(0x7fffffff));
}

//==============================================================================

juce::AudioProcessorValueTreeState::ParameterLayout
CalderaAudioProcessor::createParameterLayout()
{
    using Float = juce::AudioParameterFloat;
    using Attributes = juce::AudioParameterFloatAttributes;

    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    const juce::NormalisableRange<float> knobRange(0.0f, 1.0f);

    // The four character controls. Bipolar, 12 o'clock is Simmer for Heat, Mass
    // and Pressure and the stable centre for Vent. Never an off or bypass position.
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

    addBipolar("HEAT", "Heat");
    addBipolar("MASS", "Mass");
    addBipolar("PRESSURE", "Pressure");
    addBipolar("VENT", "Vent");

    // Level controls. Real units, not panel positions.
    auto addDecibels = [&](const char* id, const char* name, float maxDb)
    {
        layout.add(std::make_unique<Float>(
            juce::ParameterID { id, 1 },
            name,
            juce::NormalisableRange<float>(-60.0f, maxDb, 0.1f),
            0.0f,
            Attributes()
                .withStringFromValueFunction(
                    [](float v, int) { return decibelsToText(v); })
                .withValueFromStringFunction(
                    [maxDb](const juce::String& t) { return decibelsFromText(t, maxDb); })));
    };

    addDecibels("INPUT", "Input", inputMaxDb);

    // Global dry/wet. 100% wet by default so the designed sound is what you
    // hear. 0% is the dry signal.
    layout.add(std::make_unique<Float>(
        juce::ParameterID { "MIX", 1 },
        "Mix",
        knobRange,
        1.0f,
        Attributes()
            .withStringFromValueFunction(
                [](float v, int) { return mixToText(v); })
            .withValueFromStringFunction(
                [](const juce::String& t) { return mixFromText(t); })));

    addDecibels("OUTPUT", "Output", outputMaxDb);

    return layout;
}

//==============================================================================

bool CalderaAudioProcessor::isBusesLayoutSupported(
    const BusesLayout& layouts) const
{
    return layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

//==============================================================================

void CalderaAudioProcessor::prepareToPlay(double sampleRate, int)
{
    currentSampleRate = sampleRate;

    // Zero latency: the compressor has no lookahead and the half-band filters
    // delay by a fraction of a sample at most.
    setLatencySamples(0);

    mass.prepare(sampleRate);
    pressure.prepare(sampleRate);
    heat.prepare(sampleRate);
    redux.prepare(sampleRate);
    pressureKnob.reset(sampleRate, 0.05);
    heatKnob.reset(sampleRate, 0.05);
    massKnob.reset(sampleRate, 0.05);
    ventKnob.reset(sampleRate, 0.05);
    pressureKnob.setCurrentAndTargetValue(pressureParam->load());
    heatKnob.setCurrentAndTargetValue(heatParam->load());
    massKnob.setCurrentAndTargetValue(massParam->load());
    ventKnob.setCurrentAndTargetValue(ventParam->load());
    mass.setSeed(static_cast<std::uint64_t>(seed.load()));
    pressure.setSeed(static_cast<std::uint64_t>(seed.load()));
    heat.setSeed(static_cast<std::uint64_t>(seed.load()));
    redux.setSeed(static_cast<std::uint64_t>(seed.load()));
    updateControls(pressureParam->load(), heatParam->load(), massParam->load(), ventParam->load());
    controlCounter = 0;

    inputGain.reset(sampleRate, 0.02);
    outputGain.reset(sampleRate, 0.02);
    mixAmount.reset(sampleRate, 0.03);

    inputGain.setCurrentAndTargetValue(dbToGain(inputDbParam->load()));
    outputGain.setCurrentAndTargetValue(dbToGain(outputDbParam->load()));
    mixAmount.setCurrentAndTargetValue(mixParam->load());

    offlineSeeded = false;
    reseedRequested.store(false);
}

// Starts the random behaviour again from the saved seed, with the gains
// already at their targets, so the result repeats exactly. The random sources
// (Fracture, Erosion and two influence hooks) join this when they are built.
void CalderaAudioProcessor::updateControls(float pressureKnobValue, float heatKnobValue, float massKnobValue, float ventKnobValue) noexcept
{
    reduxControls = caldera::ventMapping(pressureKnobValue, heatKnobValue, massKnobValue, ventKnobValue);
    ceilingDepth = static_cast<float>((1.0 - 0.70795) * std::min(1.0, reduxControls.gate));

    mass.setControls(caldera::massMapping(massKnobValue));

    // The influence matrix. All twelve hooks are built: into Mass (1, 2, 11, 12), Heat (5, 6, 9, 10) and Pressure (3, 4, 7, 8).
    const caldera::InfluenceStrengths hooks = influenceEnabled.load()
        ? caldera::computeInfluences(heatKnobValue, massKnobValue, pressureKnobValue, ventKnobValue)
        : caldera::InfluenceStrengths {};
    mass.setInfluences({ hooks[1], hooks[2], hooks[11], hooks[12] });
    heat.setInfluences({ hooks[5], hooks[6], hooks[9], hooks[10] });
    pressure.setInfluences({ hooks[3], hooks[4], hooks[7], hooks[8] });

    const caldera::PressureControls controls = caldera::pressureMapping(pressureKnobValue);

    pressure.setControls(controls);
    shaper = controls.shaper;
    heat.setControls(caldera::heatMapping(heatKnobValue));
    makeupGain = static_cast<float>(std::pow(10.0, caldera::makeupDb(pressureKnobValue, heatKnobValue, massKnobValue) / 20.0));
}

void CalderaAudioProcessor::resetModulation()
{
    mass.setSeed(static_cast<std::uint64_t>(seed.load()));
    pressure.setSeed(static_cast<std::uint64_t>(seed.load()));
    mass.reset();
    pressure.reset();
    heat.setSeed(static_cast<std::uint64_t>(seed.load()));
    heat.reset();
    redux.setSeed(static_cast<std::uint64_t>(seed.load()));
    redux.reset();
    pressureKnob.setCurrentAndTargetValue(pressureParam->load());
    heatKnob.setCurrentAndTargetValue(heatParam->load());
    massKnob.setCurrentAndTargetValue(massParam->load());
    ventKnob.setCurrentAndTargetValue(ventParam->load());
    updateControls(pressureParam->load(), heatParam->load(), massParam->load(), ventParam->load());
    controlCounter = 0;

    inputGain.setCurrentAndTargetValue(dbToGain(inputDbParam->load()));
    outputGain.setCurrentAndTargetValue(dbToGain(outputDbParam->load()));
    mixAmount.setCurrentAndTargetValue(mixParam->load());
}

//==============================================================================

void CalderaAudioProcessor::processBlock(
    juce::AudioBuffer<float>& buffer,
    juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();

    if (numChannels < 1 || numSamples < 1)
        return;

    // The random behaviour runs freely while playing: it does not restart on
    // transport start or at a loop point, so it adds no repeating pattern.
    // An offline render starts from the saved seed, so bounces repeat.
    if (isNonRealtime())
    {
        if (! offlineSeeded)
        {
            resetModulation();
            offlineSeeded = true;
        }
    }
    else
    {
        offlineSeeded = false;
    }

    if (reseedRequested.exchange(false))
        resetModulation();

    inputGain.setTargetValue(dbToGain(inputDbParam->load()));
    outputGain.setTargetValue(dbToGain(outputDbParam->load()));
    mixAmount.setTargetValue(mixParam->load());
    pressureKnob.setTargetValue(pressureParam->load());
    heatKnob.setTargetValue(heatParam->load());
    massKnob.setTargetValue(massParam->load());
    ventKnob.setTargetValue(ventParam->load());

    float* left = buffer.getWritePointer(0);
    float* right = numChannels > 1 ? buffer.getWritePointer(1) : nullptr;

    float inPeak = 0.0f;
    float outPeak = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const float gain = inputGain.getNextValue();

        const float dryL = left[i] * gain;
        const float dryR = (right != nullptr ? right[i] : left[i]) * gain;

        inPeak = std::max({ inPeak, std::abs(dryL), std::abs(dryR) });

        // Pressure's and Heat's settings and the makeup gain follow the knobs every 32 samples.
        const float pressureNow = pressureKnob.getNextValue();
        const float heatNow = heatKnob.getNextValue();
        const float massNow = massKnob.getNextValue();
        const float ventNow = ventKnob.getNextValue();

        if (controlCounter == 0)
            updateControls(pressureNow, heatNow, massNow, ventNow);

        controlCounter = (controlCounter + 1) & 31;

        // Fracture's random movement steps here, once for both channels.
        heat.beginSample();

        // Wet path: soft clip, Mass (three bands), Pressure (compressor, then clipper and folder
        // inside Heat's 4x loop), Heat (Simmer, Fracture or Combustion), makeup gain, with Redux
        // in parallel.
        float wetL = caldera::softClip(dryL);
        float wetR = caldera::softClip(dryR);

        mass.processStereo(wetL, wetR);

        pressure.processStereo(wetL, wetR);

        // Redux can tap the signal before Heat (Vent left) or after it (Vent right).
        const float tapPreL = wetL, tapPreR = wetR;

        const caldera::PressureShaper hookedShaper = pressure.effectiveShaper();
        wetL = static_cast<float>(heat.process(0, static_cast<double>(wetL), hookedShaper)) * makeupGain;
        wetR = static_cast<float>(heat.process(1, static_cast<double>(wetR), hookedShaper)) * makeupGain;

        // Redux runs in parallel. With Vent at 12 o'clock it is skipped and the main path is untouched.
        if (reduxControls.active())
        {
            const float t = static_cast<float>(reduxControls.tap);
            float branchL, branchR;

            redux.processStereo((1.0f - t) * tapPreL + t * wetL, (1.0f - t) * tapPreR + t * wetR, wetL, wetR,
                                reduxControls, branchL, branchR);

            const float g = static_cast<float>(reduxControls.branchGain);
            const float norm = static_cast<float>(redux.sumNormalisation(reduxControls.branchGain));

            wetL = (wetL + g * branchL) * norm;
            wetR = (wetR + g * branchR) * norm;
        }

        // Linear blend. Caldera's wet path is the dry waveform with added
        // harmonics, so the two are strongly correlated and a linear blend
        // keeps the level steadiest (Driftloom's equal-power law suits its
        // uncorrelated wet path). 0% is exactly the dry signal.
        const float mix = mixAmount.getNextValue();
        const float level = outputGain.getNextValue();

        // The ceiling falls to -3 dBFS as Redux opens, in proportion to MIX.
        const float ceiling = 1.0f - ceilingDepth * mix;

        const float outL = ceiling * caldera::softClip((dryL * (1.0f - mix) + wetL * mix) * level / ceiling);
        const float outR = ceiling * caldera::softClip((dryR * (1.0f - mix) + wetR * mix) * level / ceiling);

        left[i] = outL;

        if (right != nullptr)
            right[i] = outR;

        outPeak = std::max({ outPeak, std::abs(outL), std::abs(outR) });
    }

    inputLevel.store(inPeak);
    outputLevel.store(outPeak);
}

//==============================================================================

juce::AudioProcessorEditor* CalderaAudioProcessor::createEditor()
{
    return new CalderaAudioProcessorEditor(*this);
}

//==============================================================================

void CalderaAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty("seed", seed.load(), nullptr);

    std::unique_ptr<juce::XmlElement> xml(state.createXml());

    copyXmlToBinary(*xml, destData);
}

void CalderaAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(
        getXmlFromBinary(data, sizeInBytes));

    if (xml != nullptr && xml->hasTagName(apvts.state.getType()))
    {
        const auto state = juce::ValueTree::fromXml(*xml);

        apvts.replaceState(state);

        if (state.hasProperty("seed"))
            setSeed(static_cast<int>(state.getProperty("seed")));
    }
}

//==============================================================================

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new CalderaAudioProcessor();
}
