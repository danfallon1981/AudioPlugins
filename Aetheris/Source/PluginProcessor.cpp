#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    constexpr float silenceDb = -59.9f;

    float dbToGain(float db) noexcept { return db <= silenceDb ? 0.0f : juce::Decibels::decibelsToGain(db); }

    juce::String dbText(float v, int) { return v <= silenceDb ? juce::String("-inf") : juce::String(v, 1) + " dB"; }
    float dbFromText(const juce::String& t)
    {
        return t.containsIgnoreCase("inf") ? -60.0f : t.retainCharacters("0123456789.-+").getFloatValue();
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout AetherisAudioProcessor::createLayout()
{
    using Float = juce::AudioParameterFloat;
    using Attr = juce::AudioParameterFloatAttributes;
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    for (auto id : { "GLOW", "BODY", "EDGE", "TIDE", "FLOW", "DISTANCE" })
        layout.add(std::make_unique<Float>(juce::ParameterID { id, 1 }, juce::String(id).substring(0, 1) + juce::String(id).substring(1).toLowerCase(),
        juce::NormalisableRange<float>(0.0f, 1.0f), 0.5f,
        Attr().withStringFromValueFunction([](float v, int) {
                  const int p = juce::roundToInt((v * 2.0f - 1.0f) * 100.0f);
                  return juce::String(p > 0 ? "+" : "") + juce::String(p) + "%"; })
              .withValueFromStringFunction([](const juce::String& t) {
                  return juce::jlimit(0.0f, 1.0f, t.getFloatValue() / 200.0f + 0.5f); })));

    for (auto id : { "INPUT", "OUTPUT" })
        layout.add(std::make_unique<Float>(juce::ParameterID { id, 1 }, id[0] == 'I' ? "Input" : "Output",
            juce::NormalisableRange<float>(-60.0f, 12.0f, 0.1f, 2.6f), 0.0f,
            Attr().withStringFromValueFunction(dbText).withValueFromStringFunction(dbFromText)));

    layout.add(std::make_unique<Float>(juce::ParameterID { "MIX", 1 }, "Mix",
        juce::NormalisableRange<float>(0.0f, 1.0f), 1.0f,
        Attr().withStringFromValueFunction([](float v, int) { return juce::String(juce::roundToInt(v * 100.0f)) + "% wet"; })
              .withValueFromStringFunction([](const juce::String& t) {
                  return juce::jlimit(0.0f, 1.0f, t.getFloatValue() / 100.0f); })));

    layout.add(std::make_unique<Float>(juce::ParameterID { "LUMINANCE", 1 }, "Luminance",
        juce::NormalisableRange<float>(0.0f, 1.0f), 0.0f,
        Attr().withStringFromValueFunction([](float v, int) { return juce::String(juce::roundToInt(v * 100.0f)) + "%"; })
              .withValueFromStringFunction([](const juce::String& t) {
                  return juce::jlimit(0.0f, 1.0f, t.getFloatValue() / 100.0f); })));
    layout.add(std::make_unique<Float>(juce::ParameterID { "FRAGMENTS", 1 }, "Fragments",
        juce::NormalisableRange<float>(0.0f, 1.0f), 0.0f,
        Attr().withStringFromValueFunction([](float v, int) { return juce::String(juce::roundToInt(v * 100.0f)) + "%"; })
              .withValueFromStringFunction([](const juce::String& t) {
                  return juce::jlimit(0.0f, 1.0f, t.getFloatValue() / 100.0f); })));
    layout.add(std::make_unique<Float>(juce::ParameterID { "PHASE", 1 }, "Phase",
        juce::NormalisableRange<float>(0.0f, 1.0f), 0.25f,
        Attr().withStringFromValueFunction([](float v, int) { return juce::String(juce::roundToInt(v * 360.0f)) + " deg"; })
              .withValueFromStringFunction([](const juce::String& t) {
                  return juce::jlimit(0.0f, 1.0f, t.getFloatValue() / 360.0f); })));
    return layout;
}

AetherisAudioProcessor::AetherisAudioProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                      .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "AETHERIS_STATE", createLayout())
{
    phase = apvts.getRawParameterValue("PHASE");
    frag = apvts.getRawParameterValue("FRAGMENTS");
    lum = apvts.getRawParameterValue("LUMINANCE");
    glow = apvts.getRawParameterValue("GLOW");
    body = apvts.getRawParameterValue("BODY");
    edge = apvts.getRawParameterValue("EDGE");
    tideKnob = apvts.getRawParameterValue("TIDE");
    flow = apvts.getRawParameterValue("FLOW");
    distance = apvts.getRawParameterValue("DISTANCE");
    input = apvts.getRawParameterValue("INPUT");
    output = apvts.getRawParameterValue("OUTPUT");
    mix = apvts.getRawParameterValue("MIX");
    seed.store(juce::Random::getSystemRandom().nextInt(0x7fffffff));
}

bool AetherisAudioProcessor::isBusesLayoutSupported(const BusesLayout& l) const
{
    return l.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void AetherisAudioProcessor::prepareToPlay(double sampleRate, int)
{
    space.prepare(sampleRate);
    movement.prepare(sampleRate);
    tide.prepare(sampleRate);
    tone.prepare(sampleRate);
    gestures.prepare(sampleRate);
    luminance.prepare(sampleRate);
    fragments.prepare(sampleRate);
    for (auto* s : { &inputGain, &outputGain, &mixAmount })
        s->reset(sampleRate, 0.03);
    resetState();
}

void AetherisAudioProcessor::resetState()
{
    tide.reset(static_cast<std::uint64_t>(seed.load()), tideKnob->load());
    space.setTide(tide.current());
    movement.setTide(tide.current());
    space.setColour(glow->load(), body->load());
    tone.reset(glow->load(), edge->load(), body->load());
    gestures.reset(glow->load(), distance->load());
    luminance.reset(static_cast<std::uint64_t>(seed.load()), lum->load());
    fragments.reset(static_cast<std::uint64_t>(seed.load()), frag->load());
    space.setDistance(distance->load());
    space.reset(static_cast<std::uint64_t>(seed.load()), distance->load());
    movement.setPhase(phase->load());
    luminance.setPhase(phase->load());
    movement.reset(static_cast<std::uint64_t>(seed.load()), flow->load());
    inputGain.setCurrentAndTargetValue(dbToGain(input->load()));
    outputGain.setCurrentAndTargetValue(dbToGain(output->load()));
    mixAmount.setCurrentAndTargetValue(mix->load());
}

void AetherisAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    if (buffer.getNumChannels() < 2 || n < 1)
        return;

    // An offline render starts from the saved seed with empty buffers, so bounces repeat.
    if (isNonRealtime())
    {
        if (! offlineSeeded) { resetState(); offlineSeeded = true; }
    }
    else
        offlineSeeded = false;

    if (reseed.exchange(false))
        resetState();

    tide.setTide(tideKnob->load());
    space.setColour(glow->load(), body->load());
    tone.setKnobs(glow->load(), edge->load(), body->load());
    luminance.setAmount(lum->load());
    fragments.setAmount(frag->load());
    movement.setPhase(phase->load());
    luminance.setPhase(phase->load());
    movement.setFlow(flow->load());
    space.setDistance(distance->load());
    inputGain.setTargetValue(dbToGain(input->load()));
    outputGain.setTargetValue(dbToGain(output->load()));
    mixAmount.setTargetValue(mix->load());

    auto* left = buffer.getWritePointer(0);
    auto* right = buffer.getWritePointer(1);
    float inPeak = 0.0f, outPeak = 0.0f;

    for (int i = 0; i < n; ++i)
    {
        const float g = inputGain.getNextValue();
        const float dryL = left[i] * g, dryR = right[i] * g;
        const float wetInL = aetheris::softClip(dryL), wetInR = aetheris::softClip(dryR);

        const float source[2] = { wetInL, wetInR };
        float near[2], edged[2], glowSend[2];
        tone.process(source, near, edged, glowSend);

        const double swing = tide.process(wetInL, wetInR);
        movement.setTide(swing);
        space.setTide(swing);

        float moveL, moveR;
        movement.process(edged[0], edged[1], moveL, moveR);

        // The LUMINANCE layer travels with the movement layer: beside the source, and into the space.
        float shine[2];
        luminance.process(edged, shine);
        moveL += shine[0];
        moveR += shine[1];

        float bits[2];
        fragments.process(edged, swing, bits);
        moveL += bits[0];
        moveR += bits[1];

        float spaceL, spaceR;
        space.process(edged[0] + moveL + glowSend[0], edged[1] + moveR + glowSend[1], spaceL, spaceR);

        // The filter gestures act on the space and movement layers, and give the source as heard from further off.
        gestures.set(glow->load(), distance->load(), swing);
        float wet[2], receded[2];
        // HYBRID mix. Up to 50% the source stays at exactly unity. Above that it steps back, by an amount set
        // by DISTANCE, so 100% wet sounds wet. The space follows an equal-power curve.
        const float m = mixAmount.getNextValue();
        float unused, spaceGain;
        aetheris::equalPowerMix(m, unused, spaceGain);

        // Space and movement are scaled by their own mix laws before the shared filters.
        wet[0] = m * moveL + spaceGain * spaceL;
        wet[1] = m * moveR + spaceGain * spaceR;
        gestures.process(wet, near, receded);
        const float step = std::min(1.0f, std::max(0.0f, 2.0f * m - 1.0f));

        const float changeL = m * (near[0] - wetInL) + step * (receded[0] - near[0]);
        const float changeR = m * (near[1] - wetInR) + step * (receded[1] - near[1]);

        const float level = outputGain.getNextValue();
        const float outL = aetheris::softClip((dryL + changeL + wet[0]) * level);
        const float outR = aetheris::softClip((dryR + changeR + wet[1]) * level);
        left[i] = outL;
        right[i] = outR;

        inPeak = std::max({ inPeak, std::abs(dryL), std::abs(dryR) });
        outPeak = std::max({ outPeak, std::abs(outL), std::abs(outR) });
    }

    inputLevel.store(inPeak);
    outputLevel.store(outPeak);
}

void AetherisAudioProcessor::getStateInformation(juce::MemoryBlock& data)
{
    auto state = apvts.copyState();
    state.setProperty("seed", seed.load(), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, data);
}

void AetherisAudioProcessor::setStateInformation(const void* data, int size)
{
    auto xml = getXmlFromBinary(data, size);
    if (xml != nullptr && xml->hasTagName(apvts.state.getType()))
    {
        const auto state = juce::ValueTree::fromXml(*xml);
        apvts.replaceState(state);
        if (state.hasProperty("seed"))
            setSeed(static_cast<int>(state.getProperty("seed")));
    }
}

juce::AudioProcessorEditor* AetherisAudioProcessor::createEditor() { return new AetherisAudioProcessorEditor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new AetherisAudioProcessor(); }
