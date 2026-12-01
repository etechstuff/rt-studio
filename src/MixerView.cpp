#include "MixerView.h"
#include "Meters.h"
#include "PluginMenus.h"
#include "RouteBox.h"

//==============================================================================
/** One insert slot: shows a plug-in, or "+" to add one. */
class InsertSlot : public juce::Component, public juce::SettableTooltipClient
{
public:
    InsertSlot (Session& s, te::PluginList& l, int i, bool instrumentFirst, std::function<void()> pm)
        : session (s), list (l), index (i), allowInstrument (instrumentFirst), openPluginManager (std::move (pm)) {}

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        auto p = getPlugin();

        if (p == nullptr)
        {
            g.setColour (Theme::lane);
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (Theme::textDim.withAlpha (isMouseOver() ? 0.9f : 0.4f));
            g.setFont (Theme::font (Theme::fontSmall, true));
            g.drawText ("+", r, juce::Justification::centred);
            return;
        }

        const bool on = p->isEnabled();
        const bool isInst = Session::isInstrumentPlugin (*p);
        auto col = isInst ? Theme::accent : Theme::mute;

        g.setColour (on ? col.withAlpha (0.35f) : Theme::lane);
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (on ? col : Theme::gridBar);
        g.drawRoundedRectangle (r, 3.0f, 1.0f);

        // power dot
        auto dot = r.removeFromLeft (14.0f).withSizeKeepingCentre (7.0f, 7.0f);
        g.setColour (on ? Theme::play : Theme::textDim.withAlpha (0.4f));
        g.fillEllipse (dot);

        g.setColour (on ? Theme::text : Theme::textDim);
        g.setFont (Theme::font (Theme::fontSmall, true));
        g.drawText (p->getName(), r.reduced (2.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, true);
    }

    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override  { repaint(); }

    void mouseUp (const juce::MouseEvent& e) override
    {
        auto p = getPlugin();

        if (p == nullptr)
        {
            choose (false);
            return;
        }

        if (e.mods.isPopupMenu())
        {
            juce::PopupMenu m;
            m.addItem ("Open", [p] { p->showWindowExplicitly(); });
            m.addItem (p->isEnabled() ? "Bypass" : "Turn On", [p] { p->setEnabled (! p->isEnabled()); });
            m.addItem ("Replace...", [this] { choose (true); });
            m.addSeparator();
            m.addItem ("Remove", [p] { p->deleteFromParent(); });
            m.showMenuAsync ({});
            return;
        }

        if (e.x < 16)
            p->setEnabled (! p->isEnabled());
        else
            p->showWindowExplicitly();

        repaint();
    }

    te::Plugin* getPlugin() const
    {
        auto inserts = Session::getInserts (list);
        return index < inserts.size() ? inserts[index] : nullptr;
    }

private:
    Session& session;
    te::PluginList& list;
    int index;
    bool allowInstrument;
    std::function<void()> openPluginManager;

    void choose (bool replace)
    {
        const bool instrument = allowInstrument && index == 0 && (replace ? Session::isInstrumentPlugin (*getPlugin()) : Session::getInserts (list).isEmpty());

        PluginMenus::show (session, instrument, [this, replace] (te::Plugin::Ptr np)
        {
            if (replace)
                if (auto old = getPlugin())
                    old->deleteFromParent();

            Session::insertPlugin (list, np, index);
            np->showWindowExplicitly();
        }, openPluginManager);
    }
};

//==============================================================================
class ChannelStrip : public juce::Component
{
public:
    static constexpr int numSlots = 4;

    /** Track strip. */
    ChannelStrip (Session& s, te::AudioTrack::Ptr t, std::function<void()> pm)
        : session (s), track (t), list (&t->pluginList), volume (t->getVolumePlugin()),
          meter ([this]() -> te::LevelMeasurer*
                 {
                     if (auto lm = track->getLevelMeterPlugin())
                         return &lm->measurer;
                     return nullptr;
                 })
    {
        kind = Session::getKind (*track);
        init (kind == TrackKind::instrument, pm);
    }

    /** Master strip. */
    ChannelStrip (Session& s, std::function<void()> pm)
        : session (s), list (&s.getEdit()->getMasterPluginList()), volume (s.getEdit()->getMasterVolumePlugin()),
          meter ([&s]() -> te::LevelMeasurer*
                 {
                     if (auto e = s.getEdit())
                         if (auto epc = e->getCurrentPlaybackContext())
                             return &epc->masterLevels;
                     return nullptr;
                 })
    {
        init (false, pm);
    }

    bool isMaster() const  { return track == nullptr; }

    void init (bool instrumentFirst, std::function<void()> pm)
    {
        for (int i = 0; i < numSlots; ++i)
        {
            auto slot = slots.add (new InsertSlot (session, *list, i, instrumentFirst, pm));
            slot->setTooltip ("Click to add or open a plug-in. Click the dot to bypass. Right-click for more.");
            addAndMakeVisible (slot);
        }

        nameLabel.setFont (Theme::font (Theme::fontNormal, true));
        nameLabel.setJustificationType (juce::Justification::centred);
        nameLabel.setText (isMaster() ? juce::String ("Master") : track->getName(), juce::dontSendNotification);
        nameLabel.setColour (juce::Label::backgroundColourId, juce::Colours::black.withAlpha (0.35f));
        nameLabel.setColour (juce::Label::outlineColourId, juce::Colours::black.withAlpha (0.5f));

        if (! isMaster())
        {
            nameLabel.setEditable (true, true, false);
            nameLabel.setTooltip ("Click to rename");
            nameLabel.onEditorShow = [this] { session.selection.selectOnly (track.get()); };
            nameLabel.onTextChange = [this]
            {
                auto n = nameLabel.getText().trim();

                if (n.isNotEmpty())
                    track->setName (n);
                else
                    nameLabel.setText (track->getName(), juce::dontSendNotification);
            };
        }

        addAndMakeVisible (nameLabel);

        kindLabel.setFont (Theme::font (Theme::fontSmall - 2.0f, true));
        kindLabel.setColour (juce::Label::textColourId, Theme::textDim);
        kindLabel.setJustificationType (juce::Justification::centred);
        kindLabel.setText (isMaster() ? juce::String ("OUTPUT") : getTrackKindShortName (kind), juce::dontSendNotification);
        addAndMakeVisible (kindLabel);

        pan.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        pan.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        pan.setRange (-1.0, 1.0);
        pan.setDoubleClickReturnValue (true, 0.0);
        pan.setTooltip ("Pan (double-click to centre)");
        pan.onValueChange = [this] { if (volume != nullptr) volume->setPan ((float) pan.getValue()); updatePanText(); };
        addAndMakeVisible (pan);

        panLabel.setFont (Theme::font (Theme::fontSmall));
        panLabel.setJustificationType (juce::Justification::centred);
        addAndMakeVisible (panLabel);

        fader.setSliderStyle (juce::Slider::LinearVertical);
        fader.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        fader.setRange (0.0, 1.0);
        fader.setDoubleClickReturnValue (true, te::decibelsToVolumeFaderPosition (0.0f));
        fader.setTooltip ("Volume (double-click for 0 dB)");
        fader.onValueChange = [this]
        {
            if (volume != nullptr)
                volume->setSliderPos ((float) fader.getValue());
            updateDbText();
        };
        addAndMakeVisible (fader);

        dbLabel.setFont (Theme::font (Theme::fontNormal, true));
        dbLabel.setJustificationType (juce::Justification::centred);
        dbLabel.setColour (juce::Label::textColourId, Theme::accent);
        addAndMakeVisible (dbLabel);

        peakLabel.setFont (Theme::font (Theme::fontSmall));
        peakLabel.setJustificationType (juce::Justification::centred);
        peakLabel.setTooltip ("Peak level (click the meter to reset)");
        addAndMakeVisible (peakLabel);

        addAndMakeVisible (meter);

        if (! isMaster())
        {
            auto setup = [this] (juce::TextButton& b, juce::Colour c, const juce::String& tip)
            {
                b.setColour (juce::TextButton::buttonOnColourId, c);
                b.setTooltip (tip);
                addAndMakeVisible (b);
            };

            setup (muteButton, Theme::mute, "Mute");
            setup (soloButton, Theme::solo, "Solo");
            setup (armButton, Theme::record, "Record-arm");
            setup (monitorButton, Theme::monitor, "Input monitor");

            muteButton.onClick = [this] { track->setMute (! track->isMuted (false)); refresh(); };
            soloButton.onClick = [this] { track->setSolo (! track->isSolo (false)); refresh(); };
            armButton.onClick = [this] { session.setArmed (*track, ! session.isArmed (*track)); refresh(); };
            monitorButton.onClick = [this] { session.setMonitoring (*track, ! session.isMonitoring (*track)); refresh(); };

            armButton.setEnabled (kind != TrackKind::auxInput);
            monitorButton.setEnabled (! Session::isMidiKind (kind));

            inBox = std::make_unique<RouteBox> (session, track, RouteBox::Kind::input);
            outBox = std::make_unique<RouteBox> (session, track, RouteBox::Kind::output);
            addAndMakeVisible (*inBox);
            addAndMakeVisible (*outBox);

            meter.setDisplayChannels (kind == TrackKind::monoAudio || (kind == TrackKind::auxInput && isMonoAuxInput()) ? 1 : 2);
        }
        else
        {
            meter.setDisplayChannels (2);
        }

        refresh();
    }

    void refresh()
    {
        if (volume != nullptr)
        {
            if (! fader.isMouseButtonDown())
                fader.setValue (volume->getSliderPos(), juce::dontSendNotification);

            if (! pan.isMouseButtonDown())
                pan.setValue (volume->getPan(), juce::dontSendNotification);
        }

        updateDbText();
        updatePanText();

        auto peak = meter.getPeakHoldDb();
        peakLabel.setText (peak <= -99.0f ? juce::String ("-inf") : juce::String (peak, 1), juce::dontSendNotification);
        peakLabel.setColour (juce::Label::textColourId, meter.hasClipped() ? Theme::record : Theme::textDim);

        if (! isMaster())
        {
            if (! nameLabel.isBeingEdited() && nameLabel.getText() != track->getName())
                nameLabel.setText (track->getName(), juce::dontSendNotification);

            muteButton.setToggleState (track->isMuted (false), juce::dontSendNotification);
            soloButton.setToggleState (track->isSolo (false), juce::dontSendNotification);
            armButton.setToggleState (session.isArmed (*track), juce::dontSendNotification);
            monitorButton.setToggleState (session.isMonitoring (*track), juce::dontSendNotification);

            monitorButton.setEnabled (! Session::isMidiKind (kind) && ! session.isMonitoringFixed (*track));

            if (kind == TrackKind::auxInput)
                meter.setDisplayChannels (isMonoAuxInput() ? 1 : 2);

            if (inBox != nullptr && ! inBox->isPopupActive())  inBox->refresh();
            if (outBox != nullptr && ! outBox->isPopupActive()) outBox->refresh();
        }

        for (auto s : slots)
            s->repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto face = getLocalBounds().toFloat().reduced (3.0f, 2.0f);
        Theme::drawRaisedPanel (g, face, isMaster() ? Theme::panelLight : Theme::panel);

        // colour cap at the top of the strip
        auto capStrip = face.reduced (4.0f).removeFromTop (6.0f);
        g.setColour (isMaster() ? Theme::accent : track->getColour());
        g.fillRoundedRectangle (capStrip, 2.0f);

        if (! isMaster() && session.selection.isSelected (track.get()))
        {
            g.setColour (Theme::selection);
            g.drawRoundedRectangle (face.reduced (1.0f), 6.0f, 2.0f);
        }

        g.setColour (Theme::textDim);
        g.setFont (Theme::font (Theme::fontSmall - 2.0f, true));
        g.drawText ("INSERTS", insertsTitle, juce::Justification::centredLeft);
        g.drawText ("PAN", insertsTitle.withY (pan.getY() - 2).withHeight (12), juce::Justification::centredLeft);

        if (inBox != nullptr)
        {
            g.drawText ("IN", inBox->getBounds().withX (inBox->getX()).translated (0, -13).withHeight (12), juce::Justification::centredLeft);
            g.drawText ("OUT", outBox->getBounds().translated (0, -13).withHeight (12), juce::Justification::centredLeft);
        }

        // recessed fader well
        auto well = fader.getBounds().getUnion (meter.getBounds()).toFloat().expanded (4.0f, 2.0f);
        g.setColour (juce::Colours::black.withAlpha (0.22f));
        g.fillRoundedRectangle (well, 4.0f);
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.drawLine (well.getX() + 4.0f, well.getBottom(), well.getRight() - 4.0f, well.getBottom(), 1.0f);

        // fader scale, lined up with the cap's index line
        g.setFont (Theme::font (Theme::fontSmall - 3.0f, true));

        for (float db : { 6.0f, 0.0f, -5.0f, -10.0f, -20.0f, -30.0f, -40.0f, -60.0f })
        {
            const auto prop = te::decibelsToVolumeFaderPosition (db);
            const auto y = (float) fader.getY() + (float) fader.getPositionOfValue (prop);
            const bool unity = db == 0.0f;

            g.setColour (unity ? Theme::accent : Theme::text.withAlpha (0.75f));
            g.fillRect ((float) fader.getX() + 2.0f, y - 0.5f, 7.0f, unity ? 2.0f : 1.0f);
            g.fillRect ((float) fader.getRight() - 9.0f, y - 0.5f, 7.0f, unity ? 2.0f : 1.0f);
            g.drawText (db > 0 ? "+" + juce::String ((int) db) : juce::String ((int) db),
                        fader.getRight() + 1, (int) y - 6, 22, 12, juce::Justification::centredLeft);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (9, 8);
        r.removeFromTop (8);

        nameLabel.setBounds (r.removeFromTop (24).reduced (2, 0));
        kindLabel.setBounds (r.removeFromTop (14));
        r.removeFromTop (4);

        insertsTitle = r.removeFromTop (16);

        for (auto s : slots)
        {
            s->setBounds (r.removeFromTop (22));
            r.removeFromTop (2);
        }

        r.removeFromTop (8);
        pan.setBounds (r.removeFromTop (62).withSizeKeepingCentre (62, 62));
        panLabel.setBounds (r.removeFromTop (16));

        if (! isMaster())
        {
            // Input and output at the very bottom of the strip, DP style.
            outBox->setBounds (r.removeFromBottom (26));
            r.removeFromBottom (15);
            inBox->setBounds (r.removeFromBottom (26));
            r.removeFromBottom (15);
        }
        else
        {
            r.removeFromBottom (82);
        }

        if (! isMaster())
        {
            auto row1 = r.removeFromBottom (26);
            r.removeFromBottom (3);
            auto row2 = r.removeFromBottom (26);
            muteButton.setBounds (row2.removeFromLeft (row2.getWidth() / 2).reduced (1, 0));
            soloButton.setBounds (row2.reduced (1, 0));
            armButton.setBounds (row1.removeFromLeft (row1.getWidth() / 2).reduced (1, 0));
            monitorButton.setBounds (row1.reduced (1, 0));
            r.removeFromBottom (4);
        }

        auto bottom = r.removeFromBottom (22);
        dbLabel.setBounds (bottom.removeFromLeft (bottom.getWidth() / 2));
        peakLabel.setBounds (bottom);

        r.removeFromBottom (4);
        auto faderArea = r.reduced (0, 2);
        meter.setBounds (faderArea.removeFromRight (18));
        faderArea.removeFromRight (2);
        fader.setBounds (faderArea.withTrimmedRight (24));
    }

    void mouseDown (const juce::MouseEvent&) override
    {
        if (! isMaster())
            session.selection.selectOnly (track.get());
    }

private:
    Session& session;
    te::AudioTrack::Ptr track;
    te::PluginList* list = nullptr;
    te::VolumeAndPanPlugin::Ptr volume;
    TrackKind kind = TrackKind::monoAudio;

    juce::OwnedArray<InsertSlot> slots;
    juce::Rectangle<int> insertsTitle;
    juce::Label nameLabel, kindLabel, panLabel, dbLabel, peakLabel;
    std::unique_ptr<RouteBox> inBox, outBox;

    bool isMonoAuxInput() const
    {
        if (auto dev = session.getTrackInput (*track))
            if (auto wi = dynamic_cast<te::WaveInputDevice*> (dev))
                return wi->getChannels().size() == 1;

        return true;
    }
    juce::Slider pan, fader;
    LevelMeter meter;
    juce::TextButton muteButton { "M" }, soloButton { "S" }, armButton { "R" }, monitorButton { "I" };

    void updateDbText()
    {
        auto db = te::volumeFaderPositionToDB ((float) fader.getValue());
        dbLabel.setText (db <= -96.0f ? juce::String ("-inf") : juce::String (db, 1), juce::dontSendNotification);
    }

    void updatePanText()
    {
        auto v = pan.getValue();
        auto t = std::abs (v) < 0.01 ? juce::String ("C")
                 : (v < 0 ? "L" : "R") + juce::String (juce::roundToInt (std::abs (v) * 100.0));
        panLabel.setText (t, juce::dontSendNotification);
    }
};

//==============================================================================
MixerView::MixerView (Session& s) : session (s)
{
    viewport.setViewedComponent (&stripHolder, false);
    viewport.setScrollBarsShown (false, true);
    viewport.setScrollBarThickness (12);
    addAndMakeVisible (viewport);

    session.addChangeListener (this);
    session.addListener (this);
    changeListenerCallback (&session);
    startTimerHz (12);
}

MixerView::~MixerView()
{
    session.removeChangeListener (this);
    session.removeListener (this);

    if (currentEdit != nullptr)
        currentEdit->state.removeListener (this);
}

void MixerView::paint (juce::Graphics& g)
{
    // console desk
    g.setGradientFill (juce::ColourGradient (Theme::background.brighter (0.08f), 0, 0,
                                             Theme::background.darker (0.15f), 0, (float) getHeight(), false));
    g.fillAll();

    if (session.getEdit() == nullptr)
    {
        g.setColour (Theme::textDim);
        g.setFont (Theme::font (Theme::fontLarge));
        g.drawText ("No song open", getLocalBounds(), juce::Justification::centred);
    }
}

void MixerView::resized()
{
    auto r = getLocalBounds();

    if (masterStrip != nullptr)
    {
        masterStrip->setBounds (r.removeFromRight (stripWidth + 10).withTrimmedLeft (10).withTrimmedBottom (12));
    }

    viewport.setBounds (r);
    stripHolder.setSize (juce::jmax (r.getWidth(), strips.size() * stripWidth), r.getHeight() - 12);

    for (int i = 0; i < strips.size(); ++i)
        strips[i]->setBounds (i * stripWidth, 0, stripWidth, stripHolder.getHeight());
}

void MixerView::rebuild()
{
    strips.clear();
    masterStrip = nullptr;

    if (auto edit = session.getEdit())
    {
        auto pm = [this] { if (onOpenPluginManager) onOpenPluginManager(); };

        for (auto t : session.getTracks())
        {
            auto strip = strips.add (new ChannelStrip (session, t, pm));
            stripHolder.addAndMakeVisible (strip);
        }

        masterStrip = std::make_unique<ChannelStrip> (session, pm);
        addAndMakeVisible (*masterStrip);
    }

    resized();
    repaint();
}

void MixerView::songAboutToClose()
{
    cancelPendingUpdate();
    strips.clear();
    masterStrip = nullptr;

    if (currentEdit != nullptr)
        currentEdit->state.removeListener (this);

    currentEdit = nullptr;
}

void MixerView::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (session.getEdit() != currentEdit)
    {
        if (currentEdit != nullptr)
            currentEdit->state.removeListener (this);

        strips.clear();
        masterStrip = nullptr;
        currentEdit = session.getEdit();

        if (currentEdit != nullptr)
            currentEdit->state.addListener (this);

        rebuild();
        return;
    }

    for (auto s : strips)
        s->repaint();
}

void MixerView::timerCallback()
{
    if (! isShowing())
        return;

    for (auto s : strips)
        s->refresh();

    if (masterStrip != nullptr)
        masterStrip->refresh();
}

void MixerView::valueTreeChildAdded (juce::ValueTree&, juce::ValueTree& c)
{
    if (te::TrackList::isTrack (c))
        triggerAsyncUpdate();
    else if (c.hasType (te::IDs::PLUGIN))
        for (auto s : strips) s->refresh();
}

void MixerView::valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree& c, int)
{
    if (te::TrackList::isTrack (c))
        triggerAsyncUpdate();
}

void MixerView::valueTreeChildOrderChanged (juce::ValueTree& p, int a, int b)
{
    if (te::TrackList::isTrack (p.getChild (a)) || te::TrackList::isTrack (p.getChild (b)))
        triggerAsyncUpdate();
}
