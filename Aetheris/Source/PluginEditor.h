#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "PhaseDial.h"
// Colours, fonts and control styling for the whole plugin. Same design as
// Oort, Driftloom and Caldera. Only the highlight colour is different: Nebula Violet.
class AetherisLookAndFeel : public juce::LookAndFeel_V4
{
public:
    AetherisLookAndFeel();

    // Value boxes have no fill or outline until you click one to type.
    juce::Label* createSliderTextBox(juce::Slider&) override;

    // Knobs marked "bipolar" fill outward from 12 o'clock instead of
    // from the left stop.
    void drawRotarySlider(juce::Graphics&,
                          int x, int y, int width, int height,
                          float sliderPosProportional,
                          float rotaryStartAngle,
                          float rotaryEndAngle,
                          juce::Slider&) override;

    juce::Typeface::Ptr regularTypeface;
    juce::Typeface::Ptr boldTypeface;
};

class AetherisAudioProcessorEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit AetherisAudioProcessorEditor(AetherisAudioProcessor&);
    ~AetherisAudioProcessorEditor() override;
    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    AetherisAudioProcessor& audioProcessor;
    AetherisLookAndFeel lookAndFeel;     // before the controls so it outlives them

    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    std::vector<std::unique_ptr<Knob>> knobs;
    std::unique_ptr<PhaseDial> phaseDial;
    float inputMeterDb = -60.0f, outputMeterDb = -60.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AetherisAudioProcessorEditor)
};
