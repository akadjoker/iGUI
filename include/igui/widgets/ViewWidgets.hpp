#pragma once

#include "Signal.hpp"
#include "Theme.hpp"
#include "Widget.hpp"
#include <ct/function.hpp>
#include <igui/widgets/String.hpp>

// ═════════════════════════════════════════════════════════════════════════════
//  FloatWindow - draggable, resizable floating panel with title bar
//
//  Usage:
//    auto* fw = app.addFloat<FloatWindow>("Inspector");
//    auto* vbox = fw->setContent<BoxLayout>(LayoutDir::Vertical);
//    fw->setFloatPos(100, 100);
//    fw->setFloatSize(300, 200);
//    fw->closed.connect([&app, fw]() { app.removeFloat(fw); });
//
//  The FloatWindow lives in WidgetApp's float layer (above stages, below popups).
// ═════════════════════════════════════════════════════════════════════════════

namespace ig
{
namespace retained
{
class FloatWindow : public Widget
{
public:
    IG_WIDGET_CLASS(FloatWindow, Widget);

    explicit FloatWindow(const String& title = "Window");
    ~FloatWindow() override;

    // ── Title bar ────────────────────────────────────────────────────────
    /// @brief Set the window title.
    void setTitle(const String& t)
    {
        title_ = t;
        markDirty();
    }
    /// @brief Get the window title.
    const String& title() const
    {
        return title_;
    }

    // ── Floating position (absolute screen coords) ───────────────────────
    /// @brief Where a window is that nobody placed; see WidgetApp::centerFloats.
    static constexpr float kUnplaced = 50.0f;
    /// @brief Set absolute screen position. The rectangle of the window is there at once (moving a
    ///        window does not change how its content is laid out, so only the rectangle moves).
    void setFloatPos(float x, float y)
    {
        floatX_ = x;
        floatY_ = y;
        rect_.x = x;
        rect_.y = y;
        markDirty();
    }
    /// @brief Get the X position.
    float floatX() const
    {
        return floatX_;
    }
    /// @brief Get the Y position.
    float floatY() const
    {
        return floatY_;
    }

    // ── Floating size ────────────────────────────────────────────────────
    /// @brief Set the floating window size. The window and its content are laid out at once, so the
    ///        rectangles are the new ones before the next frame.
    void setFloatSize(float w, float h)
    {
        floatW_ = w;
        floatH_ = h;
        layout();
        markDirty();
    }
    /// @brief Get the width.
    float floatW() const
    {
        return floatW_;
    }
    /// @brief Get the height.
    float floatH() const
    {
        return floatH_;
    }

    // ── Content widget ───────────────────────────────────────────────────
    /// @brief Create and set a content widget of type T.
    template<typename T, typename... Args>
    T* setContent(Args&&... args)
    {
        auto* w = new T(std::forward<Args>(args)...);
        setContentWidget(w);
        return w;
    }
    /// @brief Set the content widget (takes ownership).
    void setContentWidget(Widget* w);
    /// @brief Get the content widget.
    Widget* content() const
    {
        return content_;
    }

    // ── Features ─────────────────────────────────────────────────────────
    /// @brief Enable the close button.
    void setClosable(bool c)
    {
        closable_ = c;
    }
    /// @brief Enable the minimize button.
    void setMinimizable(bool m)
    {
        minimizable_ = m;
    }
    /// @brief Enable window resizing.
    void setResizable(bool r)
    {
        resizable_ = r;
    }
    /// @brief Check if the window is minimized.
    bool isMinimized() const
    {
        return minimized_;
    }
    /// @brief Set the minimized state.
    void setMinimized(bool m);

    /// @brief Set the title bar height.
    void setTitleBarHeight(float h)
    {
        if (titleBarH_ == h) return;
        titleBarH_ = h;
        markDirty();
        invalidateLayout();
    }
    /// @brief Get the title bar height.
    float titleBarHeight() const
    {
        return docked_ ? 0.0f : titleBarH_;
    }

    /// @brief A docked window is only its content: no title bar, buttons, border or resize grip. Whoever docks it gives it its
    ///        rectangle (setFloatPos, setFloatSize) and shows its title elsewhere.
    void setDocked(bool docked);
    bool isDocked() const
    {
        return docked_;
    }
    /// @brief True while the user drags the window by its title bar.
    bool isDragged() const
    {
        return dragging_;
    }

    // ── Signals ──────────────────────────────────────────────────────────
    Signal<> closed;               ///< close button clicked
    Signal<bool> minimizedChanged; ///< minimized state changed

    // ── Widget overrides ─────────────────────────────────────────────────
    void layout() override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    Vec2f sizeHint() const override;

    /// @brief The widget that gets the keyboard when the window is added.
    virtual Widget* focusOnOpen()
    {
        return nullptr;
    }

private:
    String title_;
    Widget* content_ = nullptr;
    float floatX_ = kUnplaced, floatY_ = kUnplaced;
    float floatW_ = 300, floatH_ = 200;
    float titleBarH_ = 28.0f;
    bool closable_ = true;
    bool minimizable_ = true;
    bool resizable_ = true;
    bool minimized_ = false;
    bool docked_ = false;

    // Drag state
    bool dragging_ = false;
    float dragOffX_ = 0, dragOffY_ = 0;

    // Resize state
    bool resizing_ = false;
    float resizeOffX_ = 0, resizeOffY_ = 0;
    float resizeStartW_ = 0, resizeStartH_ = 0;
    static constexpr float kResizeGrip = 12.0f;

    // Button hover: 0=none, 1=close, 2=minimize
    int hoveredBtn_ = 0;

    // Geometry helpers
    Rect titleBarRect() const;
    Rect contentRect() const;
    Rect closeButtonRect() const;
    Rect minimizeButtonRect() const;
    Rect resizeGripRect() const;
};

// ═════════════════════════════════════════════════════════════════════════════
//  Canvas - panel that clips children + custom paint callback
//
//    auto* cv = parent->createChild<Canvas>();
//    cv->setOnPaint([](PaintContext& ctx, const Rect& b) {
//        ctx.fill.SetColor(200, 50, 50, 255);
//        ctx.fillCircle(b.x + b.w * 0.5f, b.y + b.h * 0.5f, 40.f);
//    });
// ═════════════════════════════════════════════════════════════════════════════

class Canvas : public Widget
{
public:
    IG_WIDGET_CLASS(Canvas, Widget);

    Canvas() = default;

    /// @brief Set the background color.
    void setBgColor(const Color& c)
    {
        bgColor_ = c;
        markDirty();
    }
    /// @brief Get the background color.
    Color bgColor() const
    {
        return bgColor_.a > 0 ? bgColor_ : Theme::instance().panelColor;
    }

    /// @brief Set a custom paint callback.
    using PaintCallback = ct::Function<void(PaintContext& ctx, const Rect& bounds)>;
    void setOnPaint(PaintCallback cb)
    {
        onPaint_ = std::move(cb);
    }

    void layout() override;
    void paint(PaintContext& ctx) override;

private:
    Color bgColor_ = Color(0, 0, 0, 0); // alpha 0: follow the theme's panel colour
    PaintCallback onPaint_;
};

// ═════════════════════════════════════════════════════════════════════════════
//  NativeView - a rectangle the application draws into with its own GL calls
//
//    auto* view = parent->createChild<NativeView>();
//    view->setNativeDraw([](const NativeDrawInfo& info) { /* glViewport(info.rectGl...), glDrawArrays... */ }, &state);
//    view->setFallback([](PaintContext& ctx, const Rect& bounds) { /* the same thing with ctx.drawLine... */ });
//
//  When the renderer runs native draw callbacks (NativeDrawAvailable(): the OpenGL renderer does, the software rasteriser and a
//  test with no renderer do not) the callback is called where the widget is drawn, with the widget's clip as the scissor
//  (docs/DRAW-CALLBACK.md); otherwise the fallback paints, so the application picks nothing up front: the widget asks the
//  renderer when it paints. The callback runs only in frames that are painted and calling it marks nothing dirty: a view whose
//  native content changes calls requestRepaint() (or WidgetApp::requestFrame()) itself.
// ═════════════════════════════════════════════════════════════════════════════

class NativeView : public Widget
{
public:
    IG_WIDGET_CLASS(NativeView, Widget);

    NativeView() = default;

    /// @brief The native callback and the pointer it is given back (NativeDrawInfo::user). restoreState: iGUI puts back the GL
    /// state it relies on after the call (the default); false: the callback leaves the state as it found it.
    void setNativeDraw(NativeDrawFn fn, void* user = nullptr, bool restoreState = true);
    /// @brief What the widget draws where the renderer cannot run the callback (a PaintContext drawing, an image of what the
    /// callback draws...). Given the widget's absolute rectangle; the clip is already pushed. Unset: the widget draws nothing there.
    using FallbackPaint = ct::Function<void(PaintContext& ctx, const Rect& bounds)>;
    void setFallback(FallbackPaint paint);
    /// @brief Whether paint() uses the native callback now: there is one, and the renderer runs it. False: the fallback paints.
    bool isNative() const;
    /// @brief The native content changed: the next frame is painted (it does not mark the widget dirty).
    void requestRepaint();

    void paint(PaintContext& ctx) override;

private:
    NativeDrawFn fn_ = nullptr;
    void* user_ = nullptr;
    bool restore_ = true;
    FallbackPaint fallback_;
};

// ═════════════════════════════════════════════════════════════════════════════
//  ImageView - draws a TextureHandle with offset (pure display widget)
//
//    auto* iv = parent->createChild<ImageView>();
//    iv->setTexture(tex, w, h);
//    iv->setOffset(10, 20);
// ═════════════════════════════════════════════════════════════════════════════

class ImageView : public Widget
{
public:
    IG_WIDGET_CLASS(ImageView, Widget);

    ImageView() = default;

    /// @brief Set the texture, width and height.
    void setTexture(ig::retained::TextureHandle tex, int w, int h);
    /// @brief Get the texture handle.
    ig::retained::TextureHandle texture() const
    {
        return texture_;
    }

    /// @brief Draw the picture as large as its room holds, in the middle and with its aspect, with
    ///        round corners, instead of in its own size at the offset (default off: radius < 0).
    void setFit(float radius)
    {
        fitRadius_ = radius;
        markDirty();
    }
    /// @brief An icon, shown when there is no texture: in the middle, @p size large.
    void setIcon(IconId icon, float size)
    {
        icon_ = icon;
        iconSize_ = size;
        markDirty();
    }

    /// @brief Set the image offset.
    void setOffset(float ox, float oy)
    {
        // (the same offset is not a change: a host that sets it every frame does not keep frames from being skipped)
        if (offsetX_ == ox && offsetY_ == oy) return;
        offsetX_ = ox;
        offsetY_ = oy;
        markDirty();
    }
    /// @brief Get the horizontal offset.
    float offsetX() const
    {
        return offsetX_;
    }
    /// @brief Get the vertical offset.
    float offsetY() const
    {
        return offsetY_;
    }

    /// @brief Set a tint color.
    void setTint(const Color& c)
    {
        tint_ = c;
        markDirty();
    }

    void paint(PaintContext& ctx) override;

private:
    ig::retained::TextureHandle texture_;
    int texW_ = 0, texH_ = 0;
    float offsetX_ = 0, offsetY_ = 0;
    Color tint_ = Color(255, 255, 255, 255);
    float fitRadius_ = -1.0f;
    IconId icon_ = IconId::None;
    float iconSize_ = 0.0f;
};

// ═════════════════════════════════════════════════════════════════════════════
//  VideoCanvas - a video monitor: shows a frame texture with aspect fit, zoom
//  and pan, and keeps the frame<->screen mapping so overlays (Gizmo2D, crop
//  boxes) can be drawn on the image at the same scale.
//
//    auto* vc = parent->createChild<VideoCanvas>();
//    vc->setTexture(tex, 1920, 1080);          // once
//    app.updateTexture(tex, rgba, 1920, 1080); // each new frame...
//    vc->refresh();                            // ...then repaint
//
//  Wheel zooms around the cursor, left or middle drag pans, double click
//  returns to the fitted view.
// ═════════════════════════════════════════════════════════════════════════════

class VideoCanvas : public Widget
{
public:
    IG_WIDGET_CLASS(VideoCanvas, Widget);

    /// How the frame is sized at zoom 1.
    enum class Fit
    {
        Contain,
        Cover,
        Actual
    };

    VideoCanvas() = default;

    /// @brief Set the frame texture and its size in pixels.
    void setTexture(ig::retained::TextureHandle tex, int w, int h);
    ig::retained::TextureHandle texture() const
    {
        return texture_;
    }
    int frameWidth() const
    {
        return texW_;
    }
    int frameHeight() const
    {
        return texH_;
    }
    /// @brief Repaint after the texture pixels changed.
    void refresh()
    {
        markDirty();
    }

    /// @brief Pixel aspect ratio (width / height of one pixel); 1 = square.
    void setPixelAspect(float par);

    /// @brief Show the frame mirrored (first, in frame coordinates), then turned clockwise by quarters. Only the view changes: the frame size,
    /// screenToImage, imageToScreen, hoveredPixel and the box stay in the coordinates of the recorded frame. The point in the middle of the
    /// widget stays there.
    void setOrientation(int quarterTurns, bool flipX, bool flipY);
    /// 0 to 3, clockwise.
    int quarterTurns() const
    {
        return turns_;
    }
    bool flipX() const
    {
        return flipX_;
    }
    bool flipY() const
    {
        return flipY_;
    }

    /// @brief Empty space kept around the frame at zoom 1 (screen pixels), e.g. so box handles fit.
    void setMargin(float pixels)
    {
        margin_ = pixels;
        markDirty();
    }

    /// @brief Choose the base size and reset zoom and pan.
    void setFit(Fit fit);
    Fit fit() const
    {
        return fit_;
    }
    /// @brief Zoom as a multiplier over the base size (1 = unchanged).
    void setZoom(float zoom);
    float zoom() const
    {
        return zoom_;
    }
    float viewPanX() const
    {
        return panX_;
    }
    float viewPanY() const
    {
        return panY_;
    }
    void setViewTransform(float zoom, float panX, float panY)
    {
        setView(zoom, panX, panY);
    }
    /// @brief Screen pixels per frame pixel (1 = 100%).
    float scale() const
    {
        return baseScale() * zoom_;
    }
    /// @brief Contain, zoom 1, centred.
    void resetView();
    /// @brief 100%: one frame pixel per screen pixel, centred.
    void actualSize();

    void setBackground(const Color& c)
    {
        background_ = c;
        markDirty();
    }
    /// @brief Checkerboard behind the frame, for frames with alpha.
    void setCheckerboard(bool on)
    {
        checker_ = on;
        markDirty();
    }
    /// @brief Pixel grid, drawn once one frame pixel covers 8 screen pixels or more.
    void setShowGrid(bool on)
    {
        grid_ = on;
        markDirty();
    }
    /// @brief Action safe (90%), title safe (80%) and centre cross.
    void setShowSafeAreas(bool on)
    {
        safe_ = on;
        markDirty();
    }

    /// @brief Absolute screen rect the frame is drawn in (as shown: a quarter turn swaps its width and height).
    Rect imageRect() const;
    /// @brief Screen position to frame pixel coordinates (fractional).
    Vec2f screenToImage(float x, float y) const;
    /// @brief Frame pixel coordinates to screen position.
    Vec2f imageToScreen(float px, float py) const;

    /// @brief A red box with handles over the frame, to move, scale and crop what is shown (like
    /// OBS). The corners are fractions of the recorded frame (0 to 1, y down); it may go beyond it.
    void setBox(bool show, float x0, float y0, float x1, float y1);
    bool boxShown() const
    {
        return boxShown_;
    }
    /// Handles: 0 inside (move), 1 left, 2 top, 3 right, 4 bottom, 5 top-left, 6 top-right,
    /// 7 bottom-right, 8 bottom-left; the sides of the recorded frame, wherever the orientation shows them.
    Signal<int> boxGrabbed;
    /// The movement since the grab, in fractions of the frame.
    Signal<int, float, float> boxDragged;
    Signal<int> boxReleased;
    Signal<> boxDoubleClicked;

    /// @brief Emitted when zoom or pan changed.
    Signal<> viewChanged;
    /// @brief Frame pixel under the cursor, or (-1, -1) when outside the frame.
    Signal<int, int> hoveredPixel;

    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseScroll(MouseEvent& e) override;
    void onMouseLeave() override;

private:
    float baseScale() const;
    float clampZoom(float zoom) const;
    void setView(float zoom, float panX, float panY);
    Vec2f shownSize() const;                   // in screen pixels at scale 1
    Vec2f toShown(float u, float v) const;     // fractions of the recorded frame to fractions of imageRect
    Vec2f toRecorded(float u, float v) const;  // and back

    ig::retained::TextureHandle texture_;
    int turns_ = 0;
    bool flipX_ = false, flipY_ = false;
    int texW_ = 0, texH_ = 0;
    float pixelAspect_ = 1.0f;
    Fit fit_ = Fit::Contain;
    float zoom_ = 1.0f;
    float panX_ = 0.0f, panY_ = 0.0f;
    Color background_ = Color(14, 14, 16, 255);
    bool checker_ = false, grid_ = false, safe_ = false;

    bool dragging_ = false;
    float dragX_ = 0, dragY_ = 0, dragPanX_ = 0, dragPanY_ = 0;
    int lastPixelX_ = -2, lastPixelY_ = -2;

    int boxHit(float x, float y) const;
    float margin_ = 0.0f;
    bool boxShown_ = false;
    float box_[4] = { 0, 0, 1, 1 };
    int boxHandle_ = -1; // the handle being dragged
    float boxGrabX_ = 0, boxGrabY_ = 0;
};

// ═════════════════════════════════════════════════════════════════════════════
//  PageView – Container showing one page at a time with transitions
// ═════════════════════════════════════════════════════════════════════════════

class PageView : public Widget
{
public:
    IG_WIDGET_CLASS(PageView, Widget);

    enum Transition
    {
        None,
        Fade,
        SlideLeft,
        SlideRight,
        SlideAuto
    };

    PageView() = default;

    /// @brief Add a new page of the given widget type.
    template<typename T, typename... Args>
    T* addPage(Args&&... args)
    {
        T* w = new T(std::forward<Args>(args)...);
        addPageImpl(w);
        return w;
    }

    /// @brief Get the number of pages.
    int pageCount() const
    {
        return static_cast<int>(pages_.size());
    }
    /// @brief Get the index of the current page.
    int currentPage() const
    {
        return currentIdx_;
    }
    /// @brief Get a page widget by index.
    Widget* page(int idx) const;

    /// @brief Switch to a page with an optional transition.
    void setPage(int idx, Transition tr = SlideAuto);
    /// @brief Switch to a page widget with an optional transition.
    void setPage(Widget* pg, Transition tr = SlideAuto);

    /// @brief Set the transition animation duration in seconds.
    void setTransitionDuration(float sec)
    {
        transDuration_ = sec;
    }

    /// @brief Emitted when the current page changes.
    Signal<int> pageChanged;

    void layout() override;
    void paint(PaintContext& ctx) override;

private:
    void addPageImpl(Widget* w);

    ct::Vector<Widget*> pages_;
    int currentIdx_ = -1;
    int prevIdx_ = -1;
    float transProgress_ = 1.0f;
    float transDuration_ = 0.25f;
    Transition transType_ = None;
};

} // namespace retained
} // namespace ig
