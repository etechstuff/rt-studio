#include "MainComponent.h"
#include "PluginWindow.h"
#include "MidiTools.h"
#include "SelfTest.h"

//==============================================================================
class RTStudioApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override       { return "RT Studio"; }
    const juce::String getApplicationVersion() override    { return ProjectInfo::versionString; }
    bool moreThanOneInstanceAllowed() override             { return false; }

    void initialise (const juce::String& commandLine) override
    {
        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);

        engine = std::make_unique<te::Engine> ("RT Studio", std::make_unique<RTUIBehaviour>(),
                                               std::make_unique<RTEngineBehaviour>());

        auto args = juce::StringArray::fromTokens (commandLine, true);

        if (args.contains ("--selftest"))
        {
            auto result = runSelfTest (*engine, juce::File (args[args.indexOf ("--selftest") + 1].unquoted()));
            setApplicationReturnValue (result ? 0 : 1);
            quit();
            return;
        }

        mainWindow = std::make_unique<MainWindow> (*engine);

        if (args.contains ("--screenshot"))
        {
            auto out = juce::File (args[args.indexOf ("--screenshot") + 1].unquoted());
            juce::Timer::callAfterDelay (2500, [this, out]
            {
                // Run outside the timer callback so the nested message loop can't re-enter it.
                juce::MessageManager::callAsync ([this, out]
                {
                    takeScreenshots (*mainWindow->main, out);
                    quit();
                });
            });
        }
    }

    void shutdown() override
    {
        mainWindow = nullptr;
        engine = nullptr;
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

    void systemRequestedQuit() override
    {
        if (mainWindow == nullptr)
        {
            quit();
            return;
        }

        mainWindow->main->checkBeforeClosing ([] (bool ok)
        {
            if (ok)
                juce::JUCEApplication::getInstance()->quit();
        });
    }

    void anotherInstanceStarted (const juce::String&) override {}

private:
    RTLookAndFeel lookAndFeel;
    std::unique_ptr<te::Engine> engine;

    struct MainWindow : public juce::DocumentWindow
    {
        MainWindow (te::Engine& e)
            : DocumentWindow ("RT Studio", Theme::background, DocumentWindow::allButtons)
        {
            main = new MainComponent (e);
            setUsingNativeTitleBar (true);
            setContentOwned (main, true);
            setResizable (true, false);
            setResizeLimits (1000, 640, 10000, 10000);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
            main->startupOpenLastSong();
        }

        void closeButtonPressed() override
        {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }

        MainComponent* main = nullptr;
    };

    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION (RTStudioApplication)
