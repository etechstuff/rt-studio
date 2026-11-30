#pragma once

#include "Session.h"

//==============================================================================
struct TimelineState
{
    double pixelsPerBeat = 28.0;
    double scrollBeats = 0.0;

    double beatToX (double beat) const  { return (beat - scrollBeats) * pixelsPerBeat; }
    double xToBeat (double x) const     { return x / pixelsPerBeat + scrollBeats; }
};

/** Shared by everything inside the arrange window. */
struct ArrangeContext
{
    Session& session;
    TimelineState& tl;

    te::Edit& edit() const                          { return *session.getEdit(); }
    double timeToX (te::TimePosition t) const       { return tl.beatToX (edit().tempoSequence.toBeats (t).inBeats()); }
    te::TimePosition xToTime (double x) const
    {
        return edit().tempoSequence.toTime (te::BeatPosition::fromBeats (juce::jmax (0.0, tl.xToBeat (x))));
    }

    std::function<void (te::Clip&)> openEditor;
    std::function<void()> openPluginManager;
    std::function<te::AudioTrack* (juce::Point<int> screenPos)> trackAtScreenPos;
    std::function<void()> repaintAll;
};

class TrackRow;
class TimelineRuler;
class PlayheadOverlay;

//==============================================================================
class ArrangeView : public juce::Component,
                    public juce::FileDragAndDropTarget,
                    private Session::Listener,
                    private juce::ChangeListener,
                    private juce::Timer,
                    private juce::AsyncUpdater,
                    private juce::ValueTree::Listener,
                    private juce::ScrollBar::Listener
{
public:
    explicit ArrangeView (Session&);
    ~ArrangeView() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragMove (const juce::StringArray&, int x, int y) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;

    void zoom (double factor, double anchorX = -1.0);
    void zoomToFit();
    void showAddTrackMenu();

    std::function<void (te::Clip&)> onOpenEditor;
    std::function<void()> onOpenPluginManager;

    static constexpr int headerWidth = 270;
    static constexpr int rulerHeight = 40;
    static constexpr int toolbarHeight = 42;
    static constexpr int rowHeight = 84;

private:
    Session& session;
    TimelineState tl;
    ArrangeContext context;
    te::Edit* currentEdit = nullptr;

    juce::TextButton addTrackButton { "+ Track" }, zoomInButton { "+" }, zoomOutButton { "-" },
                     fitButton { "Fit" }, importButton { "Import..." };
    juce::ComboBox snapBox;
    juce::Label snapLabel { {}, "Snap" };
    std::unique_ptr<TimelineRuler> ruler;
    juce::Viewport viewport;
    juce::Component rowsHolder;
    juce::OwnedArray<TrackRow> rows;
    std::unique_ptr<PlayheadOverlay> playhead;
    juce::ScrollBar hScroll { false };
    int dropHighlightY = -1;
    int timerTicks = 0;

    void rebuildRows();
    void songAboutToClose() override;
    void layoutRows();
    void updateScrollBar();
    juce::Rectangle<int> getLanesArea() const;
    TrackRow* rowAtScreenPos (juce::Point<int>) const;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void handleAsyncUpdate() override;
    void scrollBarMoved (juce::ScrollBar*, double newRangeStart) override;

    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override;
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override;
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override;
};
