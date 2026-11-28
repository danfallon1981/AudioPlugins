#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"

// Colours, fonts and control styling for the whole plugin.
class OortLookAndFeel : public juce::LookAndFeel_V4
{
public:
    OortLookAndFeel();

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

class OortAudioProcessorEditor : public juce::AudioProcessorEditor,
                                 private juce::Timer
{
public:
    explicit OortAudioProcessorEditor(OortAudioProcessor&);
    ~OortAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    OortAudioProcessor& audioProcessor;

    // Declared before the controls so it outlives them.
    OortLookAndFeel lookAndFeel;

    using ButtonAttachment =
        juce::AudioProcessorValueTreeState::ButtonAttachment;

    using SliderAttachment =
        juce::AudioProcessorValueTreeState::SliderAttachment;

    // One main knob, plus an optional small attenuverter knob under it.
    // The attachments are declared last so they are destroyed first.
    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        juce::Slider cvSlider;
        juce::Label cvLabel;
        std::unique_ptr<SliderAttachment> attachment;
        std::unique_ptr<SliderAttachment> cvAttachment;
    };

    std::vector<std::unique_ptr<Knob>> knobs;

    // The two three-position switches and the VCA source, each shown as
    // a row of three buttons where one is always selected.
    std::array<juce::TextButton, 3> selectorAButtons;
    std::array<juce::TextButton, 3> selectorBButtons;
    std::array<juce::TextButton, 3> vcaButtons;

    // What the GEN source plays: the algorithm's oscillators or a plain tone.
    std::array<juce::TextButton, 5> waveButtons;
    juce::Label waveLabel;

    // Sub oscillator switch and the generator's ADSR.
    struct EnvelopeKnob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<SliderAttachment> attachment;
    };

    juce::TextButton subButton;
    juce::TextButton envelopeButton;
    std::array<EnvelopeKnob, 4> envelopeKnobs;
    std::unique_ptr<ButtonAttachment> subAttachment;
    std::unique_ptr<ButtonAttachment> envelopeAttachment;
    juce::Rectangle<int> envelopeGraphArea;
    juce::Rectangle<int> envelopeBoxArea;
    juce::Rectangle<int> rightBoxArea;

    juce::Label selectorALabel;
    juce::Label selectorBLabel;
    juce::Label vcaLabel;
    juce::Label algorithmLabel;

    void setUpButtons(juce::TextButton* buttons,
                      size_t count,
                      const char* parameterId,
                      const juce::StringArray& names,
                      int radioGroup);

    void selectOption(const char* parameterId, int index);
    void refreshButtons();

    int lastAlgorithm = -1;

    // Schematic lines, built in resized() and drawn in paint().
    //   thick solid  audio path
    //   thin dotted  control signal (CV and drift)
    //   thin solid   a control that feeds another
    juce::Path signalLines;
    juce::Path signalArrows;
    juce::Path controlDotted;
    juce::Path controlSolid;
    juce::Path controlArrows;
    std::vector<juce::Point<float>> junctionDots;
    juce::Rectangle<float> railTextArea;
    juce::Rectangle<float> cvLabelArea;

    // Meters, in dBFS, with peak hold and gradual decay.
    juce::Rectangle<int> meterArea;
    float inputMeterDb = -60.0f;
    float outputMeterDb = -60.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OortAudioProcessorEditor)
};
