#include "PluginEditor.h"
#include <BinaryData.h>

//==============================================================================

namespace
{
    struct KnobSpec
    {
        const char* id;
        const char* label;
        int row;            // 0 and 1: the six character controls. 2: the bottom row.
        int column;         // 0 to 2 for the character controls, 0 to 2 for INPUT, MIX, OUTPUT
        bool bipolar;       // true when 12 o'clock is the neutral position
    };

    // Top row: Wander, Age, Dust. Second row: Tremor, Echo, Pace.
    // The order and spacing come from the concepts document. Bottom row:
    // INPUT, the meters, MIX and OUTPUT.
    const KnobSpec knobSpecs[] = {
        { "WANDER", "WANDER", 0, 0, true },
        { "AGE",    "AGE",    0, 1, true },
        { "DUST",   "DUST",   0, 2, true },
        { "TREMOR", "TREMOR", 1, 0, true },
        { "ECHO",   "ECHO",   1, 1, true },
        { "PACE",   "PACE",   1, 2, true },

        { "INPUT",  "INPUT",  2, 0, false },
        { "MIX",    "MIX",    2, 1, false },
        { "OUTPUT", "OUTPUT", 2, 2, false }
    };

    constexpr int windowWidth = 680;
    constexpr int windowHeight = 600;

    constexpr int labelGap = 12;       // empty space above each label
    constexpr int labelHeight = 18;
    constexpr int knobHeight = 105;    // the dial and the number under it
    constexpr int cellWidth = 190;
    constexpr int gridLeft = 55;
    constexpr int gridTop = 86;
    constexpr int rowPitch = 165;

    // Bottom row, inside its own box.
    constexpr int bottomBoxX = 43;
    constexpr int bottomBoxY = 425;
    constexpr int bottomBoxWidth = windowWidth - 2 * bottomBoxX;
    constexpr int bottomBoxHeight = 140;
    constexpr int bottomKnobWidth = 110;
    constexpr int bottomKnobX[3] = { 55, 390, 515 };
    constexpr int meterX = 180;
    constexpr int meterWidth = 195;

    constexpr float dialReach = 38.0f;   // how far a dial and its tick reach from its centre
    constexpr float linkGap = 8.0f;      // space between a dial and the end of a hairline

    // Palette. The same as Oort, with Vintage Ochre as the highlight.
    const juce::Colour background(0xff16181d);
    const juce::Colour accent(0xffd99b26);
    const juce::Colour panel(0xff22252c);
    const juce::Colour outline(0xff3a3e48);
    const juce::Colour meterOff(0xff252830);
    const juce::Colour box(0xff1d2027);          // the lighter grey group box
    const juce::Colour boxEdge(0xff2a2e37);
    const juce::Colour valueText(0xff868b96);    // the numbers under each knob

    constexpr int meterSegments = 28;
    constexpr float meterMinimumDb = -36.0f;
    constexpr float meterMaximumDb = 6.0f;
    constexpr float meterRangeDb = meterMaximumDb - meterMinimumDb;

    juce::Colour getMeterColour(float db)
    {
        if (db < -12.0f)
            return accent;                   // Ochre

        if (db < -3.0f)
            return juce::Colour(0xffe8803a); // Burnt orange

        return juce::Colour(0xffe04b43);     // Red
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

    void styleSlider(juce::Slider& slider, bool bipolar)
    {
        slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        slider.getProperties().set("bipolar", bipolar);

        slider.setColour(juce::Slider::rotarySliderFillColourId, accent);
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

DriftloomLookAndFeel::DriftloomLookAndFeel()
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

    // The value bubble shown while dragging.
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

juce::Label* DriftloomLookAndFeel::createSliderTextBox(juce::Slider& slider)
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

void DriftloomLookAndFeel::drawRotarySlider(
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

DriftloomAudioProcessorEditor::DriftloomAudioProcessorEditor(DriftloomAudioProcessor& p)
    : AudioProcessorEditor(&p),
      audioProcessor(p)
{
    setLookAndFeel(&lookAndFeel);

    const auto bold = lookAndFeel.boldTypeface;

    for (const auto& spec : knobSpecs)
    {
        auto knob = std::make_unique<Knob>();

        styleSlider(knob->slider, spec.bipolar);
        knob->slider.setTextBoxStyle(
            juce::Slider::TextBoxBelow, false, 90, 20);

        styleLabel(knob->label, spec.label, bold, 14.0f,
                   juce::Justification::centred);

        addAndMakeVisible(knob->slider);
        addAndMakeVisible(knob->label);

        knob->attachment = std::make_unique<SliderAttachment>(
            audioProcessor.apvts, spec.id, knob->slider);

        knobs.push_back(std::move(knob));
    }

    // Refresh the meters 30 times per second.
    timerCallback();
    startTimerHz(30);

    // Set the size last, so resized() lays out every control.
    setSize(windowWidth, windowHeight);
}

DriftloomAudioProcessorEditor::~DriftloomAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

//==============================================================================

void DriftloomAudioProcessorEditor::timerCallback()
{
    // Peak hold with gradual decay.
    const float inputDb = juce::Decibels::gainToDecibels(
        audioProcessor.inputLevel.load(), -60.0f);

    const float outputDb = juce::Decibels::gainToDecibels(
        audioProcessor.outputLevel.load(), -60.0f);

    inputMeterDb = juce::jmax(inputDb, inputMeterDb - 1.5f);
    outputMeterDb = juce::jmax(outputDb, outputMeterDb - 1.5f);

    repaint(meterArea);
}

//==============================================================================

void DriftloomAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(background);

    // The lighter grey box behind the bottom row.
    g.setColour(box);
    g.fillRoundedRectangle(bottomBoxArea.toFloat(), 10.0f);
    g.setColour(boxEdge);
    g.drawRoundedRectangle(bottomBoxArea.toFloat().reduced(0.5f), 10.0f, 1.0f);

    // Title: a little larger, with the letters drawn closer (tracking -75).
    g.setColour(accent);
    g.setFont(juce::FontOptions(lookAndFeel.boldTypeface)
                  .withHeight(40.0f)
                  .withKerningFactor(-0.075f));

    g.drawText("Driftloom", 0, 8, getWidth(), 52, juce::Justification::centred);

    // Hairlines between neighbouring knobs. Faint on purpose.
    g.setColour(accent.withAlpha(0.22f));
    g.strokePath(linkLines, juce::PathStrokeType(1.0f));

    for (const auto& dot : linkDots)
        g.fillEllipse(dot.x - 2.0f, dot.y - 2.0f, 4.0f, 4.0f);

    // Input and output meters.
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

void DriftloomAudioProcessorEditor::resized()
{
    for (size_t i = 0; i < std::size(knobSpecs); ++i)
    {
        const auto& spec = knobSpecs[i];
        auto& knob = *knobs[i];

        int x, rowTop, width;

        if (spec.row == 2)
        {
            x = bottomKnobX[spec.column];
            width = bottomKnobWidth;
            rowTop = bottomBoxY + 8;
        }
        else
        {
            x = gridLeft + spec.column * cellWidth;
            width = cellWidth;
            rowTop = gridTop + spec.row * rowPitch + labelGap;
        }

        knob.label.setBounds(x, rowTop, width, labelHeight);
        knob.slider.setBounds(x, rowTop + labelHeight, width, knobHeight);
    }

    bottomBoxArea = juce::Rectangle<int>(bottomBoxX, bottomBoxY,
                                         bottomBoxWidth, bottomBoxHeight);

    // The dial sits in the top part of each knob, above its number.
    const int bottomDialY = bottomBoxY + 8 + labelHeight + 42;

    meterArea = juce::Rectangle<int>(meterX, bottomDialY - 21, meterWidth, 42);

    //==========================================================================
    // Hairlines. The six links run along the outer edge of the grid:
    //   Wander - Age - Dust, Dust - Pace, Pace - Echo - Tremor, Tremor - Wander.
    linkLines.clear();
    linkDots.clear();

    using Point = juce::Point<float>;

    const auto dialCentreY = [](int row)
    {
        return static_cast<float>(gridTop + row * rowPitch + labelGap + labelHeight + 42);
    };

    const auto columnCentreX = [](int column)
    {
        return static_cast<float>(gridLeft + column * cellWidth + cellWidth / 2);
    };

    const auto addLink = [this](Point from, Point to)
    {
        linkLines.startNewSubPath(from);
        linkLines.lineTo(to);
        linkDots.push_back(from);
        linkDots.push_back(to);
    };

    for (int row = 0; row < 2; ++row)
        for (int column = 0; column < 2; ++column)
            addLink({ columnCentreX(column) + dialReach + linkGap, dialCentreY(row) },
                    { columnCentreX(column + 1) - dialReach - linkGap, dialCentreY(row) });

    // Down the left side and the right side, between the number under a knob and
    // the label of the knob below it.
    const float valueBottom = static_cast<float>(gridTop + labelGap + labelHeight + knobHeight);
    const float nextLabelTop = static_cast<float>(gridTop + rowPitch + labelGap);

    for (int column : { 0, 2 })
        addLink({ columnCentreX(column), valueBottom + 4.0f },
                { columnCentreX(column), nextLabelTop - 4.0f });
}

//==============================================================================

// An ochre border around the whole window, with a soft inner glow.
void DriftloomAudioProcessorEditor::paintOverChildren(juce::Graphics& g)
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
