#pragma once

#include "Common.h"

/** Window contents for the built-in effects (EQ, compressor, reverb...), which don't have
    their own screens: one console knob per setting, with its name and value. */
class GenericPluginEditor : public te::Plugin::EditorComponent,
                            private juce::Timer
{
public:
    explicit GenericPluginEditor (te::Plugin& p) : plugin (p)
    {
        title.setText (plugin.getName(), juce::dontSendNotification);
        title.setFont (Theme::font (Theme::fontLarge, true));
        title.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (title);

        bypass.setButtonText ("On");
        bypass.setClickingTogglesState (true);
        bypass.setToggleState (plugin.isEnabled(), juce::dontSendNotification);
        bypass.setColour (juce::TextButton::buttonOnColourId, Theme::play);
        bypass.onClick = [this] { plugin.setEnabled (bypass.getToggleState()); };
        addAndMakeVisible (bypass);

        for (auto param : plugin.getAutomatableParameters())
        {
            auto* k = knobs.add (new Knob (*param));
            addAndMakeVisible (k);
        }

        const int cols = juce::jlimit (1, 6, knobs.size());
        const int rows = (knobs.size() + cols - 1) / juce::jmax (1, cols);
        setSize (juce::jmax (320, cols * knobWidth + 24), 56 + juce::jmax (1, rows) * knobHeight + 16);
        startTimerHz (15);
    }

    bool allowWindowResizing() override                             { return false; }
    juce::ComponentBoundsConstrainer* getBoundsConstrainer() override { return nullptr; }

    void paint (juce::Graphics& g) override
    {
        Theme::drawRaisedPanel (g, getLocalBounds().toFloat().reduced (2.0f), Theme::panel, 6.0f);

        if (knobs.isEmpty())
        {
            g.setColour (Theme::textDim);
            g.setFont (Theme::font (Theme::fontNormal));
            g.drawText ("This effect has no settings.", getLocalBounds().withTrimmedTop (50), juce::Justification::centred);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12, 10);
        auto top = r.removeFromTop (34);
        bypass.setBounds (top.removeFromRight (60).reduced (0, 3));
        title.setBounds (top);
        r.removeFromTop (8);

        const int cols = juce::jlimit (1, 6, knobs.size());

        for (int i = 0; i < knobs.size(); ++i)
            knobs[i]->setBounds (r.getX() + (i % cols) * knobWidth, r.getY() + (i / cols) * knobHeight, knobWidth, knobHeight);
    }

private:
    static constexpr int knobWidth = 104, knobHeight = 128;

    struct Knob : public juce::Component
    {
        Knob (te::AutomatableParameter& p) : param (p)
        {
            slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            auto range = param.getValueRange();
            slider.setRange (range.getStart(), range.getEnd(), 0.0);

            if (auto d = param.getDefaultValue())
                slider.setDoubleClickReturnValue (true, *d);

            slider.setValue (param.getCurrentValue(), juce::dontSendNotification);
            slider.onDragStart = [this] { param.parameterChangeGestureBegin(); };
            slider.onDragEnd   = [this] { param.parameterChangeGestureEnd(); };
            slider.onValueChange = [this]
            {
                param.setParameter ((float) slider.getValue(), juce::sendNotification);
                updateText();
            };
            addAndMakeVisible (slider);

            name.setText (param.getParameterName(), juce::dontSendNotification);
            name.setFont (Theme::font (Theme::fontSmall, true));
            name.setJustificationType (juce::Justification::centred);
            addAndMakeVisible (name);

            value.setFont (Theme::font (Theme::fontSmall));
            value.setColour (juce::Label::textColourId, Theme::accent);
            value.setJustificationType (juce::Justification::centred);
            addAndMakeVisible (value);
            updateText();
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (4);
            name.setBounds (r.removeFromTop (18));
            value.setBounds (r.removeFromBottom (18));
            slider.setBounds (r.withSizeKeepingCentre (juce::jmin (r.getWidth(), r.getHeight()), juce::jmin (r.getWidth(), r.getHeight())));
        }

        void sync()
        {
            if (! slider.isMouseButtonDown() && std::abs (slider.getValue() - param.getCurrentValue()) > 1.0e-6)
            {
                slider.setValue (param.getCurrentValue(), juce::dontSendNotification);
                updateText();
            }
        }

        void updateText()
        {
            auto t = param.getCurrentValueAsStringWithLabel();
            value.setText (t.isNotEmpty() ? t : juce::String (param.getCurrentValue(), 2), juce::dontSendNotification);
        }

        te::AutomatableParameter& param;
        juce::Slider slider;
        juce::Label name, value;
    };

    te::Plugin& plugin;
    juce::Label title;
    juce::TextButton bypass;
    juce::OwnedArray<Knob> knobs;

    void timerCallback() override
    {
        for (auto k : knobs)
            k->sync();

        bypass.setToggleState (plugin.isEnabled(), juce::dontSendNotification);
    }
};
