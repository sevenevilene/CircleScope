#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>
#include "../ScopeCurve.h"
#include "../ScopeSource.h"

// The Viewer's timeline. A recipe holds the sound of one moment, so the
// only thing in it that moves is the Field lock's slow motion: the field
// at a point of the wave that moves on through one period of it, at Field
// speed, and comes round again (CurveAnalyser::addField). The timeline is
// that round, laid out as frames of a sixtieth of a second, and it is the
// clock the analyser goes by (ScopeSource::fieldTimeAt):
//
//   Play, Stop     run the picture, or stop it where it is
//   |< < > >|      the first frame, one back, one on, the last
//   the track      click or drag in it to go to a frame
//
// Keys, in the viewport (ViewerEditor): Space or F plays and stops, Left
// and Right step a frame (ten with Shift), Home goes to the first.
//
// With Field lock off, outside the Field mode, at a Field speed of 0 or
// with no tone to lock to, nothing moves, and the timeline says so.
class Timeline : public juce::Component,
                 private juce::Timer
{
public:
    static constexpr double framesPerSecond = 60.0;
    static constexpr int preferredHeight = 34;

    Timeline (ScopeSource& sourceToClock, const scope::CurveFeed& feedToRead)
        : source (sourceToClock), feed (feedToRead)
    {
        auto button = [this] (juce::TextButton& b, const juce::String& tip, std::function<void()> action)
        {
            b.setTooltip (tip);
            b.onClick = std::move (action);
            b.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff1c1c22));
            b.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff7f77dd));
            addAndMakeVisible (b);
        };
        button (playButton, "Play (Space)", [this] { play(); });
        button (stopButton, "Stop where it is (Space)", [this] { stop(); });
        button (firstButton, "The first frame (Home)", [this] { goTo (0.0); });
        button (backButton, "One frame back (Left; ten with Shift)", [this] { step (-1); });
        button (onButton, "One frame on (Right; ten with Shift)", [this] { step (1); });
        button (lastButton, "The last frame", [this] { goTo ((double) (frameCount() - 1) / framesPerSecond); });

        readout.setFont (juce::FontOptions (12.0f));
        readout.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.6f));
        readout.setJustificationType (juce::Justification::centredRight);
        readout.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (readout);

        play();
        startTimerHz (30);
    }

    ~Timeline() override
    {
        // Back to the wall clock, for whatever the source is shown in next.
        source.fieldTimeFromMs.store (0.0);
        source.fieldTimeAt.store (-1.0);
    }

    bool isPlaying() const { return playing; }
    void togglePlaying() { playing ? stop() : play(); }

    void play()
    {
        if (! playing)
            setClock (elapsed(), true);
        updateButtons();
    }

    void stop()
    {
        if (playing)
            setClock (elapsed(), false);   // not wrapped: the analyser's loop may be a hair off this one
        updateButtons();
    }

    // Stops, and moves by so many frames, round the loop.
    void step (int frames)
    {
        const int count = frameCount();
        if (count <= 0)
            return;
        const int now = juce::jlimit (0, count - 1, (int) std::floor (position() * framesPerSecond + 1.0e-6));
        goTo ((double) (((now + frames) % count + count) % count) / framesPerSecond);
    }

    // Stops at so many seconds into the loop.
    void goTo (double seconds)
    {
        setClock (juce::jmax (0.0, seconds), false);
        updateButtons();
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff111116));
        g.setColour (juce::Colours::white.withAlpha (0.08f));
        g.fillRect (0, 0, getWidth(), 1);

        const auto t = track.toFloat();
        g.setColour (juce::Colour (0xff0d0d10));
        g.fillRoundedRectangle (t, 3.0f);

        const int count = frameCount();
        if (count <= 0)
        {
            g.setColour (juce::Colours::white.withAlpha (0.4f));
            g.setFont (12.0f);
            g.drawText ("Nothing moves: the timeline runs the Field mode's Field lock, at a Field speed above 0, on a tone",
                        track.reduced (8, 0), juce::Justification::centredLeft, true);
            return;
        }

        // A tick per frame, if they are not too close; else per ten.
        const float perFrame = t.getWidth() / (float) count;
        const int every = perFrame >= 4.0f ? 1 : perFrame * 10.0f >= 4.0f ? 10 : 60;
        for (int k = 0; k <= count; k += every)
        {
            const float x = t.getX() + perFrame * (float) k;
            const bool major = k % (every * 10) == 0;
            g.setColour (juce::Colours::white.withAlpha (major ? 0.22f : 0.1f));
            g.fillRect (x, major ? t.getY() + 3.0f : t.getBottom() - 7.0f, 1.0f, major ? t.getHeight() - 6.0f : 4.0f);
        }

        // The frame shown.
        const int frame = juce::jlimit (0, count - 1, (int) std::floor (position() * framesPerSecond + 1.0e-6));
        auto cell = juce::Rectangle<float> (t.getX() + perFrame * (float) frame, t.getY(), juce::jmax (2.0f, perFrame), t.getHeight());
        g.setColour (juce::Colour (0xff7f77dd).withAlpha (playing ? 0.55f : 0.9f));
        g.fillRect (cell);
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.drawRoundedRectangle (t, 3.0f, 1.0f);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (8, 5);
        area.removeFromTop (1);
        for (auto* b : { &playButton, &stopButton })
        {
            b->setBounds (area.removeFromLeft (52));
            area.removeFromLeft (4);
        }
        area.removeFromLeft (8);
        for (auto* b : { &firstButton, &backButton, &onButton, &lastButton })
        {
            b->setBounds (area.removeFromLeft (30));
            area.removeFromLeft (3);
        }
        area.removeFromLeft (8);
        readout.setBounds (area.removeFromRight (210));
        area.removeFromRight (8);
        track = area;
    }

    void mouseDown (const juce::MouseEvent& e) override { scrubAt (e.position.x); }
    void mouseDrag (const juce::MouseEvent& e) override { scrubAt (e.position.x); }

private:
    // The clock, in seconds.
    double elapsed() const
    {
        double seconds = juce::jmax (0.0, source.fieldTimeAt.load());
        if (const double from = source.fieldTimeFromMs.load(); from > 0.0)
            seconds += juce::jmax (0.0, juce::Time::getMillisecondCounterHiRes() - from) * 0.001;
        return seconds;
    }

    // Where the picture is, in seconds into the loop.
    double position() const
    {
        const double seconds = elapsed();
        return loop > 0.0 ? std::fmod (seconds, loop) : seconds;
    }

    void setClock (double seconds, bool run)
    {
        playing = run;
        // Stopped first, so the analyser never adds the time since an old start to a new place.
        source.fieldTimeFromMs.store (0.0);
        source.fieldTimeAt.store (seconds);
        if (run)
            source.fieldTimeFromMs.store (juce::Time::getMillisecondCounterHiRes());
    }

    int frameCount() const { return loop > 0.0 ? juce::jmax (1, (int) std::ceil (loop * framesPerSecond - 1.0e-6)) : 0; }

    void scrubAt (float x)
    {
        const int count = frameCount();
        if (count <= 0 || track.getWidth() <= 0)
            return;
        const float along = (x - (float) track.getX()) / (float) track.getWidth();
        const int frame = juce::jlimit (0, count - 1, (int) std::floor (along * (float) count));
        goTo ((double) frame / framesPerSecond);
    }

    void updateButtons()
    {
        playButton.setToggleState (playing, juce::dontSendNotification);
        stopButton.setToggleState (! playing, juce::dontSendNotification);
        const bool moving = frameCount() > 0;
        for (auto* b : { &playButton, &stopButton, &firstButton, &backButton, &onButton, &lastButton })
            b->setEnabled (moving);
    }

    void timerCallback() override
    {
        // The loop's length as the analyser last found it; it wavers a
        // little from frame to frame with the wave, so only a real change
        // (a new speed, another tone) is taken.
        double found = 0.0;
        if (const auto frame = feed.getLatest())
            found = frame->loopSeconds;
        if (found <= 0.0 ? loop > 0.0 : std::abs (found - loop) > 0.01 * loop)
        {
            loop = found;
            updateButtons();
        }

        juce::String text;
        if (const int count = frameCount(); count > 0)
        {
            const double at = position();
            const int frame = juce::jlimit (0, count - 1, (int) std::floor (at * framesPerSecond + 1.0e-6));
            text << "frame " << (frame + 1) << " of " << count << "    " << juce::String (at, 2) << " of " << juce::String (loop, 2) << " s";
        }
        readout.setText (text, juce::dontSendNotification);
        repaint (track);
    }

    ScopeSource& source;
    const scope::CurveFeed& feed;
    double loop = 0.0;          // seconds the picture takes to come round
    bool playing = false;
    juce::Rectangle<int> track;

    juce::TextButton playButton { "Play" }, stopButton { "Stop" },
                     firstButton { "|<" }, backButton { "<" }, onButton { ">" }, lastButton { ">|" };
    juce::Label readout;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Timeline)
};
