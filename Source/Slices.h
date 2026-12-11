#pragma once

#include <algorithm>
#include <cmath>
#include "Plane.h"

// The field as a stack of slices (see ScopeParams.h): where each slice is
// cut, and where it is shown. Both are fractions of half the side of the
// block about the scene's centre that a saved volume holds (-1 its back,
// 1 its front, along the slice axis), so the scope, the controls and a
// saved stack all agree on them.
namespace scope
{
    constexpr int maxSlices = 16;

    // How a slice is laid over those behind it, as a layer in an image
    // editor is (the Layers panel, SliceLayers.h). Its opacity scales it
    // first, so 0 leaves what is behind as it was.
    // Dissolve draws each pixel of the slice whole or not at all, by a
    // pattern of noise, so that a slice at less opacity (or where its field
    // is faint) breaks up into grains instead of fading. The rest mix the
    // slice with what is behind it as GIMP's do, so over nothing (black)
    // most of them show nothing. The numbers are what is
    // saved, so a new mode goes at the end; sliceBlendOrder is the order a
    // menu lists them in, in GIMP's groups.
    enum class SliceBlend
    {
        normal = 0, add, screen, lighten, multiply, darken, subtract, dissolve,
        overlay, softLight, hardLight, dodge, burn, linearBurn, vividLight, pinLight, linearLight, hardMix,
        difference, exclusion, divide, grainExtract, grainMerge, hue, saturation, colour, luminosity
    };
    constexpr int numSliceBlends = 27;
    constexpr int sliceBlendOrder[numSliceBlends] = { 0, 7,   3, 2, 11, 1,   5, 4, 12, 13,   8, 9, 10, 14, 15, 16, 17,
                                                      18, 19, 6, 21, 22, 20,   23, 24, 25, 26 };

    // Whether a menu puts a line after this mode, ending its group.
    constexpr bool sliceBlendEndsGroup (int mode) noexcept { return mode == 7 || mode == 1 || mode == 13 || mode == 17 || mode == 20; }

    // Whether the mode has to see what is behind the slice (drawSlices
    // copies it): all but Normal and Dissolve, which are mixed as the
    // picture is seen, after its Brightness and Contrast.
    constexpr bool sliceBlendReadsBelow (int mode) noexcept { return mode != (int) SliceBlend::normal && mode != (int) SliceBlend::dissolve; }

    inline const char* sliceBlendName (int mode) noexcept
    {
        static const char* names[numSliceBlends] = { "Normal", "Add", "Screen", "Lighten only", "Multiply", "Darken only", "Subtract", "Dissolve",
                                                     "Overlay", "Soft light", "Hard light", "Dodge", "Burn", "Linear burn", "Vivid light",
                                                     "Pin light", "Linear light", "Hard mix", "Difference", "Exclusion", "Divide",
                                                     "Grain extract", "Grain merge", "Hue", "Saturation", "Colour", "Luminosity" };
        return names[std::clamp (mode, 0, numSliceBlends - 1)];
    }

    struct SliceStack
    {
        int count = 0;               // 0: off
        float centre = 0.0f;         // of the cuts, -1..1
        float range = 0.8f;          // how far either side of it they are spread, 0..1
        float gap = 1.0f;            // how far out the shown slices are, 1 being where they were cut
        float thickness = 0.0f;      // 0..1, of the even spacing
        float opacity = 0.5f;        // 0..1: how much a slice hides those behind it
        int axis = 0;                // 0 depth (z), 1 height (y), 2 width (x)
        bool even = false;           // shown evenly spaced, whatever depths they are cut at

        // Slice i's place in an even spread over -1..1.
        float evenPlace (int i) const noexcept
        {
            return count <= 1 ? 0.0f : -1.0f + 2.0f * (float) i / (float) (count - 1);
        }

        // Where slice i is cut, moved by hand by nudge from its even place.
        float cutAt (int i, float nudge) const noexcept
        {
            return std::clamp (centre + range * evenPlace (i) + nudge, -1.0f, 1.0f);
        }

        // Where slice i is shown, cut at cut.
        float shownAt (int i, float cut) const noexcept
        {
            return gap * (even ? evenPlace (i) : cut);
        }

        // Half the thickness of a slab, in the same fractions.
        float halfThickness() const noexcept
        {
            return thickness / (float) std::max (1, count);
        }

        // Half the thickness of slice i, own being its own (in the same
        // fractions, so 1 is a slab as deep as the whole block), or below 0
        // when it goes by Thickness with the rest.
        float halfThicknessOf (float own) const noexcept
        {
            return own < 0.0f ? halfThickness() : std::min (own, 1.0f);
        }

        // The slice's plane: its columns are where its right, its up and the
        // axis it is cut along point in the scene. Seen from the front, from
        // above, or from the right.
        Mat3 orientation() const noexcept
        {
            switch (axis)
            {
                case 1:  return { { 1.0f, 0.0f, 0.0f,   0.0f, 0.0f, -1.0f,   0.0f, 1.0f, 0.0f } };
                case 2:  return { { 0.0f, 0.0f, -1.0f,  0.0f, 1.0f, 0.0f,    1.0f, 0.0f, 0.0f } };
                default: return {};
            }
        }
    };

    // The stack the parameters say, get (index) giving a parameter's value.
    template <typename Get>
    SliceStack sliceStackOf (Get&& get)
    {
        SliceStack stack;
        stack.count = std::clamp ((int) std::lround (get (pSlices)), 0, maxSlices);
        stack.centre = get (pSliceCentre) * 0.01f;
        stack.range = get (pSliceRange) * 0.01f;
        stack.gap = get (pSliceGap) * 0.01f;
        stack.thickness = get (pSliceThickness) * 0.01f;
        stack.opacity = get (pSliceOpacity) * 0.01f;
        stack.axis = std::clamp ((int) get (pSliceAxis), 0, 2);
        stack.even = get (pSliceEven) > 0.5f;
        return stack;
    }
}
