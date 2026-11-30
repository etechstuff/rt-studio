#pragma once

#include "Common.h"

/** Keeps the plug-in list up to date without rescanning everything.

    The scanned list is saved, so plug-ins are only scanned once. At start-up this
    walks the AU/VST3 folders and only opens plug-ins that are new or have changed
    since the last scan. The very first launch scans everything once.

    It runs a little at a time on the message thread (like JUCE's own scanner), which
    Audio Units need. If a plug-in crashes the app while being scanned, the "dead man's
    pedal" file means it's skipped next time instead of crashing again.
*/
class StartupPluginScanner : private juce::Timer
{
public:
    StartupPluginScanner (te::Engine& e, std::function<void (const juce::String&)> statusFn)
        : engine (e), status (std::move (statusFn)) {}

    static juce::File getDeadMansPedalFile()
    {
        auto dir = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("RT Studio");
        dir.createDirectory();
        return dir.getChildFile ("PluginScanInProgress.txt");
    }

    void start()
    {
        auto& pm = engine.getPluginManager();
        firstScan = pm.knownPluginList.getNumTypes() == 0;
        startCount = pm.knownPluginList.getNumTypes();

        for (auto* format : pm.pluginFormatManager.getFormats())
        {
            const auto name = format->getName();

            if (name == "AudioUnit" || name == "VST3" || name == "LADSPA")
                formats.add (format);
        }

        formatIndex = -1;
        nextFormat();

        if (firstScan)
            status ("Finding your plug-ins (first time only - this can take a minute)...");

        startTimer (20);
    }

    bool isRunning() const      { return isTimerRunning(); }

    std::function<void()> onFinished;

private:
    te::Engine& engine;
    std::function<void (const juce::String&)> status;
    juce::Array<juce::AudioPluginFormat*> formats;
    std::unique_ptr<juce::PluginDirectoryScanner> scanner;
    int formatIndex = -1, startCount = 0;
    bool firstScan = false;

    bool nextFormat()
    {
        scanner = nullptr;

        while (++formatIndex < formats.size())
        {
            auto* f = formats[formatIndex];
            auto& list = engine.getPluginManager().knownPluginList;
            scanner = std::make_unique<juce::PluginDirectoryScanner> (list, *f, f->getDefaultLocationsToSearch(),
                                                                      true, getDeadMansPedalFile(), false);
            return true;
        }

        return false;
    }

    void timerCallback() override
    {
        if (scanner == nullptr)
        {
            finish();
            return;
        }

        // Breeze through the ones that are already known; stop after ~15 ms so the app stays responsive.
        const auto startTime = juce::Time::getMillisecondCounterHiRes();

        while (juce::Time::getMillisecondCounterHiRes() - startTime < 15.0)
        {
            auto next = scanner->getNextPluginFileThatWillBeScanned();
            auto& list = engine.getPluginManager().knownPluginList;
            const bool isNew = next.isNotEmpty() && ! list.isListingUpToDate (next, *formats[formatIndex]);

            if (isNew && ! firstScan)
                status ("New plug-in found, checking: " + juce::File::createFileWithoutCheckingPath (next).getFileNameWithoutExtension());
            else if (isNew)
                status ("Finding your plug-ins: " + juce::File::createFileWithoutCheckingPath (next).getFileNameWithoutExtension());

            juce::String name;

            if (! scanner->scanNextFile (true, name))
            {
                if (! nextFormat())
                {
                    finish();
                    return;
                }
            }

            if (isNew)
                break;   // scanning a plug-in takes real time; let the UI breathe before the next one
        }
    }

    void finish()
    {
        stopTimer();
        scanner = nullptr;

        const int added = engine.getPluginManager().knownPluginList.getNumTypes() - startCount;

        if (firstScan)
            status ("Found " + juce::String (engine.getPluginManager().knownPluginList.getNumTypes()) + " plug-ins. They're saved, so this won't happen again.");
        else if (added > 0)
            status ("Added " + juce::String (added) + " new plug-in" + (added == 1 ? "" : "s") + ".");

        if (onFinished)
            onFinished();
    }
};
