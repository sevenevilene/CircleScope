#pragma once

#include "ScopeComponent.h"
#include "PluginProcessor.h"
#include "Scrubber.h"

// Borderless top-level window that fills one display with its own scope and
// nothing else: no controls, no buttons, no labels, no cursor. It uses kiosk
// mode, so the menu bar and Dock hide while it is up. This works the same
// inside a host (Logic) and in the standalone app, because the plugin's own
// editor window is left alone. A host keeps its plugin windows floating
// above ordinary ones, so this window sits a level above those (that of a
// pop-up menu), or the editor would stay in view on top of it.
//
// Keys:
//   Esc       exit (so does a double-click)
//   R, F and the arrows: recording, freezing and stepping (Scrubber.h)
//   M         mode            L   layout          C   colour
//   G         guides on/off   T   test tone       E   stereo: the eyes
//   S         save the picture as a large image (ScopeComponent::saveImage)
//   V         save the field as a volume (ScopeComponent::saveVolume)
//   X         save the field's slices (ScopeComponent::saveSlices)
// Everything else is driven from the editor, host automation or MIDI.
class FullScreenWindow : public juce::Component
{
public:
    // How many of these are up, over all the instances in the host. While
    // one is, no editor draws its scope: it would only be drawing behind it.
    static inline std::atomic<int> numShowing { 0 };

    FullScreenWindow (CircleScopeProcessor& p, juce::Rectangle<int> displayArea, std::function<void()> onExit)
        : processor (p), scope (p.feed, false), exitCallback (std::move (onExit))
    {
        setOpaque (true);
        setWantsKeyboardFocus (true);
        addAndMakeVisible (scope);
        showStereo();

        scope.onDoubleClick = [this] { requestExit(); };
        scope.setFineWhen ([this] { const auto& s = processor.source; return s.frozen.load() || s.held.load() > 0; });
        scope.setMouseCursor (juce::MouseCursor::NoCursor);
        setMouseCursor (juce::MouseCursor::NoCursor);

        setBounds (displayArea);
        setAlwaysOnTop (true);
        addToDesktop (juce::ComponentPeer::windowIsTemporary);   // with always on top: the pop-up menu level
        setVisible (true);
        juce::Desktop::getInstance().setKioskModeComponent (this, false);
        toFront (true);
        grabKeyboardFocus();
        ++numShowing;
    }

    ~FullScreenWindow() override
    {
        --numShowing;
        if (juce::Desktop::getInstance().getKioskModeComponent() == this)
            juce::Desktop::getInstance().setKioskModeComponent (nullptr, false);
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colours::black); }
    void resized() override { scope.setBounds (getLocalBounds()); }

    // Brings the scope in line with the instance's stereo setting.
    void showStereo() { scope.setStereo ((scope::Stereo) processor.stereoMode.load(), processor.stereoDepth.load(), processor.stereoRate.load()); }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey)
        {
            requestExit();
            return true;
        }

        if (scrubber.keyPressed (key))
            return true;

        switch (juce::CharacterFunctions::toLowerCase (key.getTextCharacter()))
        {
            case 'm': processor.cycleParameter (scope::pMode); return true;
            case 'l': processor.cycleParameter (scope::pLayout); return true;
            case 'c': processor.cycleParameter (scope::pColour); return true;
            case 'g': processor.cycleParameter (scope::pGuides); return true;
            case 't': processor.cycleParameter (scope::pTest); return true;
            case 's': scope.saveImage (ScopeComponent::newImageFile()); return true;
            case 'v': scope.saveVolume (ScopeComponent::newImageFile (".nrrd")); return true;
            case 'x': scope.saveSlices (ScopeComponent::newImageFile (" slices")); return true;
            case 'e': processor.stereoMode.store ((processor.stereoMode.load() + 1) % scope::numStereoModes); showStereo(); return true;
            default:  return false;
        }
    }

private:
    // The owner deletes this window, so never do that from inside our own
    // callback stack: defer to the message loop.
    void requestExit()
    {
        if (exiting)
            return;
        exiting = true;
        juce::MessageManager::callAsync ([cb = exitCallback] { if (cb) cb(); });
    }

    CircleScopeProcessor& processor;
    ScopeComponent scope;
    Scrubber scrubber { scope, processor.source };   // recording, freezing and stepping through the sound
    std::function<void()> exitCallback;
    bool exiting = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FullScreenWindow)
};
