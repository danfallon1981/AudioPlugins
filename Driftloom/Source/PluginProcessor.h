#pragma once

#include <JuceHeader.h>
#include "Age.h"
#include "Dust.h"
#include "Echo.h"
#include "Influence.h"
#include "Tremor.h"
#include "Wander.h"

class DriftloomAudioProcessor : public juce::AudioProcessor
{
public:
    DriftloomAudioProcessor();
    ~DriftloomAudioProcessor() override = default;

    // Audio processing
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;

    using juce::AudioProcessor::processBlock;

    void processBlock(juce::AudioBuffer<float>&,
                      juce::MidiBuffer&) override;

    // Editor.
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    // Plugin information
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    // State: every knob as its panel position (0 to 1, 0.5 at 12 o'clock),
    // plus the seed that makes random behaviour repeatable.
    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    int getSeed() const noexcept { return seed.load(); }

    // Tests only: switch the influences between controls off, to compare with them on.
    void setInfluenceEnabled(bool on) noexcept { influenceEnabled.store(on); }

    // Takes effect at the start of the next audio block.
    void setSeed(int newSeed) noexcept
    {
        seed.store(newSeed);
        reseedRequested.store(true);
    }

    juce::AudioProcessorValueTreeState apvts;

    // Peak levels for the meters, written by the audio thread.
    std::atomic<float> inputLevel { 0.0f };
    std::atomic<float> outputLevel { 0.0f };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout
        createParameterLayout();

    void resetModulation();

    // The six character controls. All six are built. PACE has no audio of its own: it is passed to
    // Wander, Tremor and Echo, which change how their movement and repeats relate in time so the parameter list is final, and do nothing yet.
    std::atomic<float>* wanderParam = nullptr;
    std::atomic<float>* ageParam = nullptr;
    std::atomic<float>* dustParam = nullptr;
    std::atomic<float>* tremorParam = nullptr;
    std::atomic<float>* echoParam = nullptr;
    std::atomic<float>* paceParam = nullptr;

    std::atomic<float>* inputDbParam = nullptr;
    std::atomic<float>* outputDbParam = nullptr;
    std::atomic<float>* mixParam = nullptr;

    juce::SmoothedValue<float> inputGain;
    juce::SmoothedValue<float> outputGain;
    juce::SmoothedValue<float> mixAmount;

    driftloom::TremorEngine tremor;
    driftloom::WanderEngine wander;
    driftloom::AgeEngine age;
    driftloom::EchoEngine echo;
    driftloom::DustEngine dust;
    int totalLatency = 0;

    // The dry signal waits as long as the wet path, so MIX blends aligned
    // signals and 0% is a bypass.
    std::array<driftloom::DelayLine, 2> dryLines;

    std::atomic<int> seed { 1 };
    std::atomic<bool> influenceEnabled { true };
    std::atomic<bool> reseedRequested { false };
    bool offlineSeeded = false;
    double currentSampleRate = 48000.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DriftloomAudioProcessor)
};
