#include "ArrangeView.h"
#include "Meters.h"
#include "PluginMenus.h"
#include "RouteBox.h"

//==============================================================================
static void drawGrid (juce::Graphics& g, ArrangeContext& ctx, juce::Rectangle<int> area, bool strong)
{
    auto& edit = ctx.edit();
    auto& tl = ctx.tl;
    const double firstBeat = std::floor (tl.xToBeat (0));
    const double lastBeat = tl.xToBeat (area.getWidth()) + 1.0;
    const int num = edit.tempoSequence.getTimeSig (0)->numerator.get();
    const int beatsPerBar = juce::jmax (1, num);

    // Thin beats out when zoomed far out.
    int beatStep = 1;
    while (tl.pixelsPerBeat * beatStep < 10.0) beatStep *= 2;

    for (double b = juce::jmax (0.0, firstBeat); b <= lastBeat; b += 1.0)
    {
        const int beat = (int) b;
        const bool isBar = beat % beatsPerBar == 0;

        if (! isBar && beat % beatStep != 0)
            continue;

        if (isBar && tl.pixelsPerBeat * beatsPerBar < 12.0 && (beat / beatsPerBar) % 4 != 0)
            continue;

        const float x = (float) tl.beatToX (b) + (float) area.getX();
        if (strong) g.setColour (isBar ? Theme::gridBar : Theme::gridBeat);              // ruler (console grey)
        else        g.setColour (isBar ? juce::Colour (0xffb9b6ae) : juce::Colour (0xffe1dfd9)); // white Tracks window
        g.fillRect (x, (float) area.getY(), 1.0f, (float) area.getHeight());
    }
}

//==============================================================================
class ClipView : public juce::Component
{
public:
    /** Dark version of the track colour, for waveforms/notes on the light region body. */
    juce::Colour inkColour() const
    {
        auto c = clip->getColour();
        if (auto t = clip->getTrack()) c = t->getColour();
        return c.darker (0.75f);
    }

    juce::Colour trackColour() const
    {
        auto c = clip->getColour();
        if (auto t = clip->getTrack()) c = t->getColour();
        return c;
    }

    ClipView (ArrangeContext& c, te::Clip::Ptr cl) : ctx (c), clip (cl)
    {
        if (auto wac = dynamic_cast<te::WaveAudioClip*> (clip.get()))
        {
            // Always draw the original file; locked (stretched) parts are scaled to fit.
            te::AudioFile af (wac->edit.engine, wac->getOriginalFile());

            if (af.isValid())
                thumbnail = std::make_unique<te::SmartThumbnail> (wac->edit.engine, af, *this, &wac->edit);
        }
    }

    te::Clip& getClip()     { return *clip; }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        const bool selected = ctx.session.selection.isSelected (clip.get());
        auto base = trackColour();

        const bool muted = clip->isMuted();
        auto body = muted ? juce::Colour (0xffd5d3ce) : base.interpolatedWith (juce::Colours::white, 0.62f);

        g.setColour (body);
        g.fillRoundedRectangle (r, 4.0f);

        auto header = r.removeFromTop (juce::jmin (18.0f, r.getHeight() * 0.3f));
        g.setColour (base.withMultipliedBrightness (muted ? 0.5f : 0.95f));
        g.fillRoundedRectangle (header.withHeight (header.getHeight() + 4.0f), 4.0f);
        g.setColour (body);
        g.fillRect (header.withTop (header.getBottom()).withHeight (4.0f));

        g.setColour (juce::Colours::black.withAlpha (0.85f));
        g.setFont (Theme::font (Theme::fontSmall, true));
        auto nameArea = header.reduced (5, 0);

        if (auto wac = dynamic_cast<te::WaveAudioClip*> (clip.get()); wac != nullptr && wac->getAutoTempo() && header.getWidth() > 120)
        {
            auto tag = nameArea.removeFromRight (86.0f).reduced (0.0f, 2.0f);
            g.setColour (juce::Colours::black.withAlpha (0.35f));
            g.fillRoundedRectangle (tag, 3.0f);
            g.setColour (Theme::accent.brighter (0.4f));
            g.setFont (Theme::font (Theme::fontSmall - 3.0f, true));
            g.drawText ("LOCK " + juce::String (Session::getSourceBpm (*wac), 1), tag.toNearestInt(), juce::Justification::centred);
            g.setColour (juce::Colours::black.withAlpha (0.85f));
            g.setFont (Theme::font (Theme::fontSmall, true));
        }

        g.drawText (clip->getName(), nameArea.toNearestInt(), juce::Justification::centredLeft, true);

        auto content = r.reduced (1.0f, 2.0f).toNearestInt();

        if (auto mc = dynamic_cast<te::MidiClip*> (clip.get()))
            drawNotes (g, *mc, content);
        else if (thumbnail != nullptr)
            drawWave (g, content);

        g.setColour (selected ? Theme::accent.darker (0.35f) : juce::Colours::black.withAlpha (0.45f));
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (selected ? 1.0f : 0.5f), 4.0f, selected ? 2.5f : 1.0f);
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        setMouseCursor (edgeAt (e.x) != Edge::none ? juce::MouseCursor::LeftRightResizeCursor
                                                   : juce::MouseCursor::NormalCursor);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        auto& sel = ctx.session.selection;

        if (e.mods.isShiftDown() || e.mods.isCommandDown())
        {
            if (sel.isSelected (clip.get()))
                sel.deselect (clip.get());
            else
                sel.addToSelection (clip.get());
        }
        else if (! sel.isSelected (clip.get()))
            sel.selectOnly (clip.get());

        if (e.mods.isPopupMenu())
        {
            showMenu();
            return;
        }

        dragEdge = edgeAt (e.x);
        dragStartRange = clip->getEditTimeRange();
        dragStartOffset = clip->getPosition().getOffset();
        dragging = false;
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || ! e.mouseWasDraggedSinceMouseDown())
            return;

        auto& edit = ctx.edit();

        if (! dragging)
        {
            dragging = true;
            edit.getUndoManager().beginNewTransaction (dragEdge == Edge::none ? "Move" : "Trim");
        }

        const double deltaBeats = e.getDistanceFromDragStartX() / ctx.tl.pixelsPerBeat;
        auto shift = [&] (te::TimePosition t)
        {
            auto beats = edit.tempoSequence.toBeats (t).inBeats() + deltaBeats;
            auto moved = edit.tempoSequence.toTime (te::BeatPosition::fromBeats (juce::jmax (0.0, beats)));
            return e.mods.isAltDown() ? moved : ctx.session.snapTime (moved);
        };

        switch (dragEdge)
        {
            case Edge::none:
                clip->setStart (shift (dragStartRange.getStart()), false, true);
                break;

            case Edge::right:
            {
                auto newEnd = shift (dragStartRange.getEnd());
                auto minLen = te::TimeDuration::fromSeconds (0.05);

                if (newEnd - dragStartRange.getStart() > minLen)
                    clip->setLength (newEnd - dragStartRange.getStart(), true);
                break;
            }

            case Edge::left:
            {
                auto newStart = shift (dragStartRange.getStart());
                auto maxStart = dragStartRange.getEnd() - te::TimeDuration::fromSeconds (0.05);

                if (newStart < maxStart)
                {
                    auto delta = newStart - dragStartRange.getStart();
                    auto newOffset = dragStartOffset + delta;

                    if (newOffset >= 0s || dynamic_cast<te::MidiClip*> (clip.get()) != nullptr)
                    {
                        clip->setPosition ({ { newStart, dragStartRange.getEnd() },
                                             te::TimeDuration::fromSeconds (juce::jmax (0.0, newOffset.inSeconds())) });
                    }
                }
                break;
            }
        }
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! dragging || dragEdge != Edge::none)
            return;

        dragging = false;

        // Dropped on another track of the same type? Move it there.
        if (auto target = ctx.trackAtScreenPos ? ctx.trackAtScreenPos (e.getScreenPosition()) : nullptr)
        {
            auto current = dynamic_cast<te::AudioTrack*> (clip->getTrack());
            const bool clipIsMidi = dynamic_cast<te::MidiClip*> (clip.get()) != nullptr;

            if (target != current && clipIsMidi == Session::isMidiKind (Session::getKind (*target)))
            {
                te::Clip::Ptr keep (clip);
                juce::MessageManager::callAsync ([keep, t = te::AudioTrack::Ptr (target)] { keep->moveTo (*t); });
            }
        }
    }

    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        if (ctx.openEditor)
            ctx.openEditor (*clip);
    }

private:
    enum class Edge { none, left, right };

    ArrangeContext& ctx;
    te::Clip::Ptr clip;
    std::unique_ptr<te::SmartThumbnail> thumbnail;
    Edge dragEdge = Edge::none;
    te::TimeRange dragStartRange;
    te::TimeDuration dragStartOffset;
    bool dragging = false;

    Edge edgeAt (int x) const
    {
        const int zone = juce::jmin (8, getWidth() / 4);

        if (x < zone)               return Edge::left;
        if (x > getWidth() - zone)  return Edge::right;
        return Edge::none;
    }

    void drawWave (juce::Graphics& g, juce::Rectangle<int> area)
    {
        auto wac = dynamic_cast<te::WaveAudioClip*> (clip.get());

        if (wac == nullptr || thumbnail == nullptr)
            return;

        if (thumbnail->isGeneratingProxy())
        {
            g.setColour (Theme::text.withAlpha (0.6f));
            g.setFont (Theme::font (Theme::fontSmall));
            g.drawText ("Building waveform...", area, juce::Justification::centred);
            return;
        }

        auto pos = clip->getPosition();
        double ratio = 1.0;   // source seconds per song second

        if (wac->getAutoTempo())
        {
            auto src = Session::getSourceBpm (*wac);
            auto song = ctx.edit().tempoSequence.getBpmAt (pos.getStart());

            if (src > 0.0)
                ratio = song / src;
        }

        auto start = te::TimePosition::fromSeconds (pos.getOffset().inSeconds() * ratio);
        g.setColour (inkColour().withAlpha (clip->isMuted() ? 0.35f : 0.85f));
        thumbnail->drawChannels (g, area, { start, start + te::TimeDuration::fromSeconds (pos.getLength().inSeconds() * ratio) },
                                 juce::jmax (0.05f, wac->getGain()));
    }

    void drawNotes (juce::Graphics& g, te::MidiClip& mc, juce::Rectangle<int> area)
    {
        auto& notes = mc.getSequence().getNotes();

        if (notes.isEmpty())
            return;

        int lo = 127, hi = 0;

        for (auto n : notes)
        {
            lo = juce::jmin (lo, n->getNoteNumber());
            hi = juce::jmax (hi, n->getNoteNumber());
        }

        lo -= 2; hi += 2;
        const float rowH = juce::jmax (1.5f, (float) area.getHeight() / (float) (hi - lo + 1));
        const double clipStartBeat = mc.getContentStartBeat().inBeats();
        const double clipLeftX = ctx.timeToX (mc.getPosition().getStart());

        for (auto n : notes)
        {
            const double s = clipStartBeat + n->getStartBeat().inBeats();
            const double x1 = ctx.tl.beatToX (s) - clipLeftX;
            const double x2 = ctx.tl.beatToX (s + n->getLengthBeats().inBeats()) - clipLeftX;

            if (x2 < 0 || x1 > getWidth())
                continue;

            const float y = (float) area.getBottom() - (float) (n->getNoteNumber() - lo + 1) * rowH;
            g.setColour (inkColour().withAlpha (0.45f + 0.55f * (float) n->getVelocity() / 127.0f));
            g.fillRect ((float) x1, y, (float) juce::jmax (2.0, x2 - x1), juce::jmax (1.5f, rowH - 0.5f));
        }
    }

    void showMenu()
    {
        juce::PopupMenu m;
        auto& s = ctx.session;
        const bool isMidi = dynamic_cast<te::MidiClip*> (clip.get()) != nullptr;

        m.addItem ("Open in Editor", [this] { if (ctx.openEditor) ctx.openEditor (*clip); });
        m.addSeparator();
        m.addItem ("Rename...", [this] { rename(); });
        m.addItem (clip->isMuted() ? "Unmute" : "Mute", [c = clip] { c->setMuted (! c->isMuted()); });
        m.addItem ("Split at Playhead", [&s] { s.splitSelectedAtPlayhead(); });
        m.addItem ("Duplicate", [&s] { s.duplicateSelected(); });

        if (auto wac = dynamic_cast<te::WaveAudioClip*> (clip.get()))
        {
            m.addSeparator();
            te::WaveAudioClip::Ptr wp (wac);
            m.addItem ("Crossfade with Neighbour (20 ms)", [&s] { s.crossfadeSelected (te::TimeDuration::fromSeconds (0.02)); });
            m.addItem ("Join Selected Regions", s.getSelectedClips().size() > 1, false, [&s]
            {
                juce::String err;
                if (s.joinSelected (err) == nullptr && s.onStatus) s.onStatus (err);
            });
            m.addSeparator();

            if (wac->getAutoTempo())
            {
                m.addItem ("Unlock from Tempo", [&s, wp] { s.unlockTempo (*wp); });
                m.addItem ("Original Tempo: " + juce::String (Session::getSourceBpm (*wac), 1) + " BPM...", [this, wp] { askSourceBpm (wp); });
                m.addItem ("Original tempo is double (use half)", [&s, wp] { s.setSourceBpm (*wp, Session::getSourceBpm (*wp) / 2.0); });
                m.addItem ("Original tempo is half (use double)", [&s, wp] { s.setSourceBpm (*wp, Session::getSourceBpm (*wp) * 2.0); });
            }
            else
            {
                m.addItem ("Lock to Song Tempo", [&s, wp]
                {
                    if (! s.lockToTempo (*wp) && s.onStatus)
                        s.onStatus ("Couldn't hear a steady tempo. Use \"Lock at Tempo...\" to type it in.");
                });
                m.addItem ("Lock at Tempo...", [this, wp] { askSourceBpm (wp, true); });
            }
        }

        if (! isMidi)
        {
            m.addSeparator();
            m.addItem ("Show File", [c = clip]
            {
                if (auto wac = dynamic_cast<te::WaveAudioClip*> (c.get()))
                    wac->getOriginalFile().revealToUser();
            });
        }

        m.addSeparator();
        m.addItem ("Delete", [&s] { s.deleteSelected(); });
        m.showMenuAsync ({});
    }

    void askSourceBpm (te::WaveAudioClip::Ptr wac, bool lockAfter = false)
    {
        auto w = std::make_shared<juce::AlertWindow> ("Original Tempo", "What tempo was this audio played at (BPM)?", juce::MessageBoxIconType::NoIcon);
        auto current = Session::getSourceBpm (*wac);
        w->addTextEditor ("bpm", current > 0 ? juce::String (current, 2) : juce::String (ctx.session.getTempo(), 2));
        w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        auto& s = ctx.session;
        w->enterModalState (true, juce::ModalCallbackFunction::create ([w, wac, lockAfter, &s] (int r)
        {
            auto bpm = w->getTextEditorContents ("bpm").getDoubleValue();

            if (r != 1 || bpm < 20.0 || bpm > 400.0)
                return;

            if (lockAfter) s.lockToTempo (*wac, bpm);
            else           s.setSourceBpm (*wac, bpm);
        }));
    }

    void rename()
    {
        auto w = std::make_shared<juce::AlertWindow> ("Rename", "Name for this part:", juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", clip->getName());
        w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([w, c = clip] (int r)
        {
            if (r == 1)
                c->setName (w->getTextEditorContents ("name"));
        }));
    }
};

//==============================================================================
class TrackLane : public juce::Component,
                  private juce::ValueTree::Listener,
                  private juce::AsyncUpdater
{
public:
    TrackLane (ArrangeContext& c, te::AudioTrack::Ptr t) : ctx (c), track (t)
    {
        track->state.addListener (this);
        buildClips();
    }

    ~TrackLane() override
    {
        track->state.removeListener (this);
    }

    te::AudioTrack& getTrack()      { return *track; }

    void paint (juce::Graphics& g) override
    {
        const bool selected = ctx.session.selection.isSelected (track.get());
        g.fillAll (selected ? juce::Colour (0xffefeadd) : juce::Colour (0xfff8f7f3));
        drawGrid (g, ctx, getLocalBounds(), false);

        g.setColour (juce::Colour (0xffcfccc4));
        g.fillRect (0, getHeight() - 1, getWidth(), 1);

        // Live recording region
        auto& transport = ctx.edit().getTransport();

        if (transport.isRecording() && ctx.session.isArmed (*track))
        {
            auto start = transport.getTimeWhenStarted();
            auto x1 = (float) ctx.timeToX (juce::jmax (0_tp, start));
            auto x2 = (float) ctx.timeToX (transport.getPosition());

            if (x2 > x1)
            {
                g.setColour (Theme::record.withAlpha (0.35f));
                g.fillRect (x1, 2.0f, x2 - x1, (float) getHeight() - 4.0f);
                g.setColour (Theme::record);
                g.drawRect (x1, 2.0f, x2 - x1, (float) getHeight() - 4.0f, 1.5f);
            }
        }
    }

    void resized() override
    {
        for (auto cv : clips)
        {
            auto pos = cv->getClip().getPosition();
            auto x1 = ctx.timeToX (pos.getStart());
            auto x2 = ctx.timeToX (pos.getEnd());
            cv->setBounds (juce::roundToInt (x1), 3, juce::jmax (4, juce::roundToInt (x2 - x1)), getHeight() - 6);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        auto& s = ctx.session;
        s.selection.selectOnly (track.get());

        if (e.mods.isPopupMenu())
        {
            juce::PopupMenu m;

            if (Session::isMidiKind (Session::getKind (*track)))
                m.addItem ("New MIDI Part Here", [this, x = e.x] { createPartAt (x, true); });

            m.addItem ("Paste is not available yet", false, false, {});
            m.showMenuAsync ({});
            return;
        }

        if (! ctx.edit().getTransport().isRecording())
        {
            auto t = ctx.xToTime (e.x);
            ctx.edit().getTransport().setPosition (e.mods.isAltDown() ? t : s.snapTime (t));
        }
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (Session::isMidiKind (Session::getKind (*track)))
            createPartAt (e.x, true);
    }

private:
    ArrangeContext& ctx;
    te::AudioTrack::Ptr track;
    juce::OwnedArray<ClipView> clips;
    bool needsRebuild = false;

    void createPartAt (int x, bool openEditor)
    {
        auto& edit = ctx.edit();
        auto& ts = edit.tempoSequence;
        auto t = ctx.xToTime (x);
        auto bb = ts.toBarsAndBeats (t);
        auto start = ts.toTime (te::tempo::BarsAndBeats { bb.bars, {} });
        auto end = ts.toTime (te::tempo::BarsAndBeats { bb.bars + 1, {} });

        if (auto mc = ctx.session.createEmptyMidiClip (*track, { start, end }))
        {
            ctx.session.selection.selectOnly (mc);

            if (openEditor && ctx.openEditor)
                ctx.openEditor (*mc);
        }
    }

    void buildClips()
    {
        clips.clear();

        for (auto c : track->getClips())
        {
            auto cv = clips.add (new ClipView (ctx, c));
            addAndMakeVisible (cv);
        }

        resized();
    }

    void handleAsyncUpdate() override
    {
        if (std::exchange (needsRebuild, false))
            buildClips();
        else
            resized();

        repaint();
    }

    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree& c) override
    {
        if (te::Clip::isClipState (c)) { needsRebuild = true; triggerAsyncUpdate(); }
    }

    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree& c, int) override
    {
        if (te::Clip::isClipState (c)) { needsRebuild = true; triggerAsyncUpdate(); }
    }

    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override  { triggerAsyncUpdate(); }

    void valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier& id) override
    {
        if (te::Clip::isClipState (v))
        {
            if (id == te::IDs::start || id == te::IDs::length || id == te::IDs::offset)
                triggerAsyncUpdate();
            else
                for (auto cv : clips)
                    if (cv->getClip().state == v)
                        cv->repaint();
        }
        else if (v.hasType (te::IDs::NOTE) || v.getParent().hasType (te::IDs::NOTE))
        {
            for (auto cv : clips)
                cv->repaint();
        }
    }
};

//==============================================================================
class TrackHeader : public juce::Component
{
public:
    TrackHeader (ArrangeContext& c, te::AudioTrack::Ptr t)
        : ctx (c), track (t),
          meter ([this]() -> te::LevelMeasurer*
                 {
                     if (auto lm = track->getLevelMeterPlugin())
                         return &lm->measurer;
                     return nullptr;
                 })
    {
        kind = Session::getKind (*track);

        nameLabel.setFont (Theme::font (Theme::fontLarge, true));
        nameLabel.setEditable (true, true, false);
        nameLabel.setTooltip ("Click to rename");
        nameLabel.onEditorShow = [this] { ctx.session.selection.selectOnly (track.get()); };
        nameLabel.onTextChange = [this]
        {
            auto n = nameLabel.getText().trim();

            if (n.isNotEmpty())
                track->setName (n);
            else
                nameLabel.setText (track->getName(), juce::dontSendNotification);
        };
        addAndMakeVisible (nameLabel);

        kindLabel.setFont (Theme::font (Theme::fontSmall - 1.0f, true));
        kindLabel.setColour (juce::Label::textColourId, Theme::textDim);
        kindLabel.setText (getTrackKindShortName (kind), juce::dontSendNotification);
        kindLabel.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (kindLabel);

        auto setupToggle = [this] (juce::TextButton& b, juce::Colour on, const juce::String& tip)
        {
            b.setColour (juce::TextButton::buttonOnColourId, on);
            b.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
            b.setTooltip (tip);
            addAndMakeVisible (b);
        };

        setupToggle (armButton, Theme::record, "Record-arm this track");
        setupToggle (monitorButton, Theme::monitor, "Input monitor: hear the input through this track's plug-ins");
        setupToggle (muteButton, Theme::mute, "Mute");
        setupToggle (soloButton, Theme::solo, "Solo");

        armButton.onClick = [this] { ctx.session.setArmed (*track, ! ctx.session.isArmed (*track)); refresh(); };
        monitorButton.onClick = [this] { ctx.session.setMonitoring (*track, ! ctx.session.isMonitoring (*track)); refresh(); };
        muteButton.onClick = [this] { track->setMute (! track->isMuted (false)); refresh(); };
        soloButton.onClick = [this] { track->setSolo (! track->isSolo (false)); refresh(); };

        if (kind == TrackKind::auxInput)
            armButton.setEnabled (false);

        if (Session::isMidiKind (kind))
            monitorButton.setVisible (false);

        inputBox = std::make_unique<RouteBox> (ctx.session, track, RouteBox::Kind::input);
        addAndMakeVisible (*inputBox);
        meter.setDisplayChannels (kind == TrackKind::monoAudio ? 1 : 2);

        if (kind == TrackKind::instrument)
        {
            instrumentButton.setTooltip ("Click to open the instrument. Right-click (or the track menu) to change it.");
            instrumentButton.onClick = [this]
            {
                if (juce::ModifierKeys::getCurrentModifiers().isPopupMenu())
                    chooseInstrument();
                else if (auto p = getInstrument())
                    p->showWindowExplicitly();
                else
                    chooseInstrument();
            };
            addAndMakeVisible (instrumentButton);
        }

        addAndMakeVisible (meter);
        refresh();
    }

    te::AudioTrack& getTrack()      { return *track; }

    void refresh()
    {
        if (! nameLabel.isBeingEdited() && nameLabel.getText() != track->getName())
            nameLabel.setText (track->getName(), juce::dontSendNotification);

        armButton.setToggleState (ctx.session.isArmed (*track), juce::dontSendNotification);
        monitorButton.setToggleState (ctx.session.isMonitoring (*track), juce::dontSendNotification);
        muteButton.setToggleState (track->isMuted (false), juce::dontSendNotification);
        soloButton.setToggleState (track->isSolo (false), juce::dontSendNotification);

        if (! inputBox->isPopupActive())
            inputBox->refresh();

        monitorButton.setEnabled (! ctx.session.isMonitoringFixed (*track));

        if (kind == TrackKind::instrument)
        {
            auto p = getInstrument();
            auto text = p != nullptr ? p->getName() : juce::String ("Choose instrument...");

            if (instrumentButton.getButtonText() != text)
                instrumentButton.setButtonText (text);
        }

        const bool thru = ctx.session.getMidiThruTrack() == track.get();

        if (thru != isThru)
        {
            isThru = thru;
            repaint (thruArea);
        }
    }

    void paint (juce::Graphics& g) override
    {
        const bool selected = ctx.session.selection.isSelected (track.get());
        g.fillAll (Theme::background);

        auto face = getLocalBounds().toFloat().reduced (3.0f, 2.5f);
        Theme::drawRaisedPanel (g, face, selected ? Theme::panelLight : Theme::panel, 5.0f);

        g.setColour (track->getColour());
        g.fillRoundedRectangle (face.reduced (3.0f).removeFromLeft (6.0f), 2.0f);

        if (selected)
        {
            g.setColour (Theme::selection.withAlpha (0.9f));
            g.drawRoundedRectangle (face.reduced (1.0f), 5.0f, 1.5f);
        }

        if (isThru && Session::isMidiKind (kind))
        {
            auto tag = thruArea.toFloat();
            g.setColour (Theme::accent.withAlpha (0.25f));
            g.fillRoundedRectangle (tag, 3.0f);
            g.setColour (Theme::accent);
            g.drawRoundedRectangle (tag.reduced (0.5f), 3.0f, 1.0f);
            g.setFont (Theme::font (Theme::fontSmall - 2.0f, true));
            g.drawText ("MIDI THRU", thruArea, juce::Justification::centred);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().withTrimmedLeft (15).reduced (0, 7).withTrimmedRight (10);
        meter.setBounds (r.removeFromRight (12));
        r.removeFromRight (6);

        auto top = r.removeFromTop (26);
        kindLabel.setBounds (top.removeFromRight (58));
        nameLabel.setBounds (top);

        r.removeFromTop (3);
        auto buttons = r.removeFromTop (24);
        const int bw = 30;

        for (auto b : { &armButton, &monitorButton, &muteButton, &soloButton })
        {
            if (! b->isVisible())
                continue;

            b->setBounds (buttons.removeFromLeft (bw));
            buttons.removeFromLeft (3);
        }

        buttons.removeFromLeft (3);
        inputBox->setBounds (buttons);

        r.removeFromTop (3);
        auto row3 = r.removeFromTop (22);
        thruArea = row3.removeFromRight (78);

        if (kind == TrackKind::instrument)
            instrumentButton.setBounds (row3.withTrimmedRight (4));
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        ctx.session.selection.selectOnly (track.get());

        if (e.mods.isPopupMenu())
            showMenu();
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (nameLabel.getBounds().contains (e.getPosition()))
            nameLabel.showEditor();
    }

private:
    ArrangeContext& ctx;
    te::AudioTrack::Ptr track;
    TrackKind kind;
    juce::Label nameLabel, kindLabel;
    juce::TextButton armButton { "R" }, monitorButton { "I" }, muteButton { "M" }, soloButton { "S" };
    juce::TextButton instrumentButton;
    std::unique_ptr<RouteBox> inputBox;
    LevelMeter meter;
    bool isThru = false;
    juce::Rectangle<int> thruArea;

    te::Plugin* getInstrument() const
    {
        for (auto p : Session::getInserts (*track))
            if (Session::isInstrumentPlugin (*p))
                return p;

        return nullptr;
    }

    void chooseInstrument()
    {
        PluginMenus::show (ctx.session, true, [this, t = track] (te::Plugin::Ptr p)
        {
            if (auto old = getInstrument())
                old->deleteFromParent();

            ctx.session.insertPlugin (*t, p, 0);
            p->showWindowExplicitly();
            refresh();
        }, ctx.openPluginManager);
    }

    void showMenu()
    {
        juce::PopupMenu m;
        m.addItem ("Rename", [this] { nameLabel.showEditor(); });

        juce::PopupMenu colours;

        for (int i = 0; i < 8; ++i)
        {
            auto c = Theme::trackColour (i);
            colours.addColouredItem (i + 1, "Colour " + juce::String (i + 1), c, true, false, nullptr);
        }

        m.addSubMenu ("Colour", colours);

        if (kind == TrackKind::instrument)
            m.addItem ("Change Instrument...", [this] { chooseInstrument(); });

        if (Session::isMidiKind (kind))
            m.addItem ("New MIDI Part at Playhead", [this]
            {
                auto& ts = ctx.edit().tempoSequence;
                auto bb = ts.toBarsAndBeats (ctx.edit().getTransport().getPosition());
                auto start = ts.toTime (te::tempo::BarsAndBeats { bb.bars, {} });
                auto end = ts.toTime (te::tempo::BarsAndBeats { bb.bars + 4, {} });

                if (auto mc = ctx.session.createEmptyMidiClip (*track, { start, end }))
                    if (ctx.openEditor) ctx.openEditor (*mc);
            });

        m.addSeparator();
        m.addItem ("Delete Track", [this, t = track] { ctx.session.deleteTrack (*t); });

        m.showMenuAsync ({}, [t = track] (int r)
        {
            if (r >= 1 && r <= 8)
                t->setColour (Theme::trackColour (r - 1));
        });
    }
};

//==============================================================================
class TrackRow : public juce::Component
{
public:
    TrackRow (ArrangeContext& c, te::AudioTrack::Ptr t)
        : header (c, t), lane (c, t)
    {
        addAndMakeVisible (header);
        addAndMakeVisible (lane);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        header.setBounds (r.removeFromLeft (ArrangeView::headerWidth));
        lane.setBounds (r);
    }

    te::AudioTrack& getTrack()  { return header.getTrack(); }

    TrackHeader header;
    TrackLane lane;
};

//==============================================================================
class TimelineRuler : public juce::Component
{
public:
    TimelineRuler (ArrangeContext& c) : ctx (c) {}

    void paint (juce::Graphics& g) override
    {
        auto& edit = ctx.edit();
        g.fillAll (Theme::panel);

        auto r = getLocalBounds();
        auto loopStrip = r.removeFromTop (14);

        g.setColour (Theme::lane);
        g.fillRect (loopStrip);

        // loop range
        auto& t = edit.getTransport();
        auto lr = t.getLoopRange();

        if (lr.getLength() > 0s)
        {
            auto x1 = (float) ctx.timeToX (lr.getStart());
            auto x2 = (float) ctx.timeToX (lr.getEnd());
            auto c = t.looping.get() ? Theme::accent : Theme::textDim.withAlpha (0.5f);
            g.setColour (c.withAlpha (0.85f));
            g.fillRoundedRectangle (juce::Rectangle<float> (x1, 2.0f, x2 - x1, 10.0f), 3.0f);
        }

        drawGrid (g, ctx, r.withTrimmedTop (r.getHeight() / 2), true);

        // Bar numbers
        const int num = juce::jmax (1, edit.tempoSequence.getTimeSig (0)->numerator.get());
        const double beatsPerBar = num;
        int barStep = 1;

        while (ctx.tl.pixelsPerBeat * beatsPerBar * barStep < 34.0)
            barStep *= 2;

        g.setFont (Theme::font (Theme::fontSmall, true));
        g.setColour (Theme::text);

        const int firstBar = juce::jmax (0, (int) std::floor (ctx.tl.xToBeat (0) / beatsPerBar));
        const int lastBar = (int) std::ceil (ctx.tl.xToBeat (getWidth()) / beatsPerBar);

        for (int bar = firstBar; bar <= lastBar; ++bar)
        {
            if (bar % barStep != 0)
                continue;

            auto x = (int) ctx.tl.beatToX (bar * beatsPerBar);
            g.drawText (juce::String (bar + 1), x + 3, r.getY(), 50, r.getHeight() / 2 + 2, juce::Justification::centredLeft);
        }

        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.fillRect (0, getHeight() - 1, getWidth(), 1);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        auto& t = ctx.edit().getTransport();
        inLoopStrip = e.y < 14;

        if (inLoopStrip)
        {
            auto lr = t.getLoopRange();
            auto x1 = ctx.timeToX (lr.getStart());
            auto x2 = ctx.timeToX (lr.getEnd());
            dragMode = std::abs (e.x - x1) < 8 ? 1 : std::abs (e.x - x2) < 8 ? 2 : (e.x > x1 && e.x < x2 ? 3 : 0);
            dragStartRange = lr;

            if (dragMode == 0)
                loopAnchor = ctx.session.snapTime (ctx.xToTime (e.x));
        }
        else
        {
            t.setUserDragging (true);
            setPlayhead (e);
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        auto& t = ctx.edit().getTransport();

        if (! inLoopStrip)
        {
            setPlayhead (e);
            return;
        }

        auto pos = ctx.session.snapTime (ctx.xToTime (e.x));

        switch (dragMode)
        {
            case 0:
                if (pos != loopAnchor)
                    t.setLoopRange ({ juce::jmin (pos, loopAnchor), juce::jmax (pos, loopAnchor) });
                break;
            case 1:
                if (pos < dragStartRange.getEnd()) t.setLoopRange ({ pos, dragStartRange.getEnd() });
                break;
            case 2:
                if (pos > dragStartRange.getStart()) t.setLoopRange ({ dragStartRange.getStart(), pos });
                break;
            case 3:
            {
                auto delta = ctx.session.snapTime (ctx.xToTime (ctx.timeToX (dragStartRange.getStart()) + e.getDistanceFromDragStartX()));
                t.setLoopRange ({ delta, delta + dragStartRange.getLength() });
                break;
            }
            default: break;
        }

        repaint();

        if (ctx.repaintAll)
            ctx.repaintAll();
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        auto& t = ctx.edit().getTransport();

        if (inLoopStrip)
        {
            if (dragMode == 0 && e.mouseWasDraggedSinceMouseDown())
                t.looping = true;
            else if (! e.mouseWasDraggedSinceMouseDown() && dragMode == 3)
                t.looping = ! t.looping.get();
        }
        else
        {
            t.setUserDragging (false);
        }

        repaint();
    }

private:
    ArrangeContext& ctx;
    bool inLoopStrip = false;
    int dragMode = 0;
    te::TimeRange dragStartRange;
    te::TimePosition loopAnchor;

    void setPlayhead (const juce::MouseEvent& e)
    {
        auto pos = ctx.xToTime (e.x);
        ctx.edit().getTransport().setPosition (e.mods.isAltDown() ? pos : ctx.session.snapTime (pos));
    }
};

//==============================================================================
class PlayheadOverlay : public juce::Component
{
public:
    PlayheadOverlay (ArrangeContext& c) : ctx (c)
    {
        setInterceptsMouseClicks (false, false);
    }

    void update()
    {
        if (ctx.session.getEdit() == nullptr)
            return;

        auto newX = juce::roundToInt (ctx.timeToX (ctx.edit().getTransport().getPosition()));

        if (newX != x)
        {
            repaint (juce::jmin (x, newX) - 2, 0, std::abs (newX - x) + 5, getHeight());
            x = newX;
        }
    }

    int getX() const    { return x; }

    void paint (juce::Graphics& g) override
    {
        if (x < 0 || x > getWidth())
            return;

        auto& t = ctx.edit().getTransport();
        g.setColour (t.isRecording() ? Theme::record : juce::Colour (0xffd04a2a));   // DP-style red line, visible on white
        g.fillRect ((float) x - 0.5f, 0.0f, 2.0f, (float) getHeight());

        juce::Path tri;
        tri.addTriangle ((float) x - 6.0f, 0.0f, (float) x + 7.0f, 0.0f, (float) x + 0.5f, 9.0f);
        g.fillPath (tri);
    }

private:
    ArrangeContext& ctx;
    int x = -100;
};

//==============================================================================
ArrangeView::ArrangeView (Session& s)
    : session (s), context { s, tl }
{
    context.openEditor = [this] (te::Clip& c) { if (onOpenEditor) onOpenEditor (c); };
    context.openPluginManager = [this] { if (onOpenPluginManager) onOpenPluginManager(); };
    context.trackAtScreenPos = [this] (juce::Point<int> p) -> te::AudioTrack*
    {
        if (auto row = rowAtScreenPos (p))
            return &row->getTrack();
        return nullptr;
    };
    context.repaintAll = [this]
    {
        for (auto r : rows)
            r->lane.repaint();
    };

    ruler = std::make_unique<TimelineRuler> (context);
    playhead = std::make_unique<PlayheadOverlay> (context);

    addAndMakeVisible (addTrackButton);
    addTrackButton.setTooltip ("Add a track");
    addTrackButton.onClick = [this] { showAddTrackMenu(); };

    snapLabel.setFont (Theme::font (Theme::fontNormal));
    snapLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (snapLabel);

    snapBox.addItem ("Off", 1);
    snapBox.addItem ("Bar", 2);
    snapBox.addItem ("1/4", 3);
    snapBox.addItem ("1/8", 4);
    snapBox.addItem ("1/16", 5);
    snapBox.addItem ("1/8 T", 6);
    snapBox.setTooltip ("Grid that clips, the playhead and the loop snap to. Hold Alt (Option) while dragging to ignore it.");
    snapBox.onChange = [this]
    {
        static const double values[] = { 0.0, 100.0, 1.0, 0.5, 0.25, 1.0 / 3.0 };
        session.setSnapBeats (values[juce::jlimit (0, 5, snapBox.getSelectedId() - 1)]);
    };
    addAndMakeVisible (snapBox);

    for (auto b : { &zoomOutButton, &zoomInButton, &fitButton, &importButton })
        addAndMakeVisible (b);

    zoomInButton.onClick  = [this] { zoom (1.4); };
    zoomOutButton.onClick = [this] { zoom (1.0 / 1.4); };
    fitButton.onClick     = [this] { zoomToFit(); };
    zoomInButton.setTooltip ("Zoom in (Cmd/Ctrl + mouse wheel)");
    zoomOutButton.setTooltip ("Zoom out");
    fitButton.setTooltip ("Fit the whole song in the window");
    importButton.setTooltip ("Import an audio or MIDI file at the playhead (or drag files onto a track)");
    importButton.onClick = [this]
    {
        auto fc = std::make_shared<juce::FileChooser> ("Import audio or MIDI", juce::File(),
                                                       "*.wav;*.aif;*.aiff;*.mp3;*.flac;*.ogg;*.mid;*.midi");
        fc->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [this, fc] (const juce::FileChooser&)
        {
            auto f = fc->getResult();

            if (f.existsAsFile())
            {
                if (f.hasFileExtension ("mid;midi"))
                    session.importMidiFile (f, session.getSelectedTrack());
                else
                    session.importAudioFile (f, session.getSelectedTrack());
            }
        });
    };

    addAndMakeVisible (*ruler);
    viewport.setViewedComponent (&rowsHolder, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (12);
    addAndMakeVisible (viewport);
    addAndMakeVisible (*playhead);

    hScroll.setAutoHide (false);
    hScroll.addListener (this);
    addAndMakeVisible (hScroll);

    session.addChangeListener (this);
    session.addListener (this);
    changeListenerCallback (&session);
    startTimerHz (30);
}

ArrangeView::~ArrangeView()
{
    session.removeChangeListener (this);
    session.removeListener (this);

    if (currentEdit != nullptr)
        currentEdit->state.removeListener (this);
}

juce::Rectangle<int> ArrangeView::getLanesArea() const
{
    return viewport.getBounds().withTrimmedLeft (headerWidth).withTrimmedRight (viewport.getScrollBarThickness());
}

void ArrangeView::paint (juce::Graphics& g)
{
    g.fillAll (Theme::background);

    auto tb = getLocalBounds().removeFromTop (toolbarHeight);
    g.setColour (Theme::panel);
    g.fillRect (tb);
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.fillRect (tb.removeFromBottom (1));

    // Corner above the headers
    auto corner = juce::Rectangle<int> (0, toolbarHeight, headerWidth, rulerHeight);
    g.setColour (Theme::panel);
    g.fillRect (corner);
    g.setColour (Theme::textDim);
    g.setFont (Theme::font (Theme::fontSmall));
    g.drawText ("Bars", corner.reduced (12, 0), juce::Justification::centredRight);

    g.setColour (juce::Colour (0xfff1f0ec));
    g.fillRect (getLanesArea());

    if (rows.isEmpty() && session.getEdit() != nullptr)
    {
        g.setColour (juce::Colour (0xff6b6a66));
        g.setFont (Theme::font (Theme::fontLarge));
        g.drawFittedText ("No tracks yet. Click \"+ Track\" to add one, or drag audio/MIDI files here.",
                          getLanesArea().reduced (20), juce::Justification::centred, 3);
    }
}

void ArrangeView::paintOverChildren (juce::Graphics& g)
{
    if (dropHighlightY >= 0)
    {
        g.setColour (Theme::accent.withAlpha (0.25f));
        g.fillRect (0, dropHighlightY, getWidth(), rowHeight);
    }
}

void ArrangeView::resized()
{
    auto r = getLocalBounds();
    auto tb = r.removeFromTop (toolbarHeight).reduced (8, 5);

    addTrackButton.setBounds (tb.removeFromLeft (110));
    tb.removeFromLeft (16);
    snapLabel.setBounds (tb.removeFromLeft (50));
    tb.removeFromLeft (4);
    snapBox.setBounds (tb.removeFromLeft (90));
    tb.removeFromLeft (16);
    importButton.setBounds (tb.removeFromLeft (100));

    fitButton.setBounds (tb.removeFromRight (56));
    tb.removeFromRight (4);
    zoomInButton.setBounds (tb.removeFromRight (36));
    tb.removeFromRight (4);
    zoomOutButton.setBounds (tb.removeFromRight (36));

    auto rulerArea = r.removeFromTop (rulerHeight);
    ruler->setBounds (rulerArea.withTrimmedLeft (headerWidth).withTrimmedRight (12));

    hScroll.setBounds (r.removeFromBottom (14).withTrimmedLeft (headerWidth).withTrimmedRight (12));
    viewport.setBounds (r);

    auto lanes = getLanesArea();
    playhead->setBounds (lanes.getX(), rulerArea.getY(), lanes.getWidth(), lanes.getBottom() - rulerArea.getY());

    layoutRows();
    updateScrollBar();
}

void ArrangeView::layoutRows()
{
    const int w = juce::jmax (100, viewport.getWidth() - viewport.getScrollBarThickness());
    rowsHolder.setSize (w, juce::jmax (viewport.getHeight(), rows.size() * rowHeight));

    for (int i = 0; i < rows.size(); ++i)
        rows[i]->setBounds (0, i * rowHeight, w, rowHeight);

    for (auto row : rows)
        row->lane.resized();

    ruler->repaint();
    playhead->update();
}

void ArrangeView::updateScrollBar()
{
    if (session.getEdit() == nullptr)
        return;

    auto& edit = *session.getEdit();
    const double songBeats = edit.tempoSequence.toBeats (te::TimePosition() + edit.getLength()).inBeats();
    const double visibleBeats = getLanesArea().getWidth() / tl.pixelsPerBeat;
    const double total = juce::jmax (songBeats + 64.0, tl.scrollBeats + visibleBeats);

    hScroll.setRangeLimits (0.0, total);
    hScroll.setCurrentRange (tl.scrollBeats, visibleBeats, juce::dontSendNotification);
}

void ArrangeView::scrollBarMoved (juce::ScrollBar*, double newStart)
{
    tl.scrollBeats = juce::jmax (0.0, newStart);
    layoutRows();
}

void ArrangeView::zoom (double factor, double anchorX)
{
    if (anchorX < 0)
        anchorX = juce::jmax (0, playhead->getX());

    const double anchorBeat = tl.xToBeat (anchorX);
    tl.pixelsPerBeat = juce::jlimit (2.0, 600.0, tl.pixelsPerBeat * factor);
    tl.scrollBeats = juce::jmax (0.0, anchorBeat - anchorX / tl.pixelsPerBeat);
    layoutRows();
    updateScrollBar();
}

void ArrangeView::zoomToFit()
{
    if (session.getEdit() == nullptr)
        return;

    auto& edit = *session.getEdit();
    const double songBeats = juce::jmax (16.0, edit.tempoSequence.toBeats (te::TimePosition() + edit.getLength()).inBeats() + 4.0);
    tl.scrollBeats = 0.0;
    tl.pixelsPerBeat = juce::jlimit (2.0, 600.0, getLanesArea().getWidth() / songBeats);
    layoutRows();
    updateScrollBar();
}

void ArrangeView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        zoom (w.deltaY > 0 ? 1.15 : 1.0 / 1.15, e.getEventRelativeTo (ruler.get()).position.x);
        return;
    }

    if (std::abs (w.deltaX) > std::abs (w.deltaY) || e.mods.isShiftDown())
    {
        auto delta = (std::abs (w.deltaX) > 0.0f ? w.deltaX : w.deltaY) * 300.0 / tl.pixelsPerBeat;
        tl.scrollBeats = juce::jmax (0.0, tl.scrollBeats - delta);
        layoutRows();
        updateScrollBar();
        return;
    }

    viewport.mouseWheelMove (e.getEventRelativeTo (&viewport), w);
}

void ArrangeView::showAddTrackMenu()
{
    if (session.getEdit() == nullptr)
        return;

    juce::PopupMenu m;
    m.addItem ("Mono Audio Track", [this] { session.addTrack (TrackKind::monoAudio); });
    m.addItem ("Stereo Audio Track", [this] { session.addTrack (TrackKind::stereoAudio); });
    m.addItem ("Instrument Track...", [this]
    {
        PluginMenus::show (session, true, [this] (te::Plugin::Ptr p)
        {
            if (auto t = session.addTrack (TrackKind::instrument, {}, p))
                if (auto inst = Session::getInserts (*t).getFirst())
                    inst->showWindowExplicitly();
        }, [this] { if (onOpenPluginManager) onOpenPluginManager(); });
    });
    m.addItem ("MIDI Track (to external gear)", [this] { session.addTrack (TrackKind::midi); });
    m.addItem ("Aux Input Track", [this] { session.addTrack (TrackKind::auxInput); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&addTrackButton));
}

TrackRow* ArrangeView::rowAtScreenPos (juce::Point<int> screenPos) const
{
    for (auto r : rows)
        if (r->getScreenBounds().contains (screenPos))
            return r;

    return nullptr;
}

void ArrangeView::rebuildRows()
{
    rows.clear();

    if (auto edit = session.getEdit())
    {
        for (auto t : session.getTracks())
        {
            auto row = rows.add (new TrackRow (context, t));
            rowsHolder.addAndMakeVisible (row);
        }
    }

    layoutRows();
    updateScrollBar();
    repaint();
}

void ArrangeView::songAboutToClose()
{
    cancelPendingUpdate();
    rows.clear();

    if (currentEdit != nullptr)
        currentEdit->state.removeListener (this);

    currentEdit = nullptr;
}

void ArrangeView::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (session.getEdit() != currentEdit)
    {
        if (currentEdit != nullptr)
            currentEdit->state.removeListener (this);

        rows.clear();
        currentEdit = session.getEdit();

        if (currentEdit != nullptr)
        {
            currentEdit->state.addListener (this);

            const double snap = session.getSnapBeats();
            snapBox.setSelectedId (snap <= 0.0 ? 1 : snap >= 99.0 ? 2 : snap >= 1.0 ? 3
                                   : snap >= 0.5 ? 4 : snap >= 0.3 ? 6 : 5, juce::dontSendNotification);
            tl.scrollBeats = 0.0;
        }

        rebuildRows();
        return;
    }

    for (auto r : rows)
    {
        r->header.refresh();
        r->header.repaint();
        r->lane.repaint();
    }
}

void ArrangeView::handleAsyncUpdate()
{
    rebuildRows();
}

void ArrangeView::valueTreeChildAdded (juce::ValueTree&, juce::ValueTree& c)
{
    if (te::TrackList::isTrack (c))
        triggerAsyncUpdate();
}

void ArrangeView::valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree& c, int)
{
    if (te::TrackList::isTrack (c))
        triggerAsyncUpdate();
}

void ArrangeView::valueTreeChildOrderChanged (juce::ValueTree& p, int a, int b)
{
    if (te::TrackList::isTrack (p.getChild (a)) || te::TrackList::isTrack (p.getChild (b)))
        triggerAsyncUpdate();
}

void ArrangeView::timerCallback()
{
    auto edit = session.getEdit();

    if (edit == nullptr)
        return;

    playhead->update();

    auto& t = edit->getTransport();

    // Follow the playhead while playing.
    if (t.isPlaying() && ! t.isUserDragging())
    {
        auto x = playhead->getX();
        auto w = getLanesArea().getWidth();

        if (x > w - 20 || x < 0)
        {
            tl.scrollBeats = juce::jmax (0.0, tl.xToBeat (x) - (w * 0.1) / tl.pixelsPerBeat);
            layoutRows();
            updateScrollBar();
        }
    }

    if (++timerTicks % 6 == 0)
    {
        for (auto r : rows)
            r->header.refresh();

        ruler->repaint();
    }

    if (t.isRecording())
        for (auto r : rows)
            if (session.isArmed (r->getTrack()))
                r->lane.repaint();
}

//==============================================================================
bool ArrangeView::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (juce::File (f).hasFileExtension ("wav;aif;aiff;mp3;flac;ogg;mid;midi"))
            return true;

    return false;
}

void ArrangeView::fileDragMove (const juce::StringArray&, int x, int y)
{
    auto row = rowAtScreenPos (localPointToGlobal (juce::Point<int> (x, y)));
    auto newY = row != nullptr ? getLocalPoint (row, juce::Point<int>()).y : -1;

    if (newY != dropHighlightY)
    {
        dropHighlightY = newY;
        repaint();
    }
}

void ArrangeView::fileDragExit (const juce::StringArray&)
{
    dropHighlightY = -1;
    repaint();
}

void ArrangeView::filesDropped (const juce::StringArray& files, int x, int y)
{
    dropHighlightY = -1;
    repaint();

    auto edit = session.getEdit();

    if (edit == nullptr)
        return;

    auto row = rowAtScreenPos (localPointToGlobal (juce::Point<int> (x, y)));
    auto* target = row != nullptr ? &row->getTrack() : nullptr;

    // Drop position becomes the start point.
    auto laneX = x - getLanesArea().getX();

    if (laneX >= 0)
        edit->getTransport().setPosition (session.snapTime (context.xToTime (laneX)));

    for (auto& path : files)
    {
        juce::File f (path);

        if (f.hasFileExtension ("mid;midi"))
            session.importMidiFile (f, target);
        else
            session.importAudioFile (f, target);

        target = nullptr; // extra files get their own tracks
    }
}
