#include "ThumbnailGrid.hpp"
#include "ScrollWidgets.hpp"
#include "TextInputWidgets.hpp"
#include "Theme.hpp"
#include "WidgetApp.hpp"
#include "SelectionPaint.hpp"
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
constexpr float kBoxThreshold = 3.0f;
} // namespace

// The text field that names an item in place. Every key it gets is its own, so typing a name never
// reaches the shortcuts behind it.
class ThumbnailGrid::RenameInput : public TextInput
{
public:
    explicit RenameInput(ThumbnailGrid* owner)
            : owner_(owner)
    {
        setTabStop(false);
    }

    void onKeyPress(KeyEvent& e) override
    {
        const bool accept = e.key == Key::Return || e.key == Key::KPEnter;
        if (e.key != Key::Escape && !accept && e.key != Key::Tab)
        {
            TextInput::onKeyPress(e); // (what it does not use goes on to the shortcuts)
            if (!e.consumed && textclip::commitsFirst(e) && canUndo()) owner_->finishRename(true, true); // (only when typed in)
            return;
        }
        e.consumed = true;
        if (e.key == Key::Escape) owner_->finishRename(false, true);
        else if (accept)
            owner_->finishRename(true, true);
    }

    void onKeyRelease(KeyEvent& e) override
    {
        e.consumed = true;
    }

    void onFocusLost() override
    {
        TextInput::onFocusLost();
        owner_->finishRename(true, false);
    }

private:
    ThumbnailGrid* owner_;
};

ThumbnailGrid::ThumbnailGrid()
{
    acceptsFocus_ = true;
    vbar_ = createChild<ScrollBar>(ScrollBarOrientation::Vertical);
    vbar_->setScrollable(false);
    vbar_->scrolled.connect(
            [this](float v)
            {
                scrollY_ = v;
                placeRename();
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
    placeRename();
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
    if (boxing_)
    {
        before_.push_back(0);
        boxStale_ = true;
    }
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
    const bool closing = renameIdx_ == idx;
    if (closing) renameIdx_ = -1;
    else if (renameIdx_ > idx)
        --renameIdx_;
    if (anchor_ == idx) anchor_ = -1;
    else if (anchor_ > idx)
        --anchor_;
    if (boxing_ && idx < static_cast<int>(before_.size()))
    {
        before_.erase(before_.begin() + idx);
        boxStale_ = true;
    }
    reducePending_ = false;
    items_.erase(items_.begin() + idx);
    hover_ = pressed_ = -1;
    if (selected_ == idx) selected_ = -1;
    else if (selected_ > idx)
        --selected_;
    syncScroll();
    if (closing) finishRename(false, true);
}

void ThumbnailGrid::clearItems()
{
    const bool closing = renameIdx_ >= 0;
    renameIdx_ = -1;
    anchor_ = -1;
    boxing_ = boxStarted_ = reducePending_ = false;
    before_.clear();
    items_.clear();
    hover_ = pressed_ = -1;
    selected_ = -1;
    syncScroll();
    if (closing) finishRename(false, true);
}

void ThumbnailGrid::setSelected(int idx)
{
    if (multiSelect_)
    {
        if (idx < 0 || idx >= static_cast<int>(items_.size())) idx = -1;
        const bool moved = selected_ != idx;
        selectOnly(idx);
        selected_ = anchor_ = idx;
        markDirty();
        if (moved) selectionChanged.emit(idx);
        return;
    }
    if (selected_ >= 0 && selected_ < static_cast<int>(items_.size()))
        items_[selected_].selected = false;
    const bool changed = selected_ != idx;
    selected_ = idx;
    if (idx >= 0 && idx < static_cast<int>(items_.size())) items_[idx].selected = true;
    markDirty();
    if (changed) selectionChanged.emit(idx);
}

// ─────────────────────────────────────────────────────────────────────────────
//  Multi selection
// ─────────────────────────────────────────────────────────────────────────────

void ThumbnailGrid::setMultiSelect(bool on)
{
    if (on == multiSelect_) return;
    multiSelect_ = on;
    boxing_ = boxStarted_ = reducePending_ = false;
    before_.clear();
    anchor_ = selected_;
    if (!on) selectOnly(selected_);
    markDirty();
}

void ThumbnailGrid::selectedItems(ct::Vector<int>& out) const
{
    out.clear();
    for (size_t i = 0; i < items_.size(); ++i)
        if (items_[i].selected) out.push_back(static_cast<int>(i));
}

void ThumbnailGrid::setSelectedItems(const ct::Vector<int>& ids)
{
    const int count = static_cast<int>(items_.size());
    for (auto& it: items_) it.selected = false;
    int first = -1;
    for (int id: ids)
    {
        if (id < 0 || id >= count) continue;
        items_[id].selected = true;
        if (first < 0 || id < first) first = id;
        if (!multiSelect_) break;
    }
    if (!isItemSelected(selected_)) selected_ = first;
    anchor_ = selected_;
    markDirty();
}

void ThumbnailGrid::selectAll()
{
    if (!multiSelect_) return;
    for (auto& it: items_) it.selected = true;
    markDirty();
}

void ThumbnailGrid::readSelection(ct::Vector<uint8_t>& out) const
{
    out.clear();
    out.reserve(items_.size());
    for (const auto& it: items_) out.push_back(it.selected ? 1 : 0);
}

bool ThumbnailGrid::selectionDiffers(const ct::Vector<uint8_t>& before) const
{
    for (size_t i = 0; i < items_.size(); ++i)
        if (items_[i].selected != (i < before.size() && before[i] != 0)) return true;
    return false;
}

void ThumbnailGrid::selectOnly(int idx)
{
    for (auto& it: items_) it.selected = false;
    if (idx >= 0 && idx < static_cast<int>(items_.size())) items_[idx].selected = true;
}

void ThumbnailGrid::selectRange(int from, int to, bool add)
{
    const int lo = Math::min2(from, to), hi = Math::max2(from, to);
    for (int i = 0; i < static_cast<int>(items_.size()); ++i)
        items_[i].selected = (i >= lo && i <= hi) || (add && items_[i].selected);
}

bool ThumbnailGrid::emitChanges(const ct::Vector<uint8_t>& before, int wasCurrent)
{
    markDirty();
    WidgetApp& app = WidgetApp::instance();
    const int current = selected_;
    if (selectionDiffers(before) && app.emitGone(this, selectionSetChanged)) return true;
    return current != wasCurrent && app.emitGone(this, selectionChanged, selected_);
}

void ThumbnailGrid::pressMulti(MouseEvent& e)
{
    const int idx = hitTest(e.x, e.y);
    pressed_ = idx;
    pressX_ = e.x;
    pressY_ = e.y;
    reducePending_ = false;
    boxing_ = boxStarted_ = false;
    e.consumed = true;
    if (idx < 0)
    {
        const Metrics m = metrics();
        const Rect b = absoluteRect();
        boxing_ = true;
        boxStale_ = true;
        boxAdd_ = e.ctrl || e.shift;
        boxAnchorX_ = e.x - b.x;
        boxAnchorY_ = e.y - b.y + m.scroll;
        boxX_ = e.x;
        boxY_ = e.y;
        readSelection(before_);
        return;
    }

    ct::Vector<uint8_t> before;
    readSelection(before);
    const int wasCurrent = selected_;
    const bool plain = !e.ctrl && !e.shift;
    const bool again = plain && e.clickCount == 2 && idx == selected_;
    if (e.shift)
    {
        if (anchor_ < 0) anchor_ = selected_ >= 0 ? selected_ : idx;
        selectRange(anchor_, idx, e.ctrl);
    }
    else
    {
        if (e.ctrl) items_[idx].selected = !items_[idx].selected;
        else if (!items_[idx].selected)
            selectOnly(idx);
        else
            reducePending_ = true;
        anchor_ = idx;
    }
    selected_ = idx;
    if (!items_[idx].selected) pressed_ = -1; // (taken out of the set: it is not dragged)
    WidgetApp& app = WidgetApp::instance();
    if (emitChanges(before, wasCurrent) || idx >= itemCount()) return;
    if (app.emitGone(this, onItemClicked, idx) || idx >= itemCount()) return;
    if (again) onItemDoubleClicked.emit(idx);
}

void ThumbnailGrid::releaseMulti()
{
    const int wasCurrent = selected_;
    ct::Vector<uint8_t> before;
    if (boxing_)
    {
        boxing_ = false;
        before = before_;
        before_.clear();
        if (!boxStarted_)
        {
            // a click on the empty space
            if (boxAdd_) return;
            selectOnly(-1);
            selected_ = anchor_ = -1;
        }
        else
        {
            boxStarted_ = false;
            if (!isItemSelected(selected_))
            {
                selected_ = -1;
                for (int i = 0; i < itemCount() && selected_ < 0; ++i)
                    if (items_[i].selected) selected_ = i;
            }
            anchor_ = selected_;
        }
        emitChanges(before, wasCurrent);
        return;
    }
    if (!reducePending_) return;
    reducePending_ = false;
    if (pressed_ < 0 || pressed_ >= itemCount()) return;
    readSelection(before);
    selectOnly(pressed_);
    selected_ = anchor_ = pressed_;
    emitChanges(before, wasCurrent);
}

void ThumbnailGrid::onMouseRelease(MouseEvent& e)
{
    if (multiSelect_ && e.button == 0)
    {
        WidgetApp& app = WidgetApp::instance();
        const uint32_t seen = app.deletions();
        releaseMulti();
        if (app.hasGone(this, seen)) return;
    }
    Widget::onMouseRelease(e);
}

void ThumbnailGrid::updateBox()
{
    const Metrics m = metrics();
    const int count = itemCount();
    const Rect b = absoluteRect();
    const int cols = m.cols;
    const int rows = (count + cols - 1) / cols;
    const float px = boxX_ - b.x, py = boxY_ - b.y + m.scroll;
    const float x0 = Math::min2(boxAnchorX_, px), x1 = Math::max2(boxAnchorX_, px);
    const float y0 = Math::min2(boxAnchorY_, py), y1 = Math::max2(boxAnchorY_, py);
    int c0 = 0, c1 = 0, r0 = 0, r1 = 0;
    if (m.cellW > 0.f && m.cellH > 0.f)
    {
        c0 = firstWhere(0, cols, [&](int c) { return x0 <= spacing_ + c * m.cellW + thumbW_; });
        c1 = firstWhere(c0, cols, [&](int c) { return spacing_ + c * m.cellW > x1; });
        r0 = firstWhere(0, rows, [&](int r) { return y0 <= spacing_ + r * m.cellH + thumbH_ + m.labelH; });
        r1 = firstWhere(r0, rows, [&](int r) { return spacing_ + r * m.cellH > y1; });
    }
    if (c0 >= c1 || r0 >= r1) c0 = c1 = r0 = r1 = 0;

    bool changed = false;
    auto set = [&](int row, int from, int to, bool inside)
    {
        for (int i = row * cols + from; i < row * cols + to && i < count; ++i)
        {
            const bool on = inside || (boxAdd_ && i < static_cast<int>(before_.size()) && before_[i] != 0);
            if (items_[i].selected == on) continue;
            items_[i].selected = on;
            changed = true;
        }
    };
    if (boxStale_ || cols != boxCols_)
    {
        // the cells moved under the box: everything from the set at the press
        boxStale_ = false;
        boxCols_ = cols;
        for (int i = 0; i < count; ++i)
        {
            const int c = i % cols, r = i / cols;
            set(r, c, c + 1, c >= c0 && c < c1 && r >= r0 && r < r1);
        }
    }
    else
    {
        // Only the cells the box gained or lost. Rows both cover are walked only when the columns differ.
        const bool sameCols = c0 == boxC0_ && c1 == boxC1_;
        const int shared0 = Math::max2(r0, boxR0_), shared1 = Math::min2(r1, boxR1_);
        auto leftOver = [&](int from0, int from1, int keep0, int keep1, auto visit)
        {
            for (int r = from0; r < from1; ++r)
            {
                if (r >= keep0 && r < keep1)
                {
                    r = keep1 - 1;
                    continue;
                }
                visit(r);
            }
        };
        leftOver(boxR0_, boxR1_, r0, r1, [&](int r) { set(r, boxC0_, boxC1_, false); });
        leftOver(r0, r1, boxR0_, boxR1_, [&](int r) { set(r, c0, c1, true); });
        if (!sameCols)
            for (int r = shared0; r < shared1; ++r)
            {
                set(r, boxC0_, Math::min2(boxC1_, c0), false);
                set(r, Math::max2(boxC0_, c1), boxC1_, false);
                set(r, c0, Math::min2(c1, boxC0_), true);
                set(r, Math::max2(c0, boxC1_), c1, true);
            }
    }
    boxC0_ = c0;
    boxC1_ = c1;
    boxR0_ = r0;
    boxR1_ = r1;
    if (changed) markDirty();
}

void ThumbnailGrid::cancelBox()
{
    for (size_t i = 0; i < items_.size(); ++i) items_[i].selected = i < before_.size() && before_[i] != 0;
    boxing_ = boxStarted_ = false;
    before_.clear();
    markDirty();
}

// Runs in paint: the box goes on scrolling while the pointer rests past an edge
void ThumbnailGrid::autoScrollBox()
{
    const Metrics m = metrics();
    const Rect b = absoluteRect();
    const float over = boxY_ < b.y ? boxY_ - b.y : boxY_ > b.y + b.h ? boxY_ - (b.y + b.h) : 0.f;
    if (m.bar && over != 0.f)
    {
        const float speed = over * 10.f + (over > 0.f ? 120.f : -120.f);
        const float dt = Math::sane(WidgetApp::instance().deltaTime(), 0.f, 0.f, 0.05f);
        const float to = Math::sane(m.scroll + speed * dt, m.scroll, 0.f, fmaxf(0.f, m.contentH - rect_.h));
        if (to != m.scroll) setScrollY(to);
    }
    updateBox();
}

void ThumbnailGrid::paintBox(PaintContext& ctx, const Rect& b, float scroll)
{
    const float ax = b.x + boxAnchorX_, ay = b.y + boxAnchorY_ - scroll;
    const float x0 = fminf(ax, boxX_), x1 = fmaxf(ax, boxX_);
    const float y0 = fminf(ay, boxY_), y1 = fmaxf(ay, boxY_);
    paintSelectionRect(ctx, x0, y0, x1, y1);
}

// ─────────────────────────────────────────────────────────────────────────────
//  Naming an item in place
// ─────────────────────────────────────────────────────────────────────────────

void ThumbnailGrid::beginRename(int idx)
{
    if (idx < 0 || idx >= itemCount()) return;
    WidgetApp& app = WidgetApp::instance();
    if (renameIdx_ >= 0)
    {
        const uint32_t seen = app.deletions();
        finishRename(true, false);
        if (app.hasGone(this, seen) || idx >= itemCount()) return;
    }
    if (!renameInput_)
    {
        renameInput_ = createChild<RenameInput>(this);
        renameInput_->setVisible(false);
    }
    scrollToItem(idx);
    renameIdx_ = idx;
    renameInput_->setText(items_[idx].label);
    renameInput_->setVisible(true);
    placeRename();
    app.setFocused(renameInput_);
    renameInput_->selectAll();
    markDirty();
}

void ThumbnailGrid::cancelRename()
{
    finishRename(false, true);
}

void ThumbnailGrid::placeRename()
{
    if (renameIdx_ < 0 || !renameInput_) return;
    const Metrics m = metrics();
    constexpr float kHeight = 20.f;
    const float x = spacing_ + (renameIdx_ % m.cols) * m.cellW;
    const float y = spacing_ + (renameIdx_ / m.cols) * m.cellH + thumbH_ + (m.labelH - kHeight) * 0.5f - m.scroll;
    renameInput_->setRect({ x, y, thumbW_, kHeight });
}

// Also closes a field whose item is gone (renameIdx_ already -1)
void ThumbnailGrid::finishRename(bool keep, bool refocus)
{
    if (!renameInput_ || !renameInput_->isVisible()) return;
    const int idx = renameIdx_;
    renameIdx_ = -1;
    const String text = renameInput_->text();
    renameInput_->setVisible(false); // (first: the focus moving away comes back here)
    markDirty();
    WidgetApp& app = WidgetApp::instance();
    if (refocus && app.focused() == renameInput_) app.setFocused(this);
    if (keep && idx >= 0 && idx < itemCount() && !text.empty() && text != items_[idx].label)
    {
        items_[idx].label = text;
        itemRenamed.emit(idx, text);
    }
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

    if (boxing_ && boxStarted_) autoScrollBox();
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
            ctx.fill.SetColor(selectedAccent(40));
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
            Color brd = item.selected ? selectedAccent() : ec.thumbEdge;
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
    if (boxing_ && boxStarted_) paintBox(ctx, b, m.scroll);
    ctx.popClip();
    // a name field scrolled out of the view stays inside the grid
    const bool cut = renameIdx_ >= 0;
    if (cut) ctx.pushClip(b);
    Widget::paint(ctx);
    if (cut) ctx.popClip();
}

void ThumbnailGrid::onMouseMove(MouseEvent& e)
{
    const int before = hover_;
    hover_ = hitTest(e.x, e.y);
    if (hover_ != before && cardRadius_ > 0.f) markDirty();
    if ((boxing_ && boxStarted_) || fabsf(e.x - pressX_) >= kBoxThreshold || fabsf(e.y - pressY_) >= kBoxThreshold)
    {
        reducePending_ = false; // (it is a drag now)
        if (boxing_)
        {
            boxStarted_ = true;
            boxX_ = e.x;
            boxY_ = e.y;
            updateBox();
            markDirty();
            e.consumed = true;
        }
    }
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
    // (dragging inside the name field selects text)
    const WidgetApp& app = WidgetApp::instance();
    if (renameIdx_ >= 0 && renameInput_->absoluteRect().contains(app.mouseX(), app.mouseY())) return false;
    return dragPayload_ && hover_ >= 0 && hover_ < static_cast<int>(items_.size());
}

DragPayload ThumbnailGrid::onDragBegin()
{
    reducePending_ = false;
    if (!dragPayload_ || pressed_ < 0 || pressed_ >= static_cast<int>(items_.size())) return {};
    return dragPayload_(pressed_);
}

void ThumbnailGrid::onContextMenu(float x, float y)
{
    const int idx = itemAt(x, y);
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    if (multiSelect_ && isItemSelected(idx))
    {
        // a right click on an item of the selection keeps all of it
        ct::Vector<uint8_t> before;
        readSelection(before);
        const int wasCurrent = selected_;
        selected_ = idx;
        if (emitChanges(before, wasCurrent)) return;
    }
    else
        setSelected(idx);
    if (app.hasGone(this, seen)) return;
    onItemContextMenu.emit(idx, x, y);
}

void ThumbnailGrid::onMousePress(MouseEvent& e)
{
    // Another button does not break into a box
    if (boxing_ && e.button != 0)
    {
        e.consumed = true;
        return;
    }
    if (e.button == 1 && multiSelect_)
    {
        const int idx = itemAt(e.x, e.y);
        e.consumed = true;
        ct::Vector<uint8_t> before;
        readSelection(before);
        const int wasCurrent = selected_;
        if (!isItemSelected(idx))
        {
            selectOnly(idx);
            anchor_ = idx;
        }
        selected_ = idx;
        if (emitChanges(before, wasCurrent)) return;
        onItemContextMenu.emit(idx < itemCount() ? idx : -1, e.x, e.y);
        return;
    }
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
    if (multiSelect_)
    {
        pressMulti(e);
        return;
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
    if (boxing_ && boxStarted_) updateBox();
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
    if (multiSelect_ && keyMulti(e)) return;
    if (e.key == ig::retained::Key::Return || e.key == ig::retained::Key::KPEnter)
    {
        // (with nothing listening the key goes on, to a dialog's default button)
        if (selected_ < 0 || selected_ >= static_cast<int>(items_.size()) || itemActivated.empty()) return;
        e.consumed = true;
        itemActivated.emit(selected_);
        return;
    }
    if (e.key == ig::retained::Key::F2 && renameEnabled_ && selected_ >= 0 &&
            selected_ < static_cast<int>(items_.size()))
    {
        e.consumed = true;
        beginRename(selected_);
        return;
    }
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
    if (next < 0) return;
    if (!multiSelect_)
    {
        if (next == cur) return;
        e.consumed = true;
        setSelected(next);
        scrollToItem(next);
        return;
    }
    ct::Vector<uint8_t> before;
    readSelection(before);
    const int wasCurrent = selected_;
    if (e.shift)
    {
        if (anchor_ < 0) anchor_ = cur >= 0 ? cur : next;
        selectRange(anchor_, next, false);
    }
    else
    {
        selectOnly(next);
        anchor_ = next;
    }
    selected_ = next;
    if (next == wasCurrent && !selectionDiffers(before)) return;
    e.consumed = true;
    scrollToItem(next);
    emitChanges(before, wasCurrent);
}

// The keys only multi selection has; true when nothing else is to be done with the key
bool ThumbnailGrid::keyMulti(KeyEvent& e)
{
    if (boxing_)
    {
        e.consumed = true;
        if (e.key == ig::retained::Key::Escape) cancelBox();
        return true;
    }
    const bool escape = e.key == ig::retained::Key::Escape;
    if (!escape && !(e.ctrl && e.key == ig::retained::Key::A)) return false;
    ct::Vector<uint8_t> before;
    readSelection(before);
    const int wasCurrent = selected_;
    if (escape)
    {
        bool any = false;
        for (const auto& it: items_) any = any || it.selected;
        if (!any) return true;
        selectOnly(-1);
        selected_ = anchor_ = -1;
    }
    else
    {
        selectAll();
        if (selected_ < 0 && !items_.empty()) selected_ = 0;
    }
    e.consumed = true;
    emitChanges(before, wasCurrent);
    return true;
}
