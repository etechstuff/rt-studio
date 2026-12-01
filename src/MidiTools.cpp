#include "MidiTools.h"

namespace MidiTools
{

const juce::Array<GridChoice>& getGridChoices()
{
    static const juce::Array<GridChoice> choices = []
    {
        juce::Array<GridChoice> c;
        c.add ({ "1/4",    1.0 });
        c.add ({ "1/8",    0.5 });
        c.add ({ "1/8 T",  1.0 / 3.0 });
        c.add ({ "1/16",   0.25 });
        c.add ({ "1/16 T", 1.0 / 6.0 });
        c.add ({ "1/32",   0.125 });
        return c;
    }();

    return choices;
}

static juce::Array<te::MidiNote*> notesToUse (te::MidiClip& clip, const juce::Array<te::MidiNote*>& selected)
{
    if (! selected.isEmpty())
        return selected;

    juce::Array<te::MidiNote*> all;

    for (auto n : clip.getSequence().getNotes())
        all.add (n);

    return all;
}

double getEditBeat (te::MidiClip& clip, const te::MidiNote& n)
{
    return clip.getContentStartBeat().inBeats() + n.getStartBeat().inBeats();
}

/** Position on the grid for a given edit beat, with swing applied to the off-beats. */
static double gridTarget (double editBeat, double grid, float swingPercent)
{
    const double index = std::round (editBeat / grid);
    double target = index * grid;

    const bool isOffBeat = ((juce::int64) index % 2) != 0;

    if (isOffBeat && swingPercent > 50.0f)
    {
        // In each pair of grid steps the off-beat sits at swing% of the pair.
        const double s = juce::jlimit (50.0, 80.0, (double) swingPercent) / 100.0;
        target += grid * (2.0 * s - 1.0);
    }

    return target;
}

void quantise (te::MidiClip& clip, double grid, float strength, float swingPercent,
               bool quantiseLengths, const juce::Array<te::MidiNote*>& selected)
{
    if (grid <= 0.0)
        return;

    auto um = &clip.edit.getUndoManager();
    if (! batching()) um->beginNewTransaction ("Quantize");

    const double contentStart = clip.getContentStartBeat().inBeats();
    strength = juce::jlimit (0.0f, 1.0f, strength);

    for (auto n : notesToUse (clip, selected))
    {
        const double editBeat = contentStart + n->getStartBeat().inBeats();
        const double target = gridTarget (editBeat, grid, swingPercent);
        const double newEditBeat = editBeat + (target - editBeat) * strength;

        double length = n->getLengthBeats().inBeats();

        if (quantiseLengths)
        {
            const double q = juce::jmax (grid, std::round (length / grid) * grid);
            length = length + (q - length) * strength;
        }

        n->setStartAndLength (te::BeatPosition::fromBeats (juce::jmax (0.0, newEditBeat - contentStart)),
                              te::BeatDuration::fromBeats (juce::jmax (1.0 / 64.0, length)), um);
    }
}

void swing (te::MidiClip& clip, double grid, float swingPercent, const juce::Array<te::MidiNote*>& selected)
{
    if (grid <= 0.0)
        return;

    auto um = &clip.edit.getUndoManager();
    if (! batching()) um->beginNewTransaction ("Swing");

    const double contentStart = clip.getContentStartBeat().inBeats();
    const double s = juce::jlimit (50.0, 80.0, (double) swingPercent) / 100.0;
    const double delay = grid * (2.0 * s - 1.0);

    for (auto n : notesToUse (clip, selected))
    {
        const double editBeat = contentStart + n->getStartBeat().inBeats();
        const double index = std::round (editBeat / grid);
        const bool isOffBeat = ((juce::int64) index % 2) != 0;
        const bool closeToGrid = std::abs (editBeat - index * grid) < grid * 0.25;

        if (isOffBeat && closeToGrid)
            n->setStartAndLength (te::BeatPosition::fromBeats (index * grid + delay - contentStart),
                                  n->getLengthBeats(), um);
    }
}

void humanise (te::MidiClip& clip, double timingBeats, int velocityRange, const juce::Array<te::MidiNote*>& selected)
{
    auto um = &clip.edit.getUndoManager();
    if (! batching()) um->beginNewTransaction ("Humanize");

    juce::Random r;

    for (auto n : notesToUse (clip, selected))
    {
        const double shift = (r.nextDouble() * 2.0 - 1.0) * timingBeats;
        const double newStart = juce::jmax (0.0, n->getStartBeat().inBeats() + shift);
        n->setStartAndLength (te::BeatPosition::fromBeats (newStart), n->getLengthBeats(), um);

        if (velocityRange > 0)
        {
            const int dv = r.nextInt ({ -velocityRange, velocityRange + 1 });
            n->setVelocity (juce::jlimit (1, 127, n->getVelocity() + dv), um);
        }
    }
}

void transpose (te::MidiClip& clip, int semitones, const juce::Array<te::MidiNote*>& selected)
{
    auto um = &clip.edit.getUndoManager();
    if (! batching()) um->beginNewTransaction ("Transpose");

    for (auto n : notesToUse (clip, selected))
        n->setNoteNumber (juce::jlimit (0, 127, n->getNoteNumber() + semitones), um);
}

void changeVelocity (te::MidiClip& clip, float scalePercent, int offset, const juce::Array<te::MidiNote*>& selected)
{
    auto um = &clip.edit.getUndoManager();
    if (! batching()) um->beginNewTransaction ("Velocity");

    for (auto n : notesToUse (clip, selected))
    {
        auto v = juce::roundToInt (n->getVelocity() * scalePercent / 100.0f) + offset;
        n->setVelocity (juce::jlimit (1, 127, v), um);
    }
}

void setFixedVelocity (te::MidiClip& clip, int velocity, const juce::Array<te::MidiNote*>& selected)
{
    auto um = &clip.edit.getUndoManager();
    if (! batching()) um->beginNewTransaction ("Set Velocity");

    for (auto n : notesToUse (clip, selected))
        n->setVelocity (juce::jlimit (1, 127, velocity), um);
}

void legato (te::MidiClip& clip, const juce::Array<te::MidiNote*>& selected)
{
    auto um = &clip.edit.getUndoManager();
    if (! batching()) um->beginNewTransaction ("Legato");

    auto notes = notesToUse (clip, selected);
    std::sort (notes.begin(), notes.end(), [] (auto a, auto b) { return a->getStartBeat() < b->getStartBeat(); });

    for (int i = 0; i < notes.size(); ++i)
    {
        // Find the next note that starts later (chords share the same next start).
        for (int j = i + 1; j < notes.size(); ++j)
        {
            if (notes[j]->getStartBeat() > notes[i]->getStartBeat())
            {
                auto len = notes[j]->getStartBeat() - notes[i]->getStartBeat();
                notes[i]->setStartAndLength (notes[i]->getStartBeat(), len, um);
                break;
            }
        }
    }
}

} // namespace MidiTools
