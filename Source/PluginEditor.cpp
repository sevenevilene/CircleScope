#include "PluginEditor.h"
#include "Recipe.h"

CircleScopeEditor::CircleScopeEditor (CircleScopeProcessor& p)
    : AudioProcessorEditor (p),
      scopeProcessor (p),
      scope (p.feed, true),
      cameraPad (p.apvts),
      controls (p, &fullScreenButton, false)
{
    addAndMakeVisible (scope);
    scope.addAndMakeVisible (cameraPad);
    cameraPad.setStereoSettings (&p.stereoMode, &p.stereoDepth, &p.stereoRate);
    addAndMakeVisible (controls);

    for (auto* label : { &scrubLabel, &savedLabel })
    {
        scope.addChildComponent (*label);
        label->setInterceptsMouseClicks (false, false);
        label->setJustificationType (juce::Justification::centred);
        label->setFont (juce::FontOptions (14.0f));
        label->setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.8f));
        label->setColour (juce::Label::backgroundColourId, juce::Colours::black.withAlpha (0.5f));
    }

    // S saves the picture as a large image, V the field as a volume, X its
    // slices, and
    // R, F and the arrows record, freeze and step (Scrubber.h): the scope
    // takes the keys once it has been clicked in.
    scope.setWantsKeyboardFocus (true);
    scope.onImageSaved = [this] (const juce::File& file, bool saved)
    {
        const bool volume = file.hasFileExtension ("nrrd"), slices = file.getFileName().endsWith (" slices");
        showMessage (saved ? "Saved " + file.getFileName() + " in Pictures/CircleScope"
                           : volume ? "No volume saved: that takes a field (not a spectrogram)"
                           : slices ? "No slices saved: that takes a field in space with Slices turned up" : "Could not save the image");
    };
    scrubber.onChange = [this] { showScrubState(); };
    scope.setFineWhen ([this] { const auto& s = scopeProcessor.source; return s.frozen.load() || s.held.load() > 0; });   // standing still, it has the time
    controls.onHeightChanged = [this] { resized(); };
    controls.onSaveSlices = [this] { scope.saveSlices (ScopeComponent::newImageFile (" slices")); };

    scope.addAndMakeVisible (recipeButton);
    recipeButton.setTooltip ("Save the drawing as a recipe: the sound of the moment shown (frozen and stepped to, or now) and every setting of this instance and those summed with it, in Pictures/CircleScope. CircleScope Viewer opens it and draws it again live, still moving with Lock to wave on");
    recipeButton.setColour (juce::TextButton::buttonColourId, juce::Colours::black.withAlpha (0.5f));
    recipeButton.onClick = [this] { saveRecipe(); };

    fullScreenButton.setTooltip ("Full screen (or double-click the scope). Esc exits.");
    fullScreenButton.onClick = [this] { toggleFullScreen(); };
    scope.onDoubleClick = [this] { toggleFullScreen(); };

    setResizable (true, true);
    setResizeLimits (800, 830, 2400, 1500);
    setSize (980, 1040);

    startTimerHz (5);
    timerCallback();
}

// While any instance in the host is in full screen, no editor draws its
// scope: this one's, or another instance's that is open beside it. And the
// scopes follow the instance's stereo setting.
void CircleScopeEditor::timerCallback()
{
    scope.setStereo ((scope::Stereo) scopeProcessor.stereoMode.load(), scopeProcessor.stereoDepth.load(), scopeProcessor.stereoRate.load());
    if (fullScreen != nullptr)
        fullScreen->showStereo();
    scope.setVisible (FullScreenWindow::numShowing.load() == 0);

    if (savedLabel.isVisible() && juce::Time::getMillisecondCounterHiRes() - savedShownMs > 4000.0)
        savedLabel.setVisible (false);
    showScrubState();   // the full screen scope may have changed it
}

void CircleScopeEditor::showScrubState()
{
    const auto text = scrubber.status();
    scrubLabel.setText (text, juce::dontSendNotification);
    scrubLabel.setVisible (text.isNotEmpty());
}

bool CircleScopeEditor::keyPressed (const juce::KeyPress& key)
{
    // A slider that was last touched would keep the plain arrow keys for
    // itself: once one of these keys is used, the scope has the keyboard.
    if (scrubber.keyPressed (key))
    {
        scope.grabKeyboardFocus();
        return true;
    }

    const auto letter = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());
    if (key.getModifiers().isCommandDown() || (letter != 's' && letter != 'v' && letter != 'x'))
        return false;

    if (letter == 's')
        scope.saveImage (ScopeComponent::newImageFile());
    else if (letter == 'v')
        scope.saveVolume (ScopeComponent::newImageFile (".nrrd"));
    else
        scope.saveSlices (ScopeComponent::newImageFile (" slices"));
    return true;
}

void CircleScopeEditor::showMessage (const juce::String& text)
{
    savedLabel.setText (text, juce::dontSendNotification);
    savedLabel.setVisible (true);
    savedShownMs = juce::Time::getMillisecondCounterHiRes();
}

// The sound and settings are taken now, on the message thread, so they are
// of the moment shown; the file is written on another thread.
void CircleScopeEditor::saveRecipe (juce::File file)
{
    if (file == juce::File())
        file = ScopeComponent::newImageFile (recipe::extension);

    auto made = std::make_shared<recipe::Recipe> (recipe::capture (scopeProcessor));
    juce::Component::SafePointer<CircleScopeEditor> safeThis (this);
    juce::Thread::launch ([safeThis, made, file]
    {
        const bool saved = recipe::write (*made, file);
        const auto parts = made->parts.size();
        juce::MessageManager::callAsync ([safeThis, saved, file, parts]
        {
            if (safeThis != nullptr)
                safeThis->showMessage (! saved ? "Could not save the recipe"
                                               : "Saved " + file.getFileName() + (parts > 1 ? ", with " + juce::String ((int) parts - 1) + " summed" : juce::String())
                                                     + " in " + file.getParentDirectory().getFileName());
        });
    });
}

CircleScopeEditor::~CircleScopeEditor()
{
    stopTimer();
    fullScreen.reset();   // leave kiosk mode before the editor goes away
}

void CircleScopeEditor::toggleFullScreen()
{
    if (fullScreen != nullptr)
    {
        fullScreen.reset();
        fullScreenButton.setButtonText ("Full screen");
        timerCallback();
        return;
    }

    // Fill whichever display the editor is on.
    const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds());
    if (display == nullptr)
        return;

    juce::Component::SafePointer<CircleScopeEditor> safeThis (this);
    fullScreen = std::make_unique<FullScreenWindow> (
        scopeProcessor, display->totalArea,
        [safeThis] { if (safeThis != nullptr && safeThis->fullScreen != nullptr) safeThis->toggleFullScreen(); });
    fullScreenButton.setButtonText ("Exit full screen");

    timerCallback();
}

void CircleScopeEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff09090b));
}

void CircleScopeEditor::resized()
{
    auto area = getLocalBounds();
    controls.setBounds (area.removeFromBottom (controls.getPreferredHeight()));
    scope.setBounds (area);
    cameraPad.setTopLeftPosition (8, scope.getHeight() - CameraPad::height - 8);
    scrubLabel.setBounds ((scope.getWidth() - 260) / 2, 10, 260, 22);
    savedLabel.setBounds ((scope.getWidth() - 520) / 2, 38, 520, 22);
    recipeButton.setBounds (scope.getWidth() - 108, 8, 100, 24);
}
