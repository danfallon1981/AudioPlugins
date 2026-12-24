#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================

namespace
{
    // Gain at or below this many dB is treated as silence, as in Oort, Driftloom and Caldera.
    constexpr float silenceDb = -59.9f;

    constexpr float inputMaxDb = 12.0f;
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

    juce::String orbitToText(float value)
    {
        const double hz = fluxion::orbitHz(value);

        if (hz >= 1000.0)
            return juce::String(hz / 1000.0, 2) + " kHz";

        return juce::String(juce::roundToInt(hz)) + " Hz";
    }

    float orbitFromText(const juce::String& text)
    {
        double hz = text.retainCharacters("0123456789.").getDoubleValue();

        if (text.containsIgnoreCase("k"))
            hz *= 1000.0;

        hz = juce::jlimit(250.0, 4000.0, hz);

        // Invert orbitHz: hz = 1000 x 4^p.
        const double p = std::log(hz / fluxion::orbitCentreHz) / std::log(4.0);

        return juce::jlimit(0.0f, 1.0f, static_cast<float>((p + 1.0) * 0.5));
    }

    // GRID shows the nearest of the nine divisions in Sync and milliseconds in MS.
    juce::String gridToText(float value, bool sync)
    {
        if (sync)
            return fluxion::gridName(fluxion::gridIndexFromKnob(value));

        const double ms = fluxion::gridMsFromKnob(value);

        if (ms >= 1000.0)
            return juce::String(ms / 1000.0, 2) + " s";

        return juce::String(ms, ms < 100.0 ? 1 : 0) + " ms";
    }

    // Typed text: a division name such as 1/8, or a number of milliseconds (or seconds with an s).
    float gridFromText(const juce::String& text, bool sync)
    {
        const auto trimmed = text.trim();

        if (sync)
        {
            for (int i = 0; i < fluxion::gridSteps; ++i)
                if (trimmed.equalsIgnoreCase(fluxion::gridName(i)))
                    return static_cast<float>(i) / static_cast<float>(fluxion::gridSteps - 1);

            // Fall back to a number of milliseconds at 120 BPM, to the nearest division.
            double best = 1.0e30;
            int bestIndex = fluxion::gridCentre;
            const double ms = trimmed.retainCharacters("0123456789.").getDoubleValue();

            for (int i = 0; i < fluxion::gridSteps; ++i)
            {
                const double d = std::abs(std::log(fluxion::quartersToMs(fluxion::gridLengthQuarters(i, 4.0), 120.0) / std::max(1.0, ms)));

                if (d < best)
                {
                    best = d;
                    bestIndex = i;
                }
            }

            return static_cast<float>(bestIndex) / static_cast<float>(fluxion::gridSteps - 1);
        }

        double ms = trimmed.retainCharacters("0123456789.").getDoubleValue();

        if (trimmed.containsIgnoreCase("s") && ! trimmed.containsIgnoreCase("ms"))
            ms *= 1000.0;

        ms = juce::jlimit(31.25, 8000.0, ms);

        // Invert gridMsFromKnob: ms = 500 x 16^(-p).
        const double p = -std::log(ms / fluxion::referenceMs) / std::log(16.0);

        return juce::jlimit(0.0f, 1.0f, static_cast<float>((p + 1.0) * 0.5));
    }
}

//==============================================================================

FluxionAudioProcessor::FluxionAudioProcessor()
    : AudioProcessor(BusesProperties()
          .withInput("Input", juce::AudioChannelSet::stereo(), true)
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "FLUXION_STATE", createParameterLayout(&syncDisplay))
{
    gridParam = apvts.getRawParameterValue("GRID");
    syncParam = apvts.getRawParameterValue("SYNC_MS");
    orbitParam = apvts.getRawParameterValue("ORBIT");
    complexityParam = apvts.getRawParameterValue("COMPLEXITY");
    presenceParam = apvts.getRawParameterValue("PRESENCE");
    characterParam = apvts.getRawParameterValue("CHARACTER");
    wanderParam = apvts.getRawParameterValue("WANDER");
    gateParam = apvts.getRawParameterValue("GATE");
    diffuseParam = apvts.getRawParameterValue("DIFFUSE");
    loopVolumeParam = apvts.getRawParameterValue("LOOP_VOL");
    loopFeedbackParam = apvts.getRawParameterValue("LOOP_FB");
    loopSourceParam = apvts.getRawParameterValue("LOOP_SRC");
    loopBypassParam = apvts.getRawParameterValue("LOOP_MIXBYP");
    holdLengthParam = apvts.getRawParameterValue("HOLD_LEN");
    holdVolumeParam = apvts.getRawParameterValue("HOLD_VOL");
    holdSourceParam = apvts.getRawParameterValue("HOLD_SRC");
    holdBypassParam = apvts.getRawParameterValue("HOLD_MIXBYP");
    energyParam = apvts.getRawParameterValue("ENERGY");

    inputDbParam = apvts.getRawParameterValue("INPUT");
    outputDbParam = apvts.getRawParameterValue("OUTPUT");
    mixParam = apvts.getRawParameterValue("MIX");

    syncDisplay.store(syncParam->load() > 0.5f);
    apvts.addParameterListener("SYNC_MS", this);
    apvts.addParameterListener("LOOP_ARM", this);
    apvts.addParameterListener("LOOP_CLEAR", this);
    apvts.addParameterListener("HOLD", this);
    startTimerHz(30);

    // A new instance gets its own seed. Saved projects bring theirs back.
    seed.store(juce::Random::getSystemRandom().nextInt(0x7fffffff));
}

FluxionAudioProcessor::~FluxionAudioProcessor()
{
    stopTimer();
    apvts.removeParameterListener("SYNC_MS", this);
    apvts.removeParameterListener("LOOP_ARM", this);
    apvts.removeParameterListener("LOOP_CLEAR", this);
    apvts.removeParameterListener("HOLD", this);
}

void FluxionAudioProcessor::parameterChanged(const juce::String& parameterId, float newValue)
{
    if (parameterId == "SYNC_MS")
        syncDisplay.store(newValue > 0.5f);
    else if (parameterId == "LOOP_ARM")
        loopRequest.store(newValue > 0.5f ? 1 : 2);
    else if (parameterId == "LOOP_CLEAR" && newValue > 0.5f)
        loopClearRequest.store(true);
    else if (parameterId == "HOLD")
        holdRequest.store(newValue > 0.5f ? 1 : 2);
}

void FluxionAudioProcessor::timerCallback()
{
    // CLEAR is a press, not a switch: it springs back.
    if (apvts.getRawParameterValue("LOOP_CLEAR")->load() > 0.5f)
        apvts.getParameter("LOOP_CLEAR")->setValueNotifyingHost(0.0f);

    // ON stays lit while a capture is wanted or under way. When the capture has ended by itself (the four bar
    // limit) or the loop was cleared, it falls back to off. It waits two ticks, and for any request not yet
    // taken by the audio thread, so a press is never undone.
    const bool armOn = apvts.getRawParameterValue("LOOP_ARM")->load() > 0.5f;
    const auto state = static_cast<fluxion::LoopEngine::State>(loopState.load());
    const bool quiet = state == fluxion::LoopEngine::State::Idle || state == fluxion::LoopEngine::State::Playback;

    if (armOn && quiet && loopRequest.load() == 0)
    {
        if (++armOnTicks >= 2)
        {
            apvts.getParameter("LOOP_ARM")->setValueNotifyingHost(0.0f);
            armOnTicks = 0;
        }
    }
    else
    {
        armOnTicks = 0;
    }
}

//==============================================================================

juce::AudioProcessorValueTreeState::ParameterLayout
FluxionAudioProcessor::createParameterLayout(std::atomic<bool>* syncFlag)
{
    using Float = juce::AudioParameterFloat;
    using Attributes = juce::AudioParameterFloatAttributes;

    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    const juce::NormalisableRange<float> knobRange(0.0f, 1.0f);

    // GRID: 1/4 at 12 o'clock. The knob is continuous so the same control serves MS mode. In Sync mode the
    // sound uses the nearest of the nine positions and the text shows it.
    layout.add(std::make_unique<Float>(
        juce::ParameterID { "GRID", 1 },
        "Grid",
        knobRange,
        0.5f,
        Attributes()
            .withStringFromValueFunction(
                [syncFlag](float v, int) { return gridToText(v, syncFlag->load()); })
            .withValueFromStringFunction(
                [syncFlag](const juce::String& t) { return gridFromText(t, syncFlag->load()); })));

    // ORBIT: the central filter frequency, 1000 Hz at 12 o'clock, 250 Hz to 4 kHz.
    layout.add(std::make_unique<Float>(
        juce::ParameterID { "ORBIT", 1 },
        "Orbit",
        knobRange,
        0.5f,
        Attributes()
            .withStringFromValueFunction(
                [](float v, int) { return orbitToText(v); })
            .withValueFromStringFunction(
                [](const juce::String& t) { return orbitFromText(t); })));

    // COMPLEXITY: 12 o'clock is one chain. Away from centre the secondary then tertiary chains join.
    // The side sets whether high chains run faster (right) or slower (left) than the Grid.
    layout.add(std::make_unique<Float>(
        juce::ParameterID { "COMPLEXITY", 1 },
        "Complexity",
        knobRange,
        0.5f,
        Attributes()
            .withStringFromValueFunction(
                [](float v, int) { return bipolarToText(v); })
            .withValueFromStringFunction(
                [](const juce::String& t) { return bipolarFromText(t); })));

    // PRESENCE: bipolar. Left raises the central chain, right raises the secondary and tertiary chains.
    layout.add(std::make_unique<Float>(
        juce::ParameterID { "PRESENCE", 1 },
        "Presence",
        knobRange,
        0.5f,
        Attributes()
            .withStringFromValueFunction(
                [](float v, int) { return bipolarToText(v); })
            .withValueFromStringFunction(
                [](const juce::String& t) { return bipolarFromText(t); })));

    // CHARACTER: bipolar. Centre is clean. Left is ping-pong, right is analogue.
    layout.add(std::make_unique<Float>(
        juce::ParameterID { "CHARACTER", 1 },
        "Character",
        knobRange,
        0.5f,
        Attributes()
            .withStringFromValueFunction(
                [](float v, int) { return bipolarToText(v); })
            .withValueFromStringFunction(
                [](const juce::String& t) { return bipolarFromText(t); })));

    // GATE: bipolar. 12 o'clock is open. Left is a square gate, right is smooth, one cycle per Grid division.
    layout.add(std::make_unique<Float>(
        juce::ParameterID { "GATE", 1 },
        "Gate",
        knobRange,
        0.5f,
        Attributes()
            .withStringFromValueFunction(
                [](float v, int) { return bipolarToText(v); })
            .withValueFromStringFunction(
                [](const juce::String& t) { return bipolarFromText(t); })));

    // WANDER: bipolar. Movement inside the feedback paths only. Left is timbre, right is timing and detune.
    layout.add(std::make_unique<Float>(
        juce::ParameterID { "WANDER", 1 },
        "Wander",
        knobRange,
        0.5f,
        Attributes()
            .withStringFromValueFunction(
                [](float v, int) { return bipolarToText(v); })
            .withValueFromStringFunction(
                [](const juce::String& t) { return bipolarFromText(t); })));

    // DIFFUSE: bipolar. Softening and spreading of the repeats. Left warms and spreads the lows, right
    // spreads and softens the highs. 12 o'clock is defined, clear repeats.
    layout.add(std::make_unique<Float>(
        juce::ParameterID { "DIFFUSE", 1 },
        "Diffuse",
        knobRange,
        0.5f,
        Attributes()
            .withStringFromValueFunction(
                [](float v, int) { return bipolarToText(v); })
            .withValueFromStringFunction(
                [](const juce::String& t) { return bipolarFromText(t); })));

    // LOOP. ON schedules a capture at the next Grid boundary and OFF schedules its end. It lights while a capture is
    // wanted or under way. CLEAR is a press. SOURCE chooses what is recorded: the input (Pre) or the delay's
    // output (Post).
    layout.add(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { "LOOP_ARM", 1 },
        "Loop",
        false,
        juce::AudioParameterBoolAttributes()
            .withStringFromValueFunction(
                [](bool v, int) { return v ? juce::String("On") : juce::String("Off"); })));

    layout.add(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { "LOOP_CLEAR", 1 },
        "Loop clear",
        false));

    layout.add(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { "LOOP_SRC", 1 },
        "Loop source",
        false,
        juce::AudioParameterBoolAttributes()
            .withStringFromValueFunction(
                [](bool v, int) { return v ? juce::String("Post") : juce::String("Pre"); })));

    layout.add(std::make_unique<Float>(
        juce::ParameterID { "LOOP_VOL", 1 },
        "Loop volume",
        juce::NormalisableRange<float>(-60.0f, 6.0f, 0.1f),
        0.0f,
        Attributes()
            .withStringFromValueFunction(
                [](float v, int) { return decibelsToText(v); })
            .withValueFromStringFunction(
                [](const juce::String& t) { return decibelsFromText(t, 6.0f); })));

    layout.add(std::make_unique<Float>(
        juce::ParameterID { "LOOP_FB", 1 },
        "Loop feedback",
        knobRange,
        0.0f,
        Attributes()
            .withStringFromValueFunction(
                [](float v, int) { return juce::String(juce::roundToInt(v * 100.0f)) + "%"; })
            .withValueFromStringFunction(
                [](const juce::String& t) { return juce::jlimit(0.0f, 1.0f, t.retainCharacters("0123456789.").getFloatValue() / 100.0f); })));

    // MIX BYPASS for the Loop and the Hold. Off (the default): the layer is part of the wet signal and fades out
    // with MIX, like the delay. On: the layer skips MIX and plays at MIX 0% too, so Fluxion can be a stand-alone
    // looper. The Gate still acts on it.
    layout.add(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { "LOOP_MIXBYP", 1 },
        "Loop bypasses mix",
        false,
        juce::AudioParameterBoolAttributes()
            .withStringFromValueFunction(
                [](bool v, int) { return v ? juce::String("Bypass") : juce::String("In mix"); })));

    // HOLD. Pressing captures the last Grid division and repeats it. Pressing again releases it. SOURCE chooses what
    // the ring records: the input (Pre), the delay's output (Post) or the loop's playback (Loop). LENGTH is how
    // much of the capture repeats, from all of it down to 1 ms.
    layout.add(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { "HOLD", 1 },
        "Hold",
        false,
        juce::AudioParameterBoolAttributes()
            .withStringFromValueFunction(
                [](bool v, int) { return v ? juce::String("On") : juce::String("Off"); })));

    layout.add(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { "HOLD_SRC", 1 },
        "Hold source",
        juce::StringArray { "Pre", "Post", "Loop" },
        0));

    layout.add(std::make_unique<Float>(
        juce::ParameterID { "HOLD_LEN", 1 },
        "Hold length",
        knobRange,
        1.0f,
        Attributes()
            .withStringFromValueFunction(
                [](float v, int) { return juce::String(juce::roundToInt(v * 100.0f)) + "%"; })
            .withValueFromStringFunction(
                [](const juce::String& t) { return juce::jlimit(0.0f, 1.0f, t.retainCharacters("0123456789.").getFloatValue() / 100.0f); })));

    layout.add(std::make_unique<Float>(
        juce::ParameterID { "HOLD_VOL", 1 },
        "Hold volume",
        juce::NormalisableRange<float>(-60.0f, 6.0f, 0.1f),
        0.0f,
        Attributes()
            .withStringFromValueFunction(
                [](float v, int) { return decibelsToText(v); })
            .withValueFromStringFunction(
                [](const juce::String& t) { return decibelsFromText(t, 6.0f); })));

    layout.add(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { "HOLD_MIXBYP", 1 },
        "Hold bypasses mix",
        false,
        juce::AudioParameterBoolAttributes()
            .withStringFromValueFunction(
                [](bool v, int) { return v ? juce::String("Bypass") : juce::String("In mix"); })));

    // ENERGY: bipolar, 12 o'clock is the controlled, stable feedback.
    layout.add(std::make_unique<Float>(
        juce::ParameterID { "ENERGY", 1 },
        "Energy",
        knobRange,
        0.5f,
        Attributes()
            .withStringFromValueFunction(
                [](float v, int) { return bipolarToText(v); })
            .withValueFromStringFunction(
                [](const juce::String& t) { return bipolarFromText(t); })));

    // Global timing switch. On is Sync (host tempo), off is MS.
    layout.add(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { "SYNC_MS", 1 },
        "Sync",
        true,
        juce::AudioParameterBoolAttributes()
            .withStringFromValueFunction(
                [](bool v, int) { return v ? juce::String("Sync") : juce::String("MS"); })));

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

    // Global dry/wet. 35% wet by default so a new instance gives a useful delay. 0% is the dry signal.
    layout.add(std::make_unique<Float>(
        juce::ParameterID { "MIX", 1 },
        "Mix",
        knobRange,
        0.35f,
        Attributes()
            .withStringFromValueFunction(
                [](float v, int) { return mixToText(v); })
            .withValueFromStringFunction(
                [](const juce::String& t) { return mixFromText(t); })));

    addDecibels("OUTPUT", "Output", outputMaxDb);

    return layout;
}

//==============================================================================

bool FluxionAudioProcessor::isBusesLayoutSupported(
    const BusesLayout& layouts) const
{
    return layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

//==============================================================================

void FluxionAudioProcessor::prepareToPlay(double sampleRate, int)
{
    currentSampleRate = sampleRate;

    // Zero latency: the delay has no lookahead, and the dry signal is not delayed.
    setLatencySamples(0);

    clock.prepare(sampleRate);
    chains.prepare(sampleRate);
    gate.prepare(sampleRate);
    loop.prepare(sampleRate, 60.0);
    hold.prepare(sampleRate, 32.0);

    inputGain.reset(sampleRate, 0.02);
    outputGain.reset(sampleRate, 0.02);
    mixAmount.reset(sampleRate, 0.03);
    feedbackGain.reset(sampleRate, 0.05);
    loopBypass.reset(sampleRate, 0.02);
    holdBypass.reset(sampleRate, 0.02);

    resetState();

    offlineSeeded = false;
    reseedRequested.store(false);
}

// Clears the delay and puts every smoothed value on its target, so a render starts the same way every time.
void FluxionAudioProcessor::resetState()
{
    chains.reset();
    chains.reseed(static_cast<std::uint64_t>(seed.load()));
    gate.reset();
    loop.reset();
    hold.reset();
    holdState.store(0);
    loopPendingKind = 0;
    msCounter = 0.0;
    loopState.store(0);
    clock.reset();
    side = lastSide = 1;
    lastGridIndex = -1;
    lastSync = syncParam->load() > 0.5f;
    syncDisplay.store(lastSync);

    inputGain.setCurrentAndTargetValue(dbToGain(inputDbParam->load()));
    outputGain.setCurrentAndTargetValue(dbToGain(outputDbParam->load()));
    mixAmount.setCurrentAndTargetValue(mixParam->load());
    loopBypass.setCurrentAndTargetValue(loopBypassParam->load() > 0.5f ? 1.0f : 0.0f);
    holdBypass.setCurrentAndTargetValue(holdBypassParam->load() > 0.5f ? 1.0f : 0.0f);
    feedbackGain.setCurrentAndTargetValue(fluxion::energyToFeedback(energyParam->load()));
}

//==============================================================================

void FluxionAudioProcessor::processBlock(
    juce::AudioBuffer<float>& buffer,
    juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();

    if (numChannels < 1 || numSamples < 1)
        return;

    // Random behaviour (from Stage 3) runs freely while playing and does not restart on transport start.
    // An offline render starts from the saved seed with an empty delay, so bounces repeat.
    if (isNonRealtime())
    {
        if (! offlineSeeded)
        {
            resetState();
            offlineSeeded = true;
        }
    }
    else
    {
        offlineSeeded = false;
    }

    if (reseedRequested.exchange(false))
        resetState();

    // Host tempo, time signature and position, once per block.
    fluxion::HostInfo host;

    if (auto* hostPlayHead = getPlayHead())
    {
        if (const auto position = hostPlayHead->getPosition())
        {
            if (const auto bpm = position->getBpm())
            {
                host.hasTempo = true;
                host.bpm = *bpm;
            }

            if (const auto signature = position->getTimeSignature())
            {
                host.hasTimeSignature = true;
                host.numerator = signature->numerator;
                host.denominator = signature->denominator;
            }

            if (const auto ppq = position->getPpqPosition())
            {
                host.hasPosition = true;
                host.ppq = *ppq;
            }

            host.playing = position->getIsPlaying();
        }
    }

    const fluxion::BlockTime time = clock.begin(host);

    // The delay time for this block. A step change in Sync mode, or a change of mode, crossfades.
    // Tempo changes and the MS knob glide.
    const bool sync = syncParam->load() > 0.5f;
    const double knob = static_cast<double>(gridParam->load());
    const int gridIndex = sync ? fluxion::gridIndexFromKnob(knob) : -1;

    const double ms = fluxion::delayMs(sync, knob, time.bpm, time.numerator, time.denominator);
    const bool stepChange = (sync != lastSync) || (sync && gridIndex != lastGridIndex);

    // Complexity: its side decides which way the chain times run. A dead band of 0.4% either side of
    // 12 o'clock stops a trembling knob from flipping the side again and again.
    const double complexityKnob = static_cast<double>(complexityParam->load());

    if (complexityKnob > 0.502)
        side = 1;
    else if (complexityKnob < 0.498)
        side = -1;

    // Crossing 12 o'clock crossfades the chain times. The extra chains are almost silent there.
    const bool crossfade = stepChange || side != lastSide;

    chains.setControls(fluxion::orbitHz(static_cast<double>(orbitParam->load())),
                       fluxion::complexityDistance(complexityKnob),
                       static_cast<double>(presenceParam->load()),
                       static_cast<double>(characterParam->load()));
    chains.setTiming(ms, side, crossfade);
    chains.setWander(static_cast<double>(wanderParam->load()));
    chains.setDiffuse(static_cast<double>(diffuseParam->load()));

    // The gate runs one cycle per Grid division. In Sync it is locked to the host position (or the internal
    // clock when the host is stopped). In MS it free-runs at the Grid time.
    {
        const double gateKnob = static_cast<double>(gateParam->load());

        if (sync)
        {
            const double length = fluxion::gridLengthQuarters(gridIndex, fluxion::barQuarters(time.numerator, time.denominator));
            gate.setBlock(true, time.ppqStart / length, time.bpm / 60.0 / length / currentSampleRate, gateKnob);
        }
        else
        {
            gate.setBlock(false, 0.0, 1000.0 / (fluxion::gridMsFromKnob(knob) * currentSampleRate), gateKnob);
        }
    }

    lastSide = side;
    lastSync = sync;
    lastGridIndex = gridIndex;
    syncDisplay.store(sync);

    inputGain.setTargetValue(dbToGain(inputDbParam->load()));
    outputGain.setTargetValue(dbToGain(outputDbParam->load()));
    mixAmount.setTargetValue(mixParam->load());
    feedbackGain.setTargetValue(fluxion::energyToFeedback(energyParam->load()));

    // LOOP: button presses from the message thread, then the boundary the capture is waiting for.
    int loopEventIndex = -1;
    {
        if (loopClearRequest.exchange(false))
            loop.clear();

        const int request = loopRequest.exchange(0);

        if (request == 1)
            loop.pressOn();
        else if (request == 2)
            loop.pressOff();

        const double barQ = fluxion::barQuarters(time.numerator, time.denominator);

        fluxion::LoopEngine::Controls controls;
        controls.volume = dbToGain(loopVolumeParam->load());
        controls.feedback = static_cast<double>(loopFeedbackParam->load());
        controls.character = 2.0 * static_cast<double>(characterParam->load()) - 1.0;
        controls.diffuse = 2.0 * static_cast<double>(diffuseParam->load()) - 1.0;

        // Four bars, or 8 seconds in MS mode.
        const double limit = sync ? fluxion::quartersToSamples(4.0 * barQ, time.bpm, currentSampleRate) : 8.0 * currentSampleRate;
        loop.setControls(controls, static_cast<long>(limit));

        const auto wanted = loop.wanted();
        const int kind = wanted == fluxion::LoopEngine::Wanted::Start ? 1 : (wanted == fluxion::LoopEngine::Wanted::Stop ? 2 : 0);

        // A new request, or a change of mode, finds its boundary. It uses the Grid as it is now, and keeps it.
        if (kind != loopPendingKind || (kind != 0 && sync != loopPendingSync))
        {
            loopPendingKind = kind;
            loopPendingSync = sync;

            if (kind != 0)
            {
                if (sync)
                {
                    const double length = fluxion::gridLengthQuarters(gridIndex, barQ);
                    loopTarget = fluxion::nextBoundary(time.ppqStart, length);
                }
                else
                {
                    const double spacing = fluxion::gridMsFromKnob(knob) * currentSampleRate / 1000.0;
                    const double remainder = std::fmod(msCounter, spacing);
                    loopTarget = remainder < 1.0e-9 ? msCounter : msCounter + spacing - remainder;
                }
            }
        }

        if (kind != 0)
        {
            const double distance = sync ? (loopTarget - time.ppqStart) * 60.0 / time.bpm * currentSampleRate
                                         : loopTarget - msCounter;
            const long index = std::lround(distance);

            if (index < numSamples)
                loopEventIndex = static_cast<int>(std::max<long>(0, index));
        }

        loopState.store(static_cast<int>(loop.getState()));
    }

    // HOLD: the press captures the last Grid division as it is now, and keeps it until released.
    {
        const int request = holdRequest.exchange(0);

        fluxion::HoldEngine::Controls controls;
        controls.length = static_cast<double>(holdLengthParam->load());
        controls.volume = dbToGain(holdVolumeParam->load());
        controls.source = static_cast<int>(holdSourceParam->load() + 0.5f);
        controls.character = 2.0 * static_cast<double>(characterParam->load()) - 1.0;
        controls.diffuse = 2.0 * static_cast<double>(diffuseParam->load()) - 1.0;
        hold.setControls(controls);

        if (request == 1)
        {
            const double length = sync
                ? fluxion::quartersToSamples(fluxion::gridLengthQuarters(gridIndex, fluxion::barQuarters(time.numerator, time.denominator)),
                                             time.bpm, currentSampleRate)
                : fluxion::gridMsFromKnob(knob) * currentSampleRate / 1000.0;

            hold.press(std::lround(length));
        }
        else if (request == 2)
        {
            hold.release();
        }

        holdState.store(static_cast<int>(hold.getState()));
    }

    loopBypass.setTargetValue(loopBypassParam->load() > 0.5f ? 1.0f : 0.0f);
    holdBypass.setTargetValue(holdBypassParam->load() > 0.5f ? 1.0f : 0.0f);

    const bool loopPost = loopSourceParam->load() > 0.5f;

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

        // Wet path: soft clip, then the five chains (band-pass, delay and feedback each), summed.
        float wetL, wetR;

        chains.process(fluxion::softClip(dryL), fluxion::softClip(dryR),
                       feedbackGain.getNextValue(), wetL, wetR);

        // The Loop and the Hold are layers beside the delay. Each records its chosen source and plays back. A layer
        // joins the wet signal, and so fades with MIX, unless its switch takes it out of the Mix.
        const float chainL = wetL, chainR = wetR;
        float bypassL = 0.0f, bypassR = 0.0f;

        {
            const float sourceL = loopPost ? chainL : fluxion::softClip(dryL);
            const float sourceR = loopPost ? chainR : fluxion::softClip(dryR);
            float loopL, loopR;

            loop.process(sourceL, sourceR, i == loopEventIndex, loopL, loopR);

            float holdL, holdR;

            hold.process(fluxion::softClip(dryL), fluxion::softClip(dryR), chainL, chainR, loop.rawLeft(), loop.rawRight(), holdL, holdR);

            const float loopOut = loopBypass.getNextValue();
            const float holdOut = holdBypass.getNextValue();

            wetL += loopL * (1.0f - loopOut) + holdL * (1.0f - holdOut);
            wetR += loopR * (1.0f - loopOut) + holdR * (1.0f - holdOut);
            bypassL = loopL * loopOut + holdL * holdOut;
            bypassR = loopR * loopOut + holdR * holdOut;
        }

        // The gate acts on all of it, the layers included.
        const float gateGain = gate.next();
        wetL *= gateGain;
        wetR *= gateGain;
        bypassL *= gateGain;
        bypassR *= gateGain;

        // Equal-power blend of the dry signal and the wet signal. 0% is exactly the dry signal. A layer that
        // bypasses the Mix is added after the blend, at its own level.
        float dryMix, wetMix;
        fluxion::equalPowerMix(mixAmount.getNextValue(), dryMix, wetMix);

        const float level = outputGain.getNextValue();

        const float outL = fluxion::softClip((dryL * dryMix + wetL * wetMix + bypassL) * level);
        const float outR = fluxion::softClip((dryR * dryMix + wetR * wetMix + bypassR) * level);

        left[i] = outL;

        if (right != nullptr)
            right[i] = outR;

        outPeak = std::max({ outPeak, std::abs(outL), std::abs(outR) });
    }

    clock.end(numSamples);
    msCounter += static_cast<double>(numSamples);
    loopState.store(static_cast<int>(loop.getState()));
    holdState.store(static_cast<int>(hold.getState()));

    inputLevel.store(inPeak);
    outputLevel.store(outPeak);
}

//==============================================================================

juce::AudioProcessorEditor* FluxionAudioProcessor::createEditor()
{
    return new FluxionAudioProcessorEditor(*this);
}

//==============================================================================

void FluxionAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty("seed", seed.load(), nullptr);

    std::unique_ptr<juce::XmlElement> xml(state.createXml());

    copyXmlToBinary(*xml, destData);
}

void FluxionAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(
        getXmlFromBinary(data, sizeInBytes));

    if (xml != nullptr && xml->hasTagName(apvts.state.getType()))
    {
        const auto state = juce::ValueTree::fromXml(*xml);

        apvts.replaceState(state);

        if (state.hasProperty("seed"))
            setSeed(static_cast<int>(state.getProperty("seed")));

        // A loaded project starts with the Loop idle: the buttons come back off, and no press is waiting.
        apvts.getParameter("LOOP_ARM")->setValueNotifyingHost(0.0f);
        apvts.getParameter("LOOP_CLEAR")->setValueNotifyingHost(0.0f);
        apvts.getParameter("HOLD")->setValueNotifyingHost(0.0f);
        holdRequest.store(0);
        loopRequest.store(0);
        loopClearRequest.store(false);

        syncDisplay.store(syncParam->load() > 0.5f);
    }
}

//==============================================================================

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new FluxionAudioProcessor();
}
