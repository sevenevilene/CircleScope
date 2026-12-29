#pragma once

#include <juce_opengl/juce_opengl.h>
#include <array>
#include "ScopeCurve.h"
#include "Slices.h"

// Draws finished frames. A scope does no analysis and sees no audio: every
// layer is a CurveFeed, which hands it the newest frame of a drawing (the
// points of its curves, in 3D) and the parameters that say how to show it.
// The plugin's own scopes draw its analyser's feed; a wall or a cluster
// node draws the feeds it receives from the network, one per plugin
// instance sending to the stream shown. So all of them show the same thing.
//
// The layers are combined bottom to top by the upper layer's blend mode.
// One camera looks at the whole scene (Plane.h): the view of the lowest
// layer that has turned it.
//
// A layer normally shows its whole picture. Its View makes it show only a
// part of a larger virtual canvas instead: that is how one picture is tiled
// over the screens of a video wall or the cells of a grid.
//
// A frame is curves, drawn as lines, or a field of standing waves (the
// Field mode), which is drawn here from its sources: every plane in it is
// a large sheet, and the fragment shader works out each pixel of it from
// where the pixel is along every source's axes. Or, as a volume, the
// shader walks along each pixel's line of sight through the field and adds
// up what it meets, the near hiding the far. With the lens open
// (Field aperture) its steps look through different parts of a lens, which
// blurs what is off the depth in focus.
//
// Image pipeline (all half-float render targets):
//   per layer
//     accum   : afterglow; decays every frame, gets this frame's traces added
//     current : this frame's traces only, at full strength (the "beam")
//     blur    : accum + current, Gaussian blurred (separable, half resolution)
//   canvas  : background + the guides of every plane in use, then every
//             layer's tone map (brightness, contrast) of accum + current +
//             blur halo, combined with what is under it by its blend mode
//   screen  : the canvas, or its negative (Invert)
class ScopeComponent : public juce::Component,
                       private juce::OpenGLRenderer,
                       private juce::Timer
{
public:
    // Part of a layer's virtual canvas shown here, as fractions of it (y from the top).
    struct View { float x = 0.0f, y = 0.0f, w = 1.0f, h = 1.0f; };

    struct Layer
    {
        const scope::CurveFeed* feed = nullptr;   // must outlive the scope
        View view;
    };

    static constexpr int maxLayers = 8;
    using LayerList = std::array<Layer, maxLayers>;

    // Fills in what to draw, bottom layer first, and returns how many layers
    // that is. Called on the GL thread for every frame.
    using LayerProvider = std::function<int (LayerList&)>;

    // showLabels: paint the small text labels (L, R, M, S) over the picture.
    // Off gives a clean image and skips JUCE's component painting entirely.
    ScopeComponent (LayerProvider, bool showLabels);
    ScopeComponent (const scope::CurveFeed&, bool showLabels);   // one layer, the whole picture
    ~ScopeComponent() override;

    void setLayerProvider (LayerProvider);

    // A field as a volume is drawn fine for as long as this says so: at
    // full size instead of half, and with all its steps where it has half
    // of them otherwise. That takes eight times as long to draw, so it is
    // for a picture that stands still (Scrubber.h). Called on the GL
    // thread.
    void setFineWhen (std::function<bool()> when)
    {
        const juce::SpinLock::ScopedLockType lock (providerLock);
        fineWhen = std::move (when);
    }

    // The side the scene is shown from here (see Plane.h).
    void setPerspective (scope::Perspective from) { perspective.store ((int) from); }

    // One eye's picture or both (see Plane.h), how deep, in percent, and
    // how often Wiggle changes eye, a second.
    void setStereo (scope::Stereo mode, int depthPercent = 100, int wigglesPerSecond = scope::wiggleRate)
    {
        stereoRate.store (juce::jlimit (1, scope::maxWiggleRate, wigglesPerSecond));
        stereo.store (juce::jlimit (0, scope::numStereoModes - 1, (int) mode));
        stereoDepth.store (juce::jlimit (0, scope::maxStereoDepth, depthPercent));
    }

    // Small copies of the finished frame, for remote monitoring. The callback
    // runs on the render thread. An interval of 0 turns previews off.
    std::function<void (const juce::Image&)> onPreview;
    void setPreviewIntervalMs (int ms) { previewIntervalMs.store (ms); }

    // A small copy of the next frame, its longer side at most thumbnailMaxSide
    // (a recipe's thumbnail). done runs on the message thread, and never if
    // no frame is drawn (the window hidden), so whoever asks needs a timeout.
    static constexpr int thumbnailMaxSide = 1024;
    void takeThumbnail (std::function<void (const juce::Image&)> done);

    // Saves the picture as it is now as a PNG, much larger than the
    // screen: the next frame is drawn once more at that size. onImageSaved
    // says how it went, on the message thread. newImageFile is a file in
    // the user's Pictures/CircleScope named by the time.
    void saveImage (const juce::File&);
    static juce::File newImageFile (const juce::String& extension = ".png");

    // Saves the field on the screen (Field mode, not a spectrogram) as a
    // volume: a block of voxels about the centre of the scene, each with
    // the field's colour there and how solid it is. It is written as an
    // NRRD file, and its cuts from back to front as PNGs in a folder
    // beside it, named like it with " slices" added. onImageSaved says
    // how it went, with the NRRD file; with no field there is none.
    void saveVolume (const juce::File& nrrdFile);

    // Saves the field's slices as they are shown (Slices on, see
    // ScopeParams.h): a folder with each slice as a PNG, its colour with how
    // solid the field is as its alpha, cut flat (or as a slab) at its own
    // depth, and stack.txt, which says where each was cut and where it is
    // shown. onImageSaved says how it went, with the folder.
    void saveSlices (const juce::File& folder);
    std::function<void (const juce::File&, bool saved)> onImageSaved;

    float getFramesPerSecond() const noexcept { return framesPerSecond.load(); }
    // Whether the last frame was shown as its negative (Invert), so mostly light.
    bool isInverted() const noexcept { return pictureInverted.load(); }
    juce::String getRendererName() const;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    std::function<void()> onDoubleClick;

private:
    using Vertex = scope::Vertex;
    using Layout = scope::Layout;

    // How a layer is shown: the part of its parameters a scope uses.
    struct Look
    {
        int blend;                 // scope::Blend
        float afterglowMs, brightness, contrast, blurPx;
        float viewYaw, viewPitch, viewRoll;
        scope::Vec3 cameraAt;      // the point of the scene the camera looks at
        bool fieldVolume;          // Field mode: the whole volume, not only the planes' cuts
        float fieldDensity;        // and how much a plane unit of full field hides what is behind it
        float fieldFocus;          // the depth that is sharp, towards the viewer from the centre of the scene
        float fieldAperture;       // 0..1: how much the rest blurs; 0 is everything sharp
        float alpha;               // 0..1: the alpha of the colours, in every mode
        bool fieldInterfere;       // the sources' waves are added before they are coloured
        float fieldPure;           // 0..1: how pure the field's colours are
        bool invert;               // the finished picture is shown as its negative
        scope::SliceStack slices;  // the field as a stack of slices, if their count is above 0
    };

    // Where one panel lands in this component's framebuffer: a transform from
    // panel coordinates (-1..1) to clip space, and the pixels it may touch.
    struct PanelPlacement
    {
        float scaleX, scaleY, offsetX, offsetY;
        juce::Rectangle<int> scissor;
    };

    // Offscreen half-float colour buffer.
    struct RenderTarget
    {
        GLuint fbo = 0, texture = 0;
        int width = 0, height = 0;

        void ensure (int w, int h, bool halfFloat = true);
        void release();
        void bind() const;
    };

    class LayerRenderer;

    void newOpenGLContextCreated() override;
    void renderOpenGL() override;
    void openGLContextClosing() override;
    void timerCallback() override;

    bool usePanel (const PanelPlacement&, const scope::Mat3& orient, float halfWidth, scope::Vec3 shift = {});
    void drawScene (GLuint screenFbo, int w, int h, float scale, double dtMs);
    void saveWantedImage (GLuint screenFbo, int w, int h, float scale);
    void saveWantedVolume (GLuint screenFbo, int w, int h);
    void saveWantedSlices (GLuint screenFbo, int w, int h);
    void capturePreview (GLuint screenFbo, int w, int h);
    void captureThumbnails (GLuint screenFbo, int w, int h);
    juce::Image shrinkFrame (GLuint screenFbo, int w, int h, int maxSide, bool exact = false);
    void addTrajectoryGuides();
    void addGoniometerGuides (float correlation);
    void addFullScreenQuad (float r, float g, float b, float a);
    void drawVertices (const std::vector<Vertex>&, GLint positionAttrib, GLint colourAttrib);
    void drawFullScreen (const juce::OpenGLShaderProgram&);
    void useLineShader (float alphaScale);
    void setLineTransform (float scaleX, float scaleY, float offsetX, float offsetY);

    static Look readLook (const ScopeParamSet*);
    static scope::Camera cameraOf (const Look&);
    static PanelPlacement placePanel (Layout, int panel, int w, int h, int margin, View, bool flat);
    static float lineHalfWidthFor (Layout, View, int w, int h, int margin, float scale);
    static int numPanels (Layout);
    static juce::Rectangle<int> panelBounds (Layout, int panel, int w, int h, int margin);

    LayerProvider provider;
    std::function<bool()> fineWhen;
    juce::SpinLock providerLock;
    const bool showLabels;
    juce::OpenGLContext context;

    std::unique_ptr<juce::OpenGLShaderProgram> lineShader, fieldShader, volumeShader, voxelShader, sliceShader, blurShader, blendShader, copyShader;
    GLint linePosition = -1, lineColour = -1, lineOther = -1, lineDepth = -1;
    GLuint vbo = 0, vao = 0;

    // GL thread.
    std::vector<std::unique_ptr<LayerRenderer>> layers;
    RenderTarget canvas[2];                          // the layers so far, and the next one's result
    std::vector<Vertex> vertices;                    // scratch
    bool fineVolume = false, fineSteps = false;      // this frame: the volume at full size (setFineWhen), or with more steps (an image to save)
    int frameCount = 0;                              // of frames drawn, to place each one's steps through a volume differently
    RenderTarget previewTargets[4];                  // successive halvings of the screen
    std::vector<juce::uint8> previewPixels;
    std::atomic<int> previewIntervalMs { 0 };
    std::atomic<int> perspective { 0 };              // scope::Perspective
    std::atomic<int> stereo { 0 }, stereoDepth { 100 };   // scope::Stereo, and percent
    std::atomic<int> stereoRate { scope::wiggleRate };    // Wiggle's changes of eye a second
    float eyeX = 0.0f;                               // the eye being drawn: how far to the side of the camera's
    float squeeze = 1.0f;                            // and how much narrower its pixels are than its picture
    double lastFrameMs = 0.0, lastPreviewMs = 0.0, fpsWindowStartMs = 0.0;
    int framesInWindow = 0;
    std::atomic<float> framesPerSecond { 0.0f };
    std::atomic<bool> pictureInverted { false };
    bool shownInverted = false;                      // what the labels were painted for

    juce::SpinLock imageLock;
    juce::File imageWanted, volumeWanted, slicesWanted;   // where to save the next frame, or its field as a volume or as slices, if anywhere
    std::vector<std::function<void (const juce::Image&)>> thumbnailsWanted;

    juce::SpinLock rendererNameLock;
    juce::String rendererName;

    // drawnLayout: the bottom layer's (-1 when it is not one flat picture, so the labels would not fit), set by the GL thread. shownLayout: what the labels were painted for.
    std::atomic<int> width { 0 }, height { 0 }, drawnLayout { 0 }, shownLayout { -1 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScopeComponent)
};
