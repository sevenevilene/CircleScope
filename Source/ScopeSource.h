#pragma once

#include <juce_core/juce_core.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include "RingBuffer.h"
#include "ScopeParams.h"

// The current values of the parameters in scope::paramTable, real (not
// normalised). param[] points at local[] unless the owner redirects it, as
// the plugin does to its host parameters.
struct ScopeParamSet
{
    ScopeParamSet()
    {
        for (int i = 0; i < scope::numParams; ++i)
        {
            local[i].store (scope::paramTable[i].def);
            param[i].store (&local[i]);
        }
    }

    float get (int index) const noexcept
    {
        return param[index].load (std::memory_order_relaxed)->load (std::memory_order_relaxed);
    }

    // Back to its own storage, keeping the values: for when what param[]
    // was redirected to is about to go away.
    void detach() noexcept
    {
        for (int i = 0; i < scope::numParams; ++i)
        {
            local[i].store (get (i));
            param[i].store (&local[i]);
        }
    }

    std::atomic<float> local[scope::numParams];
    std::atomic<const std::atomic<float>*> param[scope::numParams];
};

// One instance's audio and settings: the two sample rings, the sample rate
// and the parameter values. The plugin feeds one from its audio callback; a
// CurveAnalyser turns it (and the others summed with it) into the curve a
// scope draws.
struct ScopeSource : ScopeParamSet
{
    static constexpr int maxSliceNudges = 16;   // scope::maxSlices

    // 2^19 samples: ~11 s at 48 kHz, ~2.7 s at 192 kHz. An analyser reads
    // far less at a time; the rest is what can be scrubbed back through.
    static constexpr size_t ringSize = 1u << 19;

    // How far back from the newest sample scrubbing can go.
    static constexpr int64_t scrubReach = (int64_t) ringSize - (1 << 15);

    ScopeRingBuffer rings[2] { ScopeRingBuffer (ringSize), ScopeRingBuffer (ringSize) };
    std::atomic<double> sampleRate { 48000.0 };

    // The audio is mono (both rings hold the same): draw one picture, not two.
    std::atomic<bool> mono { false };

    // Above 0: what the samples are multiplied by to make the picture, in
    // place of the auto-gain. For sounds made to be drawn (Shapes.h), which
    // are to keep their size next to each other.
    std::atomic<float> fixedGain { 0.0f };

    // A clock shared with the other instances in the same host, so their
    // samples can be lined up: the sample at ring position p is at
    // p + clockOffset on the clock. The domain says which clock (see
    // scope::Clock); positions only compare within one domain.
    std::atomic<int64_t> clockOffset { 0 };
    std::atomic<int> clockDomain { 0 };

    // Recording, freezing and scrubbing (Scrubber.h), all off to begin
    // with. frozen: the owner pushes no more sound to the rings, so they
    // stay as they are. scrubTo: the position on the rings to show the
    // sound up to, in place of the newest (anything past the newest is the
    // newest); negative is not scrubbed. recording: the sound since
    // recordedFrom may be gone back through.
    //
    // An instance that is frozen holds the instances summed with it too,
    // so that the whole drawing stands still: held counts the instances
    // holding this one, and while there are any it takes in no sound
    // either.
    std::atomic<bool> recording { false }, frozen { false };
    std::atomic<int> held { 0 };
    std::atomic<int64_t> recordedFrom { 0 };
    std::atomic<int64_t> scrubTo { -1 };

    // The curve of the Field EQ (see ScopeParams.h). It starts as low
    // pitches at the centre, rising evenly to high ones further out.
    std::atomic<float> fieldCurve[scope::fieldCurvePoints];

    // The curve of the field's fade (see ScopeParams.h): how strong the
    // field is at each distance. It starts as a straight line from all of
    // it at the centre to none where Field fade says it ends.
    std::atomic<float> fadeCurve[scope::fieldCurvePoints];

    // The curve of what in the field is seen (see ScopeParams.h): how
    // visible a point is by how strongly the wave swings there. It starts
    // as a straight line: the stronger, the more visible.
    std::atomic<float> showCurve[scope::fieldCurvePoints];

    // The field's slices (Slices.h): how far each has been moved by hand
    // from its even place, in fractions of half the block's side; and the
    // one the controls point at, to be picked out on the screen (-1: none).
    std::atomic<float> sliceNudge[maxSliceNudges];
    std::atomic<int> sliceSelected { -1 };

    // And each slice's own thickness, half of it in the same fractions (1:
    // as deep as the block), or -1 while it goes by Thickness (Slices.h).
    std::atomic<float> sliceThickness[maxSliceNudges];

    // And each slice as a layer (the Viewer's Layers panel): its blend mode
    // (scope::SliceBlend), its opacity 0..1, whether it is hidden, and
    // whether it is locked, so that it can be neither moved nor changed.
    // Frozen, its field stays as it was when it was frozen while the rest
    // goes on moving (Frame::sliceHeld). sliceFrozenAt is the moment it
    // stands at, on the Field lock's clock (fieldClockNow), so it is saved
    // and the analyser draws the field of that moment again every frame,
    // with the settings as they are now; -1 when it was frozen with no
    // clock to go by, and the analyser keeps the frame it was frozen in.
    std::atomic<int> sliceBlend[maxSliceNudges];
    std::atomic<float> sliceAlpha[maxSliceNudges];
    std::atomic<bool> sliceHidden[maxSliceNudges];
    std::atomic<bool> sliceLocked[maxSliceNudges];
    std::atomic<bool> sliceFrozen[maxSliceNudges];
    std::atomic<double> sliceFrozenAt[maxSliceNudges];

    void resetSliceLayer (int i) noexcept
    {
        sliceBlend[i].store (0);
        sliceAlpha[i].store (1.0f);
        sliceHidden[i].store (false);
        sliceLocked[i].store (false);
        sliceFrozen[i].store (false);
        sliceFrozenAt[i].store (-1.0);
    }

    // Freezes slice i at the moment shown now, or lets it go.
    void freezeSlice (int i, bool on) noexcept
    {
        sliceFrozenAt[i].store (on ? fieldClockNow() : -1.0);
        sliceFrozen[i].store (on);
    }

    // The Field lock's clock, for an owner with a timeline (the Viewer):
    // where the locked picture is, in seconds of real time, which Field
    // speed makes a slow motion of. Below 0 it goes by the wall clock, as
    // in the plugin. fieldTimeFromMs above 0: it is playing, from
    // fieldTimeAt at that moment (juce::Time::getMillisecondCounterHiRes),
    // so the analyser moves it on smoothly by itself.
    std::atomic<double> fieldTimeAt { -1.0 }, fieldTimeFromMs { 0.0 };

    // Where that clock is now, in seconds; -1 with no timeline.
    double fieldClockNow() const noexcept
    {
        const double at = fieldTimeAt.load();
        if (at < 0.0)
            return -1.0;
        const double from = fieldTimeFromMs.load();
        return at + (from > 0.0 ? std::max (0.0, juce::Time::getMillisecondCounterHiRes() - from) * 0.001 : 0.0);
    }

    ScopeSource()
    {
        for (int i = 0; i < maxSliceNudges; ++i)
            resetSliceLayer (i);
        for (auto& nudge : sliceNudge)
            nudge.store (0.0f);
        for (auto& thickness : sliceThickness)
            thickness.store (-1.0f);
        for (int i = 0; i < scope::fieldCurvePoints; ++i)
        {
            fieldCurve[i].store (0.15f + 0.7f * (float) i / (float) (scope::fieldCurvePoints - 1));
            fadeCurve[i].store (1.0f - (float) i / (float) (scope::fieldCurvePoints - 1));
            showCurve[i].store ((float) i / (float) (scope::fieldCurvePoints - 1));
        }
    }
};

// Built-in test signal: L = 20 Hz + 60 Hz, R = 20 Hz + 60.5 Hz.
struct TestTone
{
    void render (float* left, float* right, int numSamples, double sampleRate) noexcept
    {
        constexpr double twoPi = 6.283185307179586;
        const double inc20 = twoPi * 20.0 / sampleRate;
        const double inc60 = twoPi * 60.0 / sampleRate;
        const double inc605 = twoPi * 60.5 / sampleRate;

        for (int i = 0; i < numSamples; ++i)
        {
            const float base = 0.7f * (float) std::sin (phase20);
            left[i] = base + 0.3f * (float) std::sin (phase60);
            right[i] = base + 0.3f * (float) std::sin (phase605);
            phase20 = std::fmod (phase20 + inc20, twoPi);
            phase60 = std::fmod (phase60 + inc60, twoPi);
            phase605 = std::fmod (phase605 + inc605, twoPi);
        }
    }

    double phase20 = 0.0, phase60 = 0.0, phase605 = 0.0;
};
