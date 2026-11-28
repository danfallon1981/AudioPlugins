#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================

namespace
{
    // Gain at or below this many dB is treated as silence, as in Oort.
    constexpr float silenceDb = -59.9f;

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

    float decibelsFromText(const juce::String& text)
    {
        if (text.containsIgnoreCase("inf"))
            return -60.0f;

        return juce::jlimit(
            -60.0f, 12.0f,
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

DriftloomAudioProcessor::DriftloomAudioProcessor()
    : AudioProcessor(BusesProperties()
          .withInput("Input", juce::AudioChannelSet::stereo(), true)
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "DRIFTLOOM_STATE", createParameterLayout())
{
    wanderParam = apvts.getRawParameterValue("WANDER");
    ageParam = apvts.getRawParameterValue("AGE");
    dustParam = apvts.getRawParameterValue("DUST");
    tremorParam = apvts.getRawParameterValue("TREMOR");
    echoParam = apvts.getRawParameterValue("ECHO");
    paceParam = apvts.getRawParameterValue("PACE");

    inputDbParam = apvts.getRawParameterValue("INPUT");
    outputDbParam = apvts.getRawParameterValue("OUTPUT");
    mixParam = apvts.getRawParameterValue("MIX");

    // A new instance gets its own seed. Saved projects bring theirs back.
    seed.store(juce::Random::getSystemRandom().nextInt(0x7fffffff));
}

//==============================================================================

juce::AudioProcessorValueTreeState::ParameterLayout
DriftloomAudioProcessor::createParameterLayout()
{
    using Float = juce::AudioParameterFloat;
    using Attributes = juce::AudioParameterFloatAttributes;

    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    const juce::NormalisableRange<float> knobRange(0.0f, 1.0f);

    // The six character controls. Bipolar, 12 o'clock is the natural
    // character and is never an off or bypass position.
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

    addBipolar("WANDER", "Wander");
    addBipolar("AGE", "Age");
    addBipolar("DUST", "Dust");
    addBipolar("TREMOR", "Tremor");
    addBipolar("ECHO", "Echo");
    addBipolar("PACE", "Pace");

    // Level controls. Real units, not panel positions.
    const juce::NormalisableRange<float> dbRange(-60.0f, 12.0f, 0.1f);

    auto addDecibels = [&](const char* id, const char* name)
    {
        layout.add(std::make_unique<Float>(
            juce::ParameterID { id, 1 },
            name,
            dbRange,
            0.0f,
            Attributes()
                .withStringFromValueFunction(
                    [](float v, int) { return decibelsToText(v); })
                .withValueFromStringFunction(
                    [](const juce::String& t) { return decibelsFromText(t); })));
    };

    addDecibels("INPUT", "Input");

    // Global dry/wet. 100% wet by default so the designed sound is what you
    // hear. 0% is a bypass, delayed by the reported latency.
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

    addDecibels("OUTPUT", "Output");

    return layout;
}

//==============================================================================

bool DriftloomAudioProcessor::isBusesLayoutSupported(
    const BusesLayout& layouts) const
{
    return layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

//==============================================================================

void DriftloomAudioProcessor::prepareToPlay(double sampleRate, int)
{
    currentSampleRate = sampleRate;

    tremor.prepare(sampleRate, static_cast<std::uint64_t>(seed.load()));
    wander.prepare(sampleRate, static_cast<std::uint64_t>(seed.load()));
    age.prepare(sampleRate, static_cast<std::uint64_t>(seed.load()));
    echo.prepare(sampleRate, static_cast<std::uint64_t>(seed.load()));
    dust.prepare(sampleRate, static_cast<std::uint64_t>(seed.load()));

    // Tremor and Wander wait one after the other, and the dry path waits for both.
    totalLatency = tremor.latencySamples() + wander.latencySamples();

    const int latency = totalLatency;

    for (auto& line : dryLines)
        line.prepare(latency + 16);

    setLatencySamples(latency);

    inputGain.reset(sampleRate, 0.02);
    outputGain.reset(sampleRate, 0.02);
    mixAmount.reset(sampleRate, 0.03);

    inputGain.setCurrentAndTargetValue(dbToGain(inputDbParam->load()));
    outputGain.setCurrentAndTargetValue(dbToGain(outputDbParam->load()));
    mixAmount.setCurrentAndTargetValue(mixParam->load());

    offlineSeeded = false;
    reseedRequested.store(false);
}

// Starts the random behaviour again from the saved seed, with empty delays
// and the gains already at their targets, so the result repeats exactly.
void DriftloomAudioProcessor::resetModulation()
{
    tremor.reset(static_cast<std::uint64_t>(seed.load()));
    wander.reset(static_cast<std::uint64_t>(seed.load()));
    age.reset(static_cast<std::uint64_t>(seed.load()));
    echo.reset(static_cast<std::uint64_t>(seed.load()));
    dust.reset(static_cast<std::uint64_t>(seed.load()));

    for (auto& line : dryLines)
        line.clear();

    inputGain.setCurrentAndTargetValue(dbToGain(inputDbParam->load()));
    outputGain.setCurrentAndTargetValue(dbToGain(outputDbParam->load()));
    mixAmount.setCurrentAndTargetValue(mixParam->load());
}

//==============================================================================

void DriftloomAudioProcessor::processBlock(
    juce::AudioBuffer<float>& buffer,
    juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();

    if (numChannels < 1 || numSamples < 1)
        return;

    tremor.setKnob(static_cast<double>(tremorParam->load()) * 2.0 - 1.0);

    // Pace changes how the movement of Tremor, Wander and Echo relates in time.
    {
        const double pace = static_cast<double>(paceParam->load()) * 2.0 - 1.0;

        tremor.setPaceKnob(pace);
        wander.setPaceKnob(pace);
        echo.setPaceKnob(pace);
    }

    wander.setKnob(static_cast<double>(wanderParam->load()) * 2.0 - 1.0);
    age.setKnob(static_cast<double>(ageParam->load()) * 2.0 - 1.0);

    // The influence matrix: each control borrows a little character from a neighbour.
    // It reads the raw knob positions only. All twelve relationships are wired.
    {
        const auto bipolar = [](const std::atomic<float>* p) { return static_cast<double>(p->load()) * 2.0 - 1.0; };

        const std::array<double, 6> knobs {
            bipolar(wanderParam), bipolar(ageParam), bipolar(dustParam),
            bipolar(tremorParam), bipolar(echoParam), bipolar(paceParam) };

        const auto v = influenceEnabled.load() ? driftloom::computeInfluences(knobs)
                                               : std::array<double, driftloom::relationshipCount> {};

        wander.setStickSlip(v[driftloom::WanderNegFromTremor]);
        wander.setToneFollowsSpeed(v[driftloom::WanderPosFromAge]);
        wander.setChannelDrift(v[driftloom::AgeNegFromWander]);
        age.setNoiseInfluence(v[driftloom::AgePosFromDust]);
        dust.setBrightnessInfluence(v[driftloom::DustNegFromAge]);
        tremor.setWanderInfluence(v[driftloom::TremorNegFromWander]);
        echo.setFlutterInfluence(v[driftloom::TremorPosFromEcho]);
        echo.setJitterInfluence(v[driftloom::EchoNegFromTremor]);

        // The four that involve Pace.
        dust.setPaceInfluence(v[driftloom::DustPosFromPace]);
        echo.setLoosenessInfluence(v[driftloom::EchoPosFromPace]);
        wander.setMovementEcho(v[driftloom::PaceNegFromEcho]);
        tremor.setMovementEcho(v[driftloom::PaceNegFromEcho]);
        wander.setMovementGrain(v[driftloom::PacePosFromDust]);
        tremor.setMovementGrain(v[driftloom::PacePosFromDust]);
    }
    echo.setKnob(static_cast<double>(echoParam->load()) * 2.0 - 1.0);
    dust.setKnob(static_cast<double>(dustParam->load()) * 2.0 - 1.0);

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

    float* left = buffer.getWritePointer(0);
    float* right = numChannels > 1 ? buffer.getWritePointer(1) : nullptr;

    const float latency = static_cast<float>(totalLatency);

    float inPeak = 0.0f;
    float outPeak = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const float gain = inputGain.getNextValue();

        const float inL = left[i] * gain;
        const float inR = (right != nullptr ? right[i] : left[i]) * gain;

        inPeak = std::max({ inPeak, std::abs(inL), std::abs(inR) });

        // Dry path: the same wait as the wet path, so the two line up.
        const float dryL = dryLines[0].read(latency);
        const float dryR = dryLines[1].read(latency);

        dryLines[0].write(inL);
        dryLines[1].write(inR);

        // Wet path: soft clip, then the modules in signal-flow order.
        // Tremor (the machine), Wander (the medium), Age (the condition),
        // Echo (the reflections), Dust (material added around them, so it is not echoed).
        float wetL = driftloom::softClip(inL);
        float wetR = driftloom::softClip(inR);

        tremor.setWanderCents(wander.modulation().lastPitchCents());
        tremor.processStereo(wetL, wetR);
        wander.processStereo(wetL, wetR);
        age.processStereo(wetL, wetR);
        echo.processStereo(wetL, wetR, wander.currentOffsetSeconds());
        dust.processStereo(wetL, wetR);

        // Equal-power blend, as in Oort. Measured on noise, the wet path and
        // the dry path are mostly uncorrelated (Wander moves the wet path by
        // milliseconds), so equal-power keeps the level steady across the knob.
        const float mix = mixAmount.getNextValue();
        const float level = outputGain.getNextValue();

        const float dryGain = mix >= 1.0f ? 0.0f : std::cos(mix * juce::MathConstants<float>::halfPi);
        const float wetGain = mix >= 1.0f ? 1.0f : std::sin(mix * juce::MathConstants<float>::halfPi);

        const float outL = driftloom::softClip(
            (dryL * dryGain + wetL * wetGain) * level);

        const float outR = driftloom::softClip(
            (dryR * dryGain + wetR * wetGain) * level);

        left[i] = outL;

        if (right != nullptr)
            right[i] = outR;

        outPeak = std::max({ outPeak, std::abs(outL), std::abs(outR) });
    }

    inputLevel.store(inPeak);
    outputLevel.store(outPeak);
}

//==============================================================================

juce::AudioProcessorEditor* DriftloomAudioProcessor::createEditor()
{
    return new DriftloomAudioProcessorEditor(*this);
}

//==============================================================================

void DriftloomAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty("seed", seed.load(), nullptr);

    std::unique_ptr<juce::XmlElement> xml(state.createXml());

    copyXmlToBinary(*xml, destData);
}

void DriftloomAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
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
    return new DriftloomAudioProcessor();
}
