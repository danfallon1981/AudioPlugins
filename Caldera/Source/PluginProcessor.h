#pragma once

#include <JuceHeader.h>
#include "DspCommon.h"
#include "Heat.h"
#include "Influence.h"
#include "Mass.h"
#include "Makeup.h"
#include "Pressure.h"
#include "Redux.h"

// Caldera: a nonlinear sound-shaping effect. Four expressive controls (HEAT, MASS,
// PRESSURE, VENT), a global MIX, and the shared in/out panel.
//
// Built so far: the shell (parameters, state, seed, meters, MIX, input and output
// stages), the Simmer core (Pressure's compressor, then Heat's 4x oversampled
// shaper, then a fixed makeup gain), both sides of the MASS, PRESSURE and HEAT
// knobs (Erosion and Compaction, Implosion and Rupture, Fracture and Combustion),
// and VENT with Redux, the destructive layer that runs in parallel. The influence
// matrix between the knobs is being built one target at a time: the four hooks into
// Mass are in, the other eight are next.
class CalderaAudioProcessor : public juce::AudioProcessor
{
public:
    CalderaAudioProcessor();
    ~CalderaAudioProcessor() override = default;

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

    // Nothing in Caldera feeds back, so there is no tail.
    double getTailLengthSeconds() const override { return 0.0; }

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

    // For the tests only: turns the whole influence matrix off, so a render can be compared with and without it.
    void setInfluenceEnabled(bool enabled) noexcept { influenceEnabled.store(enabled); }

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

    // The four character controls. Stored as panel positions, 0.5 at 12 o'clock.
    // All four move the sound.
    std::atomic<float>* heatParam = nullptr;
    std::atomic<float>* massParam = nullptr;
    std::atomic<float>* pressureParam = nullptr;
    std::atomic<float>* ventParam = nullptr;

    std::atomic<float>* inputDbParam = nullptr;
    std::atomic<float>* outputDbParam = nullptr;
    std::atomic<float>* mixParam = nullptr;

    juce::SmoothedValue<float> inputGain;
    juce::SmoothedValue<float> outputGain;
    juce::SmoothedValue<float> mixAmount;
    juce::SmoothedValue<float> pressureKnob;
    juce::SmoothedValue<float> heatKnob;
    juce::SmoothedValue<float> massKnob;
    juce::SmoothedValue<float> ventKnob;

    // Works out Mass's, Pressure's and Heat's settings and the makeup gain from the (smoothed) knobs.
    void updateControls(float pressure, float heat, float mass, float vent) noexcept;

    caldera::PressureShaper shaper;
    int controlCounter = 0;

    caldera::MassEngine mass;
    caldera::PressureEngine pressure;
    caldera::HeatEngine heat;
    caldera::ReduxEngine redux;
    caldera::ReduxControls reduxControls;
    float makeupGain = 1.0f;

    // The output ceiling falls from 0 dBFS towards -3 dBFS as Redux opens (G of 0 to 1), in proportion to MIX,
    // so heavy destruction cannot reach full scale. Zero at Vent 12 o'clock.
    float ceilingDepth = 0.0f;

    std::atomic<bool> influenceEnabled { true };
    std::atomic<int> seed { 1 };
    std::atomic<bool> reseedRequested { false };
    bool offlineSeeded = false;
    double currentSampleRate = 48000.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CalderaAudioProcessor)
};
