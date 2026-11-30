#pragma once

#include <JuceHeader.h>

namespace te = tracktion;
using namespace std::literals;
using namespace tracktion::literals;

//==============================================================================
/** RT Studio colours and sizes. Text is deliberately large for readability. */
namespace Theme
{
    // Lighter "console grey" palette: raised panels on a mid-grey desk.
    inline const juce::Colour background   { 0xff4b5058 };
    inline const juce::Colour panel        { 0xff5d636d };
    inline const juce::Colour panelLight   { 0xff6d747f };
    inline const juce::Colour lane         { 0xff3e434b };
    inline const juce::Colour laneAlt      { 0xff444951 };
    inline const juce::Colour gridBar      { 0xff7a818c };
    inline const juce::Colour gridBeat     { 0xff50565f };
    inline const juce::Colour text         { 0xfff6f1e8 };
    inline const juce::Colour textDim      { 0xffd0cac0 };
    inline const juce::Colour accent       { 0xffe8a33d };   // amber
    inline const juce::Colour record       { 0xffe0483e };
    inline const juce::Colour play         { 0xff5cc98a };
    inline const juce::Colour solo         { 0xfff2c94c };
    inline const juce::Colour mute         { 0xff5da9e9 };
    inline const juce::Colour monitor      { 0xffc58af0 };
    inline const juce::Colour playhead     { 0xfff6e7a8 };
    inline const juce::Colour selection    { 0xffffd27a };

    constexpr float fontSmall  = 14.0f;
    constexpr float fontNormal = 16.0f;
    constexpr float fontLarge  = 19.0f;
    constexpr float fontHuge   = 30.0f;

    inline juce::Font font (float size, bool bold = false)
    {
        return juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));
    }

    /** A raised, bevelled console panel (light top edge, shadow below). */
    inline void drawRaisedPanel (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour face, float corner = 6.0f)
    {
        // drop shadow
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (r.translated (1.5f, 2.5f), corner);

        g.setGradientFill (juce::ColourGradient (face.brighter (0.12f), r.getX(), r.getY(),
                                                 face.darker (0.12f), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, corner);

        // bevel
        g.setColour (juce::Colours::white.withAlpha (0.22f));
        g.drawRoundedRectangle (r.reduced (1.0f), corner - 1.0f, 1.0f);
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.drawRoundedRectangle (r, corner, 1.0f);
    }

    /** Track colours cycle through this palette. */
    inline juce::Colour trackColour (int index)
    {
        static const juce::uint32 cols[] = { 0xffd9824a, 0xff5cb3c9, 0xff9bc95c, 0xffc95c8a,
                                             0xffc9b35c, 0xff7d74d6, 0xff5cc99f, 0xffd65c5c };
        return juce::Colour (cols[(size_t) std::abs (index) % (sizeof (cols) / sizeof (cols[0]))]);
    }
}

//==============================================================================
class RTLookAndFeel : public juce::LookAndFeel_V4
{
public:
    RTLookAndFeel()
    {
        setColourScheme ({ Theme::background, Theme::panel, Theme::panelLight,
                           Theme::gridBar, Theme::text, Theme::accent,
                           Theme::lane, Theme::accent, Theme::text });

        setColour (juce::ResizableWindow::backgroundColourId, Theme::background);
        setColour (juce::TextButton::buttonColourId, Theme::panelLight);
        setColour (juce::TextButton::buttonOnColourId, Theme::accent);
        setColour (juce::TextButton::textColourOffId, Theme::text);
        setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        setColour (juce::ComboBox::backgroundColourId, Theme::panelLight);
        setColour (juce::ComboBox::textColourId, Theme::text);
        setColour (juce::ComboBox::outlineColourId, Theme::gridBar);
        setColour (juce::PopupMenu::backgroundColourId, Theme::panel);
        setColour (juce::PopupMenu::textColourId, Theme::text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, Theme::accent);
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::black);
        setColour (juce::Label::textColourId, Theme::text);
        setColour (juce::Slider::thumbColourId, Theme::accent);
        setColour (juce::Slider::rotarySliderFillColourId, Theme::accent);
        setColour (juce::Slider::rotarySliderOutlineColourId, Theme::lane);
        setColour (juce::Slider::trackColourId, Theme::accent.withAlpha (0.6f));
        setColour (juce::Slider::backgroundColourId, Theme::lane);
        setColour (juce::Slider::textBoxTextColourId, Theme::text);
        setColour (juce::Slider::textBoxOutlineColourId, Theme::gridBar);
        setColour (juce::ScrollBar::thumbColourId, Theme::gridBar);
        setColour (juce::TextEditor::backgroundColourId, Theme::lane);
        setColour (juce::TextEditor::textColourId, Theme::text);
        setColour (juce::TextEditor::highlightColourId, Theme::accent.withAlpha (0.4f));
        setColour (juce::CaretComponent::caretColourId, Theme::accent);
        setColour (juce::ListBox::backgroundColourId, Theme::lane);
        setColour (juce::AlertWindow::backgroundColourId, Theme::panel);
        setColour (juce::AlertWindow::textColourId, Theme::text);
        setColour (juce::DocumentWindow::textColourId, Theme::text);
        setColour (juce::ToggleButton::textColourId, Theme::text);
        setColour (juce::ToggleButton::tickColourId, Theme::accent);
    }

    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override
    {
        return Theme::font (juce::jmin (Theme::fontNormal, (float) buttonHeight * 0.62f), true);
    }

    juce::Font getLabelFont (juce::Label& l) override
    {
        auto f = l.getFont();
        return f.getHeight() < Theme::fontSmall ? f.withHeight (Theme::fontNormal) : f;
    }

    juce::Font getComboBoxFont (juce::ComboBox& b) override
    {
        return Theme::font (juce::jmin (Theme::fontNormal, (float) b.getHeight() * 0.6f));
    }

    juce::Font getPopupMenuFont() override                         { return Theme::font (Theme::fontNormal + 1.0f); }
    juce::Font getMenuBarFont (juce::MenuBarComponent&, int, const juce::String&) override { return Theme::font (Theme::fontNormal); }
    juce::Font getAlertWindowMessageFont() override               { return Theme::font (Theme::fontNormal); }
    juce::Font getAlertWindowTitleFont() override                 { return Theme::font (Theme::fontLarge, true); }

    int getSliderThumbRadius (juce::Slider& s) override
    {
        if (s.getSliderStyle() == juce::Slider::LinearVertical)
            return 22;   // half the fader cap height, so the cap stays inside the slot

        return LookAndFeel_V4::getSliderThumbRadius (s);
    }

    /** Vertical sliders are drawn as console faders: a recessed slot and a grooved cap. */
    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float sliderPos, float minPos, float maxPos,
                           juce::Slider::SliderStyle style, juce::Slider& s) override
    {
        if (style != juce::Slider::LinearVertical)
        {
            LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, sliderPos, minPos, maxPos, style, s);
            return;
        }

        auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
        const float cx = bounds.getCentreX();

        // slot
        auto slot = juce::Rectangle<float> (cx - 3.5f, (float) y + 4.0f, 7.0f, (float) h - 8.0f);
        g.setColour (juce::Colours::black.withAlpha (0.85f));
        g.fillRoundedRectangle (slot, 3.5f);
        g.setColour (juce::Colours::white.withAlpha (0.25f));
        g.drawLine (slot.getRight() + 0.5f, slot.getY() + 2.0f, slot.getRight() + 0.5f, slot.getBottom() - 2.0f, 1.0f);

        // cap
        const float capW = juce::jmin ((float) w - 4.0f, 36.0f), capH = 44.0f;
        auto cap = juce::Rectangle<float> (capW, capH).withCentre ({ cx, sliderPos });

        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRoundedRectangle (cap.translated (2.0f, 3.5f), 4.0f);

        juce::ColourGradient body (juce::Colour (0xff3a3d42), cap.getX(), cap.getY(),
                                   juce::Colour (0xff1c1e21), cap.getX(), cap.getBottom(), false);
        body.addColour (0.48, juce::Colour (0xff2a2d31));
        body.addColour (0.52, juce::Colour (0xff4a4e55));
        g.setGradientFill (body);
        g.fillRoundedRectangle (cap, 4.0f);

        // grip ridges
        for (int i = 0; i < 4; ++i)
        {
            const float dy = 5.0f + (float) i * 3.5f;
            g.setColour (juce::Colours::white.withAlpha (0.14f));
            g.fillRect (cap.getX() + 4.0f, cap.getY() + dy, cap.getWidth() - 8.0f, 1.0f);
            g.fillRect (cap.getX() + 4.0f, cap.getBottom() - dy - 1.0f, cap.getWidth() - 8.0f, 1.0f);
        }

        // index line
        g.setColour (juce::Colours::white.withAlpha (0.95f));
        g.fillRect (cap.getX() + 2.0f, cap.getCentreY() - 1.0f, cap.getWidth() - 4.0f, 2.0f);

        g.setColour (juce::Colours::white.withAlpha (0.25f));
        g.drawRoundedRectangle (cap.reduced (0.5f), 4.0f, 1.0f);
        g.setColour (juce::Colours::black);
        g.drawRoundedRectangle (cap, 4.0f, 1.0f);
    }

    /** Rotary sliders are drawn as fluted console knobs with a scale ring. */
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider& s) override
    {
        auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (2.0f);
        const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto c = bounds.getCentre();
        const float angle = startAngle + pos * (endAngle - startAngle);
        const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
        const float centreAngle = (startAngle + endAngle) * 0.5f;

        auto pointAt = [c] (float a, float r) { return c.getPointOnCircumference (r, a); };

        // scale ticks
        for (int i = 0; i <= 10; ++i)
        {
            const float a = startAngle + (float) i / 10.0f * (endAngle - startAngle);
            const bool major = i == 0 || i == 5 || i == 10;
            g.setColour (Theme::text.withAlpha (major ? 0.9f : 0.5f));
            g.drawLine (juce::Line<float> (pointAt (a, radius * (major ? 0.80f : 0.86f)), pointAt (a, radius)), major ? 2.0f : 1.2f);
        }

        // value arc
        {
            juce::Path arc;
            const float from = bipolar ? centreAngle : startAngle;
            arc.addCentredArc (c.x, c.y, radius * 0.92f, radius * 0.92f, 0.0f, juce::jmin (from, angle), juce::jmax (from, angle), true);
            g.setColour (Theme::accent);
            g.strokePath (arc, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        const float knobR = radius * 0.74f;
        auto knob = juce::Rectangle<float> (knobR * 2.0f, knobR * 2.0f).withCentre (c);

        // shadow
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillEllipse (knob.translated (1.5f, 2.5f));

        // fluted skirt
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff4a4e55), knob.getX(), knob.getY(),
                                                 juce::Colour (0xff17191c), knob.getRight(), knob.getBottom(), false));
        g.fillEllipse (knob);

        const int flutes = 24;
        for (int i = 0; i < flutes; ++i)
        {
            const float a = angle + (float) i * juce::MathConstants<float>::twoPi / (float) flutes;
            g.setColour (juce::Colours::black.withAlpha (0.55f));
            g.drawLine (juce::Line<float> (pointAt (a, knobR * 0.78f), pointAt (a, knobR * 0.98f)), 1.6f);
            g.setColour (juce::Colours::white.withAlpha (0.12f));
            g.drawLine (juce::Line<float> (pointAt (a + 0.06f, knobR * 0.78f), pointAt (a + 0.06f, knobR * 0.98f)), 0.8f);
        }

        // metal cap
        auto cap = knob.reduced (knobR * 0.24f);
        juce::ColourGradient metal (juce::Colour (0xffe9ebee), cap.getX(), cap.getY(),
                                    juce::Colour (0xff7c828a), cap.getRight(), cap.getBottom(), true);
        metal.point1 = cap.getTopLeft() + juce::Point<float> (cap.getWidth() * 0.3f, cap.getHeight() * 0.25f);
        g.setGradientFill (metal);
        g.fillEllipse (cap);
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.drawEllipse (cap, 1.0f);

        // pointer
        g.setColour (juce::Colour (0xff1c1e21));
        g.drawLine (juce::Line<float> (pointAt (angle, knobR * 0.15f), pointAt (angle, knobR * 0.72f)), 2.6f);
        g.setColour (Theme::accent);
        g.fillEllipse (juce::Rectangle<float> (4.5f, 4.5f).withCentre (pointAt (angle, knobR * 0.88f)));
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bg,
                               bool highlighted, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        auto c = bg;

        if (down)             c = c.darker (0.2f);
        else if (highlighted) c = c.brighter (0.12f);

        g.setGradientFill (juce::ColourGradient (c.brighter (0.08f), 0, r.getY(), c.darker (0.12f), 0, r.getBottom(), false));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.drawRoundedRectangle (r, 4.0f, 1.0f);
    }
};
