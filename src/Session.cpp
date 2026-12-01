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
        case TrackKind::bus:         return "Bus";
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
        case TrackKind::bus:         return "BUS";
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

    for (auto t : getTracks())
        if (isMidiKind (getKind (*t)))
        {
            midiThruTrack = t;
            break;
        }

    // Overlapping audio regions crossfade (DP-style), now and for every region added later.
    for (auto t : te::getAudioTracks (*edit))
        for (auto c : t->getClips())
            if (auto ac = dynamic_cast<te::AudioClipBase*> (c))
                if (! ac->getAutoCrossfade())
                    ac->state.setProperty (te::IDs::autoCrossfade, true, nullptr);

    edit->state.addListener (this);

    reapplyDevices();
    edit->restartPlayback();
}

void Session::valueTreeChildAdded (juce::ValueTree&, juce::ValueTree& child)
{
    if (child.hasType (te::IDs::AUDIOCLIP) && ! child.hasProperty (te::IDs::autoCrossfade))
        child.setProperty (te::IDs::autoCrossfade, true, nullptr);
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
    for (auto t : getTracks())
    {
        auto kind = getKind (*t);

        if (! isMidiKind (kind) && getTrackInput (*t) == nullptr && t->state[RTIDs::rtInput].toString().isNotEmpty())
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

    for (auto t : getTracks())
        if (getInputChoice (*t).startsWith ("bus:"))
            updateBusListener (*t);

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
    edit->state.removeListener (this);

    listeners.call ([] (Listener& l) { l.songAboutToClose(); });
    selection.deselectAll();
    midiThruTrack = nullptr;
    edit.reset();
    songFile = juce::File();
}

//==============================================================================
TrackKind Session::getKind (const te::Track& t)
{
    return (TrackKind) juce::jlimit (0, 5, (int) t.state.getProperty (RTIDs::rtKind, 0));
}

juce::Array<te::AudioTrack*> Session::getTracks() const
{
    juce::Array<te::AudioTrack*> result;

    if (edit != nullptr)
        for (auto t : te::getAudioTracks (*edit))
            if (getKind (*t) != TrackKind::bus)
                result.add (t);

    return result;
}

te::AudioTrack* Session::getBusTrack (int index, bool createIfMissing)
{
    if (edit == nullptr || index < 0 || index >= numBuses)
        return nullptr;

    for (auto t : te::getAudioTracks (*edit))
        if (getKind (*t) == TrackKind::bus && (int) t->state.getProperty (RTIDs::rtBusIndex, -1) == index)
            return t;

    if (! createIfMissing)
        return nullptr;

    // Buses are hidden tracks at the end: whatever is sent to "Bus N" is summed here,
    // and any track whose input is "Bus N" records/hears this track's output.
    te::Track* last = nullptr;

    for (auto t : te::getAllTracks (*edit))
        if (t->isAudioTrack())
            last = t;

    auto bus = edit->insertNewAudioTrack (te::TrackInsertPoint (nullptr, last), nullptr, false);

    if (bus == nullptr)
        return nullptr;

    bus->state.setProperty (RTIDs::rtKind, (int) TrackKind::bus, nullptr);
    bus->state.setProperty (RTIDs::rtBusIndex, index, nullptr);
    bus->setName ("Bus " + juce::String (index + 1));
    bus->getOutput().setOutputToNone();

    // Everything summed on the bus goes out on internal aux bus N (post-fader),
    // where listening tracks pick it up with a hidden Aux Return.
    if (auto send = edit->getPluginCache().createNewPlugin (te::AuxSendPlugin::xmlTypeName, {}))
    {
        send->state.setProperty (te::IDs::busNum, index, nullptr);
        send->state.setProperty (RTIDs::rtHidden, true, nullptr);
        bus->pluginList.insertPlugin (send, -1, nullptr);

        if (auto as = dynamic_cast<te::AuxSendPlugin*> (send.get()))
            as->setGainDb (0.0f);
    }

    return bus.get();
}

int Session::getBusIndexForTrack (const te::Track& t)
{
    return getKind (t) == TrackKind::bus ? (int) t.state.getProperty (RTIDs::rtBusIndex, -1) : -1;
}

te::AudioTrack* Session::addTrack (TrackKind kind, juce::String name, te::Plugin::Ptr instrument)
{
    if (edit == nullptr || kind == TrackKind::bus)
        return nullptr;

    // New tracks go after the last user track (buses stay at the very end).
    te::Track* last = nullptr;

    for (auto t : getTracks())
        last = t;

    auto track = edit->insertNewAudioTrack (te::TrackInsertPoint (nullptr, last), nullptr, true);

    if (track == nullptr)
        return nullptr;

    if (name.isEmpty())
    {
        int count = 1;

        for (auto t : getTracks())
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
    track.setColour (Theme::trackColour (getTracks().indexOf (&track)));

    if (isMidiKind (kind))
    {
        if (kind == TrackKind::midi)
            track.getOutput().setOutputToDefaultDevice (true);

        return;
    }

    // Give each new audio track the next free input of the right width.
    auto inputs = getSuitableInputs (kind);

    if (! inputs.isEmpty())
    {
        int sameKind = 0;

        for (auto t : getTracks())
            if (t != &track && getKind (*t) == kind)
                ++sameKind;

        setTrackInput (track, inputs[sameKind % inputs.size()]);
    }

    // An aux brings an input onto the next free bus, ready for a track to record it.
    if (kind == TrackKind::auxInput)
    {
        for (int b = 0; b < numBuses; ++b)
        {
            bool used = false;

            for (auto t : getTracks())
                if (t != &track && getOutputChoice (*t) == busChoiceID (b))
                    used = true;

            if (! used)
            {
                setOutputChoice (track, busChoiceID (b));
                status (track.getName() + ": input goes to Bus " + juce::String (b + 1)
                          + ". Set a track's input to Bus " + juce::String (b + 1) + " to record it.");
                break;
            }
        }
    }

    edit->restartPlayback();
}

void Session::deleteTrack (te::Track& t)
{
    if (edit == nullptr || edit->getTransport().isRecording() || getKind (t) == TrackKind::bus)
        return;

    if (&t == midiThruTrack.get())
        midiThruTrack = nullptr;

    selection.deselectAll();
    edit->deleteTrack (&t);
    edit->restartPlayback();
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

    // An aux can bring in a mono input (mic) or a stereo pair (keyboard, outboard gear).
    for (auto wi : dm.getWaveInputDevices())
        if (wi->isEnabled() && (wi->getChannels().size() == wantedChannels
                                 || (kind == TrackKind::auxInput && wi->getChannels().size() == 2)))
            result.add (wi);

    return result;
}

static bool instanceMatchesTrackKind (te::InputDeviceInstance& idi, bool midi)
{
    auto type = idi.getInputDevice().getDeviceType();
    return midi ? type == te::InputDevice::physicalMidiDevice
                : (type == te::InputDevice::waveDevice || type == te::InputDevice::trackWaveDevice);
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

    const bool wasArmed = (bool) track.state.getProperty ("rtArmed", false);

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

//==============================================================================
juce::String Session::busChoiceID (int index)        { return "bus:" + juce::String (index); }

static int busIndexFromChoice (const juce::String& id)
{
    return id.startsWith ("bus:") ? id.fromFirstOccurrenceOf ("bus:", false, false).getIntValue() : -1;
}

juce::Array<Session::RouteChoice> Session::getInputChoices (TrackKind kind) const
{
    juce::Array<RouteChoice> result;

    if (isMidiKind (kind))
    {
        result.add ({ {}, "All MIDI inputs" });

        for (auto in : getSuitableInputs (kind))
            result.add ({ in->getDeviceID(), in->getName() });

        return result;
    }

    result.add ({ "none", "No input" });

    for (auto in : getSuitableInputs (kind))
        result.add ({ in->getDeviceID(), in->getName() });

    // Aux inputs bring outside audio in; everything else can also take a bus.
    if (kind != TrackKind::auxInput)
        for (int b = 0; b < numBuses; ++b)
            result.add ({ busChoiceID (b), "Bus " + juce::String (b + 1) });

    return result;
}

juce::String Session::getInputChoice (te::AudioTrack& track) const
{
    auto kind = getKind (track);

    if (isMidiKind (kind))
        return track.state[RTIDs::rtInput].toString();

    if (auto stored = track.state[RTIDs::rtInput].toString(); stored.startsWith ("bus:"))
        return stored;

    auto dev = getTrackInput (track);

    if (dev == nullptr)
        return "none";

    if (dev->getDeviceType() == te::InputDevice::trackWaveDevice && edit != nullptr)
        for (auto t : te::getAudioTracks (*edit))
            if (getKind (*t) == TrackKind::bus && &t->getWaveInputDevice() == dev)
                return busChoiceID (getBusIndexForTrack (*t));

    return dev->getDeviceID();
}

bool Session::setInputChoice (te::AudioTrack& track, const juce::String& id)
{
    if (edit == nullptr)
        return false;

    auto kind = getKind (track);

    if (isMidiKind (kind))
    {
        for (auto in : getSuitableInputs (kind))
            if (in->getDeviceID() == id)
            {
                setTrackInput (track, in);
                return true;
            }

        setTrackInput (track, nullptr);   // all MIDI inputs
        return true;
    }

    if (auto b = busIndexFromChoice (id); b >= 0)
    {
        if (getOutputChoice (track) == id)
        {
            status ("A track can't take its input from the same bus it sends to (that would feed back).");
            return false;
        }

        if (getBusTrack (b, true) == nullptr)
            return false;

        setTrackInput (track, nullptr);                                  // drop any hardware input
        track.state.setProperty (RTIDs::rtInput, id, nullptr);
        track.state.setProperty (RTIDs::rtMonitor, true, nullptr);       // heard by default, like an aux
        updateBusListener (track);
        return true;
    }

    const bool wasBus = getInputChoice (track).startsWith ("bus:");

    if (id == "none" || id.isEmpty())
    {
        setTrackInput (track, nullptr);
        if (wasBus) updateBusListener (track);
        edit->restartPlayback();
        return true;
    }

    for (auto in : getSuitableInputs (kind))
        if (in->getDeviceID() == id)
        {
            setTrackInput (track, in);
            if (wasBus) updateBusListener (track);
            edit->restartPlayback();
            return true;
        }

    return false;
}

juce::Array<Session::RouteChoice> Session::getOutputChoices (te::AudioTrack& track) const
{
    juce::Array<RouteChoice> result;
    auto& dm = engine.getDeviceManager();

    if (getKind (track) == TrackKind::midi)
    {
        result.add ({ "midi:default", "Default MIDI out" });

        for (int i = 0; i < dm.getNumMidiOutDevices(); ++i)
            if (auto mo = dm.getMidiOutDevice (i); mo != nullptr && mo->isEnabled())
                result.add ({ "out:" + mo->getDeviceID(), mo->getName() });

        return result;
    }

    result.add ({ "main", "Main Out" });

    for (int b = 0; b < numBuses; ++b)
        result.add ({ busChoiceID (b), "Bus " + juce::String (b + 1) });

    for (int i = 0; i < dm.getNumWaveOutDevices(); ++i)
        if (auto wo = dm.getWaveOutDevice (i); wo != nullptr && wo->isEnabled())
            result.add ({ "out:" + wo->getDeviceID(), wo->getName() });

    return result;
}

juce::String Session::getOutputChoice (te::AudioTrack& track) const
{
    auto& out = track.getOutput();

    if (auto dest = out.getDestinationTrack())
        if (auto b = getBusIndexForTrack (*dest); b >= 0)
            return busChoiceID (b);

    if (getKind (track) == TrackKind::midi)
        return out.usesDefaultMIDIOut() ? juce::String ("midi:default") : "out:" + out.getOutputDeviceID();

    if (out.usesDefaultAudioOut())
        return "main";

    auto id = out.getOutputDeviceID();
    return id.isEmpty() ? juce::String ("main") : "out:" + id;
}

bool Session::setOutputChoice (te::AudioTrack& track, const juce::String& id)
{
    if (edit == nullptr || edit->getTransport().isRecording())
        return false;

    auto& out = track.getOutput();

    if (auto b = busIndexFromChoice (id); b >= 0)
    {
        if (getInputChoice (track) == id)
        {
            status ("A track can't send to the same bus it takes its input from (that would feed back).");
            return false;
        }

        if (auto bus = getBusTrack (b, true))
            out.setOutputToTrack (bus);
    }
    else if (id == "main")
    {
        out.setOutputToDefaultDevice (false);
    }
    else if (id == "midi:default")
    {
        out.setOutputToDefaultDevice (true);
    }
    else if (id.startsWith ("out:"))
    {
        out.setOutputToDeviceID (id.substring (4));
    }
    else
    {
        return false;
    }

    edit->restartPlayback();
    return true;
}

juce::String Session::getChoiceName (const juce::Array<RouteChoice>& choices, const juce::String& id)
{
    for (auto& c : choices)
        if (c.id == id)
            return c.name;

    return {};
}

//==============================================================================
bool Session::isArmed (te::AudioTrack& track) const
{
    if (edit == nullptr)
        return false;

    if (isMidiKind (getKind (track)) || getInputChoice (track).startsWith ("bus:"))
        return (bool) track.state.getProperty ("rtArmed", false);

    for (auto idi : edit->getAllInputDevices())
        if (instanceMatchesTrackKind (*idi, false) && te::isOnTargetTrack (*idi, track, 0))
            return idi->isRecordingEnabled (track.itemID);

    return false;
}

void Session::setArmed (te::AudioTrack& track, bool arm)
{
    if (edit == nullptr || getKind (track) == TrackKind::auxInput || getKind (track) == TrackKind::bus)
        return;

    track.state.setProperty ("rtArmed", arm, nullptr);

    if (isMidiKind (getKind (track)))
    {
        refreshMidiRouting();
        return;
    }

    if (getInputChoice (track).startsWith ("bus:"))
    {
        updateBusListener (track);
        return;
    }

    for (auto idi : edit->getAllInputDevices())
        if (instanceMatchesTrackKind (*idi, false) && te::isOnTargetTrack (*idi, track, 0))
            idi->setRecordingEnabled (track.itemID, arm);
}

te::Plugin* Session::getBusReturn (te::AudioTrack& track)
{
    for (auto p : track.pluginList)
        if (dynamic_cast<te::AuxReturnPlugin*> (p) != nullptr && (bool) p->state.getProperty (RTIDs::rtHidden, false))
            return p;

    return nullptr;
}

void Session::updateBusListener (te::AudioTrack& track)
{
    if (edit == nullptr)
        return;

    const auto choice = getInputChoice (track);
    const int b = busIndexFromChoice (choice);
    auto existing = getBusReturn (track);

    // Not listening to a bus any more: tidy up.
    if (b < 0)
    {
        if (existing != nullptr)
            existing->deleteFromParent();

        edit->restartPlayback();
        return;
    }

    auto bus = getBusTrack (b, true);

    if (bus == nullptr)
        return;

    // Hidden Aux Return at the head of the chain: plays (and exports) the bus when monitoring.
    if (existing == nullptr)
    {
        if (auto ret = edit->getPluginCache().createNewPlugin (te::AuxReturnPlugin::xmlTypeName, {}))
        {
            ret->state.setProperty (RTIDs::rtHidden, true, nullptr);
            track.pluginList.insertPlugin (ret, 0, nullptr);
            existing = ret.get();
        }
    }

    if (existing == nullptr)
        return;

    existing->state.setProperty (te::IDs::busNum, b, nullptr);

    const bool armed = (bool) track.state.getProperty ("rtArmed", false);
    const bool monitor = isMonitoring (track);

    // While armed, the bus is recorded (and heard) through the live input instead,
    // so the return is switched off to avoid hearing it twice.
    existing->setEnabled (monitor && ! armed);

    auto& busDevice = bus->getWaveInputDevice();

    if (armed)
        edit->getEditInputDevices().getInstanceStateForInputDevice (busDevice);

    for (auto idi : edit->getAllInputDevices())
    {
        if (&idi->getInputDevice() != &busDevice)
            continue;

        const bool targeted = idi->getTargets().contains (track.itemID);

        if (armed && ! targeted)
            [[maybe_unused]] auto r = idi->setTarget (track.itemID, false, nullptr, 0);
        else if (! armed && targeted)
            [[maybe_unused]] auto r = idi->removeTarget (track.itemID, nullptr);

        if (armed)
            idi->setRecordingEnabled (track.itemID, true);
    }

    edit->restartPlayback();
}

bool Session::isMonitoring (te::AudioTrack& track) const
{
    return (bool) track.state.getProperty (RTIDs::rtMonitor, false);
}

bool Session::isMonitoringFixed (te::AudioTrack& track) const
{
    // Aux inputs always monitor.
    return getKind (track) == TrackKind::auxInput;
}

void Session::setMonitoring (te::AudioTrack& track, bool shouldMonitor)
{
    // Monitoring is per track (DP style): only this track hears its input live.
    track.state.setProperty (RTIDs::rtMonitor, shouldMonitor || getKind (track) == TrackKind::auxInput, nullptr);

    if (getInputChoice (track).startsWith ("bus:"))
        updateBusListener (track);
    else if (edit != nullptr)
        edit->restartPlayback();
}

te::InputDevice* Session::getAudioInputForMeter (te::AudioTrack& track) const
{
    if (isMidiKind (getKind (track)))
        return nullptr;

    return getTrackInput (track);
}

void Session::updateMonitorModes()
{
    // Every audio input stays in "automatic": a track hears its input when it's armed or
    // its own monitor (I) is on. (Engine patch: per-track monitor, so two tracks on the same
    // input don't both play it - that was the feedback with Aux + Audio 1.)
    for (auto wi : engine.getDeviceManager().getWaveInputDevices())
        if (wi->getMonitorMode() != te::InputDevice::MonitorMode::automatic)
            wi->setMonitorMode (te::InputDevice::MonitorMode::automatic);
}

void Session::refreshMidiRouting()
{
    if (edit == nullptr || edit->getTransport().isRecording())
        return;

    auto tracks = getTracks();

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
             && dynamic_cast<te::LevelMeterPlugin*> (p) == nullptr
             && ! (bool) p->state.getProperty (RTIDs::rtHidden, false))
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
                 || dynamic_cast<te::LevelMeterPlugin*> (list[i]) != nullptr
                 || dynamic_cast<te::AuxSendPlugin*> (list[i]) != nullptr)
            {
                listIndex = i;
                break;
            }
    }

    // A hidden bus return always stays first in the chain.
    if (listIndex == 0 && list.size() > 0 && dynamic_cast<te::AuxReturnPlugin*> (list[0]) != nullptr
         && (bool) list[0]->state.getProperty (RTIDs::rtHidden, false))
        listIndex = 1;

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
//==============================================================================
bool Session::crossfadeRegions (te::WaveAudioClip& a, te::WaveAudioClip& b, te::TimeDuration length, juce::String& error)
{
    if (a.getTrack() != b.getTrack())
    {
        error = "Crossfades are between regions on the same track.";
        return false;
    }

    auto* left = &a;
    auto* right = &b;

    if (right->getPosition().getStart() < left->getPosition().getStart())
        std::swap (left, right);

    auto lp = left->getPosition(), rp = right->getPosition();
    const auto gap = rp.getStart() - lp.getEnd();   // < 0 means they already overlap

    if (gap > te::TimeDuration::fromSeconds (0.5))
    {
        error = "Those regions don't meet. Move them together first (or let one overlap the other).";
        return false;
    }

    left->setAutoCrossfade (true);
    right->setAutoCrossfade (true);

    if (gap < 0s)
        return true;   // already overlapping: the overlap is the crossfade

    // They butt up (or nearly): stretch each into the other by half the length, as far as
    // the audio on either side of the edit allows.
    const auto meet = lp.getEnd() + gap * 0.5;
    const auto half = length * 0.5;
    const auto leftRoom = (lp.getStart() - lp.getOffset() + left->getMaximumLength()) - meet;   // audio after the left region's end
    const auto rightRoom = rp.getOffset() - (rp.getStart() - meet);                              // audio before the right region's start
    const auto extendLeft = juce::jlimit (te::TimeDuration(), half, leftRoom);
    const auto extendRight = juce::jlimit (te::TimeDuration(), half, rightRoom);

    if (extendLeft + extendRight < te::TimeDuration::fromSeconds (0.002))
    {
        error = "There's no extra audio on either side of that edit to crossfade with.";
        return false;
    }

    left->setLength ((meet + extendLeft) - lp.getStart(), true);
    const auto newStart = meet - extendRight;
    right->setPosition (te::ClipPosition { te::TimeRange (newStart, rp.getEnd()), rp.getOffset() - (rp.getStart() - newStart) });
    left->updateAutoCrossfadesAsync (true);
    return true;
}

int Session::crossfadeSelected (te::TimeDuration length)
{
    if (edit == nullptr)
        return 0;

    edit->getUndoManager().beginNewTransaction ("Crossfade");
    int done = 0;

    for (auto t : getTracks())
    {
        juce::Array<te::WaveAudioClip*> regions;

        for (auto c : getSelectedClips())
            if (c->getTrack() == t)
                if (auto wc = dynamic_cast<te::WaveAudioClip*> (c))
                    regions.add (wc);

        // One region selected: crossfade it with whichever neighbour touches it.
        if (regions.size() == 1)
            for (auto c : t->getClips())
                if (auto wc = dynamic_cast<te::WaveAudioClip*> (c); wc != nullptr && wc != regions[0])
                {
                    auto gapAfter = wc->getPosition().getStart() - regions[0]->getPosition().getEnd();
                    auto gapBefore = regions[0]->getPosition().getStart() - wc->getPosition().getEnd();

                    if (std::abs (gapAfter.inSeconds()) < 0.5 || std::abs (gapBefore.inSeconds()) < 0.5)
                        regions.add (wc);
                }

        std::sort (regions.begin(), regions.end(), [] (auto x, auto y) { return x->getPosition().getStart() < y->getPosition().getStart(); });
        juce::String err;

        for (int i = 0; i + 1 < regions.size(); ++i)
            if (crossfadeRegions (*regions[i], *regions[i + 1], length, err))
                ++done;
    }

    if (onStatus)
        onStatus (done > 0 ? "Crossfaded " + juce::String (done) + (done == 1 ? " edit" : " edits")
                           : "Select regions that meet (or one region next to another) to crossfade them");
    return done;
}

te::WaveAudioClip* Session::joinRegions (juce::Array<te::WaveAudioClip*> regions, juce::String& error)
{
    if (edit == nullptr || regions.size() < 2)
    {
        error = "Select two or more regions on one track to join them.";
        return nullptr;
    }

    auto track = dynamic_cast<te::AudioTrack*> (regions[0]->getTrack());

    for (auto r : regions)
        if (r->getTrack() != track)
            track = nullptr;

    if (track == nullptr)
    {
        error = "Join works on regions on the same track.";
        return nullptr;
    }

    std::sort (regions.begin(), regions.end(), [] (auto x, auto y) { return x->getPosition().getStart() < y->getPosition().getStart(); });
    auto range = regions[0]->getEditTimeRange();

    for (auto r : regions)
        range = range.getUnionWith (r->getEditTimeRange());

    auto audioDir = songFile.getParentDirectory().getChildFile ("Audio");
    audioDir.createDirectory();
    auto base = juce::File::createLegalFileName (track->getName()).replaceCharacter (' ', '_');
    juce::File dest;

    for (int n = 1; dest == juce::File() || dest.exists(); ++n)
        dest = audioDir.getChildFile (base + "_Join" + juce::String (n) + ".wav");

    edit->getTransport().stop (false, false);

    // Render just these regions, straight off the track (no plug-ins, no fader, not via a bus).
    const auto savedOutput = getOutputChoice (*track);
    const bool wasMuted = track->isMuted (false);
    const bool stereo = getKind (*track) != TrackKind::monoAudio;

    if (savedOutput != "main") track->getOutput().setOutputToDefaultDevice (false);
    if (wasMuted)              track->setMute (false);

    te::Renderer::Parameters p (*edit);
    p.tracksToDo = te::toBitSet (juce::Array<te::Track*> { track });
    p.allowedClips.addArray (regions);
    p.destFile = dest;
    p.audioFormat = engine.getAudioFileFormatManager().getWavFormat();
    p.bitDepth = 24;
    p.sampleRateForAudio = engine.getDeviceManager().getSampleRate() > 0 ? engine.getDeviceManager().getSampleRate() : 48000.0;
    p.time = range;
    p.usePlugins = false;
    p.useMasterPlugins = false;
    p.canRenderInMono = ! stereo;
    p.mustRenderInMono = ! stereo;
    p.checkNodesForAudio = false;

    auto result = te::Renderer::renderToFile ("Join", p);

    if (wasMuted)              track->setMute (true);
    if (savedOutput != "main") setOutputChoice (*track, savedOutput);

    if (! result.existsAsFile())
    {
        error = "The join didn't complete.";
        return nullptr;
    }

    edit->getUndoManager().beginNewTransaction ("Join");
    auto name = regions[0]->getName();
    selection.deselectAll();

    for (auto r : regions)
        r->removeFromParent();

    auto joined = track->insertWaveClip (name, result, te::ClipPosition { range, te::TimeDuration() }, false);

    if (joined == nullptr)
    {
        error = "Couldn't place the joined region.";
        return nullptr;
    }

    joined->setFadeIn (0s);
    joined->setFadeOut (0s);
    joined->setAutoCrossfade (true);
    selection.selectOnly (joined.get());

    if (onStatus)
        onStatus ("Joined " + juce::String (regions.size()) + " regions into " + result.getFileName());

    return joined.get();
}

te::WaveAudioClip* Session::joinSelected (juce::String& error)
{
    juce::Array<te::WaveAudioClip*> regions;

    for (auto c : getSelectedClips())
        if (auto wc = dynamic_cast<te::WaveAudioClip*> (c))
            regions.add (wc);

    return joinRegions (regions, error);
}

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
