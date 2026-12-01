#pragma once

#include "Session.h"

/** Input or output selector for a track. The list is rebuilt every time it opens,
    so new interfaces, MIDI keyboards and buses always show up. */
class RouteBox : public juce::ComboBox
{
public:
    enum class Kind { input, output };

    RouteBox (Session& s, te::AudioTrack::Ptr t, Kind k)
        : session (s), track (std::move (t)), kind (k)
    {
        setTooltip (kind == Kind::input ? "Input: an interface input, or a bus (Bus 1-10)"
                                        : "Output: Main Out, a bus (Bus 1-10), or an interface output");
        onChange = [this] { choose(); };
        refresh();
    }

    void showPopup() override
    {
        rebuild();
        juce::ComboBox::showPopup();
    }

    /** Updates the shown name without opening the list. */
    void refresh()
    {
        if (track == nullptr || session.getEdit() == nullptr)
            return;

        auto current = currentID();

        if (current != shownID || getNumItems() == 0)
            rebuild();
    }

private:
    Session& session;
    te::AudioTrack::Ptr track;
    Kind kind;
    juce::Array<Session::RouteChoice> choices;
    juce::String shownID;

    juce::String currentID() const
    {
        return kind == Kind::input ? session.getInputChoice (*track) : session.getOutputChoice (*track);
    }

    void rebuild()
    {
        choices = kind == Kind::input ? session.getInputChoices (Session::getKind (*track))
                                      : session.getOutputChoices (*track);
        clear (juce::dontSendNotification);

        auto current = currentID();
        int selected = 0;
        bool addedBusHeader = false, addedHardwareHeader = false;

        for (int i = 0; i < choices.size(); ++i)
        {
            auto& c = choices.getReference (i);

            if (c.id.startsWith ("bus:") && ! addedBusHeader)
            {
                addSeparator();
                addSectionHeading ("Buses");
                addedBusHeader = true;
            }
            else if (c.id.startsWith ("out:") && ! addedHardwareHeader)
            {
                addSeparator();
                addSectionHeading ("Interface outputs");
                addedHardwareHeader = true;
            }

            addItem (c.name, i + 1);

            if (c.id == current)
                selected = i + 1;
        }

        if (selected == 0 && current.isNotEmpty() && current != "none")
        {
            // e.g. an interface that's unplugged right now
            addItem ("(not available)", 1000);
            selected = 1000;
        }

        setSelectedId (selected, juce::dontSendNotification);
        shownID = current;
    }

    void choose()
    {
        const int idx = getSelectedId() - 1;

        if (! juce::isPositiveAndBelow (idx, choices.size()))
            return;

        auto id = choices[idx].id;
        const bool ok = kind == Kind::input ? session.setInputChoice (*track, id)
                                            : session.setOutputChoice (*track, id);

        if (! ok)
            rebuild();   // refused (e.g. feedback guard): show what's really set
        else
            shownID = id;
    }
};
