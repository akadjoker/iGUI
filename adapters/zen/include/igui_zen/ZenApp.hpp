#pragma once
#include <igui_zen/ExternalRaster.hpp>
#include <igui_zen/GlRaster.hpp>
#include <igui_zen/SoftRaster.hpp>
#include "TitleBar.hpp"
#include <WidgetApp.hpp>

#include <ct/function.hpp>
#include <ct/vector.hpp>

#include <stdint.h>

#include <platform.h>

namespace ig
{
class Context;

namespace zen
{

// zen_plataform windows running the retained widgets, drawn with OpenGL or
// the software rasteriser. Create the main window with create(), build its
// widget tree through widgets(), then run().
//
// On desktop with OpenGL an application can open more windows (openWindow):
// each is a top-level window with its own widget tree, focus, popups and
// stages, drawn with the one shared GL context so textures and fonts are
// loaded once. WidgetApp stays one: the state of the window being fed or
// painted is swapped in (WidgetApp::Surface), so widget code keeps calling
// WidgetApp::instance(). A dialog window opened as modal takes the input of
// its parent chain until it closes. Where there is one surface (web, Android,
// software rasteriser) openWindow returns nullptr and the application keeps
// its dialogs inside the main window.
class App
{
public:
    // Where and how a window appears; shared by the main window's Config and
    // the WindowDesc of the others.
    struct Placement
    {
        int x = -1;              // WINDOW_POS_CENTERED; -2 lets the system choose
        int y = -1;
        int monitor = -1;        // MONITOR_CURRENT; -2 the monitor under the mouse; else an index
        int mode = 0;            // 0 windowed, 1 fullscreen, 2 borderless fullscreen
        bool resizable = true;
        bool decorated = true;
        bool alwaysOnTop = false;
        int state = 0;           // 0 normal, 1 maximized, 2 minimized
        float opacity = 1.0f;
        int kind = 0;            // for a window with a parent: 0 normal, 1 dialog, 2 utility
        float scale = 1.0f;      // the UI drawn this many times bigger (2 = HiDPI look); 1 = the screen's own units
    };

    // Config::defaultDynamicPage exists (a host can use it without a version check).
#define IGUI_ZEN_DEFAULT_DYNAMIC_PAGE_OPTION 1
    struct Config
    {
        const char* title = "iGUI";
        int width = 1280;
        int height = 720;
        Placement placement;
        // OpenGL when the machine has it, else the software rasteriser.
        bool preferOpenGL = true;
        int minGlMajor = 3; // the oldest OpenGL core the application accepts
        int minGlMinor = 3;
        // Ask for an OpenGL ES 3.0 context instead of a core one: for an engine whose shaders are
        // GLSL ES. Where the desktop driver has no ES profile the window falls back to the core
        // versions above.
        bool openGLES = false;
        int msaa = 4; // OpenGL multisampling, 0 to disable
        bool vsync = true;
        bool showStats = true; // fps and size in the window title, once a second
        int samples = 2;       // software only: anti-aliasing samples per axis, F2 cycles 1..4
        uint32_t background = 0xff181a1eu;
        // The default font's page of glyphs at the exact size asked for (1024x1024 RGBA, 4 MB of RAM and as much texture). false: the
        // default font is drawn at its baked size only; for a host that draws its text with faces of its own (zenhtml's HtmlView).
        bool defaultDynamicPage = true;
        // The platform's colour emoji font as the last fallback of the default font (FontAtlas::setSystemEmoji): read the first time
        // a text has a code point the default face lacks. Needs the dynamic page.
        bool systemEmoji = true;
        // Paint and present a frame only when something changed (WidgetApp::needsFrame), and sleep in between (pump() waits in
        // platform_wait_events for an event, a wake() or the time a caret or a tooltip asked a frame for): a window that nothing happens in
        // costs no CPU and no wake-ups. Not with the system owning the loop (web, Android), and not while the application
        // has a frame callback, an after-render callback or a capture pending (they change what is drawn without telling the widgets),
        // unless setIdleSkipWithCallbacks(true) says its callbacks call WidgetApp::requestFrame() (or mark widgets dirty) when they do.
        bool skipIdleFrames = true;
        // The main window is made and never shown: the interface is drawn with OpenGL into a framebuffer of the window's size
        // that readWindowPixels() and requestCapture() read (screenshots, tests, a run on a machine whose screen must not be
        // touched). The same as ZEN_SCREENSHOT_BACKEND=gl without the environment; with no OpenGL create() fails, there is no
        // software fall back.
        bool hidden = false;
        // The application's own window and renderer for the main window, both or neither: the window is made and
        // destroyed by the application (the adapter reads its events and input, and draws nothing into it itself) and
        // `raster` draws the interface into it and presents it. Neither OpenGL nor the software rasteriser is started,
        // and the other Config fields that choose or make a window (placement, msaa, vsync, hidden, preferOpenGL and
        // the OpenGL versions) are not used; only one window, no openWindow. The application keeps both alive until
        // after the App is destroyed and calls platform_shutdown itself. Neither set: as before.
        PlatformWindow* window = nullptr;
        ExternalRaster* raster = nullptr;
    };

    class Window;

    struct WindowDesc
    {
        const char *title = "iGUI";
        int width = 640;
        int height = 480;
        Placement placement;
        bool dialog = false;        // a child of `parent`: stays above it; placement.kind says dialog or utility
        bool modal = false;         // with dialog: the parent chain gets no input until this closes
        Window *parent = nullptr;   // nullptr: the main window
        uint32_t background = 0xff181a1eu;
    };

    App() = default;
    ~App();
    App(const App&) = delete;
    App& operator=(const App&) = delete;

    bool create(const Config &config);
    // Returns when the main window closes.
    void run();
    // One frame of every window. False once the main window has closed.
    // With skipBlocked, windows a modal child is blocking get no frame at
    // all: a nested loop run from inside one of their handlers does not
    // re-enter their widgets.
    bool pump(bool skipBlocked = false);
    // Calls fn once with the main window's next rendered frame (0xAARRGGBB
    // pixels, top row first), for screenshots and tests. OpenGL only.
    void requestCapture(ct::Function<void(const uint32_t *pixels, int width, int height)> fn);

    /// Skip the paint and the present of frames in which nothing changed (Config::skipIdleFrames); the loop (pump) then waits
    /// for an event, a wake() or the time the widgets asked for when no window painted. The events are still read and dispatched every pass.
    void setSkipIdleFrames(bool on)
    {
        skipIdle_ = on;
    }
    /// With a frame callback or an after-render callback set, skipping is off unless the application says its callbacks request
    /// a frame (WidgetApp::requestFrame, or marking a widget dirty) whenever they change what is drawn.
    void setIdleSkipWithCallbacks(bool on)
    {
        skipWithCallbacks_ = on;
    }
    /// Whether window `w` may be painted now: its display has taken the last frame (window_frame_ready) and, for the main window,
    /// setMinFrameInterval has passed. A frame that may be skipped (skipIdleFrames) is not painted before: the loop goes on with the
    /// callbacks and the events, and paints when the display asks.
    bool frameReady(const Window *w) const;
    /// The least time between two paints of the main window, in milliseconds (0, the default: the display alone sets the pace).
    void setMinFrameInterval(double ms)
    {
        minFrameMs_ = ms;
    }
    /// Wakes the loop from any thread, at any time (platform_wake): the pump() that is asleep waiting for an event returns and goes round once
    /// (it paints only if the widgets say a frame is needed: WidgetApp::requestFrameFromAnyThread() is this plus that, and is what a worker
    /// that has data for the interface calls). Before create() it is remembered and ends the first wait.
    static void wake();
    /// The longest pump() sleeps when no window needs a frame, in milliseconds; -1 (the default): until an event, a wake() or the time a widget
    /// asked for. For an application that does its own work between two pump() calls and cannot call wake(): 8 is what the loop did before
    /// zen_plataform had its wait for events.
    void setMaxIdleWait(int ms)
    {
        maxIdleMs_ = ms;
    }
    /// How many frames were painted (and presented) in all: what a test or a host looks at to see that idle frames were skipped.
    int paintedFrames() const
    {
        return paintedFrames_;
    }
    /// Presents the main window's last rendered frame again, with no widget code and no new draw data: the draw lists of that frame (kept by
    /// KeepFrame after each frame that was drawn) go to the renderer and the window is swapped. Its native draw callbacks run again (a host
    /// that changed what one of them draws, such as a video texture, sees it), nothing else changes. For a host that must show something while
    /// its frame callback is busy. OpenGL, the main window, with the context current and no frame being painted or rendered (the frame callback
    /// is fine); false when it cannot (no kept frame, the window was resized since, a frame is being rendered). dropLastFrame: forget the kept
    /// frame (a widget that owns a native callback in it is going away).
    bool presentLastFrame(Window *w);

    /// For a host whose script holds the loop: reads what the system has for the main window now and keeps it for the next frame, which
    /// gets it all in order. Returns the wheel that waits (the sum of the events kept, 0 when a modifier key is down) and where the pointer is.
    float readInputEarly(float *pointerX, float *pointerY);
    void dropLastFrame();
    /// time_seconds() when a frame was last presented (swapped), by the loop or by presentLastFrame.
    double lastPresentTime() const
    {
        return lastPresent_;
    }
    double secondsSinceLastPresent() const;

    ig::retained::WidgetApp& widgets()
    {
        return ig::retained::WidgetApp::instance();
    }
    SoftRaster& raster()
    {
        return raster_;
    }
    // True when drawing with OpenGL. The GL context is current on the thread that runs the frame.
    bool usesOpenGL() const
    {
        return useGl_;
    }
    GlRaster& gl()
    {
        return gl_;
    }
    // Runs every frame after the widgets update and before they paint, with the delta time. With
    // OpenGL the context is current: the place to advance the application and draw into its own
    // framebuffers and textures, which the widgets then show. It must leave framebuffer 0 bound.
    void setFrameCallback(ct::Function<void(float)> callback)
    {
        frameCallback_ = std::move(callback);
    }
    // Asked when the user closes the main window; false keeps it open, and the application asks what it has to ask first (what is
    // not saved). It closes the window later with window_set_should_close, which asks again.
    void setCloseFilter(ct::Function<bool()> filter)
    {
        closeFilter_ = std::move(filter);
    }
    // Runs every frame after the platform input is read into the IO and before the widgets update,
    // with the frame number: a test or a recorder can replace the mouse and add keys there.
    void setInputHook(ct::Function<void(int, ig::retained::IO&)> hook)
    {
        inputHook_ = std::move(hook);
    }
    // Sees every platform event as it is read, before the widgets get it: an application running a
    // game inside the interface feeds its own input from here.
    void setEventHook(ct::Function<void(const ::Event&)> hook)
    {
        eventHook_ = std::move(hook);
    }
#ifdef IGUI_ZEN_IMMEDIATE_INPUT
    // An empty region gives the immediate context the whole main window.
    // Otherwise events and the caret are translated between window and view coordinates.
    void bindImmediateInput(ig::Context* context, ig::Rect region = {});
#endif
    /// Called after the interface is drawn and before the swap or the present: the place to read the
    /// window.
    void setAfterRenderCallback(ct::Function<void()> callback)
    {
        afterRenderCallback_ = std::move(callback);
    }
    /// For a host that profiles the frame of the main window (bench/compare): fn(phase, user) is called with phase 0 before
    /// the platform events are read, 1 when the widgets have painted and the draw data is built (Render() returned), 2 after
    /// the rasteriser or the GL submit, 3 after the present. Unset: four tests of a null pointer per frame, nothing else.
    void setFrameProbe(void (*fn)(int phase, void *user), void *user)
    {
        probe_ = fn;
        probeUser_ = user;
    }
    /// The PRIMARY selection (X11 and Wayland: selecting text sets it, a middle click pastes it), as two plain functions: get() returns it, set(text)
    /// takes the text a person has just selected. create() wires them to zen_plataform's clipboard_get_primary / clipboard_set_primary when
    /// clipboard_has_primary_support() says the platform has a PRIMARY selection, so an application gets it with no code; this is for one that wants
    /// its own (before create(): kept and not replaced; after it: replaces them). Without a PRIMARY selection (Windows, the web, Android, a Wayland compositor
    /// that has none) a middle click in a text field pastes the normal clipboard and selecting text sets nothing.
    void setPrimaryHooks(ig::retained::String (*get)(), void (*set)(const char *))
    {
        primaryGet_ = get;
        primarySet_ = set;
        if (!context_)
            return; // before create(): kept, and put in the IO there
        ig::retained::IO &io = ig::retained::GetIO();
        io.getPrimaryText = get;
        io.setPrimaryText = set;
    }
    /// Reads the window as drawn this frame, top row first, 0xAARRGGBB. Valid inside the
    /// after-render callback.
    bool readWindowPixels(ct::Vector<uint32_t>& out, int& width, int& height);
    PlatformWindow* window()
    {
        return main_ ? main_->platform : nullptr;
    }

    // ── several windows ──────────────────────────────────────────────────
    bool supportsWindows() const;
    Window *mainWindow() { return main_; }
    /// The window draws its own title bar: the system's is taken away (Placement::decorated = false makes the window without
    /// it from the start), `bar` drags the window, its edges resize it, and the bar's buttons minimize, maximize and close it. The bar shows
    /// the window's state. nullptr, or deleting the bar, gives the system's title bar back. w: nullptr is the main window. Not for a
    /// window of the application's own (Config::window): false.
    bool setTitleBar(ig::retained::TitleBar *bar, Window *w = nullptr);
    // Opens a window and makes it current, so widgets() builds its tree.
    // nullptr where windows are not supported or the window could not open.
    Window *openWindow(const WindowDesc &desc);
    // Closes at the end of the frame; the main window ends run().
    void closeWindow(Window *w);
    // Applies the parts of a placement a live window can change: position,
    // mode, always-on-top, state, opacity, scale.
    void applyPlacement(Window *w, const Placement &p);
    // The UI zoom of a window: 2 draws everything twice as big. OpenGL only.
    void setScale(Window *w, float scale);
    // The window whose state widgets() holds. Switch to build or inspect
    // another window's tree; pump() switches as it goes through them.
    Window *current() { return current_; }
    void makeCurrent(Window *w);
    int windowCount() const { return static_cast<int>(windows_.size()); }
    Window *windowAt(int i) { return windows_[static_cast<size_t>(i)]; }
    bool isOpen(const Window *w) const;

    class Window
    {
    public:
        PlatformWindow *platform = nullptr;
        Window *parent = nullptr;
        bool dialog = false;
        bool modal = false;
        bool closing = false;
        bool adopted = false; // Config::window: made and destroyed by the application
        uint32_t background = 0;
        float scale = 1.0f;   // UI zoom: widgets think the window is this many times smaller
        double lastFrame = 0.0;  // when its last frame began (time_seconds); 0: none yet
        double idleSlept = 0.0;  // seconds the loop slept since then (pump hands them to the next frame as IO::idleSeconds)
        void *user = nullptr; // for the application
        // The state while this window is not the current one.
        ig::retained::WidgetApp::Surface surface;
        // Set when the user asks the window to close (close button, Alt+F4).
        bool closeRequested() const;

    private:
        friend class App;
        friend struct AppTestAccess;
        const ig::retained::Widget* textInputWidget_ = nullptr;
        bool immediateTextInput_ = false;
        bool composing_ = false;
        bool discardPreEdit_ = false;
        bool resetIme_ = false;
        ig::Rect textInputRect_;
        ig::retained::TitleBar *titleBar_ = nullptr;
        ig::retained::Signal<>::SlotId titleSlots_[4] = {};
        bool resizable_ = true;
    };

private:
    friend struct AppTestAccess;
    static void frameThunk(PlatformWindow *w, void *user);
    static HitTestResult titleHit(PlatformWindow *w, int x, int y, void *user);
    void dropTitleBar(Window *w);
    bool frameWindow(Window *w, bool driven); // false: nothing changed, the frame was not painted
    void idleWait(int ms);                    // where pump() waits when no window painted (ZenApp.cpp: the one place the adapter sleeps)
    void renderGl(Window *w);
    void framePixels();
    void destroyWindow(Window *w);
    bool blockedByModal(const Window *w) const;
    ig::retained::TextureHandle createTexture(int w, int h, const unsigned char *rgba);
    void destroyTexture(ig::retained::TextureHandle t);
    bool updateTexture(ig::retained::TextureHandle t, const unsigned char *rgba, int w, int h);
    ig::retained::TextureHandle createTextureA8(int w, int h, const unsigned char *alpha);
    bool updateTextureA8(ig::retained::TextureHandle t, const unsigned char *alpha, int w, int h);
    bool updateTextureA8Region(ig::retained::TextureHandle t, const unsigned char *alpha, int x, int y, int w, int h,
            int stride);
    // Drawn by the GPU (OpenGL or the application's ExternalRaster) and not by SoftRaster.
    bool accelerated() const
    {
        return useGl_ || external_;
    }
    void presentWindow(Window *w);
    void readFramebuffer(uint32_t *dst, int width, int height);
    void saveScreenshot(const uint32_t *pixels, int width, int height, int stride);
    void feedInput(PlatformWindow *pw);
    void handleEvent(PlatformWindow *pw, const ::Event& event, ig::retained::IO& io);
    void updateTextInput(Window& w, bool blocked);
    float scaleOf(PlatformWindow *pw) const;
    void updateStats();

    ct::Function<void(const uint32_t *, int, int)> capture_;
    ct::Vector<Window *> windows_;
    Window *main_ = nullptr;
    Window *current_ = nullptr;
    ig::retained::Context *context_ = nullptr;
    ig::retained::FontAtlas atlas_;
    ct::Vector<ig::retained::TextureHandle> uploadedTextures_;
    const ig::retained::Font* font_ = nullptr;
    SoftRaster raster_;
    GlRaster gl_;
    bool useGl_ = false;
    ExternalRaster *external_ = nullptr; // Config::raster
    bool showStats_ = true;
    bool systemLoop_ = false; // app_run owns the loop (web, Android)
    double statsTime_ = 0.0;
    double lastFrame_ = 0.0;
    double rasterMs_ = 0.0;
    int statsFrames_ = 0;
    int rasterFrames_ = 0;
    ct::Function<void(float)> frameCallback_;
    ct::Function<bool()> closeFilter_;
    bool mainCloses();
    ct::Function<void()> afterRenderCallback_;
    // The software framebuffer while the after-render callback runs, for readWindowPixels.
    const uint32_t* pixels_ = nullptr;
    int pixelsWidth_ = 0;
    int pixelsHeight_ = 0;
    int pixelsStride_ = 0;
    ct::Function<void(int, ig::retained::IO&)> inputHook_;
    ct::Function<void(const ::Event&)> eventHook_;
    ig::Context* immediateInput_ = nullptr;
    ig::Rect immediateRegion_;
    bool immediateKeyboard_ = false;
    unsigned immediateButtons_ = 0;
    int frameIndex_ = 0;
    bool skipIdle_ = true;
    bool skipWithCallbacks_ = false;
    int paintedFrames_ = 0;
    double lastPresent_ = 0.0;
    double lastPaintStart_ = 0.0; // the main window's
    double minFrameMs_ = 0.0;
    bool rendering_ = false; // widgets paint, draw data and the renderer: no frame is presented again meanwhile
    ct::Vector<::Event> early_; // the main window's, read by readInputEarly and not yet given to a frame
    int keptWidth_ = 0, keptHeight_ = 0;
    int idleWaitMs_ = -1; // how long pump() may sleep, from what the window that was not painted said (-1: no time limit)
    int maxIdleMs_ = -1;  // setMaxIdleWait
    void (*probe_)(int, void *) = nullptr;
    void *probeUser_ = nullptr;
    ig::retained::String (*primaryGet_)() = nullptr; // setPrimaryHooks
    void (*primarySet_)(const char *) = nullptr;
};

} // namespace zen
} // namespace ig
