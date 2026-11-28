#pragma once

#include <JuceHeader.h>
#include "DungeonProcessor.h"
#include "ReflektaProcessor.h"
#include "Generator.h"

class OortAudioProcessor : public juce::AudioProcessor,
                           private juce::Timer
{
public:
    OortAudioProcessor();
    ~OortAudioProcessor() override { stopTimer(); }

    // Audio processing
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;

    using juce::AudioProcessor::processBlock;

    void processBlock(juce::AudioBuffer<float>&,
                      juce::MidiBuffer&) override;

    // Editor
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    // Plugin information
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    // State
    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // Each choice of selector A, selector B and the VCA source has its own
    // on/off button parameter, so a host can map one key or MIDI note to each.
    // Pressing one selects that choice, then the button switches itself off.
    void pollSelectorTriggers();

    // Every knob is stored as its panel position, 0 to 1.
    // 0.5 is 12 o'clock for the knobs that have a neutral position.
    juce::AudioProcessorValueTreeState apvts;

    // Peak levels for the meters, written by the audio thread.
    std::atomic<float> inputLevel { 0.0f };
    std::atomic<float> outputLevel { 0.0f };

private:
    void timerCallback() override { pollSelectorTriggers(); }

    static juce::AudioProcessorValueTreeState::ParameterLayout
        createParameterLayout();

    std::atomic<float>* inputDbParam = nullptr;
    std::atomic<float>* outputDbParam = nullptr;

    std::atomic<float>* timeParam = nullptr;
    std::atomic<float>* formParam = nullptr;
    std::atomic<float>* feedParam = nullptr;
    std::atomic<float>* cellParam = nullptr;
    std::atomic<float>* seedParam = nullptr;
    std::atomic<float>* mixParam = nullptr;

    std::atomic<float>* basisParam = nullptr;
    std::atomic<float>* spanParam = nullptr;
    std::atomic<float>* warpParam = nullptr;
    std::atomic<float>* morphParam = nullptr;
    std::atomic<float>* scanParam = nullptr;
    std::atomic<float>* fieldParam = nullptr;
    std::atomic<float>* fuseParam = nullptr;
    std::atomic<float>* selectorAParam = nullptr;
    std::atomic<float>* selectorBParam = nullptr;
    std::atomic<float>* vcaSourceParam = nullptr;
    std::atomic<float>* generatorLevelParam = nullptr;
    std::atomic<float>* generatorWaveParam = nullptr;
    std::atomic<float>* subParam = nullptr;
    std::atomic<float>* envOnParam = nullptr;
    std::atomic<float>* envAttackParam = nullptr;
    std::atomic<float>* envDecayParam = nullptr;
    std::atomic<float>* envSustainParam = nullptr;
    std::atomic<float>* envReleaseParam = nullptr;
    std::atomic<float>* morphCvParam = nullptr;
    std::atomic<float>* basisCvParam = nullptr;
    std::atomic<float>* fieldCvParam = nullptr;
    std::atomic<float>* timeCvParam = nullptr;
    std::atomic<float>* formCvParam = nullptr;
    std::atomic<float>* driftDepthParam = nullptr;
    std::atomic<float>* driftSpeedParam = nullptr;

    juce::SmoothedValue<float> inputGain;
    juce::SmoothedValue<float> outputGain;
    juce::SmoothedValue<float> mixAmount;

    oort::DungeonProcessor dungeon;
    oort::ReflektaProcessor reflekta;
    oort::AnalogPair generator;
    oort::WaveshapePair shapePair;
    oort::ClusterBank cluster;
    oort::WavetableBank wavetable;
    oort::ClusterScan clusterScan;
    oort::SimpleTone simpleTone;
    oort::SubOscillator sub;
    oort::Adsr adsr;
    oort::StereoChorus chorus;
    oort::StereoFilter toneFilter;

    juce::SmoothedValue<float> generatorLevel;

    // MIDI notes held down, newest last. The newest sets the pitch.
    bool handleMidiMessage(const juce::MidiMessage& message);
    void removeNote(int note);

    std::array<int, 16> noteStack {};
    int noteCount = 0;
    int currentNote = 48;

    // VCA control signals.
    float gateEnvelope = 0.0f;
    float inputEnvelope = 0.0f;
    float vcaGain = 1.0f;

    // The control signal behind the VCA. It also drives the five knobs that
    // have attenuverters (MORPH, BASIS, FIELD, TIME, FORM).
    float cvSignal = 0.0f;

    // Slow drift on the five knobs that have attenuverters. Each destination
    // has its own pair of sine waves, so they never line up. Phases are in
    // double precision because the slowest rate is one cycle in minutes.
    std::array<double, 5> driftPhaseSlow {};
    std::array<double, 5> driftPhaseFast {};

    // Smooth switching between algorithms. Both generators and both
    // processors always run, and these set how much of each is heard.
    float weightA1B1 = 1.0f;
    float weightA1B2 = 0.0f;
    float weightA1B3 = 0.0f;
    float weightWavetable = 0.0f;
    float weightClusterScan = 0.0f;
    float parallelSine = 0.0f;
    float weightSine = 0.0f;
    float weightSquare = 0.0f;
    float weightSaw = 0.0f;
    float weightNoise = 0.0f;
    float weightSub = 0.0f;
    float envelopeMix = 0.0f;
    bool noteOnPending = false;
    float reflektaBlend = 0.0f;
    float saturationAmount = 0.0f;
    float blendSlew = 0.0f;

    float gateAttack = 0.0f;
    float gateRelease = 0.0f;
    float followAttack = 0.0f;
    float followRelease = 0.0f;
    float vcaSlew = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OortAudioProcessor)
};
