#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"

// Colours, fonts and control styling for the whole plugin. Same design as
// Oort, Driftloom and Caldera. Only the highlight colour is different: Electric Cyan.
class FluxionLookAndFeel : public juce::LookAndFeel_V4
{
public:
    FluxionLookAndFeel();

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

class FluxionAudioProcessorEditor : public juce::AudioProcessorEditor,
                                      private juce::Timer
{
public:
    explicit FluxionAudioProcessorEditor(FluxionAudioProcessor&);
    ~FluxionAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    FluxionAudioProcessor& audioProcessor;

    // Declared before the controls so it outlives them.
    FluxionLookAndFeel lookAndFeel;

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

    // The global Sync/MS switch, under GRID.
    juce::TextButton syncButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> syncAttachment;

    // The Loop panel on the right: ON with its five states, CLEAR, and the source (Pre or Post).
    juce::TextButton loopButton, clearButton, sourceButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> loopAttachment, sourceAttachment;
    juce::Rectangle<int> loopBoxArea, holdBoxArea;

    // MIX BYPASS for each layer, and the Hold panel: HOLD, its source (Pre, Post, Loop) and its length knob.
    juce::TextButton loopMixButton, holdMixButton, holdButton, holdSourceButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> loopMixAttachment, holdMixAttachment, holdAttachment;
    int pulseTick = 0;

    // GRID's number follows the switch, so it is refreshed when the switch changes.
    bool shownSync = true;

    // INPUT, the meters, MIX and OUTPUT sit in a box, as in Driftloom.
    juce::Rectangle<int> bottomBoxArea;

    // Meters, in dBFS, with peak hold and gradual decay.
    juce::Rectangle<int> meterArea;
    float inputMeterDb = -60.0f;
    float outputMeterDb = -60.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FluxionAudioProcessorEditor)
};
