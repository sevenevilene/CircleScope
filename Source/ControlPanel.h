#pragma once

#include "PluginProcessor.h"
#include "ColourScaleEditor.h"

// Where a curve over distance is drawn: distance from the instance's
// position runs to the right, and the line says what belongs at which
// distance. Drag to draw it. There are three: the Field EQ's, with pitch
// upward, the field's fade, with how strong the field is upward, and that
// of what is seen, with how visible a point is upward and how strongly the
// wave swings there across.
class FieldCurveEditor : public juce::Component,
                         public juce::SettableTooltipClient
{
public:
    // The curve's fieldCurvePoints values, how many lines divide its
    // height, and what is written in its corners.
    FieldCurveEditor (std::atomic<float>* valuesToEdit, int gridLines, juce::String topLeftText, juce::String bottomLeftText, juce::String bottomRightText)
        : values (valuesToEdit), divisions (gridLines), topLeft (std::move (topLeftText)), bottomLeft (std::move (bottomLeftText)), bottomRight (std::move (bottomRightText)) {}

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        const float dim = isEnabled() ? 1.0f : 0.4f;
        g.setColour (juce::Colour (0xff0d0d10));
        g.fillRoundedRectangle (area, 4.0f);

        g.setColour (juce::Colours::white.withAlpha (0.07f * dim));
        for (int line = 1; line < divisions; ++line)
            g.fillRect (area.getX(), area.getBottom() - area.getHeight() * (float) line / (float) divisions, area.getWidth(), 1.0f);

        juce::Path line;
        for (int i = 0; i < scope::fieldCurvePoints; ++i)
        {
            const auto p = pointFor (i);
            if (i == 0)
                line.startNewSubPath (p);
            else
                line.lineTo (p);
        }
        g.setColour (juce::Colour (0xff7f77dd).withAlpha (dim));
        g.strokePath (line, juce::PathStrokeType (2.0f));

        g.setColour (juce::Colours::white.withAlpha (0.4f * dim));
        g.setFont (11.0f);
        const auto text = getLocalBounds().reduced (5, 2);
        g.drawText (topLeft, text, juce::Justification::topLeft);
        g.drawText (bottomLeft, text, juce::Justification::bottomLeft);
        g.drawText (bottomRight, text, juce::Justification::bottomRight);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        lastIndex = -1;
        mouseDrag (e);
    }

    // Sets the point under the mouse, and the ones it passed over since the last time.
    void mouseDrag (const juce::MouseEvent& e) override
    {
        const int last = scope::fieldCurvePoints - 1;
        const int index = juce::jlimit (0, last, juce::roundToInt ((float) e.x / (float) juce::jmax (1, getWidth()) * (float) last));
        const float value = juce::jlimit (0.0f, 1.0f, 1.0f - (float) e.y / (float) juce::jmax (1, getHeight()));

        if (lastIndex < 0 || lastIndex == index)
        {
            values[index].store (value);
        }
        else
        {
            const int step = index > lastIndex ? 1 : -1;
            for (int i = lastIndex + step; i != index + step; i += step)
            {
                const float t = (float) (i - lastIndex) / (float) (index - lastIndex);
                values[i].store (lastValue + (value - lastValue) * t);
            }
        }

        lastIndex = index;
        lastValue = value;
        repaint();
    }

private:
    juce::Point<float> pointFor (int i) const
    {
        return { (float) getWidth() * (float) i / (float) (scope::fieldCurvePoints - 1),
                 (float) getHeight() * (1.0f - values[i].load()) };
    }

    std::atomic<float>* values;
    int divisions;
    juce::String topLeft, bottomLeft, bottomRight;
    int lastIndex = -1;
    float lastValue = 0.0f;
};

// The field's slices (Slices.h), from the back of the block at the left
// to its front at the right. Above the middle is where each slice is cut,
// below it where it is shown, and a line joins the two. Drag a slice to
// cut it somewhere else; double-click it to put it back in its even
// place. Drag anywhere else to move them all (Slice centre), and
// double-click there to put every one back. The slice under the mouse is
// picked out on the screen too.
//
// Each slice is as wide as the slab of the block it holds (Slices.h):
// drag its left or right edge (the cursor turns to a left-right arrow) to
// make it thicker or thinner, down to a flat cut. Until an edge is dragged
// a slice goes by Thickness, with the rest; double-click an edge to put
// it back to that. A slice locked in the Viewer's Layers panel stays put.
class SliceEditor : public juce::Component,
                    public juce::SettableTooltipClient,
                    private juce::Timer
{
public:
    explicit SliceEditor (CircleScopeProcessor& p)
        : source (p.source), centre (p.apvts.getParameter ("slicecentre"))
    {
        startTimerHz (20);
    }

    ~SliceEditor() override { source.sliceSelected.store (-1); }

    void paint (juce::Graphics& g) override
    {
        const auto stack = current();
        const auto area = getLocalBounds().toFloat();
        const float mid = area.getCentreY();
        g.setColour (juce::Colour (0xff0d0d10));
        g.fillRoundedRectangle (area, 4.0f);

        // The block, and the range the slices are spread over.
        g.setColour (juce::Colours::white.withAlpha (0.07f));
        g.fillRect (xOf (-1.0f), mid, xOf (1.0f) - xOf (-1.0f), 1.0f);
        g.setColour (juce::Colour (0xff7f77dd).withAlpha (0.12f));
        const float from = xOf (juce::jlimit (-1.0f, 1.0f, stack.centre - stack.range));
        const float to = xOf (juce::jlimit (-1.0f, 1.0f, stack.centre + stack.range));
        g.fillRect (from, area.getY() + 3.0f, juce::jmax (1.0f, to - from), mid - area.getY() - 6.0f);

        // What is shown may be spread past the block: that half is scaled to fit.
        float furthest = 1.0f;
        for (int i = 0; i < stack.count; ++i)
            furthest = juce::jmax (furthest, std::abs (stack.shownAt (i, cutOf (stack, i))));

        g.setFont (11.0f);
        for (int i = 0; i < stack.count; ++i)
        {
            const float cut = cutOf (stack, i), shown = stack.shownAt (i, cut) / furthest;
            const bool picked = i == hover || i == dragging;
            const auto colour = picked ? juce::Colour (0xffb0aaff) : juce::Colour (0xff7f77dd);
            g.setColour (colour.withAlpha (0.45f));
            g.drawLine (xOf (cut), mid - 4.0f, xOf (shown), area.getBottom() - 6.0f, 1.0f);
            g.setColour (colour);
            g.fillRect (xOf (shown) - 1.0f, area.getBottom() - 10.0f, 2.0f, 8.0f);

            // The slab it holds, its edges to drag, and its handle.
            const auto [left, right] = edgesOf (stack, i);
            const juce::Rectangle<float> slab (left, area.getY() + 4.0f, right - left, mid - area.getY() - 6.0f);
            const bool own = source.sliceThickness[i].load() >= 0.0f;
            g.setColour (colour.withAlpha (0.18f));
            g.fillRoundedRectangle (slab, 2.0f);
            const bool edgePicked = i == hoverEdge || (i == dragging && resizing);
            g.setColour (colour.withAlpha (edgePicked ? 1.0f : own ? 0.75f : 0.4f));
            g.fillRect (slab.getX(), slab.getY(), 2.0f, slab.getHeight());
            g.fillRect (slab.getRight() - 2.0f, slab.getY(), 2.0f, slab.getHeight());
            g.setColour (colour);
            g.fillRoundedRectangle (xOf (cut) - 6.0f, area.getY() + 6.0f, 12.0f, mid - area.getY() - 10.0f, 2.0f);
            g.setColour (juce::Colours::black);
            g.drawText (juce::String (i + 1), juce::Rectangle<float> (xOf (cut) - 8.0f, area.getY() + 6.0f, 16.0f, mid - area.getY() - 10.0f),
                        juce::Justification::centred);
        }

        g.setColour (juce::Colours::white.withAlpha (0.4f));
        const auto text = getLocalBounds().reduced (5, 2);
        g.drawText (stack.count == 0 ? juce::String ("Slices: turn them up") : juce::String ("cut at"), text, juce::Justification::topLeft);
        g.drawText ("shown at" + (furthest > 1.001f ? " (x" + juce::String (furthest, 1) + ")" : juce::String()), text, juce::Justification::bottomLeft);
        if (stack.count == 0 || getWidth() >= 480)   // narrow, the handles need the room
            g.drawText ("back  to  front", text, juce::Justification::topRight);
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const auto hit = hitAt (e.position.x);
        hoverEdge = hit.edge ? hit.index : -1;
        setMouseCursor (hit.edge ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
        pick (hit.index);
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        if (dragging < 0)
        {
            hoverEdge = -1;
            pick (-1);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto hit = hitAt (e.position.x);
        if (hit.index >= 0 && source.sliceLocked[hit.index].load())
            return;   // locked in the Layers panel
        dragging = hit.index;
        resizing = hit.edge;
        pick (dragging);
        if (dragging < 0 && centre != nullptr)
        {
            movingAll = true;
            startCentre = current().centre;
            centre->beginChangeGesture();
        }
        mouseDrag (e);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        const auto stack = current();
        if (dragging >= 0 && dragging < stack.count && resizing)
        {
            // As far from the slice's middle as the edge is dragged; within
            // its handle, a flat cut.
            const float cut = cutOf (stack, dragging);
            const float away = std::abs (e.position.x - xOf (cut));
            const float half = away <= handleHalf ? 0.0f : juce::jmin (1.0f, std::abs (placeOf (e.position.x) - cut));
            source.sliceThickness[dragging].store (half);
        }
        else if (dragging >= 0 && dragging < stack.count)
        {
            const float at = juce::jlimit (-1.0f, 1.0f, placeOf (e.position.x));
            source.sliceNudge[dragging].store (juce::jlimit (-2.0f, 2.0f, at - (stack.centre + stack.range * stack.evenPlace (dragging))));
        }
        else if (movingAll)
        {
            const float moved = placeOf (e.position.x) - placeOf (e.mouseDownPosition.x);
            centre->setValueNotifyingHost (centre->convertTo0to1 (juce::jlimit (-100.0f, 100.0f, (startCentre + moved) * 100.0f)));
        }
        repaint();
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (movingAll)
            centre->endChangeGesture();
        movingAll = false;
        resizing = false;
        dragging = -1;
        if (contains (e.getPosition()))
            mouseMove (e);
        else
            pick (-1);
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const auto hit = hitAt (e.position.x);
        if (hit.index >= 0 && source.sliceLocked[hit.index].load())
            return;
        if (hit.edge)
        {
            source.sliceThickness[hit.index].store (-1.0f);
            repaint();
            return;
        }
        const int i = hit.index;
        for (int k = 0; k < ScopeSource::maxSliceNudges; ++k)
            if ((i < 0 || k == i) && ! source.sliceLocked[k].load())
                source.sliceNudge[k].store (0.0f);
        repaint();
    }

private:
    scope::SliceStack current() const { return scope::sliceStackOf ([this] (int index) { return source.get (index); }); }
    float cutOf (const scope::SliceStack& stack, int i) const { return stack.cutAt (i, source.sliceNudge[i].load()); }

    float xOf (float place) const { return 24.0f + (place + 1.0f) * 0.5f * ((float) getWidth() - 48.0f); }
    float placeOf (float x) const { return (x - 24.0f) / juce::jmax (1.0f, (float) getWidth() - 48.0f) * 2.0f - 1.0f; }

    static constexpr float handleHalf = 6.0f;   // half a handle's width

    // Where slice i's slab begins and ends on the strip: never inside its handle.
    std::pair<float, float> edgesOf (const scope::SliceStack& stack, int i) const
    {
        const float cut = cutOf (stack, i), half = stack.halfThicknessOf (source.sliceThickness[i].load());
        const float centreX = xOf (cut);
        return { juce::jmin (xOf (cut - half), centreX - handleHalf), juce::jmax (xOf (cut + half), centreX + handleHalf) };
    }

    // What is at x: a slice's handle, nearest first, or failing that the
    // edge of a slice's slab, to drag (edge); index -1 if neither.
    struct Hit { int index = -1; bool edge = false; };

    Hit hitAt (float x) const
    {
        const auto stack = current();
        Hit best;
        float bestAway = handleHalf - 1.0f;
        for (int i = 0; i < stack.count; ++i)
            if (const float away = std::abs (xOf (cutOf (stack, i)) - x); away < bestAway)
            {
                best = { i, false };
                bestAway = away;
            }
        if (best.index >= 0)
            return best;

        bestAway = 5.0f;
        for (int i = 0; i < stack.count; ++i)
        {
            const auto [left, right] = edgesOf (stack, i);
            for (const float edge : { left, right })
                if (const float away = std::abs (edge - x); away < bestAway)
                {
                    best = { i, true };
                    bestAway = away;
                }
        }
        return best;
    }

    void pick (int i)
    {
        hover = i;
        source.sliceSelected.store (i);
        repaint();
    }

    void timerCallback() override
    {
        if (isShowing())
            repaint();
    }

    ScopeSource& source;
    juce::RangedAudioParameter* centre;
    int hover = -1, hoverEdge = -1, dragging = -1;
    bool movingAll = false, resizing = false;
    float startCentre = 0.0f;
};

// All parameter controls, attached to the processor's parameters.
class ControlPanel : public juce::Component,
                     private juce::Timer
{
public:
    // trailing: optional component placed at the right end of the top row.
    // translucent: draw a dark see-through backing, for use over the scope.
    ControlPanel (CircleScopeProcessor& p, juce::Component* trailing, bool translucent)
        : processor (p), trailingComponent (trailing), isTranslucent (translucent)
    {
        modeBox.addItemList (juce::StringArray::fromTokens (scope::paramTable[scope::pMode].choices, "|", ""), 1);
        swingMotionBox.addItemList (juce::StringArray::fromTokens (scope::paramTable[scope::pSwingMotion].choices, "|", ""), 1);
        swingMotionBox.setTooltip ("Swing mode: the axis swings back and forth like a pendulum, or turns round and round");
        swingSyncButton.setTooltip ("Swing mode: one swing per Window length. Off: the Swing rate sets it");
        swingLabel.setText ("Swing", juce::dontSendNotification);
        planeBox.addItemList (juce::StringArray::fromTokens (scope::paramTable[scope::pPlane].choices, "|", ""), 1);
        planeBox.setTooltip ("The plane this instance draws on, in the 3D scene it shares with the other layers of its stream. XY faces you; YZ is the side wall and XZ the floor, so turn the view to see them");
        planeLabel.setText ("Plane", juce::dontSendNotification);
        sumButton.setTooltip ("Add other CircleScope instances in this session to this one's drawing: at every moment each gives a point on its own plane, and the sum of them is the point drawn. This instance then shows, and streams, the whole 3D drawing");
        sumButton.onClick = [this] { showSumMenu(); };
        fieldLockButton.setTooltip ("Field mode: take the picture at the same point of the wave every frame, like a stroboscope, so the dots pulse slowly (Field speed) instead of flickering");
        colourBox.addItemList ({ "Frequency hue", "Fixed" }, 1);
        layoutBox.addItemList (juce::StringArray::fromTokens (scope::paramTable[scope::pLayout].choices, "|", ""), 1);

        blendBox.addItemList (juce::StringArray::fromTokens (scope::paramTable[scope::pBlend].choices, "|", ""), 1);
        layerBox.addItemList (juce::StringArray::fromTokens (scope::paramTable[scope::pLayer].choices, "|", ""), 1);
        blendBox.setTooltip ("On a wall or cluster node: how this instance is combined with the layers under it");
        layerBox.setTooltip ("Stacking order among the instances on the same stream. 1 is the bottom layer");
        divideButton.setTooltip ("On a wall: split one picture over the cells of all the streams switched on here, instead of repeating it in each");
        invertButton.setTooltip ("Invert the colours of the whole picture, like a negative: black becomes white. On a wall or cluster node it inverts the cell if any of its layers has it on");
        blendLabel.setText ("Blend", juce::dontSendNotification);
        coloursLabel.setText ("Colours", juce::dontSendNotification);
        layerLabel.setText ("Layer", juce::dontSendNotification);
        streamLabel.setText ("Streams", juce::dontSendNotification);
        streamStatus.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.55f));

        for (int i = 0; i < net::maxStreams; ++i)
        {
            auto& button = streamButtons[(size_t) i];
            button.setButtonText (juce::String (i + 1));
            button.setClickingTogglesState (true);
            button.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff7f77dd));
            button.setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < net::maxStreams - 1 ? juce::Button::ConnectedOnRight : 0));
            button.setTooltip ("Send this instance to stream " + juce::String (i + 1)
                               + ". On a CircleScope Wall a stream is a cell; instances sharing one are layers");
            addAndMakeVisible (button);
        }

        for (juce::Component* c : std::initializer_list<juce::Component*> { &modeBox, &colourBox, &layoutBox, &guidesButton, &testButton, &invertButton,
                                                                            &swingLabel, &swingMotionBox, &swingSyncButton,
                                                                            &planeLabel, &planeBox, &sumButton, &fieldLockButton, &fieldVolumeButton, &fieldInterfereButton, &fieldShapeBox, &fieldEqButton, &fieldCurve, &fadeCurve, &showCurve, &coloursLabel, &colourScale,
                                                                            &sliceAxisBox, &sliceEvenButton, &saveSlicesButton, &sliceEditor,
                                                                            &blendLabel, &blendBox, &layerLabel, &layerBox,
                                                                            &streamLabel, &divideButton, &streamStatus })
            addAndMakeVisible (c);
        if (trailingComponent != nullptr)
            addAndMakeVisible (trailingComponent);

        const char* sectionNames[numSections] = { "DRAWING", "PICTURE", "SIGNAL", "PLANE AND COLOURS", "FIELD", "SLICES", "CAMERA", "STREAMS" };
        for (int i = 0; i < numSections; ++i)
        {
            auto& heading = headings[(size_t) i];
            heading.name = sectionNames[i];
            heading.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            heading.setColour (juce::Label::textColourId, juce::Colour (0xff9d97e8));
            heading.setMouseCursor (juce::MouseCursor::PointingHandCursor);
            heading.setTooltip ("Click to fold or unfold this group");
            heading.onClick = [this, i]
            {
                collapsed[(size_t) i] = ! collapsed[(size_t) i];
                headings[(size_t) i].show (collapsed[(size_t) i]);
                resized();
                if (onHeightChanged)
                    onHeightChanged();
                if (onFoldedChanged)
                    onFoldedChanged();
            };
            heading.show (false);
            addChildComponent (heading);
        }

        auto& apvts = p.apvts;
        auto setUp = [this, &apvts] (LabelledSlider& ls, const char* paramId, const char* name, const char* suffix)
        {
            ls.label.setText (name, juce::dontSendNotification);
            ls.slider.setSliderStyle (juce::Slider::LinearHorizontal);
            ls.slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 20);
            ls.slider.setTextValueSuffix (suffix);
            ls.attachment = std::make_unique<SliderAttachment> (apvts, paramId, ls.slider);
            addAndMakeVisible (ls.label);
            addAndMakeVisible (ls.slider);
        };

        setUp (window, "window", "Window", " ms");
        setUp (delay, "delay", "Delay", " ms");
        setUp (afterglow, "afterglow", "Afterglow", " ms");
        setUp (brightness, "brightness", "Brightness", " %");
        setUp (contrast, "contrast", "Contrast", " %");
        setUp (blur, "blur", "Blur", " px");
        setUp (lowCut, "lowcut", "Low cut", " Hz");
        setUp (highCut, "highcut", "High cut", " Hz");
        setUp (swingRate, "swingrate", "Rate", " Hz");
        setUp (planeRotX, "planerotx", "Turn X", " deg");
        setUp (planeRotY, "planeroty", "Turn Y", " deg");
        setUp (planeRotZ, "planerotz", "Turn Z", " deg");
        setUp (viewYaw, "viewyaw", "View yaw", " deg");
        setUp (viewPitch, "viewpitch", "View pitch", " deg");
        setUp (viewRoll, "viewroll", "View roll", " deg");
        setUp (posX, "posx", "Position X", "");
        setUp (posY, "posy", "Position Y", "");
        setUp (posZ, "posz", "Position Z", "");
        setUp (fieldFade, "fieldfade", "Field fade", " %");
        setUp (fieldSpeed, "fieldspeed", "Field speed", " %");
        setUp (fieldDensity, "fielddensity", "Density", " %");
        fieldDensity.slider.setTooltip ("Field mode, as a volume: how solid the dots are. Low, you see deep into the field; high, the nearest dots hide the ones behind");
        setUp (alpha, "alpha", "Alpha", " %");
        alpha.slider.setTooltip ("The alpha of the colours, in every mode. For curves and the field on its planes it is how much of their light is added; in the field as a volume it is how much a dot hides what is behind it, without making it dimmer");
        fieldShapeBox.addItemList (juce::StringArray::fromTokens (scope::paramTable[scope::pFieldShape].choices, "|", ""), 1);
        fieldShapeBox.setTooltip ("Field mode: Dots stand still and pulse, large for low notes and fine for high ones. Rings spread out from this instance's position, like ripples. Spectrogram is a flat picture on this instance's plane instead: time across, pitch up, bright where the sound is loud. Spectrum lays the sound out by pitch round this instance's position, 20 Hz at the centre and 20 kHz at the edge of the square: a tone is a circle, or the shell of a ball in the volume. Pitch dots are the dots, pulsing and all, sorted like that: only the large dots of low notes at the centre, finer ones further out, the finest at the edge of the square");
        setUp (fieldSpan, "fieldspan", "Span", " s");
        fieldSpan.slider.setTooltip ("Field mode, as a Spectrogram: how many seconds of sound the picture holds, from now at its right edge back to its left");
        setUp (fieldPolarity, "fieldpolarity", "Polarity", "");
        setUp (fieldSaturation, "fieldsaturation", "Saturation", " %");
        fieldPolarity.slider.setTooltip ("Field mode: what this instance's wave is multiplied by before it goes into the field. 1 is as it is, -1 turned over, 0 none of it. With Interfere on and two instances at the same place, 1 and 1 shows what is left of them in mono, 1 and -1 only where they differ");
        fieldPolarity.slider.setDoubleClickReturnValue (true, 1.0);
        fieldSaturation.slider.setTooltip ("Field mode: how pure the colours are. At 0 a colour goes over to its opposite through grey as the wave swings; at 100 it is the one or the other, and the gaps between are dark");
        fieldInterfereButton.setTooltip ("Field mode, with Sum with: add the instances' waves before they are coloured, so they strengthen each other or cancel. Off, each instance is coloured by itself and they are added as light");
        setUp (fieldFocus, "fieldfocus", "Focus", "");
        setUp (fieldAperture, "fieldaperture", "Aperture", " %");
        fieldFocus.slider.setTooltip ("Field mode, as a volume: the depth that is sharp when Aperture is open. 0 is the centre of the scene, positive is nearer to you, negative further away");
        fieldFocus.slider.setDoubleClickReturnValue (true, 0.0);
        fieldAperture.slider.setTooltip ("Field mode, as a volume: depth of field, like opening a camera's lens. What is at the Focus depth stays sharp, and the rest blurs more the further it is from there. 0 is everything sharp");
        setUp (fieldEqWidth, "fieldeqwidth", "EQ width", " oct");
        fieldEqWidth.slider.setTooltip ("Field EQ: how wide the range of pitch is that each distance lets through, in octaves. Narrow tunes in to one pitch's pattern; at 10 everything passes");
        fieldEqButton.setTooltip ("Field mode: let only a range of pitch into the field at each distance from this instance's position, by the curve drawn below. So low notes can sit in the centre and high ones outside, or the other way round");
        fieldCurve.setTooltip ("Field EQ: drag to draw which pitch belongs at which distance from this instance's position. Left is the centre, right is two plane units out and beyond; bottom is 20 Hz, top 20 kHz");
        fieldVolumeButton.setTooltip ("Field mode: show the field as a volume of spheres in space, looked through from the camera. Off: only where the planes cut it, which is lighter on the graphics card. Turn the view to see the depth");
        fieldSpeed.slider.setTooltip ("Field mode, locked: how fast the dots pulse, in percent of real time. At 1 % a 100 Hz tone pulses once a second; at 0 the picture stands still");
        for (auto* ls : { &posX, &posY, &posZ })
        {
            ls->slider.setTooltip ("Moves the centre of this instance's plane in the scene: x to the right, y up, z towards you. 1 is the edge of the picture's square. In Field mode it is the centre of this instance's field");
            ls->slider.setDoubleClickReturnValue (true, 0.0);
        }
        fieldFade.slider.setTooltip ("Field mode: how near to this instance's position its field ends. At 100 % it is gone at the edge of the picture's square. How it fades on the way there is the curve below");
        showCurve.setTooltip ("Field mode: drag to draw what in the field is seen. Left is where the wave is still (the gaps between the dots), right where it swings most (the middle of a dot); top is fully visible, bottom not at all. A rising line shows the dots. A falling line turns it inside out: the dots go and the still places between them show, like the sand on a Chladni plate");
        fadeCurve.setTooltip ("Field fade: drag to draw how strong the field is at each distance from this instance's position. Left is the centre, right is where Field fade says the field ends; top is all of it, bottom none");
        for (auto* ls : { &planeRotX, &planeRotY, &planeRotZ })
            ls->slider.setTooltip ("Turns this instance's plane about the scene's axis, on top of the Plane chosen");
        for (auto* ls : { &viewYaw, &viewPitch, &viewRoll })
            ls->slider.setTooltip ("Turns the whole drawing, summed planes and all. On a wall or cluster node, set it on one instance: the lowest layer that has turned its view sets it for all");
        for (auto* ls : { &planeRotX, &planeRotY, &planeRotZ, &viewYaw, &viewPitch, &viewRoll })
            ls->slider.setDoubleClickReturnValue (true, 0.0);

        setUp (slices, "slices", "Slices", "");
        slices.slider.setTooltip ("Field mode: show the field as a stack of flat slices cut through it, instead of as a volume or on the planes. 0 is off. Drag the slices in the strip below to cut each one at its own depth");
        setUp (sliceCentre, "slicecentre", "Centre", " %");
        sliceCentre.slider.setTooltip ("Slices: the depth the slices are spread about. 0 is the centre of the block, -100 its back and 100 its front");
        sliceCentre.slider.setDoubleClickReturnValue (true, 0.0);
        setUp (sliceRange, "slicerange", "Range", " %");
        sliceRange.slider.setTooltip ("Slices: how far either side of the centre they are spread. 100 % reaches the back and the front of the block; 0 cuts them all at one depth");
        setUp (sliceGap, "slicegap", "Gap", " %");
        sliceGap.slider.setTooltip ("Slices: where they are shown, apart from where they were cut. 100 % shows each where it was cut; more spreads them apart so you can see between them, less pushes them together, and 0 lays them all on one plane");
        sliceGap.slider.setDoubleClickReturnValue (true, 100.0);
        setUp (sliceThickness, "slicethickness", "Thickness", " %");
        sliceThickness.slider.setTooltip ("Slices: 0 is a flat cut. More makes each one a slab, the field averaged through that much depth; at 100 % the slabs of an even stack meet, so together they hold all of the block");
        setUp (sliceOpacity, "sliceopacity", "Opacity", " %");
        sliceOpacity.slider.setTooltip ("Slices: how much each hides the ones behind it where its field is solid. 0 adds them all up as light");
        sliceAxisBox.addItemList (juce::StringArray::fromTokens (scope::paramTable[scope::pSliceAxis].choices, "|", ""), 1);
        sliceAxisBox.setTooltip ("Slices: what they are cut along. Depth stacks them towards you, Height one above another like floors, Width side by side");
        sliceEvenButton.setTooltip ("Slices: show them evenly spaced, like sheets in a stack, whatever depths they were cut at");
        saveSlicesButton.setTooltip ("Save every slice as a PNG, with the field's colour and how solid it is as its alpha, and a stack.txt of where each was cut and shown, in Pictures/CircleScope (also X on the scope)");
        saveSlicesButton.onClick = [this] { if (onSaveSlices) onSaveSlices(); };
        sliceEditor.setTooltip ("Slices: the block from its back (left) to its front (right). Above, where each slice is cut: drag one to move it, double-click it to put it back. "
                                "Drag a slice's left or right edge to make the slab it holds thicker or thinner, double-click an edge to go by Thickness again. "
                                "Drag elsewhere to move them all, double-click there to put all back. Below, where each is shown");
        slices.slider.onValueChange = [this] { updateVisibility(); };
        sliceAxisAttachment = std::make_unique<ComboAttachment> (apvts, "sliceaxis", sliceAxisBox);
        sliceEvenAttachment = std::make_unique<ButtonAttachment> (apvts, "sliceeven", sliceEvenButton);

        modeAttachment = std::make_unique<ComboAttachment> (apvts, "mode", modeBox);
        planeAttachment = std::make_unique<ComboAttachment> (apvts, "plane", planeBox);
        colourAttachment = std::make_unique<ComboAttachment> (apvts, "colour", colourBox);
        layoutAttachment = std::make_unique<ComboAttachment> (apvts, "layout", layoutBox);
        swingMotionAttachment = std::make_unique<ComboAttachment> (apvts, "swingmotion", swingMotionBox);
        swingSyncAttachment = std::make_unique<ButtonAttachment> (apvts, "swingsync", swingSyncButton);
        fieldLockAttachment = std::make_unique<ButtonAttachment> (apvts, "fieldlock", fieldLockButton);
        fieldVolumeAttachment = std::make_unique<ButtonAttachment> (apvts, "fieldvolume", fieldVolumeButton);
        fieldInterfereAttachment = std::make_unique<ButtonAttachment> (apvts, "fieldinterfere", fieldInterfereButton);
        fieldShapeAttachment = std::make_unique<ComboAttachment> (apvts, "fieldshape", fieldShapeBox);
        fieldEqAttachment = std::make_unique<ButtonAttachment> (apvts, "fieldeq", fieldEqButton);
        blendAttachment = std::make_unique<ComboAttachment> (apvts, "blend", blendBox);
        layerAttachment = std::make_unique<ComboAttachment> (apvts, "layer", layerBox);
        divideAttachment = std::make_unique<ButtonAttachment> (apvts, "divide", divideButton);
        for (int i = 0; i < net::maxStreams; ++i)
            streamAttachments[(size_t) i] = std::make_unique<ButtonAttachment> (apvts, "netstream" + juce::String (i + 1),
                                                                                streamButtons[(size_t) i]);
        guidesAttachment = std::make_unique<ButtonAttachment> (apvts, "guides", guidesButton);
        testAttachment = std::make_unique<ButtonAttachment> (apvts, "test", testButton);
        invertAttachment = std::make_unique<ButtonAttachment> (apvts, "invert", invertButton);

        modeBox.onChange = [this] { updateVisibility(); };
        fieldEqButton.onClick = [this] { updateVisibility(); };
        fieldShapeBox.onChange = [this] { updateVisibility(); };
        updateVisibility();

        startTimerHz (8);
        timerCallback();
    }

    // The panel only shows what the mode in use has a use for, so its
    // height goes by the mode. onHeightChanged says when that changed.
    static constexpr int rowHeight = 30, curveHeight = 60;

    // One column, in sections with headings, for a side panel (CircleScope
    // Viewer); otherwise rows across, under the scope, as in the plugin.
    void setColumnLayout (bool shouldBeColumn)
    {
        column = shouldBeColumn;

        // The column scrolls: the wheel is for that, not for the slider
        // that happens to be under the pointer.
        for (auto* child : getChildren())
            if (auto* slider = dynamic_cast<juce::Slider*> (child))
                slider->setScrollWheelEnabled (! column);

        for (auto& heading : headings)
            heading.setVisible (false);   // the layout shows the ones it has
        resized();
        if (onHeightChanged)
            onHeightChanged();
    }

    // The folded sections, by heading. onFoldedChanged says when one was
    // folded or unfolded.
    juce::StringArray getFoldedSections() const
    {
        juce::StringArray names;
        for (int i = 0; i < numSections; ++i)
            if (collapsed[(size_t) i])
                names.add (headings[(size_t) i].name);
        return names;
    }

    void setFoldedSections (const juce::StringArray& names)
    {
        for (int i = 0; i < numSections; ++i)
        {
            collapsed[(size_t) i] = names.contains (headings[(size_t) i].name);
            headings[(size_t) i].show (collapsed[(size_t) i]);
        }
        resized();
        if (onHeightChanged)
            onHeightChanged();
    }

    std::function<void()> onFoldedChanged;

    // Keeps which sections are folded between runs, under key, in
    // ~/Library/Application Support/CircleScope Panel.settings: the Viewer's
    // column and the plugin's rows each have their own.
    void keepFoldingAs (const juce::String& key)
    {
        setFoldedSections (juce::StringArray::fromTokens (settings()->getValue (key), ",", {}));
        onFoldedChanged = [this, key]
        {
            auto file = settings();
            file->setValue (key, getFoldedSections().joinIntoString (","));
            file->saveIfNeeded();
        };
    }

    int getPreferredHeight() const
    {
        return const_cast<ControlPanel*> (this)->layOut (false);
    }

    std::function<void()> onHeightChanged;
    std::function<void()> onSaveSlices;   // the Save slices button

    void paint (juce::Graphics& g) override
    {
        if (isTranslucent)
        {
            g.setColour (juce::Colour (0xff09090b).withAlpha (0.78f));
            g.fillRoundedRectangle (getLocalBounds().toFloat(), 10.0f);
        }
        else
        {
            g.fillAll (juce::Colour (0xff09090b));
        }
    }

    void resized() override
    {
        layOut (true);
    }

private:
    static std::unique_ptr<juce::PropertiesFile> settings()
    {
        juce::PropertiesFile::Options options;
        options.applicationName = "CircleScope Panel";
        options.filenameSuffix = ".settings";
        options.osxLibrarySubFolder = "Application Support";
        return std::make_unique<juce::PropertiesFile> (options);
    }

    // The controls in sections, each under a heading that folds it away.
    // In the column every control has a row of its own, a label to its
    // left; across, as in the plugin, they go three to a row, or four in
    // a wide window. Gives the height it takes; with apply, puts the
    // controls there too.
    int layOut (bool apply)
    {
        const int gap = 6;
        const int left = column ? 12 : 10, width = juce::jmax (120, getWidth() - 2 * left);
        const int perRow = column ? 1 : (width >= 1300 ? 4 : 3);
        const int labelWidth = column ? 84 : 76;
        int y = column ? 4 : 2;
        int cellsUsed = 0;     // of the row being filled
        bool folded = false;   // the section being laid out is collapsed: its controls take no room

        auto place = [apply, &folded] (juce::Component& c, juce::Rectangle<int> r) { if (apply) c.setBounds (folded ? juce::Rectangle<int>() : r); };
        auto endRow = [&]
        {
            if (cellsUsed > 0)
                y += rowHeight;
            cellsUsed = 0;
        };
        // A row across the whole width, after the one being filled.
        auto row = [&] (int h)
        {
            endRow();
            if (folded)
                return juce::Rectangle<int>();
            const juce::Rectangle<int> r (left, y, width, h);
            y += h;
            return r.reduced (0, 3);
        };
        // The next cell of the row being filled.
        auto cell = [&]
        {
            if (folded)
                return juce::Rectangle<int>();
            if (cellsUsed == perRow)
                endRow();
            const int each = (width - (perRow - 1) * gap) / perRow;
            const juce::Rectangle<int> r (left + cellsUsed * (each + gap), y, each, rowHeight);
            ++cellsUsed;
            return r.reduced (0, 3);
        };
        auto heading = [&] (Section section, bool shown, juce::Component* atRight = nullptr)
        {
            auto& label = headings[(size_t) section];
            endRow();
            folded = false;
            if (apply)
                label.setVisible (shown);
            if (! shown)
                return;
            y += column ? 10 : 2;
            juce::Rectangle<int> r (left, y, width, column ? 18 : 14);
            if (atRight != nullptr)
                place (*atRight, r.removeFromRight (124).withSizeKeepingCentre (124, 20));
            place (label, r);
            y += column ? 22 : 14;
            folded = collapsed[(size_t) section];
        };
        auto slider = [&] (LabelledSlider& ls)
        {
            if (! ls.slider.isVisible())
                return;
            auto r = cell();
            place (ls.label, r.removeFromLeft (labelWidth));
            place (ls.slider, r);
        };
        auto whole = [&] (juce::Component& c)
        {
            if (c.isVisible())
                place (c, cell());
        };
        auto curve = [&] (juce::Component& c)
        {
            if (c.isVisible())
                place (c, row (curveHeight).reduced (column ? 0 : 4, 0));
        };
        auto labelled = [&] (juce::Label& label, juce::Component& c)
        {
            if (! c.isVisible())
                return;
            auto r = cell();
            place (label, r.removeFromLeft (labelWidth));
            place (c, r);
        };
        // A few side by side in one cell.
        auto across = [&] (std::initializer_list<juce::Component*> items)
        {
            int shown = 0;
            for (auto* c : items)
                shown += c->isVisible() ? 1 : 0;
            if (shown == 0)
                return;
            auto r = cell();
            const int each = juce::jmax (0, (r.getWidth() + gap) / shown - gap);
            for (auto* c : items)
                if (c->isVisible())
                {
                    place (*c, r.removeFromLeft (each));
                    r.removeFromLeft (gap);
                }
        };

        // In the column the trailing component has a row at the top; across,
        // it sits at the right end of the first heading.
        if (column && trailingComponent != nullptr)
            place (*trailingComponent, row (rowHeight));

        heading (drawingSection, true, column ? nullptr : trailingComponent);
        whole (modeBox);
        whole (colourBox);
        whole (layoutBox);
        across ({ &invertButton, &guidesButton, &testButton });

        heading (pictureSection, true);
        for (auto* ls : { &afterglow, &alpha, &brightness, &contrast, &blur })
            slider (*ls);
        labelled (blendLabel, blendBox);
        labelled (layerLabel, layerBox);

        heading (signalSection, true);
        for (auto* ls : { &window, &delay, &lowCut, &highCut })
            slider (*ls);
        labelled (swingLabel, swingMotionBox);
        slider (swingRate);
        whole (swingSyncButton);

        heading (planeSection, true);
        labelled (planeLabel, planeBox);
        for (auto* ls : { &planeRotX, &planeRotY, &planeRotZ, &posX, &posY, &posZ })
            slider (*ls);
        whole (sumButton);
        labelled (coloursLabel, colourScale);

        heading (fieldSection, showsField);
        if (showsField)
        {
            across ({ &fieldShapeBox, &fieldVolumeButton });
            for (auto* ls : { &fieldSpan, &fieldDensity, &fieldFade, &fieldSpeed })
                slider (*ls);
            whole (fieldLockButton);
            curve (fadeCurve);
            curve (showCurve);
            for (auto* ls : { &fieldFocus, &fieldAperture, &fieldPolarity, &fieldSaturation })
                slider (*ls);
            whole (fieldInterfereButton);
            whole (fieldEqButton);
            slider (fieldEqWidth);
            curve (fieldCurve);
        }

        heading (slicesSection, slices.slider.isVisible());
        slider (slices);
        across ({ &sliceAxisBox, &sliceEvenButton });
        for (auto* ls : { &sliceCentre, &sliceRange, &sliceGap, &sliceThickness, &sliceOpacity })
            slider (*ls);
        whole (saveSlicesButton);
        curve (sliceEditor);

        heading (cameraSection, true);
        for (auto* ls : { &viewYaw, &viewPitch, &viewRoll })
            slider (*ls);

        // The streams: in the column two rows of eight, then Divide and how
        // many are listening; across, all in one row.
        heading (streamsSection, true);
        if (column)
        {
            for (int half = 0; half < 2; ++half)
            {
                auto r = row (rowHeight);
                const int each = r.getWidth() / (net::maxStreams / 2);
                for (int i = 0; i < net::maxStreams / 2; ++i)
                    place (streamButtons[(size_t) (half * net::maxStreams / 2 + i)], r.removeFromLeft (each));
            }
            auto r = row (rowHeight);
            place (divideButton, r.removeFromLeft (90));
            place (streamStatus, r);
        }
        else
        {
            auto r = row (rowHeight);
            for (auto& button : streamButtons)
                place (button, r.removeFromLeft (30));
            r.removeFromLeft (12);
            place (divideButton, r.removeFromLeft (80));
            place (streamStatus, r.reduced (4, 0));
        }
        endRow();
        if (apply)
            streamLabel.setVisible (false);   // the heading says it

        return y + (column ? 12 : 6);
    }

    enum Section { drawingSection = 0, pictureSection, signalSection, planeSection, fieldSection, slicesSection, cameraSection, streamsSection, numSections };

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    struct LabelledSlider
    {
        juce::Label label;
        juce::Slider slider;
        std::unique_ptr<SliderAttachment> attachment;
    };

    // Shows the controls the mode in use has a use for, and no others:
    // Delay belongs to Delay embed, the swing controls to Swing, the field
    // controls to Field (its curve only with the EQ on), and Colour and
    // Layout to the modes that draw curves. In the Field mode it goes by
    // the shape too: a Spectrogram has its span and the curve of what is
    // seen, and none of what makes a field in space, nor the Window. A
    // Spectrum is in space, so it has what belongs to the volume, but
    // nothing of the waves: no fade, lock, polarity or EQ. Pitch dots
    // are waves, but where each pitch goes is fixed: no EQ, and the fade
    // is their size.
    void updateVisibility()
    {
        const auto mode = (scope::Mode) juce::jlimit (0, 4, modeBox.getSelectedId() - 1);
        const bool swing = mode == scope::Mode::swing, field = mode == scope::Mode::field;
        const bool spectrum = field && fieldShapeBox.getSelectedId() == 3;
        const bool shells = field && fieldShapeBox.getSelectedId() == 4;
        const bool space = field && ! spectrum;
        const bool waves = space && ! shells;
        const bool byPitch = field && fieldShapeBox.getSelectedId() == 5;
        const bool free = waves && ! byPitch;
        const bool curve = free && fieldEqButton.getToggleState();
        const bool sliced = space && slices.slider.getValue() > 0.5;
        const int state = (int) mode + (curve ? 16 : 0) + (spectrum ? 32 : 0) + (shells ? 64 : 0) + (byPitch ? 128 : 0) + (sliced ? 256 : 0);
        if (state == shownState)
            return;
        shownState = state;
        showsSwing = swing;
        showsField = field;
        showsCurve = curve;
        showsSpectrum = spectrum;
        showsShells = shells;
        showsByPitch = byPitch;
        showsSlices = sliced;

        auto show = [] (bool visible, std::initializer_list<juce::Component*> components)
        {
            for (auto* c : components)
                c->setVisible (visible);
        };
        show (mode == scope::Mode::delayEmbed, { &delay.label, &delay.slider });
        show (! field, { &colourBox, &layoutBox });
        show (swing, { &swingLabel, &swingMotionBox, &swingRate.label, &swingRate.slider, &swingSyncButton });
        show (! spectrum && ! shells, { &window.label, &window.slider });
        show (field, { &fieldShapeBox, &showCurve });
        show (spectrum, { &fieldSpan.label, &fieldSpan.slider });
        show (space, { &fieldVolumeButton, &fieldDensity.label, &fieldDensity.slider,
                       &slices.label, &slices.slider, &sliceAxisBox, &sliceEvenButton, &saveSlicesButton });
        show (space && ! sliced, { &fieldFocus.label, &fieldFocus.slider, &fieldAperture.label, &fieldAperture.slider });
        show (sliced, { &sliceCentre.label, &sliceCentre.slider, &sliceRange.label, &sliceRange.slider, &sliceGap.label, &sliceGap.slider,
                        &sliceThickness.label, &sliceThickness.slider, &sliceOpacity.label, &sliceOpacity.slider, &sliceEditor });
        fieldFade.label.setText (byPitch ? "Size" : "Field fade", juce::dontSendNotification);
        fieldFade.slider.setTooltip (byPitch ? "Pitch dots: how far from this instance's position the highest pitch lies, where the field ends. 50 % is the edge of the picture's square, 100 % twice that"
                                             : "Field mode: how near to this instance's position its field ends. At 100 % it is gone at the edge of the picture's square. How it fades on the way there is the curve below");
        show (waves, { &fieldFade.label, &fieldFade.slider, &fieldSpeed.label, &fieldSpeed.slider, &fieldLockButton,
                       &fieldPolarity.label, &fieldPolarity.slider, &fieldSaturation.label, &fieldSaturation.slider, &fieldInterfereButton });
        show (free, { &fadeCurve, &fieldEqButton, &fieldEqWidth.label, &fieldEqWidth.slider });
        show (curve, { &fieldCurve });

        resized();
        if (onHeightChanged)
            onHeightChanged();
    }

    void timerCallback() override
    {
        updateVisibility();   // the host may have changed the mode

        // Of what is shown, some only does something with a switch on.
        swingRate.slider.setEnabled (! swingSyncButton.getToggleState());
        fieldSpeed.slider.setEnabled (fieldLockButton.getToggleState());
        fieldEqWidth.slider.setEnabled (fieldEqButton.getToggleState());
        // Slices are drawn in place of the volume.
        const bool sliced = slices.slider.getValue() > 0.5;
        fieldVolumeButton.setEnabled (! sliced);
        fieldDensity.slider.setEnabled (fieldVolumeButton.getToggleState() && ! sliced);
        sliceEvenButton.setEnabled (sliced);
        sliceAxisBox.setEnabled (sliced);
        saveSlicesButton.setEnabled (sliced);
        fieldAperture.slider.setEnabled (fieldVolumeButton.getToggleState());
        fieldFocus.slider.setEnabled (fieldVolumeButton.getToggleState() && fieldAperture.slider.getValue() > 0.0);

        // On a mono track there is one picture, whatever the layout says.
        const bool mono = processor.source.mono.load();
        layoutBox.setEnabled (! mono);
        layoutBox.setTooltip (mono ? "This track is mono, so it is drawn as one picture" : "");

        const auto partners = processor.getPartners().size();
        sumButton.setButtonText (partners == 0 ? juce::String ("Sum with...") : "Sum with " + juce::String (partners));

        bool sending = false;
        for (auto& button : streamButtons)
            sending = sending || button.getToggleState();
        const int nodes = processor.getNumNetworkTargets();
        streamStatus.setText (! sending ? juce::String()
                                        : nodes == 0 ? juce::String ("nothing listening")
                                                     : juce::String (nodes) + (nodes == 1 ? " receiver" : " receivers"),
                              juce::dontSendNotification);
    }

    // The other instances in the host, to tick the ones whose audio is
    // added to this instance's drawing.
    void showSumMenu()
    {
        const auto chosen = processor.getPartnerIds();
        auto isChosen = [&chosen] (const juce::Uuid& id) { return std::find (chosen.begin(), chosen.end(), id) != chosen.end(); };

        juce::PopupMenu menu;
        menu.addSectionHeader ("Add to this instance's drawing");
        std::vector<std::pair<juce::Uuid, bool>> items;
        for (const auto& entry : InstanceRegistry::get().list())
        {
            if (entry.id == processor.getInstanceId())
                continue;
            items.push_back ({ entry.id, isChosen (entry.id) });
            menu.addItem ((int) items.size(), entry.displayName(), true, items.back().second);
        }
        if (items.empty())
            menu.addItem (1000, "No other CircleScope instances in this host", false, false);

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (sumButton),
                            [safe = juce::Component::SafePointer<ControlPanel> (this), items] (int result)
                            {
                                if (safe != nullptr && result >= 1 && result <= (int) items.size())
                                    safe->processor.setPartner (items[(size_t) result - 1].first, ! items[(size_t) result - 1].second);
                            });
    }

    CircleScopeProcessor& processor;
    juce::Component* trailingComponent;
    const bool isTranslucent;
    int shownState = -1;                             // the mode, the field's shape, and whether the EQ's curve shows
    bool showsSwing = false, showsField = false, showsCurve = false, showsSpectrum = false, showsShells = false, showsByPitch = false, showsSlices = false;
    bool column = false;                             // laid out in one column (setColumnLayout)
    // A section's heading: click it to fold the section away.
    struct SectionHeading : public juce::Label
    {
        juce::String name;
        std::function<void()> onClick;

        void show (bool isCollapsed)
        {
            setText ((isCollapsed ? juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb8  ")) : juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xbe  "))) + name,
                     juce::dontSendNotification);
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (onClick && e.mouseWasClicked() && getLocalBounds().contains (e.getPosition()))
                onClick();
        }
    };
    std::array<SectionHeading, numSections> headings;   // of the sections
    std::array<bool, numSections> collapsed {};         // which of them are folded away

    juce::ComboBox modeBox, colourBox, layoutBox, blendBox, layerBox, swingMotionBox, planeBox, fieldShapeBox, sliceAxisBox;
    juce::ToggleButton guidesButton { "Guides" }, testButton { "Test tone" }, invertButton { "Invert" }, divideButton { "Divide" },
                       swingSyncButton { "Once per window" }, fieldLockButton { "Lock to wave" }, fieldVolumeButton { "Volume" }, fieldInterfereButton { "Interfere" }, fieldEqButton { "EQ by distance" },
                       sliceEvenButton { "Stack evenly" };
    juce::TextButton saveSlicesButton { "Save slices" };
    SliceEditor sliceEditor { processor };
    // An octave apart, 20 Hz at the bottom.
    FieldCurveEditor fieldCurve { processor.source.fieldCurve, juce::roundToInt ((float) scope::fieldBands * scope::fieldBandOctaves), "20 kHz", "20 Hz, at the centre", "far out" };
    FieldCurveEditor showCurve { processor.source.showCurve, 4, "Seen: fully", "not, where the wave is still", "where it swings most" };
    FieldCurveEditor fadeCurve { processor.source.fadeCurve, 4, "Fade: full", "none, at the centre", "where it ends" };
    ColourScaleEditor colourScale;                   // the scene's, not this instance's
    juce::TextButton sumButton { "Sum with..." };
    juce::Label blendLabel, layerLabel, streamLabel, streamStatus, swingLabel, planeLabel, coloursLabel;
    std::array<juce::TextButton, net::maxStreams> streamButtons;

    LabelledSlider window, delay, afterglow, brightness, contrast, blur, lowCut, highCut, swingRate,
                   planeRotX, planeRotY, planeRotZ, viewYaw, viewPitch, viewRoll,
                   posX, posY, posZ, fieldFade, fieldSpeed, fieldDensity, fieldEqWidth, fieldFocus, fieldAperture, fieldPolarity, fieldSaturation, fieldSpan, alpha,
                   slices, sliceCentre, sliceRange, sliceGap, sliceThickness, sliceOpacity;

    std::unique_ptr<ComboAttachment> modeAttachment, colourAttachment, layoutAttachment, blendAttachment, layerAttachment, swingMotionAttachment, planeAttachment, fieldShapeAttachment, sliceAxisAttachment;
    std::unique_ptr<ButtonAttachment> guidesAttachment, testAttachment, invertAttachment, divideAttachment, swingSyncAttachment, fieldLockAttachment, fieldVolumeAttachment, fieldInterfereAttachment, fieldEqAttachment, sliceEvenAttachment;
    std::array<std::unique_ptr<ButtonAttachment>, net::maxStreams> streamAttachments;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ControlPanel)
};
