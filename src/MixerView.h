#pragma once

#include "Session.h"

class ChannelStrip;

//==============================================================================
class MixerView : public juce::Component,
                  private Session::Listener,
                  private juce::ChangeListener,
                  private juce::AsyncUpdater,
                  private juce::ValueTree::Listener,
                  private juce::Timer
{
public:
    explicit MixerView (Session&);
    ~MixerView() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    std::function<void()> onOpenPluginManager;

    static constexpr int stripWidth = 124;

private:
    Session& session;
    te::Edit* currentEdit = nullptr;
    juce::Viewport viewport;
    juce::Component stripHolder;
    juce::OwnedArray<ChannelStrip> strips;
    std::unique_ptr<ChannelStrip> masterStrip;

    void rebuild();
    void songAboutToClose() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void handleAsyncUpdate() override        { rebuild(); }
    void timerCallback() override;
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override;
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override;
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override;
};
