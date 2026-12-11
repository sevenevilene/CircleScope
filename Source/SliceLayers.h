#pragma once

#include "PluginProcessor.h"

// The field's slices as layers, laid out like the Layers panel of an image
// editor (the Viewer has one under its controls). The front slice is at
// the top of the list, the back one at the bottom, as the topmost layer is.
//
//   Mode, Opacity   how the selected slice is laid over those behind it
//                   (scope::SliceBlend), and how much of it there is;
//                   in Dissolve, less of it is fewer of its pixels
//   Moment          frozen, the frame of the Field lock's loop it stands
//                   at (as its marker on the Viewer's timeline does)
//   the list        a row per slice: its eye shows or hides it, its lock
//                   keeps it from being moved (in the Slices strip) or
//                   changed, and its snowflake freezes its field where it
//                   is while the rest goes on moving (Field lock); click
//                   it again to let it go. A frozen slice keeps its
//                   moment in a saved recipe or session. Click a row to select it; the
//                   slice under the mouse is picked out on the screen
//   the buttons     show every slice, reset the selected one's layer, or
//                   every one's
//
// A slice that is hidden still shows its edge with Guides on, so that it
// can be found.
class SliceLayersPanel : public juce::Component,
                         private juce::Timer
{
public:
    explicit SliceLayersPanel (CircleScopeProcessor& p)
        : source (p.source), feed (p.feed)
    {
        title.setText ("Layers", juce::dontSendNotification);
        title.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        title.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.7f));
        addAndMakeVisible (title);

        for (const int m : scope::sliceBlendOrder)
        {
            mode.addItem (scope::sliceBlendName (m), m + 1);
            if (scope::sliceBlendEndsGroup (m))
                mode.addSeparator();   // grouped as GIMP's are
        }
        mode.setTooltip ("How the selected slice is laid over the slices behind it");
        mode.onChange = [this]
        {
            if (editable())
                source.sliceBlend[selected].store (mode.getSelectedId() - 1);
            repaint();
        };
        addAndMakeVisible (mode);

        opacity.setSliderStyle (juce::Slider::LinearBar);
        opacity.setRange (0.0, 100.0, 0.1);
        opacity.setTextValueSuffix (" %");
        opacity.setNumDecimalPlacesToDisplay (1);
        opacity.setTooltip ("How much of the selected slice there is: 0 leaves what is behind it as it was");
        opacity.setColour (juce::Slider::trackColourId, juce::Colour (0xff7f77dd).withAlpha (0.55f));
        opacity.onValueChange = [this]
        {
            if (editable())
                source.sliceAlpha[selected].store ((float) opacity.getValue() * 0.01f);
            repaint();
        };
        addAndMakeVisible (opacity);

        moment.setSliderStyle (juce::Slider::LinearBar);
        moment.setRange (0.0, 1.0, 1.0);
        moment.setTooltip ("Frozen: the frame the selected slice stands at, in the Field lock's loop. Freeze it with its snowflake first");
        moment.setColour (juce::Slider::trackColourId, juce::Colour (0xff8fd3ff).withAlpha (0.45f));
        moment.textFromValueFunction = [this] (double v)
        {
            if (! moment.isEnabled())
            {
                const bool frozen = selected >= 0 && selected < count && source.sliceFrozen[selected].load();
                return juce::String (loop <= 0.0 ? "Nothing moves" : frozen ? "Locked" : "Not frozen");
            }
            return "frame " + juce::String ((int) v + 1) + "   " + juce::String (v / framesPerSecond, 2) + " s";
        };
        moment.onValueChange = [this]
        {
            if (editable() && source.sliceFrozen[selected].load())
                source.sliceFrozenAt[selected].store (moment.getValue() / framesPerSecond);
            repaint();
        };
        addAndMakeVisible (moment);

        for (auto* label : { &modeLabel, &opacityLabel, &momentLabel })
        {
            label->setFont (juce::FontOptions (12.0f));
            label->setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.55f));
            addAndMakeVisible (*label);
        }

        auto button = [this] (juce::TextButton& b, const juce::String& tip, std::function<void()> action)
        {
            b.setTooltip (tip);
            b.onClick = std::move (action);
            b.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff1c1c22));
            addAndMakeVisible (b);
        };
        button (showAllButton, "Show every slice", [this]
        {
            for (auto& hidden : source.sliceHidden)
                hidden.store (false);
            repaint();
        });
        button (resetButton, "Put the selected slice's layer back: Normal, 100 %, shown, unlocked, not frozen", [this]
        {
            if (selected >= 0)
                source.resetSliceLayer (selected);
            pull();
        });
        button (resetAllButton, "Put every slice's layer back", [this]
        {
            for (int i = 0; i < ScopeSource::maxSliceNudges; ++i)
                source.resetSliceLayer (i);
            pull();
        });

        startTimerHz (10);
        timerCallback();
    }

    ~SliceLayersPanel() override
    {
        if (picked >= 0)
            source.sliceSelected.store (-1);
    }

    // Called when the panel would like another height: it grows with the slices.
    std::function<void()> onHeightChanged;

    int getPreferredHeight() const
    {
        return count == 0 ? topHeight + 26 : topHeight + headerHeight + juce::jmin (count, 8) * rowHeight + bottomHeight;
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (juce::Colours::white.withAlpha (0.08f));
        g.fillRect (0, 0, getWidth(), 1);

        if (count == 0)
        {
            g.setColour (juce::Colours::white.withAlpha (0.4f));
            g.setFont (12.0f);
            g.drawText ("No slices: turn Slices up to lay them out here", list.toNearestInt().reduced (10, 0), juce::Justification::centredLeft);
            return;
        }

        // The header: an eye, a lock, a snowflake, and the names.
        auto header = list.withHeight ((float) headerHeight).translated (0.0f, (float) -headerHeight);
        g.setColour (juce::Colour (0xff1a1a20));
        g.fillRect (header);
        g.setColour (juce::Colours::white.withAlpha (0.55f));
        drawEye (g, cellOf (header, 0), true);
        drawLock (g, cellOf (header, 1), true);
        drawFrost (g, cellOf (header, 2));
        g.setFont (11.0f);
        g.drawText ("slice", header.withTrimmedLeft (textLeft + 34.0f), juce::Justification::centredLeft);
        g.drawText ("cut at", header.withTrimmedRight (8.0f), juce::Justification::centredRight);

        // The rows, front to back.
        g.setColour (juce::Colour (0xff141418));
        g.fillRect (list);
        const auto stack = current();
        const int first = juce::jlimit (0, juce::jmax (0, count - shownRows()), scroll);
        for (int r = 0; r < shownRows(); ++r)
        {
            const int i = sliceAtRow (first + r);
            if (i < 0)
                break;

            const auto row = rowBounds (r);
            const bool hidden = source.sliceHidden[i].load(), locked = source.sliceLocked[i].load(), frozen = source.sliceFrozen[i].load();
            if (i == selected)
            {
                g.setColour (juce::Colour (0xff7f77dd).withAlpha (0.35f));
                g.fillRect (row);
            }
            else if (i == hoverRow)
            {
                g.setColour (juce::Colours::white.withAlpha (0.05f));
                g.fillRect (row);
            }
            g.setColour (juce::Colours::white.withAlpha (0.06f));
            g.fillRect (row.getX(), row.getBottom() - 1.0f, row.getWidth(), 1.0f);

            g.setColour (juce::Colours::white.withAlpha (hidden ? 0.2f : 0.8f));
            drawEye (g, cellOf (row, 0), ! hidden);
            g.setColour (juce::Colours::white.withAlpha (locked ? 0.8f : 0.15f));
            drawLock (g, cellOf (row, 1), locked);
            g.setColour (frozen ? juce::Colour (0xff8fd3ff) : juce::Colours::white.withAlpha (0.15f));
            drawFrost (g, cellOf (row, 2));

            // Where it is cut in the block, back at the left, as a thumbnail.
            const float cut = stack.cutAt (i, source.sliceNudge[i].load());
            auto thumb = row.withTrimmedLeft (textLeft + 4.0f).withWidth (24.0f).reduced (0.0f, 6.0f);
            g.setColour (juce::Colour (0xff0d0d10));
            g.fillRect (thumb);
            g.setColour (juce::Colour (0xff7f77dd).withAlpha (hidden ? 0.3f : 0.4f + 0.6f * source.sliceAlpha[i].load()));
            g.fillRect (thumb.getX() + (cut + 1.0f) * 0.5f * (thumb.getWidth() - 3.0f), thumb.getY(), 3.0f, thumb.getHeight());
            g.setColour (juce::Colours::white.withAlpha (0.12f));
            g.drawRect (thumb, 1.0f);

            auto text = row.withTrimmedLeft (textLeft + 34.0f).withTrimmedRight (8.0f);
            g.setColour (juce::Colours::white.withAlpha (hidden ? 0.35f : 0.85f));
            g.setFont (12.0f);
            g.drawText ("Slice " + juce::String (i + 1), text, juce::Justification::centredLeft);

            juce::String detail;
            const int blend = source.sliceBlend[i].load();
            const int percent = juce::roundToInt (source.sliceAlpha[i].load() * 100.0f);
            if (frozen)
            {
                const double at = source.sliceFrozenAt[i].load();
                detail << (at >= 0.0 ? "frozen at " + juce::String (at, 2) + " s  " : juce::String ("frozen  "));
            }
            if (blend != 0)
                detail << scope::sliceBlendName (blend) << "  ";
            if (percent != 100)
                detail << percent << " %  ";
            detail << juce::String (cut, 2);
            g.setColour (juce::Colours::white.withAlpha (0.45f));
            g.setFont (11.0f);
            g.drawText (detail, text, juce::Justification::centredRight);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (8, 0);
        area.removeFromTop (6);
        title.setBounds (area.removeFromTop (18).withTrimmedLeft (-4));
        area.removeFromTop (4);
        auto line = area.removeFromTop (24);
        modeLabel.setBounds (line.removeFromLeft (56));
        mode.setBounds (line);
        area.removeFromTop (4);
        line = area.removeFromTop (22);
        opacityLabel.setBounds (line.removeFromLeft (56));
        opacity.setBounds (line);
        area.removeFromTop (4);
        line = area.removeFromTop (22);
        momentLabel.setBounds (line.removeFromLeft (56));
        moment.setBounds (line);
        area.removeFromTop (6);   // topHeight, all told

        if (count > 0)
        {
            area.removeFromTop (headerHeight);
            auto bottom = area.removeFromBottom (bottomHeight).reduced (0, 4);
            const int third = (bottom.getWidth() - 12) / 3;
            showAllButton.setBounds (bottom.removeFromLeft (third));
            bottom.removeFromLeft (6);
            resetButton.setBounds (bottom.removeFromLeft (third));
            bottom.removeFromLeft (6);
            resetAllButton.setBounds (bottom);
        }
        list = area.toFloat();
        for (auto* b : { &showAllButton, &resetButton, &resetAllButton })
            b->setVisible (count > 0);
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const int i = sliceAt (e.position);
        if (i != hoverRow)
        {
            hoverRow = i;
            repaint();
        }
        pick (i >= 0 ? i : -1);
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        hoverRow = -1;
        pick (-1);
        repaint();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int i = sliceAt (e.position);
        if (i < 0)
            return;

        const auto row = rowBounds (rowOf (e.position));
        if (cellOf (row, 0).contains (e.position))
        {
            // Dragging down the eyes sets every one passed over the same way, as GIMP does.
            source.sliceHidden[i].store (! source.sliceHidden[i].load());
            dragColumn = 0;
            dragValue = source.sliceHidden[i].load();
        }
        else if (cellOf (row, 1).contains (e.position))
        {
            source.sliceLocked[i].store (! source.sliceLocked[i].load());
            dragColumn = 1;
            dragValue = source.sliceLocked[i].load();
        }
        else if (cellOf (row, 2).contains (e.position))
        {
            source.freezeSlice (i, ! source.sliceFrozen[i].load());
            dragColumn = 2;
            dragValue = source.sliceFrozen[i].load();
        }
        else
            select (i);
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragColumn < 0)
            return;
        if (const int i = sliceAt ({ list.getX() + 1.0f, e.position.y }); i >= 0)
        {
            if (dragColumn == 2)
            {
                if (source.sliceFrozen[i].load() != dragValue)
                    source.freezeSlice (i, dragValue);
            }
            else
                (dragColumn == 0 ? source.sliceHidden : source.sliceLocked)[i].store (dragValue);
            pull();
        }
    }

    void mouseUp (const juce::MouseEvent&) override { dragColumn = -1; }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (count <= shownRows() || ! list.contains (e.position))
            return Component::mouseWheelMove (e, wheel);
        scroll = juce::jlimit (0, count - shownRows(), scroll - (wheel.deltaY > 0 ? 1 : wheel.deltaY < 0 ? -1 : 0));
        repaint();
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (count == 0)
            return false;
        // Up is towards the front, the top of the list.
        if (key.isKeyCode (juce::KeyPress::upKey))   { select (juce::jmin (count - 1, selected + 1)); return true; }
        if (key.isKeyCode (juce::KeyPress::downKey)) { select (juce::jmax (0, selected - 1)); return true; }
        return false;
    }

private:
    static constexpr double framesPerSecond = 60.0;   // as the timeline's (Timeline.h)
    static constexpr int topHeight = 110, headerHeight = 24, rowHeight = 28, bottomHeight = 32;
    static constexpr float cellWidth = 30.0f, textLeft = 3.0f * cellWidth;

    scope::SliceStack current() const { return scope::sliceStackOf ([this] (int index) { return source.get (index); }); }

    bool editable() const { return ! pulling && selected >= 0 && selected < count && ! source.sliceLocked[selected].load(); }

    int shownRows() const { return juce::jmax (0, juce::jmin (count, (int) (list.getHeight() / (float) rowHeight))); }
    juce::Rectangle<float> rowBounds (int r) const { return { list.getX(), list.getY() + (float) (r * rowHeight), list.getWidth(), (float) rowHeight }; }
    static juce::Rectangle<float> cellOf (juce::Rectangle<float> row, int column)
    {
        return { row.getX() + (float) column * cellWidth, row.getY(), cellWidth, row.getHeight() };
    }

    // The slice at a row of the whole list (the front one first), or -1.
    int sliceAtRow (int row) const { return row >= 0 && row < count ? count - 1 - row : -1; }
    int rowOf (juce::Point<float> p) const { return (int) std::floor ((p.y - list.getY()) / (float) rowHeight); }

    int sliceAt (juce::Point<float> p) const
    {
        if (! list.contains (p))
            return -1;
        const int r = rowOf (p);
        return r < shownRows() ? sliceAtRow (r + juce::jlimit (0, juce::jmax (0, count - shownRows()), scroll)) : -1;
    }

    void select (int i)
    {
        selected = i;
        pull();
        grabKeyboardFocus();
    }

    // The slice under the mouse, picked out on the screen.
    void pick (int i)
    {
        if (i == picked)
            return;
        picked = i;
        source.sliceSelected.store (i);
    }

    // The controls from the selected slice's layer.
    void pull()
    {
        const juce::ScopedValueSetter<bool> quiet (pulling, true);
        const bool there = selected >= 0 && selected < count;
        const bool locked = there && source.sliceLocked[selected].load();
        mode.setSelectedId (there ? source.sliceBlend[selected].load() + 1 : 0, juce::dontSendNotification);
        opacity.setValue (there ? source.sliceAlpha[selected].load() * 100.0 : 100.0, juce::dontSendNotification);
        for (juce::Component* c : { (juce::Component*) &mode, (juce::Component*) &opacity, (juce::Component*) &modeLabel, (juce::Component*) &opacityLabel })
            c->setEnabled (there && ! locked);

        // The moment: frames of the loop, the frozen slice's place in it.
        const int frames = loop > 0.0 ? juce::jmax (1, (int) std::ceil (loop * framesPerSecond - 1.0e-6)) : 0;
        const double at = there ? source.sliceFrozenAt[selected].load() : -1.0;
        const bool canMove = there && ! locked && frames > 0 && source.sliceFrozen[selected].load() && at >= 0.0;
        moment.setRange (0.0, (double) juce::jmax (1, frames - 1), 1.0);
        moment.setValue (canMove ? std::floor (std::fmod (at, loop) * framesPerSecond + 1.0e-6) : 0.0, juce::dontSendNotification);
        moment.setEnabled (canMove);
        momentLabel.setEnabled (canMove);
        moment.updateText();
        mode.setTextWhenNothingSelected (there ? "" : count == 0 ? "No slices" : "Select a slice");
        resetButton.setEnabled (there);
        repaint();
    }

    void timerCallback() override
    {
        // The loop's length as the analyser last found it, taken only when it really changes.
        double found = 0.0;
        if (const auto frame = feed.getLatest())
            found = frame->loopSeconds;
        if (found <= 0.0 ? loop > 0.0 : std::abs (found - loop) > 0.01 * loop)
            loop = found;

        const int now = current().count;
        if (now != count)
        {
            count = now;
            if (selected >= count)
                selected = count - 1;
            if (selected < 0 && count > 0)
                selected = count - 1;
            scroll = juce::jlimit (0, juce::jmax (0, count - 8), scroll);
            pull();
            resized();
            if (onHeightChanged)
                onHeightChanged();
        }
        else if (isShowing())
        {
            pull();   // the layer may have been changed elsewhere (a recipe loaded)
        }
    }

    static void drawEye (juce::Graphics& g, juce::Rectangle<float> cell, bool open)
    {
        const auto c = cell.getCentre();
        juce::Path eye;
        eye.startNewSubPath (c.x - 7.0f, c.y);
        eye.quadraticTo (c.x, c.y - 6.5f, c.x + 7.0f, c.y);
        eye.quadraticTo (c.x, c.y + 6.5f, c.x - 7.0f, c.y);
        eye.closeSubPath();
        if (open)
        {
            g.strokePath (eye, juce::PathStrokeType (1.3f));
            g.fillEllipse (c.x - 2.2f, c.y - 2.2f, 4.4f, 4.4f);
        }
        else
        {
            g.strokePath (eye, juce::PathStrokeType (1.0f));
            g.drawLine (c.x - 6.0f, c.y + 5.0f, c.x + 6.0f, c.y - 5.0f, 1.2f);
        }
    }

    // A snowflake: three strokes through the middle, each with a tick at either end.
    static void drawFrost (juce::Graphics& g, juce::Rectangle<float> cell)
    {
        const auto c = cell.getCentre();
        for (int k = 0; k < 3; ++k)
        {
            const float a = juce::MathConstants<float>::pi * (0.5f + (float) k / 3.0f);
            const juce::Point<float> d { std::cos (a), std::sin (a) };
            g.drawLine ({ c - d * 6.5f, c + d * 6.5f }, 1.2f);
            for (const float end : { -1.0f, 1.0f })
            {
                const auto tip = c + d * (4.5f * end);
                const juce::Point<float> side { -d.y, d.x };
                g.drawLine ({ tip, tip + (d * end + side) * 2.0f }, 1.0f);
                g.drawLine ({ tip, tip + (d * end - side) * 2.0f }, 1.0f);
            }
        }
    }

    static void drawLock (juce::Graphics& g, juce::Rectangle<float> cell, bool closed)
    {
        const auto c = cell.getCentre();
        g.fillRoundedRectangle (c.x - 5.0f, c.y - 1.0f, 10.0f, 7.5f, 1.5f);
        juce::Path shackle;
        const float right = closed ? c.x + 3.0f : c.x + 7.0f;
        shackle.startNewSubPath (c.x - 3.0f, c.y - 1.0f);
        shackle.lineTo (c.x - 3.0f, c.y - 3.5f);
        shackle.quadraticTo (c.x - 3.0f, c.y - 7.0f, (c.x - 3.0f + right) * 0.5f, c.y - 7.0f);
        shackle.quadraticTo (right, c.y - 7.0f, right, c.y - 3.5f);
        if (closed)
            shackle.lineTo (right, c.y - 1.0f);
        g.strokePath (shackle, juce::PathStrokeType (1.4f));
    }

    ScopeSource& source;
    const scope::CurveFeed& feed;
    double loop = 0.0;          // seconds the Field lock's picture takes to come round
    juce::Label title, modeLabel { {}, "Mode" }, opacityLabel { {}, "Opacity" }, momentLabel { {}, "Moment" };
    juce::ComboBox mode;
    juce::Slider opacity { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };
    juce::Slider moment { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };
    juce::TextButton showAllButton { "Show all" }, resetButton { "Reset" }, resetAllButton { "Reset all" };

    juce::Rectangle<float> list;
    int count = -1, selected = -1, hoverRow = -1, picked = -1, scroll = 0;
    int dragColumn = -1;
    bool dragValue = false, pulling = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SliceLayersPanel)
};
