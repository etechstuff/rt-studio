RT Studio
=========

A personal audio + MIDI workstation for Rufus Troutman, built on JUCE and
Tracktion Engine. Version 0.1 (first working build).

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
  - Drag parts to move them (snap to the grid; hold Option/Alt to move freely).
  - Drag the edges of a part to trim it. Drag a part onto another track of the same type.
  - Split at playhead (Cmd+T), Duplicate (Cmd+D), Delete, Undo/Redo (Cmd+Z / Shift+Cmd+Z).
  - Drag WAV/AIFF/MP3/MIDI files from the Finder straight onto a track.

Edit window (F3, or double-click a part)
  - MIDI: piano roll. Double-click to add or remove a note, drag to move, drag the right end
    to resize, drag in the VEL lane to set velocities. Quantize with Strength and Swing,
    Swing only, Humanize, Legato, Transpose, Velocity +/-.  Live Quantize quantizes a part
    as it plays without changing the notes.
  - Audio: big waveform with Gain, Fade In, Fade Out, Reverse and Normalize.

Mixer (F2)
  - Six insert slots per track (AU and VST3 plug-ins; the R. Troutman Collection is listed
    first), pan, fader with dB scale, meter with peak hold and clip light, master strip.

Other
  - Export Mix (Cmd+E): 24-bit WAV of the song, or of the loop range if loop is on.
  - Options > Plug-in Manager: scan once to find your plug-ins.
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
  In the piano roll: Q quantize, arrows transpose/nudge, Cmd+A select all, Delete.

FIRST RUN ON A MAC
------------------
The app isn't signed with an Apple Developer ID yet, so the first time:
right-click "RT Studio.app" > Open > Open.  Allow microphone access when asked
(that's how macOS lets an app record from your interface).

LICENCE
-------
Built on Tracktion Engine and JUCE under the GPLv3, for personal use.
