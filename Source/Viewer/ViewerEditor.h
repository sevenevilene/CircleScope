#pragma once

#include "../PluginProcessor.h"
#include "../PluginEditor.h"
#include "../Recipe.h"
#include "../SliceLayers.h"
#include "Timeline.h"

// The viewer's editor, laid out like an image editor: the picture takes up
// most of the window, the controls are a column in a panel on the right
// that scrolls, a toolbar runs along the top and a status bar along the
// bottom. It is the same scope, controls and camera as the plugin's.
//
//   toolbar     the recipe's name; saving an image, a volume, the slices
//               or the recipe; the panel and full screen
//   viewport    the scope, its camera sticks in the lower left corner.
//               Double-click it for full screen
//   timeline    under the scope: play, stop and pick a frame of what
//               moves, the Field lock's slow motion (Timeline.h)
//   panel       every control of the instance, in sections (Tab hides it),
//               and under them the slices as layers (SliceLayers.h)
//   status bar  what was just saved, or the scrubbing; and the instances,
//               sample rate, frame rate and graphics card
//
// Keys, in the viewport: S, V and X save an image, a volume and the slices,
// Tab shows or hides the panel, Space (or F) plays and stops the timeline,
// Left and Right step a frame (ten with Shift) and Home goes to the first.
// There is no recording here, as in the plugin: no sound comes in.
class ViewerEditor : public juce::AudioProcessorEditor,
                     private juce::Timer
{
public:
    ViewerEditor (CircleScopeProcessor& p, int instancesInRecipe)
        : AudioProcessorEditor (p),
          scopeProcessor (p),
          instances (instancesInRecipe),
          scope (p.feed, true),
          cameraPad (p.apvts),
          controls (p, nullptr, false),
          layers (p),
          timeline (p.source, p.feed)
    {
        setOpaque (true);

        addAndMakeVisible (scope);
        scope.addAndMakeVisible (cameraPad);
        cameraPad.setStereoSettings (&p.stereoMode, &p.stereoDepth, &p.stereoRate);
        cameraPad.isPictureLight = [this] { return scope.isInverted(); };
        scope.setWantsKeyboardFocus (true);
        scope.setFineWhen ([this] { return ! timeline.isPlaying(); });
        scope.onImageSaved = [this] (const juce::File& file, bool saved) { showMessage (CircleScopeEditor::savedMessage (file, saved)); };
        scope.onDoubleClick = [this] { toggleFullScreen(); };
        addAndMakeVisible (timeline);

        controls.setColumnLayout (true);
        controls.onHeightChanged = [this] { layOutPanel(); };
        controls.onSaveSlices = [this] { saveSlices(); };
        controls.keepFoldingAs ("viewerFolded");
        panel.setViewedComponent (&controls, false);
        panel.setScrollBarsShown (true, false);
        panel.setScrollBarThickness (10);
        addAndMakeVisible (panel);
        layers.onHeightChanged = [this] { resized(); };
        addAndMakeVisible (layers);

        titleLabel.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        titleLabel.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.85f));
        addAndMakeVisible (titleLabel);

        auto tool = [this] (juce::TextButton& button, const juce::String& tip, std::function<void()> action)
        {
            button.setTooltip (tip);
            button.onClick = std::move (action);
            button.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff1c1c22));
            button.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff7f77dd));
            addAndMakeVisible (button);
        };
        tool (imageButton, "Save the picture as a large PNG in Pictures/CircleScope (S)", [this] { saveImage(); });
        tool (volumeButton, "Save the field as a volume: an NRRD file and its cuts as PNGs, in Pictures/CircleScope (V)", [this] { saveVolume(); });
        tool (slicesButton, "Save the slices, each as a PNG with stack.txt, in Pictures/CircleScope; Slices has to be above 0 (X)", [this] { saveSlices(); });
        tool (recipeButton, "Save the recipe as it is now, changes and all, in Pictures/CircleScope (File > Save Recipe As to choose where)", [this] { saveRecipe(); });
        tool (panelButton, "Show or hide the controls (Tab)", [this] { togglePanel(); });
        tool (fullScreenButton, "Full screen: the picture alone on this display (or double-click it). Esc leaves it", [this] { toggleFullScreen(); });
        panelButton.setClickingTogglesState (false);
        panelButton.setToggleState (true, juce::dontSendNotification);

        for (auto* label : { &messageLabel, &statusLabel })
        {
            label->setFont (juce::FontOptions (12.0f));
            label->setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.55f));
            addAndMakeVisible (*label);
        }
        statusLabel.setJustificationType (juce::Justification::centredRight);

        setSize (1440, 900);
        startTimerHz (5);
        timerCallback();
    }

    ~ViewerEditor() override
    {
        stopTimer();
        fullScreen.reset();
    }

    // The recipe's file: its name goes in the toolbar.
    void setFile (const juce::File& file)
    {
        recipeFile = file;
        titleLabel.setText (file.getFileNameWithoutExtension(), juce::dontSendNotification);
    }

    void saveImage()  { scope.saveImage (ScopeComponent::newImageFile()); }
    void saveVolume() { scope.saveVolume (ScopeComponent::newImageFile (".nrrd")); }
    void saveSlices() { scope.saveSlices (ScopeComponent::newImageFile (" slices")); }

    // To a file of Pictures/CircleScope named by the time, or the one given.
    void saveRecipe (juce::File file = {})
    {
        if (file == juce::File())
            file = ScopeComponent::newImageFile (recipe::extension);

        juce::Component::SafePointer<ViewerEditor> safeThis (this);
        recipe::save (scopeProcessor, &scope, file, [safeThis, file] (bool saved, int parts)
        {
            if (safeThis != nullptr)
                safeThis->showMessage (CircleScopeEditor::savedMessage (file, saved, parts));
        });
    }

    bool isPanelShown() const { return panelShown; }

    void togglePanel()
    {
        panelShown = ! panelShown;
        panelButton.setToggleState (panelShown, juce::dontSendNotification);
        resized();
    }

    void toggleFullScreen()
    {
        if (fullScreen != nullptr)
        {
            fullScreen.reset();
            fullScreenButton.setToggleState (false, juce::dontSendNotification);
            timerCallback();
            return;
        }

        const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds());
        if (display == nullptr)
            return;

        juce::Component::SafePointer<ViewerEditor> safeThis (this);
        fullScreen = std::make_unique<FullScreenWindow> (scopeProcessor, display->totalArea,
            [safeThis] { if (safeThis != nullptr && safeThis->fullScreen != nullptr) safeThis->toggleFullScreen(); });
        fullScreenButton.setToggleState (true, juce::dontSendNotification);
        timerCallback();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff09090b));
        g.setColour (juce::Colour (0xff111116));
        g.fillRect (getLocalBounds().removeFromTop (toolbarHeight));
        g.fillRect (getLocalBounds().removeFromBottom (statusHeight));
        if (panelShown)
            g.fillRect (panel.getBounds().getUnion (layers.getBounds()));

        // Hairlines between the parts.
        g.setColour (juce::Colours::white.withAlpha (0.08f));
        g.fillRect (0, toolbarHeight - 1, getWidth(), 1);
        g.fillRect (0, getHeight() - statusHeight, getWidth(), 1);
        if (panelShown)
            g.fillRect (panel.getX() - 1, toolbarHeight, 1, getHeight() - toolbarHeight - statusHeight);
    }

    void resized() override
    {
        auto area = getLocalBounds();

        auto bar = area.removeFromTop (toolbarHeight).reduced (10, 5);
        for (auto* button : { &fullScreenButton, &panelButton })
        {
            button->setBounds (bar.removeFromRight (button == &fullScreenButton ? 96 : 64));
            bar.removeFromRight (6);
        }
        bar.removeFromRight (18);
        for (auto* button : { &recipeButton, &slicesButton, &volumeButton, &imageButton })
        {
            button->setBounds (bar.removeFromRight (button == &recipeButton ? 96 : 70));
            bar.removeFromRight (6);
        }
        titleLabel.setBounds (bar);

        auto status = area.removeFromBottom (statusHeight).reduced (10, 0);
        statusLabel.setBounds (status.removeFromRight (status.getWidth() / 2));
        messageLabel.setBounds (status);

        panel.setVisible (panelShown);
        layers.setVisible (panelShown);
        if (panelShown)
        {
            auto column = area.removeFromRight (panelWidth);
            area.removeFromRight (1);
            layers.setBounds (column.removeFromBottom (juce::jmin (layers.getPreferredHeight(), column.getHeight() / 2)));
            panel.setBounds (column);
            layOutPanel();
        }

        timeline.setBounds (area.removeFromBottom (Timeline::preferredHeight));
        scope.setBounds (area);
        cameraPad.setTopLeftPosition (8, scope.getHeight() - CameraPad::height - 8);
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key.getModifiers().isCommandDown())
            return false;
        if (key.isKeyCode (juce::KeyPress::tabKey))
        {
            togglePanel();
            return true;
        }

        const int frames = key.getModifiers().isShiftDown() ? 10 : 1;
        if (key.isKeyCode (juce::KeyPress::leftKey))  { timeline.step (-frames); return true; }
        if (key.isKeyCode (juce::KeyPress::rightKey)) { timeline.step (frames);  return true; }
        if (key.isKeyCode (juce::KeyPress::homeKey))  { timeline.goTo (0.0);     return true; }
        if (key.isKeyCode (juce::KeyPress::spaceKey)) { timeline.togglePlaying(); return true; }

        switch (juce::CharacterFunctions::toLowerCase (key.getTextCharacter()))
        {
            case 's': saveImage();  return true;
            case 'v': saveVolume(); return true;
            case 'x': saveSlices(); return true;
            case 'f': timeline.togglePlaying(); return true;
            default:  return false;
        }
    }

private:
    static constexpr int toolbarHeight = 38, statusHeight = 24, panelWidth = 370;

    void layOutPanel()
    {
        const int width = panel.getWidth() - panel.getScrollBarThickness();
        controls.setSize (width, 0);   // the height goes by the width's layout
        controls.setSize (width, controls.getPreferredHeight());
    }

    void showMessage (const juce::String& text)
    {
        message = text;
        messageShownMs = juce::Time::getMillisecondCounterHiRes();
        updateStatus();
    }

    void updateStatus()
    {
        const bool fresh = message.isNotEmpty() && juce::Time::getMillisecondCounterHiRes() - messageShownMs < 5000.0;
        messageLabel.setText (fresh ? message : juce::String ("Drag the sticks to look round; double-click for full screen; Space plays and stops"),
                              juce::dontSendNotification);
        messageLabel.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (fresh ? 0.9f : 0.5f));

        const auto& source = scopeProcessor.source;
        juce::String text;
        text << instances << (instances == 1 ? " instance" : " instances")
             << "   " << juce::String (source.sampleRate.load() / 1000.0, 1) << " kHz"
             << "   " << juce::String (scope.getFramesPerSecond(), 0) << " fps";
        if (const auto renderer = scope.getRendererName(); renderer.isNotEmpty())
            text << "   " << renderer.upToFirstOccurrenceOf (",", false, false);
        statusLabel.setText (text, juce::dontSendNotification);
    }

    void timerCallback() override
    {
        scope.setStereo ((scope::Stereo) scopeProcessor.stereoMode.load(), scopeProcessor.stereoDepth.load(), scopeProcessor.stereoRate.load());
        if (fullScreen != nullptr)
            fullScreen->showStereo();
        scope.setVisible (FullScreenWindow::numShowing.load() == 0);
        updateStatus();
    }

    CircleScopeProcessor& scopeProcessor;
    const int instances;
    juce::File recipeFile;
    ScopeComponent scope;
    CameraPad cameraPad;
    ControlPanel controls;
    juce::Viewport panel;
    SliceLayersPanel layers;
    Timeline timeline;
    bool panelShown = true;

    juce::Label titleLabel, messageLabel, statusLabel;
    juce::TextButton imageButton { "Image" }, volumeButton { "Volume" }, slicesButton { "Slices" }, recipeButton { "Save recipe" },
                     panelButton { "Panel" }, fullScreenButton { "Full screen" };
    juce::String message;
    double messageShownMs = 0.0;

    std::unique_ptr<FullScreenWindow> fullScreen;   // declared last: goes first

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ViewerEditor)
};
