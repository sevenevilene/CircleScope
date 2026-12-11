#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_graphics/juce_graphics.h>
#include <memory>
#include <optional>
#include <vector>
#include "ScopeSource.h"

class CircleScopeProcessor;
class ScopeComponent;

// A recipe: a drawing kept as what makes it, not as pixels. The field is
// not stored anywhere; the scope works it out from the sound and the
// settings every frame. So a recipe holds the sound of the moment shown
// and the settings of every instance in the drawing (the one it is saved
// from and those summed with it), and anything that has the same engine
// (CircleScope Viewer) draws it again, live, at any size: with Lock to
// wave on it goes on moving as it did, since the analyser reads no more
// than the samples in it.
//
// The file (.circlescope) is a zip:
//   recipe.xml    <CircleScopeRecipe version="1" samples="...">, with the
//                 scene's colour scale (colourScale, colourScaleChanged)
//                 and one <Part> per instance, first the one it was saved
//                 from, each with its sampleRate, mono and fixedGain and its
//                 saved state as a child: the same STATE tree the plugin
//                 saves in a session, parameters, curves, slices, its id
//                 and whom it is summed with.
//   part 1.wav    each part's sound, stereo 32-bit float, samples long,
//   part 2.wav    ...ending at the moment shown. The parts' sounds are of
//                 the same moments, as the analyser lined them up.
//   thumbnail.png the picture as it was on the screen, its longer side at
//                 most 1024 px, stored uncompressed. Only to look at: the
//                 Finder and Quick Look show it (CircleScope Viewer's
//                 Quick Look extension, Source/QuickLook). A recipe saved
//                 while its scope drew nothing has none.
namespace recipe
{
    inline const juce::String extension { ".circlescope" };
    constexpr int samples = 1 << 15;   // twice the analyser's block, so a locked field has all it reads

    struct Part
    {
        juce::ValueTree state;                   // the instance's STATE tree
        juce::AudioBuffer<float> audio;          // 2 channels, samples long
        double sampleRate = 48000.0;
        bool mono = false;
        float fixedGain = 0.0f;
    };

    struct Recipe
    {
        std::vector<Part> parts;                 // the instance saved from first, then those summed with it
        juce::String colourScale;                // ColourScale::toString
        juce::int64 colourScaleChanged = 0;
        juce::Image thumbnail;                   // may be invalid
    };

    // The drawing of an instance as it is shown now: its sound (frozen and
    // scrubbed, of the moment it is scrubbed to) and settings, and those
    // of the instances summed with it.
    Recipe capture (CircleScopeProcessor&);

    bool write (const Recipe&, const juce::File&);

    // capture now, on the message thread, so it is of the moment shown;
    // then the thumbnail, the scope's next frame (if a scope is given and
    // draws one soon); write on another thread. done hears on the message
    // thread whether it was saved, and how many instances the recipe holds.
    void save (CircleScopeProcessor&, ScopeComponent*, const juce::File&, std::function<void (bool saved, int parts)> done);
    std::optional<Recipe> read (const juce::File&, juce::String& error);

    // Gives an instance a part: its settings, then its sound, which takes
    // the place of all it had, so the newest samples on its rings are the
    // part's. clockDomain is that of every part of one recipe, so the
    // analyser adds them up sample for sample.
    void apply (CircleScopeProcessor&, const Part&, int clockDomain);
}
