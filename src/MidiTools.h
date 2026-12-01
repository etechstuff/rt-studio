#pragma once

#include "Common.h"

/** MIDI timing and note tools. Every function is one undoable step and works on
    the selected notes if any are given, otherwise on every note in the part. */
namespace MidiTools
{
    struct GridChoice
    {
        juce::String name;
        double beats;
    };

    /** Musical grid names (1/4, 1/8, 1/16, triplets...) in quarter-note beats. */
    const juce::Array<GridChoice>& getGridChoices();

    /** Moves notes toward the grid. strength 0..1; swing 50 (straight) .. 75 (heavy). */
    void quantise (te::MidiClip&, double gridBeats, float strength, float swingPercent,
                   bool quantiseLengths, const juce::Array<te::MidiNote*>& notes = {});

    /** Only applies swing to notes already sitting on (or near) the grid's off-beats. */
    void swing (te::MidiClip&, double gridBeats, float swingPercent, const juce::Array<te::MidiNote*>& notes = {});

    /** Random timing and velocity drift for a more played feel. */
    void humanise (te::MidiClip&, double timingBeats, int velocityRange, const juce::Array<te::MidiNote*>& notes = {});

    void transpose (te::MidiClip&, int semitones, const juce::Array<te::MidiNote*>& notes = {});

    /** Scales velocities by percent, then adds an offset. */
    void changeVelocity (te::MidiClip&, float scalePercent, int offset, const juce::Array<te::MidiNote*>& notes = {});
    void setFixedVelocity (te::MidiClip&, int velocity, const juce::Array<te::MidiNote*>& notes = {});

    /** Makes each note run up to the next one (legato). */
    void legato (te::MidiClip&, const juce::Array<te::MidiNote*>& notes = {});

    /** While true, the tools don't start their own undo step (so a tool run across
        several parts undoes in one go). */
    inline bool& batching()   { static bool b = false; return b; }

    struct ScopedBatch
    {
        ScopedBatch (juce::UndoManager& um, const juce::String& name)   { um.beginNewTransaction (name); batching() = true; }
        ~ScopedBatch()                                                   { batching() = false; }
    };

    /** Edit-timeline beat of a note's start (the grid is measured from bar 1). */
    double getEditBeat (te::MidiClip&, const te::MidiNote&);
}
