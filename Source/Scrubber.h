#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <limits>
#include "ScopeSource.h"

// Recording, freezing and scrubbing, for a scope's view. All of it is off
// until asked for:
//
//   R            recording on or off. From then on the instance's sound is
//                kept to go back through: as much as its rings hold
//                (ScopeSource::scrubReach).
//   F            freezes the picture, or lets it go again. While it is
//                frozen the instance takes in no sound at all, so what was
//                recorded stays as it is for as long as it is frozen. Nor
//                do the instances summed with it (ScopeSource::held).
//   Left, Right  frozen: one frame back or on (a sixtieth of a second of
//                sound), ten with Shift, as far back as was recorded.
//   Dragging     frozen: left and right in the view goes back and forth
//                too, secondsAcross of sound to its width, a tenth of that
//                with Shift.
//
// The state is the instance's (ScopeSource), not this object's, so the
// editor's scope and the full screen one are always in step.
class Scrubber : private juce::MouseListener
{
public:
    static constexpr double secondsAcross = 4.0;
    static constexpr double framesPerSecond = 60.0;

    Scrubber (juce::Component& viewToScrubIn, ScopeSource& sourceToScrub)
        : view (viewToScrubIn), source (sourceToScrub)
    {
        view.addMouseListener (this, false);
    }

    ~Scrubber() override { view.removeMouseListener (this); }

    // Called when a key or the mouse changed something here.
    std::function<void()> onChange;

    // Takes R, F and the arrows; says whether the key was one of them.
    bool keyPressed (const juce::KeyPress& key)
    {
        if (key.getModifiers().isCommandDown())
            return false;

        const double frames = key.getModifiers().isShiftDown() ? 10.0 : 1.0;
        if (key.isKeyCode (juce::KeyPress::leftKey))   { step (-frames); return true; }
        if (key.isKeyCode (juce::KeyPress::rightKey))  { step (frames);  return true; }

        switch (juce::CharacterFunctions::toLowerCase (key.getTextCharacter()))
        {
            case 'r': toggleRecording(); return true;
            case 'f': toggleFrozen();    return true;
            default:  return false;
        }
    }

    void toggleRecording()
    {
        const bool on = ! source.recording.load();
        if (on)
            source.recordedFrom.store (newest());
        source.recording.store (on);
        moveBy (0.0);   // frozen, with the recording gone: back to the newest
        changed();
    }

    void toggleFrozen()
    {
        const bool on = ! source.frozen.load();
        source.scrubTo.store (on ? std::numeric_limits<int64_t>::max() : (int64_t) -1);   // the newest; or not scrubbed
        source.frozen.store (on);
        changed();
    }

    void step (double frames)
    {
        moveBy (frames * source.sampleRate.load() / framesPerSecond);
        changed();
    }

    // What to tell the user: nothing while it is all off.
    juce::String status() const
    {
        const bool recording = source.recording.load();
        if (! source.frozen.load())
            return source.held.load() > 0 ? "Held by a frozen instance" : recording ? "Recording" : juce::String();
        if (! recording)
            return "Frozen (not recording: R)";

        const double back = (double) (newest() - juce::jmin (source.scrubTo.load(), newest())) / source.sampleRate.load();
        const double reach = (double) (newest() - oldest()) / source.sampleRate.load();
        return "Frozen  -" + juce::String (back, 3) + " s of " + juce::String (reach, 1) + " s";
    }

private:
    void mouseDown (const juce::MouseEvent& e) override { lastX = e.position.x; }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! source.frozen.load())
            return;

        const double perPixel = source.sampleRate.load() * secondsAcross / (double) juce::jmax (1, view.getWidth());
        moveBy ((double) (e.position.x - lastX) * perPixel * (e.mods.isShiftDown() ? 0.1 : 1.0));
        lastX = e.position.x;
        changed();
    }

    // Frozen: moves the moment shown by so many samples, no further than
    // the newest sound and what was recorded.
    void moveBy (double samples)
    {
        if (! source.frozen.load())
            return;

        const auto from = juce::jmin (source.scrubTo.load(), newest());
        const auto to = from + (int64_t) std::llround (samples);
        source.scrubTo.store (juce::jlimit (oldest(), newest(), to));
    }

    void changed()
    {
        if (onChange)
            onChange();
    }

    int64_t newest() const { return (int64_t) source.rings[1].getWritePosition(); }

    // The oldest moment that can be shown: where the recording began, if
    // the rings still hold that.
    int64_t oldest() const
    {
        if (! source.recording.load())
            return newest();
        return juce::jmin (newest(), juce::jmax (source.recordedFrom.load(), newest() - ScopeSource::scrubReach, (int64_t) 0));
    }

    juce::Component& view;
    ScopeSource& source;
    float lastX = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Scrubber)
};
