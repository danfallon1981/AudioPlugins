#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"

// Colours, fonts and control styling for the whole plugin. Same design as
// Oort. Only the highlight colour is different: Vintage Ochre.
class DriftloomLookAndFeel : public juce::LookAndFeel_V4
{
public:
    DriftloomLookAndFeel();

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

class DriftloomAudioProcessorEditor : public juce::AudioProcessorEditor,
                                      private juce::Timer
{
public:
    explicit DriftloomAudioProcessorEditor(DriftloomAudioProcessor&);
    ~DriftloomAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    DriftloomAudioProcessor& audioProcessor;

    // Declared before the controls so it outlives them.
    DriftloomLookAndFeel lookAndFeel;

    using SliderAttachment =
        juce::AudioProcessorValueTreeState::SliderAttachment;

    // The attachments are declared last so they are destroyed first.
    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<SliderAttachment> attachment;
    };

    std::vector<std::unique_ptr<Knob>> knobs;

    // Hairlines between neighbouring knobs, built in resized().
    // They hint at the connections between the six controls, nothing more.
    juce::Path linkLines;
    std::vector<juce::Point<float>> linkDots;

    // The bottom row sits in a box, like Oort's grouped controls.
    juce::Rectangle<int> bottomBoxArea;

    // Meters, in dBFS, with peak hold and gradual decay.
    juce::Rectangle<int> meterArea;
    float inputMeterDb = -60.0f;
    float outputMeterDb = -60.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DriftloomAudioProcessorEditor)
};
