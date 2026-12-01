#pragma once
#include "Session.h"

/** Snap-to-grid chooser. Every SnapBox shows the same song setting (Tracks window and editor). */
class SnapBox : public juce::ComboBox,
                private juce::Timer
{
public:
    explicit SnapBox (Session& s) : session (s)
    {
        addItem ("Snap Off", 1);
        addItem ("Snap Bar", 2);
        addItem ("Snap 1/4", 3);
        addItem ("Snap 1/8", 4);
        addItem ("Snap 1/16", 5);
        addItem ("Snap 1/8 T", 6);
        setTooltip ("Snap to grid: regions, edits, the playhead and the loop land on this grid. "
                    "Hold Option (Alt) while dragging to ignore it for one move.");
        onChange = [this]
        {
            static const double values[] = { 0.0, 100.0, 1.0, 0.5, 0.25, 1.0 / 3.0 };

            if (session.getEdit() != nullptr)
                session.setSnapBeats (values[juce::jlimit (0, 5, getSelectedId() - 1)]);
        };
        sync();
        startTimerHz (4);
    }

    void sync()
    {
        if (session.getEdit() == nullptr || isPopupActive())
            return;

        const double snap = session.getSnapBeats();
        setSelectedId (snap <= 0.0 ? 1 : snap >= 99.0 ? 2 : snap >= 1.0 ? 3
                       : snap >= 0.5 ? 4 : snap >= 0.3 ? 6 : 5, juce::dontSendNotification);
    }

private:
    Session& session;
    void timerCallback() override   { sync(); }
};
