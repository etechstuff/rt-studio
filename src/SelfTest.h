#pragma once

// Headless checks of the engine wiring, plus screenshots of the UI with demo content.
// Run:  RTStudio --selftest /tmp/rt-selftest     or     RTStudio --screenshot /tmp/shot

#include "MainComponent.h"
#include "MidiTools.h"
#include <iostream>

namespace SelfTestHelpers
{
    /** Writes a short test WAV: a plucky bass-like tone with a few hits. */
    inline juce::File writeTestWav (const juce::File& f, int numChannels, double seconds, double freq)
    {
        f.deleteFile();
        const double sr = 48000.0;
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> os (f.createOutputStream().release());

        if (auto writer = std::unique_ptr<juce::AudioFormatWriter> (wav.createWriterFor (os.get(), sr, (unsigned int) numChannels, 24, {}, 0)))
        {
            os.release();
            const int n = (int) (sr * seconds);
            juce::AudioBuffer<float> buf (numChannels, n);

            for (int i = 0; i < n; ++i)
            {
                const double t = i / sr;
                const double beatPos = std::fmod (t, 0.6);
                const float env = (float) std::exp (-beatPos * 6.0);
                const float v = 0.6f * env * (float) std::sin (juce::MathConstants<double>::twoPi * freq * t
                                                               + 0.8 * std::sin (juce::MathConstants<double>::twoPi * freq * 2.01 * t));

                for (int ch = 0; ch < numChannels; ++ch)
                    buf.setSample (ch, i, v * (ch == 0 ? 1.0f : 0.8f));
            }

            writer->writeFromAudioSampleBuffer (buf, 0, n);
        }

        return f;
    }

    inline void addDemoNotes (te::MidiClip& mc, juce::UndoManager* um)
    {
        // A little funk bass line and chords (beats within the part).
        const int bass[][2] = { { 36, 0 }, { 36, 1 }, { 48, 2 }, { 39, 3 }, { 41, 5 }, { 43, 6 }, { 36, 8 }, { 46, 11 }, { 36, 12 }, { 48, 14 } };

        for (auto& b : bass)
            mc.getSequence().addNote (b[0], te::BeatPosition::fromBeats (b[1] * 0.5 + 0.03 * ((b[1] % 3) - 1)),
                                      te::BeatDuration::fromBeats (0.4), 90 + (b[1] % 4) * 8, 0, um);

        const int chord[] = { 60, 63, 67, 70 };

        for (int bar = 0; bar < 2; ++bar)
            for (auto p : chord)
                mc.getSequence().addNote (p + (bar == 1 ? 5 : 0), te::BeatPosition::fromBeats (bar * 4.0 + 1.0),
                                          te::BeatDuration::fromBeats (1.5), 80, 0, um);
    }
}

//==============================================================================
inline bool runSelfTest (te::Engine& engine, juce::File dir)
{
    using namespace SelfTestHelpers;
    int failures = 0, checks = 0;

    auto check = [&] (bool ok, const juce::String& what)
    {
        ++checks;
        if (! ok) ++failures;
        std::cout << (ok ? "  PASS  " : "  FAIL  ") << what << std::endl;
    };

    dir.deleteRecursively();
    dir.createDirectory();

    Session s (engine);
    check (s.newSong ("Self Test", dir), "create a new song with its own folder");

    auto edit = s.getEdit();
    check (edit != nullptr, "song is open");

    if (edit == nullptr)
        return false;

    check (s.getSongFile().existsAsFile(), "song file saved: " + s.getSongFile().getFileName());
    check (s.getSongFolder().getChildFile ("Audio").isDirectory(), "Audio folder created");

    auto tracks = te::getAudioTracks (*edit);
    check (tracks.size() == 3, "new song starts with 3 tracks");
    check (Session::getKind (*tracks[0]) == TrackKind::monoAudio
            && Session::getKind (*tracks[1]) == TrackKind::stereoAudio
            && Session::getKind (*tracks[2]) == TrackKind::instrument, "track kinds: mono, stereo, instrument");
    check (Session::getInserts (*tracks[2]).size() == 1 && Session::isInstrumentPlugin (*Session::getInserts (*tracks[2])[0]),
           "instrument track has its instrument loaded");

    auto midiTrack = s.addTrack (TrackKind::midi);
    auto auxTrack = s.addTrack (TrackKind::auxInput);
    check (midiTrack != nullptr && Session::getKind (*midiTrack) == TrackKind::midi, "add MIDI track");
    check (auxTrack != nullptr && Session::getKind (*auxTrack) == TrackKind::auxInput && s.isMonitoring (*auxTrack),
           "add aux input track (monitoring always on)");
    check (auxTrack != nullptr && auxTrack->getName() == "Aux", "aux track is simply named \"Aux\"");
    s.setArmed (*auxTrack, true);
    check (! s.isArmed (*auxTrack), "aux input can't be record-armed");

    // Transport options
    s.setCountInBars (1);
    check (s.getCountInBars() == 1, "count-in 1 bar");
    s.setCountInBars (2);
    check (s.getCountInBars() == 2, "count-in 2 bars");
    s.setOverdub (false);
    check (! s.isOverdub(), "overdub off (replace mode)");
    s.setOverdub (true);
    check (s.isOverdub(), "overdub on");
    s.setTempo (96.0);
    check (std::abs (s.getTempo() - 96.0) < 0.001, "tempo 96");
    s.setTimeSig ("4/4");

    // Snap
    s.setSnapBeats (1.0);
    auto& ts = edit->tempoSequence;
    auto snapped = s.snapTime (ts.toTime (te::BeatPosition::fromBeats (1.4)));
    check (std::abs (ts.toBeats (snapped).inBeats() - 1.0) < 1e-6, "snap to 1/4 grid");

    // MIDI part + timing tools
    auto keys = tracks[2];
    auto mc = s.createEmptyMidiClip (*keys, { 0s, ts.toTime (te::BeatPosition::fromBeats (8.0)) });
    check (mc != nullptr, "create MIDI part");

    if (mc == nullptr)
        return false;

    auto um = &edit->getUndoManager();
    auto& seq = mc->getSequence();
    for (double b : { 0.07, 0.55, 1.02, 1.49, 2.26, 3.74 })
        seq.addNote (60, te::BeatPosition::fromBeats (b), te::BeatDuration::fromBeats (0.2), 100, 0, um);

    MidiTools::quantise (*mc, 0.5, 1.0f, 50.0f, false);
    {
        juce::Array<double> starts;
        for (auto n : seq.getNotes()) starts.add (n->getStartBeat().inBeats());
        starts.sort();
        check (std::abs (starts[0] - 0.0) < 1e-6 && std::abs (starts[1] - 0.5) < 1e-6 && std::abs (starts[2] - 1.0) < 1e-6
                 && std::abs (starts[3] - 1.5) < 1e-6 && std::abs (starts[4] - 2.5) < 1e-6 && std::abs (starts[5] - 3.5) < 1e-6,
               "quantize to 1/8 at 100%");
    }

    um->undo();
    {
        juce::Array<double> starts;
        for (auto n : seq.getNotes()) starts.add (n->getStartBeat().inBeats());
        starts.sort();
        check (std::abs (starts[0] - 0.07) < 1e-6, "undo quantize");
    }

    MidiTools::quantise (*mc, 0.5, 0.5f, 50.0f, false);
    {
        juce::Array<double> starts;
        for (auto n : seq.getNotes()) starts.add (n->getStartBeat().inBeats());
        starts.sort();
        check (std::abs (starts[0] - 0.035) < 1e-6, "quantize at 50% strength moves halfway");
    }

    MidiTools::quantise (*mc, 0.25, 1.0f, 50.0f, false);
    MidiTools::swing (*mc, 0.25, 66.0f);
    {
        // 0.5 is an on-beat 16th (index 2) - stays. Nothing at odd 16ths yet, so add one.
        seq.addNote (64, te::BeatPosition::fromBeats (0.25), te::BeatDuration::fromBeats (0.2), 100, 0, um);
        MidiTools::swing (*mc, 0.25, 66.0f);
        double swung = -1;
        for (auto n : seq.getNotes()) if (n->getNoteNumber() == 64) swung = n->getStartBeat().inBeats();
        check (std::abs (swung - (0.25 + 0.25 * 0.32)) < 1e-6, "swing 66% pushes the off-beat 16th to " + juce::String (swung, 3));
    }

    MidiTools::quantise (*mc, 0.25, 1.0f, 62.0f, false);
    {
        double q = -1;
        for (auto n : seq.getNotes()) if (n->getNoteNumber() == 64) q = n->getStartBeat().inBeats();
        check (std::abs (q - (0.25 + 0.25 * 0.24)) < 1e-6, "quantize with 62% swing");
    }

    MidiTools::transpose (*mc, 12);
    check (seq.getNotes()[0]->getNoteNumber() >= 72, "transpose +12");
    um->undo();
    check (seq.getNotes()[0]->getNoteNumber() < 72, "undo transpose");

    MidiTools::humanise (*mc, 0.02, 6);
    bool withinRange = true;
    for (auto n : seq.getNotes())
        withinRange = withinRange && n->getVelocity() >= 94 && n->getVelocity() <= 106;
    check (withinRange, "humanize keeps velocity within +/-6");

    MidiTools::setFixedVelocity (*mc, 90);
    MidiTools::changeVelocity (*mc, 100.0f, 10);
    check (seq.getNotes()[0]->getVelocity() == 100, "velocity tools");

    MidiTools::legato (*mc);
    {
        auto notes = seq.getNotes();
        std::sort (notes.begin(), notes.end(), [] (auto a, auto b) { return a->getStartBeat() < b->getStartBeat(); });
        check (std::abs (notes[0]->getEndBeat().inBeats() - notes[1]->getStartBeat().inBeats()) < 1e-6, "legato");
    }

    // Live (non-destructive) quantize on the part
    {
        te::QuantisationType q;
        q.setType ("1/4 beat");
        mc->setQuantisation (q);
        check (mc->getQuantisation().isEnabled(), "live quantize setting on the part");
    }

    // Import audio
    auto wav = writeTestWav (dir.getChildFile ("test tone.wav"), 1, 2.0, 110.0);
    check (s.importAudioFile (wav, tracks[0]), "import audio onto the mono track");
    check (tracks[0]->getClips().size() == 1, "audio part placed");
    check (s.getSongFolder().getChildFile ("Audio").getChildFile ("test tone.wav").existsAsFile(), "imported file copied into the song's Audio folder");

    // Plug-in inserts
    auto eq = s.createBuiltIn (te::EqualiserPlugin::xmlTypeName);
    s.insertPlugin (*tracks[0], eq, 0);
    auto comp = s.createBuiltIn (te::CompressorPlugin::xmlTypeName);
    s.insertPlugin (*tracks[0], comp, 1);
    auto inserts = Session::getInserts (*tracks[0]);
    check (inserts.size() == 2 && inserts[0] == eq.get() && inserts[1] == comp.get(), "insert EQ then compressor");
    check (tracks[0]->pluginList.indexOf (comp.get()) < tracks[0]->pluginList.indexOf (tracks[0]->getVolumePlugin()),
           "inserts sit before the fader");

    auto masterRev = s.createBuiltIn (te::ReverbPlugin::xmlTypeName);
    Session::insertPlugin (edit->getMasterPluginList(), masterRev, 0);
    check (Session::getInserts (edit->getMasterPluginList()).contains (masterRev.get()), "master insert");
    masterRev->deleteFromParent();
    eq = nullptr;
    comp = nullptr;
    masterRev = nullptr;

    // Fader
    tracks[0]->getVolumePlugin()->setVolumeDb (-6.0f);
    check (std::abs (tracks[0]->getVolumePlugin()->getVolumeDb() + 6.0f) < 0.05f, "fader to -6 dB");
    tracks[0]->getVolumePlugin()->setVolumeDb (0.0f);

    // Edit tools
    s.selection.selectOnly (tracks[0]->getClips()[0]);
    edit->getTransport().setPosition (ts.toTime (te::BeatPosition::fromBeats (1.0)));
    s.splitSelectedAtPlayhead();
    check (tracks[0]->getClips().size() == 2, "split at playhead");
    s.selection.selectOnly (tracks[0]->getClips()[1]);
    s.duplicateSelected();
    check (tracks[0]->getClips().size() == 3, "duplicate");
    s.selection.selectOnly (tracks[0]->getClips()[2]);
    s.deleteSelected();
    check (tracks[0]->getClips().size() == 2, "delete");

    // Export
    auto mixFile = dir.getChildFile ("mix.wav");
    juce::String err;
    const bool exported = s.exportMix (mixFile, false, err);
    check (exported && mixFile.existsAsFile(), "export mix to WAV " + err);

    if (mixFile.existsAsFile())
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();

        if (auto reader = std::unique_ptr<juce::AudioFormatReader> (fm.createReaderFor (mixFile)))
        {
            juce::Range<float> r[2];
            reader->readMaxLevels (0, reader->lengthInSamples, r, (int) juce::jmin (2u, reader->numChannels));
            auto peak = juce::jmax (std::abs (r[0].getStart()), std::abs (r[0].getEnd()));
            check (reader->bitsPerSample == 24 && reader->numChannels == 2, "export is 24-bit stereo");
            check (peak > 0.01f, "export has audio (peak " + juce::String (juce::Decibels::gainToDecibels (peak), 1) + " dB)");
        }
    }

    // Save, reopen and compare
    const int numNotes = seq.getNumNotes();
    keys->setName ("Funk Keys");
    check (s.save(), "save");
    auto songFile = s.getSongFile();
    s.closeSong();
    check (s.openSong (songFile), "reopen song");

    if (auto e2 = s.getEdit())
    {
        auto t2 = te::getAudioTracks (*e2);
        check (t2.size() == 5, "5 tracks after reopening");

        if (t2.size() == 5)
        {
            check (Session::getKind (*t2[3]) == TrackKind::midi && Session::getKind (*t2[4]) == TrackKind::auxInput,
                   "track kinds kept after reopening");
            check (t2[2]->getName() == "Funk Keys", "track name kept");

            te::MidiClip* reopened = nullptr;
            for (auto c : t2[2]->getClips()) if (auto m2 = dynamic_cast<te::MidiClip*> (c)) reopened = m2;
            check (reopened != nullptr && reopened->getSequence().getNumNotes() == numNotes, "MIDI notes kept after reopening");
            check (Session::getInserts (*t2[0]).size() == 2, "inserts kept after reopening");
        }

        check (std::abs (s.getTempo() - 96.0) < 0.001, "tempo kept after reopening");
        check (s.getCountInBars() == 2 && s.isOverdub(), "count-in and overdub kept after reopening");
    }

    // Save As copies recordings into the new folder
    auto copyFolder = dir.getChildFile ("Self Test copy");
    copyFolder.createDirectory();
    check (s.saveAs (copyFolder.getChildFile ("Self Test copy.rtsong")), "save as");
    check (copyFolder.getChildFile ("Audio").getChildFile ("test tone.wav").existsAsFile(), "save as copies the audio");

    s.closeSong();

    std::cout << std::endl << (checks - failures) << " of " << checks << " checks passed" << std::endl;
    return failures == 0;
}

//==============================================================================
inline void takeScreenshots (MainComponent& main, const juce::File& outBase)
{
    using namespace SelfTestHelpers;
    auto& s = main.getSession();

    // Fresh demo song
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("rt-screens");
    dir.deleteRecursively();
    dir.createDirectory();
    s.newSong ("Demo Groove", dir);

    auto edit = s.getEdit();
    auto tracks = te::getAudioTracks (*edit);
    auto& ts = edit->tempoSequence;
    s.setTempo (98.0);

    edit->getTransport().setPosition (0s);
    s.importAudioFile (writeTestWav (dir.getChildFile ("Lead Vox.wav"), 1, 9.5, 220.0), tracks[0]);
    tracks[0]->setName ("Lead Vox");
    edit->getTransport().setPosition (ts.toTime (te::BeatPosition::fromBeats (4.0)));
    s.importAudioFile (writeTestWav (dir.getChildFile ("Guitar.wav"), 2, 7.0, 330.0), tracks[1]);
    tracks[1]->setName ("Guitar");

    auto mc = s.createEmptyMidiClip (*tracks[2], { ts.toTime (te::BeatPosition::fromBeats (0.0)), ts.toTime (te::BeatPosition::fromBeats (8.0)) });
    addDemoNotes (*mc, nullptr);
    auto mc2 = s.createEmptyMidiClip (*tracks[2], { ts.toTime (te::BeatPosition::fromBeats (8.0)), ts.toTime (te::BeatPosition::fromBeats (16.0)) });
    addDemoNotes (*mc2, nullptr);
    tracks[2]->setName ("Funk Keys");

    s.addTrack (TrackKind::midi, "Ext Synth");
    s.addTrack (TrackKind::auxInput);

    s.insertPlugin (*tracks[0], s.createBuiltIn (te::EqualiserPlugin::xmlTypeName), 0);
    s.insertPlugin (*tracks[0], s.createBuiltIn (te::CompressorPlugin::xmlTypeName), 1);
    s.insertPlugin (*tracks[1], s.createBuiltIn (te::ReverbPlugin::xmlTypeName), 0);
    s.setArmed (*tracks[0], true);
    edit->getTransport().setLoopRange ({ 0s, ts.toTime (te::BeatPosition::fromBeats (16.0)) });
    edit->getTransport().looping = true;
    edit->getTransport().setPosition (ts.toTime (te::BeatPosition::fromBeats (6.5)));
    s.setCountInBars (1);
    s.save();

    auto shoot = [&main] (const juce::File& f)
    {
        juce::MessageManager::getInstance()->runDispatchLoopUntil (600);
        auto img = main.createComponentSnapshot (main.getLocalBounds(), true, 1.0f);
        f.deleteFile();
        juce::FileOutputStream os (f);
        juce::PNGImageFormat().writeImageToStream (img, os);
    };

    main.setView (0);
    s.selection.selectOnly (tracks[2]);
    shoot (outBase.withFileExtension ("").getSiblingFile (outBase.getFileNameWithoutExtension() + "_arrange.png"));

    s.selection.selectOnly (mc);
    main.openEditorFor (mc);
    shoot (outBase.getSiblingFile (outBase.getFileNameWithoutExtension() + "_pianoroll.png"));

    auto audioClip = tracks[0]->getClips()[0];
    main.openEditorFor (audioClip);
    shoot (outBase.getSiblingFile (outBase.getFileNameWithoutExtension() + "_audioeditor.png"));

    main.toggleEditor();
    main.setView (1);
    shoot (outBase.getSiblingFile (outBase.getFileNameWithoutExtension() + "_mixer.png"));

    // Stress: structural changes while every view is alive.
    auto pump = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (400); };
    main.setView (0);
    edit->getTransport().play (false);
    pump();
    s.deleteTrack (*te::getAudioTracks (*edit)[3]);
    pump();
    edit->getUndoManager().undo();
    pump();
    std::cout << "stress: tracks after delete+undo = " << te::getAudioTracks (*edit).size() << std::endl;

    for (auto t : te::getAudioTracks (*edit))
    {
        s.selection.selectOnly (t);
        pump();
    }

    main.openEditorFor (mc);
    pump();
    s.selection.selectOnly (mc);
    s.deleteSelected();
    pump();
    pump();
    edit->getUndoManager().undo();
    pump();
    main.setView (1);
    pump();
    edit->getTransport().stop (false, false);

    auto firstSong = s.getSongFile();
    s.save();
    s.newSong ("Second Song", dir);
    pump();
    main.setView (0);
    pump();
    s.openSong (firstSong);
    pump();
    main.setView (1);
    pump();
    std::cout << "stress: reopened " << s.getSongName() << " with " << te::getAudioTracks (*s.getEdit()).size() << " tracks" << std::endl;
}
