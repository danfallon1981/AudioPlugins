#include "PluginEditor.h"
#include <BinaryData.h>

//==============================================================================

namespace
{
    struct KnobSpec
    {
        const char* id;
        const char* label;
        const char* cvId;   // nullptr when the knob has no attenuverter
        int row;
        int column;
        bool bipolar;       // true when 12 o'clock is the neutral position
        const char* cvText = "";     // label under the small knob, if any
        bool cvBipolar = true;       // small knob is neutral at 12 o'clock
    };

    // Left block. Row 0: knobs with attenuverters. Row 1: the generator level,
    // the drift speed and the drift. Row 2: input and output volume.
    // Right block, beyond the dotted line: two columns of four rows, where
    // the row number is rightBlockRow plus the row within that block.
    constexpr int rightBlockRow = 10;

    const KnobSpec knobSpecs[] = {
        { "MORPH", "TIMBRE", "MORPH_CV", 0, 0, false },
        { "BASIS", "TUNE", "BASIS_CV", 0, 1, true  },
        { "FIELD", "SHADE", "FIELD_CV", 0, 2, true  },
        { "TIME",  "TIME",  "TIME_CV",  0, 3, false },
        { "FORM",  "DIFFUSE",  "FORM_CV",  0, 4, false },

        { "GEN_LEVEL",   "GEN",   nullptr, 1, 0, false },
        { "DRIFT_SPEED", "SPEED", nullptr, 1, 3, false },
        { "DRIFT",       "DRIFT", nullptr, 1, 4, false },

        { "INPUT",  "INPUT",  nullptr, 2, 0, false },
        { "OUTPUT", "OUTPUT", nullptr, 2, 1, false },

        { "WARP", "MODULATE", nullptr, rightBlockRow + 0, 0, true  },
        { "SPAN", "SPREAD", nullptr, rightBlockRow + 0, 1, true  },
        { "MIX",  "MIX",  nullptr, rightBlockRow + 1, 0, false },
        { "FEED", "FEEDBACK", nullptr, rightBlockRow + 1, 1, true  },
        { "FUSE", "TEXTURE", nullptr, rightBlockRow + 2, 0, true  },
        { "CELL", "SKEW", nullptr, rightBlockRow + 2, 1, true  },
        { "SEED", "SEED", nullptr, rightBlockRow + 3, 0, false },
        { "SCAN", "MUTATE", nullptr, rightBlockRow + 3, 1, false }
    };

    constexpr int numRows = 3;
    constexpr int rowHeights[numRows] = { 204, 185, 137 };
    constexpr int rightRowHeight = 137;

    constexpr int labelGap = 12;      // empty space above each label
    constexpr int labelHeight = 18;
    constexpr int mainKnobHeight = 105;
    constexpr int cvKnobSize = 50;
    constexpr int cvGap = 13;         // between a main knob and its small knob
    constexpr int cellWidth = 120;
    constexpr int gridLeft = 40;
    constexpr int gridTop = 146;
    constexpr int waveButtonWidth = 47;

    // Index is (selector A position * 3) + selector B position.
    const char* const algorithmNames[9] = {
        "2 oscillators + metallic delay",
        "waveshaping pair + diffuse delay",
        "sine cluster + metallic delay",
        "4 osc wavetable, bit depth + metallic delay",
        "4 osc wavetable, phase mod + metallic delay",
        "4 osc wavetable + diffuse delay",
        "diatonic cluster + diffuse delay",
        "cluster scan + metallic delay",
        "cluster scan + diffuse delay"
    };

    // Palette.
    const juce::Colour background(0xff16181d);
    const juce::Colour accent(0xff39ff88);
    const juce::Colour cvAccent(0xff7aa2e0);
    const juce::Colour panel(0xff22252c);
    const juce::Colour outline(0xff3a3e48);
    const juce::Colour meterOff(0xff252830);
    const juce::Colour box(0xff1d2027);          // the lighter grey group boxes
    const juce::Colour boxEdge(0xff2a2e37);
    const juce::Colour valueText(0xff868b96);    // the numbers under each knob

    constexpr int windowWidth = 980;
    constexpr int windowHeight = 710;

    // Right block: a box centred between the dotted lane and the window edge,
    // and centred top to bottom in the window.
    constexpr int rightBoxPad = 12;
    constexpr int rightBoxWidth = 120 * 2 + rightBoxPad * 2;
    constexpr int rightBoxHeight = 137 * 4 + 16;
    constexpr int dottedLaneX = 40 + 120 * 5 + 30;

    constexpr int meterSegments = 36;
    constexpr float meterMinimumDb = -36.0f;
    constexpr float meterMaximumDb = 6.0f;
    constexpr float meterRangeDb = meterMaximumDb - meterMinimumDb;

    juce::Colour getMeterColour(float db)
    {
        if (db < -12.0f)
            return accent;                   // Green

        if (db < -3.0f)
            return juce::Colour(0xffe6a23c); // Orange

        return juce::Colour(0xffe04b43); // Red
    }

    void drawMeter(juce::Graphics& g,
                   float levelDb,
                   juce::Rectangle<float> bounds)
    {
        const float normalized = juce::jlimit(
            0.0f, 1.0f, (levelDb - meterMinimumDb) / meterRangeDb);

        const int activeSegments =
            static_cast<int>(std::ceil(normalized * meterSegments));

        const float gap = 2.0f;

        const float segmentWidth =
            (bounds.getWidth() - gap * (meterSegments - 1)) / meterSegments;

        for (int i = 0; i < meterSegments; ++i)
        {
            const float x =
                bounds.getX() + static_cast<float>(i) * (segmentWidth + gap);

            const juce::Rectangle<float> segment(
                x, bounds.getY(), segmentWidth, bounds.getHeight());

            if (i < activeSegments)
            {
                const float segmentDb =
                    meterMinimumDb
                    + (static_cast<float>(i) + 0.5f)
                    * meterRangeDb / static_cast<float>(meterSegments);

                g.setColour(getMeterColour(segmentDb));
            }
            else
            {
                g.setColour(meterOff);
            }

            g.fillRoundedRectangle(segment, 2.0f);
        }
    }

    void styleSlider(juce::Slider& slider, juce::Colour fill, bool bipolar)
    {
        slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        slider.getProperties().set("bipolar", bipolar);

        slider.setColour(juce::Slider::rotarySliderFillColourId, fill);
        slider.setColour(juce::Slider::rotarySliderOutlineColourId, outline);
        slider.setColour(juce::Slider::thumbColourId,
                         juce::Colour(0xffeeeeee));
        slider.setColour(juce::Slider::textBoxTextColourId, valueText);
        slider.setColour(juce::Slider::textBoxBackgroundColourId,
                         juce::Colours::transparentBlack);
        slider.setColour(juce::Slider::textBoxOutlineColourId,
                         juce::Colours::transparentBlack);
    }

    void styleLabel(juce::Label& label,
                    const juce::String& text,
                    juce::Typeface::Ptr typeface,
                    float size,
                    juce::Justification justification)
    {
        label.setText(text, juce::dontSendNotification);
        label.setJustificationType(justification);
        label.setColour(juce::Label::textColourId, juce::Colours::white);
        label.setFont(juce::FontOptions(typeface).withHeight(size));
    }
}

//==============================================================================

OortLookAndFeel::OortLookAndFeel()
{
    regularTypeface = juce::Typeface::createSystemTypefaceFor(
        BinaryData::MontserratRegular_ttf,
        BinaryData::MontserratRegular_ttfSize);

    boldTypeface = juce::Typeface::createSystemTypefaceFor(
        BinaryData::MontserratBold_ttf,
        BinaryData::MontserratBold_ttfSize);

    // Any text without an explicit font uses Montserrat Regular.
    if (regularTypeface != nullptr)
        setDefaultSansSerifTypeface(regularTypeface);

    // Drop-down boxes and menus.
    setColour(juce::ComboBox::backgroundColourId, panel);
    setColour(juce::ComboBox::textColourId, juce::Colours::white);
    setColour(juce::ComboBox::outlineColourId, outline);
    setColour(juce::ComboBox::arrowColourId, accent);

    setColour(juce::PopupMenu::backgroundColourId, panel);
    setColour(juce::PopupMenu::textColourId, juce::Colours::white);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, accent);
    setColour(juce::PopupMenu::highlightedTextColourId, background);

    // The value bubble shown while dragging a small knob.
    setColour(juce::TooltipWindow::backgroundColourId, panel);
    setColour(juce::TooltipWindow::textColourId, juce::Colours::white);
    setColour(juce::TooltipWindow::outlineColourId, accent);

    // Text boxes when you type a value.
    setColour(juce::TextEditor::backgroundColourId, panel);
    setColour(juce::TextEditor::textColourId, juce::Colours::white);
    setColour(juce::TextEditor::highlightColourId, accent.withAlpha(0.4f));
    setColour(juce::TextEditor::highlightedTextColourId, juce::Colours::white);
    setColour(juce::TextEditor::outlineColourId, outline);
    setColour(juce::TextEditor::focusedOutlineColourId, accent);
    setColour(juce::CaretComponent::caretColourId, accent);
}

juce::Label* OortLookAndFeel::createSliderTextBox(juce::Slider& slider)
{
    auto* label = juce::LookAndFeel_V4::createSliderTextBox(slider);

    label->setColour(juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    label->setColour(juce::Label::outlineColourId, juce::Colours::transparentBlack);

    // The number under a knob: small, and darker than the label above it.
    label->setFont(juce::FontOptions(regularTypeface).withHeight(11.5f));
    label->setColour(juce::Label::textWhenEditingColourId, juce::Colours::white);
    label->setColour(juce::TextEditor::textColourId, juce::Colours::white);

    // While you type a value, the box appears with the highlight outline.
    label->setColour(juce::Label::backgroundWhenEditingColourId, panel);
    label->setColour(juce::Label::outlineWhenEditingColourId, accent);
    label->setColour(juce::TextEditor::backgroundColourId, panel);
    label->setColour(juce::TextEditor::outlineColourId, accent);
    label->setColour(juce::TextEditor::focusedOutlineColourId, accent);

    return label;
}

void OortLookAndFeel::drawRotarySlider(
    juce::Graphics& g,
    int x, int y, int width, int height,
    float sliderPosProportional,
    float rotaryStartAngle,
    float rotaryEndAngle,
    juce::Slider& slider)
{
    const bool bipolar =
        static_cast<bool>(slider.getProperties().getWithDefault("bipolar", false));

    const auto bounds =
        juce::Rectangle<int>(x, y, width, height).toFloat().reduced(10.0f);

    const float radius = juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const float lineWidth = juce::jmin(8.0f, radius * 0.5f);
    const float arcRadius = radius - lineWidth * 0.5f;

    const float centreX = bounds.getCentreX();
    const float centreY = bounds.getCentreY();

    const float valueAngle = rotaryStartAngle
        + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);

    const float middleAngle = rotaryStartAngle
        + 0.5f * (rotaryEndAngle - rotaryStartAngle);

    const juce::PathStrokeType stroke(
        lineWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

    // Track.
    juce::Path track;
    track.addCentredArc(centreX, centreY, arcRadius, arcRadius, 0.0f,
                        rotaryStartAngle, rotaryEndAngle, true);

    g.setColour(slider.findColour(juce::Slider::rotarySliderOutlineColourId));
    g.strokePath(track, stroke);

    // A small mark at 12 o'clock on knobs that have a neutral position.
    if (bipolar)
    {
        const float tickInner = arcRadius - lineWidth * 0.5f - 5.0f;
        const float tickOuter = arcRadius + lineWidth * 0.5f + 5.0f;
        const float angle = middleAngle - juce::MathConstants<float>::halfPi;

        g.setColour(slider.findColour(juce::Slider::rotarySliderOutlineColourId)
                          .brighter(0.6f));

        g.drawLine(centreX + tickInner * std::cos(angle),
                   centreY + tickInner * std::sin(angle),
                   centreX + tickOuter * std::cos(angle),
                   centreY + tickOuter * std::sin(angle),
                   2.0f);
    }

    // Filled part: from the left stop, or outward from 12 o'clock.
    if (slider.isEnabled())
    {
        const float fromAngle = bipolar ? juce::jmin(middleAngle, valueAngle)
                                        : rotaryStartAngle;

        const float toAngle = bipolar ? juce::jmax(middleAngle, valueAngle)
                                      : valueAngle;

        if (toAngle - fromAngle > 0.01f)
        {
            juce::Path fill;
            fill.addCentredArc(centreX, centreY, arcRadius, arcRadius, 0.0f,
                               fromAngle, toAngle, true);

            g.setColour(slider.findColour(juce::Slider::rotarySliderFillColourId));
            g.strokePath(fill, stroke);
        }
    }

    // Thumb.
    const float thumbWidth = lineWidth * 2.0f;
    const float thumbAngle = valueAngle - juce::MathConstants<float>::halfPi;

    const juce::Point<float> thumbPoint(
        centreX + arcRadius * std::cos(thumbAngle),
        centreY + arcRadius * std::sin(thumbAngle));

    g.setColour(slider.findColour(juce::Slider::thumbColourId));
    g.fillEllipse(juce::Rectangle<float>(thumbWidth, thumbWidth)
                      .withCentre(thumbPoint));
}

//==============================================================================

OortAudioProcessorEditor::OortAudioProcessorEditor(OortAudioProcessor& p)
    : AudioProcessorEditor(&p),
      audioProcessor(p)
{
    setLookAndFeel(&lookAndFeel);

    const auto bold = lookAndFeel.boldTypeface;
    const auto regular = lookAndFeel.regularTypeface;

    // Knobs.
    for (const auto& spec : knobSpecs)
    {
        auto knob = std::make_unique<Knob>();

        styleSlider(knob->slider, accent, spec.bipolar);
        knob->slider.setTextBoxStyle(
            juce::Slider::TextBoxBelow, false, 90, 20);

        styleLabel(knob->label, spec.label, bold, 14.0f,
                   juce::Justification::centred);

        addAndMakeVisible(knob->slider);
        addAndMakeVisible(knob->label);

        knob->attachment = std::make_unique<SliderAttachment>(
            audioProcessor.apvts, spec.id, knob->slider);

        if (spec.cvId != nullptr)
        {
            // Small attenuverter. The value shows while you drag it.
            styleSlider(knob->cvSlider, cvAccent, spec.cvBipolar);
            knob->cvSlider.setTextBoxStyle(
                juce::Slider::NoTextBox, false, 0, 0);
            knob->cvSlider.setPopupDisplayEnabled(true, true, this);

            styleLabel(knob->cvLabel, spec.cvText, bold, 11.0f,
                       juce::Justification::centred);

            addAndMakeVisible(knob->cvSlider);
            addAndMakeVisible(knob->cvLabel);

            knob->cvAttachment = std::make_unique<SliderAttachment>(
                audioProcessor.apvts, spec.cvId, knob->cvSlider);
        }

        knobs.push_back(std::move(knob));
    }

    // Selector switches and VCA source.
    styleLabel(selectorALabel, "A", bold, 13.0f,
               juce::Justification::centredRight);
    styleLabel(selectorBLabel, "B", bold, 13.0f,
               juce::Justification::centredRight);
    styleLabel(vcaLabel, "VCA", bold, 13.0f,
               juce::Justification::centredRight);

    setUpButtons(selectorAButtons.data(), 3, "SEL_A", { "1", "2", "3" }, 101);
    setUpButtons(selectorBButtons.data(), 3, "SEL_B", { "1", "2", "3" }, 102);
    setUpButtons(vcaButtons.data(), 3, "VCA_SRC", { "Open", "MIDI", "Audio" }, 103);
    setUpButtons(waveButtons.data(), 5, "GEN_WAVE",
                 { "ALGO", "SIN", "SQR", "SAW", "NOISE" }, 104);

    styleLabel(waveLabel, "GEN WAVE", bold, 14.0f,
               juce::Justification::centred);
    addAndMakeVisible(waveLabel);

    // Sub oscillator and generator ADSR.
    for (auto* button : { &subButton, &envelopeButton })
    {
        button->setClickingTogglesState(true);
        button->setColour(juce::TextButton::buttonColourId, panel);
        button->setColour(juce::TextButton::buttonOnColourId, accent);
        button->setColour(juce::TextButton::textColourOffId, juce::Colours::white);
        button->setColour(juce::TextButton::textColourOnId, background);
        addAndMakeVisible(*button);
    }

    subButton.setButtonText("SUB");
    envelopeButton.setButtonText("ADSR");

    subAttachment = std::make_unique<ButtonAttachment>(
        audioProcessor.apvts, "SUB", subButton);

    envelopeAttachment = std::make_unique<ButtonAttachment>(
        audioProcessor.apvts, "ENV_ON", envelopeButton);

    const char* envelopeIds[4] = { "ENV_A", "ENV_D", "ENV_S", "ENV_R" };
    const char* envelopeNames[4] = { "A", "D", "S", "R" };

    for (size_t i = 0; i < envelopeKnobs.size(); ++i)
    {
        auto& knob = envelopeKnobs[i];

        styleSlider(knob.slider, accent, false);
        knob.slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        knob.slider.setPopupDisplayEnabled(true, true, this);

        styleLabel(knob.label, envelopeNames[i], bold, 11.0f,
                   juce::Justification::centred);

        addAndMakeVisible(knob.slider);
        addAndMakeVisible(knob.label);

        knob.attachment = std::make_unique<SliderAttachment>(
            audioProcessor.apvts, envelopeIds[i], knob.slider);
    }

    styleLabel(algorithmLabel, {}, regular, 15.0f,
               juce::Justification::centredLeft);
    algorithmLabel.setColour(juce::Label::textColourId, accent);

    addAndMakeVisible(selectorALabel);
    addAndMakeVisible(selectorBLabel);
    addAndMakeVisible(vcaLabel);
    addAndMakeVisible(algorithmLabel);

    // Refresh the algorithm name and meters 30 times per second.
    timerCallback();
    startTimerHz(30);

    // Set the size last, so resized() lays out every control.
    setSize(980, 710);
}

OortAudioProcessorEditor::~OortAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

//==============================================================================

void OortAudioProcessorEditor::setUpButtons(
    juce::TextButton* buttons,
    size_t count,
    const char* parameterId,
    const juce::StringArray& names,
    int radioGroup)
{
    for (size_t i = 0; i < count; ++i)
    {
        auto& button = buttons[i];

        button.setButtonText(names[static_cast<int>(i)]);
        button.setClickingTogglesState(true);
        button.setRadioGroupId(radioGroup);

        // Join the buttons into one strip.
        int edges = 0;

        if (i > 0)
            edges |= juce::Button::ConnectedOnLeft;

        if (i + 1 < count)
            edges |= juce::Button::ConnectedOnRight;

        button.setConnectedEdges(edges);

        button.setColour(juce::TextButton::buttonColourId, panel);
        button.setColour(juce::TextButton::buttonOnColourId, accent);
        button.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
        button.setColour(juce::TextButton::textColourOnId, background);

        const int index = static_cast<int>(i);

        button.onClick = [this, parameterId, index]
        {
            selectOption(parameterId, index);
        };

        addAndMakeVisible(button);
    }
}

void OortAudioProcessorEditor::selectOption(const char* parameterId, int index)
{
    if (auto* parameter = audioProcessor.apvts.getParameter(parameterId))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost(
            parameter->convertTo0to1(static_cast<float>(index)));
        parameter->endChangeGesture();
    }
}

// Shows whichever choice the plugin currently has, however it was set:
// by clicking here, by automation, or by a mapped key.
void OortAudioProcessorEditor::refreshButtons()
{
    const auto show = [this](juce::TextButton* buttons, size_t count,
                             const char* parameterId)
    {
        const int selected = juce::jlimit(
            0, static_cast<int>(count) - 1,
            static_cast<int>(
                audioProcessor.apvts.getRawParameterValue(parameterId)->load()));

        for (size_t i = 0; i < count; ++i)
            buttons[i].setToggleState(static_cast<int>(i) == selected,
                                      juce::dontSendNotification);
    };

    show(selectorAButtons.data(), 3, "SEL_A");
    show(selectorBButtons.data(), 3, "SEL_B");
    show(vcaButtons.data(), 3, "VCA_SRC");
    show(waveButtons.data(), 5, "GEN_WAVE");
}

//==============================================================================

void OortAudioProcessorEditor::timerCallback()
{
    refreshButtons();

    const int a = juce::jlimit(
        0, 2,
        static_cast<int>(audioProcessor.apvts.getRawParameterValue("SEL_A")->load()));

    const int b = juce::jlimit(
        0, 2,
        static_cast<int>(audioProcessor.apvts.getRawParameterValue("SEL_B")->load()));

    const int algorithm = a * 3 + b;

    const int wave = juce::jlimit(
        0, 4,
        static_cast<int>(audioProcessor.apvts.getRawParameterValue("GEN_WAVE")->load()));

    const int labelKey = algorithm * 10 + wave;

    if (labelKey != lastAlgorithm)
    {
        lastAlgorithm = labelKey;

        algorithmLabel.setText(
            "A" + juce::String(a + 1) + " B" + juce::String(b + 1)
                + "   " + algorithmNames[algorithm]
                + (algorithm <= 8 || wave != 0 ? "" : "   [generator not built yet]"),
            juce::dontSendNotification);
    }

    // Peak hold with gradual decay.
    const float inputDb = juce::Decibels::gainToDecibels(
        audioProcessor.inputLevel.load(), -60.0f);

    const float outputDb = juce::Decibels::gainToDecibels(
        audioProcessor.outputLevel.load(), -60.0f);

    inputMeterDb = juce::jmax(inputDb, inputMeterDb - 1.5f);
    outputMeterDb = juce::jmax(outputDb, outputMeterDb - 1.5f);

    repaint(meterArea);
    repaint(envelopeGraphArea);
}

//==============================================================================

void OortAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(background);

    // The lighter grey boxes behind the right-hand knobs and the envelope.
    for (const auto& area : { rightBoxArea, envelopeBoxArea })
    {
        g.setColour(box);
        g.fillRoundedRectangle(area.toFloat(), 10.0f);
        g.setColour(boxEdge);
        g.drawRoundedRectangle(area.toFloat().reduced(0.5f), 10.0f, 1.0f);
    }

    // Title: a little larger, with the letters drawn closer (tracking -75).
    g.setColour(accent);
    g.setFont(juce::FontOptions(lookAndFeel.boldTypeface)
                  .withHeight(40.0f)
                  .withKerningFactor(-0.075f));

    g.drawText("Oort", 0, 8, getWidth(), 52, juce::Justification::centred);

    // Schematic. Thin dotted: control signals. Thick: the audio path.
    g.setColour(cvAccent.withAlpha(0.8f));
    g.strokePath(controlDotted, juce::PathStrokeType(1.3f));
    g.strokePath(controlSolid, juce::PathStrokeType(1.3f));
    g.fillPath(controlArrows);

    g.setColour(accent.withAlpha(0.75f));
    g.strokePath(signalLines, juce::PathStrokeType(
        3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.fillPath(signalArrows);

    for (const auto& dot : junctionDots)
        g.fillEllipse(dot.x - 4.0f, dot.y - 4.0f, 8.0f, 8.0f);

    g.setColour(juce::Colours::white.withAlpha(0.6f));
    g.setFont(juce::FontOptions(lookAndFeel.boldTypeface).withHeight(10.0f));
    g.drawText("FILTER  >  VCA  >  PROCESSOR", railTextArea,
               juce::Justification::centred);

    g.setColour(cvAccent);
    g.setFont(juce::FontOptions(lookAndFeel.boldTypeface).withHeight(11.0f));
    g.drawText("CV", cvLabelArea, juce::Justification::centred);

    // Shape of the generator envelope.
    {
        const auto value = [this](const char* id)
        {
            return audioProcessor.apvts.getRawParameterValue(id)->load();
        };

        const bool on = value("ENV_ON") > 0.5f;
        const auto area = envelopeGraphArea.toFloat().reduced(10.0f, 9.0f);

        const float attack = 8.0f + 24.0f * value("ENV_A");
        const float decay = 8.0f + 24.0f * value("ENV_D");
        const float hold = 14.0f;
        const float release = 8.0f + 24.0f * value("ENV_R");
        const float scale = area.getWidth() / (attack + decay + hold + release);

        const float bottom = area.getBottom();
        const float sustainY = bottom - value("ENV_S") * area.getHeight();

        juce::Path curve;
        float x = area.getX();

        curve.startNewSubPath(x, bottom);
        x += attack * scale;   curve.lineTo(x, area.getY());
        x += decay * scale;    curve.lineTo(x, sustainY);
        x += hold * scale;     curve.lineTo(x, sustainY);
        x += release * scale;  curve.lineTo(x, bottom);

        // A recessed display behind the curve.
        g.setColour(background);
        g.fillRoundedRectangle(envelopeGraphArea.toFloat(), 6.0f);

        juce::Path filled(curve);
        filled.closeSubPath();

        g.setColour(accent.withAlpha(on ? 0.10f : 0.04f));
        g.fillPath(filled);

        g.setColour(on ? accent : accent.withAlpha(0.35f));
        g.strokePath(curve, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved,
                                                 juce::PathStrokeType::rounded));
    }

    // Input and output meters, either side of the audio path.
    const auto area = meterArea.toFloat();
    const float barHeight = 14.0f;

    auto inputRow = area.withHeight(barHeight);
    auto outputRow = area.withHeight(barHeight).translated(0.0f, 28.0f);

    g.setColour(juce::Colours::white);
    g.setFont(juce::FontOptions(lookAndFeel.boldTypeface).withHeight(11.0f));

    g.drawText("IN", inputRow.removeFromLeft(34.0f),
               juce::Justification::centredLeft);

    g.drawText("OUT", outputRow.removeFromLeft(34.0f),
               juce::Justification::centredLeft);

    drawMeter(g, inputMeterDb, inputRow);
    drawMeter(g, outputMeterDb, outputRow);
}

//==============================================================================

void OortAudioProcessorEditor::resized()
{
    // Selector row, with room above and below.
    constexpr int selectorY = 72;
    constexpr int headerCentreY = selectorY + 12;

    selectorALabel.setBounds(gridLeft, selectorY, 22, 24);

    for (size_t i = 0; i < 3; ++i)
        selectorAButtons[i].setBounds(gridLeft + 28 + static_cast<int>(i) * 34,
                                      selectorY, 34, 24);

    selectorBLabel.setBounds(gridLeft + 150, selectorY, 22, 24);

    for (size_t i = 0; i < 3; ++i)
        selectorBButtons[i].setBounds(gridLeft + 178 + static_cast<int>(i) * 34,
                                      selectorY, 34, 24);

    vcaLabel.setBounds(gridLeft + 305, selectorY, 40, 24);

    constexpr int vcaButtonsX = gridLeft + 352;

    for (size_t i = 0; i < 3; ++i)
        vcaButtons[i].setBounds(vcaButtonsX + static_cast<int>(i) * 62,
                                selectorY, 62, 24);

    algorithmLabel.setBounds(gridLeft, 106, cellWidth * 5, 24);

    // Knob grid. The right block starts beyond the dotted lane.
    rightBoxArea = juce::Rectangle<int>(
        dottedLaneX + (windowWidth - dottedLaneX - rightBoxWidth) / 2,
        (windowHeight - rightBoxHeight) / 2,
        rightBoxWidth, rightBoxHeight);

    const int rightBlockLeft = rightBoxArea.getX() + rightBoxPad;

    int rowTops[numRows] = {};
    int y = gridTop;

    for (int row = 0; row < numRows; ++row)
    {
        rowTops[row] = y;
        y += rowHeights[row];
    }

    for (size_t i = 0; i < knobs.size(); ++i)
    {
        const auto& spec = knobSpecs[i];
        auto& knob = *knobs[i];

        int x = 0;
        int rowTop = 0;

        if (spec.row >= rightBlockRow)
        {
            x = rightBlockLeft + spec.column * cellWidth;
            rowTop = rightBoxArea.getY() + 8 + (spec.row - rightBlockRow) * rightRowHeight + labelGap;
        }
        else
        {
            if (spec.row == 2)
                x = gridLeft + (spec.column == 0 ? 0 : 4) * cellWidth;
            else
                x = gridLeft + spec.column * cellWidth;

            rowTop = rowTops[spec.row] + labelGap;
        }

        knob.label.setBounds(x, rowTop, cellWidth, labelHeight);
        knob.slider.setBounds(x, rowTop + labelHeight,
                              cellWidth, mainKnobHeight);

        if (spec.cvId != nullptr)
        {
            const int cvTop = rowTop + labelHeight + mainKnobHeight + cvGap;

            knob.cvSlider.setBounds(x + (cellWidth - cvKnobSize) / 2, cvTop,
                                    cvKnobSize, cvKnobSize);

            knob.cvLabel.setBounds(x, cvTop + cvKnobSize, cellWidth, 14);
        }
    }

    // The middle block, between GEN and SPEED: the wave strip, then the sub
    // switch with the envelope shape and its switch, then the four knobs.
    const int waveTop = rowTops[1] + labelGap;
    const int blockX = gridLeft + 132;
    const int blockWidth = waveButtonWidth * 5;

    waveLabel.setBounds(blockX, waveTop, blockWidth, labelHeight);

    for (size_t i = 0; i < waveButtons.size(); ++i)
        waveButtons[i].setBounds(blockX + static_cast<int>(i) * waveButtonWidth,
                                 waveTop + labelHeight + 4, waveButtonWidth, 28);

    // Envelope box: SUB and ADSR switches, a large envelope picture, then the
    // four knobs underneath it.
    const int boxTop = waveTop + labelHeight + 4 + 28 + 6;
    envelopeBoxArea = juce::Rectangle<int>(blockX - 8, boxTop, blockWidth + 16, 152);

    const int inner = blockX + 4;
    const int innerWidth = blockWidth - 8;

    subButton.setBounds(inner, boxTop + 8, 62, 24);
    envelopeButton.setBounds(inner + innerWidth - 62, boxTop + 8, 62, 24);
    envelopeGraphArea = juce::Rectangle<int>(inner, boxTop + 38, innerWidth, 50);

    const int knobRow = boxTop + 94;
    const int knobSize = 40;
    const int knobStep = innerWidth / 4;

    for (size_t i = 0; i < envelopeKnobs.size(); ++i)
    {
        const int knobX = inner + static_cast<int>(i) * knobStep + (knobStep - knobSize) / 2;

        envelopeKnobs[i].slider.setBounds(knobX, knobRow, knobSize, knobSize);
        envelopeKnobs[i].label.setBounds(knobX - 3, knobRow + knobSize, knobSize + 6, 14);
    }

    //==========================================================================
    // Schematic lines.
    signalLines.clear();
    signalArrows.clear();
    controlSolid.clear();
    controlArrows.clear();
    controlDotted.clear();
    junctionDots.clear();

    using Point = juce::Point<float>;

    // Where the middle of a knob dial sits in a row, and the dial's reach.
    const auto dialCentreY = [&](int row)
    {
        return static_cast<float>(rowTops[row] + labelGap + labelHeight + 42);
    };

    const auto columnCentreX = [&](int column)
    {
        return static_cast<float>(gridLeft + column * cellWidth + cellWidth / 2);
    };

    constexpr float dialReach = 38.0f;

    const auto addArrow = [](juce::Path& path, Point tip, float direction)
    {
        path.addTriangle(tip.x, tip.y,
                         tip.x - direction * 8.0f, tip.y - 4.5f,
                         tip.x - direction * 8.0f, tip.y + 4.5f);
    };

    // Control bus. It runs along the small attenuverter knobs and has two
    // sources: the VCA control signal from the header, and the drift.
    const float busY = static_cast<float>(
        rowTops[0] + labelGap + labelHeight + mainKnobHeight + 7);

    const float laneX = static_cast<float>(dottedLaneX);

    // Dotted lines are built from short segments, one corner at a time.
    const auto addDotted = [this](std::initializer_list<Point> corners)
    {
        const Point* previous = nullptr;

        for (const auto& corner : corners)
        {
            if (previous != nullptr)
            {
                const float length = previous->getDistanceFrom(corner);
                const Point step = (corner - *previous) / length;

                for (float distance = 0.0f; distance < length; distance += 6.0f)
                {
                    const float end = std::min(distance + 2.0f, length);

                    controlDotted.startNewSubPath(*previous + step * distance);
                    controlDotted.lineTo(*previous + step * end);
                }
            }

            previous = &corner;
        }
    };

    const float vcaFeedStart = static_cast<float>(vcaButtonsX + 3 * 62 + 8);
    const float headerY = static_cast<float>(headerCentreY);
    const float driftY = dialCentreY(1);

    addDotted({ Point { columnCentreX(0), busY }, Point { laneX, busY } });

    addDotted({ Point { vcaFeedStart, headerY },
                Point { laneX, headerY },
                Point { laneX, busY } });

    addDotted({ Point { columnCentreX(4) + dialReach, driftY },
                Point { laneX, driftY },
                Point { laneX, busY } });

    junctionDots.push_back({ laneX, busY });

    // "CV" is written once, where the bus leaves its two sources.
    cvLabelArea = juce::Rectangle<float>(30.0f, 14.0f).withPosition(laneX - 52.0f, busY - 18.0f);

    // A short drop from the bus to each small knob.
    for (int column = 0; column < 5; ++column)
    {
        controlSolid.startNewSubPath(columnCentreX(column), busY);
        controlSolid.lineTo(columnCentreX(column), busY + 8.0f);
    }

    // SPEED feeds DRIFT.
    controlSolid.startNewSubPath(columnCentreX(3) + dialReach, driftY);
    controlSolid.lineTo(columnCentreX(4) - dialReach - 6.0f, driftY);
    addArrow(controlArrows, { columnCentreX(4) - dialReach, driftY }, 1.0f);

    // Audio path. INPUT runs right, between the two meters, into OUTPUT.
    // GEN joins it just after INPUT.
    const float railY = dialCentreY(2);
    const float railStart = columnCentreX(0) + dialReach;
    const float railEnd = columnCentreX(4) - dialReach;

    const float joinX = columnCentreX(0) + 55.0f;
    const float genY = dialCentreY(1);

    signalLines.startNewSubPath(columnCentreX(0) + dialReach, genY);
    signalLines.lineTo(joinX, genY);
    signalLines.lineTo(joinX, railY);

    junctionDots.push_back({ joinX, railY });

    // The rail is broken in the middle to carry its caption.
    const juce::Font railFont(
        juce::FontOptions(lookAndFeel.boldTypeface).withHeight(10.0f));

    juce::GlyphArrangement glyphs;
    glyphs.addLineOfText(railFont, "FILTER  >  VCA  >  PROCESSOR", 0.0f, 0.0f);

    const float textWidth = glyphs.getBoundingBox(0, -1, true).getWidth();
    const float railCentreX = (railStart + railEnd) * 0.5f;

    railTextArea = juce::Rectangle<float>(textWidth + 4.0f, 14.0f)
                       .withCentre({ railCentreX, railY });

    signalLines.startNewSubPath(railStart, railY);
    signalLines.lineTo(railTextArea.getX() - 8.0f, railY);

    signalLines.startNewSubPath(railTextArea.getRight() + 8.0f, railY);
    signalLines.lineTo(railEnd - 6.0f, railY);

    addArrow(signalArrows, { railEnd, railY }, 1.0f);

    // Meters sit above and below the rail.
    meterArea = juce::Rectangle<int>(
        gridLeft + cellWidth + 20,
        static_cast<int>(railY) - 21,
        cellWidth * 3 - 40,
        42);
}

//==============================================================================

// A green border around the whole window, with a soft inner glow.
void OortAudioProcessorEditor::paintOverChildren(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();

    constexpr int glowSteps = 22;

    for (int i = 0; i < glowSteps; ++i)
    {
        const float fade = 1.0f - static_cast<float>(i) / static_cast<float>(glowSteps);

        g.setColour(accent.withAlpha(0.13f * fade * fade));
        g.drawRect(bounds.reduced(2.0f + static_cast<float>(i)), 1.0f);
    }

    g.setColour(accent);
    g.drawRect(bounds.reduced(1.0f), 2.0f);
}
