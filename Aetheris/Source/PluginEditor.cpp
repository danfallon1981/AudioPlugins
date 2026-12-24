#include "PluginEditor.h"
#include <BinaryData.h>

namespace
{
    // Same window width and bottom panel as Fluxion. Rows: two of primaries, one of textures.
    constexpr int windowWidth = 680, windowHeight = 644, labelHeight = 18, dialOffset = 42, knobHeight = 105;
    constexpr int boxX = 43, boxY = 480, boxWidth = windowWidth - 2 * boxX, boxHeight = 140;

    struct Spec { const char* id; const char* label; int x, y; bool bipolar, built; };

    // id, label, dial centre, bipolar, built
    const Spec specs[] = {
        { "GLOW", "GLOW", 175, 122, true, true }, { "FLOW", "FLOW", 340, 122, true, true },
        { "EDGE", "EDGE", 505, 122, true, true },
        { "BODY", "BODY", 175, 257, true, true }, { "DISTANCE", "DISTANCE", 340, 392, true, true },
        { "TIDE", "TIDE", 505, 257, true, true },
        { "LUMINANCE", "LUMINANCE", 175, 392, false, true }, 
        { "FRAGMENTS", "FRAGMENTS", 505, 392, false, true },
        { "INPUT", "INPUT", 110, boxY + 68, false, true }, { "MIX", "MIX", 445, boxY + 68, false, true },
        { "OUTPUT", "OUTPUT", 570, boxY + 68, false, true }
    };

    const juce::Colour background(0xff16181d), accent(0xff9d7ce8), panel(0xff22252c), outline(0xff3a3e48),
                       meterOff(0xff252830), box(0xff1d2027), boxEdge(0xff2a2e37), valueText(0xff868b96);

    constexpr int meterSegments = 28;
    constexpr float meterMinimumDb = -36.0f, meterMaximumDb = 6.0f, meterRangeDb = meterMaximumDb - meterMinimumDb;

    juce::Colour getMeterColour(float db)
    {
        if (db < -12.0f) return accent;                        // Nebula Violet
        if (db < -3.0f)  return juce::Colour(0xffd9771f);      // burnt orange
        return juce::Colour(0xffc62828);                       // red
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

AetherisLookAndFeel::AetherisLookAndFeel()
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

juce::Label* AetherisLookAndFeel::createSliderTextBox(juce::Slider& slider)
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

void AetherisLookAndFeel::drawRotarySlider(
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


AetherisAudioProcessorEditor::AetherisAudioProcessorEditor(AetherisAudioProcessor& p)
    : AudioProcessorEditor(&p), audioProcessor(p)
{
    setLookAndFeel(&lookAndFeel);

    for (const auto& spec : specs)
    {
        auto k = std::make_unique<Knob>();
        styleSlider(k->slider, spec.bipolar);
        styleLabel(k->label, spec.label, lookAndFeel.boldTypeface, 14.0f, juce::Justification::centred);
        k->slider.setTextBoxStyle(spec.built ? juce::Slider::TextBoxBelow : juce::Slider::NoTextBox, false, 90, 20);
        addAndMakeVisible(k->slider);
        addAndMakeVisible(k->label);

        if (spec.built)
            k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
                audioProcessor.apvts, spec.id, k->slider);
        else
        {
            // Not built yet: a dimmed place holder.
            k->slider.setRange(0.0, 1.0);
            k->slider.setValue(spec.bipolar ? 0.5 : 0.0);
            k->slider.setEnabled(false);
            k->slider.setAlpha(0.3f);
            k->label.setAlpha(0.35f);
        }

        knobs.push_back(std::move(k));
    }

    phaseDial = std::make_unique<PhaseDial>(*audioProcessor.apvts.getParameter("PHASE"), accent);
    addAndMakeVisible(*phaseDial);

    startTimerHz(30);
    setSize(windowWidth, windowHeight);
}

AetherisAudioProcessorEditor::~AetherisAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

void AetherisAudioProcessorEditor::timerCallback()
{
    const auto follow = [](float& shown, float level)
    {
        shown = std::max(juce::Decibels::gainToDecibels(level, -60.0f), shown - 1.2f);
    };
    follow(inputMeterDb, audioProcessor.inputLevel.load());
    follow(outputMeterDb, audioProcessor.outputLevel.load());
    repaint(180, boxY + 40, 200, 50);
}

void AetherisAudioProcessorEditor::resized()
{
    phaseDial->setBounds(275, 192, 130, 130);
    for (size_t i = 0; i < std::size(specs); ++i)
    {
        const int top = specs[i].y - dialOffset, x = specs[i].x - 55;
        knobs[i]->label.setBounds(x, top - labelHeight, 110, labelHeight);
        knobs[i]->slider.setBounds(x, top, 110, specs[i].built ? knobHeight : knobHeight - 20);
    }
}

void AetherisAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(background);

    const juce::Rectangle<float> bottom((float) boxX, (float) boxY, (float) boxWidth, (float) boxHeight);
    g.setColour(box);
    g.fillRoundedRectangle(bottom, 10.0f);
    g.setColour(boxEdge);
    g.drawRoundedRectangle(bottom.reduced(0.5f), 10.0f, 1.0f);

    g.setColour(accent);
    g.setFont(juce::FontOptions(lookAndFeel.boldTypeface).withHeight(40.0f).withKerningFactor(-0.075f));
    g.drawText("Aetheris", 0, 8, windowWidth, 52, juce::Justification::centred);

    juce::Rectangle<float> inRow(180.0f, boxY + 47.0f, 195.0f, 14.0f);
    auto outRow = inRow.translated(0.0f, 28.0f);
    g.setColour(juce::Colours::white);
    g.setFont(juce::FontOptions(lookAndFeel.boldTypeface).withHeight(11.0f));
    g.drawText("IN", inRow.removeFromLeft(34.0f), juce::Justification::centredLeft);
    g.drawText("OUT", outRow.removeFromLeft(34.0f), juce::Justification::centredLeft);
    drawMeter(g, inputMeterDb, inRow);
    drawMeter(g, outputMeterDb, outRow);
}

// A violet border around the whole window, with a soft inner glow.
void AetherisAudioProcessorEditor::paintOverChildren(juce::Graphics& g)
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
