#pragma once

// Headless checks of the engine wiring, plus screenshots of the UI with demo content.
// Run:  RTStudio --selftest /tmp/rt-selftest     or     RTStudio --screenshot /tmp/shot

#include "MainComponent.h"
#include "SequenceEditor.h"
#include "MidiTools.h"
#include "PluginScanner.h"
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

    /** A drum-ish loop with a hit on every beat at the given tempo (for tempo detection). */
    inline juce::File writeBeatWav (const juce::File& f, double bpm, int beats)
    {
        f.deleteFile();
        const double sr = 44100.0;
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> os (f.createOutputStream().release());

        if (auto writer = std::unique_ptr<juce::AudioFormatWriter> (wav.createWriterFor (os.get(), sr, 2, 24, {}, 0)))
        {
            os.release();
            const int n = (int) (sr * beats * 60.0 / bpm);
            juce::AudioBuffer<float> buf (2, n);
            juce::Random r (1);

            for (int i = 0; i < n; ++i)
            {
                const double t = i / sr;
                const double beatLen = 60.0 / bpm;
                const double inBeat = std::fmod (t, beatLen);
                const int beatNum = (int) (t / beatLen);
                const double kick = (beatNum % 2 == 0) ? std::exp (-inBeat * 30.0) * std::sin (juce::MathConstants<double>::twoPi * (50.0 + 80.0 * std::exp (-inBeat * 40.0)) * inBeat) : 0.0;
                const double snare = (beatNum % 2 == 1) ? std::exp (-inBeat * 25.0) * (r.nextFloat() * 2.0 - 1.0) * 0.7 : 0.0;
                const double inEighth = std::fmod (t, beatLen / 2.0);
                const double hat = std::exp (-inEighth * 90.0) * (r.nextFloat() * 2.0 - 1.0) * 0.25;
                const float v = (float) (0.8 * kick + snare + hat);
                buf.setSample (0, i, v);
                buf.setSample (1, i, v);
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

    auto tracks = s.getTracks();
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

    // Routing (DP style): aux In -> Bus, track input Bus -> Main
    check (s.getOutputChoice (*auxTrack) == Session::busChoiceID (0), "new aux sends to Bus 1");
    check (s.getBusTrack (0, false) != nullptr && ! s.getTracks().contains (s.getBusTrack (0, false)), "Bus 1 exists and is hidden from the track list");
    check (s.setInputChoice (*tracks[0], Session::busChoiceID (0)) && s.getInputChoice (*tracks[0]) == Session::busChoiceID (0),
           "a track can take its input from Bus 1");
    check (s.isMonitoring (*tracks[0]) && Session::getBusReturn (*tracks[0]) != nullptr && Session::getBusReturn (*tracks[0])->isEnabled(),
           "a track listening to a bus hears it (monitor on, hidden return)");
    check (Session::getInserts (*tracks[0]).isEmpty() || ! Session::getInserts (*tracks[0]).contains (Session::getBusReturn (*tracks[0])),
           "the bus return is hidden from the inserts");
    s.setArmed (*tracks[0], true);
    check (s.isArmed (*tracks[0]) && ! Session::getBusReturn (*tracks[0])->isEnabled(), "armed bus track records via the live input (return off, no doubling)");
    s.setArmed (*tracks[0], false);
    check (! s.setOutputChoice (*tracks[0], Session::busChoiceID (0)), "can't send a track to the bus it listens to (feedback guard)");
    check (s.getOutputChoice (*tracks[0]) == "main", "track output stays Main Out");
    check (s.getInputChoices (TrackKind::auxInput).size() >= 1 && s.getInputChoices (TrackKind::monoAudio).size() >= 11,
           "input lists: hardware inputs + 10 buses");
    check (s.getOutputChoices (*tracks[0]).size() >= 11, "output lists: Main + 10 buses + hardware outs");
    s.setInputChoice (*tracks[0], "none");
    s.setMonitoring (*tracks[0], true);
    check (s.isMonitoring (*tracks[0]) && ! s.isMonitoring (*tracks[1]), "monitor is per track");
    s.setMonitoring (*tracks[0], false);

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

    // Lock to Tempo: a 120 BPM beat dropped into a 96 BPM song
    {
        auto beat = writeBeatWav (dir.getChildFile ("beat 120.wav"), 120.0, 16);
        auto beatTrack = s.addTrack (TrackKind::stereoAudio, "Beat");
        edit->getTransport().setPosition (0s);
        s.setLockImportsToTempo (true);
        check (s.importAudioFile (beat, beatTrack), "import a 120 BPM beat");

        if (auto wc = dynamic_cast<te::WaveAudioClip*> (beatTrack->getClips().getFirst()))
        {
            const double src = Session::getSourceBpm (*wc);
            const bool tempoOk = std::abs (src - 120.0) < 1.0 || std::abs (src - 60.0) < 0.5 || std::abs (src - 240.0) < 2.0;
            check (wc->getAutoTempo() && tempoOk, "imported beat locked to tempo (detected " + juce::String (src, 2) + " BPM)");

            s.setSourceBpm (*wc, 120.0);
            auto lenBeats = ts.toBeats (wc->getPosition().getEnd()).inBeats() - ts.toBeats (wc->getPosition().getStart()).inBeats();
            check (std::abs (lenBeats - 16.0) < 0.01, "locked part is 16 beats long at the song tempo (" + juce::String (lenBeats, 2) + ")");
            check (std::abs (wc->getPosition().getLength().inSeconds() - 10.0) < 0.01, "16 beats at 96 BPM = 10 seconds");

            s.setTempo (120.0);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
            {
                // Song tempo changes keep it on the beat: the part follows the beats.
                auto lb = ts.toBeats (wc->getPosition().getEnd()).inBeats() - ts.toBeats (wc->getPosition().getStart()).inBeats();
                check (std::abs (lb - 16.0) < 0.05, "still 16 beats after changing the song tempo (" + juce::String (lb, 2) + ")");
            }
            s.setTempo (96.0);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (200);

            s.unlockTempo (*wc);
            check (! wc->getAutoTempo() && std::abs (wc->getPosition().getLength().inSeconds() - 8.0) < 0.01, "unlock puts it back to its own length");

            check (s.lockToTempo (*wc, 120.0) && wc->getAutoTempo(), "lock at a typed-in tempo");
        }

        s.deleteTrack (*beatTrack);
    }

    // Plug-in list: scanned once, then only new ones
    {
        StartupPluginScanner first (engine, [] (const juce::String&) {});
        first.start();
        for (int i = 0; i < 3000 && first.isRunning(); ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
        check (! first.isRunning(), "plug-in check finishes");

        const int count = engine.getPluginManager().knownPluginList.getNumTypes();
        StartupPluginScanner second (engine, [] (const juce::String&) {});
        auto t0 = juce::Time::getMillisecondCounterHiRes();
        second.start();
        for (int i = 0; i < 3000 && second.isRunning(); ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
        check (! second.isRunning() && engine.getPluginManager().knownPluginList.getNumTypes() == count,
               "second launch rescans nothing (" + juce::String (count) + " plug-ins known, check took "
                 + juce::String ((juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0, 2) + " s)");
        check (engine.getPropertyStorage().getXmlProperty (te::SettingID::knownPluginList) != nullptr
                || engine.getPropertyStorage().getXmlProperty (te::SettingID::knownPluginList64) != nullptr,
               "plug-in list is saved to settings");
    }

    // Third-party plug-ins (on a Mac: Apple's Audio Units) load, play and open
    {
        auto types = engine.getPluginManager().knownPluginList.getTypes();
        int tried = 0, loaded = 0;
        auto fx = s.addTrack (TrackKind::stereoAudio, "AU Test");

        for (auto& d : types)
        {
            if (tried >= 6 || d.pluginFormatName == "LADSPA")
                continue;

            ++tried;
            std::cout << "  ...loading " << d.pluginFormatName << " " << d.manufacturerName << " / " << d.name << std::endl;

            if (auto p = s.createPlugin (d))
            {
                auto ep = dynamic_cast<te::ExternalPlugin*> (p.get());
                const bool ok = ep != nullptr && ep->getAudioPluginInstance() != nullptr;
                check (ok, "load " + d.name + " (" + d.pluginFormatName + ")");

                if (ok)
                {
                    ++loaded;

                    if (d.isInstrument)
                    {
                        auto inst = s.addTrack (TrackKind::instrument, "AU Inst", p);
                        auto imc = s.createEmptyMidiClip (*inst, te::TimeRange (0_tp, te::TimeDuration::fromSeconds (2.0)));
                        imc->getSequence().addNote (60, 0_bp, 1_bd, 100, 0, nullptr);
                    }
                    else
                    {
                        s.insertPlugin (*fx, p, 0);
                    }
                }
            }
            else
            {
                check (false, "create " + d.name);
            }
        }

        if (tried > 0)
        {
            juce::String err;
            auto f = dir.getChildFile ("au-test.wav");
            std::cout << "  ...exporting with third-party plug-ins" << std::endl;
            check (s.exportMix (f, false, err) && f.existsAsFile(), "export with " + juce::String (loaded) + " third-party plug-ins loaded " + err);
        }
        else
        {
            std::cout << "  (no third-party plug-ins on this machine)" << std::endl;
        }

        for (auto t : s.getTracks())
            if (t->getName().startsWith ("AU "))
                s.deleteTrack (*t);
    }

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

    // Audio sent to a bus, picked up by another track, ends up in the mix
    {
        auto src = s.addTrack (TrackKind::monoAudio, "To Bus");
        auto dst = s.addTrack (TrackKind::stereoAudio, "From Bus");
        edit->getTransport().setPosition (0s);
        s.setLockImportsToTempo (false);
        s.importAudioFile (writeTestWav (dir.getChildFile ("bus tone.wav"), 1, 2.0, 220.0), src);

        for (auto t : s.getTracks())
            if (t != src && t != dst)
                t->setMute (true);

        s.setOutputChoice (*src, Session::busChoiceID (2));
        auto busOnly = dir.getChildFile ("bus-unheard.wav");
        juce::String e1;
        s.exportMix (busOnly, false, e1);

        s.setInputChoice (*dst, Session::busChoiceID (2));
        auto busHeard = dir.getChildFile ("bus-heard.wav");
        juce::String e2;
        s.exportMix (busHeard, false, e2);

        auto peakOf = [] (const juce::File& f)
        {
            juce::AudioFormatManager fm;
            fm.registerBasicFormats();
            if (auto r = std::unique_ptr<juce::AudioFormatReader> (fm.createReaderFor (f)))
            {
                juce::Range<float> lv[2];
                r->readMaxLevels (0, r->lengthInSamples, lv, 2);
                return juce::jmax (std::abs (lv[0].getStart()), std::abs (lv[0].getEnd()), std::abs (lv[1].getStart()), std::abs (lv[1].getEnd()));
            }
            return -1.0f;
        };

        auto p1 = peakOf (busOnly), p2 = peakOf (busHeard);
        check (p1 >= 0.0f && p1 < 0.001f, "audio sent to a bus nobody listens to is silent (" + juce::String (p1, 4) + ")");
        check (p2 > 0.01f, "audio sent to Bus 3 and picked up by another track is in the export (" + juce::String (p2, 3) + ")");

        for (auto t : s.getTracks())
            t->setMute (false);

        s.deleteTrack (*src);
        s.deleteTrack (*dst);
        s.setLockImportsToTempo (true);
    }

    // Audio editing: split, crossfade, join (on a track that outputs to a bus)
    {
        const bool lockWas = s.isLockImportsToTempo();
        s.setLockImportsToTempo (false);
        auto t = s.addTrack (TrackKind::monoAudio, "Edit Test");
        s.setOutputChoice (*t, Session::busChoiceID (4));
        s.importAudioFile (writeTestWav (dir.getChildFile ("edit tone.wav"), 1, 4.0, 150.0), t);
        auto clips = t->getClips();
        auto c = clips.isEmpty() ? nullptr : dynamic_cast<te::WaveAudioClip*> (clips[0]);
        check (c != nullptr && c->getAutoCrossfade(), "new audio regions crossfade when they overlap");

        if (c != nullptr)
        {
            const auto start = c->getPosition().getStart();
            const auto end = c->getPosition().getEnd();
            edit->getUndoManager().beginNewTransaction ("Split");
            t->splitClip (*c, start + 2s);
            auto sorted = [&t]
            {
                juce::Array<te::WaveAudioClip*> r;
                for (auto cl : t->getClips()) if (auto w = dynamic_cast<te::WaveAudioClip*> (cl)) r.add (w);
                std::sort (r.begin(), r.end(), [] (auto x, auto y) { return x->getPosition().getStart() < y->getPosition().getStart(); });
                return r;
            };
            auto parts = sorted();
            check (parts.size() == 2, "scissors: region split in two");

            if (parts.size() == 2)
            {
                s.selection.selectOnly (parts[0]);
                const int n = s.crossfadeSelected (te::TimeDuration::fromSeconds (0.05));
                const auto overlap = parts[0]->getPosition().getEnd() - parts[1]->getPosition().getStart();
                check (n == 1 && std::abs (overlap.inSeconds() - 0.05) < 0.002,
                       "crossfade: the two regions now overlap by 50 ms (" + juce::String (overlap.inSeconds() * 1000.0, 1) + " ms)");
                check (std::abs (parts[0]->getFadeOut().inSeconds() - 0.05) < 0.002 && std::abs (parts[1]->getFadeIn().inSeconds() - 0.05) < 0.002,
                       "crossfade: fade out and fade in match the overlap");
                check (std::abs (parts[1]->getPosition().getEnd().inSeconds() - end.inSeconds()) < 1e-6,
                       "crossfade: the region's other end didn't move");

                s.selection.selectOnly (parts[0]);
                s.selection.addToSelection (parts[1]);
                juce::String err;
                auto joined = s.joinSelected (err);
                check (joined != nullptr && t->getClips().size() == 1, "join: two regions become one " + err);

                if (joined != nullptr)
                {
                    auto f = joined->getOriginalFile();
                    check (f.existsAsFile() && f.getParentDirectory() == s.getSongFolder().getChildFile ("Audio"),
                           "join: new file in the song's Audio folder (" + f.getFileName() + ")");
                    check (std::abs ((joined->getPosition().getLength() - (end - start)).inSeconds()) < 0.001, "join: same length as before");

                    juce::AudioFormatManager fm;
                    fm.registerBasicFormats();

                    if (auto r = std::unique_ptr<juce::AudioFormatReader> (fm.createReaderFor (f)))
                    {
                        juce::Range<float> lv[1];
                        r->readMaxLevels (0, r->lengthInSamples, lv, 1);
                        const float pk = juce::jmax (std::abs (lv[0].getStart()), std::abs (lv[0].getEnd()));
                        check (r->numChannels == 1 && pk > 0.3f && pk < 0.7f,
                               "join: the joined file has the audio, mono, unprocessed (peak " + juce::String (pk, 2) + ")");
                    }
                    else
                    {
                        check (false, "join: joined file readable");
                    }
                }

                check (s.getOutputChoice (*t) == Session::busChoiceID (4), "join: track still goes to its bus afterwards");
                edit->getUndoManager().undo();
                check (t->getClips().size() == 2, "join: undo gives back the two regions");
            }
        }

        s.deleteTrack (*t);
        s.setLockImportsToTempo (lockWas);
    }

    // Track editor (DP-style): whole track, every part, tempo lane on top
    {
        SequenceEditor ed (s);
        ed.setSize (1400, 700);
        auto midi = s.addTrack (TrackKind::midi);
        auto& ts = edit->tempoSequence;
        auto bar = [&ts] (int b) { return ts.toTime (te::tempo::BarsAndBeats { b, {} }); };
        auto p1 = s.createEmptyMidiClip (*midi, { bar (0), bar (1) });
        auto p2 = s.createEmptyMidiClip (*midi, { bar (2), bar (3) });
        check (p1 != nullptr && p2 != nullptr, "editor: MIDI track with two parts");

        if (p1 != nullptr && p2 != nullptr)
        {
            p1->getSequence().addNote (60, te::BeatPosition::fromBeats (0.13), te::BeatDuration::fromBeats (0.5), 100, 0, nullptr);
            p2->getSequence().addNote (64, te::BeatPosition::fromBeats (1.11), te::BeatDuration::fromBeats (0.5), 100, 0, nullptr);

            ed.showTrack (midi);
            check (ed.getTrack() == midi && ed.getContentKind() == "piano roll", "editor: MIDI track opens as one piano roll");

            ed.quantizeWholeTrack (0.25);
            auto b1 = p1->getSequence().getNote (0)->getStartBeat().inBeats();
            auto b2 = p2->getSequence().getNote (0)->getStartBeat().inBeats();
            check (std::abs (b1 - 0.25) < 1e-6 && std::abs (b2 - 1.0) < 1e-6,
                   "editor: quantize hits notes in every part (" + juce::String (b1, 3) + ", " + juce::String (b2, 3) + ")");

            edit->getUndoManager().undo();
            check (std::abs (p1->getSequence().getNote (0)->getStartBeat().inBeats() - 0.13) < 1e-6
                    && std::abs (p2->getSequence().getNote (0)->getStartBeat().inBeats() - 1.11) < 1e-6,
                   "editor: one undo puts both parts back");
        }

        auto audio = s.getTracks()[0];
        s.selection.selectOnly (audio);
        s.sendSynchronousChangeMessage();
        check (ed.getTrack() == audio && ed.getContentKind() == "audio", "editor: follows the selected track (audio view)");

        edit->getUndoManager().beginNewTransaction();
        ts.insertTempo (te::BeatPosition::fromBeats (16.0), 110.0, 0.0f);
        check (ts.getNumTempos() == 2 && std::abs (ts.getBpmAt (bar (5)) - 110.0) < 0.01, "editor: tempo change added mid-song");
        ts.removeTempo (1, false);
        check (ts.getNumTempos() == 1, "editor: tempo change removed");

        // One snap setting, shown in both the Tracks window and the editor
        {
            SnapBox a (s), b (s);
            const double before = s.getSnapBeats();
            a.setSelectedId (5, juce::sendNotificationSync);   // 1/16
            b.sync();
            check (std::abs (s.getSnapBeats() - 0.25) < 1e-9 && b.getSelectedId() == 5, "snap to grid: one setting shared by every Snap box");
            a.setSelectedId (1, juce::sendNotificationSync);
            check (s.getSnapBeats() <= 0.0 && s.snapTime (te::TimePosition::fromSeconds (1.2345)) == te::TimePosition::fromSeconds (1.2345),
                   "snap to grid: Off lets things go anywhere");
            s.setSnapBeats (before);
        }

        s.deleteTrack (*midi);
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
        auto t2 = s.getTracks();
        check (t2.size() == 5, "5 tracks after reopening");

        if (t2.size() == 5)
        {
            check (Session::getKind (*t2[3]) == TrackKind::midi && Session::getKind (*t2[4]) == TrackKind::auxInput,
                   "track kinds kept after reopening");
            check (t2[2]->getName() == "Funk Keys", "track name kept");
            check (s.getOutputChoice (*t2[4]) == Session::busChoiceID (0), "aux -> Bus 1 routing kept after reopening");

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

    // Every menu must build with no song open (the Mac menu bar does this at start-up) and with one.
    s.closeSong();
    for (int i = 0; i < main.getMenuBarNames().size(); ++i)
        main.getMenuForIndex (i, {});
    std::cout << "menus build with no song open: OK" << std::endl;

    // Fresh demo song
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("rt-screens");
    dir.deleteRecursively();
    dir.createDirectory();
    s.newSong ("Demo Groove", dir);

    auto edit = s.getEdit();
    auto tracks = s.getTracks();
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

    for (int i = 0; i < main.getMenuBarNames().size(); ++i)
        main.getMenuForIndex (i, {});
    std::cout << "menus build with a song open: OK" << std::endl;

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

    // Plug-in windows: a built-in effect (knobs) and, if available, a third-party one (e.g. Apple AU).
    auto snapWindow = [&outBase] (te::Plugin& p, const juce::String& suffix)
    {
        p.showWindowExplicitly();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (1200);

        if (auto w = p.windowState->pluginWindow.get())
        {
            auto img = w->createComponentSnapshot (w->getLocalBounds(), true, 1.0f);
            auto f = outBase.getSiblingFile (outBase.getFileNameWithoutExtension() + suffix);
            f.deleteFile();
            juce::FileOutputStream os (f);
            juce::PNGImageFormat().writeImageToStream (img, os);
            std::cout << "plug-in window opened: " << p.getName() << std::endl;
        }
        else
        {
            std::cout << "plug-in window did NOT open: " << p.getName() << std::endl;
        }

        p.hideWindowForShutdown();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    };

    if (auto eqPlugin = Session::getInserts (*tracks[0]).getFirst())
        snapWindow (*eqPlugin, "_builtin_eq.png");

    for (auto& d : s.engine.getPluginManager().knownPluginList.getTypes())
    {
        if (d.pluginFormatName == "LADSPA" || d.isInstrument)
            continue;

        std::cout << "opening third-party plug-in window: " << d.name << std::endl;

        if (auto p = s.createPlugin (d))
        {
            s.insertPlugin (*tracks[1], p, 1);
            snapWindow (*p, "_thirdparty_plugin.png");
        }

        break;
    }

    // Detached transport: main window without it, plus the floating bar itself
    main.setTransportDetached (true);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (600);
    main.setView (0);
    shoot (outBase.getSiblingFile (outBase.getFileNameWithoutExtension() + "_detached_main.png"));

    for (int i = 0; i < juce::TopLevelWindow::getNumTopLevelWindows(); ++i)
        if (auto w = juce::TopLevelWindow::getTopLevelWindow (i); w != nullptr && w->getName() == "RT Studio Transport")
            if (auto dw = dynamic_cast<juce::DocumentWindow*> (w))
                if (auto c = dw->getContentComponent())
                {
                    auto img = c->createComponentSnapshot (c->getLocalBounds(), true, 1.0f);
                    auto f = outBase.getSiblingFile (outBase.getFileNameWithoutExtension() + "_transport_window.png");
                    f.deleteFile();
                    {
                        juce::FileOutputStream os (f);
                        juce::PNGImageFormat().writeImageToStream (img, os);
                    }

                    // Drag it bigger: the controls should scale up with the window.
                    dw->setContentComponentSize (1500, 130);
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
                    auto big = c->createComponentSnapshot (c->getLocalBounds(), true, 1.0f);
                    auto fb = outBase.getSiblingFile (outBase.getFileNameWithoutExtension() + "_transport_big.png");
                    fb.deleteFile();
                    juce::FileOutputStream osb (fb);
                    juce::PNGImageFormat().writeImageToStream (big, osb);
                    std::cout << "transport window resized to " << c->getWidth() << "x" << c->getHeight() << std::endl;
                }

    main.setTransportDetached (false);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    std::cout << "detach/dock: transport back in main window = " << (main.isTransportDetached() ? "no" : "yes") << std::endl;

    // Stress: structural changes while every view is alive.
    auto pump = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (400); };
    main.setView (0);
    edit->getTransport().play (false);
    pump();
    s.deleteTrack (*s.getTracks()[3]);
    pump();
    edit->getUndoManager().undo();
    pump();
    std::cout << "stress: tracks after delete+undo = " << s.getTracks().size() << std::endl;

    for (auto t : s.getTracks())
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
    std::cout << "stress: reopened " << s.getSongName() << " with " << s.getTracks().size() << " tracks" << std::endl;
}
