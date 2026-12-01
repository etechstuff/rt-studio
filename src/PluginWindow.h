#pragma once

// Plug-in editor window. Adapted from the Tracktion Engine examples (GPLv3).

#include "Common.h"
#include "GenericPluginEditor.h"

//==============================================================================
struct PluginEditorContent : public te::Plugin::EditorComponent
{
    PluginEditorContent (te::ExternalPlugin& p) : plugin (p)
    {
        JUCE_AUTORELEASEPOOL
        {
            if (auto pi = plugin.getAudioPluginInstance())
            {
                editor.reset (pi->createEditorAndMakeActive());

                if (editor == nullptr)
                    editor = std::make_unique<juce::GenericAudioProcessorEditor> (*pi);

                addAndMakeVisible (*editor);
            }
        }

        resizeToFitEditor (true);
    }

    bool allowWindowResizing() override     { return editor != nullptr && editor->isResizable(); }

    juce::ComponentBoundsConstrainer* getBoundsConstrainer() override
    {
        return editor != nullptr ? editor->getConstrainer() : nullptr;
    }

    void resized() override
    {
        if (editor != nullptr)
            editor->setBounds (getLocalBounds());
    }

    void childBoundsChanged (juce::Component* c) override
    {
        if (c == editor.get())
        {
            plugin.edit.pluginChanged (plugin);
            resizeToFitEditor();
        }
    }

    void resizeToFitEditor (bool force = false)
    {
        if (force || ! allowWindowResizing())
            setSize (juce::jmax (8, editor != nullptr ? editor->getWidth() : 0),
                     juce::jmax (8, editor != nullptr ? editor->getHeight() : 0));
    }

    te::ExternalPlugin& plugin;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
};

//==============================================================================
class PluginWindow : public juce::DocumentWindow
{
public:
    PluginWindow (te::Plugin& p)
        : DocumentWindow (p.getName(), Theme::panel, DocumentWindow::closeButton, shouldAddToDesktop()),
          plugin (p)
    {
        getConstrainer()->setMinimumOnscreenAmounts (0x10000, 50, 30, 50);
        setResizeLimits (100, 50, 4000, 4000);
        setUsingNativeTitleBar (true);

        recreateEditor();
        setBoundsConstrained (getLocalBounds() + plugin.windowState->choosePositionForPluginWindow());

       #if JUCE_LINUX
        setAlwaysOnTop (true);
        addToDesktop();
       #endif

        updateStoredBounds = true;
    }

    ~PluginWindow() override
    {
        updateStoredBounds = false;
        plugin.edit.flushPluginStateIfNeeded (plugin);
        setEditor (nullptr);
    }

    static std::unique_ptr<juce::Component> create (te::Plugin& plugin)
    {
        if (auto ep = dynamic_cast<te::ExternalPlugin*> (&plugin))
            if (ep->getAudioPluginInstance() == nullptr)
                return nullptr;

        auto w = std::make_unique<PluginWindow> (plugin);

        if (w->editor == nullptr)
            return {};

        w->setVisible (true);
        w->toFront (false);
        return w;
    }

    void recreateEditor()
    {
        setEditor (nullptr);
        auto ed = plugin.createEditor();

        // Built-in effects have no screen of their own: give them console knobs.
        if (ed == nullptr && dynamic_cast<te::ExternalPlugin*> (&plugin) == nullptr)
            ed = std::make_unique<GenericPluginEditor> (plugin);

        setEditor (std::move (ed));
    }

    void recreateEditorAsync()
    {
        setEditor (nullptr);

        juce::Timer::callAfterDelay (50, [sp = juce::Component::SafePointer<PluginWindow> (this)]
        {
            if (sp != nullptr)
                sp->recreateEditor();
        });
    }

private:
    static bool shouldAddToDesktop()
    {
       #if JUCE_LINUX
        return false;
       #else
        return true;
       #endif
    }

    void setEditor (std::unique_ptr<te::Plugin::EditorComponent> newEditor)
    {
        JUCE_AUTORELEASEPOOL
        {
            setConstrainer (nullptr);
            editor.reset();

            if (newEditor != nullptr)
            {
                editor = std::move (newEditor);
                setContentNonOwned (editor.get(), true);
            }

            setResizable (editor == nullptr || editor->allowWindowResizing(), false);

            if (editor != nullptr && editor->allowWindowResizing())
                setConstrainer (editor->getBoundsConstrainer());
        }
    }

    void moved() override
    {
        if (updateStoredBounds)
        {
            plugin.windowState->lastWindowBounds = getBounds();
            plugin.edit.pluginChanged (plugin);
        }
    }

    void closeButtonPressed() override              { plugin.windowState->closeWindowExplicitly(); }
    float getDesktopScaleFactor() const override    { return 1.0f; }

    std::unique_ptr<te::Plugin::EditorComponent> editor;
    te::Plugin& plugin;
    bool updateStoredBounds = false;
};

//==============================================================================
class RTUIBehaviour : public te::UIBehaviour
{
public:
    std::unique_ptr<juce::Component> createPluginWindow (te::PluginWindowState& pws) override
    {
        if (auto ws = dynamic_cast<te::Plugin::WindowState*> (&pws))
            return PluginWindow::create (ws->plugin);

        return {};
    }

    void recreatePluginWindowContentAsync (te::Plugin& p) override
    {
        if (auto w = dynamic_cast<PluginWindow*> (p.windowState->pluginWindow.get()))
            return w->recreateEditorAsync();

        UIBehaviour::recreatePluginWindowContentAsync (p);
    }

    /** Renders (export, freeze...) run here: with a progress window in the app,
        or straight through when there's no window (self-test). */
    void runTaskWithProgressBar (te::ThreadPoolJobWithProgress& task) override
    {
        if (juce::TopLevelWindow::getNumTopLevelWindows() > 0)
        {
            struct Runner : public juce::ThreadWithProgressWindow
            {
                Runner (te::ThreadPoolJobWithProgress& t)
                    : ThreadWithProgressWindow (t.getJobName(), true, false), job (t) {}

                void run() override
                {
                    while (! threadShouldExit())
                    {
                        if (job.runJob() != juce::ThreadPoolJob::jobNeedsRunningAgain)
                            break;

                        setProgress (job.getCurrentTaskProgress());
                    }
                }

                te::ThreadPoolJobWithProgress& job;
            };

            Runner r (task);
            r.runThread();
            return;
        }

        // No window: run the job on a worker thread but keep the message loop turning,
        // since stretched/reversed audio is prepared in the background and reports back there.
        std::atomic<bool> done { false };
        std::thread worker ([&task, &done]
        {
            while (task.runJob() == juce::ThreadPoolJob::jobNeedsRunningAgain)
            {}

            done = true;
        });

        while (! done)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (5);

        worker.join();
    }
};
