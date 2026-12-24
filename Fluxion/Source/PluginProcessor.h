#pragma once

#include <JuceHeader.h>
#include "Chains.h"
#include "Delay.h"
#include "DspCommon.h"
#include "Gate.h"
#include "HostClock.h"
#include "Hold.h"
#include "Loop.h"

// Fluxion: a kinetic delay. Built so far:
//   Stage 1: the shell (parameters, state, seed, meters, MIX, input and output stages), host timing with the
//            Grid and the Sync/MS switch, and a stereo delay with a safe feedback path driven by ENERGY.
//   Stage 2: ORBIT and COMPLEXITY. Five frequency chains, each with its own delay and feedback state.
//   Stage 3 so far: PRESENCE (central chain against the added chains), CHARACTER (ping-pong, analogue),
//            WANDER (movement in the feedback paths), GATE (rhythmic gate on the wet signal) and
//            DIFFUSE (softening and spreading of the repeats, inside every feedback path).
//   Stage 4: LOOP. Capture quantised to the Grid, playback through Character and Diffuse, feedback into the buffer.
//   Stage 5: HOLD. A retroactive capture of the last Grid division, repeated, with a Hold Length window.
// Loop and Hold each have a switch: they follow MIX with the delay (the default), or bypass it, so that they
// keep playing at MIX 0% and the plugin can be a stand-alone looper.
class FluxionAudioProcessor : public juce::AudioProcessor,
                              private juce::AudioProcessorValueTreeState::Listener,
                              private juce::Timer
{
public:
    FluxionAudioProcessor();
    ~FluxionAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;

    using juce::AudioProcessor::processBlock;

    void processBlock(juce::AudioBuffer<float>&,
                      juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }

    // Feedback at the right end of ENERGY (0.95) dies away within this time at the shortest Grid values.
    double getTailLengthSeconds() const override { return 20.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    // State: every control as stored, plus the seed that makes random behaviour repeatable.
    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    int getSeed() const noexcept { return seed.load(); }

    // Takes effect at the start of the next audio block.
    void setSeed(int newSeed) noexcept
    {
        seed.store(newSeed);
        reseedRequested.store(true);
    }

    // True while the Sync/MS switch is on Sync. The value text of GRID follows it.
    std::atomic<bool> syncDisplay { true };

    // Declared after syncDisplay, which the parameter text functions read.
    juce::AudioProcessorValueTreeState apvts;

    // The Hold's state for the interface (a HoldEngine::State as an int).
    std::atomic<int> holdState { 0 };

    // The Loop's state for the interface (a LoopEngine::State as an int), written by the audio thread.
    std::atomic<int> loopState { 0 };

    // Peak levels for the meters, written by the audio thread.
    std::atomic<float> inputLevel { 0.0f };
    std::atomic<float> outputLevel { 0.0f };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout
        createParameterLayout(std::atomic<bool>* syncFlag);

    void parameterChanged(const juce::String& parameterId, float newValue) override;

    // Buttons that act and then reset themselves are cleared here, on the message thread, because parameters
    // must not be written from the audio thread. The same timer lets LOOP ON fall back to off when the capture
    // ends by itself.
    void timerCallback() override;

    void resetState();

    std::atomic<float>* gridParam = nullptr;
    std::atomic<float>* syncParam = nullptr;
    std::atomic<float>* orbitParam = nullptr;
    std::atomic<float>* complexityParam = nullptr;
    std::atomic<float>* presenceParam = nullptr;
    std::atomic<float>* characterParam = nullptr;
    std::atomic<float>* wanderParam = nullptr;
    std::atomic<float>* gateParam = nullptr;
    std::atomic<float>* diffuseParam = nullptr;
    std::atomic<float>* loopVolumeParam = nullptr;
    std::atomic<float>* loopFeedbackParam = nullptr;
    std::atomic<float>* loopSourceParam = nullptr;
    std::atomic<float>* loopBypassParam = nullptr;
    std::atomic<float>* holdLengthParam = nullptr;
    std::atomic<float>* holdVolumeParam = nullptr;
    std::atomic<float>* holdSourceParam = nullptr;
    std::atomic<float>* holdBypassParam = nullptr;
    std::atomic<float>* energyParam = nullptr;
    std::atomic<float>* inputDbParam = nullptr;
    std::atomic<float>* outputDbParam = nullptr;
    std::atomic<float>* mixParam = nullptr;

    juce::SmoothedValue<float> inputGain;
    juce::SmoothedValue<float> outputGain;
    juce::SmoothedValue<float> mixAmount;
    juce::SmoothedValue<float> feedbackGain;

    fluxion::HostClock clock;
    fluxion::ChainBank chains;
    fluxion::Gate gate;
    fluxion::LoopEngine loop;
    fluxion::HoldEngine hold;

    // How far each layer is out of the Mix, 0 (follows MIX) to 1 (bypasses it). Smoothed, so the switch never clicks.
    juce::SmoothedValue<float> loopBypass, holdBypass;

    // Hold button request from parameterChanged to the audio thread: 1 = press, 2 = release.
    std::atomic<int> holdRequest { 0 };

    // Button requests from parameterChanged to the audio thread: 1 = ON, 2 = OFF.
    std::atomic<int> loopRequest { 0 };
    std::atomic<bool> loopClearRequest { false };
    int armOnTicks = 0;

    // The Grid boundary the Loop is waiting for, in the domain it was computed in.
    int loopPendingKind = 0;            // 0 nothing, 1 start, 2 stop
    bool loopPendingSync = true;
    double loopTarget = 0.0;            // quarter notes (Sync) or samples (MS)
    double msCounter = 0.0;             // free-running sample count, for MS mode

    // The last timing seen, to tell a step change (crossfade) from a smooth change (glide).
    int lastGridIndex = -1;
    bool lastSync = true;
    int side = 1;                  // +1 right of centre, -1 left, with a small dead band at 12 o'clock
    int lastSide = 1;

    std::atomic<int> seed { 1 };
    std::atomic<bool> reseedRequested { false };
    bool offlineSeeded = false;
    double currentSampleRate = 48000.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FluxionAudioProcessor)
};
