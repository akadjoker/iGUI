#include "AssetBrowser.hpp"
#include "TextInputWidgets.hpp"
#include "TextMatch.hpp"
#include "WidgetApp.hpp"
#include "pch.hpp"
#include "SelectionPaint.hpp"

namespace
{
inline float setupFont(PaintContext& ctx, const Color& color, float size)
{
    ctx.font.SetFontSize(size);
    ctx.font.SetBatch(&ctx.text);
    ctx.font.SetColor(color);
    return ctx.font.GetAscender();
}
constexpr float kRowH = 22.f;
constexpr float kGap = 6.f;
constexpr float kBoxThreshold = 3.f;
} // namespace

// The text field that names an item in place. Every key it gets is its own.
class AssetBrowser::RenameInput : public TextInput
{
public:
    explicit RenameInput(AssetBrowser* owner)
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
        owner_->finishRename(true, false); // (last: a handler may take the browser out of the tree)
    }

private:
    AssetBrowser* owner_;
};

AssetBrowser::AssetBrowser()
{
    acceptsFocus_ = true;
}

// ── Items ─────────────────────────────────────────────────────────────────

void AssetBrowser::addItem(const AssetItem& item)
{
    items_.push_back(item);
    items_.back().selected = false;
    if (boxing_) before_.push_back(0);
    shownStale_ = true;
    markDirty();
}

void AssetBrowser::clearItems()
{
    const bool closing = renameIdx_ >= 0;
    renameIdx_ = -1;
    items_.clear();
    selected_ = anchor_ = hover_ = pressed_ = -1;
    itemsChanged();
    scrollY_ = 0.f;
    markDirty();
    if (closing) finishRename(false, true);
}

const AssetItem* AssetBrowser::item(int idx) const
{
    return idx >= 0 && idx < itemCount() ? &items_[idx] : nullptr;
}

void AssetBrowser::setItem(int idx, const AssetItem& item)
{
    if (idx < 0 || idx >= itemCount()) return;
    const bool selected = items_[idx].selected;
    items_[idx] = item;
    items_[idx].selected = selected;
    shownStale_ = true;
    clampScroll();
    markDirty();
}

void AssetBrowser::removeItem(int idx)
{
    if (idx < 0 || idx >= itemCount()) return;
    const bool closing = renameIdx_ == idx;
    auto shift = [idx](int& i)
    {
        if (i == idx) i = -1;
        else if (i > idx)
            --i;
    };
    shift(renameIdx_);
    shift(selected_);
    shift(anchor_);
    items_.erase(items_.begin() + idx);
    hover_ = pressed_ = -1;
    itemsChanged();
    clampScroll();
    markDirty();
    if (closing) finishRename(false, true);
}

void AssetBrowser::itemsChanged()
{
    lastClick_ = -1;
    reducePending_ = false;
    boxing_ = boxStarted_ = false;
    before_.clear();
    shownStale_ = true;
}

void AssetBrowser::setItemTexture(int idx, TextureHandle tex, Rect uv, float width, float height)
{
    if (idx < 0 || idx >= itemCount()) return;
    // (a comparison with a number that is not one is false)
    auto finite = [](float v) { return v > -1.0e9f && v < 1.0e9f; };
    if (!finite(uv.x) || !finite(uv.y) || !finite(uv.w) || !finite(uv.h) || uv.w == 0.f || uv.h == 0.f)
        uv = { 0.f, 0.f, 1.f, 1.f };
    const bool sized = width > 0.f && height > 0.f && finite(width) && finite(height);
    const float aspect = sized ? width / height : fabsf(uv.w) / fabsf(uv.h);
    items_[idx].thumb = tex;
    items_[idx].thumbUv = uv;
    items_[idx].thumbAspect = aspect > 0.001f && aspect < 1000.f ? aspect : 1.f;
    markDirty();
}

// ── The filter ────────────────────────────────────────────────────────────

void AssetBrowser::refreshShown() const
{
    if (!shownStale_) return;
    shownStale_ = false;
    shown_.clear();
    if (filter_.empty()) return;
    for (int i = 0; i < itemCount(); ++i)
        if (containsIgnoringCase(items_[i].name, filter_)) shown_.push_back(i);
}

int AssetBrowser::shownCount() const
{
    refreshShown();
    return filter_.empty() ? itemCount() : static_cast<int>(shown_.size());
}

int AssetBrowser::shownAt(int pos) const
{
    return filter_.empty() ? pos : shown_[pos];
}

int AssetBrowser::positionOf(int idx) const
{
    refreshShown();
    if (idx < 0 || idx >= itemCount()) return -1;
    if (filter_.empty()) return idx;
    int lo = 0, hi = static_cast<int>(shown_.size());
    while (lo < hi)
    {
        const int mid = (lo + hi) / 2;
        if (shown_[mid] < idx) lo = mid + 1;
        else
            hi = mid;
    }
    return lo < static_cast<int>(shown_.size()) && shown_[lo] == idx ? lo : -1;
}

void AssetBrowser::setFilter(const String& text)
{
    if (text == filter_) return;
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    cancelRename();
    if (app.hasGone(this, seen)) return;
    filter_ = text;
    itemsChanged();
    scrollY_ = 0.f;
    scrollToItem(selected_);
    markDirty();
}

float AssetBrowser::contentHeight() const
{
    if (viewMode_ == ViewMode::List) return shownCount() * kRowH;
    return computeGrid(absoluteRect()).totalH;
}

void AssetBrowser::clampScroll()
{
    if (!(rect_.h > 0.f)) return;
    scrollY_ = fmaxf(0.f, fminf(scrollY_, contentHeight() - viewHeight()));
}

void AssetBrowser::scrollToItem(int idx)
{
    const int pos = positionOf(idx);
    if (pos < 0) return;
    float top, height;
    if (viewMode_ == ViewMode::List)
    {
        top = pos * kRowH;
        height = kRowH;
    }
    else
    {
        const GridLayout g = computeGrid(absoluteRect());
        top = (pos / g.cols) * (g.cellH + kGap);
        height = g.cellH + 2.f; // (the grid starts a pixel under the bar)
    }
    if (top < scrollY_) scrollY_ = top;
    else if (top + height > scrollY_ + rect_.h - 27.f)
        scrollY_ = top + height - (rect_.h - 27.f);
    else
        return;
    scrollY_ = fmaxf(0.f, scrollY_);
    markDirty();
}

// ── Selection ─────────────────────────────────────────────────────────────

void AssetBrowser::readSelection(ct::Vector<uint8_t>& out) const
{
    out.clear();
    out.reserve(items_.size());
    for (const auto& it: items_) out.push_back(it.selected ? 1 : 0);
}

bool AssetBrowser::selectionDiffers(const ct::Vector<uint8_t>& before) const
{
    for (size_t i = 0; i < items_.size(); ++i)
        if (items_[i].selected != (i < before.size() && before[i] != 0)) return true;
    return false;
}

void AssetBrowser::selectOnly(int idx)
{
    for (auto& it: items_) it.selected = false;
    if (idx >= 0 && idx < itemCount()) items_[idx].selected = true;
}

// Positions, so a range covers what is on screen
void AssetBrowser::selectRange(int fromPos, int toPos, bool add)
{
    if (!add)
        for (auto& it: items_) it.selected = false;
    for (int p = Math::min2(fromPos, toPos); p <= Math::max2(fromPos, toPos); ++p) items_[shownAt(p)].selected = true;
}

void AssetBrowser::setSelected(int idx)
{
    if (idx < 0 || idx >= itemCount()) idx = -1;
    selectOnly(idx);
    selected_ = anchor_ = idx;
    reducePending_ = false;
    markDirty();
}

void AssetBrowser::setMultiSelect(bool on)
{
    if (on == multiSelect_) return;
    multiSelect_ = on;
    boxing_ = boxStarted_ = reducePending_ = false;
    before_.clear();
    anchor_ = selected_;
    if (!on) selectOnly(selected_);
    markDirty();
}

bool AssetBrowser::isItemSelected(int idx) const
{
    return idx >= 0 && idx < itemCount() && items_[idx].selected;
}

void AssetBrowser::selectedItems(ct::Vector<int>& out) const
{
    out.clear();
    for (int i = 0; i < itemCount(); ++i)
        if (items_[i].selected) out.push_back(i);
}

void AssetBrowser::setSelectedItems(const ct::Vector<int>& ids)
{
    for (auto& it: items_) it.selected = false;
    int first = -1;
    for (int id: ids)
    {
        if (id < 0 || id >= itemCount()) continue;
        items_[id].selected = true;
        if (first < 0 || id < first) first = id;
        if (!multiSelect_) break;
    }
    if (!isItemSelected(selected_)) selected_ = first;
    anchor_ = selected_;
    reducePending_ = false;
    markDirty();
}

void AssetBrowser::selectAll()
{
    if (!multiSelect_) return;
    for (int p = 0, n = shownCount(); p < n; ++p) items_[shownAt(p)].selected = true;
    markDirty();
}

bool AssetBrowser::emitChanges(const ct::Vector<uint8_t>& before, int wasCurrent)
{
    markDirty();
    WidgetApp& app = WidgetApp::instance();
    if (selectionDiffers(before) && app.emitGone(this, selectionSetChanged)) return true;
    if (selected_ == wasCurrent || selected_ < 0 || selected_ >= itemCount()) return false;
    const AssetItem item = items_[selected_]; // (a copy, as for a click)
    return app.emitGone(this, onSelect, item);
}

// ── Naming an item in place ───────────────────────────────────────────────

void AssetBrowser::beginRename(int idx)
{
    if (idx < 0 || idx >= itemCount() || !isEnabledInTree()) return;
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    if (renameIdx_ >= 0)
    {
        finishRename(true, false);
        if (app.hasGone(this, seen) || idx >= itemCount()) return;
    }
    if (positionOf(idx) < 0) return; // (the filter hides it)
    if (!renameInput_)
    {
        renameInput_ = createChild<RenameInput>(this);
        renameInput_->setVisible(false);
    }
    scrollToItem(idx);
    renameIdx_ = idx;
    renameInput_->setText(items_[idx].name);
    renameInput_->setVisible(true);
    placeRename();
    app.setFocused(renameInput_);
    if (app.hasGone(this, seen) || renameIdx_ < 0) return;
    renameInput_->selectAll();
    markDirty();
}

void AssetBrowser::cancelRename()
{
    finishRename(false, true);
}

// Also closes a field whose item is gone (renameIdx_ already -1)
void AssetBrowser::finishRename(bool keep, bool refocus)
{
    if (!renameInput_ || !renameInput_->isVisible()) return;
    const int idx = renameIdx_;
    renameIdx_ = -1;
    const String text = renameInput_->text();
    renameInput_->setVisible(false); // (first: the focus moving away comes back here)
    markDirty();
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    if (refocus && app.focused() == renameInput_) app.setFocused(this);
    if (app.hasGone(this, seen)) return;
    if (!keep || idx < 0 || idx >= itemCount() || text.empty() || text == items_[idx].name) return;
    items_[idx].name = text;
    shownStale_ = true;
    itemRenamed.emit(idx, text); // (last)
}

void AssetBrowser::placeRename()
{
    const int pos = positionOf(renameIdx_);
    if (pos < 0 || !renameInput_) return;
    Rect to;
    if (viewMode_ == ViewMode::List) to = { 22.f, 28.f + pos * kRowH - scrollY_, fmaxf(20.f, rect_.w - 30.f), 20.f };
    else
    {
        const Rect local = { 0.f, 0.f, rect_.w, rect_.h };
        const Rect cell = cellRect(computeGrid(local), pos);
        to = { cell.x, cell.y + thumbSize_, cell.w, 20.f };
    }
    const Rect now = renameInput_->rect();
    if (to.x != now.x || to.y != now.y || to.w != now.w || to.h != now.h) renameInput_->setRect(to);
}

// ── Type helpers ──────────────────────────────────────────────────────────

IconId AssetBrowser::typeToIcon(AssetType t) const
{
    switch (t)
    {
        case AssetType::Folder:
            return IconId::Folder;
        case AssetType::Image:
            return IconId::FileImage;
        case AssetType::Audio:
            return IconId::File;
        case AssetType::Mesh:
            return IconId::File;
        case AssetType::Script:
            return IconId::FileCode;
        case AssetType::Material:
            return IconId::Star;
        case AssetType::Scene:
            return IconId::Home;
        default:
            return IconId::File;
    }
}

Color AssetBrowser::typeToColor(AssetType t) const
{
    switch (t)
    {
        case AssetType::Folder:
            return Color(200, 160, 60, 255);
        case AssetType::Image:
            return Color(60, 160, 210, 255);
        case AssetType::Audio:
            return Color(100, 200, 140, 255);
        case AssetType::Mesh:
            return Color(180, 120, 220, 255);
        case AssetType::Script:
            return Color(220, 180, 60, 255);
        case AssetType::Material:
            return Color(60, 200, 200, 255);
        case AssetType::Scene:
            return Color(240, 100, 80, 255);
        default:
            return Color(90, 95, 105, 255);
    }
}

// ── Layout ────────────────────────────────────────────────────────────────

AssetBrowser::GridLayout AssetBrowser::computeGrid(const Rect& b) const
{
    GridLayout g;
    const float pad = 8.f;
    const float labelH = 16.f;
    const float gap = 6.f;
    g.cellW = thumbSize_ + 8.f;
    g.cellH = thumbSize_ + labelH + 6.f;
    g.cols = Math::max2(1, Math::toInt((b.w - pad * 2 + gap) / (g.cellW + gap), 1, 1, 1000000)); // (a width that is not a number is one column)
    g.startX = b.x + pad;
    g.startY = b.y + 28.f;
    int rows = (shownCount() + g.cols - 1) / g.cols;
    g.totalH = rows * (g.cellH + gap) + pad;
    return g;
}

// The items of the rows that can be seen in `view`, a row more at each side, when the first row starts at `top`.
void AssetBrowser::itemsInSight(float top, float pitch, int cols, const Rect& view, int& first, int& end) const
{
    const int count = shownCount();
    const int rows = (count + cols - 1) / cols;
    const int from = Math::toInt((view.y - top) / pitch, 0, 0, rows);
    const int to = Math::toInt((view.y + view.h - top) / pitch, rows, 0, rows);
    first = Math::min2(count, Math::max2(0, from - 2) * cols);
    end = to + 2 >= rows ? count : Math::min2(count, (to + 2) * cols);
}

Rect AssetBrowser::cellRect(const GridLayout& g, int pos) const
{
    return { g.startX + (pos % g.cols) * (g.cellW + kGap), g.startY + (pos / g.cols) * (g.cellH + kGap) - scrollY_, g.cellW, g.cellH };
}

int AssetBrowser::hitItem(float mx, float my) const
{
    const Rect b = absoluteRect();
    if (my < b.y + 27.f || my > b.y + b.h) return -1;
    const int count = shownCount();

    if (viewMode_ == ViewMode::List)
    {
        const float down = my - (b.y + 28.f) + scrollY_;
        if (!(down >= 0.f) || !(down < count * kRowH) || mx < b.x || mx >= b.x + b.w) return -1;
        const int pos = static_cast<int>(down / kRowH);
        return pos < count ? shownAt(pos) : -1;
    }

    const auto g = computeGrid(b);
    const float right = mx - g.startX;
    const float down = my - g.startY + scrollY_;
    if (!(right >= 0.f) || !(down >= 0.f) || !(right < g.cols * (g.cellW + kGap)) || !(down < g.totalH)) return -1;
    const int col = static_cast<int>(right / (g.cellW + kGap));
    const int row = static_cast<int>(down / (g.cellH + kGap));
    if (right - col * (g.cellW + kGap) >= g.cellW || down - row * (g.cellH + kGap) >= g.cellH) return -1;
    const int pos = row * g.cols + col;
    return pos < count ? shownAt(pos) : -1;
}

// ── Box ───────────────────────────────────────────────────────────────────

void AssetBrowser::updateBox()
{
    const Rect b = absoluteRect();
    const float px = boxX_ - b.x, py = boxY_ - b.y + scrollY_;
    const float x0 = fminf(boxAnchorX_, px), x1 = fmaxf(boxAnchorX_, px);
    const float y0 = fminf(boxAnchorY_, py), y1 = fmaxf(boxAnchorY_, py);
    const bool list = viewMode_ == ViewMode::List;
    const Rect local = { 0.f, 0.f, rect_.w, rect_.h };
    const GridLayout g = computeGrid(local);
    bool changed = false;
    for (int p = 0, n = shownCount(); p < n; ++p)
    {
        const float cx = list ? 0.f : g.startX + (p % g.cols) * (g.cellW + kGap);
        const float cy = list ? 28.f + p * kRowH : g.startY + (p / g.cols) * (g.cellH + kGap);
        const float cw = list ? rect_.w : g.cellW;
        const float ch = list ? kRowH : g.cellH;
        const int i = shownAt(p);
        const bool inside = x1 >= cx && x0 < cx + cw && y1 >= cy && y0 < cy + ch;
        const bool on = inside || (boxAdd_ && i < static_cast<int>(before_.size()) && before_[i] != 0);
        if (items_[i].selected == on) continue;
        items_[i].selected = on;
        changed = true;
    }
    if (changed) markDirty();
}

void AssetBrowser::cancelBox()
{
    for (size_t i = 0; i < items_.size(); ++i) items_[i].selected = i < before_.size() && before_[i] != 0;
    boxing_ = boxStarted_ = false;
    before_.clear();
    markDirty();
}

void AssetBrowser::paintBox(PaintContext& ctx, const Rect& b)
{
    const float ax = b.x + boxAnchorX_, ay = b.y + boxAnchorY_ - scrollY_;
    const float x0 = fminf(ax, boxX_), x1 = fmaxf(ax, boxX_);
    const float y0 = fminf(ay, boxY_), y1 = fmaxf(ay, boxY_);
    paintSelectionRect(ctx, x0, y0, x1, y1);
}

// ── Paint ─────────────────────────────────────────────────────────────────

void AssetBrowser::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const Rect b = absoluteRect();
    if (ctx.isClipped(b)) return;

    timeAcc_ += WidgetApp::instance().deltaTime();

    // the box goes on scrolling while the pointer rests past an edge
    if (boxing_ && boxStarted_)
    {
        const float top = b.y + 27.f, bottom = b.y + b.h;
        const float over = boxY_ < top ? boxY_ - top : boxY_ > bottom ? boxY_ - bottom : 0.f;
        if (over != 0.f)
        {
            const float speed = over * 10.f + (over > 0.f ? 120.f : -120.f);
            const float dt = Math::sane(WidgetApp::instance().deltaTime(), 0.f, 0.f, 0.05f);
            const float was = scrollY_;
            scrollY_ = Math::sane(scrollY_ + speed * dt, scrollY_, 0.f, fmaxf(0.f, contentHeight() - viewHeight()));
            if (scrollY_ != was)
            {
                updateBox();
                markDirty();
            }
        }
    }
    if (renameIdx_ >= 0) placeRename();

    ctx.pushClip(b);

    const auto& th = Theme::instance();
    const EditorColors& ec = th.editor;

    // Background
    ctx.fill.SetColor(ec.assetBg);
    ctx.fillRect(b.x, b.y, b.w, b.h);

    // ── Top bar: path + view toggle ──────────────────────────────────────
    ctx.fill.SetColor(ec.assetBar);
    ctx.fillRect(b.x, b.y, b.w, 26.f);
    ctx.line.SetColor(ec.assetLine);
    ctx.drawLine(b.x, b.y + 26.f, b.x + b.w, b.y + 26.f);

    // View mode toggle buttons (top-right)
    float bx = b.x + b.w - 52.f;

    // the path ends in "..." before the buttons
    float asc = setupFont(ctx, ec.assetPath, th.fontSize * 0.85f);
    ctx.printElided({ b.x + 8.f, b.y, bx - 6.f - (b.x + 8.f), 26.f }, path_, b.y + 7.f + asc, asc, pathMemo_);

    float by = b.y + 3.f;
    bool isGrid = (viewMode_ == ViewMode::Grid);

    ctx.fill.SetColor(isGrid ? Color(60, 120, 200, 255) : ec.assetButtonOff);
    ctx.fillRect(bx, by, 22.f, 20.f);
    ctx.drawIcon(IconId::ViewGrid, bx + 3.f, by + 3.f, 14.f);

    ctx.fill.SetColor(!isGrid ? Color(60, 120, 200, 255) : ec.assetButtonOff);
    ctx.fillRect(bx + 26.f, by, 22.f, 20.f);
    ctx.drawIcon(IconId::ViewList, bx + 29.f, by + 3.f, 14.f);

    // ── Clip content area ────────────────────────────────────────────────
    Rect ca = { b.x, b.y + 27.f, b.w, b.h - 27.f };
    ctx.pushClip(ca);

    if (viewMode_ == ViewMode::Grid)
    {
        auto g = computeGrid(b);
        const float gap = 6.f;

        int first, end;
        itemsInSight(g.startY - scrollY_, g.cellH + gap, g.cols, ca, first, end);
        for (int p = first; p < end; ++p)
        {
            const int i = shownAt(p);
            const auto& it = items_[i];
            int col = p % g.cols;
            int row = p / g.cols;
            float cx = g.startX + col * (g.cellW + gap);
            float cy = g.startY + row * (g.cellH + gap) - scrollY_;

            if (cy + g.cellH < ca.y || cy > ca.y + ca.h) continue;

            bool sel = multiSelect_ ? it.selected : selected_ == i;

            Color tc = (it.thumbColor.r != 60) ? it.thumbColor : typeToColor(it.type);
            const Color face =
                    sel ? tc.Shifted(20) : Color(tc.r * 40 / 100, tc.g * 40 / 100, tc.b * 40 / 100);
            ctx.fill.SetColor(face.r, face.g, face.b, 255);
            ctx.fillRect(cx, cy, g.cellW, thumbSize_);

            if (it.thumb)
            {
                // fitted in the square of the thumbnail, its shape kept
                const float w = it.thumbAspect >= g.cellW / thumbSize_ ? g.cellW : thumbSize_ * it.thumbAspect;
                const float h = w / it.thumbAspect;
                ctx.drawImage(it.thumb, { cx + (g.cellW - w) * 0.5f, cy + (thumbSize_ - h) * 0.5f, w, h }, it.thumbUv);
            }
            else
            {
                ctx.fill.SetColor(tc.r, tc.g, tc.b, sel ? 255 : 180);
                float ts = thumbSize_ * 0.5f;
                ctx.fillRect(cx + (g.cellW - ts) * 0.5f, cy + (thumbSize_ - ts) * 0.5f, ts, ts);

                const float is = Math::min2(32.f, thumbSize_ * 0.5f);
                ctx.drawIcon(typeToIcon(it.type), cx + (g.cellW - is) * 0.5f, cy + (thumbSize_ - is) * 0.5f, is,
                        Color(255, 255, 255, 200));
            }

            if (sel)
            {
                ctx.line.SetColor(100, 160, 240, 255);
                ctx.drawLine(cx, cy, cx + g.cellW, cy);
                ctx.drawLine(cx, cy + thumbSize_, cx + g.cellW, cy + thumbSize_);
                ctx.drawLine(cx, cy, cx, cy + thumbSize_);
                ctx.drawLine(cx + g.cellW, cy, cx + g.cellW, cy + thumbSize_);
            }

            // Label
            float ly = cy + thumbSize_ + 2.f;
            ctx.pushClip({ cx, ly, g.cellW, 16.f });
            asc = setupFont(ctx, sel ? ec.assetNameSelected : ec.assetName, th.fontSize * 0.8f);
            ctx.font.Print(it.name.c_str(), cx + 2.f, ly + asc);
            ctx.popClip();
        }
    }
    else
    {
        // ── List view ────────────────────────────────────────────────────
        const float rowH = 22.f;
        int first, end;
        itemsInSight(ca.y - scrollY_, rowH, 1, ca, first, end);
        for (int p = first; p < end; ++p)
        {
            const int i = shownAt(p);
            const auto& it = items_[i];
            float ry = ca.y + p * rowH - scrollY_;
            if (ry + rowH < ca.y || ry > ca.y + ca.h) continue;

            bool sel = multiSelect_ ? it.selected : selected_ == i;
            bool even = (p % 2 == 0);

            ctx.fill.SetColor(sel ? ec.assetRowSelected : (even ? ec.assetRowEven : ec.assetRowOdd));
            ctx.fillRect(b.x, ry, b.w, rowH);

            Color ic = typeToColor(it.type);
            // an icon with no drawing of its own and no atlas to take it from is a swatch of the type's colour
            if (it.thumb)
            {
                const float w = it.thumbAspect >= 1.f ? 16.f : 16.f * it.thumbAspect;
                const float h = w / it.thumbAspect;
                ctx.drawImage(it.thumb, { b.x + 6.f + (16.f - w) * 0.5f, ry + 3.f + (16.f - h) * 0.5f, w, h }, it.thumbUv);
            }
            else if (ctx.icons || DrawList::hasVectorIcon(typeToIcon(it.type)))
            {
                ctx.drawIcon(typeToIcon(it.type), b.x + 6.f, ry + 3.f, 16.f,
                        Color(ic.r, ic.g, ic.b, 220));
            }
            else
            {
                ctx.fill.SetColor(ic.r, ic.g, ic.b, 200);
                ctx.fillRect(b.x + 6.f, ry + 5.f, 12.f, 12.f);
            }

            asc = setupFont(ctx, sel ? ec.assetRowNameSelected : ec.assetRowName, th.fontSize * 0.85f);
            ctx.font.Print(it.name.c_str(), b.x + 26.f, ry + 5.f + asc);

            if (sel)
            {
                ctx.line.SetColor(80, 140, 220, 180);
                ctx.drawLine(b.x, ry, b.x + b.w - 1, ry);
                ctx.drawLine(b.x, ry + rowH - 1, b.x + b.w - 1, ry + rowH - 1);
            }
        }
    }

    if (boxing_ && boxStarted_) paintBox(ctx, b);
    ctx.popClip(); // content area

    if (renameIdx_ >= 0)
    {
        ctx.pushClip(ca); // (a name field scrolled out of the view stays inside)
        Widget::paint(ctx);
        ctx.popClip();
    }

    // ── Scrollbar ────────────────────────────────────────────────────────
    // An indicator, not a ScrollBar: a thumb of 4 pixels drawn over the right edge of the items (no track, no room kept for it,
    // nothing to press: the wheel scrolls), thinner than ScrollBar::thickness() on purpose; it does not follow Theme::scrollbarWidth.
    float totalH = 0.f;
    if (viewMode_ == ViewMode::Grid)
    {
        auto g = computeGrid(b);
        totalH = g.totalH;
    }
    else
    {
        totalH = shownCount() * 22.f;
    }
    float viewH = ca.h;
    if (totalH > viewH)
    {
        float ratio = viewH / totalH;
        float sbH = std::max(20.f, viewH * ratio);
        float sbY = ca.y + (scrollY_ / (totalH - viewH)) * (viewH - sbH);
        ctx.fill.SetColor(ec.assetScrollThumb);
        ctx.fillRect(b.x + b.w - 6.f, sbY, 4.f, sbH);
    }

    ctx.popClip();
}

// ── Mouse ─────────────────────────────────────────────────────────────────

// Double-click detection using accumulated time
bool AssetBrowser::noteClick(int idx)
{
    const float now = timeAcc_;
    const bool open = lastClick_ == idx && (now - lastClickT_) < 0.5f;
    if (open) lastClick_ = -1;
    else
    {
        lastClick_ = idx;
        lastClickT_ = now;
    }
    return open;
}

void AssetBrowser::onMousePress(MouseEvent& e)
{
    // Another button does not break into a box
    if (boxing_ && e.button != 0)
    {
        e.consumed = true;
        return;
    }
    const Rect b = absoluteRect();

    if (e.button == 1)
    {
        if (onContextMenu.empty() || e.y < b.y + 27.f) return;
        const int idx = hitItem(e.x, e.y);
        e.consumed = true;
        ct::Vector<uint8_t> before;
        readSelection(before);
        const int wasCurrent = selected_;
        if (!multiSelect_ || !isItemSelected(idx))
        {
            selectOnly(idx);
            anchor_ = idx;
        }
        selected_ = idx;
        lastClick_ = -1;
        reducePending_ = false;
        WidgetApp& app = WidgetApp::instance();
        const uint32_t seen = app.deletions();
        if (multiSelect_) emitChanges(before, wasCurrent);
        else
        {
            markDirty();
            if (selected_ != wasCurrent && selected_ >= 0)
            {
                const AssetItem item = items_[selected_];
                onSelect.emit(item);
            }
        }
        if (app.hasGone(this, seen)) return;
        onContextMenu.emit(idx < itemCount() ? idx : -1, e.x, e.y);
        return;
    }
    if (e.button != 0) return;

    // View toggle buttons
    float bx = b.x + b.w - 52.f;
    float by = b.y + 3.f;
    if (e.y >= by && e.y < by + 20.f)
    {
        if (e.x >= bx && e.x < bx + 22.f)
        {
            setViewMode(ViewMode::Grid);
            e.consumed = true;
            return;
        }
        if (e.x >= bx + 26.f && e.x < bx + 48.f)
        {
            setViewMode(ViewMode::List);
            e.consumed = true;
            return;
        }
    }

    const int idx = hitItem(e.x, e.y);
    pressed_ = idx;
    pressX_ = e.x;
    pressY_ = e.y;
    reducePending_ = false;
    if (multiSelect_)
    {
        if (e.y >= b.y + 27.f) pressMulti(e, idx);
        return;
    }
    if (idx < 0) return;

    selectOnly(idx);
    selected_ = anchor_ = idx;
    const bool open = noteClick(idx);
    markDirty();
    e.consumed = true;
    // (the item is copied: the signal's argument is the browser's own, and a handler may take the browser out of the tree)
    const AssetItem item = items_[idx];
    if (WidgetApp::instance().emitGone(this, onSelect, item)) return;
    if (open) onOpen.emit(item);
}

void AssetBrowser::pressMulti(MouseEvent& e, int idx)
{
    e.consumed = true;
    if (idx < 0)
    {
        const Rect b = absoluteRect();
        boxing_ = true;
        boxStarted_ = false;
        boxAdd_ = e.ctrl || e.shift;
        boxAnchorX_ = e.x - b.x;
        boxAnchorY_ = e.y - b.y + scrollY_;
        boxX_ = e.x;
        boxY_ = e.y;
        readSelection(before_);
        lastClick_ = -1;
        return;
    }

    ct::Vector<uint8_t> before;
    readSelection(before);
    bool open = false;
    if (e.shift)
    {
        if (positionOf(anchor_) < 0) anchor_ = positionOf(selected_) >= 0 ? selected_ : idx;
        selectRange(positionOf(anchor_), positionOf(idx), e.ctrl);
        lastClick_ = -1;
    }
    else if (e.ctrl)
    {
        items_[idx].selected = !items_[idx].selected;
        anchor_ = idx;
        lastClick_ = -1;
    }
    else
    {
        if (!items_[idx].selected) selectOnly(idx);
        else
            reducePending_ = true;
        anchor_ = idx;
        open = noteClick(idx);
    }
    selected_ = idx;
    if (!items_[idx].selected) pressed_ = -1; // (taken out of the set: it is not dragged)
    markDirty();
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    if (selectionDiffers(before) && app.emitGone(this, selectionSetChanged)) return;
    if (idx >= itemCount()) return;
    // a click says what it hit, the current one or not, as it does without multi selection
    const AssetItem item = items_[idx];
    if (app.hasGone(this, seen) || app.emitGone(this, onSelect, item)) return;
    if (open) onOpen.emit(item);
}

void AssetBrowser::releaseMulti()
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
            if (boxAdd_) return; // a click on the empty space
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

void AssetBrowser::onMouseRelease(MouseEvent& e)
{
    Widget::onMouseRelease(e);
    if (multiSelect_ && e.button == 0) releaseMulti(); // (last: a handler may take the browser out of the tree)
}

void AssetBrowser::onMouseMove(MouseEvent& e)
{
    hover_ = hitItem(e.x, e.y);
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

bool AssetBrowser::isDragSource() const
{
    // (dragging inside the name field selects text)
    const WidgetApp& app = WidgetApp::instance();
    if (renameIdx_ >= 0 && renameInput_->absoluteRect().contains(app.mouseX(), app.mouseY())) return false;
    return dragPayload_ && hover_ >= 0 && hover_ < itemCount();
}

DragPayload AssetBrowser::onDragBegin()
{
    reducePending_ = false;
    lastClick_ = -1;
    if (!dragPayload_ || pressed_ < 0 || pressed_ >= itemCount()) return {};
    return dragPayload_(pressed_);
}

void AssetBrowser::onMouseScroll(MouseEvent& e)
{
    const float maxScroll = fmaxf(0.f, contentHeight() - viewHeight());
    scrollY_ = fmaxf(0.f, fminf(scrollY_ - e.scrollY * 24.f, maxScroll));
    if (scrollY_ != scrollY_) scrollY_ = 0.f;
    if (renameIdx_ >= 0) placeRename();
    if (boxing_ && boxStarted_) updateBox();
    markDirty();
    e.consumed = true;
}

// ── Keys ──────────────────────────────────────────────────────────────────

void AssetBrowser::onKeyPress(KeyEvent& e)
{
    if (!focused_ || !isEnabledInTree()) return;
    const int count = shownCount();
    const int cur = positionOf(selected_);

    if (multiSelect_)
    {
        if (boxing_)
        {
            e.consumed = true;
            if (e.key == ig::retained::Key::Escape) cancelBox();
            return;
        }
        const bool escape = e.key == ig::retained::Key::Escape;
        if (escape || (e.ctrl && e.key == ig::retained::Key::A))
        {
            ct::Vector<uint8_t> before;
            readSelection(before);
            const int wasCurrent = selected_;
            if (escape)
            {
                bool any = false;
                for (const auto& it: items_) any = any || it.selected;
                if (!any) return;
                selectOnly(-1);
                selected_ = anchor_ = -1;
            }
            else
            {
                if (count == 0) return;
                selectAll();
                if (cur < 0) selected_ = shownAt(0);
            }
            e.consumed = true;
            emitChanges(before, wasCurrent);
            return;
        }
    }
    if (e.key == ig::retained::Key::Return || e.key == ig::retained::Key::KPEnter)
    {
        // (with nothing listening the key goes on, to a dialog's default button)
        if (cur < 0 || onOpen.empty()) return;
        e.consumed = true;
        const AssetItem item = items_[selected_];
        onOpen.emit(item);
        return;
    }
    if (e.key == ig::retained::Key::Backspace)
    {
        if (parentRequested.empty()) return;
        e.consumed = true;
        parentRequested.emit();
        return;
    }
    if (e.key == ig::retained::Key::F2 && renameEnabled_ && cur >= 0)
    {
        e.consumed = true;
        beginRename(selected_);
        return;
    }
    if (count == 0) return;

    const bool list = viewMode_ == ViewMode::List;
    const int cols = list ? 1 : computeGrid(absoluteRect()).cols;
    const float pitch = list ? kRowH : thumbSize_ + 28.f;
    const int lastRow = (count - 1) / cols;
    const int pageRows = Math::max2(1, Math::toInt(viewHeight() / pitch, 1, 1, 1000000));
    int next = -1;
    switch (e.key)
    {
        case ig::retained::Key::Home:
            next = 0;
            break;
        case ig::retained::Key::End:
            next = count - 1;
            break;
        case ig::retained::Key::PageUp:
            if (cur >= cols) next = Math::max2(0, cur / cols - pageRows) * cols + cur % cols;
            break;
        case ig::retained::Key::PageDown:
            if (cur < 0) next = 0;
            else if (cur / cols < lastRow)
                next = Math::min2(Math::min2(lastRow, cur / cols + pageRows) * cols + cur % cols, count - 1);
            break;
        case ig::retained::Key::Left:
            if (!list && cur > 0) next = cur - 1;
            break;
        case ig::retained::Key::Right:
            if (!list && cur < count - 1) next = cur + 1;
            break;
        case ig::retained::Key::Up:
            if (cur >= cols) next = cur - cols;
            break;
        case ig::retained::Key::Down:
            if (cur < 0) next = 0;
            else if (cur / cols < lastRow)
                next = Math::min2(cur + cols, count - 1);
            break;
        default:
            break;
    }
    if (next < 0) return;

    ct::Vector<uint8_t> before;
    readSelection(before);
    const int wasCurrent = selected_;
    const int idx = shownAt(next);
    if (multiSelect_ && e.shift)
    {
        if (positionOf(anchor_) < 0) anchor_ = cur >= 0 ? selected_ : idx;
        selectRange(positionOf(anchor_), next, false);
    }
    else
    {
        selectOnly(idx);
        anchor_ = idx;
    }
    selected_ = idx;
    if (idx == wasCurrent && !selectionDiffers(before)) return;
    e.consumed = true;
    lastClick_ = -1;
    scrollToItem(idx);
    if (multiSelect_)
    {
        emitChanges(before, wasCurrent);
        return;
    }
    markDirty();
    const AssetItem item = items_[idx];
    onSelect.emit(item);
}
