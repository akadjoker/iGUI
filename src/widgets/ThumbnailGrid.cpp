#include "ThumbnailGrid.hpp"
#include "ScrollWidgets.hpp"
#include "Theme.hpp"
#include "WidgetApp.hpp"
#include <algorithm>
#include <cmath>

namespace
{
inline float setupFont(PaintContext& ctx, const Color& color, float size)
{
    ctx.font.SetFontSize(size);
    ctx.font.SetBatch(&ctx.text);
    ctx.font.SetColor(color);
    return ctx.font.GetAscender();
}

// First index in [lo, hi) where pred holds, for a pred that stays true once true.
template<typename Pred>
int firstWhere(int lo, int hi, Pred pred)
{
    while (lo < hi)
    {
        const int mid = lo + (hi - lo) / 2;
        if (pred(mid))
        {
            hi = mid;
        }
        else
        {
            lo = mid + 1;
        }
    }
    return lo;
}
} // namespace

ThumbnailGrid::ThumbnailGrid()
{
    acceptsFocus_ = true;
    vbar_ = createChild<ScrollBar>(ScrollBarOrientation::Vertical);
    vbar_->setScrollable(false);
    vbar_->scrolled.connect(
            [this](float v)
            {
                scrollY_ = v;
                markDirty();
            });
    syncScroll();
}

ThumbnailGrid::Metrics ThumbnailGrid::metrics() const
{
    Metrics m;
    m.labelH = showLabels_ ? labelSize_ + 7.f : 0.f;
    m.cellW = thumbW_ + spacing_;
    m.cellH = thumbH_ + m.labelH + spacing_;
    const int count = static_cast<int>(items_.size());
    auto layOut = [&](float viewW)
    {
        m.viewW = viewW;
        m.cols = Math::max2(1, Math::toInt((viewW - spacing_) / m.cellW, 1, 1, 1000000)); // (a width that is not a number is one column)
        const int rows = (count + m.cols - 1) / m.cols;
        m.contentH = rows == 0 ? 0.f : spacing_ + rows * m.cellH;
    };
    layOut(rect_.w);
    m.bar = ScrollBar::neededFor(m.contentH, rect_.h);
    if (m.bar) layOut(rect_.w - (ScrollBar::thickness() + 2.f));
    m.scroll = std::max(0.f, std::min(scrollY_, m.contentH - rect_.h));
    return m;
}

void ThumbnailGrid::syncScroll()
{
    const Metrics m = metrics();
    scrollY_ = m.scroll;
    vbar_->setVisible(m.bar);
    vbar_->setRect({ m.viewW + 2.f, 0.f, ScrollBar::thickness(), rect_.h });
    vbar_->setContentSize(m.contentH);
    vbar_->setViewSize(rect_.h);
    vbar_->setValue(scrollY_);
    markDirty(); // (the grid asks for a frame whenever its scroll is synced: layout and the setters that change it; not paint)
}

void ThumbnailGrid::setScrollY(float y)
{
    scrollY_ = y;
    syncScroll();
}

void ThumbnailGrid::layout()
{
    syncScroll();
    Widget::layout();
}

int ThumbnailGrid::addItem(const String& label, const Color& color)
{
    items_.push_back({ label, color, {}, false });
    syncScroll();
    return static_cast<int>(items_.size()) - 1;
}

void ThumbnailGrid::setItemTexture(int idx, ig::retained::TextureHandle tex)
{
    if (idx < 0 || idx >= static_cast<int>(items_.size())) return;
    items_[idx].tex = tex;
    markDirty();
}

void ThumbnailGrid::setItemTexture(int idx, ig::retained::TextureHandle tex, float width,
        float height)
{
    if (idx < 0 || idx >= static_cast<int>(items_.size())) return;
    items_[idx].tex = tex;
    items_[idx].texW = width;
    items_[idx].texH = height;
    markDirty();
}

void ThumbnailGrid::setItemIcon(int idx, IconId icon)
{
    if (idx < 0 || idx >= static_cast<int>(items_.size())) return;
    items_[idx].icon = icon;
    markDirty();
}

void ThumbnailGrid::removeItem(int idx)
{
    if (idx < 0 || idx >= static_cast<int>(items_.size())) return;
    items_.erase(items_.begin() + idx);
    hover_ = pressed_ = -1;
    if (selected_ == idx) selected_ = -1;
    else if (selected_ > idx)
        --selected_;
    syncScroll();
}

void ThumbnailGrid::clearItems()
{
    items_.clear();
    hover_ = pressed_ = -1;
    selected_ = -1;
    syncScroll();
}

void ThumbnailGrid::setSelected(int idx)
{
    if (selected_ >= 0 && selected_ < static_cast<int>(items_.size()))
        items_[selected_].selected = false;
    const bool changed = selected_ != idx;
    selected_ = idx;
    if (idx >= 0 && idx < static_cast<int>(items_.size())) items_[idx].selected = true;
    markDirty();
    if (changed) selectionChanged.emit(idx);
}

int ThumbnailGrid::itemAt(float x, float y) const
{
    return absoluteRect().contains(x, y) ? hitTest(x, y) : -1;
}

bool ThumbnailGrid::itemRect(int index, Rect& out) const
{
    if (index < 0 || index >= static_cast<int>(items_.size())) return false;
    const Rect b = absoluteRect();
    const Metrics m = metrics();
    const float x = b.x + spacing_ + static_cast<float>(index % m.cols) * m.cellW;
    const float y = b.y + spacing_ + static_cast<float>(index / m.cols) * m.cellH - m.scroll;
    const float left = std::max(x, b.x);
    const float top = std::max(y, b.y);
    const float right = std::min(x + thumbW_, b.x + m.viewW);
    const float bottom = std::min(y + thumbH_ + m.labelH, b.y + b.h);
    if (!(right > left && bottom > top)) return false;
    out = { left, top, right - left, bottom - top };
    return true;
}

bool ThumbnailGrid::acceptsDrop(const DragPayload& p)
{
    return dropFilter_ && dropFilter_(p, itemAt(p.dropX, p.dropY));
}

void ThumbnailGrid::onDropReceive(const DragPayload& p)
{
    itemDropped.emit(p, itemAt(p.dropX, p.dropY));
}

void ThumbnailGrid::onDragHover(const DragPayload& p, float x, float y)
{
    (void) p;
    (void) x;
    (void) y;
    if (dropFilter_) markDirty();
}

int ThumbnailGrid::hitTest(float mx, float my) const
{
    const Rect b = absoluteRect();
    const Metrics m = metrics();
    const float labelH = m.labelH;
    const float cellW = m.cellW;
    const float cellH = m.cellH;
    const int cols = m.cols;
    const float padX = spacing_;
    const float padY = spacing_;

    const int count = static_cast<int>(items_.size());
    auto colX = [&](int col) { return b.x + padX + col * cellW; };
    auto rowY = [&](int row) { return b.y + padY + row * cellH - m.scroll; };

    if (cellW < 0.f || cellH < 0.f)
    {
        for (int i = 0; i < count; ++i)
        {
            float x = colX(i % cols);
            float y = rowY(i / cols);
            if (mx >= x && mx <= x + thumbW_ && my >= y && my <= y + thumbH_ + labelH) return i;
        }
        return -1;
    }

    // Cell edges grow with the index, so the cells under the mouse are one run
    // of columns and one of rows; the first item of both runs is the hit.
    const int rows = (count + cols - 1) / cols;
    const int col = firstWhere(0, cols, [&](int c) { return mx <= colX(c) + thumbW_; });
    const int row = firstWhere(0, rows, [&](int r) { return my <= rowY(r) + thumbH_ + labelH; });
    if (col == cols || row == rows || !(mx >= colX(col)) || !(my >= rowY(row))) return -1;
    const int i = row * cols + col;
    return i < count ? i : -1;
}

void ThumbnailGrid::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const Rect b = absoluteRect();
    ctx.pushClip(b);

    // Background
    const EditorColors& ec = Theme::instance().editor;
    const Color& gridBg = bgColor_.a > 0 ? bgColor_ : ec.thumbBg;
    ctx.fill.SetColor(gridBg.r, gridBg.g, gridBg.b, gridBg.a);
    ctx.fillRect(b.x, b.y, b.w, b.h);

    const Metrics m = metrics();
    const float labelH = m.labelH;
    const float cellW = m.cellW;
    const float cellH = m.cellH;
    const int cols = m.cols;
    const float padX = spacing_;
    const float padY = spacing_;
    if (m.bar) ctx.pushClip({ b.x, b.y, m.viewW, b.h });

    float asc = 0;
    if (showLabels_) asc = setupFont(ctx, Color(200, 200, 205, 255), labelSize_);

    const int count = static_cast<int>(items_.size());
    int dropTarget = -1;
    const WidgetApp& app = WidgetApp::instance();
    if (dropFilter_ && app.isDragging())
    {
        const int under = itemAt(app.mouseX(), app.mouseY());
        if (under >= 0 && dropFilter_(*app.dragPayload(), under)) dropTarget = under;
    }
    auto rowY = [&](int row) { return b.y + padY + row * cellH - m.scroll; };
    int firstRow = 0, endRow = (count + cols - 1) / cols;
    if (cellH >= 0.f)
    {
        firstRow = firstWhere(0, endRow, [&](int r) { return !(rowY(r) + cellH < b.y); });
        endRow = firstWhere(firstRow, endRow, [&](int r) { return rowY(r) > b.y + b.h; });
    }

    for (int i = firstRow * cols; i < count && i < endRow * cols; ++i)
    {
        const auto& item = items_[i];
        int col = i % cols;
        int row = i / cols;
        float x = b.x + padX + col * cellW;
        float y = rowY(row);

        // Skip if off-screen
        if (y + cellH < b.y || y > b.y + b.h) continue;

        const bool card = cardRadius_ > 0.f;
        if (card && (item.selected || i == hover_))
        {
            Color face = item.selected ? Theme::instance().dialogBtnPrimary : Theme::instance().buttonHover;
            face.a = item.selected ? 90 : 140;
            ctx.fill.SetColor(face);
            ctx.fillRoundedRect(x - 4, y - 4, thumbW_ + 8, thumbH_ + labelH + 8, cardRadius_ + 2);
        }
        if (card)
        {
            const float radii[4] = { cardRadius_, cardRadius_, cardRadius_, cardRadius_ };
            ctx.pushClipRoundedRect({ x, y, thumbW_, thumbH_ }, radii);
        }

        // Selection highlight
        if (item.selected && !card)
        {
            ctx.fill.SetColor(255, 200, 60, 40);
            ctx.fillRect(x - 2, y - 2, thumbW_ + 4, thumbH_ + labelH + 4);
        }

        // Thumbnail
        if (item.tex)
        {
            Rect dst = { x, y, thumbW_, thumbH_ };
            if (item.texW > 0.f && item.texH > 0.f)
            {
                // Fit inside the cell, centred, keeping the aspect.
                const float fit = std::min(thumbW_ / item.texW, thumbH_ / item.texH);
                dst.w = item.texW * fit;
                dst.h = item.texH * fit;
                dst.x = x + (thumbW_ - dst.w) * 0.5f;
                dst.y = y + (thumbH_ - dst.h) * 0.5f;
                ctx.fill.SetColor(item.color.r, item.color.g, item.color.b, item.color.a);
                ctx.fillRect(x, y, thumbW_, thumbH_);
            }
            Rect uv = { 0.f, 0.f, 1.f, 1.f };
            ctx.drawImage(item.tex, dst, uv);
        }
        else
        {
            ctx.fill.SetColor(item.color.r, item.color.g, item.color.b, item.color.a);
            ctx.fillRect(x, y, thumbW_, thumbH_);

            // Subtle gradient at bottom of thumb (darkening)
            float gradH = thumbH_ * 0.3f;
            for (int g = 0; g < static_cast<int>(gradH); ++g)
            {
                float t2 = float(g) / gradH;
                uint8_t a = static_cast<uint8_t>(t2 * 80.f);
                ctx.fill.SetColor(0, 0, 0, a);
                ctx.fillRect(x, y + thumbH_ - gradH + g, thumbW_, 1);
            }
        }

        if (!item.tex && item.icon != IconId::None)
        {
            const float size = std::min(thumbW_, thumbH_) * 0.5f;
            ctx.drawIcon(item.icon, x + (thumbW_ - size) * 0.5f, y + (thumbH_ - size) * 0.5f, size);
        }

        // Border
        if (card)
        {
            ctx.popClip();
            const Color edge = item.selected ? Theme::instance().dialogBtnPrimaryHover : ec.thumbEdge;
            ctx.line.SetColor(edge);
            ctx.lineRoundedRect(x, y, thumbW_, thumbH_, cardRadius_);
            if (item.selected) ctx.lineRoundedRect(x - 1, y - 1, thumbW_ + 2, thumbH_ + 2, cardRadius_ + 1);
        }
        else
        {
            Color brd = item.selected ? Color(255, 200, 60, 255) : ec.thumbEdge;
            ctx.fill.SetColor(brd.r, brd.g, brd.b, brd.a);
            ctx.fillRect(x, y, thumbW_, 1);
            ctx.fillRect(x, y + thumbH_ - 1, thumbW_, 1);
            ctx.fillRect(x, y, 1, thumbH_);
            ctx.fillRect(x + thumbW_ - 1, y, 1, thumbH_);
        }
        if (i == dropTarget)
        {
            ctx.fill.SetColor(90, 170, 255, 255);
            ctx.fillRect(x - 2, y - 2, thumbW_ + 4, 2);
            ctx.fillRect(x - 2, y + thumbH_, thumbW_ + 4, 2);
            ctx.fillRect(x - 2, y - 2, 2, thumbH_ + 4);
            ctx.fillRect(x + thumbW_, y - 2, 2, thumbH_ + 4);
        }

        // Label (truncated to thumb width)
        if (showLabels_ && !item.label.empty())
        {
            ctx.font.SetColor(card            ? Theme::instance().textColor
                              : item.selected ? ec.thumbLabelSelected
                                              : ec.thumbLabel);
            const String shown = ctx.fitText(item.label, thumbW_);
            ctx.font.Print(shown.c_str(), x, y + thumbH_ + (labelH - labelSize_) * 0.5f + asc);
        }
    }

    if (m.bar) ctx.popClip();
    ctx.popClip();
    Widget::paint(ctx);
}

void ThumbnailGrid::onMouseMove(MouseEvent& e)
{
    const int before = hover_;
    hover_ = hitTest(e.x, e.y);
    if (hover_ != before && cardRadius_ > 0.f) markDirty();
    Widget::onMouseMove(e);
}

void ThumbnailGrid::onMouseLeave()
{
    Widget::onMouseLeave();
    if (cardRadius_ <= 0.f) return;
    hover_ = -1;
    markDirty();
}

bool ThumbnailGrid::isDragSource() const
{
    return dragPayload_ && hover_ >= 0 && hover_ < static_cast<int>(items_.size());
}

DragPayload ThumbnailGrid::onDragBegin()
{
    if (!dragPayload_ || pressed_ < 0 || pressed_ >= static_cast<int>(items_.size())) return {};
    return dragPayload_(pressed_);
}

void ThumbnailGrid::onContextMenu(float x, float y)
{
    const int idx = itemAt(x, y);
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    setSelected(idx);
    if (app.hasGone(this, seen)) return;
    onItemContextMenu.emit(idx, x, y);
}

void ThumbnailGrid::onMousePress(MouseEvent& e)
{
    if (e.button == 1)
    {
        const int idx = itemAt(e.x, e.y);
        e.consumed = true;
        WidgetApp& app = WidgetApp::instance();
        const uint32_t seen = app.deletions();
        setSelected(idx);
        if (app.hasGone(this, seen)) return; // (a handler of selectionChanged took the grid out of the tree: see WidgetApp::hasGone)
        onItemContextMenu.emit(idx, e.x, e.y);
        return;
    }
    if (e.button != 0) return;
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    if (hitTest(e.x, e.y) >= 0)
    {
        Widget::onMousePress(e);
        if (app.hasGone(this, seen)) return;
    }
    int idx = hitTest(e.x, e.y);
    pressed_ = idx;
    e.consumed = idx >= 0;
    if (idx >= 0)
    {
        const bool again = e.clickCount == 2 && idx == selected_;
        setSelected(idx);
        if (app.hasGone(this, seen)) return;
        if (app.emitGone(this, onItemClicked, idx)) return;
        if (again) onItemDoubleClicked.emit(idx);
    }
}

void ThumbnailGrid::onMouseScroll(MouseEvent& e)
{
    const Metrics m = metrics();
    if (!m.bar) return;
    e.consumed = true;
    setScrollY(m.scroll - e.scrollY * m.cellH);
}

void ThumbnailGrid::scrollToItem(int idx)
{
    const Metrics m = metrics();
    const float top = static_cast<float>(idx / m.cols) * m.cellH;
    const float bottom = top + m.cellH + spacing_;
    if (top < scrollY_) setScrollY(top);
    else if (bottom > scrollY_ + rect_.h)
        setScrollY(bottom - rect_.h);
}

void ThumbnailGrid::onKeyPress(KeyEvent& e)
{
    if (!focused_ || !isEnabledInTree()) return;
    const int count = static_cast<int>(items_.size());
    const Metrics m = metrics();
    const int cols = m.cols;
    const int lastRow = (count - 1) / cols;
    const int pageRows = std::max(1, static_cast<int>(rect_.h / m.cellH));
    const int cur = selected_ >= 0 && selected_ < count ? selected_ : -1;
    int next = -1;
    switch (e.key)
    {
        case ig::retained::Key::Home:
            if (count > 0) next = 0;
            break;
        case ig::retained::Key::End:
            if (count > 0) next = count - 1;
            break;
        case ig::retained::Key::PageUp:
            if (cur >= cols) next = std::max(0, cur / cols - pageRows) * cols + cur % cols;
            break;
        case ig::retained::Key::PageDown:
            if (cur < 0) next = count > 0 ? 0 : -1;
            else if (cur / cols < lastRow)
                next = std::min(std::min(lastRow, cur / cols + pageRows) * cols + cur % cols,
                        count - 1);
            break;
        case ig::retained::Key::Left:
            if (cur > 0) next = cur - 1;
            break;
        case ig::retained::Key::Right:
            if (cur < count - 1) next = cur + 1;
            break;
        case ig::retained::Key::Up:
            if (cur >= cols) next = cur - cols;
            break;
        case ig::retained::Key::Down:
            if (cur < 0) next = count > 0 ? 0 : -1;
            else if (cur / cols < lastRow)
                next = std::min(cur + cols, count - 1);
            break;
        default:
            break;
    }
    if (next < 0 || next == cur) return;
    e.consumed = true;
    setSelected(next);
    scrollToItem(next);
}
