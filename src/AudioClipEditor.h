#pragma once

#include "Session.h"

/** Edit window for an audio part: big waveform, gain, fades, reverse and normalize. */
class AudioClipEditor : public juce::Component,
                        private juce::Timer
{
public:
    AudioClipEditor (Session&, te::WaveAudioClip::Ptr);
    ~AudioClipEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    te::WaveAudioClip& getClip()    { return *clip; }

private:
    Session& session;
    te::WaveAudioClip::Ptr clip;
    std::unique_ptr<te::SmartThumbnail> thumbnail;

    juce::Label titleLabel, gainLabel, fadeInLabel, fadeOutLabel, infoLabel;
    juce::Slider gainSlider, fadeInSlider, fadeOutSlider;
    juce::ToggleButton reverseButton { "Reverse" }, lockButton { "Lock to Tempo" };
    juce::Label bpmLabel, bpmValue;
    juce::TextButton normalizeButton { "Normalize" }, resetButton { "Reset" };

    static constexpr int toolbarHeight = 96;
    double drawRatio() const;

    void updateFromClip();
    void normalize();
    void timerCallback() override;
};
