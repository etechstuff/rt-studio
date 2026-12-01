#pragma once

#include "Session.h"
#include "SnapBox.h"

//==============================================================================
/** Shared horizontal view for everything in the editor (tempo lane, ruler, track). */
struct SeqView : public juce::ChangeBroadcaster
{
    double pixelsPerBeat = 40.0, scrollBeats = 0.0;
    int leftInset = 64;

    double beatToX (double b) const    { return leftInset + (b - scrollBeats) * pixelsPerBeat; }
    double xToBeat (double x) const    { return (x - leftInset) / pixelsPerBeat + scrollBeats; }
    void changed()                     { sendChangeMessage(); }
};

class TempoLane;
class SeqRuler;
class PianoRollBody;
class PianoRollToolbar;
class AudioTrackBody;
class AudioToolbar;

//==============================================================================
/** The edit window (DP's Sequence Editor idea): the whole selected track across the song,
    with a tempo lane on top. MIDI tracks show a piano roll over all their parts; audio
    tracks show their regions to move, trim, split and fade. */
class SequenceEditor : public juce::Component,
                       private juce::ChangeListener,
                       private juce::ScrollBar::Listener,
                       private juce::Timer,
                       private Session::Listener
{
public:
    explicit SequenceEditor (Session&);
    ~SequenceEditor() override;

    /** Shows a track (and scrolls to a part if one is given). */
    void showTrack (te::AudioTrack*, te::Clip* scrollTo = nullptr);
    te::AudioTrack* getTrack() const          { return track.get(); }

    /** For the self-test: "piano roll", "audio" or "none". */
    juce::String getContentKind() const;
    /** For the self-test: quantize every note on the shown MIDI track (one undo step). */
    void quantizeWholeTrack (double gridBeats);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    void zoom (double factor);
    void zoomToFit();

    std::function<void()> onClose;

private:
    Session& session;
    SeqView view;
    te::AudioTrack::Ptr track;
    te::Clip::Ptr pendingScroll;

    juce::ComboBox trackBox;
    juce::Label trackLabel { {}, "Track" };
    juce::TextButton zoomIn { "+" }, zoomOut { "-" }, fitButton { "Fit" }, closeButton { "Close" };
    juce::ToggleButton followButton { "Follow selection" };
    SnapBox snapBox { session };

    std::unique_ptr<TempoLane> tempoLane;
    std::unique_ptr<SeqRuler> ruler;
    std::unique_ptr<juce::Component> toolbar, body;
    juce::ScrollBar hScroll { false };
    juce::Array<te::AudioTrack*> trackList;

    void rebuildTrackList();
    void rebuildContent();
    void updateScrollBar();
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void scrollBarMoved (juce::ScrollBar*, double) override;
    void timerCallback() override;
    void songAboutToClose() override;
};
