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
