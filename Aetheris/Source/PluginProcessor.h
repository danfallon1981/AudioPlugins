#pragma once
#include <JuceHeader.h>
#include "Space.h"
#include "Movement.h"
#include "Tide.h"
#include "Tone.h"
#include "Gestures.h"
#include "Luminance.h"
#include "Fragments.h"

// Aetheris stage 8: PHASE, FRAGMENTS, LUMINANCE, flanger and filter gestures, plus GLOW, BODY, EDGE, the tide, shell, I/O, hybrid MIX, the space engine and DISTANCE, chorus, phaser and FLOW.
class AetherisAudioProcessor : public juce::AudioProcessor
{
public:
    AetherisAudioProcessor();

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    using juce::AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 30.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    void setSeed(int s) noexcept { seed.store(s); reseed.store(true); }
    int getSeed() const noexcept { return seed.load(); }

    void setTideTimeScale(double s) noexcept { tide.setTimeScale(s); }   // tests only

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<float> inputLevel { 0.0f }, outputLevel { 0.0f };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void resetState();

    aetheris::Space space;
    juce::SmoothedValue<float> inputGain, outputGain, mixAmount;
    aetheris::Movement movement;
    aetheris::Tide tide;
    aetheris::Tone tone;
    aetheris::Gestures gestures;
    aetheris::Luminance luminance;
    aetheris::Fragments fragments;
    std::atomic<float> *phase, *frag, *lum, *glow, *body, *edge, *tideKnob, *flow, *distance, *input, *output, *mix;
    std::atomic<int> seed { 1 };
    std::atomic<bool> reseed { false };
    bool offlineSeeded = false;
};
