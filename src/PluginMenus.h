#pragma once

#include "Session.h"

/** Popup menus for choosing effects and instruments. The R. Troutman Collection is listed first. */
namespace PluginMenus
{
    inline bool isTroutman (const juce::PluginDescription& d)
    {
        return d.manufacturerName.containsIgnoreCase ("troutman") || d.name.containsIgnoreCase ("troutman");
    }

    inline juce::String displayName (const juce::PluginDescription& d)
    {
        return d.name + "  (" + d.pluginFormatName + ")";
    }

    struct BuiltIn { const char* name; juce::String xmlType; bool instrument; };

    inline const std::vector<BuiltIn>& getBuiltIns()
    {
        static const std::vector<BuiltIn> list
        {
            { "Equaliser",    te::EqualiserPlugin::xmlTypeName,  false },
            { "Compressor",   te::CompressorPlugin::xmlTypeName, false },
            { "Reverb",       te::ReverbPlugin::xmlTypeName,     false },
            { "Delay",        te::DelayPlugin::xmlTypeName,      false },
            { "Chorus",       te::ChorusPlugin::xmlTypeName,     false },
            { "Phaser",       te::PhaserPlugin::xmlTypeName,     false },
            { "Low Pass",     te::LowPassPlugin::xmlTypeName,    false },
            { "Pitch Shift",  te::PitchShiftPlugin::xmlTypeName, false },
            { "4OSC Synth",   te::FourOscPlugin::xmlTypeName,    true  },
            { "Sampler",      te::SamplerPlugin::xmlTypeName,    true  },
        };
        return list;
    }

    /** Shows the menu and calls back with the new (not yet inserted) plug-in. */
    inline void show (Session& session, bool instruments, std::function<void (te::Plugin::Ptr)> onChosen,
                      std::function<void()> openPluginManager)
    {
        juce::PopupMenu m;
        auto& list = session.engine.getPluginManager().knownPluginList;
        auto types = list.getTypes();

        std::sort (types.begin(), types.end(), [] (const auto& a, const auto& b)
        {
            if (a.manufacturerName.compareIgnoreCase (b.manufacturerName) != 0)
                return a.manufacturerName.compareIgnoreCase (b.manufacturerName) < 0;
            return a.name.compareIgnoreCase (b.name) < 0;
        });

        auto addItem = [&session, onChosen] (juce::PopupMenu& menu, const juce::PluginDescription& d)
        {
            menu.addItem (displayName (d), [&session, d, onChosen]
            {
                if (auto p = session.createPlugin (d))
                    onChosen (p);
            });
        };

        // R. Troutman Collection first.
        juce::PopupMenu rt;

        for (auto& d : types)
            if (d.isInstrument == instruments && isTroutman (d))
                addItem (rt, d);

        if (rt.getNumItems() > 0)
        {
            m.addSectionHeader ("R. Troutman Collection");

            for (auto& d : types)
                if (d.isInstrument == instruments && isTroutman (d))
                    addItem (m, d);

            m.addSeparator();
        }

        // Everything else, grouped by maker.
        juce::String currentMaker;
        juce::PopupMenu makerMenu;
        int numOthers = 0;

        auto flush = [&]
        {
            if (makerMenu.getNumItems() > 0)
                m.addSubMenu (currentMaker.isEmpty() ? juce::String ("Other") : currentMaker, makerMenu);

            makerMenu = {};
        };

        for (auto& d : types)
        {
            if (d.isInstrument != instruments || isTroutman (d))
                continue;

            if (d.manufacturerName != currentMaker)
            {
                flush();
                currentMaker = d.manufacturerName;
            }

            addItem (makerMenu, d);
            ++numOthers;
        }

        flush();

        if (numOthers > 0 || rt.getNumItems() > 0)
            m.addSeparator();

        juce::PopupMenu builtIns;

        for (auto& b : getBuiltIns())
            if (b.instrument == instruments)
                builtIns.addItem (b.name, [&session, type = b.xmlType, onChosen]
                {
                    if (auto p = session.createBuiltIn (type))
                        onChosen (p);
                });

        m.addSubMenu ("Built-in", builtIns);
        m.addSeparator();

        if (types.isEmpty())
            m.addItem ("Find my plug-ins (scan)...", openPluginManager);
        else
            m.addItem ("Plug-in Manager...", openPluginManager);

        m.showMenuAsync (juce::PopupMenu::Options().withMinimumWidth (220));
    }
}
