#pragma once

#include "Common.h"

//==============================================================================
/** The five kinds of track RT Studio makes. Stored on each track's state. */
enum class TrackKind
{
    monoAudio = 0,
    stereoAudio,
    instrument,
    midi,
    auxInput,
    bus          // hidden: Bus 1-10
};

juce::String getTrackKindName (TrackKind);
juce::String getTrackKindShortName (TrackKind);

namespace RTIDs
{
    inline const juce::Identifier rtKind      { "rtKind" };
    inline const juce::Identifier rtMonitor   { "rtMonitor" };
    inline const juce::Identifier rtInput     { "rtInput" };
    inline const juce::Identifier rtOverdub   { "rtOverdub" };
    inline const juce::Identifier rtSnap      { "rtSnap" };
    inline const juce::Identifier rtInputQuantise { "rtInputQuantise" };
    inline const juce::Identifier rtBusIndex  { "rtBusIndex" };
    inline const juce::Identifier rtHidden    { "rtHidden" };
}

//==============================================================================
/** Engine hooks: input layout (mono inputs and stereo pairs side by side),
    where recordings go, and click-free clip edges. */
class RTEngineBehaviour : public te::EngineBehaviour
{
public:
    bool isDescriptionOfWaveDevicesSupported() override     { return true; }
    void describeWaveDevices (std::vector<te::WaveDeviceDescription>&, juce::AudioIODevice&, bool isInput) override;
    juce::File getFileForNewAudioRecording (te::Track&, const juce::String& fileExtension) override;
    bool autoAddClipEdgeFades() override                    { return true; }
    bool areAudioClipsRemappedWhenTempoChanges() override   { return false; }
    bool areAutoTempoClipsRemappedWhenTempoChanges() override { return true; }   // tempo-locked parts follow the beats
};

//==============================================================================
/** Owns the current song (a Tracktion Edit) and everything that changes it. */
class Session : public juce::ChangeBroadcaster,
                private juce::ChangeListener,
                private juce::Timer,
                private juce::ValueTree::Listener
{
public:
    explicit Session (te::Engine&);
    ~Session() override;

    te::Engine& engine;
    te::SelectionManager selection { engine };

    //==============================================================================
    static juce::File getSongsFolder();
    static juce::String songFileExtension()        { return ".rtsong"; }

    /** Makes a new song folder (Name/Name.rtsong + Audio/) and opens it. */
    bool newSong (const juce::String& name, juce::File parentFolder = {});
    bool openSong (const juce::File&);
    bool save();
    bool saveAs (const juce::File& newSongFile);
    void closeSong();

    te::Edit* getEdit() const noexcept              { return edit.get(); }

    /** Views register here so they can drop every reference to the song before it's deleted. */
    struct Listener
    {
        virtual ~Listener() = default;
        virtual void songAboutToClose() = 0;
    };

    void addListener (Listener* l)                  { listeners.add (l); }
    void removeListener (Listener* l)               { listeners.remove (l); }
    juce::File getSongFile() const noexcept         { return songFile; }
    juce::File getSongFolder() const                { return songFile.getParentDirectory(); }
    juce::String getSongName() const                { return songFile.getFileNameWithoutExtension(); }

    //==============================================================================
    te::AudioTrack* addTrack (TrackKind, juce::String name = {}, te::Plugin::Ptr instrument = {});
    static TrackKind getKind (const te::Track&);

    /** The tracks you see (buses are hidden). */
    juce::Array<te::AudioTrack*> getTracks() const;

    static constexpr int numBuses = 10;
    te::AudioTrack* getBusTrack (int index, bool createIfMissing);
    static int getBusIndexForTrack (const te::Track&);
    static juce::String busChoiceID (int index);

    /** Input/output routing, DP style. IDs: "none", "main", "bus:N", "out:<device>", or an input device ID. */
    struct RouteChoice { juce::String id, name; };
    juce::Array<RouteChoice> getInputChoices (TrackKind) const;
    juce::String getInputChoice (te::AudioTrack&) const;
    bool setInputChoice (te::AudioTrack&, const juce::String& id);
    juce::Array<RouteChoice> getOutputChoices (te::AudioTrack&) const;
    juce::String getOutputChoice (te::AudioTrack&) const;
    bool setOutputChoice (te::AudioTrack&, const juce::String& id);
    static juce::String getChoiceName (const juce::Array<RouteChoice>&, const juce::String& id);
    static bool isMidiKind (TrackKind k)            { return k == TrackKind::instrument || k == TrackKind::midi; }
    void deleteTrack (te::Track&);

    /** Lists the inputs that suit a track: mono inputs for mono/aux, pairs for stereo, MIDI for the rest. */
    juce::Array<te::InputDevice*> getSuitableInputs (TrackKind) const;
    te::InputDevice* getTrackInput (te::AudioTrack&) const;
    void setTrackInput (te::AudioTrack&, te::InputDevice*);

    bool isArmed (te::AudioTrack&) const;
    void setArmed (te::AudioTrack&, bool);
    bool isMonitoring (te::AudioTrack&) const;
    bool isMonitoringFixed (te::AudioTrack&) const;
    /** The hidden Aux Return a bus-listening track uses (nullptr if it isn't listening to a bus). */
    static te::Plugin* getBusReturn (te::AudioTrack&);
    void setMonitoring (te::AudioTrack&, bool);

    /** Level of the input feeding this track (for meters while armed). */
    te::InputDevice* getAudioInputForMeter (te::AudioTrack&) const;

    /** Sends MIDI from the keyboard to the selected instrument/MIDI track (plus armed ones). */
    void refreshMidiRouting();
    te::AudioTrack* getMidiThruTrack() const        { return midiThruTrack.get(); }

    //==============================================================================
    // Transport options
    void togglePlay();
    void stop();
    void toggleRecord();
    void returnToStart();
    bool isOverdub() const;
    void setOverdub (bool);
    int getCountInBars() const;
    void setCountInBars (int);           // 0, 1 or 2
    bool isClickOn() const;
    void setClickOn (bool);
    double getTempo() const;
    void setTempo (double);
    juce::String getTimeSig() const;
    void setTimeSig (const juce::String&);
    juce::String getInputQuantise() const;
    void setInputQuantise (const juce::String& typeOrEmpty);

    /** Snap grid in beats (0 = off). */
    double getSnapBeats() const;
    void setSnapBeats (double);
    te::TimePosition snapTime (te::TimePosition) const;

    //==============================================================================
    // Plug-ins
    te::Plugin::Ptr createPlugin (const juce::PluginDescription&);
    te::Plugin::Ptr createBuiltIn (const juce::String& xmlType);
    /** User inserts, i.e. everything except the fader and meter. */
    static juce::Array<te::Plugin*> getInserts (te::Track&);
    static juce::Array<te::Plugin*> getInserts (te::PluginList&);
    void insertPlugin (te::Track&, te::Plugin::Ptr, int insertIndex);
    static void insertPlugin (te::PluginList&, te::Plugin::Ptr, int insertIndex);
    static bool isInstrumentPlugin (te::Plugin&);

    //==============================================================================
    // Editing helpers
    void deleteSelected();
    void splitSelectedAtPlayhead();
    void duplicateSelected();
    bool importAudioFile (const juce::File&, te::AudioTrack* target = nullptr);
    bool importMidiFile (const juce::File&, te::AudioTrack* target = nullptr);
    te::MidiClip* createEmptyMidiClip (te::AudioTrack&, te::TimeRange);
    juce::Array<te::Clip*> getSelectedClips() const;
    te::AudioTrack* getSelectedTrack() const;

    /** Lock to Tempo: stretches an audio part so its beats line up with the song.
        Uses the file's own tempo tag if it has one, otherwise detects it.
        Returns false if no sensible tempo could be found. */
    bool lockToTempo (te::WaveAudioClip&, double knownSourceBpm = 0.0);
    void unlockTempo (te::WaveAudioClip&);
    static double getSourceBpm (te::WaveAudioClip&);
    /** Corrects the part's original tempo (e.g. if detection picked half or double time). */
    void setSourceBpm (te::WaveAudioClip&, double bpm);

    bool isLockImportsToTempo() const;
    void setLockImportsToTempo (bool);

    /** Crossfade: where two regions on a track meet (or overlap), makes them overlap by
        'length' and fades one into the other. Overlapping regions always crossfade. */
    bool crossfadeRegions (te::WaveAudioClip& left, te::WaveAudioClip& right, te::TimeDuration length, juce::String& error);
    /** Crossfades every pair of neighbouring regions among the selection. */
    int crossfadeSelected (te::TimeDuration length);

    /** Join: renders the given regions of one track (with their gain, fades and crossfades,
        no plug-ins) to a new file in the song's Audio folder and puts one region in their place. */
    te::WaveAudioClip* joinRegions (juce::Array<te::WaveAudioClip*>, juce::String& error);
    te::WaveAudioClip* joinSelected (juce::String& error);

    /** Renders the whole song (or the loop range) to a 24-bit WAV. */
    bool exportMix (const juce::File& dest, bool loopRangeOnly, juce::String& error);

    int getRecordBitDepth() const;
    void setRecordBitDepth (int bits);   // 24 or 32

    std::function<void (const juce::String&)> onStatus;

private:
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override;
    juce::ListenerList<Listener> listeners;
    std::unique_ptr<te::Edit> edit;
    juce::File songFile;
    te::AudioTrack::Ptr midiThruTrack;

    void loadEdit (std::unique_ptr<te::Edit>, const juce::File&);
    void prepareEdit();
    void reapplyDevices();
    juce::String deviceSignature;
    void setupNewTrack (te::AudioTrack&, TrackKind);
    void updateBusListener (te::AudioTrack&);
    void updateMonitorModes();
    void applyOverdubToDevices();
    void ensureMasterMeter();
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void status (const juce::String& s)             { if (onStatus) onStatus (s); }

    JUCE_DECLARE_WEAK_REFERENCEABLE (Session)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Session)
};
