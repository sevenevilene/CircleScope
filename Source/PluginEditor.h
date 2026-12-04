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

private:
    void toggleFullScreen();
    void timerCallback() override;

    CircleScopeProcessor& scopeProcessor;
    ScopeComponent scope;
    Scrubber scrubber { scope, scopeProcessor.source };   // hold the mouse in the scope and move it
    juce::Label savedLabel;                         // where an image went, for a moment
    double savedShownMs = 0.0;
    juce::Label scrubLabel;                         // how far it has been scrubbed, at the scope's top
    CameraPad cameraPad;                            // in the scope's lower left corner
    juce::TextButton fullScreenButton { "Full screen" };
    ControlPanel controls;
    std::unique_ptr<FullScreenWindow> fullScreen;   // declared last: destroyed first

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CircleScopeEditor)
};
