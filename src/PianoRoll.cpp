#include "PianoRoll.h"
#include "MidiTools.h"

static bool isBlackKey (int note)
{
    const int n = note % 12;
    return n == 1 || n == 3 || n == 6 || n == 8 || n == 10;
}

static juce::String noteName (int note)
{
    return juce::MidiMessage::getMidiNoteName (note, true, true, 3);
}

//==============================================================================
PianoRollEditor::PianoRollEditor (Session& s, te::MidiClip::Ptr c)
    : session (s), clip (c)
{
    setWantsKeyboardFocus (true);

    titleLabel.setFont (Theme::font (Theme::fontLarge, true));
    titleLabel.setText (clip->getName(), juce::dontSendNotification);
    addAndMakeVisible (titleLabel);

    for (auto& g : MidiTools::getGridChoices())
        gridBox.addItem ("Grid " + g.name, gridBox.getNumItems() + 1);

    gridBox.setSelectedId (4, juce::dontSendNotification); // 1/16
    gridBox.setTooltip ("Grid used for drawing, moving and quantizing notes");
    gridBox.onChange = [this] { repaint(); };
    addAndMakeVisible (gridBox);

    auto setupSlider = [this] (juce::Slider& sl, double lo, double hi, double v, const juce::String& suffix, const juce::String& tip)
    {
        sl.setSliderStyle (juce::Slider::LinearHorizontal);
        sl.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 24);
        sl.setRange (lo, hi, 1.0);
        sl.setValue (v, juce::dontSendNotification);
        sl.setTextValueSuffix (suffix);
        sl.setTooltip (tip);
        addAndMakeVisible (sl);
    };

    setupSlider (strengthSlider, 0, 100, 100, "%", "Quantize strength: 100% snaps fully, lower keeps some of the feel");
    setupSlider (swingSlider, 50, 75, 50, "%", "Swing: 50% is straight, 58-62% is a light funk swing, 66% is a triplet feel");

    for (auto [label, text] : { std::pair { &strengthLabel, "Strength" }, std::pair { &swingLabel, "Swing" },
                                std::pair { &liveLabel, "Live Quantize" }, std::pair { &transLabel, "Transpose" } })
    {
        label->setText (text, juce::dontSendNotification);
        label->setFont (Theme::font (Theme::fontSmall));
        label->setColour (juce::Label::textColourId, Theme::textDim);
        label->setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (label);
    }

    quantizeButton.setTooltip ("Quantize the selected notes (or all notes) to the grid, with strength and swing (Q)");
    quantizeButton.onClick = [this]
    {
        runTool ([this] (auto& notes)
        {
            MidiTools::quantise (*clip, getGridBeats(), (float) strengthSlider.getValue() / 100.0f,
                                 (float) swingSlider.getValue(), false, notes);
        });
    };

    swingButton.setTooltip ("Push the off-beat notes late by the swing amount, leaving the rest alone");
    swingButton.onClick = [this]
    {
        runTool ([this] (auto& notes)
        {
            MidiTools::swing (*clip, getGridBeats(), (float) swingSlider.getValue(), notes);
        });
    };

    humanizeButton.setTooltip ("Small random timing and velocity changes for a played feel");
    humanizeButton.onClick = [this]
    {
        runTool ([this] (auto& notes) { MidiTools::humanise (*clip, 0.02, 6, notes); });
    };

    legatoButton.setTooltip ("Stretch each note up to the next one");
    legatoButton.onClick = [this] { runTool ([this] (auto& notes) { MidiTools::legato (*clip, notes); }); };

    transDownOct.onClick = [this] { runTool ([this] (auto& n) { MidiTools::transpose (*clip, -12, n); }); };
    transDown.onClick    = [this] { runTool ([this] (auto& n) { MidiTools::transpose (*clip, -1, n); }); };
    transUp.onClick      = [this] { runTool ([this] (auto& n) { MidiTools::transpose (*clip, 1, n); }); };
    transUpOct.onClick   = [this] { runTool ([this] (auto& n) { MidiTools::transpose (*clip, 12, n); }); };
    velDown.onClick      = [this] { runTool ([this] (auto& n) { MidiTools::changeVelocity (*clip, 100.0f, -8, n); }); };
    velUp.onClick        = [this] { runTool ([this] (auto& n) { MidiTools::changeVelocity (*clip, 100.0f, 8, n); }); };
    velDown.setTooltip ("Softer");
    velUp.setTooltip ("Harder");

    liveQuantBox.addItem ("Off", 1);
    liveQuantBox.addItem ("1/4", 2);
    liveQuantBox.addItem ("1/8", 3);
    liveQuantBox.addItem ("1/8 T", 4);
    liveQuantBox.addItem ("1/16", 5);
    liveQuantBox.addItem ("1/16 T", 6);
    liveQuantBox.addItem ("1/32", 7);
    liveQuantBox.setTooltip ("Quantizes this part as it plays without changing the notes. Turn it off to hear the original timing.");

    static const char* liveTypes[] = { "(none)", "1 beat", "1/2 beat", "1/3 beat", "1/4 beat", "1/6 beat", "1/8 beat" };
    {
        auto current = clip->getQuantisation().getType (false);
        int id = 1;

        for (int i = 0; i < 7; ++i)
            if (current == liveTypes[i])
                id = i + 1;

        liveQuantBox.setSelectedId (id, juce::dontSendNotification);
    }

    liveQuantBox.onChange = [this]
    {
        te::QuantisationType q;
        q.setType (liveTypes[juce::jlimit (0, 6, liveQuantBox.getSelectedId() - 1)]);
        q.setProportion ((float) strengthSlider.getValue() / 100.0f);
        clip->setQuantisation (q);
    };

    for (auto b : { &quantizeButton, &swingButton, &humanizeButton, &legatoButton, &transDownOct, &transDown,
                    &transUp, &transUpOct, &velDown, &velUp, &zoomIn, &zoomOut })
        addAndMakeVisible (b);

    addAndMakeVisible (liveQuantBox);

    zoomIn.onClick  = [this] { pixelsPerBeat = juce::jmin (800.0, pixelsPerBeat * 1.4); repaint(); };
    zoomOut.onClick = [this] { pixelsPerBeat = juce::jmax (10.0, pixelsPerBeat / 1.4); repaint(); };

    clip->state.addListener (this);
    scrollToNotes();
    startTimerHz (25);
}

PianoRollEditor::~PianoRollEditor()
{
    clip->state.removeListener (this);

    if (auto t = clip->getAudioTrack())
        t->turnOffGuideNotes();
}

//==============================================================================
juce::Rectangle<int> PianoRollEditor::getGridArea() const
{
    return getLocalBounds().withTrimmedTop (toolbarHeight).withTrimmedLeft (keyboardWidth).withTrimmedBottom (velocityHeight);
}

juce::Rectangle<int> PianoRollEditor::getVelocityArea() const
{
    return getLocalBounds().removeFromBottom (velocityHeight).withTrimmedLeft (keyboardWidth);
}

juce::Rectangle<int> PianoRollEditor::getKeyboardArea() const
{
    return getLocalBounds().withTrimmedTop (toolbarHeight).withTrimmedBottom (velocityHeight).removeFromLeft (keyboardWidth);
}

double PianoRollEditor::getGridBeats() const
{
    auto& choices = MidiTools::getGridChoices();
    return choices[juce::jlimit (0, choices.size() - 1, gridBox.getSelectedId() - 1)].beats;
}

double PianoRollEditor::snapBeat (double contentBeat, bool force) const
{
    if (! force && juce::ModifierKeys::getCurrentModifiers().isAltDown())
        return contentBeat;

    // Snap on the song's grid (bar 1), not the part's start.
    const double cs = clip->getContentStartBeat().inBeats();
    const double g = getGridBeats();
    return std::round ((cs + contentBeat) / g) * g - cs;
}

double PianoRollEditor::beatToX (double b) const   { return getGridArea().getX() + (b - scrollBeat) * pixelsPerBeat; }
double PianoRollEditor::xToBeat (double x) const   { return (x - getGridArea().getX()) / pixelsPerBeat + scrollBeat; }
float PianoRollEditor::noteToY (int note) const    { return (float) getGridArea().getY() + (float) (topNote - note) * rowHeight; }
int PianoRollEditor::yToNote (float y) const       { return juce::jlimit (0, 127, topNote - (int) std::floor ((y - (float) getGridArea().getY()) / rowHeight)); }

juce::Rectangle<float> PianoRollEditor::getNoteRect (te::MidiNote& n) const
{
    auto x1 = (float) beatToX (n.getStartBeat().inBeats());
    auto x2 = (float) beatToX (n.getEndBeat().inBeats());
    return { x1, noteToY (n.getNoteNumber()), juce::jmax (3.0f, x2 - x1), rowHeight };
}

te::MidiNote* PianoRollEditor::noteAt (juce::Point<int> p, bool& onRightEdge) const
{
    onRightEdge = false;
    auto& notes = clip->getSequence().getNotes();

    for (int i = notes.size(); --i >= 0;)
    {
        auto r = getNoteRect (*notes[i]);

        if (r.contains (p.toFloat()))
        {
            onRightEdge = p.x > r.getRight() - juce::jmin (8.0f, r.getWidth() * 0.35f);
            return notes[i];
        }
    }

    return nullptr;
}

bool PianoRollEditor::isSelected (te::MidiNote& n) const
{
    return selectedStates.contains (n.state);
}

void PianoRollEditor::setSelected (te::MidiNote& n, bool sel)
{
    if (sel)
        selectedStates.addIfNotAlreadyThere (n.state);
    else
        selectedStates.removeFirstMatchingValue (n.state);
}

juce::Array<te::MidiNote*> PianoRollEditor::getSelectedNotes() const
{
    juce::Array<te::MidiNote*> result;

    for (auto n : clip->getSequence().getNotes())
        if (selectedStates.contains (n->state))
            result.add (n);

    return result;
}

void PianoRollEditor::runTool (std::function<void (const juce::Array<te::MidiNote*>&)> fn)
{
    fn (getSelectedNotes());
    repaint();
}

void PianoRollEditor::selectAll()
{
    selectedStates.clear();

    for (auto n : clip->getSequence().getNotes())
        selectedStates.add (n->state);

    repaint();
}

void PianoRollEditor::deleteSelected()
{
    auto sel = getSelectedNotes();

    if (sel.isEmpty())
        return;

    auto um = &clip->edit.getUndoManager();
    um->beginNewTransaction ("Delete Notes");

    for (auto n : sel)
        clip->getSequence().removeNote (*n, um);

    selectedStates.clear();
    repaint();
}

void PianoRollEditor::previewNote (int note, int velocity)
{
    if (note == lastPreviewNote)
        return;

    lastPreviewNote = note;

    if (auto t = clip->getAudioTrack())
    {
        auto ch = clip->getMidiChannel();
        t->playGuideNote (note, ch.isValid() ? ch : te::MidiChannel (1), juce::jlimit (1, 127, velocity), true, true, true);
    }
}

void PianoRollEditor::scrollToNotes()
{
    auto& notes = clip->getSequence().getNotes();
    scrollBeat = clip->getOffsetInBeats().inBeats();

    // Fit the part's length across the window.
    const auto gridW = getGridArea().getWidth();

    if (gridW > 100)
        pixelsPerBeat = juce::jlimit (10.0, 800.0, (gridW - 20) / juce::jmax (1.0, clip->getLengthInBeats().inBeats()));

    if (notes.isEmpty())
    {
        topNote = 72;
        return;
    }

    int lo = 127, hi = 0;

    for (auto n : notes)
    {
        lo = juce::jmin (lo, n->getNoteNumber());
        hi = juce::jmax (hi, n->getNoteNumber());
    }

    // Make the rows small enough to show every note, but not tiny.
    const auto gridH = (float) getGridArea().getHeight();

    if (gridH > 50.0f)
        rowHeight = juce::jlimit (9.0f, 18.0f, gridH / (float) (hi - lo + 5));

    const int visibleRows = gridH > 0 ? (int) (gridH / rowHeight) : 24;
    topNote = juce::jlimit (12, 127, juce::jmax (hi + 2, lo + visibleRows - 3));
    topNote = juce::jmin (topNote, (lo + hi) / 2 + visibleRows / 2 + 1);
    topNote = juce::jmax (topNote, hi + 1);
}

//==============================================================================
void PianoRollEditor::paint (juce::Graphics& g)
{
    g.fillAll (Theme::background);

    // toolbar background
    g.setColour (Theme::panel);
    g.fillRect (getLocalBounds().removeFromTop (toolbarHeight));
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.fillRect (0, toolbarHeight - 1, getWidth(), 1);

    auto grid = getGridArea();
    auto& ts = clip->edit.tempoSequence;
    const int beatsPerBar = juce::jmax (1, ts.getTimeSig (0)->numerator.get());
    const double cs = clip->getContentStartBeat().inBeats();

    // Note rows
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (grid);

        for (int n = topNote; n >= 0 && noteToY (n) < (float) grid.getBottom(); --n)
        {
            auto y = noteToY (n);
            g.setColour (isBlackKey (n) ? Theme::lane : Theme::laneAlt.brighter (0.03f));
            g.fillRect ((float) grid.getX(), y, (float) grid.getWidth(), rowHeight);

            if (n % 12 == 0)
            {
                g.setColour (Theme::gridBar.withAlpha (0.6f));
                g.fillRect ((float) grid.getX(), y + rowHeight - 1.0f, (float) grid.getWidth(), 1.0f);
            }
        }

        // Outside the part's length is shaded
        const double partStart = clip->getOffsetInBeats().inBeats();
        const double partEnd = partStart + clip->getLengthInBeats().inBeats();
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRect (juce::Rectangle<float> ((float) grid.getX(), (float) grid.getY(),
                                            (float) juce::jmax (0.0, beatToX (partStart) - grid.getX()), (float) grid.getHeight()));
        auto endX = (float) beatToX (partEnd);
        g.fillRect (juce::Rectangle<float> (endX, (float) grid.getY(), (float) grid.getRight() - endX, (float) grid.getHeight()));

        // Vertical grid
        const double gridBeats = getGridBeats();
        const double firstEdit = std::floor ((cs + xToBeat (grid.getX())) / gridBeats) * gridBeats;
        const double lastEdit = cs + xToBeat (grid.getRight());

        for (double eb = firstEdit; eb <= lastEdit; eb += gridBeats)
        {
            const float x = (float) beatToX (eb - cs);
            const bool isBar = std::abs (std::fmod (eb, (double) beatsPerBar)) < 1e-6;
            const bool isBeat = std::abs (eb - std::round (eb)) < 1e-6;

            if (gridBeats * pixelsPerBeat < 6.0 && ! isBeat)
                continue;

            g.setColour (isBar ? Theme::gridBar : isBeat ? Theme::gridBeat.brighter (0.15f) : Theme::gridBeat);
            g.fillRect (x, (float) grid.getY(), isBar ? 1.5f : 1.0f, (float) grid.getHeight());
        }

        // Notes
        auto trackCol = clip->getTrack() != nullptr ? clip->getTrack()->getColour() : Theme::accent;

        for (auto n : clip->getSequence().getNotes())
        {
            auto r = getNoteRect (*n);

            if (! r.intersects (grid.toFloat()))
                continue;

            const bool sel = isSelected (*n);
            const float velProp = (float) n->getVelocity() / 127.0f;
            auto c = sel ? Theme::selection : trackCol.withMultipliedBrightness (0.55f + 0.5f * velProp);

            g.setColour (c);
            g.fillRoundedRectangle (r.reduced (0.0f, 1.0f), 2.5f);
            g.setColour (juce::Colours::black.withAlpha (0.7f));
            g.drawRoundedRectangle (r.reduced (0.0f, 1.0f), 2.5f, 1.0f);

            if (r.getWidth() > 34 && rowHeight >= 12)
            {
                g.setColour (juce::Colours::black.withAlpha (0.75f));
                g.setFont (Theme::font (rowHeight - 4.0f, true));
                g.drawText (noteName (n->getNoteNumber()), r.reduced (4.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, false);
            }
        }

        // Playhead
        auto& transport = clip->edit.getTransport();
        const double playBeat = ts.toBeats (transport.getPosition()).inBeats() - cs;
        const float px = (float) beatToX (playBeat);

        if (px >= (float) grid.getX() && px <= (float) grid.getRight())
        {
            g.setColour (transport.isRecording() ? Theme::record : Theme::playhead);
            g.fillRect (px, (float) grid.getY(), 2.0f, (float) grid.getHeight());
        }

        if (dragMode == DragMode::rubberBand && ! rubberBand.isEmpty())
        {
            g.setColour (Theme::selection.withAlpha (0.15f));
            g.fillRect (rubberBand);
            g.setColour (Theme::selection);
            g.drawRect (rubberBand, 1);
        }
    }

    // Keyboard
    auto kb = getKeyboardArea();
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (kb);

        for (int n = topNote; n >= 0 && noteToY (n) < (float) kb.getBottom(); --n)
        {
            auto y = noteToY (n);
            auto row = juce::Rectangle<float> ((float) kb.getX(), y, (float) kb.getWidth(), rowHeight);
            g.setColour (isBlackKey (n) ? juce::Colour (0xff1a1a1a) : juce::Colour (0xffe9e4d8));
            g.fillRect (isBlackKey (n) ? row.withWidth (row.getWidth() * 0.62f) : row);

            if (isBlackKey (n))
            {
                g.setColour (juce::Colour (0xffe9e4d8));
                g.fillRect (row.withTrimmedLeft (row.getWidth() * 0.62f));
            }

            g.setColour (juce::Colours::black.withAlpha (0.25f));
            g.fillRect (row.getX(), row.getBottom() - 0.5f, row.getWidth(), 0.5f);

            if (n % 12 == 0)
            {
                g.setColour (juce::Colours::black);
                g.setFont (Theme::font (juce::jmin (Theme::fontSmall, rowHeight - 2.0f), true));
                g.drawText (noteName (n), row.reduced (3.0f, 0.0f).toNearestInt(), juce::Justification::centredRight, false);
            }
        }
    }

    // Velocity lane
    auto va = getVelocityArea();
    g.setColour (Theme::panel);
    g.fillRect (va);
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.fillRect (va.getX(), va.getY(), va.getWidth(), 1);
    g.setColour (Theme::textDim);
    g.setFont (Theme::font (Theme::fontSmall, true));
    g.drawText ("VEL", juce::Rectangle<int> (0, va.getY(), keyboardWidth, va.getHeight()), juce::Justification::centred);

    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (va);
        auto inner = va.reduced (0, 6);

        for (auto n : clip->getSequence().getNotes())
        {
            auto x = (float) beatToX (n->getStartBeat().inBeats());
            auto h = (float) inner.getHeight() * (float) n->getVelocity() / 127.0f;
            g.setColour (isSelected (*n) ? Theme::selection : Theme::accent.withAlpha (0.85f));
            g.fillRect (x, (float) inner.getBottom() - h, 4.0f, h);
            g.fillEllipse (x - 2.0f, (float) inner.getBottom() - h - 3.0f, 8.0f, 6.0f);
        }
    }
}

void PianoRollEditor::resized()
{
    if (! hasFitted && getGridArea().getHeight() > 50)
    {
        hasFitted = true;
        scrollToNotes();
    }

    auto r = getLocalBounds().removeFromTop (toolbarHeight).reduced (8, 6);
    auto row1 = r.removeFromTop (r.getHeight() / 2).reduced (0, 2);
    auto row2 = r.reduced (0, 2);

    titleLabel.setBounds (row1.removeFromLeft (180));
    gridBox.setBounds (row1.removeFromLeft (120));
    row1.removeFromLeft (12);
    quantizeButton.setBounds (row1.removeFromLeft (96));
    row1.removeFromLeft (6);
    strengthLabel.setBounds (row1.removeFromLeft (70));
    strengthSlider.setBounds (row1.removeFromLeft (150));
    row1.removeFromLeft (6);
    swingLabel.setBounds (row1.removeFromLeft (50));
    swingSlider.setBounds (row1.removeFromLeft (150));
    row1.removeFromLeft (4);
    swingButton.setBounds (row1.removeFromLeft (70));
    row1.removeFromLeft (12);
    humanizeButton.setBounds (row1.removeFromLeft (100));
    row1.removeFromLeft (6);
    legatoButton.setBounds (row1.removeFromLeft (80));

    transLabel.setBounds (row2.removeFromLeft (90));
    for (auto b : { &transDownOct, &transDown, &transUp, &transUpOct })
    {
        b->setBounds (row2.removeFromLeft (46));
        row2.removeFromLeft (3);
    }

    row2.removeFromLeft (14);
    velDown.setBounds (row2.removeFromLeft (64));
    row2.removeFromLeft (3);
    velUp.setBounds (row2.removeFromLeft (64));
    row2.removeFromLeft (14);
    liveLabel.setBounds (row2.removeFromLeft (110));
    liveQuantBox.setBounds (row2.removeFromLeft (100));

    zoomIn.setBounds (row2.removeFromRight (36));
    row2.removeFromRight (4);
    zoomOut.setBounds (row2.removeFromRight (36));
}

//==============================================================================
void PianoRollEditor::mouseMove (const juce::MouseEvent& e)
{
    if (getGridArea().contains (e.getPosition()))
    {
        bool edge = false;
        auto n = noteAt (e.getPosition(), edge);
        setMouseCursor (n != nullptr ? (edge ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::DraggingHandCursor)
                                     : juce::MouseCursor::NormalCursor);
    }
    else
    {
        setMouseCursor (juce::MouseCursor::NormalCursor);
    }
}

void PianoRollEditor::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    dragStart = e.getPosition();
    dragMode = DragMode::none;
    lastPreviewNote = -1;

    if (getKeyboardArea().contains (e.getPosition()))
    {
        dragMode = DragMode::keyboard;
        previewNote (yToNote ((float) e.y));
        return;
    }

    if (getVelocityArea().contains (e.getPosition()))
    {
        dragMode = DragMode::velocity;
        clip->edit.getUndoManager().beginNewTransaction ("Velocity");
        mouseDrag (e);
        return;
    }

    if (! getGridArea().contains (e.getPosition()))
        return;

    bool edge = false;

    if (auto n = noteAt (e.getPosition(), edge))
    {
        if (e.mods.isShiftDown() || e.mods.isCommandDown())
            setSelected (*n, ! isSelected (*n));
        else if (! isSelected (*n))
        {
            selectedStates.clear();
            setSelected (*n, true);
        }

        dragMode = edge ? DragMode::resize : DragMode::move;
        dragStartNotes.clear();

        // anchor (the clicked note) first
        dragStartNotes.add ({ n->state, n->getStartBeat().inBeats(), n->getLengthBeats().inBeats(), n->getNoteNumber() });

        for (auto sn : getSelectedNotes())
            if (sn != n)
                dragStartNotes.add ({ sn->state, sn->getStartBeat().inBeats(), sn->getLengthBeats().inBeats(), sn->getNoteNumber() });

        clip->edit.getUndoManager().beginNewTransaction (edge ? "Resize Notes" : "Move Notes");
        previewNote (n->getNoteNumber(), n->getVelocity());
    }
    else
    {
        if (! (e.mods.isShiftDown() || e.mods.isCommandDown()))
            selectedStates.clear();

        dragMode = DragMode::rubberBand;
        rubberBand = {};
    }

    repaint();
}

void PianoRollEditor::mouseDrag (const juce::MouseEvent& e)
{
    auto um = &clip->edit.getUndoManager();

    switch (dragMode)
    {
        case DragMode::keyboard:
            previewNote (yToNote ((float) e.y));
            break;

        case DragMode::velocity:
        {
            auto inner = getVelocityArea().reduced (0, 6);
            const int vel = juce::jlimit (1, 127, juce::roundToInt (127.0f * (float) (inner.getBottom() - e.y) / (float) inner.getHeight()));
            auto sel = getSelectedNotes();

            for (auto n : clip->getSequence().getNotes())
            {
                auto x = beatToX (n->getStartBeat().inBeats());

                if (std::abs (x + 2.0 - e.x) <= 5.0 && (sel.isEmpty() || sel.contains (n)))
                    n->setVelocity (vel, um);
            }
            break;
        }

        case DragMode::move:
        case DragMode::resize:
        {
            if (dragStartNotes.isEmpty())
                break;

            auto& anchor = dragStartNotes.getReference (0);
            const double rawDelta = e.getDistanceFromDragStartX() / pixelsPerBeat;
            auto findNote = [this] (const juce::ValueTree& v) -> te::MidiNote*
            {
                for (auto n : clip->getSequence().getNotes())
                    if (n->state == v)
                        return n;
                return nullptr;
            };

            if (dragMode == DragMode::move)
            {
                const double delta = snapBeat (anchor.start + rawDelta) - anchor.start;
                const int dp = -juce::roundToInt (e.getDistanceFromDragStartY() / rowHeight);

                for (auto& ds : dragStartNotes)
                    if (auto n = findNote (ds.state))
                    {
                        n->setStartAndLength (te::BeatPosition::fromBeats (juce::jmax (0.0, ds.start + delta)),
                                              te::BeatDuration::fromBeats (ds.length), um);
                        n->setNoteNumber (juce::jlimit (0, 127, ds.pitch + dp), um);
                    }

                previewNote (juce::jlimit (0, 127, anchor.pitch + dp));
            }
            else
            {
                const double grid = getGridBeats();
                const double newEnd = snapBeat (anchor.start + anchor.length + rawDelta);
                const double minLen = e.mods.isAltDown() ? 1.0 / 64.0 : grid;
                const double lengthDelta = juce::jmax (minLen, newEnd - anchor.start) - anchor.length;

                for (auto& ds : dragStartNotes)
                    if (auto n = findNote (ds.state))
                        n->setStartAndLength (te::BeatPosition::fromBeats (ds.start),
                                              te::BeatDuration::fromBeats (juce::jmax (minLen, ds.length + lengthDelta)), um);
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

void PianoRollEditor::mouseUp (const juce::MouseEvent&)
{
    if (dragMode == DragMode::rubberBand && ! rubberBand.isEmpty())
    {
        for (auto n : clip->getSequence().getNotes())
            if (getNoteRect (*n).intersects (rubberBand.toFloat()))
                setSelected (*n, true);
    }

    if (auto t = clip->getAudioTrack())
        t->turnOffGuideNotes();

    dragMode = DragMode::none;
    rubberBand = {};
    dragStartNotes.clear();
    repaint();
}

void PianoRollEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! getGridArea().contains (e.getPosition()))
        return;

    auto um = &clip->edit.getUndoManager();
    bool edge = false;

    if (auto n = noteAt (e.getPosition(), edge))
    {
        um->beginNewTransaction ("Delete Note");
        selectedStates.removeFirstMatchingValue (n->state);
        clip->getSequence().removeNote (*n, um);
    }
    else
    {
        // Snap the start down to the grid cell that was clicked.
        const double g = getGridBeats();
        const double cs = clip->getContentStartBeat().inBeats();
        const double raw = xToBeat (e.x);
        const double start = std::floor ((cs + raw) / g) * g - cs;
        const int pitch = yToNote ((float) e.y);

        um->beginNewTransaction ("Add Note");

        if (auto n = clip->getSequence().addNote (pitch, te::BeatPosition::fromBeats (juce::jmax (0.0, start)),
                                                  te::BeatDuration::fromBeats (g), 100, 0, um))
        {
            selectedStates.clear();
            selectedStates.add (n->state);

            // Grow the part if a note was drawn past its end.
            auto endBeat = cs + start + g;

            if (endBeat > clip->getEndBeat().inBeats())
            {
                auto& ts = clip->edit.tempoSequence;
                auto bb = ts.toBarsAndBeats (ts.toTime (te::BeatPosition::fromBeats (endBeat)));
                auto newEnd = ts.toTime (te::tempo::BarsAndBeats { bb.bars + 1, {} });
                clip->setLength (newEnd - clip->getPosition().getStart(), true);
            }
        }

        lastPreviewNote = -1;
        previewNote (pitch);
    }

    repaint();
}

void PianoRollEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        const double anchor = xToBeat (e.x);
        pixelsPerBeat = juce::jlimit (10.0, 800.0, pixelsPerBeat * (w.deltaY > 0 ? 1.15 : 1.0 / 1.15));
        scrollBeat = anchor - (e.x - getGridArea().getX()) / pixelsPerBeat;
    }
    else if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
    {
        auto d = std::abs (w.deltaX) > 0.0f ? w.deltaX : w.deltaY;
        scrollBeat -= d * 200.0 / pixelsPerBeat;
    }
    else if (e.mods.isAltDown())
    {
        rowHeight = juce::jlimit (8.0f, 32.0f, rowHeight + (w.deltaY > 0 ? 1.5f : -1.5f));
    }
    else
    {
        topNote = juce::jlimit (20, 127, topNote + (w.deltaY > 0 ? 3 : -3));
    }

    repaint();
}

bool PianoRollEditor::keyPressed (const juce::KeyPress& k)
{
    auto sel = getSelectedNotes();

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

    if (k.getKeyCode() == 'Q' || k.getKeyCode() == 'q')
    {
        quantizeButton.triggerClick();
        return true;
    }

    if (k.getKeyCode() == juce::KeyPress::upKey || k.getKeyCode() == juce::KeyPress::downKey)
    {
        const int amount = (k.getModifiers().isShiftDown() ? 12 : 1) * (k.getKeyCode() == juce::KeyPress::upKey ? 1 : -1);
        runTool ([this, amount] (auto& n) { MidiTools::transpose (*clip, amount, n); });
        return true;
    }

    if ((k.getKeyCode() == juce::KeyPress::leftKey || k.getKeyCode() == juce::KeyPress::rightKey) && ! sel.isEmpty())
    {
        const double d = getGridBeats() * (k.getKeyCode() == juce::KeyPress::rightKey ? 1.0 : -1.0);
        auto um = &clip->edit.getUndoManager();
        um->beginNewTransaction ("Nudge");

        for (auto n : sel)
            n->setStartAndLength (te::BeatPosition::fromBeats (juce::jmax (0.0, n->getStartBeat().inBeats() + d)),
                                  n->getLengthBeats(), um);
        repaint();
        return true;
    }

    return false;
}
