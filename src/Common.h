#pragma once

#include <JuceHeader.h>

namespace te = tracktion;
using namespace std::literals;
using namespace tracktion::literals;

//==============================================================================
/** RT Studio colours and sizes. Text is deliberately large for readability. */
namespace Theme
{
    inline const juce::Colour background   { 0xff24272c };
    inline const juce::Colour panel        { 0xff30343a };
    inline const juce::Colour panelLight   { 0xff3c4148 };
    inline const juce::Colour lane         { 0xff1f2226 };
    inline const juce::Colour laneAlt      { 0xff23262b };
    inline const juce::Colour gridBar      { 0xff4a4f57 };
    inline const juce::Colour gridBeat     { 0xff33373d };
    inline const juce::Colour text         { 0xffefe8dc };
    inline const juce::Colour textDim      { 0xffa9a49b };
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
