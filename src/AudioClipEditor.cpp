#include "AudioClipEditor.h"

AudioClipEditor::AudioClipEditor (Session& s, te::WaveAudioClip::Ptr c)
    : session (s), clip (c)
{
    te::AudioFile af (s.engine, clip->getOriginalFile());

    if (af.isValid())
        thumbnail = std::make_unique<te::SmartThumbnail> (clip->edit.engine, af, *this, &clip->edit);

    titleLabel.setFont (Theme::font (Theme::fontLarge, true));
    titleLabel.setText (clip->getName(), juce::dontSendNotification);
    addAndMakeVisible (titleLabel);

    infoLabel.setFont (Theme::font (Theme::fontSmall));
    infoLabel.setColour (juce::Label::textColourId, Theme::textDim);
    addAndMakeVisible (infoLabel);

    auto setup = [this] (juce::Slider& sl, juce::Label& l, const juce::String& name, double lo, double hi, double step, const juce::String& suffix)
    {
        sl.setSliderStyle (juce::Slider::LinearHorizontal);
        sl.setTextBoxStyle (juce::Slider::TextBoxRight, false, 76, 24);
        sl.setRange (lo, hi, step);
        sl.setTextValueSuffix (suffix);
        addAndMakeVisible (sl);

        l.setText (name, juce::dontSendNotification);
        l.setFont (Theme::font (Theme::fontNormal));
        l.setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (l);
    };

    setup (gainSlider, gainLabel, "Gain", -36.0, 24.0, 0.1, " dB");
    setup (fadeInSlider, fadeInLabel, "Fade In", 0.0, 4000.0, 1.0, " ms");
    setup (fadeOutSlider, fadeOutLabel, "Fade Out", 0.0, 4000.0, 1.0, " ms");
    fadeInSlider.setSkewFactorFromMidPoint (300.0);
    fadeOutSlider.setSkewFactorFromMidPoint (300.0);
    gainSlider.setDoubleClickReturnValue (true, 0.0);

    gainSlider.onDragStart = fadeInSlider.onDragStart = fadeOutSlider.onDragStart = [this]
    {
        clip->edit.getUndoManager().beginNewTransaction ("Clip Edit");
    };

    gainSlider.onValueChange = [this] { clip->setGainDB ((float) gainSlider.getValue()); repaint(); };
    fadeInSlider.onValueChange = [this] { clip->setFadeIn (te::TimeDuration::fromSeconds (fadeInSlider.getValue() / 1000.0)); repaint(); };
    fadeOutSlider.onValueChange = [this] { clip->setFadeOut (te::TimeDuration::fromSeconds (fadeOutSlider.getValue() / 1000.0)); repaint(); };

    reverseButton.onClick = [this]
    {
        clip->edit.getUndoManager().beginNewTransaction ("Reverse");
        clip->setIsReversed (reverseButton.getToggleState());
    };
    addAndMakeVisible (reverseButton);

    normalizeButton.setTooltip ("Sets the gain so the loudest peak in this part reaches -0.3 dB");
    normalizeButton.onClick = [this] { normalize(); };
    addAndMakeVisible (normalizeButton);

    lockButton.setTooltip ("Stretch this part so it follows the song's tempo");
    lockButton.onClick = [this]
    {
        if (lockButton.getToggleState())
        {
            if (! session.lockToTempo (*clip) && session.onStatus)
                session.onStatus ("Couldn't hear a steady tempo here. Type the original tempo in the BPM box.");
        }
        else
        {
            session.unlockTempo (*clip);
        }

        updateFromClip();
    };
    addAndMakeVisible (lockButton);

    bpmLabel.setText ("Original BPM", juce::dontSendNotification);
    bpmLabel.setFont (Theme::font (Theme::fontNormal));
    bpmLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (bpmLabel);

    bpmValue.setFont (Theme::font (Theme::fontNormal, true));
    bpmValue.setEditable (true, true, false);
    bpmValue.setJustificationType (juce::Justification::centred);
    bpmValue.setColour (juce::Label::backgroundColourId, Theme::lane);
    bpmValue.setColour (juce::Label::outlineColourId, Theme::gridBar);
    bpmValue.setTooltip ("The tempo this audio was played at. Click to type it (fixes half/double-time guesses).");
    bpmValue.onTextChange = [this]
    {
        auto v = bpmValue.getText().getDoubleValue();

        if (v >= 20.0 && v <= 400.0)
        {
            if (clip->getAutoTempo())
                session.setSourceBpm (*clip, v);
            else
                session.lockToTempo (*clip, v);
        }

        updateFromClip();
    };
    addAndMakeVisible (bpmValue);

    resetButton.setTooltip ("Gain 0 dB, no fades, not reversed");
    resetButton.onClick = [this]
    {
        clip->edit.getUndoManager().beginNewTransaction ("Reset Clip");
        clip->setGainDB (0.0f);
        clip->setFadeIn ({});
        clip->setFadeOut ({});
        clip->setIsReversed (false);
        updateFromClip();
    };
    addAndMakeVisible (resetButton);

    updateFromClip();
    startTimerHz (10);
}

AudioClipEditor::~AudioClipEditor() = default;

void AudioClipEditor::updateFromClip()
{
    gainSlider.setValue (clip->getGainDB(), juce::dontSendNotification);
    fadeInSlider.setValue (clip->getFadeIn().inSeconds() * 1000.0, juce::dontSendNotification);
    fadeOutSlider.setValue (clip->getFadeOut().inSeconds() * 1000.0, juce::dontSendNotification);
    reverseButton.setToggleState (clip->getIsReversed(), juce::dontSendNotification);
    lockButton.setToggleState (clip->getAutoTempo(), juce::dontSendNotification);

    if (! bpmValue.isBeingEdited())
    {
        auto bpm = Session::getSourceBpm (*clip);
        bpmValue.setText (clip->getAutoTempo() && bpm > 0 ? juce::String (bpm, 2) : juce::String ("--"), juce::dontSendNotification);
    }

    te::AudioFile af (session.engine, clip->getOriginalFile());

    if (af.isValid())
    {
        auto info = af.getInfo();
        infoLabel.setText (clip->getOriginalFile().getFileName() + "   "
                             + juce::String (info.sampleRate / 1000.0, 1) + " kHz, "
                             + juce::String (info.bitsPerSample) + "-bit, "
                             + (info.numChannels > 1 ? "stereo" : "mono") + ", "
                             + juce::String (info.getLengthInSeconds(), 2) + " s",
                           juce::dontSendNotification);
    }
}

void AudioClipEditor::normalize()
{
    te::AudioFile af (session.engine, clip->getOriginalFile());

    if (! af.isValid())
        return;

    std::unique_ptr<juce::AudioFormatReader> reader (af.getFormat() != nullptr
        ? session.engine.getAudioFileFormatManager().readFormatManager.createReaderFor (clip->getOriginalFile())
        : nullptr);

    if (reader == nullptr)
        return;

    auto pos = clip->getPosition();
    const auto sr = reader->sampleRate;
    const auto start = (juce::int64) (pos.getOffset().inSeconds() * sr);
    const auto num = (juce::int64) (pos.getLength().inSeconds() * sr);

    juce::Range<float> ranges[2];
    reader->readMaxLevels (start, num, ranges, juce::jmin (2, (int) reader->numChannels));

    float peak = 0.0f;

    for (int i = 0; i < juce::jmin (2, (int) reader->numChannels); ++i)
        peak = juce::jmax (peak, std::abs (ranges[i].getStart()), std::abs (ranges[i].getEnd()));

    if (peak <= 0.0001f)
        return;

    clip->edit.getUndoManager().beginNewTransaction ("Normalize");
    clip->setGainDB (juce::jlimit (-36.0f, 24.0f, -0.3f - juce::Decibels::gainToDecibels (peak)));
    updateFromClip();
}

void AudioClipEditor::timerCallback()
{
    if (! gainSlider.isMouseButtonDown() && ! fadeInSlider.isMouseButtonDown() && ! fadeOutSlider.isMouseButtonDown())
        updateFromClip();

    repaint (getLocalBounds().withTrimmedTop (toolbarHeight));
}

void AudioClipEditor::paint (juce::Graphics& g)
{
    g.fillAll (Theme::background);
    g.setColour (Theme::panel);
    g.fillRect (getLocalBounds().removeFromTop (toolbarHeight));

    auto area = getLocalBounds().withTrimmedTop (toolbarHeight).reduced (12);
    g.setColour (Theme::lane);
    g.fillRoundedRectangle (area.toFloat(), 6.0f);

    if (thumbnail == nullptr)
    {
        g.setColour (Theme::textDim);
        g.setFont (Theme::font (Theme::fontLarge));
        g.drawText ("Audio file not found", area, juce::Justification::centred);
        return;
    }

    if (thumbnail->isGeneratingProxy())
    {
        g.setColour (Theme::textDim);
        g.drawText ("Building waveform...", area, juce::Justification::centred);
        return;
    }

    auto pos = clip->getPosition();
    auto len = pos.getLength();
    const double ratio = drawRatio();
    auto start = te::TimePosition::fromSeconds (pos.getOffset().inSeconds() * ratio);
    auto waveArea = area.reduced (4, 10);
    auto col = clip->getTrack() != nullptr ? clip->getTrack()->getColour() : Theme::accent;

    // centre line(s)
    g.setColour (Theme::gridBar);

    if (thumbnail->getNumChannels() > 1)
    {
        g.fillRect (waveArea.getX(), waveArea.getY() + waveArea.getHeight() / 4, waveArea.getWidth(), 1);
        g.fillRect (waveArea.getX(), waveArea.getY() + waveArea.getHeight() * 3 / 4, waveArea.getWidth(), 1);
    }
    else
    {
        g.fillRect (waveArea.getX(), waveArea.getCentreY(), waveArea.getWidth(), 1);
    }

    g.setColour (col.brighter (0.2f));
    thumbnail->drawChannels (g, waveArea, { start, start + te::TimeDuration::fromSeconds (len.inSeconds() * ratio) },
                             juce::jmax (0.02f, clip->getGain()));

    // fades
    auto fadeIn = clip->getFadeIn().inSeconds() / juce::jmax (0.001, len.inSeconds());
    auto fadeOut = clip->getFadeOut().inSeconds() / juce::jmax (0.001, len.inSeconds());
    auto w = (float) waveArea.getWidth();
    g.setColour (Theme::accent);

    if (fadeIn > 0)
    {
        juce::Path p;
        p.startNewSubPath ((float) waveArea.getX(), (float) waveArea.getBottom());
        p.quadraticTo ((float) waveArea.getX() + w * (float) fadeIn * 0.2f, (float) waveArea.getY(),
                       (float) waveArea.getX() + w * (float) fadeIn, (float) waveArea.getY());
        g.strokePath (p, juce::PathStrokeType (2.0f));
    }

    if (fadeOut > 0)
    {
        juce::Path p;
        p.startNewSubPath ((float) waveArea.getRight() - w * (float) fadeOut, (float) waveArea.getY());
        p.quadraticTo ((float) waveArea.getRight() - w * (float) fadeOut * 0.2f, (float) waveArea.getY(),
                       (float) waveArea.getRight(), (float) waveArea.getBottom());
        g.strokePath (p, juce::PathStrokeType (2.0f));
    }

    // playhead
    auto& t = clip->edit.getTransport();
    auto ph = t.getPosition();

    if (pos.time.contains (ph))
    {
        auto x = (float) waveArea.getX() + w * (float) ((ph - pos.getStart()).inSeconds() / len.inSeconds());
        g.setColour (Theme::playhead);
        g.fillRect (x, (float) area.getY(), 2.0f, (float) area.getHeight());
    }
}

double AudioClipEditor::drawRatio() const
{
    if (! clip->getAutoTempo())
        return 1.0;

    auto src = Session::getSourceBpm (*clip);
    auto song = clip->edit.tempoSequence.getBpmAt (clip->getPosition().getStart());
    return src > 0.0 ? song / src : 1.0;
}

void AudioClipEditor::resized()
{
    auto r = getLocalBounds().removeFromTop (toolbarHeight).reduced (10, 8);
    auto row1 = r.removeFromTop (r.getHeight() / 2).reduced (0, 2);
    auto row2 = r.reduced (0, 2);

    titleLabel.setBounds (row1.removeFromLeft (260));
    row1.removeFromRight (84);   // room for the panel's Close button
    bpmValue.setBounds (row1.removeFromRight (90).reduced (0, 2));
    bpmLabel.setBounds (row1.removeFromRight (120));
    row1.removeFromRight (6);
    lockButton.setBounds (row1.removeFromRight (150));
    infoLabel.setBounds (row1);

    gainLabel.setBounds (row2.removeFromLeft (50));
    gainSlider.setBounds (row2.removeFromLeft (220));
    row2.removeFromLeft (10);
    fadeInLabel.setBounds (row2.removeFromLeft (70));
    fadeInSlider.setBounds (row2.removeFromLeft (220));
    row2.removeFromLeft (10);
    fadeOutLabel.setBounds (row2.removeFromLeft (80));
    fadeOutSlider.setBounds (row2.removeFromLeft (220));
    row2.removeFromLeft (14);
    reverseButton.setBounds (row2.removeFromLeft (100));
    normalizeButton.setBounds (row2.removeFromLeft (110));
    row2.removeFromLeft (6);
    resetButton.setBounds (row2.removeFromLeft (80));
}
