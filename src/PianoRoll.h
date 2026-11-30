#pragma once

#include "Session.h"

/** Piano-roll editor for one MIDI part: draw, move, resize and delete notes,
    a velocity lane, and the timing tools (quantize, swing, humanize...). */
class PianoRollEditor : public juce::Component,
                        private juce::ValueTree::Listener,
                        private juce::AsyncUpdater,
                        private juce::Timer
{
public:
    PianoRollEditor (Session&, te::MidiClip::Ptr);
    ~PianoRollEditor() override;

    te::MidiClip& getClip()     { return *clip; }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

    void selectAll();
    void deleteSelected();

private:
    Session& session;
    te::MidiClip::Ptr clip;

    // view
    double pixelsPerBeat = 80.0, scrollBeat = 0.0;
    float rowHeight = 16.0f;
    int topNote = 84;
    static constexpr int keyboardWidth = 64, velocityHeight = 90, toolbarHeight = 88;

    // toolbar
    juce::Label titleLabel;
    juce::ComboBox gridBox, liveQuantBox;
    juce::Slider strengthSlider, swingSlider;
    juce::TextButton quantizeButton { "Quantize" }, swingButton { "Swing" }, humanizeButton { "Humanize" },
                     legatoButton { "Legato" }, transDownOct { "-12" }, transDown { "-1" }, transUp { "+1" },
                     transUpOct { "+12" }, velDown { "Vel -" }, velUp { "Vel +" }, zoomIn { "+" }, zoomOut { "-" };
    juce::Label strengthLabel, swingLabel, liveLabel, transLabel;

    // interaction
    enum class DragMode { none, move, resize, rubberBand, velocity, keyboard };
    DragMode dragMode = DragMode::none;
    juce::Array<juce::ValueTree> selectedStates;
    struct NoteStart { juce::ValueTree state; double start, length; int pitch; };
    juce::Array<NoteStart> dragStartNotes;
    juce::Point<int> dragStart;
    juce::Rectangle<int> rubberBand;
    int lastPreviewNote = -1;
    bool hasFitted = false;

    juce::Rectangle<int> getGridArea() const;
    juce::Rectangle<int> getVelocityArea() const;
    juce::Rectangle<int> getKeyboardArea() const;
    double getGridBeats() const;
    double snapBeat (double contentBeat, bool force = false) const;
    double beatToX (double contentBeat) const;
    double xToBeat (double x) const;
    float noteToY (int note) const;
    int yToNote (float y) const;
    juce::Rectangle<float> getNoteRect (te::MidiNote&) const;
    te::MidiNote* noteAt (juce::Point<int>, bool& onRightEdge) const;
    juce::Array<te::MidiNote*> getSelectedNotes() const;
    bool isSelected (te::MidiNote&) const;
    void setSelected (te::MidiNote&, bool);
    void previewNote (int note, int velocity = 100);
    void scrollToNotes();
    void runTool (std::function<void (const juce::Array<te::MidiNote*>&)>);

    void handleAsyncUpdate() override       { repaint(); }
    void timerCallback() override           { repaint (getGridArea().withX (0).withWidth (getWidth())); }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override             { triggerAsyncUpdate(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override      { triggerAsyncUpdate(); }
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override { triggerAsyncUpdate(); }
};
