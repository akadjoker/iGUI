#include "MenuWidgets.hpp" // Menu — complete type needed for delete contextMenu_
#include "pch.hpp"

// ═════════════════════════════════════════════════════════════════════════════
//  ColorProxy — bridges ctx.fill.* / ctx.line.* to ig::retained::DrawList
//  The bool doFill parameter mirrors the old RenderBatch API.
// ═════════════════════════════════════════════════════════════════════════════

void ColorProxy::Rectangle(float x, float y, float w, float h, bool doFill)
{
    if (!ctx) return;
    if (doFill) ctx->drawList.addRect({ x, y, w, h }, current);
    else
        ctx->drawList.addRectOutline({ x, y, w, h }, current);
}

void ColorProxy::RoundedRectangle(float x, float y, float w, float h, float r, int seg, bool doFill)
{
    if (!ctx) return;
    if (doFill) ctx->drawList.addRoundRectFilled({ x, y, w, h }, r, current, seg);
    else
        ctx->drawList.addRoundRect({ x, y, w, h }, r, current, 1.0f, seg);
}

void ColorProxy::Circle(float cx, float cy, float radius, bool doFill)
{
    if (!ctx) return;
    if (doFill) ctx->drawList.addCircleFilled({ cx, cy }, radius, current);
    else
        ctx->drawList.addCircle({ cx, cy }, radius, current);
}

void ColorProxy::Triangle(float x0, float y0, float x1, float y1, float x2, float y2, bool doFill)
{
    if (!ctx) return;
    if (doFill) ctx->drawList.addTriangleFilled({ x0, y0 }, { x1, y1 }, { x2, y2 }, current);
    else
        ctx->drawList.addTriangle({ x0, y0 }, { x1, y1 }, { x2, y2 }, current);
}

void ColorProxy::Line2D(float x1, float y1, float x2, float y2)
{
    if (ctx) ctx->drawList.addLine({ x1, y1 }, { x2, y2 }, current);
}

// ═════════════════════════════════════════════════════════════════════════════
//  FontProxy — bridges ctx.font.* to ig::retained::DrawList
// ═════════════════════════════════════════════════════════════════════════════

void FontProxy::SetColor(const Color& c)
{
    if (ctx) ctx->textColor_ = c;
}

void FontProxy::SetColor(u8 r, u8 g, u8 b, u8 a)
{
    if (ctx) ctx->textColor_ = { r, g, b, a };
}

void FontProxy::SetFontSize(float px)
{
    if (ctx) ctx->fontHeight_ = px > 0.0f ? px : 0.0f;
}

float FontProxy::GetFontSize() const
{
    return (ctx ? ctx->fontHeight() : 16.0f) * scale;
}

float FontProxy::GetAscender() const
{
    const Font* f = ctx ? ctx->activeFont() : nullptr;
    if (!f) return 12.0f * scale;
    return f->ascender() * scale;
}

float FontProxy::GetTextWidth(const char* text) const
{
    const Font* f = ctx ? ctx->activeFont() : nullptr;
    if (!f || !text) return 0.0f;
    return ctx->drawList.calcTextSize(*f, text, scale).x;
}

bool FontProxy::TextStart(const char* text, float x, size_t& byte, float& at) const
{
    const Font* f = ctx ? ctx->activeFont() : nullptr;
    return f && ctx->drawList.textStart(*f, text, scale, x, byte, at);
}

void FontProxy::Print(const char* text, float x, float y, const void* /*clipHint*/)
{
    const Font* f = ctx ? ctx->activeFont() : nullptr;
    if (!f || !text) return;
    ctx->drawList.addText(*f, { x, y }, ctx->textColor_, text, scale);
}

// ═════════════════════════════════════════════════════════════════════════════
//  PaintContext — wraps ig::retained::DrawList, zero backend dependencies
// ═════════════════════════════════════════════════════════════════════════════

PaintContext::PaintContext(ig::retained::DrawList& dl, const ig::retained::Font* f, IconAtlas* ico)
        : drawList(dl),
          buFont(f),
          icons(ico)
{
    fill.ctx = this;
    line.ctx = this;
    text.ctx = this;
    font.ctx = this;
}

// ── Font stack ────────────────────────────────────────────────────────────

float PaintContext::fontHeight() const
{
    return fontHeight_ > 0.0f ? fontHeight_ : Theme::instance().fontSize;
}

const ig::retained::Font* PaintContext::activeFont() const
{
    if (!buFont) return nullptr;
    const float height = fontHeight();
    if (activeBase_ != buFont || activeHeight_ != height)
    {
        active_ = buFont->atHeight(height);
        activeBase_ = buFont;
        activeHeight_ = height;
    }
    return active_;
}

void PaintContext::pushFont(const ig::retained::Font* f)
{
    fontStack_.push_back(buFont);
    buFont = f;
}

void PaintContext::popFont()
{
    if (!fontStack_.empty())
    {
        buFont = fontStack_.back();
        fontStack_.pop_back();
    }
}

// ── Clip stack ────────────────────────────────────────────────────────────

void PaintContext::pushClip(const Rect& r)
{
    drawList.pushClip({ r.x, r.y, r.w, r.h });
    clipStack_.push_back(r);
}

void PaintContext::pushClipRoundedRect(const Rect& r, const float radii[4])
{
    drawList.pushClipRoundedRect({ r.x, r.y, r.w, r.h }, radii);
    clipStack_.push_back(r);
}

void PaintContext::popClip()
{
    drawList.popClip();
    if (!clipStack_.empty()) clipStack_.pop_back();
}

const Rect& PaintContext::clipRect() const
{
    if (!clipStack_.empty())
    {
        cachedClip_ = clipStack_.back();
        return cachedClip_;
    }
    cachedClip_ = { 0.f, 0.f, 99999.f, 99999.f };
    return cachedClip_;
}

bool PaintContext::hasClip() const
{
    return !clipStack_.empty();
}

bool PaintContext::isClipped(const Rect& r) const
{
    if (clipStack_.empty()) return false;
    const Rect& c = clipStack_.back();
    return (r.x >= c.x + c.w || r.x + r.w <= c.x || r.y >= c.y + c.h || r.y + r.h <= c.y);
}

bool PaintContext::clipRectIntersect(const Rect& in, Rect& out) const
{
    const Rect& c = clipRect();
    float x0 = std::max(in.x, c.x);
    float y0 = std::max(in.y, c.y);
    float x1 = std::min(in.x + in.w, c.x + c.w);
    float y1 = std::min(in.y + in.h, c.y + c.h);
    if (x1 <= x0 || y1 <= y0) return false;
    out = { x0, y0, x1 - x0, y1 - y0 };
    return true;
}

void PaintContext::fontClip(float out[4]) const
{
    const Rect& c = clipRect();
    out[0] = c.x;
    out[1] = c.y;
    out[2] = c.w;
    out[3] = c.h;
}

// ── Fill helpers ──────────────────────────────────────────────────────────

void PaintContext::fillRect(float x, float y, float w, float h)
{
    drawList.addRect({ x, y, w, h }, fill.current);
}

void PaintContext::fillRoundedRect(float x, float y, float w, float h, float r, int seg)
{
    drawList.addRoundRectFilled({ x, y, w, h }, r, fill.current, seg);
}

void PaintContext::fillRoundedRectGradient(float x, float y, float w, float h, float r, const Color& top, const Color& bottom)
{
    if (w <= 0.0f || h <= 0.0f) return;
    r = std::min(r, std::min(w, h) * 0.5f);
    const int rows = std::max(1, static_cast<int>(std::ceil(h)));
    for (int i = 0; i < rows; ++i)
    {
        const float y0 = y + static_cast<float>(i);
        const float rowH = std::min(1.0f, y + h - y0);
        const float mid = static_cast<float>(i) + rowH * 0.5f;
        const float k = mid / h;
        float inset = 0.0f;
        const float fromEdge = std::min(mid, h - mid);
        if (fromEdge < r)
        {
            const float dy = r - fromEdge;
            inset = r - std::sqrt(std::max(0.0f, r * r - dy * dy));
        }
        const auto lerp = [k](unsigned char a, unsigned char b) {
            return static_cast<unsigned char>(static_cast<float>(a) + (static_cast<float>(b) - static_cast<float>(a)) * k + 0.5f);
        };
        const Color c(lerp(top.r, bottom.r), lerp(top.g, bottom.g), lerp(top.b, bottom.b), lerp(top.a, bottom.a));
        drawList.addRect({ x + inset, y0, w - 2.0f * inset, rowH }, c);
    }
}

void PaintContext::fillCircle(float cx, float cy, float radius)
{
    drawList.addCircleFilled({ cx, cy }, radius, fill.current);
}

void PaintContext::fillTriangle(float x1, float y1, float x2, float y2, float x3, float y3)
{
    drawList.addTriangleFilled({ x1, y1 }, { x2, y2 }, { x3, y3 }, fill.current);
}

void PaintContext::fillPolygon(const ct::Vector<ig::retained::Vec2>& points)
{
    drawList.addConvexPolyFilled(points, fill.current);
}

void PaintContext::drawPolyline(const ct::Vector<ig::retained::Vec2>& points, float thickness, bool closed)
{
    drawList.addPolyline(points, line.current, thickness, closed);
}

void PaintContext::drawCheckMark(const Rect& box, const Color& color)
{
    const float side = box.w < box.h ? box.w : box.h;
    if (side <= 0.0f || color.a == 0) return;
    const float cx = box.x + box.w * 0.5f;
    const float cy = box.y + box.h * 0.5f;
    // a short stroke down to the left of the middle, a long one up to the right: about three fifths of the box
    const float thickness = side * 0.13f > 1.5f ? side * 0.13f : 1.5f;
    drawList.pathLineTo({ cx - 0.30f * side, cy + 0.02f * side });
    drawList.pathLineTo({ cx - 0.08f * side, cy + 0.26f * side });
    drawList.pathLineTo({ cx + 0.32f * side, cy - 0.24f * side });
    drawList.pathStroke(color, thickness, false);
}

// ── Line helpers ──────────────────────────────────────────────────────────

void PaintContext::lineRect(float x, float y, float w, float h)
{
    drawList.addRectOutline({ x, y, w, h }, line.current);
}

void PaintContext::lineRoundedRect(float x, float y, float w, float h, float r, int seg)
{
    drawList.addRoundRect({ x, y, w, h }, r, line.current, 1.0f, seg);
}

void PaintContext::lineCircle(float cx, float cy, float radius)
{
    drawList.addCircle({ cx, cy }, radius, line.current);
}

void PaintContext::drawLine(float x1, float y1, float x2, float y2)
{
    drawList.addLine({ x1, y1 }, { x2, y2 }, line.current);
}

// ── Text helpers ──────────────────────────────────────────────────────────

void PaintContext::drawText(float x, float y, const char* text)
{
    if (!buFont || !text) return;
    drawList.addText(*buFont, { x, y }, textColor_, text);
}

void PaintContext::drawTextAligned(const Rect& bounds, const char* text, ig::retained::AlignX ax,
        ig::retained::AlignY ay)
{
    if (!buFont || !text) return;
    drawList.addTextAligned(*buFont, { bounds.x, bounds.y, bounds.w, bounds.h }, textColor_, text,
            ax, ay);
}

float PaintContext::textWidth(const char* text) const
{
    if (!buFont || !text) return 0.0f;
    return drawList.calcTextSize(*buFont, text).x;
}

String PaintContext::fitText(const String& text, float room, float width)
{
    if (text.empty() || (width >= 0.0f ? width : font.GetTextWidth(text.c_str())) <= room) return text;
    // The text is cut before a character - a lead byte and the continuation bytes after it - at the
    // last place where what is before it and "..." still fit. Taking one character off the end
    // and measuring again, until it fits, measured a text of n characters n times: the square of
    // its length, every frame (a label of 8000 characters took a quarter of a second). A longer
    // prefix is never narrower than a shorter one, so the place is found by halving, over the
    // bytes (each probe moved back to the start of its character: a list of the starts took five
    // allocations as it grew, for every elided cell). One buffer holds every probe, and is the
    // result in the end: a single allocation, and none for a text of 20 characters or less.
    const size_t n = text.size();
    const auto starts = [&text](size_t i) { return i == 0 || (static_cast<unsigned char>(text[i]) & 0xC0) != 0x80; };
    size_t last = n - 1; // the start of the last character: the longest prefix a cut can keep
    while (!starts(last)) --last;
    String probe;
    probe.reserve(n + 3);
    const auto fits = [&](size_t cut)
    {
        probe.assign(text.data(), cut);
        probe.append("...", 3);
        return font.GetTextWidth(probe.c_str()) <= room;
    };
    // `lo` is a cut that fits (the empty one is taken even when the dots do not), every character start
    // after `hi` is one that does not
    size_t lo = 0, hi = last;
    while (lo < hi)
    {
        size_t mid = lo + (hi - lo + 1) / 2;
        while (!starts(mid)) --mid;
        if (mid == lo)
        {
            // no character starts in (lo, mid]: the next one after lo is the only candidate left
            mid = lo + 1;
            while (mid <= hi && !starts(mid)) ++mid;
            if (mid > hi) break;
        }
        if (fits(mid)) lo = mid;
        else
            hi = mid - 1;
    }
    probe.assign(text.data(), lo);
    probe.append("...", 3);
    return probe;
}

String PaintContext::fitText(const String& text, float room, float width, ElideMode mode)
{
    if (mode == ElideMode::End) return fitText(text, room, width);
    if (width >= 0.0f && width <= room) return text;
    return fitTextTail(text, room, mode == ElideMode::Middle ? 2 : 0);
}

String PaintContext::fitTextMiddle(const String& text, float room)
{
    return fitTextTail(text, room, 2);
}

String PaintContext::fitTextStart(const String& text, float room)
{
    return fitTextTail(text, room, 0);
}

// Cuts before the end: of what is kept, `headFifths` fifths come from the start of the text.
String PaintContext::fitTextTail(const String& text, float room, size_t headFifths)
{
    if (text.empty() || font.GetTextWidth(text.c_str()) <= room) return text;
    const size_t n = text.size();
    const auto inside = [&text](size_t i) { return (static_cast<unsigned char>(text[i]) & 0xC0) == 0x80; };
    String shown;
    shown.reserve(n + 3);
    const auto keep = [&](size_t kept)
    {
        size_t head = kept * headFifths / 5;
        size_t tail = n - (kept - head);
        while (head > 0 && inside(head)) --head;
        while (tail < n && inside(tail)) ++tail;
        shown.assign(text.data(), head);
        shown.append("...", 3);
        shown.append(text.data() + tail, n - tail);
    };
    size_t lo = 0, hi = n - 1;
    while (lo < hi)
    {
        const size_t mid = lo + (hi - lo + 1) / 2;
        keep(mid);
        if (font.GetTextWidth(shown.c_str()) <= room) lo = mid;
        else
            hi = mid - 1;
    }
    keep(lo);
    return shown;
}

void PaintContext::printWithin(const Rect& bounds, const String& text, float x, float width, float y, float ascender)
{
    const bool overflows = x < bounds.x - 0.5f || x + width > bounds.x + bounds.w + 0.5f;
    if (!overflows)
    {
        font.Print(text.c_str(), x, y);
        return;
    }
    pushClip({ bounds.x, bounds.y - ascender, bounds.w, bounds.h + ascender * 2.0f });
    font.Print(text.c_str(), x, y);
    popClip();
}

void PaintContext::printElided(const Rect& bounds, const String& text, float y, float ascender, ElideMode mode)
{
    if (text.empty() || bounds.w <= 0.0f) return;
    const float width = font.GetTextWidth(text.c_str());
    if (width <= bounds.w)
    {
        font.Print(text.c_str(), bounds.x, y);
        return;
    }
    const String shown = fitText(text, bounds.w, width, mode);
    printWithin(bounds, shown, bounds.x, font.GetTextWidth(shown.c_str()), y, ascender);
}

namespace
{
// The stamps seen so far, each numbered by its place: a font state is told from another by one integer.
// A table that grows past 256 (a text size changing through hundreds of values) is forgotten and the
// numbers start again in a new generation, so a number of the old table never means one of the new.
uint32_t numberOfStamp(const FontStamp& stamp)
{
    static ct::Vector<FontStamp> known;
    static uint32_t generation = 1;
    for (size_t i = 0; i < known.size(); ++i)
        if (known[i].sameFont(stamp)) return known[i].id;
    if (known.size() >= 256)
    {
        known.clear();
        ++generation;
    }
    FontStamp numbered = stamp;
    numbered.id = (generation << 16) | static_cast<uint32_t>(known.size() + 1);
    known.push_back(numbered);
    return numbered.id;
}

} // namespace

const FontStamp& PaintContext::makeFontStamp()
{
    const float height = fontHeight();
    stampBase_ = buFont;
    stampHeight_ = fontHeight_;
    stampScale_ = font.scale;
    const Font* f = activeFont();
    stamp_ = FontStamp();
    stamp_.font = f;
    stamp_.height = height;
    stamp_.scale = font.scale;
    if (f)
    {
        stamp_.pixelHeight = f->pixelHeight();
        stamp_.pixelScale = f->pixelScale();
        stamp_.lineHeight = f->lineHeight();
        stamp_.dynamic = f->isDynamic();
        stamp_.probe = drawList.calcTextSize(*f, "Mgyj.W", font.scale).x;
    }
    stamp_.kerning = static_cast<int>(drawList.kerning());
    stamp_.id = numberOfStamp(stamp_);
    return stamp_;
}

void PaintContext::printElided(const Rect& bounds, const String& text, float y, float ascender, ElideMemo& memo)
{
    if (text.empty() || !(bounds.w > 0.0f)) return;
    printElided(bounds, text, y, ascender, memo, fontStamp().id);
}

void PaintContext::printElided(const Rect& bounds, const String& text, float y, float ascender, ElideMemo& memo, uint32_t fontId,
        ElideMode mode)
{
    if (text.empty() || !(bounds.w > 0.0f)) return;
    if (!memo.holds(text, bounds.w, fontId, mode))
    {
        rememberElided(bounds, text, y, ascender, memo, fontId, mode);
        return;
    }
    if (!memo.elided) font.Print(text.c_str(), bounds.x, y);
    else
        printWithin(bounds, memo.shown, bounds.x, memo.shownWidth, y, ascender);
}

// The memo does not hold (or the text is too long to keep): work the text out, keep it, print it. Kept out
// of line: inlined into printElided, its strings and their clean-up made every hit pay for a large frame.
#if defined(_MSC_VER)
__declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
void PaintContext::rememberElided(const Rect& bounds, const String& text, float y, float ascender, ElideMemo& memo, uint32_t fontId,
        ElideMode mode)
{
    if (text.size() > 512)
    {
        printElided(bounds, text, y, ascender, mode);
        return;
    }
    memo.text = text;
    memo.fontId = fontId;
    memo.room = bounds.w;
    memo.mode = mode;
    const float width = font.GetTextWidth(text.c_str());
    if (width <= bounds.w)
    {
        memo.elided = false;
        memo.shown.clear();
        memo.shownWidth = width;
        font.Print(text.c_str(), bounds.x, y);
        return;
    }
    memo.elided = true;
    memo.shown = fitText(text, bounds.w, width, mode);
    memo.shownWidth = font.GetTextWidth(memo.shown.c_str());
    printWithin(bounds, memo.shown, bounds.x, memo.shownWidth, y, ascender);
}

const ElideMemo& PaintContext::fitTextMemo(const String& whole, float room, ElideMemo& memo, ElideMode mode)
{
    const uint32_t fontId = fontStamp().id;
    if (memo.holds(whole, room, fontId, mode)) return memo;
    const float width = font.GetTextWidth(whole.c_str());
    // too long to keep (a document in a label would be copied into the memo): worked out, and kept as nothing
    // that holds, so the next call works it out again
    const bool keep = whole.size() <= 512;
    memo.text = keep ? whole : String();
    memo.fontId = keep ? fontId : 0;
    memo.room = room;
    memo.mode = mode;
    memo.elided = width > room;
    if (!memo.elided)
    {
        memo.shown.clear();
        memo.shownWidth = width;
        return memo;
    }
    memo.shown = fitText(whole, room, width, mode);
    memo.shownWidth = font.GetTextWidth(memo.shown.c_str());
    return memo;
}

float PaintContext::textHeight() const
{
    return buFont ? buFont->lineHeight() : 16.0f;
}

// ── Image ─────────────────────────────────────────────────────────────────

void PaintContext::drawImage(ig::retained::TextureHandle tex, const Rect& dst,
        ig::retained::Rect uv, Color tint)
{
    drawList.addImage(tex, { dst.x, dst.y, dst.w, dst.h }, uv, tint);
}

// ── Icons ─────────────────────────────────────────────────────────────────

namespace
{
const char* iconGlyph(IconId id)
{
    switch (id)
    {
        case IconId::Folder:
            return "\u25b0"; // ▰
        case IconId::FolderOpen:
            return "\u25b1"; // ▱
        case IconId::File:
            return "\u25af"; // ▯
        case IconId::FileCode:
            return "\u2328"; // ⌨
        case IconId::Book:
            return "\u25a4"; // ▤
        case IconId::Gear:
            return "\u2699"; // ⚙
        case IconId::Star:
            return "\u2605"; // ★
        case IconId::Heart:
            return "\u2665"; // ♥
        case IconId::Search:
            return "\u2315"; // ⌕
        case IconId::Plus:
            return "+";
        case IconId::Minus:
            return "\u2212"; // −
        case IconId::Check:
            return "\u2713"; // ✓
        case IconId::Cross:
            return "\u00d7"; // ×
        case IconId::ArrowRight:
            return "\u25b6"; // ▶
        case IconId::ArrowDown:
            return "\u25bc"; // ▼
        case IconId::ArrowUp:
            return "\u25b2"; // ▲
        case IconId::ArrowLeft:
            return "\u25c0"; // ◀
        case IconId::Eye:
            return "\u25c9"; // ◉
        case IconId::EyeOff:
            return "\u2298"; // ⊘
        case IconId::Lock:
            return "\u2293"; // ⊓
        case IconId::Unlock:
            return "\u2294"; // ⊔
        case IconId::Refresh:
            return "\u21bb"; // ↻
        case IconId::Trash:
            return "\u2672"; // ♲
        case IconId::Edit:
            return "\u270e"; // ✎
        case IconId::Home:
            return "\u2302"; // ⌂
        case IconId::User:
            return "\u265f"; // ♟
        case IconId::Warning:
            return "\u26a0"; // ⚠
        case IconId::Info:
            return "\u2139"; // ℹ
        case IconId::Error:
            return "\u2297"; // ⊗
        case IconId::FileImage:
            return "\u25a3"; // ▣
        case IconId::FileArchive:
            return "\u25a5"; // ▥
        case IconId::ViewDetail:
            return "\u25a4"; // ▤
        case IconId::ViewList:
            return "\u2261"; // ≡
        case IconId::ViewGrid:
            return "\u25a6"; // ▦
        case IconId::Play:
            return "\u25b6"; // ▶
        case IconId::Pause:
            return "\u2016"; // ‖
        case IconId::Stop:
            return "\u25a0"; // ■
        case IconId::StepForward:
            return "\u25b7"; // ▷
        case IconId::StepBack:
            return "\u25c1"; // ◁
        case IconId::Record:
            return "\u25cf"; // ●
        case IconId::FolderNew:
            return "\u25b0"; // ▰
        case IconId::Scissors:
            return "\u2702"; // ✂
        case IconId::Import:
            return "\u21e9"; // ⇩
        case IconId::Magnet:
            return "\u2229"; // ∩
        case IconId::MarkIn:
            return "[";
        case IconId::MarkOut:
            return "]";
        case IconId::PaintBrush:
            return "\u270e"; // ✎
        case IconId::Eraser:
            return "\u232b"; // ⌫
        case IconId::PaintBucket:
            return "\u25e9"; // ◩
        case IconId::SelectRect:
            return "\u2b1a"; // ⬚
        case IconId::Eyedropper:
            return "\u2295"; // ⊕
        case IconId::None:
        case IconId::COUNT:
            return nullptr;
    }
    return nullptr;
}
} // namespace

namespace ig
{
namespace retained
{
namespace
{
struct ImageIconSize
{
    float pixels = 0.0f;
    TextureHandle texture;
    Rect uv;
};

struct ImageIcon
{
    TextureHandle texture;
    Rect uv;
    ct::Vector<ImageIconSize> sizes;
    bool colored = false;
};

ct::Vector<ImageIcon>& imageIcons()
{
    static ct::Vector<ImageIcon> icons;
    return icons;
}
} // namespace

IconId registerImageIcon(TextureHandle texture, const Rect& uv)
{
    imageIcons().push_back(ImageIcon{ texture, uv, {}, false });
    return static_cast<IconId>(
            static_cast<int>(IconId::COUNT) + static_cast<int>(imageIcons().size()));
}

bool imageIcon(IconId id, TextureHandle& texture, Rect& uv)
{
    const int index = static_cast<int>(id) - static_cast<int>(IconId::COUNT) - 1;
    if (index < 0 || index >= static_cast<int>(imageIcons().size())) return false;
    texture = imageIcons()[static_cast<size_t>(index)].texture;
    uv = imageIcons()[static_cast<size_t>(index)].uv;
    return true;
}

void addImageIconSize(IconId id, float pixels, TextureHandle texture, const Rect& uv)
{
    const int index = static_cast<int>(id) - static_cast<int>(IconId::COUNT) - 1;
    if (index < 0 || index >= static_cast<int>(imageIcons().size()) || !(pixels > 0.0f)) return;
    imageIcons()[static_cast<size_t>(index)].sizes.push_back(ImageIconSize{ pixels, texture, uv });
}

bool imageIcon(IconId id, float pixels, TextureHandle& texture, Rect& uv, float& pictured)
{
    pictured = 0.0f;
    if (!imageIcon(id, texture, uv)) return false;
    const int index = static_cast<int>(id) - static_cast<int>(IconId::COUNT) - 1;
    const ImageIconSize* best = nullptr;
    for (const ImageIconSize& size: imageIcons()[static_cast<size_t>(index)].sizes)
    {
        const bool enough = size.pixels + 0.01f >= pixels;
        const bool had = best && best->pixels + 0.01f >= pixels;
        if (!best || (enough && (!had || size.pixels < best->pixels)) ||
                (!enough && !had && size.pixels > best->pixels))
            best = &size;
    }
    if (!best) return true;
    texture = best->texture;
    uv = best->uv;
    pictured = best->pixels;
    return true;
}

void setImageIconColored(IconId id, bool colored)
{
    const int index = static_cast<int>(id) - static_cast<int>(IconId::COUNT) - 1;
    if (index >= 0 && index < static_cast<int>(imageIcons().size()))
        imageIcons()[static_cast<size_t>(index)].colored = colored;
}

bool imageIconColored(IconId id)
{
    const int index = static_cast<int>(id) - static_cast<int>(IconId::COUNT) - 1;
    return index >= 0 && index < static_cast<int>(imageIcons().size()) &&
           imageIcons()[static_cast<size_t>(index)].colored;
}

int listKeyTarget(int key, int current, int count, int page)
{
    if (count <= 0) return current;
    const int last = count - 1;
    const int from = current >= 0 && current <= last ? current : -1;
    page = std::max(1, page);
    switch (key)
    {
        case Key::Up:
            return from > 0 ? from - 1 : current;
        case Key::Down:
            return from < last ? from + 1 : current;
        case Key::Home:
            return 0;
        case Key::End:
            return last;
        case Key::PageUp:
            return from > 0 ? std::max(0, from - page) : current;
        case Key::PageDown:
            return from < last ? std::min(last, from + page) : current;
        default:
            return current;
    }
}
} // namespace retained
} // namespace ig

void PaintContext::drawIcon(IconId id, float x, float y, float size)
{
    drawIcon(id, x, y, size, Theme::instance().iconColor); // white in the dark presets, which is what the icon sheet is made of
}

void PaintContext::drawIcon(IconId id, float x, float y, float size, const Color& tint)
{
    if (id == IconId::None || size <= 0.0f) return;

    Rect bb{ x, y, size, size };
    if (isClipped(bb)) return;

    ig::retained::TextureHandle imageTexture;
    ig::retained::Rect imageUv;
    const float pixelScale = buFont && buFont->pixelScale() > 0.0f ? buFont->pixelScale() : 1.0f;
    float pictured = 0.0f;
    if (ig::retained::imageIcon(id, size * pixelScale, imageTexture, imageUv, pictured))
    {
        if (fabsf(pictured - size * pixelScale) < 0.01f)
        {
            bb.x = floorf(x * pixelScale + 0.5f) / pixelScale;
            bb.y = floorf(y * pixelScale + 0.5f) / pixelScale;
        }
        const bool colored = ig::retained::imageIconColored(id);
        drawImage(imageTexture, bb, imageUv, colored ? Color(255, 255, 255, tint.a) : tint);
        return;
    }

    // Vector strokes when there is a drawing (sharp at any size), then the
    // procedural atlas when the backend built one, then the glyph font.
    if (ig::retained::DrawList::hasVectorIcon(id))
    {
        const float thickness = std::max(1.0f, size * 0.065f);
        drawList.addIcon(id, bb, tint, thickness);
        return;
    }
    if (icons && icons->ready())
    {
        const FloatRect src = icons->srcRect(id);
        const float tw = static_cast<float>(icons->textureWidth());
        const float th = static_cast<float>(icons->textureHeight());
        if (src.width > 0.0f && tw > 0.0f && th > 0.0f)
        {
            const ig::retained::Rect uv{ src.x / tw, src.y / th, src.width / tw, src.height / th };
            drawImage(icons->texture(), bb, uv, tint);
            return;
        }
    }
    if (!buFont) return;

    const char* glyphText = iconGlyph(id);
    if (!glyphText) return;

    const float scale = size / buFont->lineHeight();
    int len = 0;
    const uint32_t codepoint = utf8Decode(glyphText, len);
    // A font that does not have the glyph prints a '?' in its place, as it does for any text: an icon that is a
    // question mark says nothing, so there is none. The glyph is there when it is in the font's table (what was
    // baked) or, for a font that rasterises as it is asked (atHeight), when the face has it.
    if (!(buFont->hasBakedGlyph(codepoint) || (buFont->isDynamic() && buFont->hasGlyph(codepoint)))) return;
    const ig::retained::FontGlyph* glyph = buFont->findGlyph(codepoint);
    if (glyph && glyph->size.x > 0.0f && glyph->size.y > 0.0f)
    {
        const float inkW = glyph->size.x * scale;
        const float inkH = glyph->size.y * scale;
        drawList.addText(*buFont,
                { x + (size - inkW) * 0.5f - glyph->offset.x * scale,
                    y + (size - inkH) * 0.5f - glyph->offset.y * scale },
                tint, glyphText, scale);
        return;
    }
    const ig::retained::Vec2 glyphSize = drawList.calcTextSize(*buFont, glyphText, scale);
    drawList.addText(*buFont,
            { x + (size - glyphSize.x) * 0.5f,
                y + (size - glyphSize.y) * 0.5f + buFont->ascender() * scale },
            tint, glyphText, scale);
}


// ═════════════════════════════════════════════════════════════════════════════
//  Widget — tree / geometry / paint
// ═════════════════════════════════════════════════════════════════════════════

struct Widget::DropHandler
{
    ct::Function<bool(const DragPayload&)> accepts;
    ct::Function<void(const DragPayload&)> received;
    int running = 0;
    bool dead = false; // replaced, or its widget deleted, from inside one of the two
    void drop()
    {
        dead = true;
        if (running == 0) delete this;
    }
};

void Widget::setDropHandler(ct::Function<bool(const DragPayload&)> accepts, ct::Function<void(const DragPayload&)> received)
{
    if (dropHandler_) dropHandler_->drop();
    dropHandler_ = nullptr;
    if (!accepts || !received) return;
    dropHandler_ = new DropHandler();
    dropHandler_->accepts = accepts;
    dropHandler_->received = received;
}

bool Widget::dropHere(const DragPayload& p)
{
    if (DropHandler* h = dropHandler_)
    {
        ++h->running;
        const bool taken = h->accepts(p);
        if (taken && !h->dead) h->received(p);
        const bool gone = --h->running == 0 && h->dead;
        if (gone) delete h;
        if (taken || gone) return true;
    }
    if (!acceptsDrop(p)) return false;
    onDropReceive(p);
    return true;
}

Widget::~Widget()
{
    if (dropHandler_) dropHandler_->drop();
    destroyed.emit();
    // Anything still holding a pointer into this widget - the hover/focus/press
    // pointers, the tooltip, a popup being painted - has to hear about it before
    // the memory goes away. A widget the manager is never told about leaves
    // those dangling.
    if (WidgetApp* app = WidgetApp::existing()) app->notifyWidgetRemoved(this);

    // Delete owned context menu (not in children_)
    delete contextMenu_;
    contextMenu_ = nullptr;

    for (Widget* c: children_) delete c;
    children_.clear();
}

void Widget::setContextMenu(Menu* m)
{
    if (m != contextMenu_)
    {
        delete contextMenu_;
        contextMenu_ = m;
    }
}

void Widget::removeChild(Widget* child)
{
    auto it = std::find(children_.begin(), children_.end(), child);
    if (it != children_.end())
    {
        Widget* removed = *it;
        children_.erase(it);
        removed->parent_ = nullptr;
        WidgetApp& app = WidgetApp::instance();
        app.notifyWidgetRemoved(removed);
        // Out of the tree now; the memory goes when the frame phase that may be running (a
        // handler removing the widget it runs in) is over.
        app.deleteLater(removed);
        invalidateLayout();
    }
    markDirty();
}

void Widget::removeChildren(const ct::Vector<Widget*>& gone)
{
    for (Widget* w: gone) w->parent_ = nullptr;
    size_t kept = 0;
    for (size_t i = 0; i < children_.size(); ++i)
        if (children_[i]->parent_ == this) children_[kept++] = children_[i];
    children_.resize(kept);
    WidgetApp& app = WidgetApp::instance();
    invalidateLayout();
    markDirty();
    for (Widget* w: gone)
    {
        app.notifyWidgetRemoved(w);
        app.deleteLater(w);
    }
}

void Widget::invalidateLayout()
{
    if (WidgetApp* app = WidgetApp::existing()) app->requestRelayout();
}

void Widget::invalidateLayoutIfHintChanged(const HintMemo& seen)
{
    // out of a tree (or with no application) there is no layout to ask for: addChild asks when it goes in
    if (!parent_ || !WidgetApp::existing()) return;
    // no layout has asked for the hint yet: nothing to compare with, and it is the layout that measures the text (in the
    // order of the tree) when it first does
    if (seen.w < 0.0f)
    {
        invalidateLayout();
        return;
    }
    const HintMemo before = seen; // sizeHint() writes it
    const Vec2f now = sizeHint();
    if (now.x != before.w || now.y != before.h) invalidateLayout();
}

void Widget::moveChild(Widget* child, int toIndex)
{
    auto it = std::find(children_.begin(), children_.end(), child);
    if (it == children_.end())
        return;
    const int last = static_cast<int>(children_.size()) - 1;
    const int to = toIndex < 0 ? 0 : (toIndex > last ? last : toIndex);
    if (static_cast<int>(it - children_.begin()) == to) return; // already there: nothing moves
    children_.erase(it);
    if (toIndex < 0) toIndex = 0;
    if (toIndex > static_cast<int>(children_.size())) toIndex = static_cast<int>(children_.size());
    children_.insert(children_.begin() + toIndex, child);
    markDirty();
    invalidateLayout();
}

Rect Widget::absoluteRect() const
{
    Rect r = rect_;
    const Widget* child = this;
    const Widget* p = parent_;
    while (p)
    {
        r.x += p->rect_.x;
        r.y += p->rect_.y;
        // Apply scroll offset only if this child is scrollable
        if (child->scrollable_)
        {
            auto so = p->scrollOffset();
            r.x -= so.x;
            r.y -= so.y;
        }
        child = p;
        p = p->parent_;
    }
    return r;
}

Widget* Widget::findById(const String& searchId)
{
    if (id_ == searchId) return this;
    for (auto* c: children_)
    {
        Widget* found = c->findById(searchId);
        if (found) return found;
    }
    return nullptr;
}

void Widget::findByTag(const String& tag, ct::Vector<Widget*>& result)
{
    if (hasTag(tag)) result.push_back(this);
    for (auto* c: children_) c->findByTag(tag, result);
}

void Widget::layout()
{
    for (auto& c: children_) c->layout();
}

void Widget::paint(PaintContext& ctx)
{
    if (!visible_) return;
    if (children_.empty()) return;

    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    for (auto& c: children_)
    {
        if (!c->visible_) continue;
        ctx.fontHeight_ = 0.0f; // each widget starts from the theme's text size
        c->paint(ctx);
    }
}

// ═════════════════════════════════════════════════════════════════════════════
//  Widget — base event handlers (emit signals)
// ═════════════════════════════════════════════════════════════════════════════

void Widget::setEnabled(bool e)
{
    if (enabled_ == e) return;
    enabled_ = e;
    markDirty();
    if (e) return;
    WidgetApp& app = WidgetApp::instance();
    for (Widget* w = app.focused(); w; w = w->parent())
        if (w == this)
        {
            app.setFocused(nullptr);
            return;
        }
}

bool Widget::isEnabledInTree() const
{
    for (const Widget* w = this; w; w = w->parent())
        if (!w->enabled_) return false;
    return true;
}

void Widget::onMousePress(MouseEvent& e)
{
    if (!isEnabledInTree()) return;
    pressed_ = true;
    const uint32_t deletions = WidgetApp::instance().deletions();
    pressed.emit(e.button);
    // A handler may have removed (and deleted) this widget: the global event is
    // only fired while nothing went away during the signal.
    if (WidgetApp::instance().deletions() == deletions)
        WidgetApp::instance().fireEvent("press", this);
    else
        return;
    if (acceptsFocus_) e.consumed = true;
    markDirty();
}

void Widget::onMouseRelease(MouseEvent& e)
{
    bool wasPressed = pressed_;
    pressed_ = false;
    if (!isEnabledInTree()) return; // (disabled while it was held: up again, and nothing is told)
    const uint32_t deletions = WidgetApp::instance().deletions();
    released.emit(e.button);
    if (WidgetApp::instance().deletions() == deletions)
        WidgetApp::instance().fireEvent("release", this);
    else
        return;
    if (acceptsFocus_) e.consumed = true;
    markDirty();

    // clicked = press + release with left button while still inside
    if (wasPressed && e.button == 0)
    {
        Rect abs = absoluteRect();
        if (abs.contains(e.x, e.y))
        {
            const uint32_t deletions = WidgetApp::instance().deletions();
            clicked.emit();
            // The handler may have deleted this widget (a button that closes its
            // own panel): `this` cannot be used again after it ran.
            if (WidgetApp::instance().deletions() == deletions)
                WidgetApp::instance().fireEvent("click", this);
        }
    }
}

// A handler of these signals may delete the widget (a button that removes itself when the
// pointer reaches it): `this` is not touched again after one did, as in onMousePress.
void Widget::onMouseMove(MouseEvent& e)
{
    WidgetApp& app = WidgetApp::instance();
    const uint32_t deletions = app.deletions();
    moved.emit(e.localX, e.localY);
    if (app.deletions() == deletions) app.fireEvent("move", this);
}

void Widget::onMouseEnter()
{
    WidgetApp& app = WidgetApp::instance();
    const uint32_t deletions = app.deletions();
    hoverEnter.emit();
    if (app.deletions() != deletions) return;
    app.fireEvent("hover", this);
    if (app.deletions() == deletions) markDirty();
}

void Widget::onMouseLeave()
{
    pressed_ = false;
    WidgetApp& app = WidgetApp::instance();
    const uint32_t deletions = app.deletions();
    hoverLeave.emit();
    if (app.deletions() != deletions) return;
    app.fireEvent("leave", this);
    if (app.deletions() == deletions) markDirty();
}

// ═════════════════════════════════════════════════════════════════════════════
//  BoxLayout
// ═════════════════════════════════════════════════════════════════════════════

void BoxLayout::layout()
{
    const bool vert = (dir_ == LayoutDir::Vertical);

    // Available space inside padding
    float areaX = padding_.left;
    float areaY = padding_.top;
    float areaW = rect_.w - padding_.left - padding_.right;
    float areaH = rect_.h - padding_.top - padding_.bottom;

    // ── Pass 1: collect visible children, measure fixed + stretch ────────
    struct Item
    {
        Widget* w;
        Vec2f hint;
        float mainHint;   // size on main axis (from sizeHint)
        float mainMargin; // margin on main axis (before + after)
        float crossMargin;
    };

    struct Placed
    {
        float pos;
        float size;
    };

    // The two arrays of a pass (one entry for each visible child) live in a pool, one pair for each level of nesting (a layout runs the
    // layout of its children, still holding its own arrays): a box that is laid out every frame, like the content of a window, used to
    // make two heap calls each time, and takes none once its level of the pool has the room. Deeper than the pool: local arrays.
    constexpr int kPoolDepth = 8;
    static ct::Vector<Item> itemPool[kPoolDepth];
    static ct::Vector<Placed> placedPool[kPoolDepth];
    static int poolDepth = 0;
    struct PoolSlot
    {
        int slot;
        PoolSlot() : slot(poolDepth++) {}
        ~PoolSlot() { --poolDepth; }
    } pool;
    ct::Vector<Item> localItems;
    ct::Vector<Placed> localPlaced;
    ct::Vector<Item>& items = pool.slot < kPoolDepth ? itemPool[pool.slot] : localItems;
    items.clear();
    items.reserve(children_.size());

    float totalFixed = 0;
    float totalStretch = 0;
    int count = 0;

    for (auto* child: children_)
    {
        if (!child->isVisible()) continue;

        // Pre-set the cross-axis dimension so children like FlowLayout
        // can compute a width-dependent sizeHint (e.g. row wrapping).
        // We only update the single dimension without triggering markDirty.
        const Edges& m = child->margins();
        if (vert)
        {
            float cw = areaW - m.left - m.right;
            if (cw > 0 && child->rect().w != cw)
            {
                Rect r = child->rect();
                r.w = cw;
                child->setRect(r);
            }
        }
        else
        {
            float ch = areaH - m.top - m.bottom;
            if (ch > 0 && child->rect().h != ch)
            {
                Rect r = child->rect();
                r.h = ch;
                child->setRect(r);
            }
        }

        const Vec2f hint = child->layoutHint();
        float mainMargin = vert ? m.top + m.bottom : m.left + m.right;
        float crossMargin = vert ? m.left + m.right : m.top + m.bottom;

        float mainH = vert ? hint.y : hint.x;

        items.push_back({ child, hint, mainH, mainMargin, crossMargin });

        if (child->stretch() > 0)
        {
            totalStretch += child->stretch();
            totalFixed += mainMargin; // margins still consume fixed space
        }
        else
            totalFixed += mainH + mainMargin;

        count++;
    }

    if (count == 0) return;

    // Total spacing between items
    float totalSpacing = (count > 1) ? spacing_ * (count - 1) : 0;

    // Available for main axis (after padding, spacing, fixed items)
    float mainAvail = (vert ? areaH : areaW) - totalSpacing - totalFixed;
    if (mainAvail < 0) mainAvail = 0;

    // ── Pass 2: compute main-axis sizes ──────────────────────────────────
    ct::Vector<Placed>& mainPlaced = pool.slot < kPoolDepth ? placedPool[pool.slot] : localPlaced;
    mainPlaced.clear();
    mainPlaced.resize(static_cast<size_t>(count)); // (zeroed, as ct::Vector<Placed>(count) was)

    float usedMain = 0;
    for (int i = 0; i < count; ++i)
    {
        auto& it = items[i];
        if (it.w->stretch() > 0 && totalStretch > 0)
            mainPlaced[i].size = (it.w->stretch() / totalStretch) * mainAvail;
        else
            mainPlaced[i].size = it.mainHint;
        usedMain += mainPlaced[i].size + it.mainMargin;
    }
    usedMain += totalSpacing;

    // ── Pass 3: main-axis positioning (mainAlign) ────────────────────────
    float extraMain = (vert ? areaH : areaW) - usedMain;
    if (extraMain < 0) extraMain = 0;

    float gap = 0;
    float startOff = 0;

    switch (mainAlign_)
    {
        case MainAlign::Start:
            break;
        case MainAlign::Center:
            startOff = extraMain * 0.5f;
            break;
        case MainAlign::End:
            startOff = extraMain;
            break;
        case MainAlign::SpaceBetween:
            if (count > 1) gap = extraMain / (count - 1);
            break;
        case MainAlign::SpaceEvenly:
            gap = extraMain / (count + 1);
            startOff = gap;
            break;
    }

    float cursor = (vert ? areaY : areaX) + startOff;

    for (int i = 0; i < count; ++i)
    {
        auto& it = items[i];
        const Edges& m = it.w->margins();
        float mainBefore = vert ? m.top : m.left;
        float crossBefore = vert ? m.left : m.top;

        cursor += mainBefore;
        mainPlaced[i].pos = cursor;
        cursor += mainPlaced[i].size;
        cursor += (vert ? m.bottom : m.right);
        cursor += spacing_ + gap;
    }

    // ── Pass 4: cross-axis alignment + set rects ─────────────────────────
    for (int i = 0; i < count; ++i)
    {
        auto& it = items[i];
        const Edges& m = it.w->margins();
        Rect cr;

        float crossTotal = vert ? areaW : areaH;
        float crossHint = vert ? it.hint.x : it.hint.y;
        float crossMBefore = vert ? m.left : m.top;
        float crossMAfter = vert ? m.right : m.bottom;
        float crossAvail = crossTotal - crossMBefore - crossMAfter;

        float crossSize, crossPos;
        Align al = it.w->layoutAlign();
        switch (al)
        {
            case Align::Start:
                crossSize = std::min(crossHint, crossAvail);
                crossPos = (vert ? areaX : areaY) + crossMBefore;
                break;
            case Align::Center:
                crossSize = std::min(crossHint, crossAvail);
                crossPos = (vert ? areaX : areaY) + crossMBefore + (crossAvail - crossSize) * 0.5f;
                break;
            case Align::End:
                crossSize = std::min(crossHint, crossAvail);
                crossPos = (vert ? areaX : areaY) + crossMBefore + crossAvail - crossSize;
                break;
            case Align::Fill:
            default:
                crossSize = crossAvail;
                crossPos = (vert ? areaX : areaY) + crossMBefore;
                break;
        }

        if (vert)
        {
            cr.x = crossPos;
            cr.y = mainPlaced[i].pos;
            cr.w = crossSize;
            cr.h = mainPlaced[i].size;
        }
        else
        {
            cr.x = mainPlaced[i].pos;
            cr.y = crossPos;
            cr.w = mainPlaced[i].size;
            cr.h = crossSize;
        }

        it.w->setRect(cr);
        it.w->layout();
    }
}

Widget::Vec2f BoxLayout::sizeHint() const
{
    float mainAxis = padding_.top + padding_.bottom;
    float crossAxis = 0;
    int count = 0;

    if (dir_ == LayoutDir::Horizontal) mainAxis = padding_.left + padding_.right;

    for (const auto& child: children_)
    {
        if (!child->isVisible()) continue;
        const Vec2f hint = child->layoutHint();
        const Edges& m = child->margins();

        if (dir_ == LayoutDir::Vertical)
        {
            mainAxis += hint.y + m.top + m.bottom;
            crossAxis = std::max(crossAxis, hint.x + m.left + m.right);
        }
        else
        {
            mainAxis += hint.x + m.left + m.right;
            crossAxis = std::max(crossAxis, hint.y + m.top + m.bottom);
        }
        count++;
    }

    if (count > 1) mainAxis += spacing_ * (count - 1);

    if (dir_ == LayoutDir::Vertical)
    {
        crossAxis += padding_.left + padding_.right;
        return { crossAxis, mainAxis };
    }
    else
    {
        crossAxis += padding_.top + padding_.bottom;
        return { mainAxis, crossAxis };
    }
}
