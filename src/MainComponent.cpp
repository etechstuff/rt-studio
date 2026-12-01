#include "MainComponent.h"
#include "SequenceEditor.h"
#include "MidiTools.h"
#include "PluginScanner.h"

//==============================================================================
EditorPanel::EditorPanel (Session& s)
{
    editor = std::make_unique<SequenceEditor> (s);
    editor->onClose = [this] { if (onClose) onClose(); };
    addAndMakeVisible (*editor);
}

EditorPanel::~EditorPanel() = default;

void EditorPanel::showClip (te::Clip* c)
{
    if (c != nullptr)
        editor->showTrack (dynamic_cast<te::AudioTrack*> (c->getTrack()), c);
}

void EditorPanel::showTrack (te::AudioTrack* t)    { editor->showTrack (t); }
bool EditorPanel::hasTrack() const                  { return editor->getTrack() != nullptr; }
void EditorPanel::resized()                         { editor->setBounds (getLocalBounds()); }

//==============================================================================
/** The transport in its own movable window. Keys typed while it's in front still work. */
/** Holds the floating transport and scales it to the window: make the window taller and every
    control grows with it; make it wider and the bar gets more room. */
class ScalingTransportHolder : public juce::Component
{
public:
    explicit ScalingTransportHolder (TransportBar& t) : transport (t)   { addAndMakeVisible (transport); }

    ~ScalingTransportHolder() override
    {
        transport.setTransform ({});
        removeChildComponent (&transport);
    }

    void paint (juce::Graphics& g) override   { g.fillAll (Theme::panel); }

    void resized() override
    {
        const float natW = (float) transport.getCompactWidth(), natH = 78.0f;
        const float scale = juce::jmax (0.4f, juce::jmin ((float) getHeight() / natH, (float) getWidth() / natW));
        const int w = juce::roundToInt ((float) getWidth() / scale);
        const int yOff = juce::roundToInt (((float) getHeight() - natH * scale) * 0.5f);
        transport.setTransform ({});
        transport.setBounds (0, 0, w, (int) natH);
        transport.setTransform (juce::AffineTransform::scale (scale).translated (0.0f, (float) yOff));
    }

    float getScale() const   { return transport.getTransform().getScaleFactor(); }

private:
    TransportBar& transport;
};

class TransportWindow : public juce::DocumentWindow
{
public:
    TransportWindow (MainComponent& m, TransportBar& t)
        : DocumentWindow ("RT Studio Transport", Theme::panel, DocumentWindow::closeButton), main (m)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (new ScalingTransportHolder (t), false);
        setResizable (true, false);
        // Drag any edge or corner: taller = bigger controls, wider = more room.
        setResizeLimits (juce::roundToInt (t.getCompactWidth() * 0.55), 44, 5000, 260);
        setAlwaysOnTop (true);
    }

    void closeButtonPressed() override
    {
        juce::MessageManager::callAsync ([&m = main] { m.setTransportDetached (false); });
    }

    bool keyPressed (const juce::KeyPress& k) override   { return main.keyPressed (k); }

private:
    MainComponent& main;
};

//==============================================================================
MainComponent::MainComponent (te::Engine& e)
    : engine (e), session (e), transport (session), arrange (session), mixer (session), editorPanel (session)
{
    setWantsKeyboardFocus (true);

    session.onStatus = [this] (const juce::String& s) { showStatus (s); };
    session.addChangeListener (this);

    transport.onDetachToggled = [this] { setTransportDetached (! isTransportDetached()); };

    transport.onViewChosen = [this] (int v)
    {
        if (v == 2) toggleEditor();
        else        setView (v);
    };

    arrange.onOpenEditor = [this] (te::Clip& c) { openEditorFor (&c); };
    arrange.onOpenPluginManager = [this] { showPluginManager(); };
    mixer.onOpenPluginManager = [this] { showPluginManager(); };
    editorPanel.onClose = [this] { if (editorVisible) toggleEditor(); };

    addAndMakeVisible (transport);
    addAndMakeVisible (arrange);
    addChildComponent (mixer);
    addChildComponent (editorPanel);

    resizer = std::make_unique<juce::StretchableLayoutResizerBar> (&layout, 1, false);
    addChildComponent (*resizer);

    statusLabel.setFont (Theme::font (Theme::fontNormal));
    statusLabel.setColour (juce::Label::textColourId, Theme::textDim);
    addAndMakeVisible (statusLabel);

   #if ! JUCE_MAC
    menuBar = std::make_unique<juce::MenuBarComponent> (this);
    addAndMakeVisible (*menuBar);
   #endif

    setTextScale ((float) props().getDoubleValue ("rtTextScale", 1.0));
    setSize (1440, 900);
    startTimerHz (2);
}

MainComponent::~MainComponent()
{
    pluginScanner = nullptr;

    if (transportWindow != nullptr)
    {
        props().setValue ("rtTransportBounds", transportWindow->getWindowStateAsString());
        transportWindow->clearContentComponent();   // the holder gives the transport back, unscaled
        transportWindow = nullptr;
    }

   #if JUCE_MAC
    juce::MenuBarModel::setMacMainMenu (nullptr);
   #endif

    session.removeChangeListener (this);
}

juce::PropertiesFile& MainComponent::props()
{
    return engine.getPropertyStorage().getPropertiesFile();
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (Theme::background);
    g.setColour (Theme::panel);
    g.fillRect (statusLabel.getBounds().withX (0).withWidth (getWidth()));
}

void MainComponent::resized()
{
    auto r = getLocalBounds();

    if (menuBar != nullptr)
        menuBar->setBounds (r.removeFromTop (26));

    if (transportWindow == nullptr)
        transport.setBounds (r.removeFromTop (78));

    statusLabel.setBounds (r.removeFromBottom (26).reduced (10, 0));
    layoutMain();
}

void MainComponent::layoutMain()
{
    auto r = getLocalBounds();

    if (menuBar != nullptr)
        r.removeFromTop (26);

    r.removeFromTop (getTransportHeight());
    r.removeFromBottom (26);

    juce::Component* main = currentView == 0 ? (juce::Component*) &arrange : (juce::Component*) &mixer;

    if (editorVisible)
    {
        juce::Component* comps[] = { main, resizer.get(), &editorPanel };
        layout.layOutComponents (comps, 3, r.getX(), r.getY(), r.getWidth(), r.getHeight(), true, true);
    }
    else
    {
        main->setBounds (r);
    }
}

void MainComponent::setView (int v)
{
    currentView = v;
    arrange.setVisible (v == 0);
    mixer.setVisible (v == 1);
    transport.setCurrentView (v);
    layoutMain();
}

void MainComponent::toggleEditor()
{
    editorVisible = ! editorVisible;

    if (editorVisible)
    {
        layout.setItemLayout (0, 150, -1.0, -0.52);
        layout.setItemLayout (1, 8, 8, 8);
        layout.setItemLayout (2, 200, -1.0, -0.48);

        if (! editorPanel.hasTrack())
        {
            if (auto c = session.getSelectedClips().getFirst())
                editorPanel.showClip (c);
            else if (auto t = session.getSelectedTrack())
                editorPanel.showTrack (t);
            else if (auto first = session.getTracks().getFirst())
                editorPanel.showTrack (first);
        }
    }

    editorPanel.setVisible (editorVisible);
    resizer->setVisible (editorVisible);
    layoutMain();
}

void MainComponent::openEditorFor (te::Clip* c)
{
    editorPanel.showClip (c);

    if (! editorVisible)
        toggleEditor();
}

void MainComponent::setTransportDetached (bool detach)
{
    if (detach == isTransportDetached())
        return;

    if (detach)
    {
        removeChildComponent (&transport);
        transport.setDetached (true);
        transport.setSize (transport.getCompactWidth(), 78);

        transportWindow = std::make_unique<TransportWindow> (*this, transport);
        transportWindow->setContentComponentSize (transport.getCompactWidth(), 78);
        auto saved = props().getValue ("rtTransportBounds");

        if (saved.isEmpty() || ! transportWindow->restoreWindowStateFromString (saved))
        {
            auto topLeft = getScreenPosition() + juce::Point<int> (60, getHeight() - 200);
            transportWindow->setTopLeftPosition (topLeft);
        }

        transportWindow->setVisible (true);
        transportWindow->toFront (false);
    }
    else
    {
        props().setValue ("rtTransportBounds", transportWindow->getWindowStateAsString());
        transportWindow->clearContentComponent();   // the holder gives the transport back, unscaled
        transportWindow = nullptr;

        transport.setDetached (false);
        addAndMakeVisible (transport);
    }

    props().setValue ("rtTransportDetached", detach);
    resized();
    menuItemsChanged();
    grabKeyboardFocus();
}

void MainComponent::joinSelected()
{
    juce::String err;

    if (session.joinSelected (err) == nullptr)
        showStatus (err);
}

void MainComponent::showStatus (const juce::String& s)
{
    statusLabel.setText (s, juce::dontSendNotification);
    statusTime = juce::Time::getCurrentTime();
}

void MainComponent::setTextScale (float scale)
{
    props().setValue ("rtTextScale", (double) scale);
    juce::Desktop::getInstance().setGlobalScaleFactor (scale);
}

void MainComponent::stopKeyboardStealing (juce::Component& c)
{
    // Buttons and sliders shouldn't hold keyboard focus, otherwise the space bar
    // would press them instead of starting playback.
    for (auto child : c.getChildren())
    {
        if (dynamic_cast<juce::Button*> (child) != nullptr || dynamic_cast<juce::Slider*> (child) != nullptr
             || dynamic_cast<juce::ComboBox*> (child) != nullptr)
        {
            child->setWantsKeyboardFocus (false);
            child->setMouseClickGrabsKeyboardFocus (false);
        }

        stopKeyboardStealing (*child);
    }
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    menuItemsChanged();


}

void MainComponent::timerCallback()
{
    stopKeyboardStealing (*this);

    if (statusLabel.getText().isNotEmpty() && juce::Time::getCurrentTime() - statusTime > juce::RelativeTime::seconds (8))
        statusLabel.setText ({}, juce::dontSendNotification);

    if (auto top = getTopLevelComponent())
    {
        auto title = juce::String ("RT Studio");

        if (session.getEdit() != nullptr)
            title << "  -  " << session.getSongName() << (session.getEdit()->hasChangedSinceSaved() ? " *" : "");

        if (top->getName() != title)
            top->setName (title);
    }
}

//==============================================================================
bool MainComponent::keyPressed (const juce::KeyPress& k)
{
    auto edit = session.getEdit();

    if (edit == nullptr)
        return false;

    const auto code = k.getKeyCode();
    const auto mods = k.getModifiers();
    const bool cmd = mods.isCommandDown();

    if (code == juce::KeyPress::spaceKey)                 { session.togglePlay(); return true; }
    if (code == juce::KeyPress::returnKey || code == juce::KeyPress::homeKey || code == juce::KeyPress::numberPad0)
                                                          { session.returnToStart(); return true; }
    if (code == juce::KeyPress::numberPadMultiply || (! cmd && (code == 'r' || code == 'R')))
                                                          { session.toggleRecord(); return true; }
    if (! cmd && (code == 'l' || code == 'L'))
    {
        auto& t = edit->getTransport();
        if (t.getLoopRange().getLength() <= 0s)
            t.setLoopRange ({ 0s, edit->tempoSequence.toTime (te::BeatPosition::fromBeats (16.0)) });
        t.looping = ! t.looping.get();
        return true;
    }
    if (! cmd && (code == 'c' || code == 'C'))            { session.setClickOn (! session.isClickOn()); return true; }
    if (! cmd && (code == 'o' || code == 'O'))            { session.setOverdub (! session.isOverdub()); return true; }
    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) { session.deleteSelected(); return true; }
    if (code == juce::KeyPress::F1Key)                    { setView (0); return true; }
    if (code == juce::KeyPress::F2Key)                    { setView (1); return true; }
    if (code == juce::KeyPress::F3Key)                    { toggleEditor(); return true; }

    if (cmd && (code == 'z' || code == 'Z'))
    {
        if (mods.isShiftDown()) edit->getUndoManager().redo();
        else                    edit->getUndoManager().undo();
        return true;
    }

    if (cmd && (code == 's' || code == 'S'))
    {
        if (mods.isShiftDown()) saveAsDialog();
        else                    session.save();
        return true;
    }

    if (cmd && (code == 'n' || code == 'N'))              { newSongDialog(); return true; }
    if (cmd && (code == 'o' || code == 'O'))              { openSongDialog(); return true; }
    if (cmd && (code == 'd' || code == 'D'))              { session.duplicateSelected(); return true; }
    if (cmd && (code == 't' || code == 'T'))              { session.splitSelectedAtPlayhead(); return true; }
    if (cmd && (code == 'f' || code == 'F'))              { session.crossfadeSelected (te::TimeDuration::fromSeconds (0.02)); return true; }
    if (cmd && (code == 'j' || code == 'J'))              { joinSelected(); return true; }
    if (cmd && (code == 'e' || code == 'E'))              { exportDialog(); return true; }
    if (cmd && (code == '=' || code == '+'))              { arrange.zoom (1.4); return true; }
    if (cmd && code == '-')                               { arrange.zoom (1.0 / 1.4); return true; }

    return false;
}

//==============================================================================
void MainComponent::addMenuItem (juce::PopupMenu& m, const juce::String& text, std::function<void()> action,
                                 bool enabled, bool ticked, const juce::String& shortcut)
{
    const int id = nextMenuId++;
    menuActions[id] = std::move (action);

    juce::PopupMenu::Item item (text);
    item.itemID = id;
    item.isEnabled = enabled;
    item.isTicked = ticked;
    item.shortcutKeyDescription = shortcut;
    m.addItem (item);
}

juce::StringArray MainComponent::getMenuBarNames()
{
    return { "File", "Edit", "Track", "MIDI", "View", "Options" };
}

juce::PopupMenu MainComponent::getMenuForIndex (int index, const juce::String&)
{
    juce::PopupMenu m;
    auto edit = session.getEdit();
    const bool has = edit != nullptr;
    const juce::String cmd = "Cmd+";

    if (index == 0)
    {
        addMenuItem (m, "New Song...", [this] { newSongDialog(); }, true, false, cmd + "N");
        addMenuItem (m, "Open Song...", [this] { openSongDialog(); }, true, false, cmd + "O");

        juce::PopupMenu recent;

        for (auto& path : getRecent())
            addMenuItem (recent, juce::File (path).getFileNameWithoutExtension(), [this, path] { openSong (juce::File (path)); });

        m.addSubMenu ("Open Recent", recent, recent.getNumItems() > 0);
        m.addSeparator();
        addMenuItem (m, "Save", [this] { session.save(); }, has, false, cmd + "S");
        addMenuItem (m, "Save As...", [this] { saveAsDialog(); }, has, false, "Shift+" + cmd + "S");
        addMenuItem (m, "Show Song Folder", [this] { session.getSongFolder().revealToUser(); }, has);
        m.addSeparator();
        addMenuItem (m, "Import Audio or MIDI...", [this]
        {
            auto fc = std::make_shared<juce::FileChooser> ("Import", juce::File(), "*.wav;*.aif;*.aiff;*.mp3;*.flac;*.mid;*.midi");
            fc->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [this, fc] (const juce::FileChooser&)
            {
                auto f = fc->getResult();
                if (! f.existsAsFile()) return;
                if (f.hasFileExtension ("mid;midi")) session.importMidiFile (f, session.getSelectedTrack());
                else                                session.importAudioFile (f, session.getSelectedTrack());
            });
        }, has);
        addMenuItem (m, "Export Mix (WAV)...", [this] { exportDialog(); }, has, false, cmd + "E");
    }
    else if (index == 1)
    {
        // No song open yet (e.g. while the Mac menu bar is first built): show the items greyed out.
        auto* um = has ? &edit->getUndoManager() : nullptr;
        addMenuItem (m, um != nullptr ? "Undo " + um->getUndoDescription() : juce::String ("Undo"),
                     [this] { if (auto e = session.getEdit()) e->getUndoManager().undo(); }, um != nullptr && um->canUndo(), false, cmd + "Z");
        addMenuItem (m, um != nullptr ? "Redo " + um->getRedoDescription() : juce::String ("Redo"),
                     [this] { if (auto e = session.getEdit()) e->getUndoManager().redo(); }, um != nullptr && um->canRedo(), false, "Shift+" + cmd + "Z");
        m.addSeparator();
        addMenuItem (m, "Delete", [this] { session.deleteSelected(); }, has, false, "Delete");
        addMenuItem (m, "Split at Playhead", [this] { session.splitSelectedAtPlayhead(); }, has, false, cmd + "T");
        addMenuItem (m, "Duplicate", [this] { session.duplicateSelected(); }, has, false, cmd + "D");
        m.addSeparator();
        addMenuItem (m, "Crossfade (20 ms)", [this] { session.crossfadeSelected (te::TimeDuration::fromSeconds (0.02)); }, has, false, cmd + "F");
        addMenuItem (m, "Join Selected Regions", [this] { joinSelected(); }, has, false, cmd + "J");
    }
    else if (index == 2)
    {
        addMenuItem (m, "New Mono Audio Track", [this] { session.addTrack (TrackKind::monoAudio); }, has);
        addMenuItem (m, "New Stereo Audio Track", [this] { session.addTrack (TrackKind::stereoAudio); }, has);
        addMenuItem (m, "New Instrument Track...", [this] { arrange.showAddTrackMenu(); }, has);
        addMenuItem (m, "New MIDI Track", [this] { session.addTrack (TrackKind::midi); }, has);
        addMenuItem (m, "New Aux Input Track", [this] { session.addTrack (TrackKind::auxInput); }, has);
        m.addSeparator();
        addMenuItem (m, "Delete Selected Track", [this]
        {
            if (auto t = session.getSelectedTrack())
                session.deleteTrack (*t);
        }, has && session.getSelectedTrack() != nullptr);
    }
    else if (index == 3)
    {
        auto clips = session.getSelectedClips();
        juce::Array<te::MidiClip*> midiClips;

        for (auto c : clips)
            if (auto mc = dynamic_cast<te::MidiClip*> (c))
                midiClips.add (mc);

        const bool any = ! midiClips.isEmpty();
        auto forAll = [midiClips] (std::function<void (te::MidiClip&)> fn)
        {
            return [midiClips, fn] { for (auto mc : midiClips) fn (*mc); };
        };

        juce::PopupMenu q;

        for (auto& gc : MidiTools::getGridChoices())
            addMenuItem (q, gc.name, forAll ([b = gc.beats] (te::MidiClip& mc) { MidiTools::quantise (mc, b, 1.0f, 50.0f, false); }), any);

        m.addSubMenu ("Quantize Selected Parts", q, any);

        juce::PopupMenu sw;

        for (int pct : { 54, 58, 62, 66, 70 })
            addMenuItem (sw, "1/16 swing " + juce::String (pct) + "%",
                         forAll ([pct] (te::MidiClip& mc) { MidiTools::swing (mc, 0.25, (float) pct); }), any);

        for (int pct : { 58, 62, 66 })
            addMenuItem (sw, "1/8 swing " + juce::String (pct) + "%",
                         forAll ([pct] (te::MidiClip& mc) { MidiTools::swing (mc, 0.5, (float) pct); }), any);

        m.addSubMenu ("Swing Selected Parts", sw, any);
        addMenuItem (m, "Humanize Selected Parts", forAll ([] (te::MidiClip& mc) { MidiTools::humanise (mc, 0.02, 6); }), any);
        m.addSeparator();

        juce::PopupMenu iq;
        auto current = session.getInputQuantise();
        addMenuItem (iq, "Off", [this] { session.setInputQuantise ({}); }, has, current.isEmpty());

        for (auto [name, type] : { std::pair { "1/8", "1/2 beat" }, std::pair { "1/16", "1/4 beat" },
                                   std::pair { "1/8 T", "1/3 beat" }, std::pair { "1/16 T", "1/6 beat" } })
            addMenuItem (iq, name, [this, t = juce::String (type)] { session.setInputQuantise (t); }, has, current == type);

        m.addSubMenu ("Input Quantize (while recording)", iq, has);
        m.addSeparator();
        addMenuItem (m, "Open Edit Window", [this] { if (! editorVisible) toggleEditor(); }, has, false, "F3");
    }
    else if (index == 4)
    {
        addMenuItem (m, "Tracks (Arrange)", [this] { setView (0); }, true, currentView == 0, "F1");
        addMenuItem (m, "Mixer", [this] { setView (1); }, true, currentView == 1, "F2");
        addMenuItem (m, "Edit Window", [this] { toggleEditor(); }, true, editorVisible, "F3");
        addMenuItem (m, isTransportDetached() ? "Dock Transport" : "Detach Transport (move it anywhere)",
                     [this] { setTransportDetached (! isTransportDetached()); });
        m.addSeparator();
        addMenuItem (m, "Zoom In", [this] { arrange.zoom (1.4); }, true, false, cmd + "=");
        addMenuItem (m, "Zoom Out", [this] { arrange.zoom (1.0 / 1.4); }, true, false, cmd + "-");
        addMenuItem (m, "Fit Song", [this] { arrange.zoomToFit(); });
        m.addSeparator();

        auto scale = (float) props().getDoubleValue ("rtTextScale", 1.0);
        juce::PopupMenu ts;
        addMenuItem (ts, "Normal", [this] { setTextScale (1.0f); }, true, std::abs (scale - 1.0f) < 0.01f);
        addMenuItem (ts, "Large", [this] { setTextScale (1.15f); }, true, std::abs (scale - 1.15f) < 0.01f);
        addMenuItem (ts, "Extra Large", [this] { setTextScale (1.3f); }, true, std::abs (scale - 1.3f) < 0.01f);
        m.addSubMenu ("Text Size", ts);
    }
    else if (index == 5)
    {
        addMenuItem (m, "Audio & MIDI Setup...", [this] { showAudioSettings(); });
        addMenuItem (m, "Plug-in Manager (scan for plug-ins)...", [this] { showPluginManager(); });
        m.addSeparator();

        juce::PopupMenu bits;
        auto b = session.getRecordBitDepth();
        addMenuItem (bits, "24-bit", [this] { session.setRecordBitDepth (24); }, true, b == 24);
        addMenuItem (bits, "32-bit float", [this] { session.setRecordBitDepth (32); }, true, b == 32);
        m.addSubMenu ("Recording Format", bits);

        juce::PopupMenu ci;
        auto bars = session.getCountInBars();
        addMenuItem (ci, "Off", [this] { session.setCountInBars (0); }, has, bars == 0);
        addMenuItem (ci, "1 Bar", [this] { session.setCountInBars (1); }, has, bars == 1);
        addMenuItem (ci, "2 Bars", [this] { session.setCountInBars (2); }, has, bars == 2);
        m.addSubMenu ("Count-in", ci, has);

        addMenuItem (m, "Lock Imported Audio to Tempo", [this] { session.setLockImportsToTempo (! session.isLockImportsToTempo()); },
                     true, session.isLockImportsToTempo());
        addMenuItem (m, "Overdub (record on top)", [this] { session.setOverdub (! session.isOverdub()); }, has, session.isOverdub(), "O");
        addMenuItem (m, "Click", [this] { session.setClickOn (! session.isClickOn()); }, has, session.isClickOn(), "C");

        if (has)
            addMenuItem (m, "Click Only While Recording", [this]
            {
                auto e = session.getEdit();
                if (e == nullptr) return;
                e->clickTrackRecordingOnly = ! e->clickTrackRecordingOnly.get();
            }, true, edit->clickTrackRecordingOnly.get());
    }

    return m;
}

void MainComponent::menuItemSelected (int id, int)
{
    auto it = menuActions.find (id);

    if (it != menuActions.end() && it->second)
    {
        auto fn = it->second;
        fn();
    }
}

//==============================================================================
void MainComponent::showPluginManager()
{
    juce::DialogWindow::LaunchOptions o;
    o.dialogTitle = "Plug-in Manager";
    o.dialogBackgroundColour = Theme::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = true;

    auto& pm = engine.getPluginManager();
    auto v = new juce::PluginListComponent (pm.pluginFormatManager, pm.knownPluginList,
                                            StartupPluginScanner::getDeadMansPedalFile(),
                                            &props(), true);
    v->setSize (900, 640);
    o.content.setOwned (v);
    o.launchAsync();

    showStatus ("Your plug-ins are remembered. Use \"Options\" here only if you want to rescan everything.");
}

void MainComponent::showAudioSettings()
{
    juce::DialogWindow::LaunchOptions o;
    o.dialogTitle = "Audio & MIDI Setup";
    o.dialogBackgroundColour = Theme::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = true;

    auto sel = new juce::AudioDeviceSelectorComponent (engine.getDeviceManager().deviceManager,
                                                       0, 64, 2, 64, true, true, false, false);
    sel->setSize (620, 640);
    o.content.setOwned (sel);
    o.launchAsync();
}

//==============================================================================
juce::StringArray MainComponent::getRecent()
{
    juce::StringArray list;
    list.addTokens (props().getValue ("rtRecentSongs"), "|", {});
    list.removeEmptyStrings();

    juce::StringArray existing;

    for (auto& p : list)
        if (juce::File (p).existsAsFile())
            existing.add (p);

    return existing;
}

void MainComponent::addRecent (const juce::File& f)
{
    auto list = getRecent();
    list.removeString (f.getFullPathName());
    list.insert (0, f.getFullPathName());

    while (list.size() > 12)
        list.remove (list.size() - 1);

    props().setValue ("rtRecentSongs", list.joinIntoString ("|"));
    props().setValue ("rtLastSong", f.getFullPathName());
    props().saveIfNeeded();
}

void MainComponent::openSong (const juce::File& f)
{
    checkBeforeClosing ([this, f] (bool ok)
    {
        if (! ok)
            return;

        if (session.openSong (f))
            addRecent (f);

        arrange.zoomToFit();
    });
}

void MainComponent::newSongDialog()
{
    checkBeforeClosing ([this] (bool ok)
    {
        if (! ok)
            return;

        auto w = std::make_shared<juce::AlertWindow> ("New Song",
                                                      "Song name (it gets its own folder in Documents/RT Studio/Songs):",
                                                      juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", "New Song");
        w->addTextEditor ("tempo", "100", "Tempo (BPM)");
        w->addButton ("Create", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int r)
        {
            if (r != 1)
                return;

            if (session.newSong (w->getTextEditorContents ("name")))
            {
                auto bpm = w->getTextEditorContents ("tempo").getDoubleValue();

                if (bpm >= 30.0 && bpm <= 300.0)
                    session.setTempo (bpm);

                session.save();
                addRecent (session.getSongFile());
                arrange.zoomToFit();
            }
        }));
    });
}

void MainComponent::openSongDialog()
{
    auto fc = std::make_shared<juce::FileChooser> ("Open Song", Session::getSongsFolder(), "*" + Session::songFileExtension() + ";*.tracktionedit");
    fc->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                     [this, fc] (const juce::FileChooser&)
    {
        auto f = fc->getResult();

        if (f.existsAsFile())
            openSong (f);
    });
}

void MainComponent::saveAsDialog()
{
    if (session.getEdit() == nullptr)
        return;

    auto w = std::make_shared<juce::AlertWindow> ("Save As", "New song name (saved in its own folder, with copies of the recordings):",
                                                  juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("name", session.getSongName() + " copy");
    w->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int r)
    {
        if (r != 1)
            return;

        auto name = juce::File::createLegalFileName (w->getTextEditorContents ("name").trim());

        if (name.isEmpty())
            return;

        auto folder = Session::getSongsFolder().getNonexistentChildFile (name, {}, false);
        folder.createDirectory();

        if (session.saveAs (folder.getChildFile (folder.getFileName() + Session::songFileExtension())))
            addRecent (session.getSongFile());
    }));
}

void MainComponent::exportDialog()
{
    if (session.getEdit() == nullptr)
        return;

    auto bounces = session.getSongFolder().getChildFile ("Bounces");
    bounces.createDirectory();

    auto fc = std::make_shared<juce::FileChooser> ("Export Mix", bounces.getNonexistentChildFile (session.getSongName() + " mix", ".wav", false), "*.wav");
    fc->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                       | juce::FileBrowserComponent::warnAboutOverwriting,
                     [this, fc] (const juce::FileChooser&)
    {
        auto f = fc->getResult();

        if (f == juce::File())
            return;

        f = f.withFileExtension (".wav");
        auto& t = session.getEdit()->getTransport();
        const bool loopOnly = t.looping.get() && t.getLoopRange().getLength() > 0s;
        juce::String error;

        showStatus ("Exporting...");

        if (session.exportMix (f, loopOnly, error))
        {
            showStatus ("Exported " + f.getFileName() + (loopOnly ? " (loop range)" : ""));
            f.revealToUser();
        }
        else
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Export", error);
        }
    });
}

void MainComponent::checkBeforeClosing (std::function<void (bool)> callback)
{
    auto edit = session.getEdit();

    if (edit == nullptr || ! edit->hasChangedSinceSaved())
    {
        callback (true);
        return;
    }

    auto opts = juce::MessageBoxOptions()
                   .withIconType (juce::MessageBoxIconType::QuestionIcon)
                   .withTitle ("Save changes?")
                   .withMessage ("Save the changes to \"" + session.getSongName() + "\"?")
                   .withButton ("Save", 1)
                   .withButton ("Don't Save", 2)
                   .withButton ("Cancel", 0);

    juce::AlertWindow::showAsync (opts, [this, callback] (int r)
    {
        if (r == 1)      { session.save(); callback (true); }
        else if (r == 2) { session.getEdit()->resetChangedStatus(); callback (true); }
        else             callback (false);
    });
}

void MainComponent::startupOpenLastSong()
{

    juce::File last (props().getValue ("rtLastSong"));

    if (last.existsAsFile() && session.openSong (last))
    {
        addRecent (last);
    }
    else if (session.newSong ("My First Song"))
    {
        addRecent (session.getSongFile());
    }

    arrange.zoomToFit();

   #if JUCE_MAC
    juce::MenuBarModel::setMacMainMenu (this);
   #endif

    if (props().getBoolValue ("rtTransportDetached", false))
        setTransportDetached (true);

    // Plug-ins are remembered between launches; only new or changed ones get scanned.
    pluginScanner = std::make_unique<StartupPluginScanner> (engine, [this] (const juce::String& s) { showStatus (s); });
    juce::Timer::callAfterDelay (1500, [sp = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (sp != nullptr && sp->pluginScanner != nullptr && ! juce::JUCEApplication::getCommandLineParameters().contains ("--screenshot"))
            sp->pluginScanner->start();
    });

    grabKeyboardFocus();
}
