#pragma once
#include <JuceHeader.h>

// The PHASE control: an endless dial with no label and no ends. Symbols: filled at the top, left half on the
// left, outline at the bottom, right half on the right. A dot
// travels round them, and the disc in the middle changes shape smoothly from one symbol to the next.
class PhaseDial : public juce::Component
{
public:
    PhaseDial(juce::RangedAudioParameter& p, juce::Colour accentColour)
        : parameter(p), accent(accentColour),
          attachment(p, [this](float v) { value = v; repaint(); })
    {
        attachment.sendInitialUpdate();
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    void paint(juce::Graphics& g) override
    {
        const auto centre = getLocalBounds().toFloat().getCentre();
        constexpr float orbit = 50.0f, pi = juce::MathConstants<float>::pi;

        g.setColour(juce::Colour(0xff3a3e48));
        g.drawEllipse(juce::Rectangle<float>(2 * orbit, 2 * orbit).withCentre(centre), 2.0f);

        for (int i = 0; i < 4; ++i)
        {
            const auto at = centre.getPointOnCircumference(orbit, -0.5f * pi * (float) i);
            g.setColour(juce::Colour(0xff16181d));
            g.fillEllipse(juce::Rectangle<float>(22, 22).withCentre(at));
            const float distance = std::abs(value - 0.25f * (float) i);
            const float near = juce::jmax(0.0f, 1.0f - 4.0f * juce::jmin(distance, 1.0f - distance));
            symbol(g, at, 8.0f, 0.25f * (float) i, accent.interpolatedWith(juce::Colours::white, near * 0.7f), 1.5f);
        }

        symbol(g, centre, 24.0f, value, accent, 2.0f);

        g.setColour(juce::Colours::white);
        g.fillEllipse(juce::Rectangle<float>(9, 9).withCentre(centre.getPointOnCircumference(36.0f, -2.0f * pi * value)));
    }

    void mouseDown(const juce::MouseEvent& e) override { last = e.position; attachment.beginGesture(); }
    void mouseUp(const juce::MouseEvent&) override { attachment.endGesture(); }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        // Up or right moves the dot clockwise, which counts the value down. 250 pixels is one whole turn.
        turn(-((e.position.x - last.x) - (e.position.y - last.y)) / 250.0f, false);
        last = e.position;
    }

    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        turn(-0.15f * w.deltaY, true);
    }

    void mouseDoubleClick(const juce::MouseEvent&) override { attachment.setValueAsCompleteGesture(0.25f); }

    float getValue() const { return value; }
    void turn(float amount, bool complete)
    {
        float next = value + amount;
        next -= std::floor(next);
        if (complete) attachment.setValueAsCompleteGesture(next);
        else          attachment.setValueAsPartOfGesture(next);
    }

private:
    // The shapes between the four symbols.
    static void symbol(juce::Graphics& g, juce::Point<float> c, float r, float phase, juce::Colour colour, float line)
    {
        const float q = 4.0f * (phase - std::floor(phase));
        const float leftFill  = q < 1.0f ? 1.0f : q < 2.0f ? 2.0f - q : q < 3.0f ? 0.0f : q - 3.0f;
        const float rightFill = q < 1.0f ? 1.0f - q : q < 2.0f ? 0.0f : q < 3.0f ? q - 2.0f : 1.0f;
        constexpr float pi = juce::MathConstants<float>::pi;
        g.setColour(colour);

        bool started = false;

        // One edge of a shape: half an ellipse from the top of the circle to the bottom, reaching "reach" to
        // one side (negative is left).
        const auto edge = [&](juce::Path& path, float reach, bool downwards)
        {
            for (int i = 0; i <= 32; ++i)
            {
                const float angle = pi * (float) (downwards ? i : 32 - i) / 32.0f;
                const juce::Point<float> point(c.x + reach * std::sin(angle), c.y - r * std::cos(angle));
                if (started) path.lineTo(point);
                else         path.startNewSubPath(point);
                started = true;
            }
        };

        juce::Path p;

        if (leftFill >= 0.999f || rightFill >= 0.999f)
        {
            // Top half of the dial: one side is full and the colour swells out from the middle line into the
            // other, just as the empty shape swells in the bottom half. One path, so no seam shows.
            edge(p, leftFill >= 0.999f ? -r : r, true);
            edge(p, leftFill >= 0.999f ? r * rightFill : -r * leftFill, false);
            p.closeSubPath();
        }
        else
        {
            // Bottom half: one side only, a crescent held against the rim.
            const float fill = juce::jmax(leftFill, rightFill);
            const float direction = leftFill > rightFill ? -1.0f : 1.0f;

            if (fill > 0.001f)
            {
                edge(p, direction * r, true);
                edge(p, direction * r * (1.0f - fill), false);
                p.closeSubPath();
            }
        }

        g.fillPath(p);
        g.drawEllipse(juce::Rectangle<float>(2 * r, 2 * r).withCentre(c), line);
    }

    juce::RangedAudioParameter& parameter;
    juce::Colour accent;
    float value = 0.25f;
    juce::Point<float> last;
    juce::ParameterAttachment attachment;
};
