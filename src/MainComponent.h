#pragma once

#include "Session.h"
#include "TransportBar.h"
#include "ArrangeView.h"
#include "MixerView.h"

//==============================================================================
class SequenceEditor;

/** The docked edit window (DP's Sequence Editor idea): the selected track with a tempo lane. */
class EditorPanel : public juce::Component
{
public:
    explicit EditorPanel (Session&);
    ~EditorPanel() override;

    void showClip (te::Clip*);
    void showTrack (te::AudioTrack*);
    bool hasTrack() const;
    void resized() override;

    std::function<void()> onClose;

private:
    std::unique_ptr<SequenceEditor> editor;
};

//==============================================================================
class MainComponent : public juce::Component,
                      public juce::MenuBarModel,
                      public juce::DragAndDropContainer,
                      private juce::ChangeListener,
                      private juce::Timer
{
public:
    MainComponent (te::Engine&);
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex (int, const juce::String&) override;
    void menuItemSelected (int, int) override;

    Session& getSession()               { return session; }

    void setView (int);                 // 0 arrange, 1 mixer
    void toggleEditor();
    void openEditorFor (te::Clip*);
    void showPluginManager();
    void showAudioSettings();
    void newSongDialog();
    void openSongDialog();
    void saveAsDialog();
    void exportDialog();
    void startupOpenLastSong();
    void setTextScale (float);
    void setTransportDetached (bool);
    bool isTransportDetached() const    { return transportWindow != nullptr; }

    /** Asks about unsaved changes, then calls back with true if it's OK to quit. */
    void checkBeforeClosing (std::function<void (bool)>);

    void showStatus (const juce::String&);
    void joinSelected();

private:
    te::Engine& engine;
    Session session;
    TransportBar transport;
    ArrangeView arrange;
    MixerView mixer;
    EditorPanel editorPanel;
    juce::StretchableLayoutManager layout;
    std::unique_ptr<juce::StretchableLayoutResizerBar> resizer;
    juce::Label statusLabel;
    std::unique_ptr<juce::MenuBarComponent> menuBar;
    std::unique_ptr<juce::DocumentWindow> transportWindow;
    std::unique_ptr<class StartupPluginScanner> pluginScanner;
    juce::TooltipWindow tooltips { this, 600 };

    int currentView = 0;
    bool editorVisible = false;
    juce::Time statusTime;
    std::map<int, std::function<void()>> menuActions;
    int nextMenuId = 1;

    juce::PropertiesFile& props();
    void addRecent (const juce::File&);
    juce::StringArray getRecent();
    void openSong (const juce::File&);
    void layoutMain();
    int getTransportHeight() const      { return transportWindow != nullptr ? 0 : 78; }
    void stopKeyboardStealing (juce::Component&);
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    void addMenuItem (juce::PopupMenu&, const juce::String& text, std::function<void()> action,
                      bool enabled = true, bool ticked = false, const juce::String& shortcut = {});
};
