#include "pch.hpp"
#include "ImageWorkspace.hpp"
#include "Theme.hpp"
#include "WidgetApp.hpp"

namespace ig
{
namespace retained
{

namespace
{
constexpr float kLeastZoom = 1.0f / 16.0f;
constexpr float kMostZoom = 64.0f;
constexpr int kMostSide = 1 << 16; // of a picture: a float still tells its pixels apart when zoomed
constexpr float kGrip = 5.0f;      // how near an edge or a pivot is taken, in the window

// Seen over any picture, in any theme.
const Color kTaken(255, 176, 32, 255);

void lineBox(PaintContext& ctx, const Rect& r, const Color& c)
{
    ctx.line.SetColor(c.r, c.g, c.b, c.a);
    ctx.lineRect(floorf(r.x), floorf(r.y), floorf(r.w), floorf(r.h));
}
void takenBox(PaintContext& ctx, const Rect& r)
{
    lineBox(ctx, { r.x - 1.0f, r.y - 1.0f, r.w + 2.0f, r.h + 2.0f }, Color(0, 0, 0, 200));
    lineBox(ctx, r, kTaken);
    lineBox(ctx, { r.x + 1.0f, r.y + 1.0f, r.w - 2.0f, r.h - 2.0f }, kTaken);
}
} // namespace

// ── ImageWorkspace ───────────────────────────────────────────────────────────

ImageWorkspace::ImageWorkspace()
{
    acceptsFocus_ = true;
}

void ImageWorkspace::setTexture(TextureHandle texture, int width, int height)
{
    width = Math::clamp(width, 0, kMostSide);
    height = Math::clamp(height, 0, kMostSide);
    const bool other = width != imageW_ || height != imageH_;
    texture_ = texture;
    imageW_ = width;
    imageH_ = height;
    markDirty();
    if (!other) return;
    fitView();
    pictureChanged();
}

void ImageWorkspace::fit()
{
    fitW_ = rect_.w;
    fitH_ = rect_.h;
    if (imageW_ <= 0 || imageH_ <= 0 || rect_.w <= 0.0f || rect_.h <= 0.0f) return;
    const float w = static_cast<float>(imageW_), h = static_cast<float>(imageH_);
    zoom_ = Math::clamp(Math::min2(rect_.w / w, rect_.h / h), kLeastZoom, kMostZoom);
    if (zoom_ > 1.0f) zoom_ = floorf(zoom_); // (a whole number of screen units for each pixel)
    panX_ = floorf((rect_.w - w * zoom_) * 0.5f);
    panY_ = floorf((rect_.h - h * zoom_) * 0.5f);
}

void ImageWorkspace::fitView()
{
    fitted_ = true;
    fit();
    markDirty();
}

void ImageWorkspace::layout()
{
    if (fitted_ && (fitW_ != rect_.w || fitH_ != rect_.h)) fit();
    else
        keepInSight();
    Widget::layout();
}

void ImageWorkspace::keepInSight()
{
    // A corner of the picture always stays, so that it cannot be lost.
    const float w = static_cast<float>(imageW_) * zoom_, h = static_cast<float>(imageH_) * zoom_;
    const float rest = 24.0f;
    panX_ = Math::clamp(panX_, Math::min2(0.0f, rest - w), Math::max2(0.0f, rect_.w - rest));
    panY_ = Math::clamp(panY_, Math::min2(0.0f, rest - h), Math::max2(0.0f, rect_.h - rest));
}

void ImageWorkspace::setZoom(float zoom)
{
    const Rect abs = absoluteRect();
    zoomAt(abs.x + abs.w * 0.5f, abs.y + abs.h * 0.5f, zoom);
}

void ImageWorkspace::zoomAt(float x, float y, float zoom)
{
    zoom = Math::sane(zoom, zoom_, kLeastZoom, kMostZoom);
    if (zoom == zoom_ || !Math::isFinite(x) || !Math::isFinite(y)) return;
    const Vec2 pixel = toImage(x, y);
    const Rect abs = absoluteRect();
    zoom_ = zoom;
    panX_ = x - abs.x - pixel.x * zoom;
    panY_ = y - abs.y - pixel.y * zoom;
    fitted_ = false;
    keepInSight();
    markDirty();
}

Vec2 ImageWorkspace::toWindow(float px, float py) const
{
    const Rect abs = absoluteRect();
    return Vec2(abs.x + panX_ + px * zoom_, abs.y + panY_ + py * zoom_);
}

Vec2 ImageWorkspace::toImage(float x, float y) const
{
    const Rect abs = absoluteRect();
    return Vec2((x - abs.x - panX_) / zoom_, (y - abs.y - panY_) / zoom_);
}

Widget::Vec2f ImageWorkspace::sizeHint() const
{
    return { 256.0f, 256.0f };
}

void ImageWorkspace::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;
    const Theme& t = Theme::instance();
    ctx.pushClip(abs);
    ctx.fill.SetColor(t.panelColor.r, t.panelColor.g, t.panelColor.b, 255);
    ctx.fillRect(abs.x, abs.y, abs.w, abs.h);
    if (imageW_ > 0 && imageH_ > 0)
    {
        const Vec2 at = toWindow(0.0f, 0.0f);
        const Rect picture = { at.x, at.y, static_cast<float>(imageW_) * zoom_, static_cast<float>(imageH_) * zoom_ };
        ctx.fill.SetColor(0, 0, 0, 70); // what is clear in the picture is told from what is outside
        ctx.fillRect(picture.x, picture.y, picture.w, picture.h);
        if (texture_) ctx.drawImage(texture_, picture, { 0.0f, 0.0f, 1.0f, 1.0f }, Color(255, 255, 255, 255));
        paintOver(ctx);
    }
    if (focused_) lineBox(ctx, abs, t.focusColor);
    ctx.popClip();
    clearDirty();
}

void ImageWorkspace::onMousePress(MouseEvent& e)
{
    if (e.button == 2 && isEnabledInTree())
    {
        panning_ = true;
        e.consumed = true;
        return;
    }
    Widget::onMousePress(e);
}

void ImageWorkspace::onMouseRelease(MouseEvent& e)
{
    if (e.button == 2 && panning_)
    {
        panning_ = false;
        e.consumed = true;
    }
    Widget::onMouseRelease(e);
}

void ImageWorkspace::onMouseMove(MouseEvent& e)
{
    if (!panning_)
    {
        Widget::onMouseMove(e);
        return;
    }
    e.consumed = true;
    if (e.relX == 0.0f && e.relY == 0.0f) return;
    panX_ += e.relX;
    panY_ += e.relY;
    fitted_ = false;
    keepInSight();
    markDirty();
}

void ImageWorkspace::onMouseScroll(MouseEvent& e)
{
    if (!isEnabledInTree() || e.scrollY == 0.0f || imageW_ <= 0) return;
    zoomAt(e.x, e.y, zoom_ * powf(1.25f, Math::sane(e.scrollY, 0.0f, -8.0f, 8.0f)));
    e.consumed = true;
}

// ── TilePalette ──────────────────────────────────────────────────────────────

void TilePalette::setTileSize(int w, int h, int spacing, int margin)
{
    tileW_ = Math::clamp(w, 1, kMostSide);
    tileH_ = Math::clamp(h, 1, kMostSide);
    spacing_ = Math::clamp(spacing, 0, kMostSide);
    margin_ = Math::clamp(margin, 0, kMostSide);
    pictureChanged();
}

void TilePalette::pictureChanged()
{
    dragging_ = false;
    hover_ = -1;
    setSelection(selection_);
}

int TilePalette::columns() const
{
    return Math::max2(0, (imageWidth() - margin_ * 2 + spacing_) / (tileW_ + spacing_));
}

int TilePalette::rows() const
{
    return Math::max2(0, (imageHeight() - margin_ * 2 + spacing_) / (tileH_ + spacing_));
}

PixelRect TilePalette::cut(PixelRect r) const
{
    const int cols = columns(), rows = this->rows();
    if (r.w <= 0 || r.h <= 0 || r.x >= cols || r.y >= rows || r.x < 0 || r.y < 0) return PixelRect();
    r.w = Math::min2(r.w, cols - r.x);
    r.h = Math::min2(r.h, rows - r.y);
    return r;
}

void TilePalette::setSelection(const PixelRect& tiles)
{
    selection_ = cut(tiles);
    anchorX_ = selection_.x;
    anchorY_ = selection_.y;
    headX_ = selection_.x + Math::max2(0, selection_.w - 1);
    headY_ = selection_.y + Math::max2(0, selection_.h - 1);
    markDirty();
}

void TilePalette::selectTile(int index)
{
    PixelRect one;
    if (index >= 0 && index < tileCount())
    {
        one.x = index % columns();
        one.y = index / columns();
        one.w = one.h = 1;
    }
    setSelection(one);
}

int TilePalette::tileInSelection(int column, int row) const
{
    if (column < 0 || row < 0 || column >= selection_.w || row >= selection_.h) return -1;
    return (selection_.y + row) * columns() + selection_.x + column;
}

PixelRect TilePalette::tileRect(int index) const
{
    PixelRect r;
    if (index < 0 || index >= tileCount()) return r;
    r.x = margin_ + index % columns() * (tileW_ + spacing_);
    r.y = margin_ + index / columns() * (tileH_ + spacing_);
    r.w = tileW_;
    r.h = tileH_;
    return r;
}

void TilePalette::nearestTile(float x, float y, int& column, int& row) const
{
    const Vec2 p = toImage(x, y);
    const float m = static_cast<float>(margin_);
    column = static_cast<int>(Math::sane(floorf((p.x - m) / static_cast<float>(tileW_ + spacing_)), 0.0f, 0.0f,
            static_cast<float>(Math::max2(0, columns() - 1))));
    row = static_cast<int>(Math::sane(floorf((p.y - m) / static_cast<float>(tileH_ + spacing_)), 0.0f, 0.0f,
            static_cast<float>(Math::max2(0, rows() - 1))));
}

int TilePalette::tileAt(float x, float y) const
{
    if (tileCount() == 0 || !absoluteRect().contains(x, y)) return -1;
    int column, row;
    nearestTile(x, y, column, row);
    const int index = row * columns() + column;
    const PixelRect r = tileRect(index);
    const Vec2 p = toImage(x, y);
    const bool inside = p.x >= static_cast<float>(r.x) && p.y >= static_cast<float>(r.y) && p.x < static_cast<float>(r.x + r.w) &&
            p.y < static_cast<float>(r.y + r.h);
    return inside ? index : -1;
}

void TilePalette::setShowGrid(bool on)
{
    if (showGrid_ == on) return;
    showGrid_ = on;
    markDirty();
}

void TilePalette::take(const PixelRect& tiles)
{
    if (selection_ == tiles) return;
    selection_ = tiles;
    markDirty();
    selectionChanged.emit(); // (last: a handler may delete the palette)
}

void TilePalette::takeTo(int column, int row)
{
    headX_ = column;
    headY_ = row;
    PixelRect r;
    r.x = Math::min2(anchorX_, column);
    r.y = Math::min2(anchorY_, row);
    r.w = Math::max2(anchorX_, column) - r.x + 1;
    r.h = Math::max2(anchorY_, row) - r.y + 1;
    take(r);
}

void TilePalette::onMousePress(MouseEvent& e)
{
    if (e.button != 0 || !isEnabledInTree())
    {
        ImageWorkspace::onMousePress(e);
        return;
    }
    e.consumed = true;
    const int index = tileAt(e.x, e.y);
    if (index < 0) return;
    dragging_ = true;
    const int column = index % columns(), row = index / columns();
    if (!e.shift || selection_.w == 0)
    {
        anchorX_ = column;
        anchorY_ = row;
    }
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    const bool twice = e.clickCount == 2;
    takeTo(column, row);
    if (twice && !app.hasGone(this, seen)) tileActivated.emit(index);
}

void TilePalette::onMouseMove(MouseEvent& e)
{
    const int at = tileAt(e.x, e.y);
    if (at != hover_)
    {
        hover_ = at;
        markDirty();
    }
    if (!dragging_)
    {
        ImageWorkspace::onMouseMove(e);
        return;
    }
    e.consumed = true;
    int column, row;
    nearestTile(e.x, e.y, column, row);
    takeTo(column, row);
}

void TilePalette::onMouseRelease(MouseEvent& e)
{
    if (e.button == 0 && dragging_)
    {
        dragging_ = false;
        e.consumed = true;
    }
    ImageWorkspace::onMouseRelease(e);
}

void TilePalette::onMouseLeave()
{
    if (hover_ != -1)
    {
        hover_ = -1;
        markDirty();
    }
    ImageWorkspace::onMouseLeave();
}

void TilePalette::onKeyPress(KeyEvent& e)
{
    const int dx = e.key == Key::Right ? 1 : e.key == Key::Left ? -1 : 0;
    const int dy = e.key == Key::Down ? 1 : e.key == Key::Up ? -1 : 0;
    if ((!dx && !dy) || e.ctrl || e.alt || e.super || tileCount() == 0 || !isEnabledInTree())
    {
        ImageWorkspace::onKeyPress(e);
        return;
    }
    e.consumed = true;
    if (selection_.w == 0)
    {
        anchorX_ = anchorY_ = 0;
        takeTo(0, 0);
        return;
    }
    const int column = Math::clamp(headX_ + dx, 0, columns() - 1), row = Math::clamp(headY_ + dy, 0, rows() - 1);
    if (!e.shift)
    {
        anchorX_ = column;
        anchorY_ = row;
    }
    takeTo(column, row);
}

void TilePalette::paintOver(PaintContext& ctx)
{
    const int cols = columns(), rows = this->rows();
    if (cols == 0 || rows == 0) return;
    const auto window = [this](const PixelRect& r) {
        const Vec2 a = toWindow(static_cast<float>(r.x), static_cast<float>(r.y));
        return Rect(a.x, a.y, static_cast<float>(r.w) * zoom(), static_cast<float>(r.h) * zoom());
    };
    // Lines nearer than a few units would hide the picture. Only what is in sight is drawn.
    const float stepX = static_cast<float>(tileW_ + spacing_) * zoom(), stepY = static_cast<float>(tileH_ + spacing_) * zoom();
    if (showGrid_ && stepX >= 6.0f && stepY >= 6.0f)
    {
        const Rect abs = absoluteRect();
        int x0, y0, x1, y1;
        nearestTile(abs.x, abs.y, x0, y0);
        nearestTile(abs.right(), abs.bottom(), x1, y1);
        ctx.line.SetColor(255, 255, 255, 50);
        if (spacing_ == 0)
        {
            const Rect first = window(tileRect(y0 * cols + x0)), last = window(tileRect(y1 * cols + x1));
            for (int c = x0; c <= x1 + 1; ++c)
            {
                const float x = floorf(first.x + static_cast<float>(c - x0) * stepX);
                ctx.drawLine(x, first.y, x, last.bottom());
            }
            for (int r = y0; r <= y1 + 1; ++r)
            {
                const float y = floorf(first.y + static_cast<float>(r - y0) * stepY);
                ctx.drawLine(first.x, y, last.right(), y);
            }
        }
        else
            for (int r = y0; r <= y1; ++r)
                for (int c = x0; c <= x1; ++c)
                {
                    const Rect w = window(tileRect(r * cols + c));
                    ctx.lineRect(floorf(w.x), floorf(w.y), floorf(w.w), floorf(w.h));
                }
    }
    if (hover_ >= 0) lineBox(ctx, window(tileRect(hover_)), Color(255, 255, 255, 140));
    if (selection_.w > 0)
    {
        const Rect a = window(tileRect(selection_.y * cols + selection_.x));
        const Rect b = window(tileRect((selection_.y + selection_.h - 1) * cols + selection_.x + selection_.w - 1));
        const Rect all = { a.x, a.y, b.right() - a.x, b.bottom() - a.y };
        ctx.fill.SetColor(kTaken.r, kTaken.g, kTaken.b, 50);
        ctx.fillRect(all.x, all.y, all.w, all.h);
        takenBox(ctx, all);
    }
}

// ── SpriteSheetEditor ────────────────────────────────────────────────────────

PixelRect SpriteSheetEditor::cut(PixelRect r) const
{
    // (in 64 bits: the application's numbers may be anything)
    const long long x0 = r.x, y0 = r.y, x1 = x0 + r.w, y1 = y0 + r.h;
    const long long w = imageWidth(), h = imageHeight();
    PixelRect out;
    const long long left = x0 < 0 ? 0 : x0, top = y0 < 0 ? 0 : y0, right = x1 > w ? w : x1, bottom = y1 > h ? h : y1;
    if (right <= left || bottom <= top) return out;
    out.x = static_cast<int>(left);
    out.y = static_cast<int>(top);
    out.w = static_cast<int>(right - left);
    out.h = static_cast<int>(bottom - top);
    return out;
}

const SpriteSheetEditor::Frame& SpriteSheetEditor::frame(int index) const
{
    static const Frame none;
    return index >= 0 && index < frameCount() ? frames_[static_cast<size_t>(index)] : none;
}

int SpriteSheetEditor::addFrame(const PixelRect& r, const String& name)
{
    Frame f;
    f.rect = cut(r);
    if (f.rect.w == 0) return -1;
    f.name = name;
    frames_.push_back(f);
    markDirty();
    return frameCount() - 1;
}

void SpriteSheetEditor::removeFrame(int index)
{
    if (index < 0 || index >= frameCount()) return;
    if (index == current_ && drag_ != Drag::New) drag_ = Drag::None; // what was dragged is gone
    frames_.erase(frames_.begin() + index);
    if (current_ == index) current_ = -1;
    else if (current_ > index)
        --current_;
    markDirty();
}

void SpriteSheetEditor::clearFrames()
{
    drag_ = Drag::None;
    current_ = -1;
    frames_.clear();
    markDirty();
}

void SpriteSheetEditor::setFrameRect(int index, const PixelRect& r)
{
    const PixelRect inside = cut(r);
    if (index < 0 || index >= frameCount() || inside.w == 0) return;
    frames_[static_cast<size_t>(index)].rect = inside;
    markDirty();
}

void SpriteSheetEditor::setFramePivot(int index, float x, float y)
{
    if (index < 0 || index >= frameCount()) return;
    Frame& f = frames_[static_cast<size_t>(index)];
    f.pivotX = Math::sane(x, f.pivotX, -8.0f, 8.0f); // (a pivot may be outside the frame)
    f.pivotY = Math::sane(y, f.pivotY, -8.0f, 8.0f);
    markDirty();
}

void SpriteSheetEditor::setFrameName(int index, const String& name)
{
    if (index < 0 || index >= frameCount()) return;
    frames_[static_cast<size_t>(index)].name = name;
}

int SpriteSheetEditor::sliceGrid(int w, int h, int spacing, int margin)
{
    clearFrames();
    if (w <= 0 || h <= 0 || spacing < 0 || margin < 0) return 0;
    for (long long y = margin; y + h <= static_cast<long long>(imageHeight()) - margin; y += static_cast<long long>(h) + spacing)
        for (long long x = margin; x + w <= static_cast<long long>(imageWidth()) - margin; x += static_cast<long long>(w) + spacing)
        {
            Frame f;
            f.rect.x = static_cast<int>(x);
            f.rect.y = static_cast<int>(y);
            f.rect.w = w;
            f.rect.h = h;
            frames_.push_back(f);
        }
    return frameCount();
}

void SpriteSheetEditor::pictureChanged()
{
    // Frames of another picture that are not in this one go.
    drag_ = Drag::None;
    for (int i = frameCount() - 1; i >= 0; --i)
    {
        const PixelRect r = cut(frames_[static_cast<size_t>(i)].rect);
        if (r.w == 0) removeFrame(i);
        else
            frames_[static_cast<size_t>(i)].rect = r;
    }
}

void SpriteSheetEditor::setCurrentFrame(int index)
{
    if (index < 0 || index >= frameCount()) index = -1;
    if (index == current_) return;
    giveUp();
    current_ = index;
    markDirty();
}

void SpriteSheetEditor::setSnap(int pixels)
{
    snap_ = Math::clamp(pixels, 1, 4096);
}

int SpriteSheetEditor::snapped(float v) const
{
    const float s = static_cast<float>(snap_);
    return static_cast<int>(Math::sane(floorf(v / s + 0.5f) * s, 0.0f, -2.0f * kMostSide, 2.0f * kMostSide));
}

int SpriteSheetEditor::frameAt(float x, float y) const
{
    if (!absoluteRect().contains(x, y)) return -1;
    const Vec2 p = toImage(x, y);
    const int px = static_cast<int>(Math::sane(floorf(p.x), -1.0f, -1.0f, static_cast<float>(kMostSide)));
    const int py = static_cast<int>(Math::sane(floorf(p.y), -1.0f, -1.0f, static_cast<float>(kMostSide)));
    if (frame(current_).rect.contains(px, py)) return current_;
    for (int i = frameCount() - 1; i >= 0; --i)
        if (frames_[static_cast<size_t>(i)].rect.contains(px, py)) return i;
    return -1;
}

bool SpriteSheetEditor::pivotAt(float x, float y) const
{
    if (current_ < 0) return false;
    const Frame& f = frame(current_);
    const Vec2 p = toWindow(static_cast<float>(f.rect.x) + f.pivotX * static_cast<float>(f.rect.w),
            static_cast<float>(f.rect.y) + f.pivotY * static_cast<float>(f.rect.h));
    // (in a frame drawn very small the pivot would leave nothing to move it by)
    const float reach = Math::min2(kGrip, static_cast<float>(Math::min2(f.rect.w, f.rect.h)) * zoom() * 0.25f);
    return fabsf(x - p.x) <= reach && fabsf(y - p.y) <= reach;
}

unsigned SpriteSheetEditor::edgesAt(float x, float y) const
{
    if (current_ < 0) return 0;
    const PixelRect& r = frame(current_).rect;
    const Vec2 a = toWindow(static_cast<float>(r.x), static_cast<float>(r.y));
    const Vec2 b = toWindow(static_cast<float>(r.x + r.w), static_cast<float>(r.y + r.h));
    if (x < a.x - kGrip || x > b.x + kGrip || y < a.y - kGrip || y > b.y + kGrip) return 0;
    // Inside, an edge takes at most a quarter of the frame, so that a small one can still be moved.
    const float inX = Math::min2(kGrip, (b.x - a.x) * 0.25f), inY = Math::min2(kGrip, (b.y - a.y) * 0.25f);
    unsigned edges = 0;
    if (x < a.x + inX) edges |= 1;
    else if (x > b.x - inX)
        edges |= 2;
    if (y < a.y + inY) edges |= 4;
    else if (y > b.y - inY)
        edges |= 8;
    return edges;
}

void SpriteSheetEditor::giveUp()
{
    if (drag_ == Drag::None) return;
    if (drag_ != Drag::New && current_ >= 0) frames_[static_cast<size_t>(current_)] = before_;
    drag_ = Drag::None;
    markDirty();
}

void SpriteSheetEditor::onMousePress(MouseEvent& e)
{
    if (e.button != 0 || !isEnabledInTree() || imageWidth() <= 0 || imageHeight() <= 0)
    {
        ImageWorkspace::onMousePress(e);
        return;
    }
    e.consumed = true;
    giveUp();
    from_ = toImage(e.x, e.y);
    edges_ = 0;
    if (pivotAt(e.x, e.y)) drag_ = Drag::Pivot;
    else if ((edges_ = edgesAt(e.x, e.y)) != 0)
        drag_ = Drag::Size;
    const int hit = drag_ == Drag::None ? frameAt(e.x, e.y) : current_;
    if (drag_ == Drag::None)
    {
        drag_ = hit >= 0 ? Drag::Move : Drag::New;
        made_ = PixelRect();
    }
    markDirty();
    before_ = frame(hit);
    if (hit == current_) return;
    current_ = hit;
    currentChanged.emit(hit); // (last)
}

void SpriteSheetEditor::onMouseMove(MouseEvent& e)
{
    if (drag_ == Drag::None)
    {
        ImageWorkspace::onMouseMove(e);
        return;
    }
    e.consumed = true;
    markDirty();
    const Vec2 p = toImage(e.x, e.y);
    if (drag_ == Drag::New)
    {
        const int x0 = snapped(from_.x), y0 = snapped(from_.y), x1 = snapped(p.x), y1 = snapped(p.y);
        PixelRect r;
        r.x = Math::min2(x0, x1);
        r.y = Math::min2(y0, y1);
        r.w = Math::max2(x0, x1) - r.x;
        r.h = Math::max2(y0, y1) - r.y;
        made_ = cut(r);
        return;
    }
    if (current_ < 0) return;
    Frame& f = frames_[static_cast<size_t>(current_)];
    const PixelRect& was = before_.rect;
    const float dx = p.x - from_.x, dy = p.y - from_.y;
    if (drag_ == Drag::Pivot)
    {
        f.pivotX = Math::sane(before_.pivotX + dx / static_cast<float>(was.w), before_.pivotX, 0.0f, 1.0f);
        f.pivotY = Math::sane(before_.pivotY + dy / static_cast<float>(was.h), before_.pivotY, 0.0f, 1.0f);
        return;
    }
    if (drag_ == Drag::Move)
    {
        // A move of less than half a step is none, so that a click on a frame off the grid does not shift it.
        const float half = 0.5f * static_cast<float>(snap_);
        if (fabsf(dx) >= half) f.rect.x = Math::clamp(snapped(static_cast<float>(was.x) + dx), 0, imageWidth() - was.w);
        else
            f.rect.x = was.x;
        if (fabsf(dy) >= half) f.rect.y = Math::clamp(snapped(static_cast<float>(was.y) + dy), 0, imageHeight() - was.h);
        else
            f.rect.y = was.y;
        return;
    }
    int left = was.x, top = was.y, right = was.x + was.w, bottom = was.y + was.h;
    if (edges_ & 1) left = Math::clamp(snapped(static_cast<float>(left) + dx), 0, right - 1);
    if (edges_ & 2) right = Math::clamp(snapped(static_cast<float>(right) + dx), left + 1, imageWidth());
    if (edges_ & 4) top = Math::clamp(snapped(static_cast<float>(top) + dy), 0, bottom - 1);
    if (edges_ & 8) bottom = Math::clamp(snapped(static_cast<float>(bottom) + dy), top + 1, imageHeight());
    f.rect.x = left;
    f.rect.y = top;
    f.rect.w = right - left;
    f.rect.h = bottom - top;
}

void SpriteSheetEditor::onMouseRelease(MouseEvent& e)
{
    if (e.button != 0 || drag_ == Drag::None)
    {
        ImageWorkspace::onMouseRelease(e);
        return;
    }
    e.consumed = true;
    markDirty();
    const Drag was = drag_;
    drag_ = Drag::None;
    if (was == Drag::New)
    {
        // A click, or a line, is not a frame.
        const int made = made_.w > 0 && made_.h > 0 ? addFrame(made_) : -1;
        if (made < 0) return;
        current_ = made;
        WidgetApp& app = WidgetApp::instance();
        const uint32_t seen = app.deletions();
        framesChanged.emit();
        if (!app.hasGone(this, seen)) currentChanged.emit(current_);
        return;
    }
    const Frame& f = frame(current_);
    if (f.rect == before_.rect && f.pivotX == before_.pivotX && f.pivotY == before_.pivotY) return;
    framesChanged.emit(); // (last)
}

void SpriteSheetEditor::onKeyPress(KeyEvent& e)
{
    if (e.ctrl || e.alt || e.super || !isEnabledInTree())
    {
        ImageWorkspace::onKeyPress(e);
        return;
    }
    if (e.key == Key::Escape && isDragging())
    {
        giveUp();
        e.consumed = true;
        return;
    }
    const int dx = e.key == Key::Right ? 1 : e.key == Key::Left ? -1 : 0;
    const int dy = e.key == Key::Down ? 1 : e.key == Key::Up ? -1 : 0;
    if (current_ < 0 || isDragging() || (!dx && !dy && e.key != Key::Delete))
    {
        ImageWorkspace::onKeyPress(e);
        return;
    }
    e.consumed = true;
    if (e.key == Key::Delete)
    {
        removeFrame(current_);
        WidgetApp& app = WidgetApp::instance();
        const uint32_t seen = app.deletions();
        framesChanged.emit();
        if (!app.hasGone(this, seen)) currentChanged.emit(current_);
        return;
    }
    const int by = e.shift ? 10 : 1;
    PixelRect& r = frames_[static_cast<size_t>(current_)].rect;
    const int x = Math::clamp(r.x + dx * by, 0, imageWidth() - r.w), y = Math::clamp(r.y + dy * by, 0, imageHeight() - r.h);
    if (x == r.x && y == r.y) return;
    r.x = x;
    r.y = y;
    markDirty();
    framesChanged.emit(); // (last)
}

void SpriteSheetEditor::onFocusLost()
{
    giveUp();
    ImageWorkspace::onFocusLost();
}

void SpriteSheetEditor::paintOver(PaintContext& ctx)
{
    const auto window = [this](const PixelRect& r) {
        const Vec2 a = toWindow(static_cast<float>(r.x), static_cast<float>(r.y));
        return Rect(a.x, a.y, static_cast<float>(r.w) * zoom(), static_cast<float>(r.h) * zoom());
    };
    const float ascender = ctx.font.GetAscender(), size = ctx.font.GetFontSize();
    char number[16];
    for (int i = 0; i < frameCount(); ++i)
    {
        const Rect r = window(frames_[static_cast<size_t>(i)].rect);
        if (ctx.isClipped(r)) continue;
        if (i != current_) lineBox(ctx, r, Color(255, 255, 255, 120));
        snprintf(number, sizeof number, "%d", i);
        if (r.h < size + 6.0f || r.w < ctx.font.GetTextWidth(number) + 6.0f) continue;
        ctx.font.SetColor(Color(255, 255, 255, 190));
        ctx.font.Print(number, r.x + 3.0f, r.y + 2.0f + ascender);
    }
    if (current_ >= 0)
    {
        const Frame& f = frame(current_);
        const Rect r = window(f.rect);
        takenBox(ctx, r);
        const float x = r.x + f.pivotX * r.w, y = r.y + f.pivotY * r.h;
        ctx.fill.SetColor(0, 0, 0, 160);
        ctx.fillCircle(x, y, kGrip);
        ctx.line.SetColor(kTaken.r, kTaken.g, kTaken.b, kTaken.a);
        ctx.drawLine(x - kGrip, y, x + kGrip, y);
        ctx.drawLine(x, y - kGrip, x, y + kGrip);
        ctx.lineCircle(x, y, 3.0f);
    }
    if (drag_ == Drag::New && made_.w > 0) lineBox(ctx, window(made_), kTaken);
}

} // namespace retained
} // namespace ig
