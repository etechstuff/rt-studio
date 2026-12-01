#include "SequenceEditor.h"
#include "MidiTools.h"

//==============================================================================
static void drawBeatGrid (juce::Graphics& g, te::Edit& edit, const SeqView& v, juce::Rectangle<int> area,
                          double gridBeats, juce::Colour bar, juce::Colour beat, juce::Colour sub)
{
    const int beatsPerBar = juce::jmax (1, edit.tempoSequence.getTimeSig (0)->numerator.get());
    const double first = std::floor (juce::jmax (0.0, v.xToBeat (area.getX())) / gridBeats) * gridBeats;
    const double last = v.xToBeat (area.getRight());

    for (double b = first; b <= last; b += gridBeats)
    {
        const bool isBar = std::abs (std::fmod (b, (double) beatsPerBar)) < 1e-6;
        const bool isBeat = std::abs (b - std::round (b)) < 1e-6;

        if (gridBeats * v.pixelsPerBeat < 6.0 && ! isBeat)
            continue;

        if (! isBar && v.pixelsPerBeat < 6.0)
            continue;

        g.setColour (isBar ? bar : isBeat ? beat : sub);
        g.fillRect ((float) v.beatToX (b), (float) area.getY(), isBar ? 1.5f : 1.0f, (float) area.getHeight());
    }
}

static void drawPlayhead (juce::Graphics& g, te::Edit& edit, const SeqView& v, juce::Rectangle<int> area)
{
    auto& t = edit.getTransport();
    const float x = (float) v.beatToX (edit.tempoSequence.toBeats (t.getPosition()).inBeats());

    if (x >= (float) area.getX() && x <= (float) area.getRight())
    {
        g.setColour (t.isRecording() ? Theme::record : juce::Colour (0xffd04a2a));
        g.fillRect (x - 0.5f, (float) area.getY(), 2.0f, (float) area.getHeight());
    }
}

//==============================================================================
/** Conductor/tempo lane: the song's tempo over time. Drag a point up/down to change it,
    double-click to add a tempo change, right-click a change to remove it. */
class TempoLane : public juce::Component, public juce::SettableTooltipClient
{
public:
    TempoLane (Session& s, SeqView& v) : session (s), view (v)
    {
        setTooltip ("Tempo. Drag a point up/down to change it (Shift = fine), drag sideways to move it. "
                    "Double-click to add a tempo change, right-click one to remove it.");
    }

    void paint (juce::Graphics& g) override
    {
        auto& edit = *session.getEdit();
        auto& ts = edit.tempoSequence;
        auto r = getLocalBounds();

        g.fillAll (juce::Colour (0xffe9e7e1));
        g.setColour (Theme::panel);
        g.fillRect (r.removeFromLeft (view.leftInset));
        g.setColour (Theme::text);
        g.setFont (Theme::font (Theme::fontSmall, true));
        g.drawText ("TEMPO", juce::Rectangle<int> (0, 0, view.leftInset, getHeight()), juce::Justification::centred);

        drawBeatGrid (g, edit, view, r, 1.0, juce::Colour (0xffc4c1b8), juce::Colour (0xffdcd9d2), juce::Colour (0xffdcd9d2));

        auto range = getRange();
        const auto& tempos = ts.getTempos();
        juce::Path p;

        for (int i = 0; i < tempos.size(); ++i)
        {
            const double startBeat = tempos[i]->getStartBeat().inBeats();
            const double endBeat = i + 1 < tempos.size() ? tempos[i + 1]->getStartBeat().inBeats() : view.xToBeat (getWidth()) + 1.0;
            const float y = bpmToY (tempos[i]->getBpm(), range);
            const float x1 = (float) juce::jmax ((double) view.leftInset, view.beatToX (startBeat));
            const float x2 = (float) view.beatToX (endBeat);

            if (i == 0) p.startNewSubPath (x1, y);
            else        p.lineTo (x1, y);

            p.lineTo (x2, y);
        }

        g.setColour (Theme::accent.darker (0.3f));
        g.strokePath (p, juce::PathStrokeType (2.2f));

        for (int i = 0; i < tempos.size(); ++i)
        {
            const float x = (float) view.beatToX (tempos[i]->getStartBeat().inBeats());

            if (x < view.leftInset - 4 || x > getWidth())
                continue;

            const float y = bpmToY (tempos[i]->getBpm(), range);
            g.setColour (i == dragIndex ? Theme::record : Theme::accent.darker (0.4f));
            g.fillEllipse (x - 5.0f, y - 5.0f, 10.0f, 10.0f);
            g.setColour (juce::Colours::black.withAlpha (0.8f));
            g.setFont (Theme::font (Theme::fontSmall, true));
            g.drawText (juce::String (tempos[i]->getBpm(), 1), (int) x + 7, (int) y - (y > getHeight() / 2 ? 18 : -2), 70, 16,
                        juce::Justification::centredLeft);
        }

        drawPlayhead (g, edit, view, r);
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRect (0, getHeight() - 1, getWidth(), 1);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        auto& edit = *session.getEdit();
        dragIndex = pointAt (e.getPosition());

        if (e.mods.isPopupMenu())
        {
            if (dragIndex > 0)
            {
                edit.getUndoManager().beginNewTransaction ("Remove Tempo Change");
                edit.tempoSequence.removeTempo (dragIndex, false);
            }

            dragIndex = -1;
            repaint();
            return;
        }

        if (dragIndex >= 0)
        {
            edit.getUndoManager().beginNewTransaction ("Change Tempo");
            auto t = edit.tempoSequence.getTempo (dragIndex);
            startBpm = t->getBpm();
            startBeat = t->getStartBeat().inBeats();
            startRange = getRange();
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragIndex < 0)
            return;

        auto& ts = session.getEdit()->tempoSequence;
        auto t = ts.getTempo (dragIndex);

        if (t == nullptr)
            return;

        // up/down: BPM
        const double perPixel = (startRange.getLength() / (double) juce::jmax (1, getHeight() - 12)) * (e.mods.isShiftDown() ? 0.1 : 1.0);
        double bpm = juce::jlimit (20.0, 300.0, startBpm - e.getDistanceFromDragStartY() * perPixel);
        bpm = std::round (bpm * (e.mods.isShiftDown() ? 100.0 : 10.0)) / (e.mods.isShiftDown() ? 100.0 : 10.0);
        t->setBpm (bpm);

        // sideways: move the change (not the first one), on whole beats
        if (dragIndex > 0 && std::abs (e.getDistanceFromDragStartX()) > 4)
        {
            const double newBeat = juce::jmax (1.0, std::round (startBeat + e.getDistanceFromDragStartX() / view.pixelsPerBeat));
            const auto prev = ts.getTempo (dragIndex - 1)->getStartBeat().inBeats();
            const auto next = dragIndex + 1 < ts.getNumTempos() ? ts.getTempo (dragIndex + 1)->getStartBeat().inBeats() : 1.0e9;

            if (newBeat > prev && newBeat < next)
                t->setStartBeat (te::BeatPosition::fromBeats (newBeat));
        }

        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        dragIndex = -1;
        repaint();
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (e.x < view.leftInset || pointAt (e.getPosition()) >= 0)
            return;

        auto& edit = *session.getEdit();
        auto& ts = edit.tempoSequence;
        const double beat = juce::jmax (1.0, std::round (view.xToBeat (e.x)));
        const double bpm = juce::jlimit (20.0, 300.0, yToBpm ((float) e.y, getRange()));

        edit.getUndoManager().beginNewTransaction ("Add Tempo Change");
        ts.insertTempo (te::BeatPosition::fromBeats (beat), std::round (bpm * 10.0) / 10.0, 0.0f);
        repaint();
    }

private:
    Session& session;
    SeqView& view;
    int dragIndex = -1;
    double startBpm = 120.0, startBeat = 0.0;
    juce::Range<double> startRange;

    juce::Range<double> getRange() const
    {
        if (dragIndex >= 0 && ! startRange.isEmpty())
            return startRange;   // keep the scale still while dragging

        double lo = 1000.0, hi = 0.0;

        for (auto t : session.getEdit()->tempoSequence.getTempos())
        {
            lo = juce::jmin (lo, t->getBpm());
            hi = juce::jmax (hi, t->getBpm());
        }

        return { juce::jmax (10.0, lo - 25.0), hi + 25.0 };
    }

    float bpmToY (double bpm, juce::Range<double> r) const
    {
        const float h = (float) getHeight() - 12.0f;
        return 6.0f + h * (float) (1.0 - (bpm - r.getStart()) / juce::jmax (1.0, r.getLength()));
    }

    double yToBpm (float y, juce::Range<double> r) const
    {
        const float h = (float) getHeight() - 12.0f;
        return r.getStart() + (1.0 - (y - 6.0) / h) * r.getLength();
    }

    int pointAt (juce::Point<int> p) const
    {
        auto range = getRange();
        const auto& tempos = session.getEdit()->tempoSequence.getTempos();

        for (int i = 0; i < tempos.size(); ++i)
        {
            const float x = (float) view.beatToX (tempos[i]->getStartBeat().inBeats());
            const float y = bpmToY (tempos[i]->getBpm(), range);

            if (juce::Point<float> (x, y).getDistanceFrom (p.toFloat()) < 9.0f)
                return i;

            // first tempo: anywhere on its flat line is grabbable
            if (i == 0 && std::abs (y - (float) p.y) < 6.0f
                 && (tempos.size() == 1 || p.x < view.beatToX (tempos[1]->getStartBeat().inBeats())))
                return 0;
        }

        return -1;
    }
};

//==============================================================================
class SeqRuler : public juce::Component
{
public:
    SeqRuler (Session& s, SeqView& v) : session (s), view (v) {}

    void paint (juce::Graphics& g) override
    {
        auto& edit = *session.getEdit();
        g.fillAll (Theme::panel);
        auto r = getLocalBounds().withTrimmedLeft (view.leftInset);
        drawBeatGrid (g, edit, view, r.withTrimmedTop (getHeight() / 2), 1.0, Theme::text.withAlpha (0.7f), Theme::text.withAlpha (0.25f), {});

        const int bpb = juce::jmax (1, edit.tempoSequence.getTimeSig (0)->numerator.get());
        int step = 1;
        while (view.pixelsPerBeat * bpb * step < 34.0) step *= 2;

        g.setColour (Theme::text);
        g.setFont (Theme::font (Theme::fontSmall, true));

        for (int bar = juce::jmax (0, (int) (view.xToBeat (view.leftInset) / bpb)); bar <= (int) (view.xToBeat (getWidth()) / bpb) + 1; ++bar)
            if (bar % step == 0)
                g.drawText (juce::String (bar + 1), (int) view.beatToX (bar * (double) bpb) + 3, 0, 40, getHeight() / 2 + 2,
                            juce::Justification::centredLeft);

        drawPlayhead (g, edit, view, r);
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillRect (0, getHeight() - 1, getWidth(), 1);
    }

    void mouseDown (const juce::MouseEvent& e) override   { setPos (e); }
    void mouseDrag (const juce::MouseEvent& e) override   { setPos (e); }

private:
    Session& session;
    SeqView& view;

    void setPos (const juce::MouseEvent& e)
    {
        if (e.x < view.leftInset)
            return;

        auto& edit = *session.getEdit();
        auto t = edit.tempoSequence.toTime (te::BeatPosition::fromBeats (juce::jmax (0.0, view.xToBeat (e.x))));
        edit.getTransport().setPosition (e.mods.isAltDown() ? t : session.snapTime (t));
    }
};

//==============================================================================
//  MIDI: one piano roll over every part on the track
//==============================================================================
static bool isBlackKey (int note)
{
    const int n = note % 12;
    return n == 1 || n == 3 || n == 6 || n == 8 || n == 10;
}

class PianoRollBody : public juce::Component,
                      private juce::ValueTree::Listener,
                      private juce::AsyncUpdater
{
public:
    PianoRollBody (Session& s, te::AudioTrack::Ptr t, SeqView& v) : session (s), track (std::move (t)), view (v)
    {
        setWantsKeyboardFocus (true);
        track->state.addListener (this);
    }

    ~PianoRollBody() override
    {
        track->state.removeListener (this);
        track->turnOffGuideNotes();
    }

    double gridBeats = 0.25;
    std::function<void()> onSelectionChanged;

    juce::Array<te::MidiClip*> getParts() const
    {
        juce::Array<te::MidiClip*> parts;

        for (auto c : track->getClips())
            if (auto mc = dynamic_cast<te::MidiClip*> (c))
                parts.add (mc);

        return parts;
    }

    /** Runs a MIDI tool on the selected notes, or on every note if none are selected. One undo step. */
    void runTool (const juce::String& name, std::function<void (te::MidiClip&, const juce::Array<te::MidiNote*>&)> fn)
    {
        MidiTools::ScopedBatch batch (track->edit.getUndoManager(), name);
        const bool anySelected = ! selected.isEmpty();

        for (auto mc : getParts())
        {
            juce::Array<te::MidiNote*> notes;

            for (auto n : mc->getSequence().getNotes())
                if (selected.contains (n->state))
                    notes.add (n);

            if (anySelected && notes.isEmpty())
                continue;

            fn (*mc, notes);
        }

        repaint();
    }

    void selectAll()
    {
        selected.clear();

        for (auto mc : getParts())
            for (auto n : mc->getSequence().getNotes())
                selected.add (n->state);

        repaint();
    }

    void deleteSelected()
    {
        auto um = &track->edit.getUndoManager();
        um->beginNewTransaction ("Delete Notes");

        for (auto mc : getParts())
            for (int i = mc->getSequence().getNumNotes(); --i >= 0;)
                if (auto n = mc->getSequence().getNote (i); selected.contains (n->state))
                    mc->getSequence().removeNote (*n, um);

        selected.clear();
        repaint();
    }

    void fitNotes()
    {
        int lo = 127, hi = 0;

        for (auto mc : getParts())
            for (auto n : mc->getSequence().getNotes())
            {
                lo = juce::jmin (lo, n->getNoteNumber());
                hi = juce::jmax (hi, n->getNoteNumber());
            }

        if (lo > hi) { lo = 48; hi = 72; }

        const float gridH = (float) getGridArea().getHeight();

        if (gridH > 40.0f)
            rowHeight = juce::jlimit (8.0f, 18.0f, gridH / (float) (hi - lo + 5));

        const int visible = (int) (gridH / rowHeight);
        topNote = juce::jlimit (12, 127, juce::jmax (hi + 2, (lo + hi) / 2 + visible / 2));
        repaint();
    }

    //==============================================================================
    void paint (juce::Graphics& g) override
    {
        auto grid = getGridArea();
        auto& edit = track->edit;

        // Rows (light, DP-style)
        {
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (grid);
            g.fillAll (juce::Colour (0xffd9d7d1));   // outside any part

            for (auto mc : getParts())
            {
                auto x1 = (float) view.beatToX (mc->getStartBeat().inBeats());
                auto x2 = (float) view.beatToX (mc->getEndBeat().inBeats());
                g.setColour (juce::Colour (0xfff7f6f2));
                g.fillRect (x1, (float) grid.getY(), x2 - x1, (float) grid.getHeight());
            }

            for (int n = topNote; n >= 0 && noteToY (n) < (float) grid.getBottom(); --n)
            {
                auto y = noteToY (n);

                if (isBlackKey (n))
                {
                    g.setColour (juce::Colours::black.withAlpha (0.05f));
                    g.fillRect ((float) grid.getX(), y, (float) grid.getWidth(), rowHeight);
                }

                if (n % 12 == 0)
                {
                    g.setColour (juce::Colours::black.withAlpha (0.18f));
                    g.fillRect ((float) grid.getX(), y + rowHeight - 1.0f, (float) grid.getWidth(), 1.0f);
                }
            }

            drawBeatGrid (g, edit, view, grid, gridBeats, juce::Colour (0xffa9a69d), juce::Colour (0xffc9c6be), juce::Colour (0xffe1dfd9));

            // part edges + names
            for (auto mc : getParts())
            {
                auto x1 = (float) view.beatToX (mc->getStartBeat().inBeats());
                auto x2 = (float) view.beatToX (mc->getEndBeat().inBeats());
                g.setColour (track->getColour().withAlpha (0.8f));
                g.fillRect (x1, (float) grid.getY(), 2.0f, (float) grid.getHeight());
                g.fillRect (x2 - 1.0f, (float) grid.getY(), 1.0f, (float) grid.getHeight());
                g.setColour (juce::Colours::black.withAlpha (0.55f));
                g.setFont (Theme::font (Theme::fontSmall, true));
                g.drawText (mc->getName(), (int) x1 + 5, grid.getY() + 2, (int) juce::jmax (20.0f, x2 - x1 - 8), 16, juce::Justification::centredLeft);
            }

            // notes
            auto col = track->getColour();

            for (auto mc : getParts())
            {
                for (auto n : mc->getSequence().getNotes())
                {
                    auto r = getNoteRect (*mc, *n);

                    if (! r.intersects (grid.toFloat()))
                        continue;

                    const bool sel = selected.contains (n->state);
                    const float vel = (float) n->getVelocity() / 127.0f;
                    g.setColour (sel ? Theme::selection : col.withMultipliedBrightness (0.55f + 0.45f * vel).withMultipliedSaturation (1.2f));
                    g.fillRoundedRectangle (r.reduced (0.0f, 1.0f), 2.5f);
                    g.setColour (juce::Colours::black.withAlpha (0.75f));
                    g.drawRoundedRectangle (r.reduced (0.0f, 1.0f), 2.5f, 1.0f);

                    if (r.getWidth() > 34 && rowHeight >= 12)
                    {
                        g.setFont (Theme::font (rowHeight - 4.0f, true));
                        g.drawText (juce::MidiMessage::getMidiNoteName (n->getNoteNumber(), true, true, 3),
                                    r.reduced (4.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, false);
                    }
                }
            }

            if (dragMode == DragMode::rubberBand && ! rubberBand.isEmpty())
            {
                g.setColour (Theme::selection.withAlpha (0.2f));
                g.fillRect (rubberBand);
                g.setColour (Theme::accent.darker());
                g.drawRect (rubberBand, 1);
            }

            drawPlayhead (g, edit, view, grid);
        }

        // Keyboard
        auto kb = getKeyboardArea();
        {
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (kb);
            g.fillAll (juce::Colour (0xffe9e4d8));

            for (int n = topNote; n >= 0 && noteToY (n) < (float) kb.getBottom(); --n)
            {
                auto y = noteToY (n);
                auto row = juce::Rectangle<float> ((float) kb.getX(), y, (float) kb.getWidth(), rowHeight);

                if (isBlackKey (n))
                {
                    g.setColour (juce::Colour (0xff1a1a1a));
                    g.fillRect (row.withWidth (row.getWidth() * 0.62f));
                }

                g.setColour (juce::Colours::black.withAlpha (0.25f));
                g.fillRect (row.getX(), row.getBottom() - 0.5f, row.getWidth(), 0.5f);

                if (n % 12 == 0)
                {
                    g.setColour (juce::Colours::black);
                    g.setFont (Theme::font (juce::jmin (Theme::fontSmall, rowHeight - 2.0f), true));
                    g.drawText (juce::MidiMessage::getMidiNoteName (n, true, true, 3), row.reduced (3.0f, 0.0f).toNearestInt(),
                                juce::Justification::centredRight, false);
                }
            }
        }

        // Velocity lane
        auto va = getVelocityArea();
        g.setColour (juce::Colour (0xffeceae4));
        g.fillRect (va);
        g.setColour (Theme::panel);
        g.fillRect (juce::Rectangle<int> (0, va.getY(), view.leftInset, va.getHeight()));
        g.setColour (Theme::text);
        g.setFont (Theme::font (Theme::fontSmall, true));
        g.drawText ("VEL", juce::Rectangle<int> (0, va.getY(), view.leftInset, va.getHeight()), juce::Justification::centred);
        g.setColour (juce::Colours::black.withAlpha (0.3f));
        g.fillRect (va.getX(), va.getY(), va.getWidth(), 1);

        {
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (va);
            auto inner = va.reduced (0, 6);

            for (auto mc : getParts())
                for (auto n : mc->getSequence().getNotes())
                {
                    auto x = (float) view.beatToX (editBeat (*mc, *n));
                    auto h = (float) inner.getHeight() * (float) n->getVelocity() / 127.0f;
                    g.setColour (selected.contains (n->state) ? Theme::accent : track->getColour().darker (0.2f));
                    g.fillRect (x, (float) inner.getBottom() - h, 4.0f, h);
                    g.fillEllipse (x - 2.0f, (float) inner.getBottom() - h - 3.0f, 8.0f, 6.0f);
                }
        }
    }

    void resized() override
    {
        if (! hasFitted && getGridArea().getHeight() > 40)
        {
            hasFitted = true;
            fitNotes();
        }
    }

    //==============================================================================
    void mouseMove (const juce::MouseEvent& e) override
    {
        if (getGridArea().contains (e.getPosition()))
        {
            bool edge = false;
            auto ref = noteAt (e.getPosition(), edge);
            setMouseCursor (ref.note != nullptr ? (edge ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::DraggingHandCursor)
                                                : juce::MouseCursor::NormalCursor);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        grabKeyboardFocus();
        dragStart = e.getPosition();
        dragMode = DragMode::none;
        lastPreview = -1;

        if (getKeyboardArea().contains (e.getPosition()))
        {
            dragMode = DragMode::keyboard;
            preview (yToNote ((float) e.y));
            return;
        }

        if (getVelocityArea().contains (e.getPosition()))
        {
            dragMode = DragMode::velocity;
            track->edit.getUndoManager().beginNewTransaction ("Velocity");
            mouseDrag (e);
            return;
        }

        if (! getGridArea().contains (e.getPosition()))
            return;

        bool edge = false;
        auto ref = noteAt (e.getPosition(), edge);

        if (ref.note != nullptr)
        {
            if (e.mods.isShiftDown() || e.mods.isCommandDown())
            {
                if (selected.contains (ref.note->state)) selected.removeFirstMatchingValue (ref.note->state);
                else                                     selected.add (ref.note->state);
            }
            else if (! selected.contains (ref.note->state))
            {
                selected.clear();
                selected.add (ref.note->state);
            }

            dragMode = edge ? DragMode::resize : DragMode::move;
            dragNotes.clear();
            dragNotes.add (makeDragNote (*ref.clip, *ref.note));   // anchor first

            for (auto mc : getParts())
                for (auto n : mc->getSequence().getNotes())
                    if (n != ref.note && selected.contains (n->state))
                        dragNotes.add (makeDragNote (*mc, *n));

            track->edit.getUndoManager().beginNewTransaction (edge ? "Resize Notes" : "Move Notes");
            preview (ref.note->getNoteNumber(), ref.note->getVelocity());
        }
        else
        {
            if (! (e.mods.isShiftDown() || e.mods.isCommandDown()))
                selected.clear();

            dragMode = DragMode::rubberBand;
            rubberBand = {};
        }

        if (onSelectionChanged) onSelectionChanged();
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        auto um = &track->edit.getUndoManager();

        switch (dragMode)
        {
            case DragMode::keyboard:
                preview (yToNote ((float) e.y));
                break;

            case DragMode::velocity:
            {
                auto inner = getVelocityArea().reduced (0, 6);
                const int vel = juce::jlimit (1, 127, juce::roundToInt (127.0f * (float) (inner.getBottom() - e.y) / (float) inner.getHeight()));

                for (auto mc : getParts())
                    for (auto n : mc->getSequence().getNotes())
                        if (std::abs (view.beatToX (editBeat (*mc, *n)) + 2.0 - e.x) <= 5.0
                             && (selected.isEmpty() || selected.contains (n->state)))
                            n->setVelocity (vel, um);
                break;
            }

            case DragMode::move:
            case DragMode::resize:
            {
                if (dragNotes.isEmpty())
                    break;

                auto& anchor = dragNotes.getReference (0);
                const double raw = e.getDistanceFromDragStartX() / view.pixelsPerBeat;

                if (dragMode == DragMode::move)
                {
                    const double delta = snap (anchor.editStart + raw) - anchor.editStart;
                    const int dp = -juce::roundToInt (e.getDistanceFromDragStartY() / rowHeight);

                    for (auto& d : dragNotes)
                        if (auto n = findNote (d))
                        {
                            const double newContent = juce::jmax (0.0, d.editStart + delta - d.clip->getContentStartBeat().inBeats());
                            n->setStartAndLength (te::BeatPosition::fromBeats (newContent), te::BeatDuration::fromBeats (d.length), um);
                            n->setNoteNumber (juce::jlimit (0, 127, d.pitch + dp), um);
                        }

                    preview (juce::jlimit (0, 127, anchor.pitch + dp));
                }
                else
                {
                    const double minLen = e.mods.isAltDown() ? 1.0 / 64.0 : gridBeats;
                    const double newEnd = snap (anchor.editStart + anchor.length + raw);
                    const double lengthDelta = juce::jmax (minLen, newEnd - anchor.editStart) - anchor.length;

                    for (auto& d : dragNotes)
                        if (auto n = findNote (d))
                            n->setStartAndLength (n->getStartBeat(), te::BeatDuration::fromBeats (juce::jmax (minLen, d.length + lengthDelta)), um);
                }
                break;
            }

            case DragMode::rubberBand:
                rubberBand = juce::Rectangle<int> (dragStart, e.getPosition()).getIntersection (getGridArea());
                break;

            case DragMode::none:
                break;
        }

        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragMode == DragMode::rubberBand && ! rubberBand.isEmpty())
        {
            for (auto mc : getParts())
                for (auto n : mc->getSequence().getNotes())
                    if (getNoteRect (*mc, *n).intersects (rubberBand.toFloat()))
                        selected.addIfNotAlreadyThere (n->state);

            if (onSelectionChanged) onSelectionChanged();
        }

        track->turnOffGuideNotes();
        dragMode = DragMode::none;
        rubberBand = {};
        dragNotes.clear();
        repaint();
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (! getGridArea().contains (e.getPosition()))
            return;

        auto um = &track->edit.getUndoManager();
        bool edge = false;
        auto ref = noteAt (e.getPosition(), edge);

        if (ref.note != nullptr)
        {
            um->beginNewTransaction ("Delete Note");
            selected.removeFirstMatchingValue (ref.note->state);
            ref.clip->getSequence().removeNote (*ref.note, um);
            repaint();
            return;
        }

        const double beat = std::floor (view.xToBeat (e.x) / gridBeats) * gridBeats;
        const int pitch = yToNote ((float) e.y);
        auto& ts = track->edit.tempoSequence;

        // Inside a part? Otherwise make a new one-bar part there.
        te::MidiClip* part = nullptr;

        for (auto mc : getParts())
            if (beat >= mc->getStartBeat().inBeats() && beat < mc->getEndBeat().inBeats())
                part = mc;

        if (part == nullptr)
        {
            auto bb = ts.toBarsAndBeats (ts.toTime (te::BeatPosition::fromBeats (juce::jmax (0.0, beat))));
            auto start = ts.toTime (te::tempo::BarsAndBeats { bb.bars, {} });
            auto end = ts.toTime (te::tempo::BarsAndBeats { bb.bars + 1, {} });
            part = session.createEmptyMidiClip (*track, { start, end });
        }
        else
        {
            um->beginNewTransaction ("Add Note");
        }

        if (part == nullptr)
            return;

        const double content = beat - part->getContentStartBeat().inBeats();

        if (auto n = part->getSequence().addNote (pitch, te::BeatPosition::fromBeats (juce::jmax (0.0, content)),
                                                  te::BeatDuration::fromBeats (gridBeats), 100, 0, um))
        {
            selected.clear();
            selected.add (n->state);
        }

        lastPreview = -1;
        preview (pitch);
        repaint();
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (e.mods.isAltDown())
        {
            rowHeight = juce::jlimit (8.0f, 32.0f, rowHeight + (w.deltaY > 0 ? 1.5f : -1.5f));
            repaint();
        }
        else if (! (e.mods.isCommandDown() || e.mods.isCtrlDown() || e.mods.isShiftDown()) && std::abs (w.deltaY) >= std::abs (w.deltaX))
        {
            topNote = juce::jlimit (20, 127, topNote + (w.deltaY > 0 ? 3 : -3));
            repaint();
        }
        else
        {
            Component::mouseWheelMove (e, w);   // the editor handles zoom / sideways scroll
        }
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey)
        {
            deleteSelected();
            return true;
        }

        if (k == juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0))
        {
            selectAll();
            return true;
        }

        if (k.getKeyCode() == juce::KeyPress::upKey || k.getKeyCode() == juce::KeyPress::downKey)
        {
            const int amount = (k.getModifiers().isShiftDown() ? 12 : 1) * (k.getKeyCode() == juce::KeyPress::upKey ? 1 : -1);
            runTool ("Transpose", [amount] (te::MidiClip& c, auto& n) { MidiTools::transpose (c, amount, n); });
            return true;
        }

        if ((k.getKeyCode() == juce::KeyPress::leftKey || k.getKeyCode() == juce::KeyPress::rightKey) && ! selected.isEmpty())
        {
            const double d = gridBeats * (k.getKeyCode() == juce::KeyPress::rightKey ? 1.0 : -1.0);
            auto um = &track->edit.getUndoManager();
            um->beginNewTransaction ("Nudge");

            for (auto mc : getParts())
                for (auto n : mc->getSequence().getNotes())
                    if (selected.contains (n->state))
                        n->setStartAndLength (te::BeatPosition::fromBeats (juce::jmax (0.0, n->getStartBeat().inBeats() + d)), n->getLengthBeats(), um);

            repaint();
            return true;
        }

        return false;
    }

    static constexpr int velocityHeight = 80;

private:
    Session& session;
    te::AudioTrack::Ptr track;
    SeqView& view;
    float rowHeight = 14.0f;
    int topNote = 84, lastPreview = -1;
    bool hasFitted = false;

    enum class DragMode { none, move, resize, rubberBand, velocity, keyboard };
    DragMode dragMode = DragMode::none;
    juce::Array<juce::ValueTree> selected;
    juce::Point<int> dragStart;
    juce::Rectangle<int> rubberBand;

    struct NoteRef { te::MidiClip* clip = nullptr; te::MidiNote* note = nullptr; };
    struct DragNote { te::MidiClip* clip; juce::ValueTree state; double editStart, length; int pitch; };
    juce::Array<DragNote> dragNotes;

    juce::Rectangle<int> getGridArea() const      { return getLocalBounds().withTrimmedLeft (view.leftInset).withTrimmedBottom (velocityHeight); }
    juce::Rectangle<int> getVelocityArea() const  { return getLocalBounds().removeFromBottom (velocityHeight).withTrimmedLeft (view.leftInset); }
    juce::Rectangle<int> getKeyboardArea() const  { return getLocalBounds().withTrimmedBottom (velocityHeight).removeFromLeft (view.leftInset); }

    static double editBeat (te::MidiClip& mc, te::MidiNote& n)   { return mc.getContentStartBeat().inBeats() + n.getStartBeat().inBeats(); }

    float noteToY (int note) const   { return (float) getGridArea().getY() + (float) (topNote - note) * rowHeight; }
    int yToNote (float y) const      { return juce::jlimit (0, 127, topNote - (int) std::floor ((y - (float) getGridArea().getY()) / rowHeight)); }

    double snap (double beat) const
    {
        // Snap Off (or Option held) = free; otherwise notes land on the piano roll's Grid.
        if (juce::ModifierKeys::getCurrentModifiers().isAltDown() || session.getSnapBeats() <= 0.0)
            return beat;

        return std::round (beat / gridBeats) * gridBeats;
    }

    juce::Rectangle<float> getNoteRect (te::MidiClip& mc, te::MidiNote& n) const
    {
        const double b = editBeat (mc, n);
        auto x1 = (float) view.beatToX (b);
        auto x2 = (float) view.beatToX (b + n.getLengthBeats().inBeats());
        return { x1, noteToY (n.getNoteNumber()), juce::jmax (3.0f, x2 - x1), rowHeight };
    }

    NoteRef noteAt (juce::Point<int> p, bool& onRightEdge) const
    {
        onRightEdge = false;

        for (auto mc : getParts())
        {
            auto& notes = mc->getSequence().getNotes();

            for (int i = notes.size(); --i >= 0;)
            {
                auto r = getNoteRect (*mc, *notes[i]);

                if (r.contains (p.toFloat()))
                {
                    onRightEdge = p.x > r.getRight() - juce::jmin (8.0f, r.getWidth() * 0.35f);
                    return { mc, notes[i] };
                }
            }
        }

        return {};
    }

    DragNote makeDragNote (te::MidiClip& mc, te::MidiNote& n)
    {
        return { &mc, n.state, editBeat (mc, n), n.getLengthBeats().inBeats(), n.getNoteNumber() };
    }

    te::MidiNote* findNote (const DragNote& d) const
    {
        for (auto n : d.clip->getSequence().getNotes())
            if (n->state == d.state)
                return n;

        return nullptr;
    }

    void preview (int note, int velocity = 100)
    {
        if (note == lastPreview)
            return;

        lastPreview = note;
        track->playGuideNote (note, te::MidiChannel (1), juce::jlimit (1, 127, velocity), true, true, true);
    }

    void handleAsyncUpdate() override   { repaint(); }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override             { triggerAsyncUpdate(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override      { triggerAsyncUpdate(); }
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override { triggerAsyncUpdate(); }
};

//==============================================================================
class PianoRollToolbar : public juce::Component
{
public:
    PianoRollToolbar (Session& s, PianoRollBody& b) : session (s), body (b)
    {
        for (auto& g : MidiTools::getGridChoices())
            gridBox.addItem ("Grid " + g.name, gridBox.getNumItems() + 1);

        gridBox.setSelectedId (4, juce::dontSendNotification);
        gridBox.setTooltip ("Grid for drawing, moving and quantizing notes");
        gridBox.onChange = [this] { body.gridBeats = getGrid(); body.repaint(); };

        auto setupSlider = [this] (juce::Slider& sl, double lo, double hi, double v, const juce::String& tip)
        {
            sl.setSliderStyle (juce::Slider::LinearHorizontal);
            sl.setTextBoxStyle (juce::Slider::TextBoxRight, false, 50, 22);
            sl.setRange (lo, hi, 1.0);
            sl.setValue (v, juce::dontSendNotification);
            sl.setTextValueSuffix ("%");
            sl.setTooltip (tip);
            addAndMakeVisible (sl);
        };

        setupSlider (strength, 0, 100, 100, "Quantize strength: 100% snaps fully, lower keeps some of the feel");
        setupSlider (swingAmount, 50, 75, 50, "Swing: 50% straight, 58-62% light funk swing, 66% triplet feel");

        for (auto [l, t] : { std::pair { &strengthLabel, "Strength" }, std::pair { &swingLabel, "Swing" } })
        {
            l->setText (t, juce::dontSendNotification);
            l->setFont (Theme::font (Theme::fontSmall));
            l->setJustificationType (juce::Justification::centredRight);
            addAndMakeVisible (l);
        }

        quantize.setTooltip ("Quantize the selected notes (or all notes on the track) with strength and swing");
        quantize.onClick = [this]
        {
            body.runTool ("Quantize", [this] (te::MidiClip& c, auto& n)
            {
                MidiTools::quantise (c, getGrid(), (float) strength.getValue() / 100.0f, (float) swingAmount.getValue(), false, n);
            });
        };
        swing.onClick = [this] { body.runTool ("Swing", [this] (te::MidiClip& c, auto& n) { MidiTools::swing (c, getGrid(), (float) swingAmount.getValue(), n); }); };
        humanize.onClick = [this] { body.runTool ("Humanize", [] (te::MidiClip& c, auto& n) { MidiTools::humanise (c, 0.02, 6, n); }); };
        legato.onClick = [this] { body.runTool ("Legato", [] (te::MidiClip& c, auto& n) { MidiTools::legato (c, n); }); };
        octDown.onClick = [this] { body.runTool ("Transpose", [] (te::MidiClip& c, auto& n) { MidiTools::transpose (c, -12, n); }); };
        down.onClick = [this] { body.runTool ("Transpose", [] (te::MidiClip& c, auto& n) { MidiTools::transpose (c, -1, n); }); };
        up.onClick = [this] { body.runTool ("Transpose", [] (te::MidiClip& c, auto& n) { MidiTools::transpose (c, 1, n); }); };
        octUp.onClick = [this] { body.runTool ("Transpose", [] (te::MidiClip& c, auto& n) { MidiTools::transpose (c, 12, n); }); };
        velDown.onClick = [this] { body.runTool ("Velocity", [] (te::MidiClip& c, auto& n) { MidiTools::changeVelocity (c, 100.0f, -8, n); }); };
        velUp.onClick = [this] { body.runTool ("Velocity", [] (te::MidiClip& c, auto& n) { MidiTools::changeVelocity (c, 100.0f, 8, n); }); };
        swing.setTooltip ("Push only the off-beat notes late by the swing amount");
        humanize.setTooltip ("Small random timing and velocity changes for a played feel");
        legato.setTooltip ("Stretch each note up to the next one");

        liveBox.addItem ("Live Q: Off", 1);
        liveBox.addItem ("Live Q: 1/4", 2);
        liveBox.addItem ("Live Q: 1/8", 3);
        liveBox.addItem ("Live Q: 1/8 T", 4);
        liveBox.addItem ("Live Q: 1/16", 5);
        liveBox.addItem ("Live Q: 1/16 T", 6);
        liveBox.addItem ("Live Q: 1/32", 7);
        liveBox.setTooltip ("Quantizes the track's parts as they play, without changing the notes");

        static const char* liveTypes[] = { "(none)", "1 beat", "1/2 beat", "1/3 beat", "1/4 beat", "1/6 beat", "1/8 beat" };
        {
            int id = 1;
            if (auto first = body.getParts().getFirst())
                for (int i = 0; i < 7; ++i)
                    if (first->getQuantisation().getType (false) == liveTypes[i])
                        id = i + 1;
            liveBox.setSelectedId (id, juce::dontSendNotification);
        }

        liveBox.onChange = [this]
        {
            te::QuantisationType q;
            q.setType (liveTypes[juce::jlimit (0, 6, liveBox.getSelectedId() - 1)]);
            q.setProportion ((float) strength.getValue() / 100.0f);

            for (auto mc : body.getParts())
                mc->setQuantisation (q);
        };

        for (auto b : { &quantize, &swing, &humanize, &legato, &octDown, &down, &up, &octUp, &velDown, &velUp })
            addAndMakeVisible (b);

        addAndMakeVisible (gridBox);
        addAndMakeVisible (liveBox);
        body.gridBeats = getGrid();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::panel);
        g.setColour (juce::Colours::black.withAlpha (0.4f));
        g.fillRect (0, getHeight() - 1, getWidth(), 1);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 5);
        gridBox.setBounds (r.removeFromLeft (118));
        r.removeFromLeft (10);
        quantize.setBounds (r.removeFromLeft (86));
        strengthLabel.setBounds (r.removeFromLeft (64));
        strength.setBounds (r.removeFromLeft (130));
        swingLabel.setBounds (r.removeFromLeft (46));
        swingAmount.setBounds (r.removeFromLeft (130));
        r.removeFromLeft (4);
        swing.setBounds (r.removeFromLeft (62));
        r.removeFromLeft (8);
        humanize.setBounds (r.removeFromLeft (86));
        r.removeFromLeft (4);
        legato.setBounds (r.removeFromLeft (66));
        r.removeFromLeft (10);

        for (auto b : { &octDown, &down, &up, &octUp })
        {
            b->setBounds (r.removeFromLeft (38));
            r.removeFromLeft (2);
        }

        r.removeFromLeft (8);
        velDown.setBounds (r.removeFromLeft (54));
        r.removeFromLeft (2);
        velUp.setBounds (r.removeFromLeft (54));
        r.removeFromLeft (10);
        liveBox.setBounds (r.removeFromLeft (130));
    }

private:
    Session& session;
    PianoRollBody& body;
    juce::ComboBox gridBox, liveBox;
    juce::Slider strength, swingAmount;
    juce::Label strengthLabel, swingLabel;
    juce::TextButton quantize { "Quantize" }, swing { "Swing" }, humanize { "Humanize" }, legato { "Legato" },
                     octDown { "-12" }, down { "-1" }, up { "+1" }, octUp { "+12" }, velDown { "Vel -" }, velUp { "Vel +" };

    double getGrid() const
    {
        auto& c = MidiTools::getGridChoices();
        return c[juce::jlimit (0, c.size() - 1, gridBox.getSelectedId() - 1)].beats;
    }
};

//==============================================================================
//  Audio: the track's regions, to move, trim, split and fade
//==============================================================================
class AudioTrackBody : public juce::Component,
                       private juce::ValueTree::Listener,
                       private juce::AsyncUpdater
{
public:
    AudioTrackBody (Session& s, te::AudioTrack::Ptr t, SeqView& v) : session (s), track (std::move (t)), view (v)
    {
        track->state.addListener (this);
    }

    ~AudioTrackBody() override    { track->state.removeListener (this); }

    bool scissors = false;
    std::function<void()> onSelectionChanged;

    te::WaveAudioClip* getSelectedRegion() const
    {
        for (auto c : session.getSelectedClips())
            if (c->getTrack() == track.get())
                if (auto wc = dynamic_cast<te::WaveAudioClip*> (c))
                    return wc;

        return nullptr;
    }

    void paint (juce::Graphics& g) override
    {
        auto& edit = track->edit;
        auto lane = getLaneArea();

        g.setColour (juce::Colour (0xfff7f6f2));
        g.fillRect (lane);
        drawBeatGrid (g, edit, view, lane, 1.0, juce::Colour (0xffb9b6ae), juce::Colour (0xffe1dfd9), {});

        // left label
        g.setColour (Theme::panel);
        g.fillRect (getLocalBounds().removeFromLeft (view.leftInset));
        g.setColour (track->getColour());
        g.fillRect (0, 0, 5, getHeight());
        g.setColour (Theme::text);
        g.setFont (Theme::font (Theme::fontSmall, true));
        g.drawFittedText (track->getName(), juce::Rectangle<int> (6, 6, view.leftInset - 8, 40), juce::Justification::centredTop, 3);

        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (lane);

        for (auto c : track->getClips())
            if (auto wc = dynamic_cast<te::WaveAudioClip*> (c))
                drawRegion (g, *wc, lane);

        if (scissors && hoverX >= lane.getX())
        {
            g.setColour (Theme::record);
            g.fillRect ((float) hoverX - 0.5f, (float) lane.getY(), 1.5f, (float) lane.getHeight());
        }

        drawPlayhead (g, edit, view, lane);
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        hoverX = scissors ? (int) view.beatToX (snapBeat (view.xToBeat (e.x), e.mods.isAltDown())) : -1;

        auto hit = hitTestRegion (e.getPosition());
        setMouseCursor (scissors ? juce::MouseCursor::IBeamCursor
                        : hit.part == Part::fadeIn || hit.part == Part::fadeOut || hit.part == Part::left || hit.part == Part::right
                              ? juce::MouseCursor::LeftRightResizeCursor
                              : juce::MouseCursor::NormalCursor);
        repaint();
    }

    void mouseExit (const juce::MouseEvent&) override   { hoverX = -1; repaint(); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        auto hit = hitTestRegion (e.getPosition());
        dragPart = Part::none;

        if (hit.clip == nullptr)
        {
            session.selection.deselectAll();

            if (! scissors && e.x >= view.leftInset)
            {
                auto& edit = track->edit;
                auto t = edit.tempoSequence.toTime (te::BeatPosition::fromBeats (juce::jmax (0.0, view.xToBeat (e.x))));
                edit.getTransport().setPosition (e.mods.isAltDown() ? t : session.snapTime (t));
            }

            if (onSelectionChanged) onSelectionChanged();
            return;
        }

        // Scissors (or Cmd/Ctrl-click): split here.
        if (scissors || e.mods.isCommandDown())
        {
            auto& ts = track->edit.tempoSequence;
            auto at = ts.toTime (te::BeatPosition::fromBeats (snapBeat (view.xToBeat (e.x), e.mods.isAltDown())));

            if (hit.clip->getPosition().time.reduced (te::TimeDuration::fromSeconds (0.01)).contains (at))
            {
                track->edit.getUndoManager().beginNewTransaction ("Split");
                track->splitClip (*hit.clip, at);
            }

            return;
        }

        if (e.mods.isShiftDown())
        {
            // Shift-click: add/remove regions (for Join or Crossfade), no dragging.
            if (session.selection.isSelected (hit.clip)) session.selection.deselect (hit.clip);
            else                                         session.selection.addToSelection (hit.clip);

            if (onSelectionChanged) onSelectionChanged();
            repaint();
            return;
        }

        if (! session.selection.isSelected (hit.clip))
            session.selection.selectOnly (hit.clip);

        dragPart = hit.part;
        dragClip = hit.clip;
        startRange = hit.clip->getEditTimeRange();
        startOffset = hit.clip->getPosition().getOffset();
        startFadeIn = hit.clip->getFadeIn();
        startFadeOut = hit.clip->getFadeOut();
        dragging = false;

        if (onSelectionChanged) onSelectionChanged();
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragClip == nullptr || dragPart == Part::none || ! e.mouseWasDraggedSinceMouseDown())
            return;

        auto& edit = track->edit;
        auto& ts = edit.tempoSequence;

        if (! dragging)
        {
            dragging = true;
            edit.getUndoManager().beginNewTransaction ("Edit Region");
        }

        const double deltaBeats = e.getDistanceFromDragStartX() / view.pixelsPerBeat;
        auto shift = [&] (te::TimePosition t, bool snapIt)
        {
            auto moved = ts.toTime (te::BeatPosition::fromBeats (juce::jmax (0.0, ts.toBeats (t).inBeats() + deltaBeats)));
            return snapIt && ! e.mods.isAltDown() ? session.snapTime (moved) : moved;
        };

        const auto minLen = te::TimeDuration::fromSeconds (0.05);

        switch (dragPart)
        {
            case Part::body:
                dragClip->setStart (shift (startRange.getStart(), true), false, true);
                break;

            case Part::right:
            {
                auto newEnd = shift (startRange.getEnd(), true);
                if (newEnd - startRange.getStart() > minLen)
                    dragClip->setLength (newEnd - startRange.getStart(), true);
                break;
            }

            case Part::left:
            {
                auto newStart = shift (startRange.getStart(), true);
                auto newOffset = startOffset + (newStart - startRange.getStart());

                if (newStart < startRange.getEnd() - minLen && newOffset >= 0s)
                    dragClip->setPosition ({ { newStart, startRange.getEnd() }, newOffset });
                break;
            }

            case Part::fadeIn:
            {
                auto secs = juce::jlimit (0.0, startRange.getLength().inSeconds() * 0.9,
                                          startFadeIn.inSeconds() + (shift (startRange.getStart(), false) - startRange.getStart()).inSeconds());
                dragClip->setFadeIn (te::TimeDuration::fromSeconds (secs));
                break;
            }

            case Part::fadeOut:
            {
                auto secs = juce::jlimit (0.0, startRange.getLength().inSeconds() * 0.9,
                                          startFadeOut.inSeconds() - (shift (startRange.getEnd(), false) - startRange.getEnd()).inSeconds());
                dragClip->setFadeOut (te::TimeDuration::fromSeconds (secs));
                break;
            }

            case Part::none:
                break;
        }

        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        dragging = false;
        dragClip = nullptr;
        dragPart = Part::none;
    }

private:
    Session& session;
    te::AudioTrack::Ptr track;
    SeqView& view;
    std::map<juce::String, std::unique_ptr<te::SmartThumbnail>> thumbs;
    int hoverX = -1;

    enum class Part { none, body, left, right, fadeIn, fadeOut };
    struct Hit { te::WaveAudioClip* clip = nullptr; Part part = Part::none; };

    Part dragPart = Part::none;
    te::WaveAudioClip* dragClip = nullptr;
    te::TimeRange startRange;
    te::TimeDuration startOffset, startFadeIn, startFadeOut;
    bool dragging = false;

    juce::Rectangle<int> getLaneArea() const    { return getLocalBounds().withTrimmedLeft (view.leftInset); }

    double snapBeat (double beat, bool free) const
    {
        if (free) return beat;
        auto t = session.snapTime (track->edit.tempoSequence.toTime (te::BeatPosition::fromBeats (juce::jmax (0.0, beat))));
        return track->edit.tempoSequence.toBeats (t).inBeats();
    }

    juce::Rectangle<float> regionRect (te::WaveAudioClip& c, juce::Rectangle<int> lane) const
    {
        auto& ts = track->edit.tempoSequence;
        auto x1 = (float) view.beatToX (ts.toBeats (c.getPosition().getStart()).inBeats());
        auto x2 = (float) view.beatToX (ts.toBeats (c.getPosition().getEnd()).inBeats());
        return { x1, (float) lane.getY() + 6.0f, juce::jmax (4.0f, x2 - x1), (float) lane.getHeight() - 12.0f };
    }

    float timeToX (te::TimePosition t) const
    {
        return (float) view.beatToX (track->edit.tempoSequence.toBeats (t).inBeats());
    }

    Hit hitTestRegion (juce::Point<int> p) const
    {
        auto lane = getLaneArea();

        for (auto c : track->getClips())
        {
            auto wc = dynamic_cast<te::WaveAudioClip*> (c);

            if (wc == nullptr)
                continue;

            auto r = regionRect (*wc, lane);

            if (! r.contains (p.toFloat()))
                continue;

            const float x = (float) p.x;
            const bool top = (float) p.y < r.getY() + 22.0f;
            const float fi = timeToX (wc->getPosition().getStart() + wc->getFadeIn());
            const float fo = timeToX (wc->getPosition().getEnd() - wc->getFadeOut());

            if (top && std::abs (x - fi) < 7.0f) return { wc, Part::fadeIn };
            if (top && std::abs (x - fo) < 7.0f) return { wc, Part::fadeOut };
            if (x < r.getX() + 7.0f)             return { wc, Part::left };
            if (x > r.getRight() - 7.0f)         return { wc, Part::right };
            return { wc, Part::body };
        }

        return {};
    }

    void drawRegion (juce::Graphics& g, te::WaveAudioClip& c, juce::Rectangle<int> lane)
    {
        auto r = regionRect (c, lane);

        if (r.getRight() < lane.getX() || r.getX() > lane.getRight())
            return;

        const bool sel = session.selection.isSelected (&c);
        auto col = track->getColour();

        g.setColour (col.withAlpha (0.28f));
        g.fillRoundedRectangle (r, 4.0f);

        auto header = r.withHeight (18.0f);
        g.setColour (col.withMultipliedBrightness (0.9f));
        g.fillRoundedRectangle (header, 4.0f);
        g.setColour (juce::Colours::black.withAlpha (0.85f));
        g.setFont (Theme::font (Theme::fontSmall, true));
        auto label = c.getName();

        if (c.getAutoTempo())
            label << "   [LOCK " << juce::String (Session::getSourceBpm (c), 1) << "]";

        if (std::abs (c.getGainDB()) > 0.05f)
            label << "   " << (c.getGainDB() > 0 ? "+" : "") << juce::String (c.getGainDB(), 1) << " dB";

        g.drawText (label, header.reduced (5.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, true);

        // waveform (original file, scaled if locked to tempo)
        auto& thumb = thumbs[c.itemID.toString() + c.getOriginalFile().getFullPathName()];

        if (thumb == nullptr)
        {
            te::AudioFile af (track->edit.engine, c.getOriginalFile());

            if (af.isValid())
                thumb = std::make_unique<te::SmartThumbnail> (track->edit.engine, af, *this, &track->edit);
        }

        auto waveArea = r.withTrimmedTop (20.0f).reduced (1.0f, 2.0f).toNearestInt();

        if (thumb != nullptr && ! thumb->isGeneratingProxy())
        {
            double ratio = 1.0;

            if (c.getAutoTempo())
                if (auto src = Session::getSourceBpm (c); src > 0.0)
                    ratio = track->edit.tempoSequence.getBpmAt (c.getPosition().getStart()) / src;

            auto pos = c.getPosition();
            auto start = te::TimePosition::fromSeconds (pos.getOffset().inSeconds() * ratio);
            g.setColour (col.darker (0.6f));
            thumb->drawChannels (g, waveArea, { start, start + te::TimeDuration::fromSeconds (pos.getLength().inSeconds() * ratio) },
                                 juce::jmax (0.05f, c.getGain()));
        }

        // fades
        auto fiX = timeToX (c.getPosition().getStart() + c.getFadeIn());
        auto foX = timeToX (c.getPosition().getEnd() - c.getFadeOut());
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.drawLine (r.getX(), r.getBottom(), fiX, r.getY() + 18.0f, 1.5f);
        g.drawLine (foX, r.getY() + 18.0f, r.getRight(), r.getBottom(), 1.5f);

        if (sel)
        {
            g.setColour (Theme::accent.darker (0.2f));
            g.fillRect (juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ fiX, r.getY() + 11.0f }));
            g.fillRect (juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ foX, r.getY() + 11.0f }));
        }

        g.setColour (sel ? Theme::accent.darker (0.3f) : juce::Colours::black.withAlpha (0.45f));
        g.drawRoundedRectangle (r, 4.0f, sel ? 2.5f : 1.0f);
    }

    void handleAsyncUpdate() override   { repaint(); }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override             { triggerAsyncUpdate(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override      { triggerAsyncUpdate(); }
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override { triggerAsyncUpdate(); }
};

//==============================================================================
class AudioToolbar : public juce::Component,
                     private juce::Timer
{
public:
    AudioToolbar (Session& s, AudioTrackBody& b) : session (s), body (b)
    {
        selectTool.setClickingTogglesState (true);
        scissorsTool.setClickingTogglesState (true);
        selectTool.setRadioGroupId (77);
        scissorsTool.setRadioGroupId (77);
        selectTool.setToggleState (true, juce::dontSendNotification);
        selectTool.setTooltip ("Select: click a region, drag to move, drag its ends to trim, drag the small squares to fade");
        scissorsTool.setTooltip ("Scissors: click a region to split it at the grid (Cmd/Ctrl-click splits with the select tool too)");
        selectTool.onClick = scissorsTool.onClick = [this] { body.scissors = scissorsTool.getToggleState(); };
        addAndMakeVisible (selectTool);
        addAndMakeVisible (scissorsTool);

        auto setup = [this] (juce::Slider& sl, juce::Label& l, const juce::String& name, double lo, double hi, double step, const juce::String& suffix)
        {
            sl.setSliderStyle (juce::Slider::LinearHorizontal);
            sl.setTextBoxStyle (juce::Slider::TextBoxRight, false, 60, 22);
            sl.setRange (lo, hi, step);
            sl.setTextValueSuffix (suffix);
            sl.onDragStart = [this] { session.getEdit()->getUndoManager().beginNewTransaction ("Region"); };
            addAndMakeVisible (sl);
            l.setText (name, juce::dontSendNotification);
            l.setFont (Theme::font (Theme::fontSmall));
            l.setJustificationType (juce::Justification::centredRight);
            addAndMakeVisible (l);
        };

        setup (gain, gainLabel, "Gain", -36.0, 24.0, 0.1, " dB");
        setup (fadeIn, fadeInLabel, "Fade In", 0.0, 4000.0, 1.0, " ms");
        setup (fadeOut, fadeOutLabel, "Fade Out", 0.0, 4000.0, 1.0, " ms");
        fadeIn.setSkewFactorFromMidPoint (300.0);
        fadeOut.setSkewFactorFromMidPoint (300.0);
        gain.setDoubleClickReturnValue (true, 0.0);

        gain.onValueChange = [this] { if (auto c = body.getSelectedRegion()) c->setGainDB ((float) gain.getValue()); };
        fadeIn.onValueChange = [this] { if (auto c = body.getSelectedRegion()) c->setFadeIn (te::TimeDuration::fromSeconds (fadeIn.getValue() / 1000.0)); };
        fadeOut.onValueChange = [this] { if (auto c = body.getSelectedRegion()) c->setFadeOut (te::TimeDuration::fromSeconds (fadeOut.getValue() / 1000.0)); };

        reverse.onClick = [this]
        {
            if (auto c = body.getSelectedRegion())
            {
                session.getEdit()->getUndoManager().beginNewTransaction ("Reverse");
                c->setIsReversed (reverse.getToggleState());
            }
        };
        lock.setTooltip ("Stretch this region so it follows the song tempo");
        lock.onClick = [this]
        {
            if (auto c = body.getSelectedRegion())
            {
                if (lock.getToggleState()) session.lockToTempo (*c);
                else                       session.unlockTempo (*c);
            }
        };
        xfadeLength.addItem ("Crossfade 10 ms", 10);
        xfadeLength.addItem ("Crossfade 20 ms", 20);
        xfadeLength.addItem ("Crossfade 50 ms", 50);
        xfadeLength.addItem ("Crossfade 100 ms", 100);
        xfadeLength.addItem ("Crossfade 250 ms", 250);
        xfadeLength.setSelectedId (20, juce::dontSendNotification);
        xfadeLength.setTooltip ("Length used by the Crossfade button");
        crossfade.setTooltip ("Blend the selected region into the one it touches (or Shift-click several). "
                              "Regions that overlap always crossfade.");
        crossfade.onClick = [this]
        {
            session.crossfadeSelected (te::TimeDuration::fromSeconds (xfadeLength.getSelectedId() / 1000.0));
            body.repaint();
        };
        join.setTooltip ("Join: Shift-click two or more regions, then Join makes them one region (a new file in the song's Audio folder)");
        join.onClick = [this]
        {
            juce::String err;

            if (session.joinSelected (err) == nullptr && session.onStatus)
                session.onStatus (err);

            body.repaint();
        };
        addAndMakeVisible (xfadeLength);
        addAndMakeVisible (crossfade);
        addAndMakeVisible (join);

        normalize.setTooltip ("Gain so the loudest peak in the region reaches -0.3 dB");
        normalize.onClick = [this] { if (auto c = body.getSelectedRegion()) normalizeRegion (*c); };

        for (auto c : { (juce::Component*) &reverse, (juce::Component*) &lock, (juce::Component*) &normalize })
            addAndMakeVisible (c);

        hint.setFont (Theme::font (Theme::fontSmall));
        hint.setColour (juce::Label::textColourId, Theme::textDim);
        hint.setText ("Click a region to edit it. Shift-click to pick several.", juce::dontSendNotification);
        addAndMakeVisible (hint);

        startTimerHz (8);
        update();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::panel);
        g.setColour (juce::Colours::black.withAlpha (0.4f));
        g.fillRect (0, getHeight() - 1, getWidth(), 1);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 5);
        selectTool.setBounds (r.removeFromLeft (80));
        r.removeFromLeft (2);
        scissorsTool.setBounds (r.removeFromLeft (90));
        r.removeFromLeft (16);

        gainLabel.setBounds (r.removeFromLeft (38));
        gain.setBounds (r.removeFromLeft (130));
        fadeInLabel.setBounds (r.removeFromLeft (56));
        fadeIn.setBounds (r.removeFromLeft (120));
        fadeOutLabel.setBounds (r.removeFromLeft (64));
        fadeOut.setBounds (r.removeFromLeft (120));
        r.removeFromLeft (8);
        reverse.setBounds (r.removeFromLeft (82));
        lock.setBounds (r.removeFromLeft (124));
        normalize.setBounds (r.removeFromLeft (92));
        r.removeFromLeft (10);
        xfadeLength.setBounds (r.removeFromLeft (142));
        r.removeFromLeft (4);
        crossfade.setBounds (r.removeFromLeft (88));
        r.removeFromLeft (4);
        join.setBounds (r.removeFromLeft (56));
        r.removeFromLeft (8);
        hint.setBounds (r);
    }

private:
    Session& session;
    AudioTrackBody& body;
    juce::TextButton selectTool { "Select" }, scissorsTool { "Scissors" }, normalize { "Normalize" },
                     crossfade { "Crossfade" }, join { "Join" };
    juce::ComboBox xfadeLength;
    juce::Slider gain, fadeIn, fadeOut;
    juce::Label gainLabel, fadeInLabel, fadeOutLabel, hint;
    juce::ToggleButton reverse { "Reverse" }, lock { "Lock to Tempo" };

    void timerCallback() override   { update(); }

    void update()
    {
        auto c = body.getSelectedRegion();
        const bool has = c != nullptr;

        for (auto comp : { (juce::Component*) &gain, (juce::Component*) &fadeIn, (juce::Component*) &fadeOut,
                           (juce::Component*) &reverse, (juce::Component*) &lock, (juce::Component*) &normalize })
            comp->setEnabled (has);

        hint.setVisible (! has);

        if (! has)
            return;

        if (! gain.isMouseButtonDown())    gain.setValue (c->getGainDB(), juce::dontSendNotification);
        if (! fadeIn.isMouseButtonDown())  fadeIn.setValue (c->getFadeIn().inSeconds() * 1000.0, juce::dontSendNotification);
        if (! fadeOut.isMouseButtonDown()) fadeOut.setValue (c->getFadeOut().inSeconds() * 1000.0, juce::dontSendNotification);
        reverse.setToggleState (c->getIsReversed(), juce::dontSendNotification);
        lock.setToggleState (c->getAutoTempo(), juce::dontSendNotification);
    }

    void normalizeRegion (te::WaveAudioClip& c)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (session.engine.getAudioFileFormatManager().readFormatManager.createReaderFor (c.getOriginalFile()));

        if (reader == nullptr)
            return;

        auto pos = c.getPosition();
        juce::Range<float> lv[2];
        reader->readMaxLevels ((juce::int64) (pos.getOffset().inSeconds() * reader->sampleRate),
                               (juce::int64) (pos.getLength().inSeconds() * reader->sampleRate), lv, juce::jmin (2, (int) reader->numChannels));

        float peak = 0.0f;

        for (int i = 0; i < juce::jmin (2, (int) reader->numChannels); ++i)
            peak = juce::jmax (peak, std::abs (lv[i].getStart()), std::abs (lv[i].getEnd()));

        if (peak > 0.0001f)
        {
            session.getEdit()->getUndoManager().beginNewTransaction ("Normalize");
            c.setGainDB (juce::jlimit (-36.0f, 24.0f, -0.3f - juce::Decibels::gainToDecibels (peak)));
        }
    }
};

//==============================================================================
//  SequenceEditor
//==============================================================================
SequenceEditor::SequenceEditor (Session& s) : session (s)
{
    trackLabel.setFont (Theme::font (Theme::fontNormal, true));
    addAndMakeVisible (trackLabel);

    trackBox.setTooltip ("Which track to edit");
    trackBox.onChange = [this]
    {
        auto idx = trackBox.getSelectedId() - 1;

        if (juce::isPositiveAndBelow (idx, trackList.size()))
            showTrack (trackList[idx]);
    };
    addAndMakeVisible (trackBox);

    followButton.setToggleState (true, juce::dontSendNotification);
    followButton.setTooltip ("Show whichever track is selected in the Tracks window or mixer");
    addAndMakeVisible (followButton);
    addAndMakeVisible (snapBox);

    for (auto b : { &zoomOut, &zoomIn, &fitButton, &closeButton })
        addAndMakeVisible (b);

    zoomIn.onClick = [this] { zoom (1.4); };
    zoomOut.onClick = [this] { zoom (1.0 / 1.4); };
    fitButton.onClick = [this] { zoomToFit(); };
    closeButton.onClick = [this] { if (onClose) onClose(); };

    hScroll.setAutoHide (false);
    hScroll.addListener (this);
    addAndMakeVisible (hScroll);

    view.addChangeListener (this);
    session.addChangeListener (this);
    session.addListener (this);
    startTimerHz (25);
}

SequenceEditor::~SequenceEditor()
{
    session.removeListener (this);
    session.removeChangeListener (this);
    view.removeChangeListener (this);
    body = nullptr;
    toolbar = nullptr;
}

void SequenceEditor::songAboutToClose()
{
    body = nullptr;
    toolbar = nullptr;
    tempoLane = nullptr;
    ruler = nullptr;
    track = nullptr;
    trackList.clear();
}

void SequenceEditor::rebuildTrackList()
{
    trackList = session.getTracks();
    trackBox.clear (juce::dontSendNotification);

    for (int i = 0; i < trackList.size(); ++i)
    {
        trackBox.addItem (trackList[i]->getName() + "   (" + getTrackKindName (Session::getKind (*trackList[i])) + ")", i + 1);

        if (trackList[i] == track.get())
            trackBox.setSelectedId (i + 1, juce::dontSendNotification);
    }
}

void SequenceEditor::showTrack (te::AudioTrack* t, te::Clip* scrollTo)
{
    if (session.getEdit() == nullptr)
        return;

    if (tempoLane == nullptr)
    {
        tempoLane = std::make_unique<TempoLane> (session, view);
        ruler = std::make_unique<SeqRuler> (session, view);
        addAndMakeVisible (*tempoLane);
        addAndMakeVisible (*ruler);
    }

    if (t != track.get())
    {
        track = t;
        rebuildContent();
    }

    rebuildTrackList();

    if (scrollTo != nullptr && getWidth() < 200)
    {
        pendingScroll = scrollTo;   // not laid out yet: zoom once we know our size
        return;
    }

    if (scrollTo != nullptr)
    {
        auto& ts = session.getEdit()->tempoSequence;
        auto startBeat = ts.toBeats (scrollTo->getPosition().getStart()).inBeats();
        auto endBeat = ts.toBeats (scrollTo->getPosition().getEnd()).inBeats();
        const double width = juce::jmax (100.0, (double) getWidth() - view.leftInset - 20);
        view.pixelsPerBeat = juce::jlimit (4.0, 400.0, width / juce::jmax (1.0, endBeat - startBeat + 2.0));
        view.scrollBeats = juce::jmax (0.0, startBeat - 1.0);
        view.changed();
    }
}

void SequenceEditor::rebuildContent()
{
    body = nullptr;
    toolbar = nullptr;

    if (track != nullptr)
    {
        if (Session::isMidiKind (Session::getKind (*track)))
        {
            auto b = std::make_unique<PianoRollBody> (session, track, view);
            toolbar = std::make_unique<PianoRollToolbar> (session, *b);
            body = std::move (b);
        }
        else
        {
            auto b = std::make_unique<AudioTrackBody> (session, track, view);
            toolbar = std::make_unique<AudioToolbar> (session, *b);
            body = std::move (b);
        }

        addAndMakeVisible (*toolbar);
        addAndMakeVisible (*body);
    }

    resized();
    repaint();
}

void SequenceEditor::paint (juce::Graphics& g)
{
    g.fillAll (Theme::background);
    g.setColour (Theme::panelLight);
    g.fillRect (getLocalBounds().removeFromTop (40));

    if (track == nullptr)
    {
        g.setColour (Theme::text);
        g.setFont (Theme::font (Theme::fontLarge));
        g.drawFittedText ("Select a track to edit it here.\n"
                          "MIDI and instrument tracks open as a piano roll over all their parts;\n"
                          "audio tracks show their regions to move, trim, split (Scissors) and fade.\n"
                          "The tempo lane at the top edits the song's tempo.",
                          getLocalBounds().withTrimmedTop (40).reduced (30), juce::Justification::centred, 5);
    }
}

void SequenceEditor::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (40).reduced (8, 5);
    trackLabel.setBounds (top.removeFromLeft (50));
    trackBox.setBounds (top.removeFromLeft (300));
    top.removeFromLeft (10);
    followButton.setBounds (top.removeFromLeft (160));
    top.removeFromLeft (6);
    snapBox.setBounds (top.removeFromLeft (130));
    closeButton.setBounds (top.removeFromRight (70));
    top.removeFromRight (12);
    fitButton.setBounds (top.removeFromRight (52));
    top.removeFromRight (4);
    zoomIn.setBounds (top.removeFromRight (34));
    top.removeFromRight (4);
    zoomOut.setBounds (top.removeFromRight (34));

    if (toolbar != nullptr)
        toolbar->setBounds (r.removeFromTop (40));

    hScroll.setBounds (r.removeFromBottom (12).withTrimmedLeft (view.leftInset));

    if (tempoLane != nullptr && track != nullptr)
    {
        tempoLane->setBounds (r.removeFromTop (60));
        ruler->setBounds (r.removeFromTop (24));
    }
    else if (tempoLane != nullptr)
    {
        tempoLane->setBounds ({});
        ruler->setBounds ({});
    }

    if (body != nullptr)
        body->setBounds (r);

    if (pendingScroll != nullptr && getWidth() >= 200)
    {
        auto c = pendingScroll;
        pendingScroll = nullptr;
        showTrack (track.get(), c.get());
    }

    updateScrollBar();
}

void SequenceEditor::updateScrollBar()
{
    if (session.getEdit() == nullptr)
        return;

    auto& edit = *session.getEdit();
    const double songBeats = edit.tempoSequence.toBeats (te::TimePosition() + edit.getLength()).inBeats();
    const double visible = juce::jmax (1.0, (getWidth() - view.leftInset) / view.pixelsPerBeat);
    hScroll.setRangeLimits (0.0, juce::jmax (songBeats + 32.0, view.scrollBeats + visible));
    hScroll.setCurrentRange (view.scrollBeats, visible, juce::dontSendNotification);
}

void SequenceEditor::scrollBarMoved (juce::ScrollBar*, double start)
{
    view.scrollBeats = juce::jmax (0.0, start);
    view.changed();
}

void SequenceEditor::zoom (double factor)
{
    const double centreBeat = view.xToBeat (view.leftInset + (getWidth() - view.leftInset) * 0.5);
    view.pixelsPerBeat = juce::jlimit (2.0, 600.0, view.pixelsPerBeat * factor);
    view.scrollBeats = juce::jmax (0.0, centreBeat - (getWidth() - view.leftInset) * 0.5 / view.pixelsPerBeat);
    view.changed();
}

void SequenceEditor::zoomToFit()
{
    if (session.getEdit() == nullptr)
        return;

    auto& edit = *session.getEdit();
    const double beats = juce::jmax (16.0, edit.tempoSequence.toBeats (te::TimePosition() + edit.getLength()).inBeats() + 4.0);
    view.scrollBeats = 0.0;
    view.pixelsPerBeat = juce::jlimit (2.0, 600.0, (getWidth() - view.leftInset - 10) / beats);
    view.changed();
}

void SequenceEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        zoom (w.deltaY > 0 ? 1.15 : 1.0 / 1.15);
        return;
    }

    auto d = std::abs (w.deltaX) > 0.0f ? w.deltaX : w.deltaY;
    view.scrollBeats = juce::jmax (0.0, view.scrollBeats - d * 300.0 / view.pixelsPerBeat);
    view.changed();
}

void SequenceEditor::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &view)
    {
        updateScrollBar();

        for (auto c : { (juce::Component*) tempoLane.get(), (juce::Component*) ruler.get(), body.get() })
            if (c != nullptr)
                c->repaint();

        return;
    }

    // Session changed: follow the selected track, keep the track list fresh.
    if (session.getEdit() == nullptr)
        return;

    if (followButton.getToggleState())
        if (auto sel = session.getSelectedTrack(); sel != nullptr && sel != track.get())
            showTrack (sel);

    if (track != nullptr && ! session.getTracks().contains (track.get()))
    {
        track = nullptr;
        rebuildContent();
    }

    rebuildTrackList();
    repaint();
}

void SequenceEditor::timerCallback()
{
    if (! isShowing() || session.getEdit() == nullptr)
        return;

    auto& edit = *session.getEdit();
    auto& t = edit.getTransport();

    // Follow the playhead while playing.
    if (t.isPlaying())
    {
        const double x = view.beatToX (edit.tempoSequence.toBeats (t.getPosition()).inBeats());

        if (x > getWidth() - 20 || x < view.leftInset)
        {
            view.scrollBeats = juce::jmax (0.0, edit.tempoSequence.toBeats (t.getPosition()).inBeats() - 1.0);
            view.changed();
            return;
        }
    }

    for (auto c : { (juce::Component*) tempoLane.get(), (juce::Component*) ruler.get(), body.get() })
        if (c != nullptr)
            c->repaint();
}

juce::String SequenceEditor::getContentKind() const
{
    if (dynamic_cast<PianoRollBody*> (body.get()) != nullptr) return "piano roll";
    if (dynamic_cast<AudioTrackBody*> (body.get()) != nullptr) return "audio";
    return "none";
}

void SequenceEditor::quantizeWholeTrack (double gridBeats)
{
    if (auto pr = dynamic_cast<PianoRollBody*> (body.get()))
        pr->runTool ("Quantize", [gridBeats] (te::MidiClip& c, auto& n) { MidiTools::quantise (c, gridBeats, 1.0f, 50.0f, false, n); });
}
