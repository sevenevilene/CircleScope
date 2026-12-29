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
//   Play, Pause    run the picture, or stop it where it is
//   |< < > >|      the first frame, one back, one on, the last
//   the track      click or drag in it to go to a frame
//   markers        a slice frozen in the Layers panel stands at a frame
//                  of its own, shown by a numbered marker in the top half
//                  of the track: drag it to move the slice's moment
//                  (ScopeSource::sliceFrozenAt). A locked slice's
//                  marker stays put, dimmed.
//
// Keys, in the viewport (ViewerEditor): Space or F plays and stops, Left
// and Right step a frame (ten with Shift), Home goes to the first.
//
// With Field lock off, outside the Field mode, at a Field speed of 0 or
// with no tone to lock to, nothing moves, and the timeline says so.
class Timeline : public juce::Component,
                 public juce::SettableTooltipClient,
                 private juce::Timer
{
public:
    static constexpr double framesPerSecond = 60.0;
    static constexpr int preferredHeight = 34;

    Timeline (ScopeSource& sourceToClock, const scope::CurveFeed& feedToRead)
        : source (sourceToClock), feed (feedToRead)
    {
        auto button = [this] (juce::DrawableButton& b, const char* svgPath, const juce::String& tip, std::function<void()> action)
        {
            b.setImages (icon (svgPath, juce::Colours::white.withAlpha (0.75f)).get(),
                         icon (svgPath, juce::Colours::white).get());
            b.setEdgeIndent (4);
            b.setTooltip (tip);
            b.onClick = std::move (action);
            b.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff1c1c22));
            b.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff7f77dd));
            addAndMakeVisible (b);
        };
        button (playButton, iconPlay, "Play (Space)", [this] { play(); });
        button (stopButton, iconStop, "Stop where it is (Space)", [this] { stop(); });
        button (firstButton, iconFirst, "The first frame (Home)", [this] { goTo (0.0); });
        button (backButton, iconBack, "One frame back (Left; ten with Shift)", [this] { step (-1); });
        button (onButton, iconOn, "One frame on (Right; ten with Shift)", [this] { step (1); });
        button (lastButton, iconLast, "The last frame", [this] { goTo ((double) (frameCount() - 1) / framesPerSecond); });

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

        // The frozen slices, each where it stands.
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        for (int i = 0; i < slicesShown(); ++i)
        {
            const int at = markerFrame (i);
            if (at < 0)
                continue;
            const float x = t.getX() + perFrame * ((float) at + 0.5f);
            const bool locked = source.sliceLocked[i].load();
            const auto colour = juce::Colour (0xff8fd3ff).withAlpha (locked ? 0.45f : 1.0f);
            g.setColour (colour);
            g.fillRect (x - 0.5f, t.getY(), 1.0f, t.getHeight());
            const auto tag = markerTag (i, x);
            g.fillRoundedRectangle (tag, 2.0f);
            g.setColour (juce::Colour (0xff0d0d10));
            g.drawText (juce::String (i + 1), tag, juce::Justification::centred, false);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (8, 5);
        area.removeFromTop (1);
        for (auto* b : { &playButton, &stopButton })
        {
            b->setBounds (area.removeFromLeft (34));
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

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragged = markerAt (e.position);
        if (dragged >= 0)
            moveMarker (dragged, e.position.x);
        else
            scrubAt (e.position.x);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragged >= 0)
            moveMarker (dragged, e.position.x);
        else
            scrubAt (e.position.x);
    }

    void mouseUp (const juce::MouseEvent&) override { dragged = -1; }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const int i = markerAt (e.position);
        setMouseCursor (i >= 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
        setTooltip (i >= 0 ? "Slice " + juce::String (i + 1) + ", frozen: drag to move its moment" : juce::String());
    }

private:
    // The buttons' icons: SVG paths on a 24 by 24 grid.
    static constexpr const char* iconPlay  = "M8 5.5v13a.8.8 0 0 0 1.2.7l10.2-6.5a.8.8 0 0 0 0-1.4L9.2 4.8A.8.8 0 0 0 8 5.5z";
    static constexpr const char* iconStop  = "M7 5h3a1 1 0 0 1 1 1v12a1 1 0 0 1-1 1H7a1 1 0 0 1-1-1V6a1 1 0 0 1 1-1zm7 0h3a1 1 0 0 1 1 1v12a1 1 0 0 1-1 1h-3a1 1 0 0 1-1-1V6a1 1 0 0 1 1-1z";
    static constexpr const char* iconFirst = "M6 5h2v14H6zM18.5 6.2v11.6a.7.7 0 0 1-1.1.6L9.6 12.6a.7.7 0 0 1 0-1.2l7.8-5.8a.7.7 0 0 1 1.1.6z";
    static constexpr const char* iconBack  = "M15.4 6.4L14 5l-7 7 7 7 1.4-1.4L9.8 12z";
    static constexpr const char* iconOn    = "M8.6 6.4L10 5l7 7-7 7-1.4-1.4 5.6-5.6z";
    static constexpr const char* iconLast  = "M16 5h2v14h-2zM5.5 6.2v11.6a.7.7 0 0 0 1.1.6l7.8-5.8a.7.7 0 0 0 0-1.2L6.6 5.6a.7.7 0 0 0-1.1.6z";

    static std::unique_ptr<juce::Drawable> icon (const char* path, juce::Colour colour)
    {
        const juce::String svg = juce::String ("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\">"
                                               "<path fill=\"#") + colour.toDisplayString (false)
                               + "\" fill-opacity=\"" + juce::String (colour.getFloatAlpha(), 3)
                               + "\" d=\"" + path + "\"/></svg>";
        if (auto xml = juce::parseXML (svg))
            return juce::Drawable::createFromSVG (*xml);
        return {};
    }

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

    int slicesShown() const { return juce::jlimit (0, ScopeSource::maxSliceNudges, (int) std::lround (source.get (scope::pSlices))); }

    // The frame slice i stands at, or -1 if it is not frozen at a moment.
    int markerFrame (int i) const
    {
        const int count = frameCount();
        const double at = source.sliceFrozenAt[i].load();
        if (count <= 0 || ! source.sliceFrozen[i].load() || at < 0.0)
            return -1;
        return juce::jlimit (0, count - 1, (int) std::floor (std::fmod (at, loop) * framesPerSecond + 1.0e-6));
    }

    // Its numbered tag, in the top half of the track.
    juce::Rectangle<float> markerTag (int i, float x) const
    {
        const float w = i >= 9 ? 15.0f : 11.0f;
        return { x - w * 0.5f, (float) track.getY() + 1.0f, w, juce::jmin (12.0f, (float) track.getHeight() * 0.55f) };
    }

    // The slice whose marker is under p (the front one first), or -1.
    int markerAt (juce::Point<float> p) const
    {
        const int count = frameCount();
        if (count <= 0)
            return -1;
        const float perFrame = (float) track.getWidth() / (float) count;
        for (int i = slicesShown() - 1; i >= 0; --i)
            if (const int frame = markerFrame (i); frame >= 0 && ! source.sliceLocked[i].load())
            {
                const float x = (float) track.getX() + perFrame * ((float) frame + 0.5f);
                if (markerTag (i, x).expanded (3.0f, 2.0f).contains (p))
                    return i;
            }
        return -1;
    }

    void moveMarker (int i, float x)
    {
        const int count = frameCount();
        if (count <= 0 || track.getWidth() <= 0)
            return;
        const float along = (x - (float) track.getX()) / (float) track.getWidth();
        const int frame = juce::jlimit (0, count - 1, (int) std::floor (along * (float) count));
        source.sliceFrozenAt[i].store ((double) frame / framesPerSecond);
        repaint();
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
    int dragged = -1;           // the slice whose marker is being dragged
    juce::Rectangle<int> track;

    juce::DrawableButton playButton { "Play", juce::DrawableButton::ImageOnButtonBackground },
                         stopButton { "Stop", juce::DrawableButton::ImageOnButtonBackground },
                         firstButton { "First", juce::DrawableButton::ImageOnButtonBackground },
                         backButton { "Back", juce::DrawableButton::ImageOnButtonBackground },
                         onButton { "On", juce::DrawableButton::ImageOnButtonBackground },
                         lastButton { "Last", juce::DrawableButton::ImageOnButtonBackground };
    juce::Label readout;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Timeline)
};
