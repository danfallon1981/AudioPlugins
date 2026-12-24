#include "PluginEditor.h"
#include <BinaryData.h>

//==============================================================================

namespace
{
    struct KnobSpec
    {
        const char* id;
        const char* label;
        int centreX;        // the dial's centre, for the two main controls
        int centreY;
        bool bipolar;       // true when 12 o'clock is the neutral position
        bool inBox;         // true for INPUT, MIX and OUTPUT in the bottom box
        int boxX;           // left edge of the knob in the bottom box
    };

    // Stage 1 test layout. The final layout of the nine main controls is drawn and approved in a later stage.
    constexpr int windowWidth = 900;
    constexpr int gridAreaWidth = 680;       // the 3 by 3 grid and the bottom row sit in the left part
    constexpr int windowHeight = 644;

    constexpr int labelHeight = 18;
    constexpr int dialOffset = 42;     // dial centre below the top of the slider
    constexpr int knobHeight = 105;    // the dial and the number under it
    constexpr int cellWidth = 100;

    // Nine main controls in a 3 by 3 grid, a row for each group:
    //   time:    GRID, ORBIT, COMPLEXITY
    //   level:   PRESENCE, ENERGY, GATE
    //   texture: CHARACTER, DIFFUSE, WANDER
    constexpr int columnX[3] = { 175, 340, 505 };
    constexpr int rowY[3] = { 122, 257, 392 };

    constexpr int gridX = columnX[0], gridY = rowY[0];

    const KnobSpec knobSpecs[] = {
        { "GRID",       "GRID",       columnX[0], rowY[0], true, false, 0 },
        { "ORBIT",      "ORBIT",      columnX[1], rowY[0], true, false, 0 },
        { "COMPLEXITY", "COMPLEXITY", columnX[2], rowY[0], true, false, 0 },

        { "PRESENCE",   "PRESENCE",   columnX[0], rowY[1], true, false, 0 },
        { "ENERGY",     "ENERGY",     columnX[1], rowY[1], true, false, 0 },
        { "GATE",       "GATE",       columnX[2], rowY[1], true, false, 0 },

        { "CHARACTER",  "CHARACTER",  columnX[0], rowY[2], true, false, 0 },
        { "DIFFUSE",    "DIFFUSE",    columnX[1], rowY[2], true, false, 0 },
        { "WANDER",     "WANDER",     columnX[2], rowY[2], true, false, 0 },

        { "LOOP_VOL",   "VOLUME",     735, 275, false, false, 0 },
        { "LOOP_FB",    "FEEDBACK",   815, 275, false, false, 0 },
        { "HOLD_LEN",   "LENGTH",     735, 546, false, false, 0 },
        { "HOLD_VOL",   "VOLUME",     815, 546, false, false, 0 },

        { "INPUT",    "INPUT",    0, 0, false, true, 55 },
        { "MIX",      "MIX",      0, 0, false, true, 390 },
        { "OUTPUT",   "OUTPUT",   0, 0, false, true, 515 }
    };

    // The Loop panel, on the right. Hold goes under it.
    constexpr int loopBoxX = 696, loopBoxY = 70, loopBoxWidth = 161, loopBoxHeight = 292;
    constexpr int holdBoxY = 376, holdBoxHeight = 244;
    constexpr int loopCellWidth = 80;

    constexpr int syncButtonWidth = 76;
    constexpr int syncButtonHeight = 26;

    // Bottom row, inside its own box, laid out as in Driftloom.
    constexpr int bottomBoxX = 43;
    constexpr int bottomBoxY = 480;
    constexpr int bottomBoxWidth = gridAreaWidth - 2 * bottomBoxX;
    constexpr int bottomBoxHeight = 140;
    constexpr int bottomKnobWidth = 110;
    constexpr int meterX = 180;
    constexpr int meterWidth = 195;

    constexpr float dialReach = 38.0f;   // how far a dial and its tick reach from its centre
    constexpr float linkGap = 8.0f;      // space between a dial and the end of a hairline

    // Palette. The same neutral base as Oort and Driftloom, with Electric Cyan as the highlight.
    const juce::Colour background(0xff16181d);
    const juce::Colour accent(0xff00b4d8);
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
            return accent;                   // Electric Cyan

        if (db < -3.0f)
            return juce::Colour(0xffd99b26); // Vintage Ochre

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

FluxionLookAndFeel::FluxionLookAndFeel()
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

juce::Label* FluxionLookAndFeel::createSliderTextBox(juce::Slider& slider)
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

void FluxionLookAndFeel::drawRotarySlider(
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

FluxionAudioProcessorEditor::FluxionAudioProcessorEditor(FluxionAudioProcessor& p)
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

        styleLabel(knob->label, spec.label, bold, spec.centreX > gridAreaWidth ? 12.0f : 14.0f,
                   juce::Justification::centred);

        addAndMakeVisible(knob->slider);
        addAndMakeVisible(knob->label);

        knob->attachment = std::make_unique<SliderAttachment>(
            audioProcessor.apvts, spec.id, knob->slider);

        knobs.push_back(std::move(knob));
    }

    // Global Sync/MS switch. Lit means Sync.
    syncButton.setClickingTogglesState(true);
    syncButton.setColour(juce::TextButton::buttonColourId, panel);
    syncButton.setColour(juce::TextButton::buttonOnColourId, accent);
    syncButton.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
    syncButton.setColour(juce::TextButton::textColourOnId, background);
    addAndMakeVisible(syncButton);

    syncAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.apvts, "SYNC_MS", syncButton);

    shownSync = audioProcessor.syncDisplay.load();
    syncButton.setButtonText(shownSync ? "SYNC" : "MS");

    // LOOP: ON with its five states, CLEAR, and the source. The button's look follows the loop's state.
    loopButton.setClickingTogglesState(true);
    loopButton.setButtonText("LOOP");
    addAndMakeVisible(loopButton);

    loopAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.apvts, "LOOP_ARM", loopButton);

    clearButton.setButtonText("CLEAR");
    clearButton.setColour(juce::TextButton::buttonColourId, panel);
    clearButton.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
    clearButton.onClick = [this] { audioProcessor.apvts.getParameter("LOOP_CLEAR")->setValueNotifyingHost(1.0f); };
    addAndMakeVisible(clearButton);

    sourceButton.setClickingTogglesState(true);
    sourceButton.setButtonText("PRE");
    sourceButton.setColour(juce::TextButton::buttonColourId, panel);
    sourceButton.setColour(juce::TextButton::buttonOnColourId, panel.brighter(0.25f));
    sourceButton.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
    sourceButton.setColour(juce::TextButton::textColourOnId, juce::Colours::white);
    addAndMakeVisible(sourceButton);

    sourceAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.apvts, "LOOP_SRC", sourceButton);

    // MIX BYPASS. Off: the layer fades with MIX, like the delay. On: it plays whatever MIX is set to.
    auto styleMixButton = [this](juce::TextButton& b)
    {
        b.setClickingTogglesState(true);
        b.setColour(juce::TextButton::buttonColourId, panel);
        b.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xffd99b26));
        b.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
        b.setColour(juce::TextButton::textColourOnId, background);
        addAndMakeVisible(b);
    };

    styleMixButton(loopMixButton);
    styleMixButton(holdMixButton);
    loopMixButton.setButtonText("IN MIX");
    holdMixButton.setButtonText("IN MIX");

    loopMixAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(audioProcessor.apvts, "LOOP_MIXBYP", loopMixButton);
    holdMixAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(audioProcessor.apvts, "HOLD_MIXBYP", holdMixButton);

    // HOLD: press to capture the last Grid division, press again to release.
    holdButton.setClickingTogglesState(true);
    holdButton.setButtonText("HOLD");
    addAndMakeVisible(holdButton);

    holdAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(audioProcessor.apvts, "HOLD", holdButton);

    // The source button steps through Pre, Post and Loop.
    holdSourceButton.setButtonText("PRE");
    holdSourceButton.setColour(juce::TextButton::buttonColourId, panel);
    holdSourceButton.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
    holdSourceButton.onClick = [this]
    {
        auto* parameter = audioProcessor.apvts.getParameter("HOLD_SRC");
        const int next = (juce::roundToInt(audioProcessor.apvts.getRawParameterValue("HOLD_SRC")->load()) + 1) % 3;
        parameter->setValueNotifyingHost(parameter->convertTo0to1(static_cast<float>(next)));
    };
    addAndMakeVisible(holdSourceButton);

    // Refresh the meters 30 times per second.
    timerCallback();
    startTimerHz(30);

    // Set the size last, so resized() lays out every control.
    setSize(windowWidth, windowHeight);
}

FluxionAudioProcessorEditor::~FluxionAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

//==============================================================================

void FluxionAudioProcessorEditor::timerCallback()
{
    // Peak hold with gradual decay.
    const float inputDb = juce::Decibels::gainToDecibels(
        audioProcessor.inputLevel.load(), -60.0f);

    const float outputDb = juce::Decibels::gainToDecibels(
        audioProcessor.outputLevel.load(), -60.0f);

    inputMeterDb = juce::jmax(inputDb, inputMeterDb - 1.5f);
    outputMeterDb = juce::jmax(outputDb, outputMeterDb - 1.5f);

    // The Loop button shows the loop's state: idle, armed (pulsing), recording, stopping (pulsing), playing.
    {
        ++pulseTick;
        const bool bright = (pulseTick / 8) % 2 == 0;
        const auto state = static_cast<fluxion::LoopEngine::State>(audioProcessor.loopState.load());
        const juce::Colour ochre(0xffd99b26), red(0xffc62828);

        juce::Colour fill = panel;
        juce::Colour text = juce::Colours::white;
        const char* label = "LOOP";

        switch (state)
        {
            case fluxion::LoopEngine::State::StartScheduled: fill = bright ? ochre : ochre.darker(0.6f); text = background; label = "ARMED"; break;
            case fluxion::LoopEngine::State::Recording:      fill = red; text = juce::Colours::white; label = "REC"; break;
            case fluxion::LoopEngine::State::StopScheduled:  fill = bright ? red : red.darker(0.6f); text = juce::Colours::white; label = "STOPPING"; break;
            case fluxion::LoopEngine::State::Playback:       fill = accent; text = background; label = "PLAY"; break;
            case fluxion::LoopEngine::State::Idle:           break;
        }

        loopButton.setColour(juce::TextButton::buttonColourId, fill);
        loopButton.setColour(juce::TextButton::buttonOnColourId, fill);
        loopButton.setColour(juce::TextButton::textColourOffId, text);
        loopButton.setColour(juce::TextButton::textColourOnId, text);
        loopButton.setButtonText(label);
        loopButton.repaint();

        sourceButton.setButtonText(sourceButton.getToggleState() ? "POST" : "PRE");

        loopMixButton.setButtonText(loopMixButton.getToggleState() ? "BYPASS MIX" : "IN MIX");
        holdMixButton.setButtonText(holdMixButton.getToggleState() ? "BYPASS" : "IN MIX");

        // The Hold button: idle, holding, releasing.
        const auto hold = static_cast<fluxion::HoldEngine::State>(audioProcessor.holdState.load());
        juce::Colour holdFill = panel;
        juce::Colour holdText = juce::Colours::white;
        const char* holdLabel = "HOLD";

        if (hold == fluxion::HoldEngine::State::Holding)        { holdFill = accent; holdText = background; holdLabel = "HOLDING"; }
        else if (hold == fluxion::HoldEngine::State::Releasing) { holdFill = accent.darker(0.5f); holdText = background; holdLabel = "RELEASE"; }

        holdButton.setColour(juce::TextButton::buttonColourId, holdFill);
        holdButton.setColour(juce::TextButton::buttonOnColourId, holdFill);
        holdButton.setColour(juce::TextButton::textColourOffId, holdText);
        holdButton.setColour(juce::TextButton::textColourOnId, holdText);
        holdButton.setButtonText(holdLabel);
        holdButton.repaint();

        static const char* const sourceNames[3] = { "PRE", "POST", "LOOP" };
        holdSourceButton.setButtonText(sourceNames[juce::jlimit(0, 2, juce::roundToInt(audioProcessor.apvts.getRawParameterValue("HOLD_SRC")->load()))]);
    }

    // The switch changes what GRID's number means and what the button says.
    const bool sync = audioProcessor.syncDisplay.load();

    if (sync != shownSync)
    {
        shownSync = sync;
        syncButton.setButtonText(sync ? "SYNC" : "MS");

        for (auto& knob : knobs)
            knob->slider.updateText();
    }

    repaint(meterArea);
}

//==============================================================================

void FluxionAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(background);

    // The lighter grey box behind the bottom row.
    g.setColour(box);
    g.fillRoundedRectangle(bottomBoxArea.toFloat(), 10.0f);
    g.setColour(boxEdge);
    g.drawRoundedRectangle(bottomBoxArea.toFloat().reduced(0.5f), 10.0f, 1.0f);

    // The Loop panel's box, and its heading.
    g.setColour(box);
    g.fillRoundedRectangle(loopBoxArea.toFloat(), 10.0f);
    g.setColour(boxEdge);
    g.drawRoundedRectangle(loopBoxArea.toFloat().reduced(0.5f), 10.0f, 1.0f);

    g.setColour(juce::Colours::white);
    g.setFont(juce::FontOptions(lookAndFeel.boldTypeface).withHeight(14.0f));
    g.drawText("LOOP", loopBoxArea.getX(), loopBoxArea.getY() + 8, loopBoxArea.getWidth(), 18, juce::Justification::centred);

    // The Hold panel's box, and its heading.
    g.setColour(box);
    g.fillRoundedRectangle(holdBoxArea.toFloat(), 10.0f);
    g.setColour(boxEdge);
    g.drawRoundedRectangle(holdBoxArea.toFloat().reduced(0.5f), 10.0f, 1.0f);

    g.setColour(juce::Colours::white);
    g.drawText("HOLD", holdBoxArea.getX(), holdBoxArea.getY() + 8, holdBoxArea.getWidth(), 18, juce::Justification::centred);

    // Title: same size and tracking as Driftloom and Oort.
    g.setColour(accent);
    g.setFont(juce::FontOptions(lookAndFeel.boldTypeface)
                  .withHeight(40.0f)
                  .withKerningFactor(-0.075f));

    g.drawText("Fluxion", 0, 8, gridAreaWidth, 52, juce::Justification::centred);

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

void FluxionAudioProcessorEditor::resized()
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
            width = spec.centreX > gridAreaWidth ? loopCellWidth : cellWidth;
            x = spec.centreX - width / 2;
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

    // The Loop panel.
    loopBoxArea = juce::Rectangle<int>(loopBoxX, loopBoxY, loopBoxWidth, loopBoxHeight);
    loopButton.setBounds(loopBoxX + 13, loopBoxY + 34, loopBoxWidth - 26, 34);
    sourceButton.setBounds(loopBoxX + 13, loopBoxY + 76, 66, 26);
    clearButton.setBounds(loopBoxX + loopBoxWidth - 13 - 66, loopBoxY + 76, 66, 26);
    loopMixButton.setBounds(loopBoxX + 13, loopBoxY + 110, loopBoxWidth - 26, 26);

    // The Hold panel, under the Loop's.
    holdBoxArea = juce::Rectangle<int>(loopBoxX, holdBoxY, loopBoxWidth, holdBoxHeight);
    holdButton.setBounds(loopBoxX + 13, holdBoxY + 34, loopBoxWidth - 26, 34);
    holdSourceButton.setBounds(loopBoxX + 13, holdBoxY + 76, 66, 26);
    holdMixButton.setBounds(loopBoxX + loopBoxWidth - 13 - 66, holdBoxY + 76, 66, 26);

    // The Sync/MS switch sits to the left of GRID's dial.
    syncButton.setBounds(43, gridY - syncButtonHeight / 2, syncButtonWidth, syncButtonHeight);
}

//==============================================================================

// A cyan border around the whole window, with a soft inner glow.
void FluxionAudioProcessorEditor::paintOverChildren(juce::Graphics& g)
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
