#include "TransportBar.h"

//==============================================================================
void IconButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    const bool on = getToggleState();

    auto bg = on ? onColour.withAlpha (0.28f) : Theme::panelLight;
    if (down)             bg = bg.darker (0.2f);
    else if (highlighted) bg = bg.brighter (0.1f);

    g.setColour (bg);
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (on ? onColour : juce::Colours::black.withAlpha (0.5f));
    g.drawRoundedRectangle (r, 5.0f, on ? 1.5f : 1.0f);

    auto c = r.getCentre();
    const float s = juce::jmin (r.getWidth(), r.getHeight()) * 0.32f;
    auto col = on ? onColour : Theme::text;

    if (icon == Icon::record)
        col = on ? Theme::record : Theme::record.withAlpha (0.85f);

    g.setColour (col);
    juce::Path p;

    switch (icon)
    {
        case Icon::toStart:
            g.fillRect (c.x - s, c.y - s, s * 0.3f, s * 2.0f);
            p.addTriangle (c.x + s, c.y - s, c.x + s, c.y + s, c.x - s * 0.6f, c.y);
            g.fillPath (p);
            break;
        case Icon::play:
            p.addTriangle (c.x - s * 0.75f, c.y - s, c.x - s * 0.75f, c.y + s, c.x + s, c.y);
            g.fillPath (p);
            break;
        case Icon::stop:
            g.fillRect (juce::Rectangle<float> (s * 1.7f, s * 1.7f).withCentre (c));
            break;
        case Icon::record:
            g.fillEllipse (juce::Rectangle<float> (s * 1.9f, s * 1.9f).withCentre (c));
            break;
        case Icon::loop:
        {
            p.addCentredArc (c.x, c.y, s, s * 0.75f, 0.0f, 0.6f, juce::MathConstants<float>::twoPi - 0.3f, true);
            g.strokePath (p, juce::PathStrokeType (2.2f));
            juce::Path arrow;
            auto tip = juce::Point<float> (c.x + s * std::sin (0.6f), c.y - s * 0.75f * std::cos (0.6f));
            arrow.addTriangle (tip.x - 1.0f, tip.y - 4.5f, tip.x - 1.0f, tip.y + 4.5f, tip.x + 6.0f, tip.y);
            g.fillPath (arrow);
            break;
        }
        case Icon::click:
        {
            p.addTriangle (c.x - s * 0.8f, c.y + s, c.x + s * 0.8f, c.y + s, c.x, c.y - s);
            g.strokePath (p, juce::PathStrokeType (1.8f));
            g.drawLine (c.x, c.y + s * 0.4f, c.x + s * 0.7f, c.y - s * 0.7f, 2.0f);
            break;
        }
    }
}

//==============================================================================
void TempoBox::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (Theme::lane);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (Theme::gridBar);
    g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);

    auto top = r.removeFromTop (r.getHeight() * 0.62f);
    g.setColour (Theme::accent);
    g.setFont (Theme::font (Theme::fontLarge + 1.0f, true));
    g.drawText (juce::String (getValue ? getValue() : 120.0, 2), top, juce::Justification::centredBottom);
    g.setColour (Theme::textDim);
    g.setFont (Theme::font (Theme::fontSmall - 2.0f, true));
    g.drawText ("BPM", r, juce::Justification::centredTop);
}

void TempoBox::mouseDown (const juce::MouseEvent&)
{
    dragStart = getValue ? getValue() : 120.0;
}

void TempoBox::mouseDrag (const juce::MouseEvent& e)
{
    if (! setValue)
        return;

    const double step = e.mods.isShiftDown() ? 0.01 : 0.25;
    setValue (std::round ((dragStart - e.getDistanceFromDragStartY() * step) * 100.0) / 100.0);
    repaint();
}

void TempoBox::mouseDoubleClick (const juce::MouseEvent&)
{
    editor = std::make_unique<juce::TextEditor>();
    editor->setFont (Theme::font (Theme::fontLarge, true));
    editor->setJustification (juce::Justification::centred);
    editor->setText (juce::String (getValue ? getValue() : 120.0, 2));
    editor->selectAll();
    addAndMakeVisible (*editor);
    editor->setBounds (getLocalBounds());
    editor->grabKeyboardFocus();

    auto finish = [this] (bool apply)
    {
        if (editor == nullptr)
            return;

        auto v = editor->getText().getDoubleValue();

        if (apply && v >= 30.0 && v <= 300.0 && setValue)
            setValue (v);

        juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<TempoBox> (this)]
        {
            if (sp != nullptr) { sp->editor = nullptr; sp->repaint(); }
        });
    };

    editor->onReturnKey = [finish] { finish (true); };
    editor->onEscapeKey = [finish] { finish (false); };
    editor->onFocusLost = [finish] { finish (true); };
}

//==============================================================================
TransportBar::TransportBar (Session& s)
    : session (s),
      masterMeter ([&s]() -> te::LevelMeasurer*
                   {
                       if (auto e = s.getEdit())
                           if (auto epc = e->getCurrentPlaybackContext())
                               return &epc->masterLevels;
                       return nullptr;
                   }, false)
{
    for (auto b : { (juce::Button*) &toStartButton, (juce::Button*) &stopButton, (juce::Button*) &playButton,
                     (juce::Button*) &recordButton, (juce::Button*) &loopButton, (juce::Button*) &clickButton })
        addAndMakeVisible (b);

    toStartButton.setTooltip ("Return to start (Enter)");
    stopButton.setTooltip ("Stop (Space)");
    playButton.setTooltip ("Play (Space)");
    recordButton.setTooltip ("Record (R)");
    loopButton.setTooltip ("Loop on/off (L). Drag across the top of the ruler to set the loop.");
    clickButton.setTooltip ("Click / metronome (C)");

    toStartButton.onClick = [this] { session.returnToStart(); };
    stopButton.onClick    = [this] { session.stop(); };
    playButton.onClick    = [this] { session.togglePlay(); };
    recordButton.onClick  = [this] { session.toggleRecord(); };
    loopButton.onClick    = [this]
    {
        if (auto e = session.getEdit())
        {
            auto& t = e->getTransport();

            if (t.getLoopRange().getLength() <= 0s)
                t.setLoopRange ({ 0s, e->tempoSequence.toTime (te::BeatPosition::fromBeats (16.0)) });

            t.looping = ! t.looping.get();
        }
    };
    clickButton.onClick   = [this] { session.setClickOn (! session.isClickOn()); };

    overdubButton.setClickingTogglesState (false);
    overdubButton.setTooltip ("OVERDUB: new takes play on top of what's there and new MIDI merges in.\n"
                              "REPLACE: recording clears what was in that range.");
    overdubButton.onClick = [this] { session.setOverdub (! session.isOverdub()); };
    addAndMakeVisible (overdubButton);

    countInBox.addItem ("No count-in", 1);
    countInBox.addItem ("Count-in 1 bar", 2);
    countInBox.addItem ("Count-in 2 bars", 3);
    countInBox.setTooltip ("Count-in before recording");
    countInBox.onChange = [this] { session.setCountInBars (countInBox.getSelectedId() - 1); };
    addAndMakeVisible (countInBox);

    for (auto ts : { "2/4", "3/4", "4/4", "5/4", "6/8", "7/8", "9/8", "12/8" })
        timeSigBox.addItem (ts, timeSigBox.getNumItems() + 1);

    timeSigBox.setTooltip ("Time signature");
    timeSigBox.onChange = [this] { session.setTimeSig (timeSigBox.getText()); };
    addAndMakeVisible (timeSigBox);

    tempoBox.getValue = [this] { return session.getTempo(); };
    tempoBox.setValue = [this] (double v) { session.setTempo (v); };
    tempoBox.setTooltip ("Drag up/down to change the tempo (Shift for fine). Double-click to type.");
    addAndMakeVisible (tempoBox);

    counterLabel.setFont (Theme::font (Theme::fontHuge, true));
    counterLabel.setColour (juce::Label::textColourId, Theme::accent);
    counterLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (counterLabel);

    timeLabel.setFont (Theme::font (Theme::fontNormal));
    timeLabel.setColour (juce::Label::textColourId, Theme::textDim);
    timeLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (timeLabel);

    cpuLabel.setFont (Theme::font (Theme::fontSmall));
    cpuLabel.setColour (juce::Label::textColourId, Theme::textDim);
    cpuLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (cpuLabel);

    songLabel.setFont (Theme::font (Theme::fontNormal, true));
    songLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (songLabel);

    addAndMakeVisible (masterMeter);
    masterMeter.setTooltip ("Master output level (click to reset the peak/clip lights)");

    for (auto b : { &arrangeButton, &mixerButton, &editorButton })
    {
        b->setClickingTogglesState (false);
        b->setColour (juce::TextButton::buttonOnColourId, Theme::accent);
        addAndMakeVisible (b);
    }

    arrangeButton.setTooltip ("Tracks and timeline (F1)");
    mixerButton.setTooltip ("Mixer (F2)");
    editorButton.setTooltip ("Edit window for the selected part (F3)");

    detachButton.setButtonText ("Detach");
    detachButton.setTooltip ("Pull the transport out into its own window you can move anywhere. Click again (or close it) to put it back.");
    detachButton.onClick = [this] { if (onDetachToggled) onDetachToggled(); };
    addAndMakeVisible (detachButton);

    arrangeButton.onClick = [this] { if (onViewChosen) onViewChosen (0); };
    mixerButton.onClick   = [this] { if (onViewChosen) onViewChosen (1); };
    editorButton.onClick  = [this] { if (onViewChosen) onViewChosen (2); };
    setCurrentView (0);

    session.addChangeListener (this);
    refreshFromSession();
    startTimerHz (25);
}

TransportBar::~TransportBar()
{
    session.removeChangeListener (this);
}

void TransportBar::setDetached (bool d)
{
    detached = d;
    detachButton.setButtonText (d ? "Dock" : "Detach");
    masterMeter.setVisible (! d);
    cpuLabel.setVisible (! d);
    resized();
    repaint();
}

void TransportBar::setCurrentView (int v)
{
    arrangeButton.setToggleState (v == 0, juce::dontSendNotification);
    mixerButton.setToggleState (v == 1, juce::dontSendNotification);
}

void TransportBar::paint (juce::Graphics& g)
{
    g.setGradientFill (juce::ColourGradient (Theme::panelLight, 0, 0, Theme::panel, 0, (float) getHeight(), false));
    g.fillAll();
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillRect (0, getHeight() - 1, getWidth(), 1);

    // counter window
    auto counterArea = counterLabel.getBounds().getUnion (timeLabel.getBounds()).expanded (4, 2).toFloat();
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.fillRoundedRectangle (counterArea, 6.0f);
    g.setColour (Theme::accent.withAlpha (0.25f));
    g.drawRoundedRectangle (counterArea, 6.0f, 1.0f);
}

void TransportBar::resized()
{
    auto r = getLocalBounds().reduced (8, 8);
    const int h = r.getHeight();
    const int btn = juce::jmin (h, 48);

    auto row = r;
    detachButton.setBounds (row.removeFromRight (74).withSizeKeepingCentre (70, 34));
    row.removeFromRight (8);

    // The song name is also in the window title, so it only shows when there's room.
    const bool showSong = ! detached && getWidth() >= 1560;
    songLabel.setVisible (showSong);

    if (showSong)
    {
        songLabel.setBounds (row.removeFromLeft (150));
        row.removeFromLeft (6);
    }

    for (auto b : { (juce::Component*) &toStartButton, (juce::Component*) &stopButton, (juce::Component*) &playButton,
                    (juce::Component*) &recordButton })
    {
        b->setBounds (row.removeFromLeft (btn + 6).withSizeKeepingCentre (btn + 4, btn));
    }

    row.removeFromLeft (10);
    loopButton.setBounds (row.removeFromLeft (btn).withSizeKeepingCentre (btn - 6, btn - 6));
    row.removeFromLeft (4);
    clickButton.setBounds (row.removeFromLeft (btn).withSizeKeepingCentre (btn - 6, btn - 6));
    row.removeFromLeft (10);

    auto stack = row.removeFromLeft (150);
    countInBox.setBounds (stack.removeFromTop (h / 2).reduced (0, 2));
    overdubButton.setBounds (stack.reduced (0, 2));
    row.removeFromLeft (14);

    auto counter = row.removeFromLeft (220);
    counterLabel.setBounds (counter.removeFromTop (h * 62 / 100));
    timeLabel.setBounds (counter);
    row.removeFromLeft (14);

    tempoBox.setBounds (row.removeFromLeft (100).reduced (0, 2));
    row.removeFromLeft (8);
    timeSigBox.setBounds (row.removeFromLeft (78).withSizeKeepingCentre (78, 34));
    row.removeFromLeft (14);

    const int viewW = detached ? 216 : 258;
    auto right = row.removeFromRight (viewW + 10);
    auto views = right.removeFromRight (viewW).withSizeKeepingCentre (viewW, 36);
    arrangeButton.setBounds (views.removeFromLeft (viewW / 3).reduced (2, 0));
    mixerButton.setBounds (views.removeFromLeft (viewW / 3).reduced (2, 0));
    editorButton.setBounds (views.reduced (2, 0));

    auto meterArea = row.reduced (0, 4);
    cpuLabel.setBounds (meterArea.removeFromBottom (18));
    masterMeter.setBounds (meterArea.withSizeKeepingCentre (juce::jmin (meterArea.getWidth(), 260), 22));
}

void TransportBar::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refreshFromSession();
}

void TransportBar::refreshFromSession()
{
    const bool hasEdit = session.getEdit() != nullptr;
    songLabel.setText (hasEdit ? session.getSongName() : juce::String ("No song open"), juce::dontSendNotification);
    countInBox.setSelectedId (session.getCountInBars() + 1, juce::dontSendNotification);

    for (int i = 0; i < timeSigBox.getNumItems(); ++i)
        if (timeSigBox.getItemText (i) == session.getTimeSig())
            timeSigBox.setSelectedItemIndex (i, juce::dontSendNotification);

    const bool overdub = session.isOverdub();
    overdubButton.setButtonText (overdub ? "OVERDUB" : "REPLACE");
    overdubButton.setColour (juce::TextButton::buttonColourId, overdub ? Theme::accent.withAlpha (0.35f) : Theme::record.withAlpha (0.35f));
}

void TransportBar::timerCallback()
{
    auto edit = session.getEdit();

    if (edit == nullptr)
    {
        counterLabel.setText ("--", juce::dontSendNotification);
        return;
    }

    auto& t = edit->getTransport();
    auto pos = t.getPosition();
    auto bb = edit->tempoSequence.toBarsAndBeats (pos);

    const int ticks = juce::roundToInt (bb.getFractionalBeats().inBeats() * 960.0) % 960;
    auto counter = juce::String (bb.bars + 1) + " | " + juce::String (bb.getWholeBeats() + 1)
                     + " | " + juce::String (ticks).paddedLeft ('0', 3);

    if (counterLabel.getText() != counter)
        counterLabel.setText (counter, juce::dontSendNotification);

    const double secs = juce::jmax (0.0, pos.inSeconds());
    auto time = juce::String::formatted ("%d:%02d.%03d", (int) secs / 60, (int) secs % 60, (int) (std::fmod (secs, 1.0) * 1000.0));

    if (timeLabel.getText() != time)
        timeLabel.setText (time, juce::dontSendNotification);

    playButton.setToggleState (t.isPlaying(), juce::dontSendNotification);
    recordButton.setToggleState (t.isRecording(), juce::dontSendNotification);
    loopButton.setToggleState (t.looping.get(), juce::dontSendNotification);
    clickButton.setToggleState (session.isClickOn(), juce::dontSendNotification);

    auto& dm = session.engine.getDeviceManager();
    cpuLabel.setText ("CPU " + juce::String (juce::roundToInt (dm.getCpuUsage() * 100.0f)) + "%   "
                        + juce::String (dm.getSampleRate() / 1000.0, 1) + " kHz   "
                        + juce::String (dm.getBlockSize()) + " smp",
                      juce::dontSendNotification);

    tempoBox.repaint();
}
