#pragma once

#include "PluginProcessor.h"
#include "ScopeComponent.h"
#include "ControlPanel.h"
#include "CameraPad.h"
#include "Scrubber.h"
#include "FullScreenWindow.h"

class CircleScopeEditor : public juce::AudioProcessorEditor,
                          private juce::Timer
{
public:
    explicit CircleScopeEditor (CircleScopeProcessor&);
    ~CircleScopeEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    // Saves the drawing as a recipe (Recipe.h): to a file of the user's
    // Pictures/CircleScope named by the time, or to the one given.
    void saveRecipe (juce::File file = {});

    // Says something over the scope for a few seconds.
    void showMessage (const juce::String&);

    // What to say when an image, a volume, slices or a recipe were saved,
    // or could not be (parts: how many instances a recipe holds).
    static juce::String savedMessage (const juce::File&, bool saved, int parts = 1);

private:
    void toggleFullScreen();
    void timerCallback() override;
    void showScrubState();

    CircleScopeProcessor& scopeProcessor;
    ScopeComponent scope;
    Scrubber scrubber { scope, scopeProcessor.source };   // recording, freezing and stepping through the sound
    juce::Label savedLabel;                         // where an image went, for a moment
    double savedShownMs = 0.0;
    juce::Label scrubLabel;                         // recording, or frozen and how far back, at the scope's top
    CameraPad cameraPad;                            // in the scope's lower left corner
    juce::TextButton fullScreenButton { "Full screen" };
    juce::TextButton recipeButton { "Save recipe" };   // in the scope's upper right corner
    ControlPanel controls;
    std::unique_ptr<FullScreenWindow> fullScreen;   // declared last: destroyed first

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CircleScopeEditor)
};
