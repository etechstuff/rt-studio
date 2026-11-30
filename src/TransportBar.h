#pragma once

#include "Session.h"
#include "Meters.h"

//==============================================================================
/** A button that draws a transport symbol. */
class IconButton : public juce::Button
{
public:
    enum class Icon { toStart, play, stop, record, loop, click };

    IconButton (Icon i, juce::Colour onCol) : juce::Button ({}), icon (i), onColour (onCol) {}

    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

private:
    Icon icon;
    juce::Colour onColour;
};

//==============================================================================
/** Drag up/down or double-click to type a tempo. */
class TempoBox : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<double()> getValue;
    std::function<void (double)> setValue;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    double dragStart = 0;
    std::unique_ptr<juce::TextEditor> editor;
};

//==============================================================================
class TransportBar : public juce::Component,
                     private juce::Timer,
                     private juce::ChangeListener
{
public:
    explicit TransportBar (Session&);
    ~TransportBar() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    std::function<void (int)> onViewChosen;   // 0 arrange, 1 mixer, 2 editor
    std::function<void()> onDetachToggled;
    void setCurrentView (int);

    /** Floating: a compact layout for its own window. */
    void setDetached (bool);
    bool isDetached() const                   { return detached; }
    int getCompactWidth() const               { return 1262; }

private:
    Session& session;

    IconButton toStartButton { IconButton::Icon::toStart, Theme::text },
               stopButton    { IconButton::Icon::stop,    Theme::text },
               playButton    { IconButton::Icon::play,    Theme::play },
               recordButton  { IconButton::Icon::record,  Theme::record },
               loopButton    { IconButton::Icon::loop,    Theme::accent },
               clickButton   { IconButton::Icon::click,   Theme::accent };

    juce::TextButton overdubButton { "OVERDUB" };
    juce::ComboBox countInBox, timeSigBox;
    TempoBox tempoBox;
    juce::Label counterLabel, timeLabel, cpuLabel, songLabel;
    LevelMeter masterMeter;
    juce::TextButton arrangeButton { "Arrange" }, mixerButton { "Mixer" }, editorButton { "Editor" };
    juce::TextButton detachButton;
    bool detached = false;

    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void refreshFromSession();
};
