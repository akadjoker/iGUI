#include "ScrollWidgets.hpp"
#include "Theme.hpp"
#include "pch.hpp"

#include <algorithm>
#include <cmath>

// ═════════════════════════════════════════════════════════════════════════════
//  ScrollBar
// ═════════════════════════════════════════════════════════════════════════════

// The theme's thickness, kept to what a bar can be: a number that is not one (NaN) gives the old 8, an infinite or
// enormous one 100, one under 4 gives 4 (the thumb is drawn a pixel in from each side).
float ScrollBar::thickness()
{
    return Math::sane(Theme::instance().scrollbarWidth, kBarThickness, 4.0f, 100.0f);
}

Color ScrollBar::trackColor()
{
    const Color& p = Theme::instance().panelColor;
    return Color(p.r, p.g, p.b, 80);
}

Color ScrollBar::thumbColor(bool active)
{
    Color tc = Theme::instance().scrollbarThumb;
    if (active)
    {
        int alpha = (int) tc.a + 80;
        if (alpha > 255) alpha = 255;
        tc = tc.Shifted(40);
        tc.a = static_cast<u8>(alpha);
    }
    return tc;
}

ScrollBar::ScrollBar(ScrollBarOrientation orientation)
        : orientation_(orientation)
{
}

Widget::Vec2f ScrollBar::sizeHint() const
{
    const float thick = thickness();
    if (orientation_ == ScrollBarOrientation::Vertical) return { thick, 60.0f };
    return { 60.0f, thick };
}

void ScrollBar::clampScroll()
{
    scrollValue_ = std::max(0.0f, std::min(scrollValue_, maxValue()));
}

Rect ScrollBar::thumbRect() const
{
    Rect abs = absoluteRect();
    float maxV = maxValue();
    if (maxV <= 0.0f) return abs;

    if (orientation_ == ScrollBarOrientation::Vertical)
    {
        float trackLen = abs.h;
        float thumbLen = std::max(kMinThumbLen, trackLen * viewSize_ / contentSize_);
        thumbLen = std::min(thumbLen, trackLen);
        float travel = trackLen - thumbLen;
        float ty = (maxV > 0.0f) ? (scrollValue_ / maxV) * travel : 0.0f;
        return { abs.x, abs.y + ty, abs.w, thumbLen };
    }
    else
    {
        float trackLen = abs.w;
        float thumbLen = std::max(kMinThumbLen, trackLen * viewSize_ / contentSize_);
        thumbLen = std::min(thumbLen, trackLen);
        float travel = trackLen - thumbLen;
        float tx = (maxV > 0.0f) ? (scrollValue_ / maxV) * travel : 0.0f;
        return { abs.x + tx, abs.y, thumbLen, abs.h };
    }
}

void ScrollBar::paint(PaintContext& ctx)
{
    if (!visible_ || !needed()) return;

    Rect abs = absoluteRect();
    Rect thumb = thumbRect();

    // Track (very subtle)
    const Color track = trackColor();
    ctx.fill.SetColor(track.r, track.g, track.b, track.a);
    ctx.fill.RoundedRectangle(abs.x, abs.y, abs.w, abs.h, 4.0f, 4, true);

    // Thumb
    const Color tc = thumbColor(isHovered() || dragging_);
    ctx.fill.SetColor(tc.r, tc.g, tc.b, tc.a);
    ctx.fill.RoundedRectangle(thumb.x, thumb.y, thumb.w, thumb.h, 4.0f, 4, true);
}

void ScrollBar::onMousePress(MouseEvent& e)
{
    if (e.button != 0 || !needed()) return;
    e.consumed = true;
    Rect thumb = thumbRect();
    if (thumb.contains(e.x, e.y))
    {
        dragging_ = true;
        dragStart_ = (orientation_ == ScrollBarOrientation::Vertical) ? e.y : e.x;
        dragOrigin_ = scrollValue_;
    }
    else
    {
        // Click on track → jump
        Rect abs = absoluteRect();
        float maxV = maxValue();
        if (orientation_ == ScrollBarOrientation::Vertical)
        {
            float ratio = (abs.h > 0.0f) ? (e.y - abs.y) / abs.h : 0.0f;
            scrollValue_ = ratio * maxV;
        }
        else
        {
            float ratio = (abs.w > 0.0f) ? (e.x - abs.x) / abs.w : 0.0f;
            scrollValue_ = ratio * maxV;
        }
        clampScroll();
        markDirty();
        scrolled.emit(scrollValue_);
    }
}

void ScrollBar::onMouseRelease(MouseEvent& e)
{
    (void) e;
    dragging_ = false;
}

void ScrollBar::onMouseMove(MouseEvent& e)
{
    if (!dragging_) return;
    Rect abs = absoluteRect();
    float maxV = maxValue();

    if (orientation_ == ScrollBarOrientation::Vertical)
    {
        float trackLen = abs.h;
        float thumbLen = std::max(kMinThumbLen, trackLen * viewSize_ / contentSize_);
        float travel = trackLen - thumbLen;
        if (travel <= 0.0f) return;
        float delta = e.y - dragStart_;
        scrollValue_ = dragOrigin_ + delta * maxV / travel;
    }
    else
    {
        float trackLen = abs.w;
        float thumbLen = std::max(kMinThumbLen, trackLen * viewSize_ / contentSize_);
        float travel = trackLen - thumbLen;
        if (travel <= 0.0f) return;
        float delta = e.x - dragStart_;
        scrollValue_ = dragOrigin_ + delta * maxV / travel;
    }
    clampScroll();
    markDirty();
    scrolled.emit(scrollValue_);
}

// ═════════════════════════════════════════════════════════════════════════════
//  ScrollView
// ═════════════════════════════════════════════════════════════════════════════

ScrollView::ScrollView()
{
    vbar_ = createChild<ScrollBar>(ScrollBarOrientation::Vertical);
    vbar_->setScrollable(false);
    vbar_->scrolled.connect([this](float v) { setScrollY(v); });

    hbar_ = createChild<ScrollBar>(ScrollBarOrientation::Horizontal);
    hbar_->setScrollable(false);
    hbar_->scrolled.connect([this](float v) { setScrollX(v); });
}

void ScrollView::setHorizontalScroll(bool on)
{
    if (horizontal_ == on) return;
    horizontal_ = on;
    if (!on) scrollX_ = 0.0f;
    markDirty();
    invalidateLayout();
}

void ScrollView::setScrollX(float v)
{
    scrollX_ = v;
    hbar_->setValue(v);
    markDirty();
}

void ScrollView::setScrollY(float v)
{
    scrollY_ = v;
    vbar_->setValue(v);
    markDirty();
}

void ScrollView::updateBars()
{
    float vw = rect_.w;
    float vh = rect_.h;

    bool needV = vbar_ && contentH_ > vh + 0.5f;
    bool needH = hbar_ && contentW_ > vw + 0.5f;

    const float thick = ScrollBar::thickness();
    float barThick = thick + kBarGap;
    barRoom_ = barThick; // (paint uses this one: the theme is asked at layout, not at every paint)
    float viewW = needV ? vw - barThick : vw;
    float viewH = needH ? vh - barThick : vh;

    if (vbar_)
    {
        vbar_->setVisible(needV);
        vbar_->setRect({ viewW + kBarGap, 0, thick, viewH });
        vbar_->setContentSize(contentH_);
        vbar_->setViewSize(viewH);
    }
    if (hbar_)
    {
        hbar_->setVisible(needH);
        hbar_->setRect({ 0, viewH + kBarGap, viewW, thick });
        hbar_->setContentSize(contentW_);
        hbar_->setViewSize(viewW);
    }

    // Clamp scroll positions
    float maxX = std::max(0.0f, contentW_ - viewW);
    float maxY = std::max(0.0f, contentH_ - viewH);
    scrollX_ = std::min(scrollX_, maxX);
    scrollY_ = std::min(scrollY_, maxY);
}

void ScrollView::layout()
{
    if (!contentWidget_)
    {
        Widget::layout();
        return;
    }

    // First pass: measure the content at the width of the view, never at the width it asked for the time before: a hint
    // that follows the content's own rectangle (a widget that asks for the width it has) would otherwise hold the content
    // at its widest for ever, and the horizontal bar with it
    contentWidget_->setScrollable(true);
    contentWidget_->setRect({ 0, 0, rect_.w, max2(rect_.h, contentH_) });
    contentWidget_->layout();

    // Read the content's resulting size hint
    auto sh = contentWidget_->sizeHint();
    contentW_ = horizontal_ ? std::max(sh.x, rect_.w) : rect_.w;
    contentH_ = sh.y;

    updateBars();

    // Second pass: content rect = viewport dimensions (excluding scrollbar areas).
    // The scroll offset handles showing the overflowing content.
    float barThick = ScrollBar::thickness() + kBarGap;
    bool needV = vbar_ && vbar_->isVisible();
    bool needH = hbar_ && hbar_->isVisible();
    float viewW = needV ? rect_.w - barThick : rect_.w;
    float viewH = needH ? rect_.h - barThick : rect_.h;
    // as wide as it asked for when that is more than the view (the horizontal bar scrolls over it), else as the view
    contentWidget_->setRect({ 0, 0, needH ? max2(viewW, contentW_) : viewW, contentH_ });
    contentWidget_->layout();
}

void ScrollView::paint(PaintContext& ctx)
{
    if (!visible_) return;

    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    // Clip to view area (exclude scrollbar region). The room of the bars is the one the layout took from the theme.
    bool needV = vbar_ && vbar_->isVisible();
    bool needH = hbar_ && hbar_->isVisible();
    float viewW = needV ? abs.w - barRoom_ : abs.w;
    float viewH = needH ? abs.h - barRoom_ : abs.h;

    Rect viewRect = { abs.x, abs.y, viewW, viewH };

    // Paint scrollbars first (same scissor as background, merges with it)
    if (needV) vbar_->paint(ctx);
    if (needH) hbar_->paint(ctx);

    ctx.pushClip(viewRect);
    if (contentWidget_) contentWidget_->paint(ctx);
    ctx.popClip();
}

void ScrollView::onMouseScroll(MouseEvent& e)
{
    float step = 30.0f;
    if (e.scrollY != 0.0f && vbar_->isVisible())
    {
        scrollY_ -= e.scrollY * step;
        scrollY_ = std::max(0.0f, std::min(scrollY_, vbar_->maxValue()));
        vbar_->setValue(scrollY_);
        markDirty();
        e.consumed = true;
    }
    if (e.scrollX != 0.0f && hbar_->isVisible())
    {
        scrollX_ -= e.scrollX * step;
        scrollX_ = std::max(0.0f, std::min(scrollX_, hbar_->maxValue()));
        hbar_->setValue(scrollX_);
        markDirty();
        e.consumed = true;
    }
}

// ═════════════════════════════════════════════════════════════════════════════
//  ListBox
// ═════════════════════════════════════════════════════════════════════════════

void ListBox::addItem(const String& text)
{
    items_.push_back(text);
    syncScrollBar();
}

void ListBox::removeItem(int index)
{
    if (index < 0 || index >= static_cast<int>(items_.size())) return;
    items_.erase(items_.begin() + index);
    if (selectedIdx_ == index) selectedIdx_ = -1;
    else if (selectedIdx_ > index)
        --selectedIdx_;
    syncScrollBar();
}

void ListBox::clearItems()
{
    items_.clear();
    selectedIdx_ = -1;
    scrollOffset_ = 0.0f;
    syncScrollBar();
}

static const String kEmptyString;
const String& ListBox::itemText(int index) const
{
    if (index < 0 || index >= static_cast<int>(items_.size())) return kEmptyString;
    return items_[static_cast<size_t>(index)];
}

void ListBox::setSelectedIndex(int idx)
{
    if (idx < -1 || idx >= static_cast<int>(items_.size())) return;
    selectedIdx_ = idx;
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    selectionChanged.emit(selectedIdx_);
    if (app.hasGone(this, seen)) return; // (the handler deleted the list: see WidgetApp::hasGone)
    markDirty();
}

void ListBox::clearSelection()
{
    setSelectedIndex(-1);
}

float ListBox::itemHeight() const
{
    const auto& t = Theme::instance();
    return t.fontSize + t.padding * 2.0f;
}

void ListBox::clampScroll()
{
    float total = static_cast<float>(items_.size()) * itemHeight();
    float maxOff = std::max(0.0f, total - rect_.h);
    scrollOffset_ = std::max(0.0f, std::min(scrollOffset_, maxOff));
}

void ListBox::syncScrollBar()
{
    clampScroll();
    if (vbar_)
    {
        vbar_->setContentSize(static_cast<float>(items_.size()) * itemHeight());
        vbar_->setViewSize(rect_.h);
    }
    markDirty();
}

int ListBox::itemAtY(float absY) const
{
    Rect abs = absoluteRect();
    float relY = absY - abs.y + scrollOffset_;
    int idx = static_cast<int>(relY / itemHeight());
    if (idx < 0 || idx >= static_cast<int>(items_.size())) return -1;
    return idx;
}

void ListBox::layout()
{
    if (!vbar_)
    {
        vbar_ = createChild<ScrollBar>(ScrollBarOrientation::Vertical);
        vbar_->setScrollable(false);
        vbar_->scrolled.connect(
                [this](float v)
                {
                    scrollOffset_ = v;
                    markDirty();
                });
    }

    const float thick = ScrollBar::thickness();
    float barThick = thick + 2.0f;
    barRoom_ = barThick; // (paint and itemRect use this one: the theme is asked at layout, not at every paint)
    float viewW = rect_.w - barThick;
    float total = static_cast<float>(items_.size()) * itemHeight();

    vbar_->setRect({ viewW + 2.0f, 0, thick, rect_.h });
    vbar_->setContentSize(total);
    vbar_->setViewSize(rect_.h);
    clampScroll();
}

void ListBox::paint(PaintContext& ctx)
{
    if (!visible_) return;

    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    const auto& t = Theme::instance();

    // Background
    ctx.fill.SetColor(t.inputBg.r, t.inputBg.g, t.inputBg.b, t.inputBg.a);
    ctx.fill.RoundedRectangle(abs.x, abs.y, abs.w, abs.h, t.borderRadius, 6, true);
    ctx.line.SetColor(t.borderColor.r, t.borderColor.g, t.borderColor.b, t.borderColor.a);
    ctx.line.RoundedRectangle(abs.x, abs.y, abs.w, abs.h, t.borderRadius, 6, false);

    float ih = itemHeight();
    float viewW = abs.w;

    // Paint scrollbar first — same scissor as background, merges without clip change. (The room it takes is read after it
    // is painted: that is where the compiler needs no register kept across the call.)
    if (vbar_ && vbar_->needed())
    {
        vbar_->paint(ctx);
        viewW -= barRoom_;
    }

    ctx.pushClip({ abs.x, abs.y, viewW, abs.h });

    int first = static_cast<int>(scrollOffset_ / ih);
    int last = static_cast<int>((scrollOffset_ + abs.h) / ih) + 1;
    last = std::min(last, static_cast<int>(items_.size()));

    if (overrideFont_) ctx.pushFont(overrideFont_);
    ctx.font.SetFontSize(t.fontSize);
    ctx.font.SetBatch(&ctx.text);

    for (int i = first; i < last; ++i)
    {
        float iy = abs.y + static_cast<float>(i) * ih - scrollOffset_;

        if (i == selectedIdx_)
        {
            ctx.fill.SetColor(t.selectionColor.r, t.selectionColor.g, t.selectionColor.b,
                    t.selectionColor.a);
            ctx.fill.Rectangle(abs.x, iy, viewW, ih, true);
        }
        else if (isHovered())
        {
            // Per-row hover is handled via mouse move — skip for now
        }

        float asc = ctx.font.GetAscender();
        float ty = iy + t.padding + asc;
        float tx = abs.x + t.padding;

        // the text of the selected row is selectionText, as in the trees and the grids (textColor over the selection was 3.8:1 in the dark preset)
        const Color& tc = i == selectedIdx_ ? t.selectionText : t.textColor;
        ctx.font.SetColor(tc.r, tc.g, tc.b, tc.a);
        ctx.font.Print(items_[static_cast<size_t>(i)].c_str(), tx, ty);
    }

    if (overrideFont_) ctx.popFont();
    ctx.popClip();
}

void ListBox::onMousePress(MouseEvent& e)
{
    if (e.button != 0) return;
    int idx = itemAtY(e.y);
    if (idx >= 0) setSelectedIndex(idx);
}

void ListBox::onMouseScroll(MouseEvent& e)
{
    if (!vbar_ || !vbar_->needed()) return;
    e.consumed = true;
    float step = itemHeight() * 2.0f;
    scrollOffset_ -= e.scrollY * step;
    clampScroll();
    if (vbar_) vbar_->setValue(scrollOffset_);
    markDirty();
}

bool ListBox::itemRect(int index, Rect& out)
{
    if (index < 0 || index >= static_cast<int>(items_.size())) return false;
    scrollToItem(index);
    const Rect abs = absoluteRect();
    const float ih = itemHeight();
    const float barW = (vbar_ && vbar_->needed()) ? barRoom_ : 0.0f;
    out = { abs.x, abs.y + static_cast<float>(index) * ih - scrollOffset_, abs.w - barW, ih };
    return true;
}

bool ListBox::visibleItemRect(int index, Rect& out) const
{
    if (index < 0 || index >= static_cast<int>(items_.size())) return false;
    const Rect abs = absoluteRect();
    const float ih = itemHeight();
    const float barW = (vbar_ && vbar_->needed()) ? barRoom_ : 0.0f;
    const float y = abs.y + static_cast<float>(index) * ih - scrollOffset_;
    const float top = std::max(y, abs.y);
    const float bottom = std::min(y + ih, abs.y + abs.h);
    if (!(bottom > top && abs.w > barW)) return false;
    out = { abs.x, top, abs.w - barW, bottom - top };
    return true;
}

void ListBox::scrollToItem(int idx)
{
    const float ih = itemHeight();
    const float top = static_cast<float>(idx) * ih;
    if (top < scrollOffset_) scrollOffset_ = top;
    else if (top + ih > scrollOffset_ + rect_.h)
        scrollOffset_ = top + ih - rect_.h;
    clampScroll();
    if (vbar_) vbar_->setValue(scrollOffset_);
    markDirty();
}

void ListBox::onKeyPress(KeyEvent& e)
{
    if (!focused_ || !isEnabledInTree()) return;
    const int page = static_cast<int>(rect_.h / itemHeight());
    const int next = listKeyTarget(e.key, selectedIdx_, itemCount(), page);
    if (next == selectedIdx_) return;
    e.consumed = true;
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    setSelectedIndex(next);
    if (app.hasGone(this, seen)) return;
    scrollToItem(next);
}

// ═════════════════════════════════════════════════════════════════════════════
//  ListWidget
// ═════════════════════════════════════════════════════════════════════════════

float ListWidget::rowH() const
{
    const auto& t = Theme::instance();
    return t.buttonHeight + kRowPad * 2.0f;
}

void ListWidget::clampScroll()
{
    float total = static_cast<float>(rows_.size()) * rowH();
    float maxOff = std::max(0.0f, total - rect_.h);
    scrollOffset_ = std::max(0.0f, std::min(scrollOffset_, maxOff));
}

void ListWidget::syncScrollBar()
{
    clampScroll();
    if (vbar_)
    {
        vbar_->setContentSize(static_cast<float>(rows_.size()) * rowH());
        vbar_->setViewSize(rect_.h);
    }
    markDirty();
}

void ListWidget::placeRow(int index)
{
    const float rh = rowH();
    const float viewW = rect_.w - (ScrollBar::thickness() + 2.0f);
    Widget* row = rows_[static_cast<size_t>(index)];
    row->setRect({ kRowPad, static_cast<float>(index) * rh + kRowPad, viewW - kRowPad * 2,
        rh - kRowPad * 2 });
    row->layout();
}

int ListWidget::rowAtY(float absY) const
{
    Rect abs = absoluteRect();
    float relY = absY - abs.y + scrollOffset_;
    int idx = static_cast<int>(relY / rowH());
    if (idx < 0 || idx >= static_cast<int>(rows_.size())) return -1;
    return idx;
}

void ListWidget::setSelectedIndex(int idx)
{
    if (idx < -1 || idx >= static_cast<int>(rows_.size())) return;
    selectedIdx_ = idx;
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    selectionChanged.emit(selectedIdx_);
    if (app.hasGone(this, seen)) return; // (the handler deleted the list: see WidgetApp::hasGone)
    markDirty();
}

void ListWidget::clearSelection()
{
    setSelectedIndex(-1);
}

void ListWidget::removeRow(int index)
{
    if (index < 0 || index >= static_cast<int>(rows_.size())) return;
    auto* w = rows_[static_cast<size_t>(index)];
    rows_.erase(rows_.begin() + index);
    removeChild(w);
    if (selectedIdx_ == index) selectedIdx_ = -1;
    else if (selectedIdx_ > index)
        --selectedIdx_;
    for (int i = index; i < static_cast<int>(rows_.size()); ++i) placeRow(i);
    syncScrollBar();
}

void ListWidget::clearRows()
{
    ct::Vector<Widget*> gone;
    gone.swap(rows_);
    selectedIdx_ = -1;
    scrollOffset_ = 0.0f;
    syncScrollBar();
    removeChildren(gone);
}

void ListWidget::connectRowPress(Widget* target, Widget* row)
{
    // The row, not its index: a removeRow() above it changes the index.
    target->pressed.connect(
            [this, row](int btn)
            {
                if (btn != 0) return;
                for (int i = 0; i < static_cast<int>(rows_.size()); ++i)
                    if (rows_[static_cast<size_t>(i)] == row)
                    {
                        setSelectedIndex(i);
                        return;
                    }
            });
    for (auto* c: target->children()) connectRowPress(c, row);
}

void ListWidget::layout()
{
    if (!vbar_)
    {
        vbar_ = createChild<ScrollBar>(ScrollBarOrientation::Vertical);
        vbar_->setScrollable(false);
        vbar_->scrolled.connect(
                [this](float v)
                {
                    scrollOffset_ = v;
                    markDirty();
                });
    }

    const float thick = ScrollBar::thickness();
    float barThick = thick + 2.0f;
    barRoom_ = barThick; // (paint uses this one: the theme is asked at layout, not at every paint)
    float viewW = rect_.w - barThick;
    float rh = rowH();
    float total = static_cast<float>(rows_.size()) * rh;

    vbar_->setRect({ viewW + 2.0f, 0, thick, rect_.h });
    vbar_->setContentSize(total);
    vbar_->setViewSize(rect_.h);
    clampScroll();

    for (int i = 0; i < static_cast<int>(rows_.size()); ++i) placeRow(i);
}

void ListWidget::paint(PaintContext& ctx)
{
    if (!visible_) return;

    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    const auto& t = Theme::instance();

    // Background
    ctx.fill.SetColor(t.inputBg.r, t.inputBg.g, t.inputBg.b, t.inputBg.a);
    ctx.fill.RoundedRectangle(abs.x, abs.y, abs.w, abs.h, t.borderRadius, 6, true);
    ctx.line.SetColor(t.borderColor.r, t.borderColor.g, t.borderColor.b, t.borderColor.a);
    ctx.line.RoundedRectangle(abs.x, abs.y, abs.w, abs.h, t.borderRadius, 6, false);

    float rh = rowH();
    float viewW = abs.w;

    // Paint scrollbar first — same scissor as background, merges without clip change. (The room it takes is read after it
    // is painted: that is where the compiler needs no register kept across the call.)
    if (vbar_ && vbar_->needed())
    {
        vbar_->paint(ctx);
        viewW -= barRoom_;
    }

    ctx.pushClip({ abs.x, abs.y, viewW, abs.h });

    int first = static_cast<int>(scrollOffset_ / rh);
    int last = static_cast<int>((scrollOffset_ + abs.h) / rh) + 1;
    last = std::min(last, static_cast<int>(rows_.size()));

    for (int i = first; i < last; ++i)
    {
        float ry = abs.y + static_cast<float>(i) * rh - scrollOffset_;

        if (i == selectedIdx_)
        {
            ctx.fill.SetColor(t.selectionColor.r, t.selectionColor.g, t.selectionColor.b,
                    t.selectionColor.a);
            ctx.fill.Rectangle(abs.x + 1, ry, viewW - 2, rh, true);
        }

        if (i == selectedIdx_)
        {
            // the Labels of the selected row print selectionText (a widget of the row with a colour of its own keeps it)
            ctx.rowText = t.selectionText;
            rows_[static_cast<size_t>(i)]->paint(ctx);
            ctx.rowText = Color(0, 0, 0, 0);
        }
        else
            rows_[static_cast<size_t>(i)]->paint(ctx);
    }

    ctx.popClip();
}

void ListWidget::onMouseScroll(MouseEvent& e)
{
    if (!vbar_ || !vbar_->needed()) return;
    e.consumed = true;
    float step = rowH() * 1.5f;
    scrollOffset_ -= e.scrollY * step;
    clampScroll();
    if (vbar_) vbar_->setValue(scrollOffset_);
    markDirty();
}

void ListWidget::onMousePress(MouseEvent& e)
{
    if (e.button != 0) return;
    // A press that reaches the list was not taken by a widget of the row, so
    // the list takes the focus the row did not.
    if (!focused_ && isEnabledInTree()) WidgetApp::instance().setFocused(this);
    int idx = rowAtY(e.y);
    if (idx >= 0) setSelectedIndex(idx);
}

void ListWidget::scrollToRow(int index)
{
    const float rh = rowH();
    const float top = static_cast<float>(index) * rh;
    if (top < scrollOffset_) scrollOffset_ = top;
    else if (top + rh > scrollOffset_ + rect_.h)
        scrollOffset_ = top + rh - rect_.h;
    clampScroll();
    if (vbar_) vbar_->setValue(scrollOffset_);
    markDirty();
}

void ListWidget::onKeyPress(KeyEvent& e)
{
    if (!focused_ || !isEnabledInTree()) return;
    const int page = static_cast<int>(rect_.h / rowH());
    const int next = listKeyTarget(e.key, selectedIdx_, rowCount(), page);
    if (next == selectedIdx_) return;
    e.consumed = true;
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    setSelectedIndex(next);
    if (app.hasGone(this, seen)) return;
    scrollToRow(next);
}
