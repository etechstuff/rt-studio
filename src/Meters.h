#pragma once

#include "Common.h"

//==============================================================================
/** A vertical (or horizontal) peak meter with hold and clip light.
    The source is looked up every frame, so it survives device or graph changes. */
class LevelMeter : public juce::Component, public juce::SettableTooltipClient,
                   private juce::Timer
{
public:
    using SourceFn = std::function<te::LevelMeasurer*()>;

    LevelMeter (SourceFn fn = {}, bool isVertical = true)
        : getSource (std::move (fn)), vertical (isVertical)
    {
        setInterceptsMouseClicks (true, false);
        startTimerHz (30);
    }

    ~LevelMeter() override       { detach(); }

    void setSource (SourceFn fn)  { detach(); getSource = std::move (fn); }

    /** 1 = one bar (mono track), 2 = two bars (stereo), 0 = follow the signal. */
    void setDisplayChannels (int n)  { displayChannels = n; repaint(); }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.fillRoundedRectangle (r, 2.0f);

        const int numChans = displayChannels > 0 ? displayChannels : juce::jmax (1, juce::jmin (2, numChannels));
        const float gap = 2.0f;
        auto inner = r.reduced (2.0f);
        auto clipH = vertical ? 5.0f : 0.0f;

        if (vertical)
        {
            auto clipArea = inner.removeFromTop (clipH);
            g.setColour (clipped ? Theme::record : Theme::record.withAlpha (0.15f));
            g.fillRect (clipArea);
            inner.removeFromTop (2.0f);
        }

        const float each = ((vertical ? inner.getWidth() : inner.getHeight()) - gap * (float) (numChans - 1)) / (float) numChans;

        for (int ch = 0; ch < numChans; ++ch)
        {
            auto bar = vertical ? juce::Rectangle<float> (inner.getX() + (float) ch * (each + gap), inner.getY(), each, inner.getHeight())
                                : juce::Rectangle<float> (inner.getX(), inner.getY() + (float) ch * (each + gap), inner.getWidth(), each);

            const float prop = dbToProportion (levels[(size_t) ch]);
            const float holdProp = dbToProportion (holds[(size_t) ch]);

            juce::ColourGradient grad = vertical
                ? juce::ColourGradient (Theme::play, 0, bar.getBottom(), Theme::record, 0, bar.getY(), false)
                : juce::ColourGradient (Theme::play, bar.getX(), 0, Theme::record, bar.getRight(), 0, false);
            grad.addColour (dbToProportion (-12.0f), Theme::play);
            grad.addColour (dbToProportion (-3.0f), Theme::accent);

            g.setGradientFill (grad);

            if (vertical)
            {
                g.fillRect (bar.withTop (bar.getBottom() - bar.getHeight() * prop));
                g.setColour (Theme::text);
                g.fillRect (bar.getX(), bar.getBottom() - bar.getHeight() * holdProp, bar.getWidth(), 1.5f);
            }
            else
            {
                g.fillRect (bar.withWidth (bar.getWidth() * prop));
                g.setColour (Theme::text);
                g.fillRect (bar.getX() + bar.getWidth() * holdProp, bar.getY(), 1.5f, bar.getHeight());
            }
        }

        if (vertical && getHeight() > 120)
        {
            // dB ticks
            g.setColour (juce::Colours::white.withAlpha (0.18f));

            for (float db : { 0.0f, -6.0f, -12.0f, -24.0f, -48.0f })
            {
                auto y = inner.getBottom() - inner.getHeight() * dbToProportion (db);
                g.fillRect (inner.getX(), y, inner.getWidth(), 1.0f);
            }
        }
    }

    void mouseDown (const juce::MouseEvent&) override
    {
        clipped = false;
        holds = { -100.0f, -100.0f };
        repaint();
    }

    float getPeakHoldDb() const     { return juce::jmax (holds[0], holds[1]); }
    bool hasClipped() const         { return clipped; }

    static float dbToProportion (float db)
    {
        // -60 .. +6 dB, with more room near the top.
        if (db <= -60.0f) return 0.0f;
        const float p = (db + 60.0f) / 66.0f;
        return juce::jlimit (0.0f, 1.0f, std::pow (p, 1.6f));
    }

private:
    SourceFn getSource;
    juce::WeakReference<te::LevelMeasurer> current;
    te::LevelMeasurer::Client client;
    bool vertical;
    int numChannels = 2, displayChannels = 0;
    std::array<float, 2> levels { -100.0f, -100.0f }, holds { -100.0f, -100.0f };
    std::array<int, 2> holdTimers { 0, 0 };
    bool clipped = false;

    void detach()
    {
        if (auto m = current.get())
            m->removeClient (client);

        current = nullptr;
    }

    void timerCallback() override
    {
        auto src = getSource ? getSource() : nullptr;

        if (src != current.get())
        {
            detach();

            if (src != nullptr)
            {
                src->addClient (client);
                current = src;
            }
        }

        bool changed = false;

        if (current.get() != nullptr)
        {
            numChannels = juce::jmax (1, client.getNumChannelsUsed());

            float dbs[2] = { client.getAndClearAudioLevel (0).dB,
                             client.getAndClearAudioLevel (juce::jmin (1, numChannels - 1)).dB };

            if (displayChannels == 1)
                dbs[0] = dbs[1] = juce::jmax (dbs[0], dbs[1]);   // one bar: the louder side

            for (int ch = 0; ch < 2; ++ch)
            {
                auto db = dbs[ch];
                auto& lv = levels[(size_t) ch];
                auto newLevel = db > lv ? db : lv - 1.2f;   // ~36 dB/s fall

                if (std::abs (newLevel - lv) > 0.05f) { lv = newLevel; changed = true; }

                if (db >= holds[(size_t) ch]) { holds[(size_t) ch] = db; holdTimers[(size_t) ch] = 45; changed = true; }
                else if (--holdTimers[(size_t) ch] <= 0 && holds[(size_t) ch] > -100.0f)
                {
                    holds[(size_t) ch] = juce::jmax (-100.0f, holds[(size_t) ch] - 1.0f);
                    changed = true;
                }

                if (db > 0.0f && ! clipped) { clipped = true; changed = true; }
            }
        }
        else
        {
            for (auto& lv : levels)
                if (lv > -100.0f) { lv = juce::jmax (-100.0f, lv - 2.0f); changed = true; }
        }

        if (changed)
            repaint();
    }
};
