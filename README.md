RT Studio
=========

A personal audio + MIDI workstation for Rufus Troutman, built on JUCE and
Tracktion Engine. Version 0.2.

WHAT IT DOES
------------
Tracks
  - Mono audio, stereo audio, instrument, MIDI (to outside gear) and aux input tracks.
  - Each track: Record-arm (R), Input monitor (I), Mute (M), Solo (S), input chooser, level meter.
  - Instrument tracks show their instrument; click to open it, right-click to change it.
  - MIDI from your keyboard goes to the selected instrument/MIDI track ("MIDI THRU").

Recording
  - 24-bit WAV by default (32-bit float in Options > Recording Format).
  - Recordings go into the song's own folder:  Documents/RT Studio/Songs/<Song>/Audio
  - Count-in (off, 1 bar, 2 bars), click, loop recording.
  - OVERDUB / REPLACE button: Overdub layers new audio and merges new MIDI into the part;
    Replace clears what was in that range.
  - Input Quantize for MIDI while recording (MIDI menu).

Editing
  - Snap to grid: the Snap box (in the Tracks window and the Edit window - it's one setting)
    picks Off, Bar, 1/4, 1/8, 1/16 or 1/8 T. Moves, trims, splits, the playhead and the loop
    land on it; in the piano roll notes land on its Grid. Hold Option/Alt to ignore it.
  - Drag parts to move them (snap to the grid; hold Option/Alt to move freely).
  - Drag the edges of a part to trim it. Drag a part onto another track of the same type.
  - Split at playhead (Cmd+T), Duplicate (Cmd+D), Delete, Undo/Redo (Cmd+Z / Shift+Cmd+Z).
  - Drag WAV/AIFF/MP3/MIDI files from the Finder straight onto a track.

Tracks window (F1)
  - White lanes like DP's Tracks window, with each part in its track's colour.

Edit window (F3, or double-click a part) - edits the whole track, like DP's Sequence Editor
  - Shows the selected track across the whole song ("Follow selection" keeps it in step with
    the Tracks window and mixer, or pick a track from the list).
  - Tempo lane on top: drag a tempo point up/down to change it (Shift = fine), sideways to
    move it; double-click to add a tempo change; right-click one to remove it.
  - MIDI and instrument tracks: one piano roll over every part on the track. Double-click
    empty space to add a note (outside a part it makes a new one-bar part), double-click a
    note to remove it, drag to move, drag the right end to resize, drag across empty space to
    select several, drag in the VEL lane to set velocities. Quantize (Strength and Swing),
    Swing, Humanize, Legato, Transpose and Velocity +/- work on the selected notes, or on the
    whole track when nothing is selected - one Undo puts it all back. Live Quantize quantizes
    as it plays without changing the notes.
  - Audio tracks: every region on the track. Drag to move, drag either end in to trim it or
    back out to bring audio back, drag the small squares to fade in/out, Scissors (or
    Cmd-click) to split on the grid. Gain, Fade In, Fade Out, Reverse, Lock to Tempo and
    Normalize for the selected region. Shift-click to pick several regions.
  - Crossfade (Cmd+F): blends a region into the one it touches. Regions that overlap always
    crossfade across the overlap. Pick the length next to the button (10-250 ms).
  - Join (Cmd+J): Shift-click two or more regions on a track and Join makes them one region,
    written as a new file in the song's Audio folder (gain, fades and crossfades included,
    plug-ins not). Undo brings the pieces back.
  - Both are also on the Edit menu and the right-click menu in the Tracks window.

Mixer (F2)
  - Four insert slots per track (AU and VST3 plug-ins; the R. Troutman Collection is listed
    first), pan, fader with dB scale, meter (one bar for mono, two for stereo), master strip.
  - IN and OUT choosers at the bottom of every strip.
  - Built-in plug-ins open a window of knobs.

Routing (DP-style, with 10 buses)
  - Example: mic on Input 1 -> Aux track (input "In 1", output "Bus 1") -> recording track
    (input "Bus 1", output "Main Out"). Arm the recording track and it records the bus.
  - A new Aux track is given the next free bus as its output.
  - Each track monitors on its own, so an Aux and an audio track on the same input don't
    feed back into each other. A track can't take its input from the bus it outputs to.

Lock to Tempo
  - Audio dropped or imported into a song is listened to for its tempo and stretched to fit
    the song (Options > Lock Imported Audio to Tempo; on by default). Audio played at the
    song's tempo, including half- or double-time guesses, is left unstretched.
  - Locked parts show a LOCK tag and stay on the beat if you change the song tempo.
  - Right-click a part: Lock to Song Tempo, Lock at Tempo..., Unlock, or fix the original
    tempo (half / double). The audio edit window has the same controls.

Transport
  - Click "Detach" on the transport (or View > Detach Transport) to pull it out into its own
    window you can put anywhere. Drag its edges or corner to size it: taller makes every
    control bigger, wider gives it more room. Click "Dock" or close it to put it back.
    It remembers where it was and how big.

Plug-ins
  - Scanned once, then remembered. Each time the app starts it quietly checks for plug-ins
    that are new or updated and scans only those. A plug-in that crashes during a scan is
    skipped next time instead of crashing again.

Other
  - Export Mix (Cmd+E): 24-bit WAV of the song, or of the loop range if loop is on.
  - Options > Plug-in Manager: see your plug-ins or force a full rescan.
  - View > Text Size: Normal, Large, Extra Large.

KEYS
----
  Space        Play / stop
  R            Record
  Enter        Return to start
  L            Loop on/off (drag across the top of the ruler to set the loop)
  C            Click on/off
  O            Overdub / Replace
  F1 F2 F3     Tracks, Mixer, Edit window
  Cmd +/-      Zoom
  In the piano roll: Up/Down transpose (Shift = octave), Left/Right nudge, Cmd+A select all,
  Delete removes. Option-drag ignores the grid. Cmd+scroll zooms, Option+scroll row height.

FIRST RUN ON A MAC
------------------
The app isn't signed with an Apple Developer ID yet, so the first time:
right-click "RT Studio.app" > Open > Open.  Allow microphone access when asked
(that's how macOS lets an app record from your interface).

LICENCE
-------
Built on Tracktion Engine and JUCE under the GPLv3, for personal use.
