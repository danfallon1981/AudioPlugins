#include "PluginEditor.h"
#include <BinaryData.h>

//==============================================================================

namespace
{
    struct KnobSpec
    {
        const char* id;
        const char* label;
        int centreX;        // the dial's centre, for the four triangle controls
        int centreY;
        bool bipolar;       // true when 12 o'clock is the neutral position
        bool inBox;         // true for INPUT, MIX and OUTPUT in the bottom box
        int boxX;           // left edge of the knob in the bottom box
    };

    constexpr int windowWidth = 680;
    constexpr int windowHeight = 600;

    constexpr int labelHeight = 18;
    constexpr int dialOffset = 42;     // dial centre below the top of the slider
    constexpr int knobHeight = 105;    // the dial and the number under it
    constexpr int cellWidth = 190;

    // The triangle: Heat at the top, Mass bottom left, Pressure bottom right,
    // Vent in the middle. Dial centres.
    constexpr int heatX = 340, heatY = 122;
    constexpr int massX = 150, massY = 355;
    constexpr int pressureX = 530, pressureY = 355;
    constexpr int ventX = 340, ventY = 270;

    const KnobSpec knobSpecs[] = {
        { "HEAT",     "HEAT",     heatX,     heatY,     true,  false, 0 },
        { "MASS",     "MASS",     massX,     massY,     true,  false, 0 },
        { "PRESSURE", "PRESSURE", pressureX, pressureY, true,  false, 0 },
        { "VENT",     "VENT",     ventX,     ventY,     true,  false, 0 },

        { "INPUT",    "INPUT",    0, 0, false, true, 55 },
        { "MIX",      "MIX",      0, 0, false, true, 390 },
        { "OUTPUT",   "OUTPUT",   0, 0, false, true, 515 }
    };

    // Bottom row, inside its own box, laid out as in Driftloom.
    constexpr int bottomBoxX = 43;
    constexpr int bottomBoxY = 436;
    constexpr int bottomBoxWidth = windowWidth - 2 * bottomBoxX;
    constexpr int bottomBoxHeight = 140;
    constexpr int bottomKnobWidth = 110;
    constexpr int meterX = 180;
    constexpr int meterWidth = 195;

    constexpr float dialReach = 38.0f;   // how far a dial and its tick reach from its centre
    constexpr float linkGap = 8.0f;      // space between a dial and the end of a hairline

    // Palette. The same neutral base as Oort and Driftloom, with Molten Ember as the highlight.
    const juce::Colour background(0xff16181d);
    const juce::Colour accent(0xffe85d24);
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
            return juce::Colour(0xffd99b26); // Driftloom orange (Vintage Ochre)

        if (db < -3.0f)
            return accent;                   // Molten Ember

        return juce::Colour(0xffc62828);     // Dark red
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

CalderaLookAndFeel::CalderaLookAndFeel()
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

juce::Label* CalderaLookAndFeel::createSliderTextBox(juce::Slider& slider)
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

void CalderaLookAndFeel::drawRotarySlider(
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

CalderaAudioProcessorEditor::CalderaAudioProcessorEditor(CalderaAudioProcessor& p)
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

CalderaAudioProcessorEditor::~CalderaAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

//==============================================================================

void CalderaAudioProcessorEditor::timerCallback()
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

void CalderaAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(background);

    // The lighter grey box behind the bottom row.
    g.setColour(box);
    g.fillRoundedRectangle(bottomBoxArea.toFloat(), 10.0f);
    g.setColour(boxEdge);
    g.drawRoundedRectangle(bottomBoxArea.toFloat().reduced(0.5f), 10.0f, 1.0f);

    // Title: same size and tracking as Driftloom and Oort.
    g.setColour(accent);
    g.setFont(juce::FontOptions(lookAndFeel.boldTypeface)
                  .withHeight(40.0f)
                  .withKerningFactor(-0.075f));

    g.drawText("Caldera", 0, 8, getWidth(), 52, juce::Justification::centred);

    // Hairlines along the triangle and from each corner to Vent. Faint on purpose.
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

void CalderaAudioProcessorEditor::resized()
{
    for (size_t i = 0; i < std::size(knobSpecs); ++i)
    {
        const auto& spec = knobSpecs[i];
        auto& knob = *knobs[i];

        int x, sliderTop, width;

        if (spec.inBox)
        {
            x = spec.boxX;
            width = bottomKnobWidth;
            sliderTop = bottomBoxY + 8 + labelHeight;
        }
        else
        {
            x = spec.centreX - cellWidth / 2;
            width = cellWidth;
            sliderTop = spec.centreY - dialOffset;
        }

        knob.label.setBounds(x, sliderTop - labelHeight, width, labelHeight);
        knob.slider.setBounds(x, sliderTop, width, knobHeight);
    }

    bottomBoxArea = juce::Rectangle<int>(bottomBoxX, bottomBoxY,
                                         bottomBoxWidth, bottomBoxHeight);

    // The dial sits in the top part of each knob, above its number.
    const int bottomDialY = bottomBoxY + 8 + labelHeight + dialOffset;

    meterArea = juce::Rectangle<int>(meterX, bottomDialY - 21, meterWidth, 42);

    //==========================================================================
    // Hairlines: the three triangle edges, and one from each corner to Vent.
    // Each runs along the line between two dials and stops short of both.
    linkLines.clear();
    linkDots.clear();

    using Point = juce::Point<float>;

    const Point heat(heatX, heatY), mass(massX, massY),
                pressure(pressureX, pressureY), vent(ventX, ventY);

    const auto addLink = [this](Point from, Point to)
    {
        const Point direction = (to - from) / from.getDistanceFrom(to);
        const float inset = dialReach + linkGap;
        const Point start = from + direction * inset;
        const Point end = to - direction * inset;

        linkLines.startNewSubPath(start);
        linkLines.lineTo(end);
        linkDots.push_back(start);
        linkDots.push_back(end);
    };

    addLink(heat, mass);
    addLink(heat, pressure);
    addLink(mass, pressure);
    // Heat sits directly above Vent, so this one runs in the gap between Heat's
    // number and Vent's label instead of through them.
    {
        const Point start(heatX, static_cast<float>(heatY - dialOffset + knobHeight) + 4.0f);
        const Point end(ventX, static_cast<float>(ventY - dialOffset - labelHeight) - 4.0f);

        linkLines.startNewSubPath(start);
        linkLines.lineTo(end);
        linkDots.push_back(start);
        linkDots.push_back(end);
    }

    addLink(mass, vent);
    addLink(pressure, vent);
}

//==============================================================================

// An ember border around the whole window, with a soft inner glow.
void CalderaAudioProcessorEditor::paintOverChildren(juce::Graphics& g)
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
