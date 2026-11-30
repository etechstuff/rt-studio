#include "Session.h"

//==============================================================================
juce::String getTrackKindName (TrackKind k)
{
    switch (k)
    {
        case TrackKind::monoAudio:   return "Mono Audio";
        case TrackKind::stereoAudio: return "Stereo Audio";
        case TrackKind::instrument:  return "Instrument";
        case TrackKind::midi:        return "MIDI";
        case TrackKind::auxInput:    return "Aux Input";
    }
    return {};
}

juce::String getTrackKindShortName (TrackKind k)
{
    switch (k)
    {
        case TrackKind::monoAudio:   return "MONO";
        case TrackKind::stereoAudio: return "STEREO";
        case TrackKind::instrument:  return "INST";
        case TrackKind::midi:        return "MIDI";
        case TrackKind::auxInput:    return "AUX IN";
    }
    return {};
}

//==============================================================================
void RTEngineBehaviour::describeWaveDevices (std::vector<te::WaveDeviceDescription>& descs,
                                             juce::AudioIODevice& device, bool isInput)
{
    auto names = isInput ? device.getInputChannelNames() : device.getOutputChannelNames();
    const auto num = (uint32_t) names.size();

    if (isInput)
    {
        // Every input on its own (for mono tracks and aux inputs)...
        for (uint32_t i = 0; i < num; ++i)
            descs.push_back (te::WaveDeviceDescription::withNumChannels (names[(int) i], i, 1, true));

        // ...and every pair (for stereo tracks), side by side.
        for (uint32_t i = 0; i + 1 < num; i += 2)
            descs.push_back (te::WaveDeviceDescription::withNumChannels (names[(int) i] + " + " + names[(int) i + 1], i, 2, true));
    }
    else
    {
        for (uint32_t i = 0; i < num; i += 2)
            descs.push_back (te::WaveDeviceDescription::withNumChannels ({}, i, std::min<uint32_t> (2, num - i), true));
    }
}

juce::File RTEngineBehaviour::getFileForNewAudioRecording (te::Track& track, const juce::String& ext)
{
    if (! track.edit.editFileRetriever)
        return {};

    auto songFile = track.edit.editFileRetriever();

    if (songFile == juce::File())
        return {};

    auto audioDir = songFile.getParentDirectory().getChildFile ("Audio");
    audioDir.createDirectory();

    auto base = juce::File::createLegalFileName (track.getName()).replaceCharacter (' ', '_');

    for (int take = 1;; ++take)
    {
        auto f = audioDir.getChildFile (base + "_Take" + juce::String (take) + ext);

        if (! f.exists())
            return f;
    }
}

//==============================================================================
Session::Session (te::Engine& e) : engine (e)
{
    selection.addChangeListener (this);
    engine.getDeviceManager().addChangeListener (this);
    startTimerHz (2);
}

Session::~Session()
{
    stopTimer();
    selection.removeChangeListener (this);
    engine.getDeviceManager().removeChangeListener (this);
    closeSong();
}

juce::File Session::getSongsFolder()
{
    auto d = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                .getChildFile ("RT Studio").getChildFile ("Songs");
    d.createDirectory();
    return d;
}

//==============================================================================
bool Session::newSong (const juce::String& name, juce::File parentFolder)
{
    if (! parentFolder.isDirectory())
        parentFolder = getSongsFolder();

    auto cleanName = juce::File::createLegalFileName (name.trim().isEmpty() ? juce::String ("New Song") : name.trim());
    auto folder = parentFolder.getNonexistentChildFile (cleanName, {}, false);

    if (! folder.createDirectory() || ! folder.getChildFile ("Audio").createDirectory())
    {
        status ("Couldn't create the song folder " + folder.getFullPathName());
        return false;
    }

    auto f = folder.getChildFile (folder.getFileName() + songFileExtension());
    auto newEdit = te::createEmptyEdit (engine, f);

    if (newEdit == nullptr)
        return false;

    for (auto t : te::getAudioTracks (*newEdit))
        newEdit->deleteTrack (t);

    newEdit->tempoSequence.getTempo (0)->setBpm (100.0);

    if (auto mv = newEdit->getMasterVolumePlugin())
        mv->setVolumeDb (0.0f);

    loadEdit (std::move (newEdit), f);

    addTrack (TrackKind::monoAudio, "Audio 1");
    addTrack (TrackKind::stereoAudio, "Stereo 1");
    addTrack (TrackKind::instrument, "Keys 1", createBuiltIn (te::FourOscPlugin::xmlTypeName));
    edit->getUndoManager().clearUndoHistory();

    save();
    status ("New song: " + getSongName());
    return true;
}

bool Session::openSong (const juce::File& f)
{
    if (! f.existsAsFile())
        return false;

    auto e = te::loadEditFromFile (engine, f);

    if (e == nullptr)
    {
        status ("Couldn't open " + f.getFileName());
        return false;
    }

    loadEdit (std::move (e), f);
    status ("Opened " + getSongName());
    return true;
}

void Session::loadEdit (std::unique_ptr<te::Edit> newEdit, const juce::File& f)
{
    closeSong();

    edit = std::move (newEdit);
    songFile = f;
    edit->editFileRetriever = [f] { return f; };
    edit->playInStopEnabled = true;

    prepareEdit();
    sendChangeMessage();
}

void Session::prepareEdit()
{
    if (! edit->state.hasProperty (RTIDs::rtOverdub))
        edit->state.setProperty (RTIDs::rtOverdub, true, nullptr);

    if (! edit->state.hasProperty (RTIDs::rtSnap))
        edit->state.setProperty (RTIDs::rtSnap, 1.0, nullptr);

    edit->clickTrackEmphasiseBars = true;
    edit->clickTrackRecordingOnly = false;

    auto& transport = edit->getTransport();
    transport.addChangeListener (this);
    transport.ensureContextAllocated();

    // Tracks from older songs or other apps default to mono audio.
    for (auto t : te::getAudioTracks (*edit))
        if (! t->state.hasProperty (RTIDs::rtKind))
            t->state.setProperty (RTIDs::rtKind, (int) TrackKind::monoAudio, nullptr);

    for (auto t : te::getAudioTracks (*edit))
        if (isMidiKind (getKind (*t)))
        {
            midiThruTrack = t;
            break;
        }

    reapplyDevices();
    edit->restartPlayback();
}

void Session::reapplyDevices()
{
    if (edit == nullptr)
        return;

    auto& dm = engine.getDeviceManager();

    for (auto wi : dm.getWaveInputDevices())
    {
        if (! wi->isEnabled())
            dm.setDeviceEnabled (*wi, true);

        wi->setBitDepth (getRecordBitDepth());
    }

    for (auto& mi : dm.getMidiInDevices())
        if (! mi->isEnabled())
            mi->setEnabled (true);

    edit->getTransport().ensureContextAllocated();

    applyOverdubToDevices();
    setInputQuantise (getInputQuantise());

    // Re-apply the saved input choices (the device list can change between sessions).
    for (auto t : te::getAudioTracks (*edit))
    {
        auto kind = getKind (*t);

        if (! isMidiKind (kind) && getTrackInput (*t) == nullptr)
        {
            auto inputs = getSuitableInputs (kind);
            auto wanted = t->state[RTIDs::rtInput].toString();

            for (auto in : inputs)
                if (in->getDeviceID() == wanted)
                    setTrackInput (*t, in);

            if (getTrackInput (*t) == nullptr && ! inputs.isEmpty())
                setTrackInput (*t, inputs.getFirst());
        }
    }

    updateMonitorModes();
    refreshMidiRouting();
}

bool Session::save()
{
    if (edit == nullptr)
        return false;

    if (edit->getTransport().isRecording())
        return false;

    te::EditFileOperations (*edit).save (true, true, false);
    status ("Saved " + getSongName());
    return true;
}

bool Session::saveAs (const juce::File& newFile)
{
    if (edit == nullptr)
        return false;

    auto target = newFile.withFileExtension (songFileExtension());

    // Copy the recordings across so the new song folder is self-contained.
    auto oldAudio = getSongFolder().getChildFile ("Audio");
    auto newAudio = target.getParentDirectory().getChildFile ("Audio");

    if (oldAudio.isDirectory() && oldAudio != newAudio)
    {
        newAudio.createDirectory();

        for (auto f : oldAudio.findChildFiles (juce::File::findFiles, false))
            f.copyFileTo (newAudio.getChildFile (f.getFileName()));

        for (auto t : te::getAudioTracks (*edit))
            for (auto clip : t->getClips())
                if (auto wc = dynamic_cast<te::WaveAudioClip*> (clip))
                {
                    auto src = wc->getOriginalFile();

                    if (src.isAChildOf (oldAudio))
                    {
                        wc->getSourceFileReference().setToFile (newAudio.getChildFile (src.getFileName()),
                                                                te::SourceFileReference::PathStyle::chooseBest, false);
                        wc->sourceMediaChanged();
                    }
                }
    }

    songFile = target;
    edit->editFileRetriever = [target] { return target; };
    te::EditFileOperations (*edit).saveAs (target, true, nullptr);
    sendChangeMessage();
    status ("Saved as " + getSongName());
    return true;
}

void Session::closeSong()
{
    if (edit == nullptr)
        return;

    auto& transport = edit->getTransport();
    transport.removeChangeListener (this);
    transport.stop (false, true);

    listeners.call ([] (Listener& l) { l.songAboutToClose(); });
    selection.deselectAll();
    midiThruTrack = nullptr;
    edit.reset();
    songFile = juce::File();
}

//==============================================================================
TrackKind Session::getKind (const te::Track& t)
{
    return (TrackKind) juce::jlimit (0, 4, (int) t.state.getProperty (RTIDs::rtKind, 0));
}

te::AudioTrack* Session::addTrack (TrackKind kind, juce::String name, te::Plugin::Ptr instrument)
{
    if (edit == nullptr)
        return nullptr;

    auto allTracks = te::getAllTracks (*edit);
    te::Track* last = nullptr;

    for (auto t : allTracks)
        if (t->isAudioTrack())
            last = t;

    auto track = edit->insertNewAudioTrack (te::TrackInsertPoint (nullptr, last), nullptr, true);

    if (track == nullptr)
        return nullptr;

    if (name.isEmpty())
    {
        int count = 1;

        for (auto t : te::getAudioTracks (*edit))
            if (t != track.get() && getKind (*t) == kind)
                ++count;

        static const char* prefixes[] = { "Audio", "Stereo", "Keys", "MIDI", "Aux" };
        name = juce::String (prefixes[(int) kind]);

        // Aux tracks are simply "Aux" (click the name to call it whatever you like).
        if (kind != TrackKind::auxInput || count > 1)
            name << " " << count;
    }

    track->setName (name);
    setupNewTrack (*track, kind);

    if (instrument != nullptr)
        insertPlugin (*track, instrument, 0);

    selection.selectOnly (track.get());
    refreshMidiRouting();
    return track.get();
}

void Session::setupNewTrack (te::AudioTrack& track, TrackKind kind)
{
    track.state.setProperty (RTIDs::rtKind, (int) kind, nullptr);
    track.state.setProperty (RTIDs::rtMonitor, kind == TrackKind::auxInput, nullptr);
    track.setColour (Theme::trackColour (te::getAudioTracks (*edit).indexOf (&track)));

    if (isMidiKind (kind))
    {
        if (kind == TrackKind::midi)
            track.getOutput().setOutputToDefaultDevice (true);

        return;
    }

    // Give each new audio track the next free input of the right width.
    auto inputs = getSuitableInputs (kind);

    if (inputs.isEmpty())
        return;

    int sameKind = 0;

    for (auto t : te::getAudioTracks (*edit))
        if (t != &track && getKind (*t) == kind)
            ++sameKind;

    setTrackInput (track, inputs[sameKind % inputs.size()]);
}

void Session::deleteTrack (te::Track& t)
{
    if (edit == nullptr || edit->getTransport().isRecording())
        return;

    if (&t == midiThruTrack.get())
        midiThruTrack = nullptr;

    selection.deselectAll();
    edit->deleteTrack (&t);
    updateMonitorModes();
    refreshMidiRouting();
}

//==============================================================================
juce::Array<te::InputDevice*> Session::getSuitableInputs (TrackKind kind) const
{
    juce::Array<te::InputDevice*> result;
    auto& dm = engine.getDeviceManager();

    if (isMidiKind (kind))
    {
        for (auto& mi : dm.getMidiInDevices())
            if (mi->isEnabled() && mi->getDeviceType() == te::InputDevice::physicalMidiDevice)
                result.add (mi.get());

        return result;
    }

    const uint32_t wantedChannels = kind == TrackKind::stereoAudio ? 2u : 1u;

    for (auto wi : dm.getWaveInputDevices())
        if (wi->isEnabled() && wi->getChannels().size() == wantedChannels)
            result.add (wi);

    return result;
}

static bool instanceMatchesTrackKind (te::InputDeviceInstance& idi, bool midi)
{
    auto type = idi.getInputDevice().getDeviceType();
    return midi ? type == te::InputDevice::physicalMidiDevice
                : type == te::InputDevice::waveDevice;
}

te::InputDevice* Session::getTrackInput (te::AudioTrack& track) const
{
    if (edit == nullptr)
        return nullptr;

    const bool midi = isMidiKind (getKind (track));

    if (midi)
    {
        auto wanted = track.state[RTIDs::rtInput].toString();

        if (wanted.isEmpty())
            return nullptr; // "All MIDI inputs"

        for (auto in : getSuitableInputs (getKind (track)))
            if (in->getDeviceID() == wanted)
                return in;

        return nullptr;
    }

    for (auto idi : edit->getAllInputDevices())
        if (instanceMatchesTrackKind (*idi, false) && te::isOnTargetTrack (*idi, track, 0))
            return &idi->getInputDevice();

    return nullptr;
}

void Session::setTrackInput (te::AudioTrack& track, te::InputDevice* device)
{
    if (edit == nullptr || edit->getTransport().isRecording())
        return;

    const bool midi = isMidiKind (getKind (track));
    track.state.setProperty (RTIDs::rtInput, device != nullptr ? device->getDeviceID() : juce::String(), nullptr);

    if (midi)
    {
        refreshMidiRouting();
        return;
    }

    const bool wasArmed = isArmed (track);

    for (auto idi : edit->getAllInputDevices())
        if (instanceMatchesTrackKind (*idi, false) && te::isOnTargetTrack (*idi, track, 0))
            [[maybe_unused]] auto r = idi->removeTarget (track.itemID, nullptr);

    if (device != nullptr)
    {
        for (auto idi : edit->getAllInputDevices())
        {
            if (&idi->getInputDevice() == device)
            {
                [[maybe_unused]] auto res = idi->setTarget (track.itemID, false, nullptr, 0);
                idi->setRecordingEnabled (track.itemID, wasArmed && getKind (track) != TrackKind::auxInput);
            }
        }
    }

    updateMonitorModes();
}

bool Session::isArmed (te::AudioTrack& track) const
{
    if (edit == nullptr)
        return false;

    if (isMidiKind (getKind (track)))
        return (bool) track.state.getProperty ("rtArmed", false);

    for (auto idi : edit->getAllInputDevices())
        if (instanceMatchesTrackKind (*idi, false) && te::isOnTargetTrack (*idi, track, 0))
            return idi->isRecordingEnabled (track.itemID);

    return false;
}

void Session::setArmed (te::AudioTrack& track, bool arm)
{
    if (edit == nullptr || getKind (track) == TrackKind::auxInput)
        return;

    track.state.setProperty ("rtArmed", arm, nullptr);

    if (isMidiKind (getKind (track)))
    {
        refreshMidiRouting();
        return;
    }

    for (auto idi : edit->getAllInputDevices())
        if (instanceMatchesTrackKind (*idi, false) && te::isOnTargetTrack (*idi, track, 0))
            idi->setRecordingEnabled (track.itemID, arm);

    updateMonitorModes();
}

bool Session::isMonitoring (te::AudioTrack& track) const
{
    return (bool) track.state.getProperty (RTIDs::rtMonitor, false);
}

void Session::setMonitoring (te::AudioTrack& track, bool shouldMonitor)
{
    track.state.setProperty (RTIDs::rtMonitor, shouldMonitor || getKind (track) == TrackKind::auxInput, nullptr);
    updateMonitorModes();
}

te::InputDevice* Session::getAudioInputForMeter (te::AudioTrack& track) const
{
    if (isMidiKind (getKind (track)))
        return nullptr;

    return getTrackInput (track);
}

void Session::updateMonitorModes()
{
    if (edit == nullptr)
        return;

    // An input is monitored all the time if any track using it has its monitor
    // switched on (aux inputs always do); otherwise it's heard while armed.
    std::map<te::InputDevice*, bool> wantsMonitor;

    for (auto idi : edit->getAllInputDevices())
    {
        if (! instanceMatchesTrackKind (*idi, false))
            continue;

        auto& dev = idi->getInputDevice();
        bool on = false;

        for (auto id : idi->getTargets())
            if (auto t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit, id)))
                on = on || isMonitoring (*t);

        wantsMonitor[&dev] = wantsMonitor[&dev] || on;
    }

    for (auto& [dev, on] : wantsMonitor)
    {
        auto mode = on ? te::InputDevice::MonitorMode::on : te::InputDevice::MonitorMode::automatic;

        if (dev->getMonitorMode() != mode)
            dev->setMonitorMode (mode);
    }
}

void Session::refreshMidiRouting()
{
    if (edit == nullptr || edit->getTransport().isRecording())
        return;

    auto tracks = te::getAudioTracks (*edit);

    if (auto sel = getSelectedTrack())
        if (isMidiKind (getKind (*sel)))
            midiThruTrack = sel;

    if (midiThruTrack != nullptr && ! tracks.contains (midiThruTrack.get()))
        midiThruTrack = nullptr;

    juce::Array<te::AudioTrack*> wanted;

    for (auto t : tracks)
        if (isMidiKind (getKind (*t)) && (t == midiThruTrack.get() || (bool) t->state.getProperty ("rtArmed", false)))
            wanted.add (t);

    for (auto idi : edit->getAllInputDevices())
    {
        if (! instanceMatchesTrackKind (*idi, true))
            continue;

        auto& dev = idi->getInputDevice();
        auto devID = dev.getDeviceID();

        auto shouldTarget = [&] (te::AudioTrack& t)
        {
            auto in = t.state[RTIDs::rtInput].toString();
            return wanted.contains (&t) && (in.isEmpty() || in == devID);
        };

        for (auto id : idi->getTargets())
        {
            auto t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit, id));

            if (t == nullptr || ! shouldTarget (*t))
                [[maybe_unused]] auto r = idi->removeTarget (id, nullptr);
        }

        for (auto t : wanted)
        {
            if (! shouldTarget (*t))
                continue;

            if (! idi->getTargets().contains (t->itemID))
                [[maybe_unused]] auto r = idi->setTarget (t->itemID, false, nullptr, 0);

            const bool armed = (bool) t->state.getProperty ("rtArmed", false);

            if (idi->isRecordingEnabled (t->itemID) != armed)
                idi->setRecordingEnabled (t->itemID, armed);
        }

        if (dev.getMonitorMode() != te::InputDevice::MonitorMode::on)
            dev.setMonitorMode (te::InputDevice::MonitorMode::on);
    }
}

//==============================================================================
void Session::togglePlay()
{
    if (edit == nullptr)
        return;

    auto& t = edit->getTransport();

    if (t.isPlaying())
        stop();
    else
        t.play (false);
}

void Session::stop()
{
    if (edit == nullptr)
        return;

    auto& t = edit->getTransport();
    const bool wasRecording = t.isRecording();
    t.stop (false, false);

    if (wasRecording)
        juce::Timer::callAfterDelay (300, [w = juce::WeakReference<Session> (this)] { if (auto s = w.get()) s->save(); });
}

void Session::toggleRecord()
{
    if (edit == nullptr)
        return;

    auto& t = edit->getTransport();

    if (t.isRecording())
    {
        t.stopRecording (false);
        juce::Timer::callAfterDelay (300, [w = juce::WeakReference<Session> (this)] { if (auto s = w.get()) s->save(); });
        return;
    }

    bool anyArmed = false;

    for (auto at : te::getAudioTracks (*edit))
        anyArmed = anyArmed || isArmed (*at);

    if (! anyArmed)
    {
        status ("Arm a track first (the R button on the track).");
        return;
    }

    refreshMidiRouting();
    applyOverdubToDevices();
    t.record (false);
}

void Session::returnToStart()
{
    if (edit != nullptr)
        edit->getTransport().setPosition (0s);
}

bool Session::isOverdub() const
{
    return edit != nullptr && (bool) edit->state.getProperty (RTIDs::rtOverdub, true);
}

void Session::setOverdub (bool b)
{
    if (edit == nullptr)
        return;

    edit->state.setProperty (RTIDs::rtOverdub, b, nullptr);
    applyOverdubToDevices();
    sendChangeMessage();
}

void Session::applyOverdubToDevices()
{
    if (edit == nullptr)
        return;

    const bool overdub = isOverdub();
    auto& dm = engine.getDeviceManager();
    auto modes = te::WaveInputDevice::getMergeModes();

    // Overdub: new audio lands on top of what's there and new MIDI merges into the
    // existing part. Replace: the recorded range is cleared first.
    for (auto wi : dm.getWaveInputDevices())
        wi->setMergeMode (modes[overdub ? 0 : 1]);

    for (auto& mi : dm.getMidiInDevices())
    {
        mi->mergeRecordings = overdub;
        mi->replaceExistingClips = ! overdub;
    }
}

int Session::getCountInBars() const
{
    if (edit == nullptr)
        return 0;

    switch (edit->getCountInMode())
    {
        case te::Edit::CountIn::oneBar: return 1;
        case te::Edit::CountIn::twoBar: return 2;
        default:                        return 0;
    }
}

void Session::setCountInBars (int bars)
{
    if (edit == nullptr)
        return;

    edit->setCountInMode (bars >= 2 ? te::Edit::CountIn::twoBar
                        : bars == 1 ? te::Edit::CountIn::oneBar
                                    : te::Edit::CountIn::none);
    sendChangeMessage();
}

bool Session::isClickOn() const          { return edit != nullptr && edit->clickTrackEnabled.get(); }

void Session::setClickOn (bool b)
{
    if (edit != nullptr)
    {
        edit->clickTrackEnabled = b;
        sendChangeMessage();
    }
}

double Session::getTempo() const
{
    return edit != nullptr ? edit->tempoSequence.getTempo (0)->getBpm() : 120.0;
}

void Session::setTempo (double bpm)
{
    if (edit != nullptr)
        edit->tempoSequence.getTempo (0)->setBpm (juce::jlimit (30.0, 300.0, bpm));
}

juce::String Session::getTimeSig() const
{
    return edit != nullptr ? edit->tempoSequence.getTimeSig (0)->getStringTimeSig() : juce::String ("4/4");
}

void Session::setTimeSig (const juce::String& s)
{
    if (edit != nullptr && s.containsChar ('/'))
        edit->tempoSequence.getTimeSig (0)->setStringTimeSig (s);
}

juce::String Session::getInputQuantise() const
{
    return edit != nullptr ? edit->state.getProperty (RTIDs::rtInputQuantise).toString() : juce::String();
}

void Session::setInputQuantise (const juce::String& type)
{
    if (edit == nullptr)
        return;

    edit->state.setProperty (RTIDs::rtInputQuantise, type, nullptr);

    for (auto& mi : engine.getDeviceManager().getMidiInDevices())
        mi->quantisation.setType (type.isEmpty() ? juce::String ("(none)") : type);
}

double Session::getSnapBeats() const
{
    return edit != nullptr ? (double) edit->state.getProperty (RTIDs::rtSnap, 1.0) : 1.0;
}

void Session::setSnapBeats (double b)
{
    if (edit != nullptr)
        edit->state.setProperty (RTIDs::rtSnap, b, nullptr);
}

te::TimePosition Session::snapTime (te::TimePosition t) const
{
    auto grid = getSnapBeats();

    if (edit == nullptr || grid <= 0.0)
        return t;

    if (grid >= 99.0) // "Bar"
    {
        auto bb = edit->tempoSequence.toBarsAndBeats (t);
        auto barStart = edit->tempoSequence.toTime (te::tempo::BarsAndBeats { bb.bars, {} });
        auto nextBar = edit->tempoSequence.toTime (te::tempo::BarsAndBeats { bb.bars + 1, {} });
        return (t - barStart) < (nextBar - t) ? barStart : nextBar;
    }

    auto beats = edit->tempoSequence.toBeats (t).inBeats();
    auto snapped = std::round (beats / grid) * grid;
    return edit->tempoSequence.toTime (te::BeatPosition::fromBeats (juce::jmax (0.0, snapped)));
}

//==============================================================================
te::Plugin::Ptr Session::createPlugin (const juce::PluginDescription& desc)
{
    if (edit == nullptr)
        return {};

    return edit->getPluginCache().createNewPlugin (te::ExternalPlugin::xmlTypeName, desc);
}

te::Plugin::Ptr Session::createBuiltIn (const juce::String& xmlType)
{
    if (edit == nullptr)
        return {};

    return edit->getPluginCache().createNewPlugin (xmlType, {});
}

juce::Array<te::Plugin*> Session::getInserts (te::Track& t)
{
    return getInserts (t.pluginList);
}

juce::Array<te::Plugin*> Session::getInserts (te::PluginList& list)
{
    juce::Array<te::Plugin*> result;

    for (auto p : list)
        if (dynamic_cast<te::VolumeAndPanPlugin*> (p) == nullptr
             && dynamic_cast<te::LevelMeterPlugin*> (p) == nullptr)
            result.add (p);

    return result;
}

void Session::insertPlugin (te::Track& t, te::Plugin::Ptr p, int insertIndex)
{
    insertPlugin (t.pluginList, p, insertIndex);
}

void Session::insertPlugin (te::PluginList& list, te::Plugin::Ptr p, int insertIndex)
{
    if (p == nullptr)
        return;

    // Map the insert slot onto the full plug-in list (inserts sit before the fader).
    auto inserts = getInserts (list);
    int listIndex = 0;

    if (insertIndex < inserts.size())
    {
        listIndex = list.indexOf (inserts[insertIndex]);
    }
    else if (! inserts.isEmpty())
    {
        listIndex = list.indexOf (inserts.getLast()) + 1;
    }
    else
    {
        listIndex = list.size();

        for (int i = 0; i < list.size(); ++i)
            if (dynamic_cast<te::VolumeAndPanPlugin*> (list[i]) != nullptr
                 || dynamic_cast<te::LevelMeterPlugin*> (list[i]) != nullptr)
            {
                listIndex = i;
                break;
            }
    }

    list.insertPlugin (p, listIndex, nullptr);
}

bool Session::isInstrumentPlugin (te::Plugin& p)
{
    if (auto ep = dynamic_cast<te::ExternalPlugin*> (&p))
        return ep->isSynth();

    return p.isSynth();
}

//==============================================================================
juce::Array<te::Clip*> Session::getSelectedClips() const
{
    return selection.getItemsOfType<te::Clip>();
}

te::AudioTrack* Session::getSelectedTrack() const
{
    if (auto t = selection.getFirstItemOfType<te::AudioTrack>())
        return t;

    if (auto c = selection.getFirstItemOfType<te::Clip>())
        return dynamic_cast<te::AudioTrack*> (c->getTrack());

    return nullptr;
}

void Session::deleteSelected()
{
    if (edit == nullptr || edit->getTransport().isRecording())
        return;

    auto clips = getSelectedClips();

    if (! clips.isEmpty())
    {
        edit->getUndoManager().beginNewTransaction ("Delete");
        selection.deselectAll();

        for (auto c : clips)
            c->removeFromParent();

        return;
    }

    if (auto p = selection.getFirstItemOfType<te::Plugin>())
    {
        selection.deselectAll();
        p->deleteFromParent();
        return;
    }

    if (auto t = selection.getFirstItemOfType<te::AudioTrack>())
        deleteTrack (*t);
}

void Session::splitSelectedAtPlayhead()
{
    if (edit == nullptr)
        return;

    auto pos = edit->getTransport().getPosition();
    edit->getUndoManager().beginNewTransaction ("Split");

    for (auto c : getSelectedClips())
        if (c->getPosition().time.contains (pos))
            if (auto ct = dynamic_cast<te::ClipTrack*> (c->getTrack()))
                ct->splitClip (*c, pos);
}

void Session::duplicateSelected()
{
    if (edit == nullptr)
        return;

    edit->getUndoManager().beginNewTransaction ("Duplicate");

    for (auto c : getSelectedClips())
    {
        auto range = c->getEditTimeRange();
        auto newState = c->state.createCopy();
        te::EditItemID::remapIDs (newState, nullptr, *edit);

        if (auto ct = dynamic_cast<te::ClipTrack*> (c->getTrack()))
            if (auto nc = ct->insertClipWithState (newState))
                nc->setStart (range.getEnd(), false, true);
    }
}

bool Session::importAudioFile (const juce::File& file, te::AudioTrack* target)
{
    if (edit == nullptr)
        return false;

    te::AudioFile af (engine, file);

    if (! af.isValid())
    {
        status ("That file isn't an audio file RT Studio can read.");
        return false;
    }

    if (target == nullptr || isMidiKind (getKind (*target)))
        target = addTrack (af.getNumChannels() > 1 ? TrackKind::stereoAudio : TrackKind::monoAudio,
                           file.getFileNameWithoutExtension());

    if (target == nullptr)
        return false;

    // Copy it into the song's Audio folder so the song stays self-contained.
    auto audioDir = getSongFolder().getChildFile ("Audio");
    audioDir.createDirectory();
    auto local = file;

    if (! file.isAChildOf (audioDir))
    {
        local = audioDir.getNonexistentChildFile (file.getFileNameWithoutExtension(), file.getFileExtension(), false);
        file.copyFileTo (local);
    }

    auto start = edit->getTransport().getPosition();
    edit->getUndoManager().beginNewTransaction ("Import Audio");

    auto clip = target->insertWaveClip (file.getFileNameWithoutExtension(), local,
                                        { { start, te::TimeDuration::fromSeconds (af.getLength()) }, {} }, false);

    if (clip == nullptr)
        return false;

    if (isLockImportsToTempo())
    {
        if (lockToTempo (*clip))
        {
            auto src = getSourceBpm (*clip);
            status (file.getFileName() + ": locked to tempo (" + juce::String (src, 1) + " BPM"
                      + (std::abs (src - getTempo()) > 0.05 ? " stretched to " + juce::String (getTempo(), 1) + ")" : ")")
                      + ". Right-click the part to unlock or fix the tempo.");
        }
        else
        {
            status (file.getFileName() + ": couldn't hear a steady tempo, so it's left as recorded.");
        }
    }

    return true;
}

bool Session::importMidiFile (const juce::File& file, te::AudioTrack* target)
{
    if (edit == nullptr)
        return false;

    juce::FileInputStream in (file);
    juce::MidiFile mf;

    if (! in.openedOk() || ! mf.readFrom (in))
    {
        status ("Couldn't read that MIDI file.");
        return false;
    }

    mf.convertTimestampTicksToSeconds();
    juce::MidiMessageSequence all;

    for (int i = 0; i < mf.getNumTracks(); ++i)
        all.addSequence (*mf.getTrack (i), 0.0);

    all.updateMatchedPairs();

    if (all.getNumEvents() == 0)
        return false;

    if (target == nullptr || ! isMidiKind (getKind (*target)))
        target = addTrack (TrackKind::instrument, file.getFileNameWithoutExtension(),
                           createBuiltIn (te::FourOscPlugin::xmlTypeName));

    if (target == nullptr)
        return false;

    auto start = edit->getTransport().getPosition();
    auto length = te::TimeDuration::fromSeconds (juce::jmax (1.0, all.getEndTime()));

    edit->getUndoManager().beginNewTransaction ("Import MIDI");

    if (auto mc = target->insertMIDIClip (file.getFileNameWithoutExtension(), { start, length }, nullptr))
    {
        target->mergeInMidiSequence (all, start, mc.get(), te::MidiList::NoteAutomationType::none);
        mc->setLength (length, true);
        return true;
    }

    return false;
}

te::MidiClip* Session::createEmptyMidiClip (te::AudioTrack& track, te::TimeRange range)
{
    if (edit == nullptr)
        return nullptr;

    edit->getUndoManager().beginNewTransaction ("New MIDI Part");

    int count = 1;
    for (auto c : track.getClips())
        if (dynamic_cast<te::MidiClip*> (c) != nullptr)
            ++count;

    auto mc = track.insertMIDIClip (track.getName() + " " + juce::String (count), range, nullptr);
    return mc.get();
}

//==============================================================================
double Session::getSourceBpm (te::WaveAudioClip& clip)
{
    te::AudioFile af (clip.edit.engine, clip.getOriginalFile());
    return af.isValid() ? clip.getLoopInfo().getBpm (af.getInfo()) : 0.0;
}

static void fitLockedClipLength (te::WaveAudioClip& clip, double sourceBpm)
{
    te::AudioFile af (clip.edit.engine, clip.getOriginalFile());

    if (! af.isValid() || sourceBpm <= 0.0)
        return;

    auto& ts = clip.edit.tempoSequence;
    const double srcSecs = juce::jmax (0.01, af.getInfo().getLengthInSeconds());
    const double beats = srcSecs * sourceBpm / 60.0;
    auto start = clip.getPosition().getStart();
    auto end = ts.toTime (ts.toBeats (start) + te::BeatDuration::fromBeats (beats));
    clip.setLength (end - start, true);
}

bool Session::lockToTempo (te::WaveAudioClip& clip, double knownBpm)
{
    te::AudioFile af (engine, clip.getOriginalFile());

    if (! af.isValid())
        return false;

    auto info = af.getInfo();
    double bpm = knownBpm > 0.0 ? knownBpm : getSourceBpm (clip);

    if (bpm < 40.0 || bpm > 250.0)
    {
        // No tempo tag in the file, so listen for it.
        if (! clip.performTempoDetect())
            return false;

        bpm = getSourceBpm (clip);

        if (bpm < 40.0 || bpm > 250.0)
            return false;

        // Detection is close but not exact: snap to the song tempo or a whole number when it's very near.
        // Half- and double-time guesses of the song tempo also count as "the song tempo",
        // so audio played to this song never gets stretched by 2x by mistake.
        const double songBpm = getTempo();

        if (std::abs (bpm - songBpm) < 1.0 || std::abs (bpm * 2.0 - songBpm) < 1.0 || std::abs (bpm / 2.0 - songBpm) < 1.0)
            bpm = songBpm;
        else if (std::abs (bpm - std::round (bpm)) < 0.35)
            bpm = std::round (bpm);
    }

    edit->getUndoManager().beginNewTransaction ("Lock to Tempo");
    clip.getLoopInfo().setBpm (bpm, info);
    clip.setTimeStretchMode (te::TimeStretcher::soundtouchBetter);
    clip.setAutoTempo (true);
    fitLockedClipLength (clip, bpm);
    return true;
}

void Session::unlockTempo (te::WaveAudioClip& clip)
{
    te::AudioFile af (engine, clip.getOriginalFile());
    edit->getUndoManager().beginNewTransaction ("Unlock Tempo");
    clip.setAutoTempo (false);

    if (af.isValid())
        clip.setLength (te::TimeDuration::fromSeconds (juce::jmax (0.01, af.getInfo().getLengthInSeconds() - clip.getPosition().getOffset().inSeconds())), true);
}

void Session::setSourceBpm (te::WaveAudioClip& clip, double bpm)
{
    te::AudioFile af (engine, clip.getOriginalFile());

    if (! af.isValid() || bpm < 20.0 || bpm > 400.0)
        return;

    edit->getUndoManager().beginNewTransaction ("Set Original Tempo");
    clip.getLoopInfo().setBpm (bpm, af.getInfo());

    if (clip.getAutoTempo())
        fitLockedClipLength (clip, bpm);
}

bool Session::isLockImportsToTempo() const
{
    return engine.getPropertyStorage().getPropertiesFile().getBoolValue ("rtLockImports", true);
}

void Session::setLockImportsToTempo (bool b)
{
    engine.getPropertyStorage().getPropertiesFile().setValue ("rtLockImports", b);
}

//==============================================================================
bool Session::exportMix (const juce::File& dest, bool loopRangeOnly, juce::String& error)
{
    if (edit == nullptr)
        return false;

    edit->getTransport().stop (false, false);

    auto range = loopRangeOnly ? edit->getTransport().getLoopRange()
                               : te::TimeRange (0s, edit->getLength());

    if (range.getLength() <= 0s)
    {
        error = "There's nothing to export yet.";
        return false;
    }

    te::Renderer::Parameters p (*edit);
    p.tracksToDo = te::toBitSet (te::getAllTracks (*edit));
    p.destFile = dest;
    p.audioFormat = engine.getAudioFileFormatManager().getWavFormat();
    p.bitDepth = 24;
    p.sampleRateForAudio = engine.getDeviceManager().getSampleRate() > 0 ? engine.getDeviceManager().getSampleRate() : 48000.0;
    p.blockSizeForAudio = 512;
    p.time = range;
    p.endAllowance = 2s;
    p.usePlugins = true;
    p.useMasterPlugins = true;
    p.canRenderInMono = false;
    p.checkNodesForAudio = false;

    dest.deleteFile();
    auto result = te::Renderer::renderToFile ("Export Mix", p);

    if (! result.existsAsFile())
    {
        error = "The export didn't complete.";
        return false;
    }

    return true;
}

int Session::getRecordBitDepth() const
{
    return engine.getPropertyStorage().getPropertiesFile().getIntValue ("rtRecordBits", 24);
}

void Session::setRecordBitDepth (int bits)
{
    engine.getPropertyStorage().getPropertiesFile().setValue ("rtRecordBits", bits);

    for (auto wi : engine.getDeviceManager().getWaveInputDevices())
        wi->setBitDepth (bits);
}

//==============================================================================
void Session::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &engine.getDeviceManager())
    {
        // Only react when the set of inputs actually changes (new interface, new MIDI keyboard...).
        juce::String sig;
        auto& dm = engine.getDeviceManager();

        for (auto wi : dm.getWaveInputDevices())  sig << wi->getDeviceID() << ";";
        for (auto& mi : dm.getMidiInDevices())    sig << mi->getDeviceID() << ";";

        if (sig != deviceSignature)
        {
            deviceSignature = sig;
            juce::MessageManager::callAsync ([w = juce::WeakReference<Session> (this)] { if (auto s = w.get()) { s->reapplyDevices(); s->sendChangeMessage(); } });
        }

        return;
    }

    if (source == &selection)
        refreshMidiRouting();

    sendChangeMessage();
}

void Session::timerCallback()
{
    // Keep a crash-safety copy of the song every minute or so while changes are pending.
    static int ticks = 0;

    if (edit == nullptr || ++ticks < 120)
        return;

    ticks = 0;

    if (! edit->getTransport().isRecording() && edit->hasChangedSinceSaved())
        te::EditFileOperations (*edit).saveTempVersion (false);
}
