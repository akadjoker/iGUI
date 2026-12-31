#pragma once

#include "IconAtlas.hpp"
#include "Retained.hpp"
#include "RetainedBase.hpp"
#include "Signal.hpp"
#include <any>
#include <ct/function.hpp>
#include <ct/hashmap.hpp>
#include <ct/hashset.hpp>
#include <ct/vector.hpp>
#include <igui/widgets/String.hpp>
#include <type_traits>


namespace ig
{
namespace retained
{

class Menu;
class Action;
struct WidgetFields; // what WidgetSerializer reads and writes of each class

/// How many times something that is drawn changed (Widget::markDirty, and what a widget does that asks for a layout), counted for
/// the whole library: WidgetApp::needsFrame compares it with the count at the last frame it painted, which is how a frame knows
/// whether anything happened since. Only the difference matters; it wraps.
inline uint32_t gWidgetChanges = 1;

// ═════════════════════════════════════════════════════════════════════════════
//  PaintContext
//
//  Self-contained — zero references to GL, RenderBatch, Texture, glm, SDL.
//  All drawing goes into ig::retained::DrawList; the backend owns everything else.
//
//  Backward compatibility:
//    ctx.fill.SetColor(r,g,b,a)      — stores colour, no batch needed
//    ctx.fill.Rectangle(x,y,w,h,fill) — routes to DrawList
//    ctx.line.Circle(cx,cy,r,false)   — routes to DrawList
//    ctx.font.Print(text,x,y)         — routes to DrawList::addText()
//
//  Widgets that call ctx.fill.DrawImageRegion(Texture*,...) will get a
//  compile error — those are migrated one by one to ctx.drawImage(TextureHandle).
// ═════════════════════════════════════════════════════════════════════════════

struct PaintContext;

// ── ColorProxy ───────────────────────────────────────────────────────────────
// Keeps ctx.fill.* / ctx.line.* syntax.  Only pure geometry — no Texture*,
// no GL types, no glm.  Routes through the parent PaintContext.
struct ColorProxy
{
    PaintContext* ctx = nullptr;
    Color current = { 255, 255, 255, 255 };

    /// @brief Set current color from RGBA bytes.
    void SetColor(u8 r, u8 g, u8 b, u8 a)
    {
        current = { r, g, b, a };
    }
    /// @brief Set current color from Color struct.
    void SetColor(const Color& c)
    {
        current = c;
    }
    /// @brief Set current color from normalized floats (0..1).
    void SetColor(float r, float g, float b)
    {
        current = { static_cast<u8>(r * 255.f), static_cast<u8>(g * 255.f),
            static_cast<u8>(b * 255.f), 255 };
    }
    /// @brief Set alpha from normalized float (0..1).
    void SetAlpha(float a)
    {
        current.a = static_cast<u8>(a * 255.f);
    }

    /// @brief Draw a rectangle (filled or outline).
    void Rectangle(float x, float y, float w, float h, bool doFill);
    /// @brief Draw a rounded rectangle (filled or outline).
    void RoundedRectangle(float x, float y, float w, float h, float r, int seg, bool doFill);
    /// @brief Draw a circle (filled or outline).
    void Circle(float cx, float cy, float radius, bool doFill);
    /// @brief Draw a triangle (filled or outline).
    void Triangle(float x0, float y0, float x1, float y1, float x2, float y2, bool doFill);
    /// @brief Draw a 2D line segment.
    void Line2D(float x1, float y1, float x2, float y2);

    /// @brief No-op (rendering handled by backend).
    void Render()
    {
    }
};

// ── FontProxy ────────────────────────────────────────────────────────────────
// Keeps ctx.font.Print() / SetColor() / GetTextWidth() / SetFontSize() syntax.
struct FontProxy
{
    PaintContext* ctx = nullptr;
    float scale = 1.0f; // zoom scale factor

    // The height of the text drawn from now on in this paint context, in
    // pixels (the theme's fontSize when nothing was asked). It is real: the
    // glyphs are rasterised at that size, once, when the atlas has a dynamic
    // page, and the baked 16 pixel font otherwise.
    void SetFontSize(float px);
    void SetBatch(void*)
    {
    } // no-op
    void SetClip(int, int, int, int)
    {
    } // no-op: DrawList clip stack handles it
    float GetFontSize() const;
    /// @brief Get font ascender height.
    float GetAscender() const;
    /// @brief Set text rendering color.
    void SetColor(const Color& c);
    /// @brief Set text rendering color from RGBA bytes.
    void SetColor(u8 r, u8 g, u8 b, u8 a);
    /// @brief Measure text width in pixels.
    float GetTextWidth(const char* text) const;
    /// @brief DrawList::textStart in the font and the scale of this proxy.
    bool TextStart(const char* text, float x, size_t& byte, float& at) const;
    /// @brief Draw text at position (x, y).
    void Print(const char* text, float x, float y, const void* clipHint = nullptr);
};

/// @brief Everything the width of a text depends on besides the text: the font in force, its height and
///        scale, how the draw list kerns, and the width of a fixed probe text (so that a font that
///        was made again at the same address, with other glyphs, is not taken for the one before).
///        What PaintContext::printElided keeps next to a measure, to know it still holds. @c id numbers
///        the stamps: two stamps with the same fields have the same id, two that differ have different
///        ones (a table of the ones seen, forgotten and numbered anew when it grows past 256), so that
///        a memo tells the font is the one it was made for by comparing one integer.
struct FontStamp
{
    uint32_t id = 0;
    const ig::retained::Font* font = nullptr;
    float height = 0.0f;
    float scale = 0.0f;
    float pixelHeight = 0.0f;
    float pixelScale = 0.0f;
    float lineHeight = 0.0f;
    float probe = 0.0f;
    int kerning = 0;
    bool dynamic = false;

    /// Whether every field but the id is the same.
    bool sameFont(const FontStamp& o) const
    {
        return font == o.font && height == o.height && scale == o.scale && pixelHeight == o.pixelHeight &&
               pixelScale == o.pixelScale && lineHeight == o.lineHeight && probe == o.probe &&
               kerning == o.kerning && dynamic == o.dynamic;
    }
};

namespace detail
{
/// Whether two texts are the same bytes: a word at a time, the last one overlapping the one before when
/// the length is not a multiple of eight, so a short text takes two or three compares and no loop over
/// bytes (the C library's memcmp, through the dynamic linker's table, cost more than the rest of a
/// memo hit on a short text).
inline bool sameBytes(const String& a, const String& b)
{
    const size_t n = a.size();
    if (n != b.size()) return false;
    const char* p = a.data();
    const char* q = b.data();
    if (n >= 8)
    {
        uint64_t x, y;
        for (size_t i = 0; i + 8 < n; i += 8)
        {
            memcpy(&x, p + i, 8);
            memcpy(&y, q + i, 8);
            if (x != y) return false;
        }
        memcpy(&x, p + n - 8, 8);
        memcpy(&y, q + n - 8, 8);
        return x == y;
    }
    if (n >= 4)
    {
        uint32_t x, y;
        memcpy(&x, p, 4);
        memcpy(&y, q, 4);
        if (x != y) return false;
        memcpy(&x, p + n - 4, 4);
        memcpy(&y, q + n - 4, 4);
        return x == y;
    }
    for (size_t i = 0; i < n; ++i)
        if (p[i] != q[i]) return false;
    return true;
}
} // namespace detail

/// @brief Where a text that does not fit its room is cut: "/camera/fro...", "/cam...e_raw" or
///        "...nt/image_raw". Paths that start alike are told apart by Start.
enum class ElideMode : uint8_t
{
    End,
    Middle,
    Start
};

/// @brief What PaintContext::printElided remembers of one text it printed (a cell of a grid): the text,
///        its width, and when it did not fit the room, the text elided to it. Kept by the widget between
///        frames, one for each cell in sight; it holds only while the text, the room and the font are
///        the same, and is worked out again when any of them changes.
struct ElideMemo
{
    // What a hit reads comes first, in the first 40 of the 64 bytes this takes (a hit that had to read
    // the elided text's string as well cost a second cache line for every cell)
    String text;         // the text it was worked out for
    uint32_t fontId = 0; // FontStamp::id of the font it was worked out with; 0: nothing in it yet
    float room = -1.0f;  // the width it was fitted to
    bool elided = false; // the text did not fit: `shown` is what is printed
    ElideMode mode = ElideMode::End; // where it was cut
    float shownWidth = 0.0f;
    String shown; // the text elided to `room`; empty when the text fits

    /// Whether this memo was worked out for @p t, in @p roomWidth, with the font of id @p id: what
    /// it holds can be used. Inline, for a widget that prints the text itself when it holds and the
    /// text fits (not elided).
    bool holds(const String& t, float roomWidth, uint32_t id, ElideMode cut = ElideMode::End) const
    {
        return fontId == id && room == roomWidth && mode == cut && detail::sameBytes(text, t);
    }
};

struct PaintContext
{
    ig::retained::DrawList& drawList;
    const ig::retained::Font* buFont = nullptr;

    // ── Compatibility proxies (existing widget .cpp files unchanged) ──────
    ColorProxy fill; // ctx.fill.SetColor / ctx.fill.Rectangle / ...
    ColorProxy line; // ctx.line.SetColor / ctx.line.Circle / ...
    ColorProxy text; // ctx.text.Render() → no-op; TexturedQuad → migrate
    FontProxy font;  // ctx.font.Print / SetColor / GetTextWidth

    Color textColor_ = { 220, 220, 220, 255 };

    /// The colour a container asks the Labels it paints to use for their text when they have none of their own (alpha 0: none): a
    /// ListWidget sets the theme's selectionText while it paints the selected row, so the text of the row is read over the selection.
    Color rowText = { 0, 0, 0, 0 };

    // The text height asked for with ctx.font.SetFontSize; 0 is the theme's.
    float fontHeight_ = 0.0f;
    /// @brief The text height in force: what SetFontSize asked, else the theme's.
    float fontHeight() const;
    /// @brief The font to draw with at that height (the base font when the atlas cannot size it).
    const ig::retained::Font* activeFont() const;

    // Optional procedural icon atlas (TextureHandle resolved internally)
    IconAtlas* icons = nullptr;

    PaintContext(ig::retained::DrawList& dl, const ig::retained::Font* f = nullptr,
            IconAtlas* ico = nullptr);

    /// @brief Swaps the buffers of the clip and font stacks with @p clips and @p fonts. A context
    ///        is made for every paint, and its stacks would allocate again each time: the
    ///        manager lends it the buffers of the frame before (call it again to take them back).
    void swapStacks(ct::Vector<Rect>& clips, ct::Vector<const ig::retained::Font*>& fonts)
    {
        clipStack_.swap(clips);
        fontStack_.swap(fonts);
    }

    /// @brief Push a font onto the font stack.
    void pushFont(const ig::retained::Font* f);
    /// @brief Pop the topmost font from the stack.
    void popFont();
    /// @brief Get the currently active font.
    const ig::retained::Font* currentFont() const
    {
        return buFont;
    }

    /// @brief Push a clip rectangle onto the clip stack.
    void pushClip(const Rect& r);
    /// @brief Push a rounded clip (radii: top-left, top-right, bottom-right, bottom-left); see
    ///        DrawList::pushClipRoundedRect. clipRect() reports its bounding rectangle.
    void pushClipRoundedRect(const Rect& r, const float radii[4]);
    /// @brief Pop the topmost clip rectangle.
    void popClip();
    /// @brief Get the current clip rectangle.
    const Rect& clipRect() const;
    /// @brief Check if a clip rectangle is active.
    bool hasClip() const;
    /// @brief Check if a rect is fully clipped (invisible).
    bool isClipped(const Rect& r) const;
    /// @brief Intersect rect with current clip; store result in out.
    bool clipRectIntersect(const Rect& in, Rect& out) const;
    /// @brief Get clip rect as float[4] for font rendering.
    void fontClip(float out[4]) const;

    /// @brief Fill a rectangle with the current fill color.
    void fillRect(float x, float y, float w, float h);
    /// @brief Fill a rounded rectangle.
    void fillRoundedRect(float x, float y, float w, float h, float r, int seg = 8);
    /// @brief Fill a rounded rectangle shading from @p top to @p bottom, one
    ///        row at a time so the corners keep their curve.
    void fillRoundedRectGradient(float x, float y, float w, float h, float r, const Color& top, const Color& bottom);
    /// @brief Fill a circle.
    void fillCircle(float cx, float cy, float radius);
    /// @brief Fill a triangle.
    void fillTriangle(float x1, float y1, float x2, float y2, float x3, float y3);
    /// @brief Fill a convex polygon given its corners in order.
    void fillPolygon(const ct::Vector<ig::retained::Vec2>& points);

    /// @brief Outline a rectangle.
    void lineRect(float x, float y, float w, float h);
    /// @brief Outline a rounded rectangle.
    void lineRoundedRect(float x, float y, float w, float h, float r, int seg = 8);
    /// @brief Outline a circle.
    void lineCircle(float cx, float cy, float radius);
    /// @brief Draw a line segment.
    void drawLine(float x1, float y1, float x2, float y2);
    /// @brief Stroke a path through the points, closed when asked.
    void drawPolyline(const ct::Vector<ig::retained::Vec2>& points, float thickness = 1.0f, bool closed = false);

    /// @brief Draw text at position (x, y) using the current font.
    void drawText(float x, float y, const char* text);
    /// @brief Draw text aligned within a bounding rectangle.
    void drawTextAligned(const Rect& bounds, const char* text,
            ig::retained::AlignX ax = ig::retained::AlignX::Left,
            ig::retained::AlignY ay = ig::retained::AlignY::Top);
    /// @brief Measure text width using the current font.
    float textWidth(const char* text) const;
    /// @brief Get text line height.
    float textHeight() const;
    /// @brief @p text as the font proxy draws it in @p room at most: cut at a
    ///        character and ended with "..." when the whole text does not fit.
    ///        @p width is the width of @p text when the caller has measured it
    ///        already (a negative one is measured here).
    String fitText(const String& text, float room, float width = -1.0f);
    /// @brief The same, cut in the middle: a path keeps its start and, longer, its end.
    String fitTextMiddle(const String& text, float room);
    /// @brief The same, cut at the start: the end of the text stays.
    String fitTextStart(const String& text, float room);
    /// @brief fitText, fitTextMiddle or fitTextStart, as @p mode says.
    String fitText(const String& text, float room, float width, ElideMode mode);
    /// @brief Prints @p text (@p width wide) from x, with its baseline at y. Text that runs past a
    ///        side of @p bounds is cut there: a widget never draws over its neighbours. Up and
    ///        down the clip is loose, so a taller font is not cut. Text that fits is printed
    ///        without any clip.
    void printWithin(const Rect& bounds, const String& text, float x, float width, float y, float ascender);
    /// @brief Prints @p text from the left of @p bounds, with its baseline at y, in the width of
    ///        @p bounds: all of it when it fits (one measure, no clip and no allocation), else
    ///        cut with "..." as fitText does. When not even the dots fit, they are cut at
    ///        @p bounds (printWithin); a @p bounds with no width prints nothing. @p ascender is
    ///        the font's, for the loose clip above and below.
    void printElided(const Rect& bounds, const String& text, float y, float ascender, ElideMode mode = ElideMode::End);
    /// @brief printElided that remembers the measure of @p text (and its elision) in @p memo: a text printed
    ///        again in the same room with the same font is not measured or elided again, and with
    ///        a text that fits nothing is allocated. @p memo is used only when the text, the room
    ///        and the font are the ones it was made for; otherwise it is made again. A text longer
    ///        than 512 bytes is not remembered (a cell holding a document would be copied into
    ///        every memo).
    void printElided(const Rect& bounds, const String& text, float y, float ascender, ElideMemo& memo);
    /// @brief The same, for a widget that has asked for fontStamp().id once for all the texts it prints in a
    ///        paint with the same font: @p fontId is that id, and must be the one of the font in force.
    void printElided(const Rect& bounds, const String& text, float y, float ascender, ElideMemo& memo, uint32_t fontId,
            ElideMode mode = ElideMode::End);
    /// @brief The text cut to @p room (fitText) and its width, worked out once and kept in @p memo for a
    ///        widget that must know them before it prints (printElided prints as well). Afterwards
    ///        memo.elided says whether the text had to be cut, memo.shown is then what to print and
    ///        memo.shownWidth its width (the text's own when it was not cut). Held while the text, the
    ///        room and the font stay the same; a text longer than 512 bytes is worked out each time.
    const ElideMemo& fitTextMemo(const String& whole, float room, ElideMemo& memo, ElideMode mode = ElideMode::End);
    /// @brief What the width of a text depends on besides the text, for the font in force. Made again
    ///        when the font, the height or the scale in force changes, not when the draw list's
    ///        kerning or the atlas's pixel scale does in the middle of a paint context (they do not
    ///        change in the middle of a paint: the next context sees them).
    const FontStamp& fontStamp()
    {
        if (stampBase_ == buFont && stampHeight_ == fontHeight_ && stampScale_ == font.scale) return stamp_;
        return makeFontStamp();
    }

    /// @brief Draw a textured image in dst rect with UV and tint.
    void drawImage(ig::retained::TextureHandle tex, const Rect& dst,
            ig::retained::Rect uv = { 0.0f, 0.0f, 1.0f, 1.0f },
            Color tint = Color(255, 255, 255, 255));

    /// @brief Draw an icon from the atlas at (x, y) with given size.
    void drawIcon(IconId id, float x, float y, float size);
    /// @brief Draw an icon with a custom tint color.
    void drawIcon(IconId id, float x, float y, float size, const Color& tint);

    /// @brief Draw a tick inside @p box in @p color: two strokes, as thick as the size of the box asks
    ///        (never less than a pixel and a half), so that it is as clear in a box of 10 pixels as
    ///        in one of 24. What a CheckBox and the header check box of a Collapsible mark a checked
    ///        state with (the theme's checkMark colour).
    void drawCheckMark(const Rect& box, const Color& color);

private:
    ct::Vector<Rect> clipStack_;
    ct::Vector<const ig::retained::Font*> fontStack_;
    mutable Rect cachedClip_ = { 0, 0, 99999, 99999 };
    // fontStamp(): the stamp, and the font, height and scale it was made for
    FontStamp stamp_;
    const ig::retained::Font* stampBase_ = nullptr;
    float stampHeight_ = -1.0f; // fontHeight_ as it was when the stamp was made (0: the theme's)
    float stampScale_ = -1.0f;
    // activeFont(): the font found for the base font and height it was asked for last (every Print, every
    // measure and every ascender asked the atlas for it again: a search over the sizes it has made)
    mutable const ig::retained::Font* activeBase_ = nullptr;
    mutable float activeHeight_ = -1.0f;
    mutable const ig::retained::Font* active_ = nullptr;
    const FontStamp& makeFontStamp();
    void rememberElided(const Rect& bounds, const String& text, float y, float ascender, ElideMemo& memo, uint32_t fontId,
            ElideMode mode);
    String fitTextTail(const String& text, float room, size_t headFifths);
};



// ═════════════════════════════════════════════════════════════════════════════
//  MouseEvent / KeyEvent
// ═════════════════════════════════════════════════════════════════════════════

struct MouseEvent
{
    float x = 0, y = 0;           // absolute screen coords
    float localX = 0, localY = 0; // relative to widget
    float relX = 0, relY = 0;     // motion since the previous event (moves only)
    int button = 0;               // 0=left, 1=right, 2=middle
    int clickCount = 1;           // 1=single, 2=double, 3=triple
    float scrollX = 0, scrollY = 0;
    bool ctrl = false;
    bool shift = false;
    bool alt = false;
    bool consumed = false;
};

struct KeyEvent
{
    int key = 0;
    int scancode = 0;
    bool shift = false;
    bool ctrl = false;
    bool alt = false;
    bool consumed = false;
    char text[32] = {};
    bool super = false; // the Super / Windows / Command key was held (Cmd on macOS): carried, no widget acts on it yet
};

/// @brief Where a list key takes the selection: Up, Down, Home, End, PageUp and
///        PageDown over @p count items from @p current (-1 = none), a page being
///        @p page items. Returns @p current when the key does not move it.
int listKeyTarget(int key, int current, int count, int page);

// ═════════════════════════════════════════════════════════════════════════════
//  Layout enums & structs
// ═════════════════════════════════════════════════════════════════════════════

enum class Align
{
    Start,
    Center,
    End,
    Fill
};
enum class MainAlign
{
    Start,
    Center,
    End,
    SpaceBetween,
    SpaceEvenly
};

struct Edges
{
    float top = 0, right = 0, bottom = 0, left = 0;

    Edges() = default;
    Edges(float all)
            : top(all),
              right(all),
              bottom(all),
              left(all)
    {
    }
    Edges(float tb, float lr)
            : top(tb),
              right(lr),
              bottom(tb),
              left(lr)
    {
    }
    Edges(float t, float r, float b, float l)
            : top(t),
              right(r),
              bottom(b),
              left(l)
    {
    }

    float horizontal() const
    {
        return left + right;
    }
    float vertical() const
    {
        return top + bottom;
    }
    bool operator==(const Edges& o) const
    {
        return top == o.top && right == o.right && bottom == o.bottom && left == o.left;
    }
};

// The width of a text as it was last measured, and with what (WidgetApp::textWidth). A widget clears it (= TextWidthMemo()) with its text.
struct TextWidthMemo
{
    const ig::retained::Font* font = nullptr;
    float size = 0.0f; // of the theme's text, and what it is scaled by
    float scale = 0.0f;
    uint32_t stamp = 0;
    float width = 0.0f;
};

// The size hint a widget had the last time it was worked out: what lets the setter of a text tell a change that moves the
// layout from one that does not (a clock label whose digits change every frame has the same width every time, and asking
// for a layout pass for it would cost the whole tree a layout pass every frame). A widget with such a setter keeps one
// (mutable, in the widget), ends its sizeHint() with `return memo.note({ w, h })`, and its setter calls
// Widget::invalidateLayoutIfHintChanged(memo) after it changed the text.
struct HintMemo
{
    float w = -1.0f, h = -1.0f; // negative: never worked out, so the first change asks for a layout
    template<typename V>
    V note(V v)
    {
        w = v.x;
        h = v.y;
        return v;
    }
};

// ═════════════════════════════════════════════════════════════════════════════
//  Text alignment
// ═════════════════════════════════════════════════════════════════════════════

enum class TextAlign
{
    LEFT,
    CENTER,
    RIGHT,
    JUSTIFY
};

// ═════════════════════════════════════════════════════════════════════════════
//  Cursor types (maps to SDL system cursors)
// ═════════════════════════════════════════════════════════════════════════════

enum class CursorType
{
    Arrow,     // default pointer
    Hand,      // clickable (buttons, links)
    IBeam,     // text input
    Crosshair, // precision select
    SizeH,     // horizontal resize  ↔
    SizeV,     // vertical resize    ↕
    SizeAll,   // move / drag all directions
    No,        // not allowed
};

// ═════════════════════════════════════════════════════════════════════════════
//  DragPayload — opaque data carried during a widget-to-widget drag
// ═════════════════════════════════════════════════════════════════════════════

class Widget; // forward decl for DragPayload::source

template<typename T>
T* widget_cast(Widget* w);
template<typename T>
const T* widget_cast(const Widget* w);

struct DragPayload
{
    String type;   // e.g. "color", "file", "widget"
    std::any data; // arbitrary typed data
    Widget* source = nullptr;
    float dropX = 0, dropY = 0; // where the button was released
};

// ═════════════════════════════════════════════════════════════════════════════
//  Widget - base class for all UI elements (retained mode)
// ═════════════════════════════════════════════════════════════════════════════

class Widget
{
    friend class WidgetApp; // manages hover state
    friend struct WidgetFields;
    friend class UIApp;

public:
    using SelfType = Widget;
    static void* classPtrStatic()
    {
        static int ptr;
        return &ptr;
    }
    virtual bool isClassPtr(void* ptr) const
    {
        return ptr == classPtrStatic();
    }
    static const char* typeNameStatic()
    {
        return "Widget";
    }
    virtual const char* typeName() const
    {
        return typeNameStatic();
    }

    Widget() = default;
    virtual ~Widget();

    /// @brief Emitted first thing in ~Widget, before the children go: a widget
    /// that keeps a pointer to this one (an outline to its editor) drops it here.
    Signal<> destroyed;

    // non-copyable, non-movable (tree node)
    Widget(const Widget&) = delete;
    Widget& operator=(const Widget&) = delete;

    // ── Tree ──────────────────────────────────────────────────────────────
    /// @brief Add an existing widget as child (takes ownership).
    template<typename T>
    T* addChild(T* child)
    {
        if (!child) return nullptr;
        if (child->parent_ == this) return child;
        if (child->parent_ != nullptr)
        {
            return child;
        }
        child->parent_ = this;
        children_.push_back(child);
        markDirty();
        invalidateLayout();
        return child;
    }

    /// @brief Construct a child widget in-place.
    template<typename T, typename... Args>
    T* createChild(Args&&... args)
    {
        return addChild(new T(std::forward<Args>(args)...));
    }

    /// @brief Remove and delete a child widget.
    void removeChild(Widget* child);
    /// @brief Move a child to another position among its siblings (clamped).
    void moveChild(Widget* child, int toIndex);
    /// @brief Get the parent widget (nullptr if root).
    Widget* parent() const
    {
        return parent_;
    }
    /// @brief Get the list of child widgets.
    const ct::Vector<Widget*>& children() const
    {
        return children_;
    }

    // ── Geometry ──────────────────────────────────────────────────────────
    /// @brief Set position (top-left corner) in parent space.
    void setPosition(float x, float y)
    {
        const bool changed = rect_.x != x || rect_.y != y;
        rect_.x = x;
        rect_.y = y;
        dirty_ = true;
        if (changed) ++gWidgetChanges; // (a layout that sets the rectangles it already had changes nothing)
    }
    /// @brief Set the width and height.
    void setSize(float w, float h)
    {
        const bool changed = rect_.w != w || rect_.h != h;
        rect_.w = w;
        rect_.h = h;
        dirty_ = true;
        if (changed) ++gWidgetChanges;
    }
    /// @brief Set the full rectangle (position + size).
    void setRect(const Rect& r)
    {
        const bool changed = rect_.x != r.x || rect_.y != r.y || rect_.w != r.w || rect_.h != r.h;
        rect_ = r;
        dirty_ = true;
        if (changed) ++gWidgetChanges;
    }
    /// @brief Get the widget's rectangle in parent space.
    const Rect& rect() const
    {
        return rect_;
    }

    /// @brief Compute absolute rect in screen coordinates.
    Rect absoluteRect() const;

    struct Vec2f
    {
        float x = 0, y = 0;
    };

    // ── Minimum / preferred size ──────────────────────────────────────────
    virtual Vec2f sizeHint() const
    {
        return { rect_.w, rect_.h };
    }
    /// @brief False while the widget hides its children (a closed section):
    ///        they keep their geometry but are not hit or reached by Tab.
    virtual bool childrenShown() const
    {
        return true;
    }

    /// @brief Whether this child participates in pointer and keyboard input.
    virtual bool childShown(const Widget*) const
    {
        return true;
    }

    // ── Visibility / Enabled ──────────────────────────────────────────────
    /// @brief Set widget visibility.
    void setVisible(bool v)
    {
        if (visible_ == v) return;
        visible_ = v;
        if (!layoutNeutral_) invalidateLayout();
    }
    /// @brief Check if the widget is visible.
    bool isVisible() const
    {
        return visible_;
    }
    /// @brief Enable or disable the widget and, with it, its descendants.
    void setEnabled(bool e);
    /// @brief Check the widget's own enabled flag.
    bool isEnabled() const
    {
        return enabled_;
    }
    /// @brief Check that the widget and all its ancestors are enabled.
    bool isEnabledInTree() const;

    // ── Focus ─────────────────────────────────────────────────────────────
    /// @brief Check if the widget has keyboard focus.
    bool isFocused() const
    {
        return focused_;
    }
    /// @brief Set keyboard focus on this widget.
    void setFocused(bool f)
    {
        focused_ = f;
    }
    /// @brief Check if this widget can receive keyboard focus.
    bool acceptsFocus() const
    {
        return acceptsFocus_;
    }
    /// @brief Let Tab and Shift+Tab bring the focus here (true, the default),
    ///        or only a click (false).
    void setTabStop(bool tabStop)
    {
        tabStop_ = tabStop;
    }
    /// @brief Check if Tab and Shift+Tab bring the focus here.
    bool isTabStop() const
    {
        return tabStop_;
    }

    // ── Dirty (needs repaint) ─────────────────────────────────────────────
    /// @brief Check if the widget needs repainting.
    bool isDirty() const
    {
        return dirty_;
    }
    /// @brief Mark the widget as needing repaint.
    void markDirty()
    {
        dirty_ = true;
        ++gWidgetChanges;
    }
    /// @brief Clear the dirty flag after painting.
    void clearDirty()
    {
        dirty_ = false;
    }

    // ── Layout ────────────────────────────────────────────────────────────
    virtual void layout();
    /// @brief Ask for a layout pass on the next paint(): something that rectangles depend on has
    ///        changed (a child added, removed or moved, a widget shown or hidden, margins, stretch,
    ///        alignment, spacing or padding, the text of a widget whose size hint follows its text).
    ///        The setters that change those call it themselves; a widget of your own whose size hint
    ///        changes calls it from the setter that changed it. It only raises a flag of the manager
    ///        (the layout runs once, in the next paint, however many calls came before it), so an
    ///        idle frame does no layout work. The pass it asks for (WidgetApp::requestRelayout) lays the
    ///        containers out again and never resets the rectangle of a widget the application placed
    ///        directly on the stage; WidgetApp::requestLayout() is the one that applies the window size.
    void invalidateLayout();
    /// @brief For the setter of something the size hint follows (a text): asks for a layout pass only when sizeHint() is not
    ///        what `seen` (the widget's own HintMemo, written by its sizeHint()) says it was the last time it was worked
    ///        out. Costs one sizeHint(); a widget that is not in a tree, or no application, asks for nothing.
    void invalidateLayoutIfHintChanged(const HintMemo& seen);

    // ── Scroll offset (overridden by ScrollView) ──────────────────────────
    // Returns how much this widget's children are scrolled (dx, dy).
    virtual Vec2f scrollOffset() const
    {
        return { 0, 0 };
    }

    // ── Popup hit test (overridden by Menu for submenu support) ──────────
    // Returns true if (x,y) is inside this popup or any sub-popup it owns.
    virtual bool popupContains(float x, float y) const
    {
        return absoluteRect().contains(x, y);
    }

    // Called when popup is closed - override to reset internal state.
    virtual void resetPopupState()
    {
    }

    // A popup that holds widgets the person works in (PopupPanel) says so here: a press on one of its widgets
    // that takes the focus gives it the focus, as in the window, and Tab and Shift+Tab walk the widgets of
    // the popup and stay in it. A popup that does not (the default: a Menu, a list that closes at the first
    // click) leaves the focus where it was.
    virtual bool popupHoldsWidgets() const
    {
        return false;
    }
    // A popup the arrows and Enter work in without the focus (a Menu): it gets each key before the widget that has the focus.
    virtual bool popupTakesKeys() const
    {
        return false;
    }
    // The owner of a popup that goes on getting the moves of the pointer while it is open (a MenuBar).
    virtual bool hoveredWithPopup() const
    {
        return false;
    }

    /// @brief Set whether parent scroll offset affects this widget.
    void setScrollable(bool s)
    {
        scrollable_ = s;
    }
    /// @brief Check if parent scroll offset affects this widget.
    bool isScrollable() const
    {
        return scrollable_;
    }

    // ── Paint ─────────────────────────────────────────────────────────────
    // Single pass: widget draws into ctx.fill, ctx.line, ctx.text as needed.
    // WidgetApp renders the 3 batches in order: fill → line → text.
    virtual void paint(PaintContext& ctx);

    // ── Events (override in subclasses) ───────────────────────────────────
    virtual void onMousePress(MouseEvent& e);
    virtual void onMouseRelease(MouseEvent& e);
    virtual void onMouseMove(MouseEvent& e);
    virtual void onMouseScroll(MouseEvent& e)
    {
        (void) e;
    }
    virtual void onMouseEnter();
    virtual void onMouseLeave();
    virtual void onKeyPress(KeyEvent& e)
    {
        (void) e;
    }
    virtual void onKeyRelease(KeyEvent& e)
    {
        (void) e;
    }
    virtual void onTextInput(KeyEvent& e)
    {
        (void) e;
    }
    virtual void onPreEdit(const String& text, int cursor)
    {
        (void) text;
        (void) cursor;
    }
    virtual bool wantsTextInput() const { return false; }
    virtual Rect textInputRect() const { return absoluteRect(); }
    virtual void onFocusGained()
    {
    }
    virtual void onFocusLost()
    {
    }

    // ── Drag & Drop (override in subclasses) ──────────────────────────────
    // Widget-to-widget DnD: source returns a payload; target accepts or rejects.
    // OS file drops are delivered to the widget under the cursor.
    virtual bool isDragSource() const
    {
        return false;
    }
    virtual DragPayload onDragBegin()
    {
        return {};
    }
    virtual void onDragEnd(bool accepted)
    {
        (void) accepted;
    }
    virtual bool acceptsDrop(const DragPayload& p)
    {
        (void) p;
        return false;
    }
    virtual void onDropReceive(const DragPayload& p)
    {
        (void) p;
    }
    /// @brief Make this widget a drop target without a subclass: @p accepts says which payloads, @p received gets one that
    ///        was dropped. It is asked before acceptsDrop. Empty functions take it away.
    void setDropHandler(ct::Function<bool(const DragPayload&)> accepts, ct::Function<void(const DragPayload&)> received);
    /// @brief A drag passes over this widget or one inside it (window coordinates).
    virtual void onDragHover(const DragPayload& p, float x, float y)
    {
        (void) p;
        (void) x;
        (void) y;
    }
    virtual void onFileDrop(const ct::Vector<String>& paths)
    {
        (void) paths;
    }

    // ── Signals (connect from user code) ──────────────────────────────────
    Signal<int> pressed;                        // mouse button down (button id)
    Signal<int> released;                       // mouse button up   (button id)
    Signal<> clicked;                           // press + release inside widget (left)
    Signal<> hoverEnter;                        // mouse entered widget area
    Signal<> hoverLeave;                        // mouse left widget area
    Signal<float, float> moved;                 // mouse moved (localX, localY)
    Signal<const ct::Vector<String>&> fileDrop; // OS file drop

    // ── Hover state (set by WidgetApp) ────────────────────────────────────
    /// @brief Check if the mouse is currently over this widget.
    bool isHovered() const
    {
        return hovered_;
    }

    // ── ID (optional, for lookups) ────────────────────────────────────────
    /// @brief Set a unique string identifier for this widget.
    void setId(const String& id)
    {
        id_ = id;
    }
    /// @brief Get the widget's unique identifier.
    const String& id() const
    {
        return id_;
    }

    /// @brief Find a descendant widget by ID (recursive).
    Widget* findById(const String& id);

    /// @brief Find by ID and cast to type T.
    template<typename T>
    T* findById(const String& id)
    {
        return widget_cast<T>(findById(id));
    }

    // ── Tags (for grouping/filtering) ─────────────────────────────────────
    /// @brief Add a tag string for grouping/filtering.
    void addTag(const String& tag)
    {
        tags_.insert(tag);
    }
    /// @brief Remove a tag.
    void removeTag(const String& tag)
    {
        tags_.erase(tag);
    }
    /// @brief Check if this widget has a given tag.
    bool hasTag(const String& tag) const
    {
        return tags_.contains(tag);
    }
    /// @brief Get all tags.
    const ct::HashSet<String>& tags() const
    {
        return tags_;
    }

    /// @brief Find all descendants with a given tag.
    void findByTag(const String& tag, ct::Vector<Widget*>& result);

    /// @brief Find descendants by tag, cast to type T.
    template<typename T>
    ct::Vector<T*> findByTag(const String& tag)
    {
        ct::Vector<Widget*> all;
        findByTag(tag, all);
        ct::Vector<T*> typed;
        for (auto* w: all)
            if (auto* t = widget_cast<T>(w)) typed.push_back(t);
        return typed;
    }

    // ── User data (arbitrary key-value storage) ───────────────────────────
    /// @brief Store arbitrary user data by key.
    void setData(const String& key, std::any value)
    {
        data_[key] = std::move(value);
    }
    /// @brief Check if user data exists for a key.
    bool hasData(const String& key) const
    {
        return data_.contains(key);
    }
    /// @brief Remove user data by key.
    void removeData(const String& key)
    {
        data_.erase(key);
    }

    // ── Tooltip ───────────────────────────────────────────────────────────
    /// @brief Set the tooltip text shown on hover.
    void setTooltip(const String& tip)
    {
        tooltip_ = tip;
    }
    /// @brief Get the tooltip text.
    const String& tooltip() const
    {
        return tooltip_;
    }
    /// @brief An image the tooltip shows under its text, or alone; drawn at
    ///        most 192 px on its longer side. A zero handle takes it away.
    void setTooltipImage(TextureHandle texture, float width, float height)
    {
        tooltipImage_ = texture;
        tooltipImageW_ = width;
        tooltipImageH_ = height;
    }
    TextureHandle tooltipImage() const
    {
        return tooltipImage_;
    }
    float tooltipImageWidth() const
    {
        return tooltipImageW_;
    }
    float tooltipImageHeight() const
    {
        return tooltipImageH_;
    }
    bool hasTooltip() const
    {
        return !tooltip_.empty() ||
               (tooltipImage_ && tooltipImageW_ > 0.0f && tooltipImageH_ > 0.0f);
    }
    /// @brief Set delay before tooltip appears (seconds).
    void setTooltipDelay(float seconds)
    {
        tooltipDelay_ = seconds;
    }
    /// @brief Get tooltip delay in seconds.
    float tooltipDelay() const
    {
        return tooltipDelay_;
    }

    // ── Custom font (per-widget override) ─────────────────────────────────
    /// @brief Override the font for this widget.
    void setFont(const ig::retained::Font* f)
    {
        overrideFont_ = f;
        markDirty();
    }
    /// @brief Get the per-widget font override (nullptr = inherit).
    const ig::retained::Font* overrideFont() const
    {
        return overrideFont_;
    }

    // ── Cursor ────────────────────────────────────────────────────────────
    /// @brief Set the mouse cursor type for this widget.
    void setCursor(CursorType c)
    {
        cursor_ = c;
    }
    /// @brief Get the mouse cursor type.
    CursorType cursor() const
    {
        return cursor_;
    }

    // ── Context menu (right-click) ────────────────────────────────────────
    /// @brief Set the right-click context menu (owned — deleted in ~Widget).
    void setContextMenu(Menu* m);
    /// @brief Get the context menu.
    Menu* contextMenu() const
    {
        return contextMenu_;
    }
    /// @brief Called before the menu set with setContextMenu() on this widget opens at a point in window coordinates: the press is not delivered,
    ///        and a widget with rows or items selects the one under the pointer, which the menu acts on.
    virtual void onContextMenu(float x, float y)
    {
        (void)x;
        (void)y;
    }
    /// @brief True for a widget that opens a menu of its own on a right click (a text field: Cut, Copy, Paste, Delete, Select All, see TextClip.hpp). Its
    ///        press is delivered to it, and a context menu of one of its parents is not shown instead; a menu set with setContextMenu() on the widget
    ///        itself still wins.
    virtual bool ownsContextMenu() const
    {
        return false;
    }

    /// @brief Get user data by key, with type cast.
    template<typename T>
    T data(const String& key) const
    {
        const std::any* value = data_.find(key);
        if (value)
        {
            if (const T* typed = std::any_cast<T>(value)) return *typed;
        }
        return T{};
    }

    /// @brief Get user data with fallback default.
    template<typename T>
    T data(const String& key, const T& fallback) const
    {
        const std::any* value = data_.find(key);
        if (value)
        {
            if (const T* typed = std::any_cast<T>(value)) return *typed;
        }
        return fallback;
    }

    // ── Layout properties (used by parent BoxLayout) ──────────────────────
    /// @brief Set margins for layout positioning.
    void setMargins(const Edges& m)
    {
        if (margins_ == m) return;
        margins_ = m;
        markDirty();
        invalidateLayout();
    }
    /// @brief Set uniform margins.
    void setMargins(float all)
    {
        setMargins(Edges(all));
    }
    /// @brief Set vertical and horizontal margins.
    void setMargins(float tb, float lr)
    {
        setMargins(Edges(tb, lr));
    }
    /// @brief Set individual margins.
    void setMargins(float t, float r, float b, float l)
    {
        setMargins(Edges(t, r, b, l));
    }
    /// @brief Get the current margins.
    const Edges& margins() const
    {
        return margins_;
    }

    /// @brief Set cross-axis alignment within parent layout.
    void setLayoutAlign(Align a)
    {
        if (layoutAlign_ == a) return;
        layoutAlign_ = a;
        markDirty();
        invalidateLayout();
    }
    /// @brief Get cross-axis alignment.
    Align layoutAlign() const
    {
        return layoutAlign_;
    }

    /// @brief The size a BoxLayout gives the widget in place of its sizeHint(): 0 keeps the hint's.
    ///        Along the box a stretch wins over it; across the box it counts with an alignment
    ///        other than Fill.
    void setFixedSize(float w, float h)
    {
        if (fixedSize_.x == w && fixedSize_.y == h) return;
        fixedSize_ = { w, h };
        markDirty();
        invalidateLayout();
    }
    Vec2f fixedSize() const
    {
        return fixedSize_;
    }
    /// @brief sizeHint() with the fixed size over it: what a BoxLayout asks for.
    Vec2f layoutHint() const
    {
        Vec2f hint = fixedSize_.x > 0.0f && fixedSize_.y > 0.0f ? fixedSize_ : sizeHint();
        if (fixedSize_.x > 0.0f) hint.x = fixedSize_.x;
        if (fixedSize_.y > 0.0f) hint.y = fixedSize_.y;
        return hint;
    }

    /// @brief Set stretch factor for parent layout expansion.
    void setStretch(float s)
    {
        if (stretch_ == s) return;
        stretch_ = s;
        markDirty();
        invalidateLayout();
    }
    /// @brief Get the stretch factor.
    float stretch() const
    {
        return stretch_;
    }

protected:
    /// @brief removeChild for each of them, all children of this widget, in one pass over the children.
    void removeChildren(const ct::Vector<Widget*>& gone);
    Rect rect_;
    Widget* parent_ = nullptr;
    ct::Vector<Widget*> children_;

    bool visible_ = true;
    bool enabled_ = true;
    bool focused_ = false;
    bool hovered_ = false;
    bool pressed_ = false;
    bool tookPress_ = false; // a press was dispatched to it and its release was not yet (WidgetApp::bubble)
    bool acceptsFocus_ = false;
    bool tabStop_ = true;
    bool dirty_ = true;
    bool scrollable_ = true; // affected by parent's scroll offset
    // Showing or hiding it moves nothing: an overlay its parent draws and places itself (the grabber of a
    // SpinSlider, which appears under the pointer), so setVisible does not ask for a layout pass.
    bool layoutNeutral_ = false;

    // Layout
    Edges margins_;
    Align layoutAlign_ = Align::Fill;
    float stretch_ = 0.0f;
    Vec2f fixedSize_;

    String id_;
    ct::HashSet<String> tags_;
    ct::HashMap<String, std::any> data_;
    String tooltip_;
    TextureHandle tooltipImage_;
    float tooltipImageW_ = 0.0f;
    float tooltipImageH_ = 0.0f;
    float tooltipDelay_ = 0.6f; // seconds before tooltip appears
    CursorType cursor_ = CursorType::Arrow;
    Menu* contextMenu_ = nullptr;                      // owned - deleted in ~Widget
    struct DropHandler;
    DropHandler* dropHandler_ = nullptr;
    bool dropHere(const DragPayload& p); // false: not taken (emits)
    const ig::retained::Font* overrideFont_ = nullptr; // optional per-widget font
};

#define IG_WIDGET_CLASS(m_class, m_inherits)                                                       \
public:                                                                                            \
    friend struct ::ig::retained::WidgetFields;                                                    \
    using SelfType = m_class;                                                                      \
    using SuperType = m_inherits;                                                                  \
    static void* classPtrStatic()                                                                  \
    {                                                                                              \
        static int ptr;                                                                            \
        return &ptr;                                                                               \
    }                                                                                              \
    bool isClassPtr(void* ptr) const override                                                      \
    {                                                                                              \
        return (ptr == classPtrStatic()) || m_inherits::isClassPtr(ptr);                           \
    }                                                                                              \
    static const char* typeNameStatic()                                                            \
    {                                                                                              \
        return #m_class;                                                                           \
    }                                                                                              \
    const char* typeName() const override                                                          \
    {                                                                                              \
        return typeNameStatic();                                                                   \
    }

template<typename T>
T* widget_cast(Widget* w)
{
    static_assert(std::is_base_of<Widget, T>::value, "widget_cast needs a Widget subclass");
    static_assert(std::is_same<T, typename T::SelfType>::value, "T must use IG_WIDGET_CLASS");
    return (w && w->isClassPtr(T::classPtrStatic())) ? static_cast<T*>(w) : nullptr;
}

template<typename T>
const T* widget_cast(const Widget* w)
{
    static_assert(std::is_base_of<Widget, T>::value, "widget_cast needs a Widget subclass");
    static_assert(std::is_same<T, typename T::SelfType>::value, "T must use IG_WIDGET_CLASS");
    return (w && w->isClassPtr(T::classPtrStatic())) ? static_cast<const T*>(w) : nullptr;
}

// ═════════════════════════════════════════════════════════════════════════════
//  Layouts
// ═════════════════════════════════════════════════════════════════════════════

enum class LayoutDir
{
    Vertical,
    Horizontal
};

class BoxLayout : public Widget
{
public:
    IG_WIDGET_CLASS(BoxLayout, Widget);

    explicit BoxLayout(LayoutDir dir)
            : dir_(dir)
    {
    }

    void setSpacing(float s)
    {
        if (spacing_ == s) return;
        spacing_ = s;
        invalidateLayout();
    }
    float spacing() const
    {
        return spacing_;
    }
    LayoutDir dir() const
    {
        return dir_;
    }

    void setPadding(const Edges& e)
    {
        if (padding_ == e) return;
        padding_ = e;
        invalidateLayout();
    }
    void setPadding(float all)
    {
        setPadding(Edges(all));
    }
    void setPadding(float tb, float lr)
    {
        setPadding(Edges(tb, lr));
    }
    void setPadding(float t, float r, float b, float l)
    {
        setPadding(Edges(t, r, b, l));
    }
    const Edges& padding() const
    {
        return padding_;
    }

    void setMainAlign(MainAlign a)
    {
        if (mainAlign_ == a) return;
        mainAlign_ = a;
        invalidateLayout();
    }
    MainAlign mainAlign() const
    {
        return mainAlign_;
    }

    void layout() override;
    Vec2f sizeHint() const override;

private:
    LayoutDir dir_;
    float spacing_ = 4.0f;
    Edges padding_ = Edges(4.0f);
    MainAlign mainAlign_ = MainAlign::Start;
};

using VBoxLayout = BoxLayout; // construct with LayoutDir::Vertical
using HBoxLayout = BoxLayout; // construct with LayoutDir::Horizontal

} // namespace retained
} // namespace ig
