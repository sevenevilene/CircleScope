// CircleScope Viewer: opens a recipe (Recipe.h) and draws it again, live.
//
// A recipe is the sound of one moment and the settings of every instance
// in a drawing. The viewer makes an instance of the plugin for each, with
// no audio coming in, gives each its settings and its sound, and shows the
// first one's scope and controls, laid out like an image editor
// (ViewerEditor.h): the same scope, controls, slices, camera and saving as
// in the plugin. Nothing more is heard, so the drawing stands at its
// moment; with Lock to wave on it goes on moving, as it did when frozen.
//
// Open a recipe with File > Open (Cmd+O), by dropping it on the window, or
// from the Finder. File > Save Recipe As (Cmd+Shift+S) saves it again, as
// changed here; the scope's own Save recipe button saves one in
// Pictures/CircleScope, like S, V and X do images, volumes and slices.

#include <juce_gui_basics/juce_gui_basics.h>
#include "../PluginProcessor.h"
#include "../Recipe.h"
#include "ViewerEditor.h"

namespace
{
//==============================================================================
// A recipe brought to life: an instance for each of its parts, and the
// editor of the first.
struct Scene
{
    std::vector<std::unique_ptr<CircleScopeProcessor>> instances;
    juce::File file;
    std::unique_ptr<ViewerEditor> editor;   // declared last: goes first
};

//==============================================================================
class ViewerContent : public juce::Component,
                      public juce::FileDragAndDropTarget
{
public:
    std::function<void (const juce::File&)> onOpen;
    std::function<void()> onOpenAsked, onSaveAsked;

    ViewerContent()
    {
        setSize (1440, 900);
        setWantsKeyboardFocus (true);
    }

    void show (juce::AudioProcessorEditor* editorToShow)
    {
        if (editor != nullptr)
            removeChildComponent (editor);
        editor = editorToShow;
        if (editor != nullptr)
        {
            addAndMakeVisible (editor);
            resized();
        }
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff09090b));
        if (editor != nullptr)
            return;

        auto area = getLocalBounds().reduced (40);
        g.setColour (juce::Colours::white.withAlpha (dragging ? 0.9f : 0.6f));
        g.setFont (juce::FontOptions (22.0f));
        g.drawText ("CircleScope Viewer", area.removeFromTop (area.getHeight() / 2).withTrimmedBottom (10), juce::Justification::centredBottom);
        g.setFont (juce::FontOptions (15.0f));
        g.setColour (juce::Colours::white.withAlpha (0.45f));
        g.drawFittedText ("Open a recipe with Cmd+O, or drop a .circlescope file here.\n"
                          "The plugin saves one with Save recipe, in the scope's upper right corner.",
                          area.removeFromTop (60), juce::Justification::centredTop, 3);
        if (dragging)
        {
            g.setColour (juce::Colour (0xff7f77dd));
            g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (12.0f), 10.0f, 2.0f);
        }
    }

    void resized() override
    {
        if (editor != nullptr)
            editor->setBounds (getLocalBounds());
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        const auto mods = key.getModifiers();
        if (! mods.isCommandDown())
            return false;
        if (key.getKeyCode() == 'O')
        {
            if (onOpenAsked) onOpenAsked();
            return true;
        }
        if (key.getKeyCode() == 'S' && mods.isShiftDown())
        {
            if (onSaveAsked) onSaveAsked();
            return true;
        }
        return false;
    }

    bool isInterestedInFileDrag (const juce::StringArray& files) override
    {
        for (const auto& f : files)
            if (juce::File (f).hasFileExtension (recipe::extension))
                return true;
        return false;
    }

    void fileDragEnter (const juce::StringArray&, int, int) override { dragging = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragging = false; repaint(); }

    void filesDropped (const juce::StringArray& files, int, int) override
    {
        dragging = false;
        repaint();
        for (const auto& f : files)
            if (juce::File (f).hasFileExtension (recipe::extension))
            {
                if (onOpen) onOpen (juce::File (f));
                return;
            }
    }

private:
    juce::AudioProcessorEditor* editor = nullptr;
    bool dragging = false;
};

//==============================================================================
class ViewerWindow : public juce::DocumentWindow,
                     public juce::MenuBarModel
{
public:
    ViewerWindow()
        : DocumentWindow ("CircleScope Viewer", juce::Colour (0xff09090b), DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar (true);
        content.onOpen = [this] (const juce::File& f) { open (f); };
        content.onOpenAsked = [this] { askToOpen(); };
        content.onSaveAsked = [this] { askToSave(); };
        setContentNonOwned (&content, true);
        setResizable (true, false);
        setResizeLimits (900, 600, 4000, 3000);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
       #if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu (this);
       #else
        setMenuBar (this);
       #endif
    }

    ~ViewerWindow() override
    {
       #if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu (nullptr);
       #else
        setMenuBar (nullptr);
       #endif
        content.show (nullptr);
        scene.reset();
    }

    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }

    juce::StringArray getMenuBarNames() override { return { "File", "View" }; }

    juce::PopupMenu getMenuForIndex (int index, const juce::String&) override
    {
        juce::PopupMenu menu;
        auto item = [] (const juce::String& text, int id, const juce::String& keys)
        {
            juce::PopupMenu::Item i (text);
            i.itemID = id;
            i.shortcutKeyDescription = keys;
            return i;
        };
        auto* editor = scene != nullptr ? scene->editor.get() : nullptr;
        const bool open = editor != nullptr;

        if (index == 1)
        {
            menu.addItem (item ("Show Panel", 10, "Tab").setEnabled (open).setTicked (open && editor->isPanelShown())
                              .setAction ([editor] { editor->togglePanel(); }));
            menu.addItem (item ("Full Screen", 11, "double-click").setEnabled (open).setAction ([editor] { editor->toggleFullScreen(); }));
            return menu;
        }

        menu.addItem (item ("Open...", 1, "Cmd+O").setAction ([this] { askToOpen(); }));
        menu.addItem (item ("Save Recipe As...", 2, "Cmd+Shift+S").setEnabled (open).setAction ([this] { askToSave(); }));
        menu.addSeparator();
        menu.addItem (item ("Save Image", 4, "S").setEnabled (open).setAction ([editor] { editor->saveImage(); }));
        menu.addItem (item ("Save Volume", 5, "V").setEnabled (open).setAction ([editor] { editor->saveVolume(); }));
        menu.addItem (item ("Save Slices", 6, "X").setEnabled (open).setAction ([editor] { editor->saveSlices(); }));
       #if ! JUCE_MAC
        menu.addSeparator();
        menu.addItem (juce::PopupMenu::Item ("Quit").setID (3).setAction ([] { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }));
       #endif
        return menu;
    }

    void menuItemSelected (int, int) override {}

    void open (const juce::File& file)
    {
        juce::String error;
        auto loaded = recipe::read (file, error);
        if (! loaded)
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Could not open " + file.getFileName(), error);
            return;
        }

        // The old instances go first, so the new ones can take their ids.
        content.show (nullptr);
        scene.reset();

        auto made = std::make_unique<Scene>();
        made->file = file;
        for (const auto& part : loaded->parts)
        {
            made->instances.push_back (std::make_unique<CircleScopeProcessor>());
            recipe::apply (*made->instances.back(), part, (int) scope::Clock::timeline);
        }

        // The recipe's colours, whatever this one had.
        if (scope::ColourScale scale; scale.fromString (loaded->colourScale))
            scope::SceneColours::get().write (scale, loaded->colourScaleChanged);

        made->editor = std::make_unique<ViewerEditor> (*made->instances[0], (int) made->instances.size());
        made->editor->setFile (file);
        scene = std::move (made);
        content.show (scene->editor.get());
        setName (file.getFileNameWithoutExtension() + " - CircleScope Viewer");
        menuItemsChanged();
        juce::RecentlyOpenedFilesList::registerRecentFileNatively (file);
    }

    void askToOpen()
    {
        chooser = std::make_unique<juce::FileChooser> ("Open a CircleScope recipe", picturesFolder(), "*" + recipe::extension);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
                              {
                                  if (fc.getResult() != juce::File())
                                      open (fc.getResult());
                              });
    }

    void askToSave()
    {
        if (scene == nullptr)
            return;
        const auto start = scene->file != juce::File() ? scene->file : picturesFolder().getChildFile ("CircleScope" + recipe::extension);
        chooser = std::make_unique<juce::FileChooser> ("Save the recipe", start, "*" + recipe::extension);
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this] (const juce::FileChooser& fc)
                              {
                                  auto file = fc.getResult();
                                  if (file == juce::File() || scene == nullptr)
                                      return;
                                  file = file.withFileExtension (recipe::extension);
                                  scene->editor->saveRecipe (file);
                                  scene->editor->setFile (file);
                                  scene->file = file;
                                  setName (file.getFileNameWithoutExtension() + " - CircleScope Viewer");
                              });
    }

private:
    static juce::File picturesFolder()
    {
        return juce::File::getSpecialLocation (juce::File::userPicturesDirectory).getChildFile ("CircleScope");
    }

    ViewerContent content;
    std::unique_ptr<Scene> scene;
    std::unique_ptr<juce::FileChooser> chooser;
};
}

//==============================================================================
class ViewerApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "CircleScope Viewer"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise (const juce::String& commandLine) override
    {
        window = std::make_unique<ViewerWindow>();
        openFrom (commandLine);
    }

    void shutdown() override { window.reset(); }
    void systemRequestedQuit() override { quit(); }

    // A file opened from the Finder, or given to a second start.
    void anotherInstanceStarted (const juce::String& commandLine) override { openFrom (commandLine); }

private:
    void openFrom (const juce::String& commandLine)
    {
        juce::StringArray args;
        args.addTokens (commandLine, true);
        for (auto arg : args)
        {
            arg = arg.unquoted();
            if (juce::File::isAbsolutePath (arg) && juce::File (arg).hasFileExtension (recipe::extension))
            {
                window->open (juce::File (arg));
                return;
            }
        }
    }

    std::unique_ptr<ViewerWindow> window;
};

START_JUCE_APPLICATION (ViewerApplication)
