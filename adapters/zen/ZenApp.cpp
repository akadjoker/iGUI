#include <cmath>
#include <igui_zen/ZenApp.hpp>
#include <stdlib.h>

#ifdef IGUI_ZEN_IMMEDIATE_INPUT
#include <igui/Gui.hpp>
#endif

#include <platform.h>

#include <stdio.h>
#include <string.h>

namespace ig
{
namespace zen
{

namespace rt = ig::retained;

namespace
{

#ifdef IGUI_ZEN_IMMEDIATE_INPUT
ig::KeyCode immediateKey(int key)
{
    switch (key)
    {
        case KEY_BACKSPACE: return KeyCode::Backspace;
        case KEY_ENTER:
        case KEY_KP_ENTER: return KeyCode::Enter;
        case KEY_DELETE: return KeyCode::Delete;
        case KEY_INSERT: return KeyCode::Insert;
        case KEY_TAB: return KeyCode::Tab;
        case KEY_LEFT: return KeyCode::Left;
        case KEY_RIGHT: return KeyCode::Right;
        case KEY_UP: return KeyCode::Up;
        case KEY_DOWN: return KeyCode::Down;
        case KEY_HOME: return KeyCode::Home;
        case KEY_END: return KeyCode::End;
        case KEY_PAGE_UP: return KeyCode::PageUp;
        case KEY_PAGE_DOWN: return KeyCode::PageDown;
        case KEY_ESCAPE: return KeyCode::Escape;
        case KEY_A: return KeyCode::A;
        case KEY_C: return KeyCode::C;
        case KEY_D: return KeyCode::D;
        case KEY_F: return KeyCode::F;
        case KEY_H: return KeyCode::H;
        case KEY_N: return KeyCode::N;
        case KEY_O: return KeyCode::O;
        case KEY_S: return KeyCode::S;
        case KEY_V: return KeyCode::V;
        case KEY_X: return KeyCode::X;
        case KEY_Y: return KeyCode::Y;
        case KEY_Z: return KeyCode::Z;
        case KEY_F4: return KeyCode::F4;
        case KEY_F5: return KeyCode::F5;
        case KEY_SPACE: return KeyCode::Space;
        case KEY_B: return KeyCode::B;
        case KEY_E: return KeyCode::E;
        case KEY_G: return KeyCode::G;
        case KEY_I: return KeyCode::I;
        case KEY_J: return KeyCode::J;
        case KEY_K: return KeyCode::K;
        case KEY_L: return KeyCode::L;
        case KEY_M: return KeyCode::M;
        case KEY_P: return KeyCode::P;
        case KEY_Q: return KeyCode::Q;
        case KEY_R: return KeyCode::R;
        case KEY_T: return KeyCode::T;
        case KEY_U: return KeyCode::U;
        case KEY_W: return KeyCode::W;
        case KEY_ZERO: return KeyCode::Digit0;
        case KEY_ONE: return KeyCode::Digit1;
        case KEY_TWO: return KeyCode::Digit2;
        case KEY_THREE: return KeyCode::Digit3;
        case KEY_FOUR: return KeyCode::Digit4;
        case KEY_FIVE: return KeyCode::Digit5;
        case KEY_SIX: return KeyCode::Digit6;
        case KEY_SEVEN: return KeyCode::Digit7;
        case KEY_EIGHT: return KeyCode::Digit8;
        case KEY_NINE: return KeyCode::Digit9;
        case KEY_F1: return KeyCode::F1;
        case KEY_F2: return KeyCode::F2;
        case KEY_F3: return KeyCode::F3;
        case KEY_F6: return KeyCode::F6;
        case KEY_F7: return KeyCode::F7;
        case KEY_F8: return KeyCode::F8;
        case KEY_F9: return KeyCode::F9;
        case KEY_F10: return KeyCode::F10;
        case KEY_F11: return KeyCode::F11;
        case KEY_F12: return KeyCode::F12;
        case KEY_LEFT_SHIFT:
        case KEY_RIGHT_SHIFT: return KeyCode::Shift;
        case KEY_LEFT_CONTROL:
        case KEY_RIGHT_CONTROL: return KeyCode::Control;
        case KEY_LEFT_ALT:
        case KEY_RIGHT_ALT: return KeyCode::Alt;
        case KEY_LEFT_SUPER:
        case KEY_RIGHT_SUPER: return KeyCode::Super;
        case KEY_MINUS: return KeyCode::Minus;
        case KEY_EQUAL: return KeyCode::Equal;
        case KEY_COMMA: return KeyCode::Comma;
        case KEY_PERIOD: return KeyCode::Period;
        case KEY_SLASH: return KeyCode::Slash;
        case KEY_GRAVE: return KeyCode::Grave;
        default: return KeyCode::None;
    }
}

ig::Event immediateEvent(const ::Event& e, float scale, ig::Vec2 origin, const rt::IO& io)
{
    switch (e.type)
    {
        case EVENT_KEY:
        {
            const auto key = immediateKey(e.data.key.key);
            if (key == KeyCode::None) return {};
            const bool control = (e.data.key.mods & KEYMOD_CTRL) != 0;
            const bool shift = (e.data.key.mods & KEYMOD_SHIFT) != 0;
            const bool alt = (e.data.key.mods & KEYMOD_ALT) != 0;
            const bool super = (e.data.key.mods & KEYMOD_SUPER) != 0;
            return e.data.key.down ? ig::Event::keyDown(key, control, shift, alt, super)
                                   : ig::Event::keyUp(key, control, shift, alt, super);
        }
        case EVENT_CHAR:
        {
            uint32_t cp = e.data.codepoint;
            if (cp < 32u || cp == 127u || cp > 0x10ffffu || (cp >= 0xd800u && cp <= 0xdfffu)) return {};
            char text[4];
            const int size = cp < 0x80u ? 1 : cp < 0x800u ? 2 : cp < 0x10000u ? 3 : 4;
            for (int i = size - 1; i > 0; --i)
            {
                text[i] = static_cast<char>(0x80u | (cp & 0x3fu));
                cp >>= 6;
            }
            const uint32_t lead[] = {0, 0xc0u, 0xe0u, 0xf0u};
            text[0] = static_cast<char>(lead[size - 1] | cp);
            return ig::Event::textInput(StringView(text, size));
        }
        case EVENT_TEXT_EDIT:
            return ig::Event::textEditing(StringView(e.data.edit.text), e.data.edit.cursor > 0 ? e.data.edit.cursor : 0);
        case EVENT_MOUSE_MOVE:
            return ig::Event::pointerMove(e.data.mouse.x / scale - origin.x, e.data.mouse.y / scale - origin.y);
        case EVENT_MOUSE_BUTTON:
        {
            const int button = e.data.mouse.button;
            PointerButton pointer;
            if (button == MOUSE_LEFT) pointer = PointerButton::Left;
            else if (button == MOUSE_MIDDLE) pointer = PointerButton::Middle;
            else if (button == MOUSE_RIGHT) pointer = PointerButton::Right;
            else return {};
            const float x = e.data.mouse.x / scale - origin.x;
            const float y = e.data.mouse.y / scale - origin.y;
            return e.data.mouse.down ? ig::Event::pointerDown(pointer, x, y, io.keyCtrl, io.keyShift)
                                     : ig::Event::pointerUp(pointer, x, y, io.keyCtrl, io.keyShift);
        }
        case EVENT_MOUSE_WHEEL:
        {
            ig::Event wheel;
            wheel.type = EventType::PointerWheel;
            wheel.wheelX = e.data.wheel.x;
            wheel.wheelY = e.data.wheel.y;
            wheel.control = io.keyCtrl;
            wheel.shift = io.keyShift;
            return wheel;
        }
        case EVENT_WINDOW_FOCUS:
            return e.data.focus.gained ? ig::Event{} : ig::Event::focusLost();
        default: return {};
    }
}
#endif

// The retained widgets use SDL keycodes, so keys are translated to those.
int sdlKey(int key)
{
    if (key >= KEY_A && key <= KEY_Z) return key - KEY_A + 'a';
    if (key >= KEY_SPACE && key <= KEY_GRAVE) return key;
    if (key >= KEY_F1 && key <= KEY_F12) return rt::Key::F1 + (key - KEY_F1);
    switch (key)
    {
        case KEY_ESCAPE:
            return rt::Key::Escape;
        case KEY_ENTER:
            return rt::Key::Return;
        case KEY_TAB:
            return rt::Key::Tab;
        case KEY_BACKSPACE:
            return rt::Key::Backspace;
        case KEY_DELETE:
            return rt::Key::Delete;
        case KEY_INSERT:
            return 1073741897;
        case KEY_RIGHT:
            return rt::Key::Right;
        case KEY_LEFT:
            return rt::Key::Left;
        case KEY_DOWN:
            return rt::Key::Down;
        case KEY_UP:
            return rt::Key::Up;
        case KEY_PAGE_UP:
            return rt::Key::PageUp;
        case KEY_PAGE_DOWN:
            return rt::Key::PageDown;
        case KEY_HOME:
            return rt::Key::Home;
        case KEY_END:
            return rt::Key::End;
        case KEY_KP_ENTER:
            return rt::Key::KPEnter;
        case KEY_KP_0:
            return rt::Key::KP0;
        case KEY_KP_1:
            return rt::Key::KP1;
        case KEY_KP_2:
            return rt::Key::KP2;
        case KEY_KP_3:
            return rt::Key::KP3;
        case KEY_KP_4:
            return rt::Key::KP4;
        case KEY_KP_5:
            return rt::Key::KP5;
        case KEY_KP_6:
            return rt::Key::KP6;
        case KEY_KP_7:
            return rt::Key::KP7;
        case KEY_KP_8:
            return rt::Key::KP8;
        case KEY_KP_9:
            return rt::Key::KP9;
        case KEY_KP_DECIMAL:
            return rt::Key::KPPeriod;
        case KEY_KP_SUBTRACT:
            return rt::Key::KPMinus;
        default:
            return 0;
    }
}

int cursorShape(int wanted)
{
    switch (wanted)
    {
        case 1:
            return CURSOR_HAND;
        case 2:
            return CURSOR_IBEAM;
        case 3:
            return CURSOR_CROSSHAIR;
        case 4:
            return CURSOR_RESIZE_EW;
        case 5:
            return CURSOR_RESIZE_NS;
        case 6:
            return CURSOR_RESIZE_ALL;
        case 7:
            return CURSOR_NOT_ALLOWED;
        default:
            return CURSOR_ARROW;
    }
}

} // namespace

App::~App()
{
    if (!main_)
        return;
    // Dialogs first, the main window last: the GL context lives in the main window.
    for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i)
        destroyWindow(windows_[static_cast<size_t>(i)]);
    widgets().setTextureUpload(nullptr);
    widgets().setTextureUpdate(nullptr);
    widgets().setTextureUploadA8(nullptr);
    widgets().setTextureUpdateA8(nullptr);
    widgets().setTextureDestroy(nullptr);
    windows_.clear();
    main_ = current_ = nullptr;
    rt::DestroyContext(context_);
    if (!external_)
        platform_shutdown();
}

bool App::Window::closeRequested() const
{
    return platform && window_should_close(platform);
}

// A driver without multisampled framebuffer configurations (Xvfb with Mesa) refuses the window: try again without samples, so the
// OpenGL backend is kept instead of falling back to the software rasteriser.
static PlatformWindow *createGlWindow(WindowConfig &cfg)
{
    PlatformWindow *pw = window_create(&cfg);
    if (!pw && cfg.gl.msaa > 0)
    {
        cfg.gl.msaa = 0;
        pw = window_create(&cfg);
    }
    return pw;
}

bool App::create(const Config &config)
{
    if ((config.window != nullptr) != (config.raster != nullptr)) return false;
    if (!platform_init()) return false;
    const bool external = config.raster != nullptr;

    // Config::hidden, or ZEN_SCREENSHOT_BACKEND=gl (with ZEN_SCREENSHOT): the interface is drawn by the OpenGL backend into an offscreen framebuffer
    // of a window that is created but never mapped, whatever Config::preferOpenGL says; no OpenGL context is an error, not a
    // silent fall back to the software rasteriser. Unset or "soft": as before.
    const char* shotBackend = getenv("ZEN_SCREENSHOT") ? getenv("ZEN_SCREENSHOT_BACKEND") : nullptr;
    const bool shotGl = !external && (config.hidden || (shotBackend && !strcmp(shotBackend, "gl")));
    const bool shotSoft = shotBackend && !strcmp(shotBackend, "soft");
    const bool preferGl = !external && (shotGl || (config.preferOpenGL && !shotSoft));

    WindowConfig cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.title = config.title;
    cfg.width = config.width;
    cfg.height = config.height;
    cfg.x = config.placement.x;
    cfg.y = config.placement.y;
    cfg.monitor = config.placement.monitor;
    cfg.mode = static_cast<WindowMode>(config.placement.mode);
    cfg.resizable = config.placement.resizable;
    cfg.undecorated = !config.placement.decorated;
    cfg.vsync = config.vsync;
    cfg.gl.msaa = config.msaa;
    cfg.hidden = shotGl;
    PlatformWindow *pw = external ? config.window : nullptr;
    external_ = config.raster;
    if (preferGl && config.openGLES)
    {
        cfg.render = RENDER_GL;
        cfg.gl.profile = GL_PROFILE_ES;
        cfg.gl.major = 3;
        cfg.gl.minor = 0;
        pw = createGlWindow(cfg);
        if (pw)
        {
            window_make_current(pw);
            useGl_ = gl_.init(gl_proc_address);
            if (!useGl_)
            {
                window_destroy(pw);
                pw = nullptr;
            }
        }
        if (useGl_)
            fprintf(stderr, "[ZenApp] OpenGL ES %d.%d: %s\n", gl_.versionMajor(),
                    gl_.versionMinor(), gl_.renderer());
        else
            fprintf(stderr, "[ZenApp] OpenGL ES 3.0 not available, trying a core profile\n");
    }
    if (preferGl && !useGl_)
    {
        // Core profile only: the newest version the driver gives, then 3.3 as the floor.
        static const int versions[][2] = { { 4, 6 }, { 4, 5 }, { 4, 3 }, { 3, 3 } };
        cfg.render = RENDER_GL;
        cfg.gl.profile = GL_PROFILE_CORE;
        for (const auto& version: versions)
        {
            if (version[0] < config.minGlMajor ||
                    (version[0] == config.minGlMajor && version[1] < config.minGlMinor))
                continue;
            cfg.gl.major = version[0];
            cfg.gl.minor = version[1];
            pw = createGlWindow(cfg);
            if (!pw)
                continue;
            window_make_current(pw);
            useGl_ = gl_.init(gl_proc_address);
            if (useGl_)
                break;
            window_destroy(pw);
            pw = nullptr;
        }
        if (useGl_)
            fprintf(stderr, "[ZenApp] OpenGL %d.%d core: %s\n", gl_.versionMajor(),
                    gl_.versionMinor(), gl_.renderer());
        else
            fprintf(stderr, "[ZenApp] OpenGL core not available, using the software rasteriser\n");
    }
    if (shotGl && !useGl_)
    {
        fprintf(stderr, "[ZenApp] hidden window: no OpenGL context could be made on it (no fall back to the software rasteriser)\n");
        platform_shutdown();
        return false;
    }
    if (shotGl)
    {
        gl_.setOffscreen(true, config.msaa);
        // The target is made now, at the window's size, so that a driver that cannot give it (no framebuffer objects, no
        // multisample storage or resolve: a software GL) fails here, where the caller sees it, and not as an empty picture.
        int fbW = 0, fbH = 0;
        window_get_framebuffer_size(pw, &fbW, &fbH);
        if (fbW <= 0 || fbH <= 0)
        {
            fbW = config.width;
            fbH = config.height;
        }
        if (!gl_.prepareOffscreen(fbW, fbH))
        {
            fprintf(stderr, "[ZenApp] hidden window: the OpenGL driver cannot make the offscreen framebuffer (no fall back to the software rasteriser)\n");
            gl_.shutdown();
            window_destroy(pw);
            useGl_ = false;
            platform_shutdown();
            return false;
        }
    }
    if (!pw)
    {
        cfg.render = RENDER_PIXELS;
        // A ZEN_SCREENSHOT run (see saveScreenshot) draws into memory and closes by itself: it needs no window on
        // the screen. Only here: an unmapped window has no OpenGL pixels to read back.
        cfg.hidden = getenv("ZEN_SCREENSHOT") != nullptr;
        pw = window_create(&cfg);
    }
    if (!pw)
    {
        platform_shutdown();
        return false;
    }

    main_ = new Window();
    main_->platform = pw;
    main_->adopted = external;
    main_->background = config.background;
    main_->resizable_ = config.placement.resizable;
    windows_.push_back(main_);
    current_ = main_;

    showStats_ = config.showStats;
    raster_.setSamples(config.samples);
#if defined(__EMSCRIPTEN__) || defined(__ANDROID__)
    systemLoop_ = true;
#endif

    context_ = rt::CreateContext();
    rt::SetCurrentContext(context_);
    rt::IO& io = rt::GetIO();
    // what the renderer can do, known before the first widget is made (see ig::retained::NativeDrawAvailable)
    io.nativeBackend = useGl_ ? static_cast<int>(gl_.nativeBackend()) : 0;
    io.nativeSamples = useGl_ ? gl_.targetSamples() : 0;
    io.retainedMeshes = useGl_;
    io.setClipboardText = [](const char* text) { clipboard_set(text); };
    io.getClipboardText = [] { return rt::String(clipboard_get()); };
    // The PRIMARY selection (select to copy, middle button to paste) where the platform has one (X11, a Wayland compositor that offers
    // it, the fake backend of the tests): the platform's own, unless the application set its own hooks before create(). Without one
    // (Windows, the web, Android) there are none, and a middle click pastes the normal clipboard.
    if (!primaryGet_ && !primarySet_ && clipboard_has_primary_support())
    {
        primaryGet_ = [] { return rt::String(clipboard_get_primary()); };
        primarySet_ = [](const char* text) { clipboard_set_primary(text); };
    }
    io.getPrimaryText = primaryGet_;
    io.setPrimaryText = primarySet_;
    // WidgetApp::requestFrameFromAnyThread() ends the platform's wait for events (platform_wake is for any thread, at any time)
    io.wakeLoop = [] { platform_wake(); };

    if (atlas_.buildDefault())
    {
        atlas_.setTexture(createTexture(atlas_.width(), atlas_.height(), atlas_.pixels()));
        atlas_.releasePixels(); // the backend has the page now
        font_ = &atlas_.defaultFont();
        rt::SetWhitePixel(atlas_.texture(), atlas_.whitePixelUV());
        // Glyphs at the size a widget asks for, rasterised when first drawn.
        if (config.defaultDynamicPage && atlas_.prepareDynamic())
        {
            atlas_.setSystemEmoji(config.systemEmoji);
            // (the page as one byte a pixel: a quarter of the memory, in the atlas and in the texture; no RGBA copy is ever made)
            atlas_.enableDynamic(createTextureA8(atlas_.dynamicWidth(), atlas_.dynamicHeight(), atlas_.dynamicAlpha()));
            // the page has the white texel too: the shapes between the texts of a window, which are on this page, ride on it
            rt::SetSolidAlternate(atlas_.dynamicTexture(),
                    { 0.5f / static_cast<float>(atlas_.dynamicWidth()), 0.5f / static_cast<float>(atlas_.dynamicHeight()) });
        }
    }

    rt::WidgetApp& app = widgets();
    app.setTextureUpload(
            [this](const unsigned char* p, int w, int h) {
                const auto texture = createTexture(w, h, p);
                if (texture) uploadedTextures_.push_back(texture);
                return texture;
            });
    app.setTextureUpdate([this](rt::TextureHandle t, const unsigned char* p, int w, int h)
            { return updateTexture(t, p, w, h); });
    app.setTextureUploadA8(
            [this](const unsigned char* p, int w, int h)
            {
                const auto texture = createTextureA8(w, h, p);
                if (texture) uploadedTextures_.push_back(texture);
                return texture;
            });
    app.setTextureUpdateA8(
            [this](rt::TextureHandle t, const unsigned char* p, int w, int h)
            { return updateTextureA8(t, p, w, h); });
    app.setTextureUpdateA8Region(
            [this](rt::TextureHandle t, const unsigned char* p, int x, int y, int w, int h, int stride)
            { return updateTextureA8Region(t, p, x, y, w, h, stride); });
    app.setTextureDestroy([this](rt::TextureHandle t) {
        for (auto it = uploadedTextures_.begin(); it != uploadedTextures_.end(); ++it)
        {
            if (it->value != t.value) continue;
            uploadedTextures_.erase(it);
            break;
        }
        destroyTexture(t);
    });

    applyPlacement(main_, config.placement);
    return true;
}

void App::applyPlacement(Window *w, const Placement &p)
{
    if (!w || !w->platform)
        return;
    PlatformWindow *pw = w->platform;
    if (p.alwaysOnTop)
        window_set_always_on_top(pw, true);
    if (p.opacity < 1.0f)
        window_set_opacity(pw, p.opacity < 0.0f ? 0.0f : p.opacity);
    if (p.state == 1)
        window_maximize(pw);
    else if (p.state == 2)
        window_minimize(pw);
    setScale(w, p.scale);
}

void App::setScale(Window *w, float scale)
{
    if (!w)
        return;
    w->scale = scale > 0.25f ? (scale < 8.0f ? scale : 8.0f) : 1.0f;
    widgets().requestLayout();
}

bool App::supportsWindows() const
{
    return main_ && useGl_ && !systemLoop_;
}

App::Window *App::openWindow(const WindowDesc &desc)
{
    if (!supportsWindows())
        return nullptr;
    Window *parent = desc.parent ? desc.parent : main_;
    if (!isOpen(parent))
        return nullptr;

    WindowConfig cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.title = desc.title;
    cfg.width = desc.width;
    cfg.height = desc.height;
    cfg.x = desc.placement.x;
    cfg.y = desc.placement.y;
    cfg.monitor = desc.placement.monitor;
    cfg.mode = static_cast<WindowMode>(desc.placement.mode);
    cfg.resizable = desc.placement.resizable;
    cfg.undecorated = !desc.placement.decorated;
    cfg.vsync = false; // one vsync wait per frame, on the main window
    cfg.render = RENDER_GL;
    cfg.gl.profile = GL_PROFILE_CORE;
    cfg.gl.major = gl_.versionMajor();
    cfg.gl.minor = gl_.versionMinor();
    cfg.kind = !desc.dialog ? WINDOW_KIND_NORMAL : desc.placement.kind == 2 ? WINDOW_KIND_UTILITY : WINDOW_KIND_DIALOG;
    cfg.parent = desc.dialog ? parent->platform : nullptr;
    PlatformWindow *pw = window_create(&cfg);
    if (!pw)
        return nullptr;

    Window *w = new Window();
    w->platform = pw;
    w->parent = parent;
    w->dialog = desc.dialog;
    w->modal = desc.dialog && desc.modal;
    w->background = desc.background;
    w->resizable_ = desc.placement.resizable;
    windows_.push_back(w);
    makeCurrent(w);
    applyPlacement(w, desc.placement);
    return w;
}

bool App::setTitleBar(rt::TitleBar *bar, Window *w)
{
    if (!w)
        w = main_;
    if (!w || !w->platform || w->adopted)
        return false;
    if (w->titleBar_ == bar)
        return true;
    if (w->titleBar_)
    {
        w->titleBar_->destroyed.disconnect(w->titleSlots_[0]);
        w->titleBar_->minimizeClicked.disconnect(w->titleSlots_[1]);
        w->titleBar_->maximizeClicked.disconnect(w->titleSlots_[2]);
        w->titleBar_->closeClicked.disconnect(w->titleSlots_[3]);
    }
    if (!bar)
    {
        dropTitleBar(w);
        return true;
    }
    w->titleBar_ = bar;
    PlatformWindow *pw = w->platform;
    w->titleSlots_[0] = bar->destroyed.connect([this, w] { dropTitleBar(w); });
    w->titleSlots_[1] = bar->minimizeClicked.connect([pw] { window_minimize(pw); });
    w->titleSlots_[2] = bar->maximizeClicked.connect([pw] {
        if (window_is_maximized(pw))
            window_restore(pw);
        else
            window_maximize(pw);
    });
    w->titleSlots_[3] = bar->closeClicked.connect([pw] { window_set_should_close(pw, true); });
    window_set_decorated(pw, false);
    window_set_hit_test(pw, &App::titleHit, this);
    return true;
}

void App::dropTitleBar(Window *w)
{
    w->titleBar_ = nullptr;
    if (!w->platform)
        return;
    window_set_hit_test(w->platform, nullptr, nullptr);
    if (!w->closing && !w->closeRequested())
        window_set_decorated(w->platform, true);
}

HitTestResult App::titleHit(PlatformWindow *pw, int x, int y, void *user)
{
    App *app = static_cast<App *>(user);
    Window *w = nullptr;
    for (Window *each : app->windows_)
        if (each->platform == pw)
            w = each;
    if (!w || !w->titleBar_ || w->closing)
        return HIT_NORMAL;

    if (w->resizable_ && !window_is_maximized(pw) && window_get_mode(pw) == WINDOW_WINDOWED)
    {
        const int edge = 5, corner = 12;
        int width = 0, height = 0;
        window_get_size(pw, &width, &height);
        const bool left = x < edge, right = x >= width - edge, top = y < edge, bottom = y >= height - edge;
        if (left || right || top || bottom)
        {
            const bool nearLeft = x < corner, nearRight = x >= width - corner, nearTop = y < corner, nearBottom = y >= height - corner;
            if (nearTop && nearLeft) return HIT_RESIZE_TOPLEFT;
            if (nearTop && nearRight) return HIT_RESIZE_TOPRIGHT;
            if (nearBottom && nearLeft) return HIT_RESIZE_BOTTOMLEFT;
            if (nearBottom && nearRight) return HIT_RESIZE_BOTTOMRIGHT;
            return left ? HIT_RESIZE_LEFT : right ? HIT_RESIZE_RIGHT : top ? HIT_RESIZE_TOP : HIT_RESIZE_BOTTOM;
        }
    }

    // The platform reads the events of all the windows together: the widgets of this one may not be the current ones.
    Window *before = app->current_;
    app->makeCurrent(w);
    const float k = app->accelerated() && w->scale > 0 ? w->scale : 1.0f;
    const bool drag = w->titleBar_->isDragArea(static_cast<float>(x) / k, static_cast<float>(y) / k);
    app->makeCurrent(before);
    return drag ? HIT_DRAG : HIT_NORMAL;
}

void App::closeWindow(Window *w)
{
    if (w && isOpen(w))
        w->closing = true;
}

bool App::isOpen(const Window *w) const
{
    for (const Window *x : windows_)
        if (x == w)
            return !x->closing;
    return false;
}

void App::makeCurrent(Window *w)
{
    if (!w || w == current_)
        return;
    rt::WidgetApp &app = widgets();
    if (current_)
        app.swapSurface(current_->surface); // live state out, to the old window
    app.swapSurface(w->surface);            // the new window's state in
    current_ = w;
}

bool App::blockedByModal(const Window *w) const
{
    for (const Window *x : windows_)
        if (x != w && x->modal && !x->closing)
            for (const Window *p = x->parent; p; p = p->parent)
                if (p == w)
                    return true;
    return false;
}

void App::destroyWindow(Window *w)
{
    makeCurrent(w);
    if (useGl_) window_make_current_on(w->platform, main_->platform);
    widgets().releaseSurface();
    if (w == main_)
    {
        for (auto texture : uploadedTextures_) destroyTexture(texture);
        uploadedTextures_.clear();
        destroyTexture(atlas_.texture());
        if (atlas_.dynamicEnabled())
            destroyTexture(atlas_.dynamicTexture());
        gl_.shutdown();
    }
    if (!w->adopted)
        window_destroy(w->platform);
    w->platform = nullptr;
    // The live state is now empty; whoever becomes current next swaps its own in.
    current_ = nullptr;
    delete w;
}

void App::run()
{
    statsTime_ = lastFrame_ = time_seconds();
    if (systemLoop_)
    {
        app_run(main_->platform, &App::frameThunk, this);
        return;
    }
    while (pump())
    {
    }
}

void App::frameThunk(PlatformWindow*, void* user)
{
    App *app = static_cast<App *>(user);
    app->mainCloses();
    app->frameWindow(app->main_, true);
    app->updateStats();
}

void App::requestCapture(ct::Function<void(const uint32_t *, int, int)> fn)
{
    capture_ = static_cast<ct::Function<void(const uint32_t *, int, int)> &&>(fn);
}

// ZEN_NO_DRAW=<fps> (a measuring switch): every frame does all its work (input, the widgets' update and paint, the draw data) but
// nothing is rasterised or presented; the loop then waits to keep <fps> frames a second (default 60), as the vsync of a swap would.
static double noDrawFps()
{
    static const double fps = []() {
        const char *v = getenv("ZEN_NO_DRAW");
        if (!v)
            return 0.0;
        double f = atof(v);
        return f > 0 ? f : 60.0;
    }();
    return fps;
}

bool App::mainCloses()
{
    if (!main_->closeRequested()) return false;
    if (!closeFilter_ || closeFilter_()) return true;
    window_set_should_close(main_->platform, false);
    return false;
}

bool App::pump(bool skipBlocked)
{
    if (!main_ || main_->closing || mainCloses())
        return false;
    // Windows may be opened or closed by widget handlers during the frame:
    // go by index, and destroy only afterwards.
    bool painted = false;
    int sleepMs = -1; // how long the loop may sleep: the soonest any window needs a frame; -1: no time limit, only an event or a wake
    for (size_t i = 0; i < windows_.size(); ++i)
    {
        Window *w = windows_[i];
        if (w->closing)
            continue;
        if (w != main_ && w->closeRequested())
        {
            w->closing = true;
            continue;
        }
        const bool blocked = blockedByModal(w);
        if (window_text_input_active(w->platform) == blocked)
        {
            if (blocked) window_text_input_stop(w->platform);
            else window_text_input_start(w->platform);
        }
        if (skipBlocked && blocked)
        {
            window_begin_frame(w->platform);
            ::Event ignored;
            while (poll_event(w->platform, &ignored)) {}
            if (w->composing_ && w->textInputWidget_)
            {
                makeCurrent(w);
                if (auto* focused = widgets().focused()) focused->onPreEdit({}, 0);
            }
#ifdef IGUI_ZEN_IMMEDIATE_INPUT
            if (w == main_ && immediateInput_ && w->immediateTextInput_)
                immediateInput_->pushEvent(ig::Event::focusLost());
#endif
            w->composing_ = w->immediateTextInput_ = false;
            w->discardPreEdit_ = w->resetIme_ = false;
            w->textInputWidget_ = nullptr;
            w->textInputRect_ = {};
            continue;
        }
        if (probe_ && w == main_)
            probe_(0, probeUser_);
        window_begin_frame(w->platform);
        idleWaitMs_ = -1;
        if (frameWindow(w, false))
        {
            if (noDrawFps() > 0)
            {
                // (a wake or an event ends a wait early: wait again until the frame's time)
                static double nextFrame = 0;
                double now = time_seconds();
                const double period = 1.0 / noDrawFps();
                if (nextFrame < now - period)
                    nextFrame = now;
                while ((now = time_seconds()) < nextFrame)
                    idleWait(static_cast<int>((nextFrame - now) * 1000.0) + 1);
                nextFrame += period;
            }
            else
            {
                presentWindow(w);
                lastPresent_ = time_seconds();
            }
            painted = true;
            if (probe_ && w == main_)
                probe_(3, probeUser_);
        }
        else if (idleWaitMs_ >= 0 && (sleepMs < 0 || idleWaitMs_ < sleepMs))
            sleepMs = idleWaitMs_;
    }
    // Nothing was painted: the window is idle. Wait for an event of any window, for a wake from another thread, or for the time the
    // widgets asked a frame for; what the wait took is handed to every window's next frame (IO::idleSeconds: it is not animation time).
    if (!painted && windows_.size() > 0)
    {
        if (showStats_ && (sleepMs < 0 || sleepMs > 1000)) sleepMs = 1000; // the title with the frame rate is written once a second
        if (maxIdleMs_ >= 0 && (sleepMs < 0 || sleepMs > maxIdleMs_)) sleepMs = maxIdleMs_;
        if (sleepMs != 0)
        {
            const double before = time_seconds();
            idleWait(sleepMs);
            const double slept = time_seconds() - before;
            if (slept > 0.0)
                for (Window *w : windows_)
                    w->idleSlept += slept;
        }
    }
    for (size_t i = windows_.size(); i-- > 1;)
    {
        Window *w = windows_[i];
        if (!w->closing)
            continue;
        // Children of a closing window close with it.
        for (Window *x : windows_)
            if (x->parent == w)
                x->closing = true;
        destroyWindow(w);
        windows_.erase(windows_.begin() + static_cast<ptrdiff_t>(i));
    }
    if (!current_)
        makeCurrent(main_);
    updateStats();
    return !mainCloses();
}

float App::scaleOf(PlatformWindow *pw) const
{
    for (const Window *w : windows_)
        if (w->platform == pw)
            return accelerated() && w->scale > 0 ? w->scale : 1.0f;
    return 1.0f;
}

void App::feedInput(PlatformWindow *pw)
{
    rt::IO &io = rt::GetIO();
    // The modifiers from the keys the platform says are down (a read of memory): key_mods() also asks the X server for the lock keys
    // (XkbGetState, a round trip that the frame waits for, and allocations), which nothing here uses.
    io.keyShift = key_down(pw, KEY_LEFT_SHIFT) || key_down(pw, KEY_RIGHT_SHIFT);
    io.keyCtrl = key_down(pw, KEY_LEFT_CONTROL) || key_down(pw, KEY_RIGHT_CONTROL);
    io.keyAlt = key_down(pw, KEY_LEFT_ALT) || key_down(pw, KEY_RIGHT_ALT);
    io.keySuper = key_down(pw, KEY_LEFT_SUPER) || key_down(pw, KEY_RIGHT_SUPER);

    ::Event e;
    if (pw == main_->platform && !early_.empty())
    {
        ct::Vector<::Event> early;
        early.swap(early_);
        for (const ::Event& kept : early)
            handleEvent(pw, kept, io);
    }
    while (poll_event(pw, &e))
        handleEvent(pw, e, io);
#ifdef IGUI_ZEN_IMMEDIATE_INPUT
    if (pw == main_->platform && immediateInput_ && immediateInput_->enabled() && immediateButtons_)
        for (int i = 0; i < 3; ++i)
            if (immediateButtons_ & (1u << i)) io.mouseDown[i] = false;
#endif
}

#ifdef IGUI_ZEN_IMMEDIATE_INPUT
void App::bindImmediateInput(ig::Context* context, ig::Rect region)
{
    if (context == immediateInput_ && region.x == immediateRegion_.x && region.y == immediateRegion_.y &&
            region.w == immediateRegion_.w && region.h == immediateRegion_.h) return;
    if (context != immediateInput_)
    {
        immediateInput_ = context;
        immediateKeyboard_ = context && (region.w <= 0.0f || region.h <= 0.0f);
        immediateButtons_ = 0;
        if (immediateKeyboard_ && main_ && current_ == main_) widgets().setFocused(nullptr);
    }
    immediateRegion_ = region;
    if (main_) main_->textInputRect_ = {};
}
#endif

void App::handleEvent(PlatformWindow *pw, const ::Event& e, rt::IO& io)
{
    if (eventHook_) eventHook_(e);
    auto& w = *current_;
    if (e.type == EVENT_KEY && e.data.key.down)
    {
        if (e.data.key.key == KEY_ESCAPE && w.composing_)
        {
            w.composing_ = false;
            w.discardPreEdit_ = w.resetIme_ = true;
            io.setPreEdit("", 0);
#ifdef IGUI_ZEN_IMMEDIATE_INPUT
            if (&w == main_ && immediateInput_ && immediateKeyboard_)
                immediateInput_->pushEvent(ig::Event::textEditing({}, 0));
#endif
            return;
        }
        if (e.data.key.key != KEY_ESCAPE) w.discardPreEdit_ = false;
    }
    else if (e.type == EVENT_TEXT_EDIT)
    {
        if (w.discardPreEdit_ && e.data.edit.text[0]) return;
        w.discardPreEdit_ = false;
        w.composing_ = e.data.edit.text[0] != '\0';
    }
    else if (e.type == EVENT_CHAR)
        w.composing_ = w.discardPreEdit_ = false;
    else if (e.type == EVENT_WINDOW_FOCUS && !e.data.focus.gained)
        w.composing_ = w.discardPreEdit_ = false;
#ifdef IGUI_ZEN_IMMEDIATE_INPUT
    if (immediateInput_ && immediateInput_->enabled() && pw == main_->platform)
    {
        const float scale = scaleOf(pw);
        const bool pointer = e.type == EVENT_MOUSE_MOVE || e.type == EVENT_MOUSE_BUTTON || e.type == EVENT_MOUSE_WHEEL;
        const bool whole = immediateRegion_.w <= 0.0f || immediateRegion_.h <= 0.0f;
        const bool positioned = e.type == EVENT_MOUSE_MOVE || e.type == EVENT_MOUSE_BUTTON;
        int mx = 0, my = 0;
        if (e.type == EVENT_MOUSE_WHEEL && !whole) mouse_position(pw, &mx, &my);
        const float x = (positioned ? e.data.mouse.x : mx) / scale;
        const float y = (positioned ? e.data.mouse.y : my) / scale;
        const bool inside = pointer && (whole || immediateRegion_.contains(x, y));
        unsigned buttonBit = 0;
        if (e.type == EVENT_MOUSE_BUTTON)
            buttonBit = e.data.mouse.button == MOUSE_LEFT ? 1u : e.data.mouse.button == MOUSE_RIGHT ? 2u
                                                                   : e.data.mouse.button == MOUSE_MIDDLE ? 4u : 0u;
        if (e.type == EVENT_MOUSE_BUTTON && e.data.mouse.down && immediateKeyboard_ != inside)
        {
            immediateKeyboard_ = inside;
            if (inside) widgets().setFocused(nullptr);
            else immediateInput_->pushEvent(ig::Event::focusLost());
        }
        const bool release = buttonBit && !e.data.mouse.down;
        bool route = immediateKeyboard_ || e.type == EVENT_WINDOW_FOCUS;
        if (pointer)
            route = release ? (immediateButtons_ & buttonBit) != 0
                            : inside || (e.type == EVENT_MOUSE_MOVE && immediateButtons_);
        if (e.type == EVENT_MOUSE_MOVE && !route)
            immediateInput_->pushEvent(immediateEvent(e, scale, {immediateRegion_.x, immediateRegion_.y}, io));
        if (route)
        {
            const auto event = immediateEvent(e, scale, {immediateRegion_.x, immediateRegion_.y}, io);
            if (event.type != EventType::None) immediateInput_->pushEvent(event);
            if (buttonBit)
            {
                if (e.data.mouse.down) immediateButtons_ |= buttonBit;
                else immediateButtons_ &= ~buttonBit;
            }
            if (e.type == EVENT_WINDOW_FOCUS && !e.data.focus.gained) immediateButtons_ = 0;
            // Shortcuts of the retained widgets still see the keys the immediate
            // widgets only report, and every key coming up.
            const bool reported = event.type == EventType::KeyUp ||
                    (event.type == EventType::KeyDown && event.key > KeyCode::Insert);
            if (reported) widgets().requestFrame();
            else if (e.type != EVENT_WINDOW_FOCUS && event.type != EventType::None)
            {
                widgets().requestFrame();
                if (pointer)
                {
                    io.mouseX = io.mouseY = -1.0f;
                    if (buttonBit)
                        for (int i = 0; i < 3; ++i)
                            if (buttonBit & (1u << i)) io.mouseDown[i] = false;
                }
                return;
            }
        }
    }
#endif
    if (e.type == EVENT_MOUSE_WHEEL)
    {
        io.mouseWheelX += e.data.wheel.x;
        io.mouseWheelY += e.data.wheel.y;
    }
    else if (e.type == EVENT_WINDOW_DROP)
    {
        ct::Vector<rt::String> paths;
        for (int i = 0; i < e.data.drop.count; ++i)
            paths.push_back(rt::String(e.data.drop.paths[i]));
        int dx = 0, dy = 0;
        mouse_position(pw, &dx, &dy);
        io.addDropEvent(static_cast<float>(dx) / scaleOf(pw), static_cast<float>(dy) / scaleOf(pw), paths);
    }
    else if (e.type == EVENT_MOUSE_MOVE)
    {
        // the pointer's way across the frame: a press is where the pointer was, not where the frame ends
        io.addMouseMoveEvent(static_cast<float>(e.data.mouse.x) / scaleOf(pw), static_cast<float>(e.data.mouse.y) / scaleOf(pw));
    }
    else if (e.type == EVENT_MOUSE_BUTTON)
    {
        // a press and a release between two frames are both here (the polled state holds the press for a
        // frame, so a tap was a click a frame late)
        const int button = e.data.mouse.button == MOUSE_LEFT ? 0 : (e.data.mouse.button == MOUSE_RIGHT ? 1 : (e.data.mouse.button == MOUSE_MIDDLE ? 2 : -1));
        if (button >= 0)
            io.addMouseButtonEvent(static_cast<float>(e.data.mouse.x) / scaleOf(pw), static_cast<float>(e.data.mouse.y) / scaleOf(pw), button,
                    e.data.mouse.down);
    }
    else if (e.type == EVENT_CHAR)
    {
        const uint32_t c = e.data.codepoint;
        if (c >= 32u && c != 127u) io.addInputCharacter(c);
    }
    else if (e.type == EVENT_TEXT_EDIT)
    {
        io.setPreEdit(e.data.edit.text, e.data.edit.cursor);
    }
    else if (e.type == EVENT_WINDOW_FOCUS && !e.data.focus.gained)
    {
        io.setPreEdit("", 0);
    }
    else if (e.type == EVENT_KEY)
    {
        const int key = sdlKey(e.data.key.key);
        if (key == 0) return;
        const int scancode = key == rt::Key::F1 ? 58 : e.data.key.scancode;
        // the modifiers the key was pressed with (the event's own): the ones read at the start of the frame
        // miss a Ctrl+A whose Ctrl was pressed and released inside it
        const int keyMods = e.data.key.mods;
        io.addKeyEvent(key, scancode, (keyMods & KEYMOD_SHIFT) != 0, (keyMods & KEYMOD_CTRL) != 0, (keyMods & KEYMOD_ALT) != 0,
                e.data.key.down, (keyMods & KEYMOD_SUPER) != 0);
    }
}

// The one place the loop waits when no window painted: until the platform has an event for one of its windows, or platform_wake() was
// called (WidgetApp::requestFrameFromAnyThread does, through IO::wakeLoop), or `ms` milliseconds have passed (the soonest a window said
// it needs a frame: a caret to flip, a tooltip that is due; negative: nothing waits for time, no limit). Before platform_wait_events
// (zen_plataform 743ea31) this was a sleep of 8 ms at most: ~120 wake-ups a second with nothing happening, and up to 8 ms of latency for
// an event (docs/ROUND9.md); it is now 1 or 2 wake-ups a second (a flipping caret) or none, and an event is served as it arrives
// (docs/ROUND11.md). The wait may return early (a signal, a key held down, the backend's own work): pump() goes round again and asks
// the widgets how long is left.
void App::idleWait(int ms)
{
    platform_wait_events(ms < 0 ? -1.0 : static_cast<double>(ms) / 1000.0);
}

void App::wake()
{
    platform_wake();
}

void App::updateTextInput(Window& w, bool blocked)
{
    const rt::Widget* target = blocked ? nullptr : widgets().textInputWidget();
    bool immediate = false;
    ig::Rect rect;
#ifdef IGUI_ZEN_IMMEDIATE_INPUT
    immediate = !blocked && &w == main_ && immediateKeyboard_ && immediateInput_ && immediateInput_->enabled() &&
            immediateInput_->wantsTextInput();
    if (immediate)
    {
        target = nullptr;
        rect = immediateInput_->textInputRect();
        rect.x += immediateRegion_.x;
        rect.y += immediateRegion_.y;
    }
#endif
    if (!blocked && w.resetIme_)
    {
        window_text_input_stop(w.platform);
        window_text_input_start(w.platform);
        w.resetIme_ = false;
        w.textInputRect_ = {};
    }
    if (target != w.textInputWidget_ || immediate != w.immediateTextInput_)
    {
        w.textInputWidget_ = target;
        w.immediateTextInput_ = immediate;
        w.textInputRect_ = {};
    }

    if (target) rect = target->textInputRect();
    else if (!immediate) return;
    const float scale = accelerated() && w.scale > 0.0f ? w.scale : 1.0f;
    const int x = static_cast<int>(rect.x * scale);
    const int y = static_cast<int>(rect.y * scale);
    const int width = static_cast<int>(rect.w * scale + 0.5f);
    const int height = static_cast<int>(rect.h * scale + 0.5f);
    if (rect.h > 0.0f && (x != w.textInputRect_.x || y != w.textInputRect_.y ||
            width != w.textInputRect_.w || height != w.textInputRect_.h))
    {
        window_set_text_input_rect(w.platform, x, y, width > 0 ? width : 1, height > 0 ? height : 1);
        w.textInputRect_ = {static_cast<float>(x), static_cast<float>(y), static_cast<float>(width), static_cast<float>(height)};
    }
}

static int shotFrameWanted();

bool App::frameWindow(Window *w, bool driven)
{
    makeCurrent(w);
    PlatformWindow *pw = w->platform;
    rt::IO &io = rt::GetIO();

    int sw = 0, sh = 0;
    window_get_size(pw, &sw, &sh);
    int mx = 0, my = 0;
    mouse_position(pw, &mx, &my);
    if (w->titleBar_)
    {
        w->titleBar_->setMaximized(window_is_maximized(pw));
        w->titleBar_->setActive(window_is_focused(pw));
    }
    // The UI works in units `scale` times bigger than the window's own: the
    // rasteriser stretches the draw data to the framebuffer.
    const float k = accelerated() && w->scale > 0 ? w->scale : 1.0f;

    // The time since this window's last frame, less what the loop spent asleep (pump(): IO::idleSeconds, for the application's clock and
    // the tooltip delay, not for animations); what is left is capped, so a stall (a window being dragged) does not make an animation jump.
    const double now = time_seconds();
    const double dt = now - (w->lastFrame > 0.0 ? w->lastFrame : lastFrame_);
    const double slept = w->idleSlept < dt ? w->idleSlept : (dt > 0.0 ? dt : 0.0);
    w->idleSlept = 0.0;
    w->lastFrame = now;
    if (w == main_)
        lastFrame_ = now;
    const double awake = dt - slept;
    io.deltaTime = static_cast<float>(awake > 0.1 ? 0.1 : (awake > 0.0 ? awake : 0.0));
    io.idleSeconds = static_cast<float>(slept);
    io.displayWidth = static_cast<float>(sw) / k;
    io.displayHeight = static_cast<float>(sh) / k;
    io.nativeBackend = useGl_ ? static_cast<int>(gl_.nativeBackend()) : 0;
    io.nativeSamples = useGl_ ? gl_.targetSamples() : 0;
    io.retainedMeshes = useGl_;
    if (accelerated() && w == main_ && io.displayWidth > 0.0f)
    {
        // Device pixels per UI unit (the screen's content scale times the UI scale): the text is
        // rasterised at that density and measured back in UI units, so it is as sharp as the screen.
        int fbW = 0, fbH = 0;
        window_get_framebuffer_size(pw, &fbW, &fbH);
        if (fbW > 0)
            atlas_.setPixelScale(std::floor(static_cast<float>(fbW) / io.displayWidth * 16.0f + 0.5f) / 16.0f);
    }
    const bool blocked = blockedByModal(w);
    if (blocked)
    {
        // A modal child has the input: drop this window's events, no buttons,
        // and the mouse out of reach so nothing hovers.
        ::Event e;
        while (poll_event(pw, &e))
        {
        }
        if (w->textInputWidget_) io.setPreEdit("", 0);
        w->composing_ = w->discardPreEdit_ = w->resetIme_ = false;
#ifdef IGUI_ZEN_IMMEDIATE_INPUT
        if (w->immediateTextInput_ && immediateInput_)
            immediateInput_->pushEvent(ig::Event::focusLost());
#endif
        io.mouseX = -1.0f;
        io.mouseY = -1.0f;
        io.mouseDown[0] = io.mouseDown[1] = io.mouseDown[2] = false;
    }
    else
    {
        io.mouseX = static_cast<float>(mx) / k;
        io.mouseY = static_cast<float>(my) / k;
        io.mouseDown[0] = mouse_button_down(pw, MOUSE_LEFT);
        io.mouseDown[1] = mouse_button_down(pw, MOUSE_RIGHT);
        io.mouseDown[2] = mouse_button_down(pw, MOUSE_MIDDLE);
        feedInput(pw);
    }
    if (w == main_)
    {
        if (inputHook_) inputHook_(frameIndex_, io);
        ++frameIndex_;
    }

    rt::NewFrame();
    widgets().update(io);
    if (w == main_ && frameCallback_)
    {
        if (useGl_) window_make_current(main_->platform);
        frameCallback_(io.deltaTime);
    }
    // A frame in which nothing changed is not painted or presented: what the window shows is what the last one drew. Not when the
    // application changes what is drawn behind the widgets' back (callbacks), when a capture or a screenshot waits for a frame, or
    // when the system owns the loop.
    // (ZEN_SCREENSHOT_FRAME=0 or less: no frame is ever saved, so none is waited for: a host that sets ZEN_SCREENSHOT for its other effects)
    static const bool shotWanted = getenv("ZEN_SCREENSHOT") != nullptr && shotFrameWanted() > 0;
    const bool skippable = skipIdle_ && !systemLoop_ && !capture_ && !shotWanted && (skipWithCallbacks_ || (!frameCallback_ && !afterRenderCallback_));
    const bool wanted = widgets().needsFrame();
    const bool held = skippable && wanted && noDrawFps() <= 0 && !frameReady(w);
    if (held || (skippable && !wanted))
    {
        updateTextInput(*w, blockedByModal(w));
        rt::Render(); // (it clears what the frame consumed of the input: the wheel, the typed text)
        // when time alone needs the next frame (-1: nothing does: pump() may wait for an event without a limit)
        idleWaitMs_ = widgets().nextFrameInMs();
        if (held)
        {
            // until the display takes a frame (it ends the wait) or the interval has passed
            idleWaitMs_ = 1000;
            const double left = w == main_ ? minFrameMs_ - (time_seconds() - lastPaintStart_) * 1000.0 : 0.0;
            if (left > 0.0)
                idleWaitMs_ = static_cast<int>(left) + 1;
        }
        (void)driven;
        return false;
    }
    struct Rendering
    {
        bool &flag;
        explicit Rendering(bool &f) : flag(f) { flag = true; }
        ~Rendering() { flag = false; }
    } rendering(rendering_);
    if (w == main_)
        lastPaintStart_ = time_seconds();
    widgets().paint(*rt::GetDrawData(), font_, nullptr);
    updateTextInput(*w, blockedByModal(w));
    if (atlas_.dynamicDirty())
    {
        // A glyph was rasterised while painting: the page goes up before the frame is drawn.
        // (RGBA once a colour glyph is on it: the same texture takes the four bytes a pixel, see FontAtlas::dynamicColor)
        if (atlas_.dynamicColor())
            updateTexture(atlas_.dynamicTexture(), atlas_.dynamicPixels(), atlas_.dynamicWidth(), atlas_.dynamicHeight());
        else
        {
            // The rectangle that changed when it is known, the whole page otherwise.
            int x = 0, y = 0, width = 0, height = 0;
            const int stride = atlas_.dynamicWidth();
            if (!atlas_.dynamicDirtyRect(x, y, width, height) ||
                    !updateTextureA8Region(atlas_.dynamicTexture(),
                            atlas_.dynamicAlpha() + static_cast<size_t>(y) * static_cast<size_t>(stride) + x, x, y,
                            width, height, stride))
                updateTextureA8(atlas_.dynamicTexture(), atlas_.dynamicAlpha(), stride, atlas_.dynamicHeight());
        }
        atlas_.clearDynamicDirty();
    }
    rt::Render();
    if (probe_ && w == main_)
        probe_(1, probeUser_);
    if (!blocked)
        mouse_set_cursor(pw, cursorShape(io.wantedCursor));

    if (noDrawFps() > 0)
    {
    }
    else if (accelerated())
    {
        renderGl(w);
        if (w == main_)
        {
            rt::KeepFrame();
            window_get_framebuffer_size(pw, &keptWidth_, &keptHeight_);
        }
    }
    else
        framePixels();
    if (probe_ && w == main_)
        probe_(2, probeUser_);
    ++paintedFrames_;
    (void)driven;
    return true;
}

bool App::frameReady(const Window *w) const
{
    if (w == main_ && minFrameMs_ > 0.0 && (time_seconds() - lastPaintStart_) * 1000.0 < minFrameMs_)
        return false;
    return !accelerated() || window_frame_ready(w->platform);
}

double App::secondsSinceLastPresent() const
{
    return time_seconds() - lastPresent_;
}

bool App::presentLastFrame(Window *w)
{
    if (!accelerated() || systemLoop_ || !w || w != main_ || current_ != w || rendering_ || w->closing || noDrawFps() > 0)
        return false;
    rt::DrawData *kept = rt::GetKeptDrawData();
    if (!kept || !window_frame_ready(w->platform))
        return false;
    int width = 0, height = 0;
    window_get_framebuffer_size(w->platform, &width, &height);
    if (width <= 0 || height <= 0 || width != keptWidth_ || height != keptHeight_)
        return false;
    if (external_)
        external_->render(*kept, width, height, w->background);
    else
    {
        window_make_current(w->platform);
        gl_.render(*kept, width, height, w->background);
    }
    presentWindow(w);
    lastPresent_ = time_seconds();
    return true;
}

float App::readInputEarly(float *pointerX, float *pointerY)
{
    if (!main_ || main_->closing || systemLoop_)
        return 0;
    PlatformWindow *pw = main_->platform;
    const size_t before = early_.size();
    window_begin_frame(pw);
    ::Event e;
    while (poll_event(pw, &e))
        early_.push_back(e);
    if (early_.size() != before)
        wake(); // (the frame that takes them must come, whatever the loop would wait for)
    int x = 0, y = 0;
    mouse_position(pw, &x, &y);
    *pointerX = static_cast<float>(x) / scaleOf(pw);
    *pointerY = static_cast<float>(y) / scaleOf(pw);
    if (key_down(pw, KEY_LEFT_SHIFT) || key_down(pw, KEY_RIGHT_SHIFT) || key_down(pw, KEY_LEFT_CONTROL) || key_down(pw, KEY_RIGHT_CONTROL) ||
        key_down(pw, KEY_LEFT_ALT) || key_down(pw, KEY_RIGHT_ALT))
        return 0;
    float wheel = 0;
    for (const ::Event& kept : early_)
        if (kept.type == EVENT_MOUSE_WHEEL)
            wheel += kept.data.wheel.y;
    return wheel;
}

void App::dropLastFrame()
{
    if (current_)
        rt::DropKeptFrame();
}

void App::updateStats()
{
    ++statsFrames_;
    const double elapsed = time_seconds() - statsTime_;
    if (elapsed >= 1.0 && !showStats_) statsTime_ = time_seconds();
    else if (elapsed >= 1.0)
    {
        int fbW = 0, fbH = 0;
        window_get_framebuffer_size(main_->platform, &fbW, &fbH);
        char title[160];
        if (external_)
            snprintf(title, sizeof title, "%dx%d - %.0f fps", fbW, fbH, statsFrames_ / elapsed);
        else if (useGl_)
            snprintf(title, sizeof title, "%dx%d - OpenGL - %.0f fps", fbW, fbH,
                    statsFrames_ / elapsed);
        else
            snprintf(title, sizeof title, "%dx%d - AA %dx%d - %.0f fps - raster %.2f ms (%d/%d frames)", fbW, fbH,
                     raster_.samples(), raster_.samples(), statsFrames_ / elapsed,
                     rasterFrames_ ? rasterMs_ / rasterFrames_ : 0.0, rasterFrames_, statsFrames_);
        window_set_title(main_->platform, title);
        statsTime_ = time_seconds();
        rasterMs_ = 0.0;
        statsFrames_ = 0;
        rasterFrames_ = 0;
    }
}

static int& shotFrameCounter();
static int shotFrameWanted();

void App::renderGl(Window *w)
{
    int width = 0, height = 0;
    window_get_framebuffer_size(w->platform, &width, &height);
    if (width <= 0 || height <= 0)
        return;
    // One context, the main window's, draws into every window.
    if (external_)
        external_->render(*rt::GetDrawData(), width, height, w->background);
    else
    {
        if (w == main_)
            window_make_current(w->platform);
        else
            window_make_current_on(w->platform, main_->platform);
        gl_.render(*rt::GetDrawData(), width, height, w->background);
    }
    if (capture_ && w == main_)
    {
        ct::Vector<uint32_t> pixels;
        pixels.resize(static_cast<size_t>(width) * height);
        readFramebuffer(pixels.data(), width, height);
        ct::Function<void(const uint32_t *, int, int)> fn = static_cast<ct::Function<void(const uint32_t *, int, int)> &&>(capture_);
        capture_ = nullptr;
        fn(pixels.data(), width, height);
    }
    static const char *shotPath = getenv("ZEN_SCREENSHOT");
    if (shotPath && w == main_)
    {
        // Only the frame that is saved is read back (a run to measure memory waits on a far frame and must not pay a
        // framebuffer copy every frame).
        if (shotFrameCounter() + 1 != shotFrameWanted())
            ++shotFrameCounter();
        else
        {
            ct::Vector<uint32_t> pixels;
            pixels.resize(static_cast<size_t>(width) * height);
            readFramebuffer(pixels.data(), width, height);
            saveScreenshot(pixels.data(), width, height, width);
        }
    }
    if (w == main_ && afterRenderCallback_) afterRenderCallback_();
    // No window_swap here: the caller presents (pump, or app_run after the frame callback).
}

bool App::readWindowPixels(ct::Vector<uint32_t>& out, int& width, int& height)
{
    width = 0;
    height = 0;
    window_get_framebuffer_size(main_->platform, &width, &height);
    if (width <= 0 || height <= 0) return false;
    if (!accelerated())
    {
        if (!pixels_) return false;
        width = pixelsWidth_;
        height = pixelsHeight_;
        out.resize(static_cast<size_t>(width) * height);
        for (int y = 0; y < height; ++y)
            memcpy(out.data() + static_cast<size_t>(y) * width,
                    pixels_ + static_cast<size_t>(y) * pixelsStride_,
                    static_cast<size_t>(width) * sizeof(uint32_t));
        return true;
    }
    out.resize(static_cast<size_t>(width) * height);
    readFramebuffer(out.data(), width, height);
    return true;
}

void App::framePixels()
{
    PlatformWindow *pw = main_->platform;
    Framebuffer fb;
    if (!window_lock_pixels(pw, &fb))
        return;
    const double t0 = time_seconds();
    if (raster_.render(*rt::GetDrawData(), fb.pixels, fb.width, fb.height, fb.stride, main_->background))
    {
        rasterMs_ += (time_seconds() - t0) * 1000.0;
        ++rasterFrames_;
    }
    if (afterRenderCallback_)
    {
        pixels_ = fb.pixels;
        pixelsWidth_ = fb.width;
        pixelsHeight_ = fb.height;
        pixelsStride_ = fb.stride;
        afterRenderCallback_();
        pixels_ = nullptr;
    }
    window_present_pixels(pw);
    saveScreenshot(fb.pixels, fb.width, fb.height, fb.stride);
}

rt::TextureHandle App::createTexture(int w, int h, const unsigned char *rgba)
{
    if (external_)
        return external_->createTexture(w, h, rgba);
    return useGl_ ? gl_.createTexture(w, h, rgba) : raster_.createTexture(w, h, rgba);
}

void App::destroyTexture(rt::TextureHandle t)
{
    if (external_)
        external_->destroyTexture(t);
    else if (useGl_)
        gl_.destroyTexture(t);
    else
        raster_.destroyTexture(t);
}

bool App::updateTexture(rt::TextureHandle t, const unsigned char *rgba, int w, int h)
{
    if (external_)
        return external_->updateTexture(t, rgba, w, h);
    return useGl_ ? gl_.updateTexture(t, rgba, w, h) : raster_.updateTexture(t, rgba, w, h);
}

rt::TextureHandle App::createTextureA8(int w, int h, const unsigned char *alpha)
{
    if (external_)
        return external_->createTextureA8(w, h, alpha);
    return useGl_ ? gl_.createTextureA8(w, h, alpha) : raster_.createTextureA8(w, h, alpha);
}

bool App::updateTextureA8(rt::TextureHandle t, const unsigned char *alpha, int w, int h)
{
    if (external_)
        return external_->updateTextureA8(t, alpha, w, h);
    return useGl_ ? gl_.updateTextureA8(t, alpha, w, h) : raster_.updateTextureA8(t, alpha, w, h);
}

bool App::updateTextureA8Region(rt::TextureHandle t, const unsigned char *alpha, int x, int y, int w, int h, int stride)
{
    if (external_)
        return external_->updateTextureA8Region(t, alpha, x, y, w, h, stride);
    return useGl_ ? gl_.updateTextureA8Region(t, alpha, x, y, w, h, stride)
                  : raster_.updateTextureA8Region(t, alpha, x, y, w, h, stride);
}

void App::presentWindow(Window *w)
{
    if (external_ && w == main_)
        external_->present();
    else
        window_swap(w->platform);
}

void App::readFramebuffer(uint32_t *dst, int width, int height)
{
    if (external_)
        external_->readPixels(dst, width, height);
    else
        gl_.readPixels(dst, width, height);
}

static int& shotFrameCounter()
{
    static int frame = 0;
    return frame;
}

static int shotFrameWanted()
{
    static const int at = getenv("ZEN_SCREENSHOT_FRAME") ? atoi(getenv("ZEN_SCREENSHOT_FRAME")) : 30;
    return at;
}

// ZEN_SCREENSHOT=file.ppm saves the 30th frame and closes the window: a way to look at the UI without a screen grab.
void App::saveScreenshot(const uint32_t *pixels, int width, int height, int stride)
{
    static const char* shotPath = getenv("ZEN_SCREENSHOT");
    if (!shotPath || ++shotFrameCounter() != shotFrameWanted()) return;
    if (FILE* f = fopen(shotPath, "wb"))
    {
        fprintf(f, "P6\n%d %d\n255\n", width, height);
        for (int y = 0; y < height; ++y)
        {
            const uint32_t* row = pixels + static_cast<size_t>(y) * stride;
            for (int x = 0; x < width; ++x)
            {
                const unsigned char rgb[3] = { static_cast<unsigned char>(row[x] >> 16),
                    static_cast<unsigned char>(row[x] >> 8), static_cast<unsigned char>(row[x]) };
                fwrite(rgb, 1, 3, f);
            }
        }
        fclose(f);
    }
    window_set_should_close(main_->platform, true);
}

} // namespace zen
} // namespace ig
