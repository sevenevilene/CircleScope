#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <optional>
#include "ScopeSource.h"

// Scrubbing in a scope's view: while the mouse is held in it the picture
// stops at the moment of the press, and moving left and right goes back and
// forth through the sound the instance still has (ScopeSource::scrubTo).
// The width of the view is secondsAcross of sound, a tenth of that with
// Shift held. Letting go returns to the sound as it comes in.
class Scrubber : private juce::MouseListener
{
public:
    static constexpr double secondsAcross = 4.0;

    Scrubber (juce::Component& viewToScrubIn, ScopeSource& sourceToScrub)
        : view (viewToScrubIn), source (sourceToScrub)
    {
        view.addMouseListener (this, false);
    }

    ~Scrubber() override
    {
        view.removeMouseListener (this);
        stop();
    }

    // How far from the moment of the press the picture is, in seconds
    // (negative is before it), or nothing when the scrubbing is over.
    std::function<void (std::optional<double>)> onChange;

private:
    void mouseDown (const juce::MouseEvent& e) override
    {
        pressed = position = (double) newest();
        lastX = e.position.x;
        active = true;
        source.scrubTo.store ((int64_t) position);
        report();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! active)
            return;

        const double perPixel = source.sampleRate.load() * secondsAcross / (double) juce::jmax (1, view.getWidth());
        position += (double) (e.position.x - lastX) * perPixel * (e.mods.isShiftDown() ? 0.1 : 1.0);
        lastX = e.position.x;

        // No further than there is sound: the newest, and as far back as is kept.
        const double now = (double) newest();
        position = juce::jlimit (juce::jmax (0.0, now - (double) ScopeSource::scrubReach), now, position);
        source.scrubTo.store ((int64_t) position);
        report();
    }

    void mouseUp (const juce::MouseEvent&) override { stop(); }

    void stop()
    {
        if (! active)
            return;
        active = false;
        source.scrubTo.store (-1);
        if (onChange)
            onChange (std::nullopt);
    }

    void report()
    {
        if (onChange)
            onChange ((position - pressed) / source.sampleRate.load());
    }

    int64_t newest() const { return (int64_t) source.rings[1].getWritePosition(); }

    juce::Component& view;
    ScopeSource& source;
    bool active = false;
    double pressed = 0.0, position = 0.0;   // on the source's rings
    float lastX = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Scrubber)
};
