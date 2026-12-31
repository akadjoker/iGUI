#include "LayoutWidgets.hpp"
#include "pch.hpp"
#include "FitClip.hpp"

// ═════════════════════════════════════════════════════════════════════════════
//  GridLayout
// ═════════════════════════════════════════════════════════════════════════════

GridLayout::GridLayout(int cols)
        : cols_(cols > 0 ? cols : 1)
{
}

int GridLayout::rows() const
{
    int visible = 0;
    for (auto* c: children_)
        if (c->isVisible()) ++visible;
    return (visible + cols_ - 1) / cols_;
}

Widget::Vec2f GridLayout::sizeHint() const
{
    int r = rows();
    if (r == 0) return { 0, 0 };

    // Find max child sizeHint for uniform cell sizing
    float maxW = 0, maxH = 0;
    for (auto* c: children_)
    {
        if (!c->isVisible()) continue;
        auto h = c->sizeHint();
        if (h.x > maxW) maxW = h.x;
        if (h.y > maxH) maxH = h.y;
    }

    float w = padding_.left + padding_.right + cols_ * maxW + (cols_ - 1) * spacingH_;
    float h = padding_.top + padding_.bottom + r * maxH + (r - 1) * spacingV_;
    return { w, h };
}

void GridLayout::layout()
{
    // Collect visible children
    ct::Vector<Widget*> vis;
    for (auto* c: children_)
        if (c->isVisible()) vis.push_back(c);

    if (vis.empty()) return;

    int r = static_cast<int>((vis.size() + cols_ - 1) / cols_);

    // Available space
    float availW = rect_.w - padding_.left - padding_.right;
    float availH = rect_.h - padding_.top - padding_.bottom;

    float cellW = (availW - (cols_ - 1) * spacingH_) / cols_;
    float cellH = (availH - (r - 1) * spacingV_) / r;

    if (cellW < 0) cellW = 0;
    if (cellH < 0) cellH = 0;

    for (size_t i = 0; i < vis.size(); ++i)
    {
        int col = static_cast<int>(i) % cols_;
        int row = static_cast<int>(i) / cols_;

        float x = padding_.left + col * (cellW + spacingH_);
        float y = padding_.top + row * (cellH + spacingV_);

        vis[i]->setRect({ x, y, cellW, cellH });
        vis[i]->layout();
    }
}

void GridLayout::paint(PaintContext& ctx)
{
    if (!visible_) return;

    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    for (auto* c: children_) c->paint(ctx);
}

// ═════════════════════════════════════════════════════════════════════════════
//  BorderLayout
// ═════════════════════════════════════════════════════════════════════════════

void BorderLayout::setWidget(BorderRegion region, Widget* w)
{
    int idx = static_cast<int>(region);
    if (regions_[idx] == w) return;
    for (Widget*& slot: regions_)
        if (slot == w) slot = nullptr;
    if (regions_[idx]) removeChild(regions_[idx]);
    regions_[idx] = w;
    if (w) addChild(w);
    markDirty();
}

Widget* BorderLayout::get(BorderRegion region) const
{
    return regions_[static_cast<int>(region)];
}

void BorderLayout::setRegionSize(BorderRegion region, float size)
{
    float& now = regionSizes_[static_cast<int>(region)];
    if (now == size) return;
    now = size;
    markDirty();
    invalidateLayout();
}

float BorderLayout::regionSize(BorderRegion region) const
{
    return regionSizes_[static_cast<int>(region)];
}

float BorderLayout::resolveSize(BorderRegion region, float totalDim, float hint) const
{
    float s = regionSizes_[static_cast<int>(region)];
    if (s > 0) return s;               // fixed pixels
    if (s < 0) return totalDim * (-s); // percentage (e.g. -0.2 = 20%)
    return hint;                       // 0 = use sizeHint
}

Widget::Vec2f BorderLayout::sizeHint() const
{
    // If explicit size was set, honour it
    if (rect_.w > 0 && rect_.h > 0) return { rect_.w, rect_.h };

    // Use regionSizes_ (px) when available, otherwise child sizeHint
    auto hintPx = [&](BorderRegion r, float childHint) -> float
    {
        float s = regionSizes_[static_cast<int>(r)];
        if (s > 0) return s; // fixed px
        return childHint;    // % or auto → child hint
    };

    auto* top = regions_[static_cast<int>(BorderRegion::Top)];
    auto* bottom = regions_[static_cast<int>(BorderRegion::Bottom)];
    auto* left = regions_[static_cast<int>(BorderRegion::Left)];
    auto* right = regions_[static_cast<int>(BorderRegion::Right)];
    auto* center = regions_[static_cast<int>(BorderRegion::Center)];

    float topH = 0, bottomH = 0, leftW = 0, rightW = 0;
    float centerW = 0, centerH = 0;

    if (top && top->isVisible()) topH = hintPx(BorderRegion::Top, top->sizeHint().y);
    if (bottom && bottom->isVisible()) bottomH = hintPx(BorderRegion::Bottom, bottom->sizeHint().y);
    if (left && left->isVisible()) leftW = hintPx(BorderRegion::Left, left->sizeHint().x);
    if (right && right->isVisible()) rightW = hintPx(BorderRegion::Right, right->sizeHint().x);
    if (center && center->isVisible())
    {
        centerW = center->sizeHint().x;
        centerH = center->sizeHint().y;
    }

    int gapsH = (leftW > 0 ? 1 : 0) + (rightW > 0 ? 1 : 0);
    int gapsV = (topH > 0 ? 1 : 0) + (bottomH > 0 ? 1 : 0);

    float midH = std::max({ centerH, 0.f }); // middle row height
    int midGap = (midH > 0 || leftW > 0 || rightW > 0) ? 1 : 0;

    float w = padding_.left + padding_.right + leftW + centerW + rightW + gapsH * spacing_;
    float h = padding_.top + padding_.bottom + topH + bottomH + midH + gapsV * spacing_ +
              midGap * spacing_;

    // Respect explicit dimensions as minimum
    if (rect_.w > 0) w = std::max(w, rect_.w);
    if (rect_.h > 0) h = std::max(h, rect_.h);

    return { w, h };
}

void BorderLayout::layout()
{
    auto* top = regions_[static_cast<int>(BorderRegion::Top)];
    auto* bottom = regions_[static_cast<int>(BorderRegion::Bottom)];
    auto* left = regions_[static_cast<int>(BorderRegion::Left)];
    auto* right = regions_[static_cast<int>(BorderRegion::Right)];
    auto* center = regions_[static_cast<int>(BorderRegion::Center)];

    float availW = rect_.w - padding_.left - padding_.right;
    float availH = rect_.h - padding_.top - padding_.bottom;
    float x0 = padding_.left;
    float y0 = padding_.top;

    // ── Top: full width ──────────────────────────────────────────────────
    float topH = 0;
    if (top && top->isVisible())
    {
        float hint = top->sizeHint().y;
        topH = resolveSize(BorderRegion::Top, availH, hint);
        top->setRect({ x0, y0, availW, topH });
        top->layout();
        y0 += topH + spacing_;
        availH -= topH + spacing_;
    }

    // ── Bottom: full width ───────────────────────────────────────────────
    float bottomH = 0;
    if (bottom && bottom->isVisible())
    {
        float hint = bottom->sizeHint().y;
        bottomH = resolveSize(BorderRegion::Bottom, rect_.h - padding_.top - padding_.bottom, hint);
        availH -= bottomH + spacing_;
        float by = y0 + availH + spacing_;
        bottom->setRect({ x0, by, availW, bottomH });
        bottom->layout();
    }

    // ── Left: remaining height ───────────────────────────────────────────
    float leftW = 0;
    float midX = x0;
    float midW = availW;
    if (left && left->isVisible())
    {
        float hint = left->sizeHint().x;
        leftW = resolveSize(BorderRegion::Left, rect_.w - padding_.left - padding_.right, hint);
        left->setRect({ midX, y0, leftW, availH });
        left->layout();
        midX += leftW + spacing_;
        midW -= leftW + spacing_;
    }

    // ── Right: remaining height ──────────────────────────────────────────
    float rightW = 0;
    if (right && right->isVisible())
    {
        float hint = right->sizeHint().x;
        rightW = resolveSize(BorderRegion::Right, rect_.w - padding_.left - padding_.right, hint);
        midW -= rightW + spacing_;
        float rx = midX + midW + spacing_;
        right->setRect({ rx, y0, rightW, availH });
        right->layout();
    }

    // ── Center: whatever is left ─────────────────────────────────────────
    if (center && center->isVisible())
    {
        if (midW < 0) midW = 0;
        if (availH < 0) availH = 0;
        center->setRect({ midX, y0, midW, availH });
        center->layout();
    }
}

void BorderLayout::paint(PaintContext& ctx)
{
    if (!visible_) return;

    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    for (auto* c: children_) c->paint(ctx);
}

// ═════════════════════════════════════════════════════════════════════════════
//  Collapsible
// ═════════════════════════════════════════════════════════════════════════════

Collapsible::Collapsible(const String& title, bool expanded)
        : title_(title),
          expanded_(expanded)
{
    acceptsFocus_ = true;
}

void Collapsible::setExpanded(bool e)
{
    if (expanded_ != e)
    {
        expanded_ = e;
        markDirty();
        WidgetApp::instance().requestLayout();
        expandedChanged.emit(expanded_); // (last: a handler may take the widget out of the tree, see WidgetApp::hasGone)
    }
}

void Collapsible::setChecked(bool c)
{
    if (checked_ != c)
    {
        checked_ = c;
        markDirty();
        WidgetApp::instance().requestLayout();
    }
}

Rect Collapsible::checkRect() const
{
    const auto& t = Theme::instance();
    const Rect abs = absoluteRect();
    const float size = t.fontSize;
    return { abs.x + 8.0f + 8.0f + 6.0f, abs.y + (headerH_ - size) * 0.5f, size, size };
}

void Collapsible::onMousePress(MouseEvent& e)
{
    if (!isEnabledInTree()) return;

    if (checkable_ && e.button == 0 && checkRect().contains(e.x, e.y))
    {
        checked_ = !checked_;
        e.consumed = true;
        markDirty();
        WidgetApp::instance().requestLayout();
        checkedChanged.emit(checked_);
        return;
    }

    if (checkable_ && !checked_) return;

    // Only toggle if click is in the header area
    Rect abs = absoluteRect();
    Rect header = { abs.x, abs.y, abs.w, headerH_ };
    if (header.contains(e.x, e.y))
    {
        e.consumed = true;
        markDirty();
        setExpanded(!expanded_);
    }
}

Widget::Vec2f Collapsible::sizeHint() const
{
    float w = 200.0f;
    float h = headerH_;

    if (isOpen())
    {
        for (auto* c: children_)
        {
            if (!c->isVisible()) continue;
            auto hint = c->sizeHint();
            if (hint.x > w) w = hint.x;
            h += hint.y + contentSpacing_;
        }
        h += contentPad_; // bottom padding after content
    }

    // the hint is what the content asks for, never the widget's own rectangle: with it, the width a scroll
    // area gave its content depended on the width of the content, and it never got narrower
    return { w, h };
}

void Collapsible::layout()
{
    float y = headerH_;

    if (isOpen())
    {
        float contentW = rect_.w - contentPad_ * 2;
        if (contentW < 0) contentW = 0;

        for (auto* c: children_)
        {
            if (!c->isVisible()) continue;
            auto hint = c->sizeHint();
            float h = hint.y;
            c->setRect({ contentPad_, y, contentW, h });
            c->layout();
            y += h + contentSpacing_;
        }
    }
}

void Collapsible::paint(PaintContext& ctx)
{
    if (!visible_) return;

    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;
    FitClip fit(ctx, abs, 0.0f, headerH_);

    const auto& t = Theme::instance();

    // ── Header background ────────────────────────────────────────────────
    Rect headerRect = { abs.x, abs.y, abs.w, headerH_ };
    Rect clippedHdr;
    if (ctx.clipRectIntersect(headerRect, clippedHdr))
    {
        Color bg = headerColor_.a > 0 ? headerColor_ : t.collapsibleHeaderBg;
        if (hovered_)
        {
            bg.r = std::min(255, bg.r + 15);
            bg.g = std::min(255, bg.g + 15);
            bg.b = std::min(255, bg.b + 15);
        }
        ctx.fill.SetColor(bg.r, bg.g, bg.b, bg.a);
        ctx.fill.Rectangle(static_cast<int>(clippedHdr.x), static_cast<int>(clippedHdr.y),
                static_cast<int>(clippedHdr.w), static_cast<int>(clippedHdr.h), true);
    }

    // ── Triangle indicator ───────────────────────────────────────────────
    float triSize = 8.0f;
    float triX = abs.x + 8.0f;
    float triCY = abs.y + headerH_ * 0.5f;

    ctx.fill.SetColor(t.textColor.r, t.textColor.g, t.textColor.b, t.textColor.a);

    const bool showArrow = !checkable_ || checked_;

    if (showArrow && expanded_)
    {
        // ▼ Down-pointing triangle
        float x1 = triX;
        float y1 = triCY - triSize * 0.35f;
        float x2 = triX + triSize;
        float y2 = y1;
        float x3 = triX + triSize * 0.5f;
        float y3 = triCY + triSize * 0.5f;
        ctx.fill.Triangle(x1, y1, x2, y2, x3, y3, true);
    }
    else if (showArrow)
    {
        // ▶ Right-pointing triangle
        float x1 = triX + 1.0f;
        float y1 = triCY - triSize * 0.5f;
        float x2 = triX + 1.0f;
        float y2 = triCY + triSize * 0.5f;
        float x3 = triX + triSize;
        float y3 = triCY;
        ctx.fill.Triangle(x1, y1, x2, y2, x3, y3, true);
    }

    float textX = triX + triSize + 6.0f;
    if (checkable_)
    {
        const Rect box = checkRect();
        Rect clippedBox;
        if (ctx.clipRectIntersect(box, clippedBox))
        {
            const bool over =
                    box.contains(WidgetApp::instance().mouseX(), WidgetApp::instance().mouseY());
            Color bg = over ? t.inputBgHover : t.inputBg;
            ctx.fill.SetColor(bg.r, bg.g, bg.b, bg.a);
            ctx.fill.Rectangle(clippedBox.x, clippedBox.y, clippedBox.w, clippedBox.h, true);
            Color border = over ? t.inputBorderHover : t.inputBorder;
            ctx.line.SetColor(border.r, border.g, border.b, border.a);
            ctx.line.Rectangle(clippedBox.x, clippedBox.y, clippedBox.w, clippedBox.h, false);
            if (checked_) ctx.drawCheckMark(box, t.checkMark);
        }
        textX = box.x + box.w + 6.0f;
    }

    // ── Title text ───────────────────────────────────────────────────────
    float asc = ctx.font.GetAscender();
    float textY = abs.y + (headerH_ + asc) * 0.5f;

    ctx.font.SetFontSize(t.fontSize);
    ctx.font.SetColor(isEnabledInTree() ? t.textColor : t.textDisabled);
    ctx.font.SetBatch(&ctx.text);

    Rect textRect = { textX, textY - asc, abs.w, asc };
    if (!ctx.isClipped(textRect))
    {
        // cut with "..." at the right edge of the header
        ctx.printElided({ textX, abs.y, abs.x + abs.w - 4.0f - textX, headerH_ }, title_, textY, asc, titleMemo_);
    }

    // ── Content (children) - only if expanded ────────────────────────────
    if (isOpen())
    {
        ctx.pushClip(abs);
        for (auto* c: children_) c->paint(ctx);
        ctx.popClip();
    }
}

// ═════════════════════════════════════════════════════════════════════════════
//  StatusBar
// ═════════════════════════════════════════════════════════════════════════════

Widget::Vec2f StatusBar::sizeHint() const
{
    const auto& t = Theme::instance();
    return { 200.0f, t.fontSize + 6.0f };
}

void StatusBar::layout()
{
    const auto& t = Theme::instance();
    float h = rect_.h;
    float x = t.padding;

    // Reserve space for status text
    if (!text_.empty())
    {
        float tw = text_.size() * t.fontSize * 0.55f;
        x += tw + spacing_;
    }

    // Layout children horizontally; the width left over goes to the children with a stretch,
    // in proportion (a status label that fills the bar, a spacer that pushes the rest right)
    float fixed = 0.0f;
    float stretchSum = 0.0f;
    int visibleCount = 0;
    for (auto* c: children_)
    {
        if (!c->isVisible()) continue;
        ++visibleCount;
        if (c->stretch() > 0.0f) stretchSum += c->stretch();
        else fixed += c->sizeHint().x;
    }
    float spare = rect_.w - x - fixed - spacing_ * static_cast<float>(visibleCount);
    if (spare < 0.0f) spare = 0.0f;
    for (auto* c: children_)
    {
        if (!c->isVisible()) continue;
        auto hint = c->sizeHint();
        float w = hint.x;
        if (c->stretch() > 0.0f && stretchSum > 0.0f) w = spare * c->stretch() / stretchSum;
        c->setRect({ x, 0, w, h });
        c->layout();
        x += w + spacing_;
    }
}

void StatusBar::paint(PaintContext& ctx)
{
    if (!visible_) return;

    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    const auto& t = Theme::instance();

    // Background
    Rect clipped;
    if (ctx.clipRectIntersect(abs, clipped))
    {
        const Color& bg = bgColor();
        ctx.fill.SetColor(bg.r, bg.g, bg.b, bg.a);
        ctx.fill.Rectangle(static_cast<int>(clipped.x), static_cast<int>(clipped.y),
                static_cast<int>(clipped.w), static_cast<int>(clipped.h), true);

        // Top border line
        ctx.line.SetColor(t.borderColor.r, t.borderColor.g, t.borderColor.b, t.borderColor.a);
        ctx.line.Line2D(static_cast<int>(abs.x), static_cast<int>(abs.y),
                static_cast<int>(abs.x + abs.w), static_cast<int>(abs.y));
    }

    // Status text
    if (!text_.empty())
    {
        ctx.font.SetFontSize(t.fontSize * 0.85f);
        ctx.font.SetColor(t.textDisabled);
        ctx.font.SetBatch(&ctx.text);
        // the baseline: the text centred in the bar (y was the top of the text, which put half of it above the bar)
        const float asc = ctx.font.GetAscender();
        float ty = abs.y + (abs.h - t.fontSize * 0.85f) * 0.5f + asc;
        // The text ends in "..." before the first child (they are laid out after the room the text was
        // given) or, with none, before the resize grip at the corner.
        float right = abs.x + abs.w - 14.0f;
        for (auto* c: children_)
            if (c->isVisible())
            {
                const float beforeChild = abs.x + c->rect().x - spacing_;
                if (beforeChild < right) right = beforeChild;
                break;
            }
        const float room = right - (abs.x + t.padding);
        const uint32_t fontId = ctx.fontStamp().id;
        if (textMemo_.holds(text_, room, fontId) && !textMemo_.elided) ctx.font.Print(text_.c_str(), abs.x + t.padding, ty);
        else
            ctx.printElided({ abs.x + t.padding, abs.y, room, abs.h }, text_, ty, asc, textMemo_, fontId);
    }

    // Resize grip — three diagonal lines at bottom-right corner (Windows style)
    {
        float gx = abs.x + abs.w - 2.0f;
        float gy = abs.y + abs.h - 2.0f;
        ctx.line.SetColor(t.borderColor.r, t.borderColor.g, t.borderColor.b,
                static_cast<uint8_t>(t.borderColor.a * 2 / 3));
        ctx.drawLine(gx - 10.0f, gy, gx, gy - 10.0f);
        ctx.drawLine(gx - 6.0f, gy, gx, gy - 6.0f);
        ctx.drawLine(gx - 2.0f, gy, gx, gy - 2.0f);
    }

    // Children
    for (auto* c: children_) c->paint(ctx);
}

// ═════════════════════════════════════════════════════════════════════════════
//  StackLayout - shows one child at a time
// ═════════════════════════════════════════════════════════════════════════════

void StackLayout::setCurrentIndex(int idx)
{
    if (currentIndex_ != idx)
    {
        previousIndex_ = currentIndex_;
        animDir_ = (idx > currentIndex_) ? 1 : -1;
        currentIndex_ = idx;
        if (animated_ && previousIndex_ >= 0)
        {
            animating_ = true;
            animProgress_ = 0.0f;
        }
        else
        {
            previousIndex_ = -1;
            animating_ = false;
            animProgress_ = 1.0f;
        }
        markDirty();
        WidgetApp::instance().requestLayout();
        currentChanged.emit(idx);
    }
}

Widget* StackLayout::currentWidget() const
{
    int i = 0;
    for (auto* c: children_)
    {
        if (i == currentIndex_) return c;
        ++i;
    }
    return nullptr;
}

Widget::Vec2f StackLayout::sizeHint() const
{
    // Max of all children's hints
    float w = 0, h = 0;
    for (auto* c: children_)
    {
        auto hint = c->sizeHint();
        if (hint.x > w) w = hint.x;
        if (hint.y > h) h = hint.y;
    }
    return { w, h };
}

void StackLayout::layout()
{
    int i = 0;
    for (auto* c: children_)
    {
        if (i == currentIndex_ || (animating_ && i == previousIndex_))
        {
            c->setVisible(true);
            c->setRect({ 0, 0, rect_.w, rect_.h });
            c->layout();
        }
        else
        {
            c->setVisible(false);
        }
        ++i;
    }
}

void StackLayout::paint(PaintContext& ctx)
{
    if (!visible_) return;
    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    if (animating_)
    {
        const float dt = WidgetApp::instance().deltaTime();
        const float step = (animDuration_ > 0.0f) ? (dt / animDuration_) : 1.0f;
        animProgress_ += step;
        if (animProgress_ >= 1.0f)
        {
            animProgress_ = 1.0f;
            animating_ = false;
            previousIndex_ = -1;
            WidgetApp::instance().requestLayout();
        }
        markDirty();
    }

    if (animating_ && previousIndex_ >= 0)
    {
        Widget* prev = nullptr;
        Widget* cur = nullptr;
        int i = 0;
        for (auto* c: children_)
        {
            if (i == previousIndex_) prev = c;
            if (i == currentIndex_) cur = c;
            ++i;
        }

        const float t = applyEasing(easeType_, animProgress_);
        const float oldX = -animDir_ * t * rect_.w;
        const float newX = animDir_ * (1.0f - t) * rect_.w;
        ctx.pushClip(abs);

        auto paintShifted = [&](Widget* w, float xOff)
        {
            if (!w || !w->isVisible()) return;
            Rect saved = w->rect();
            w->setRect({ xOff, 0, rect_.w, rect_.h });
            w->paint(ctx);
            w->setRect(saved);
        };

        paintShifted(prev, oldX);
        paintShifted(cur, newX);
        ctx.popClip();
        return;
    }

    // Only paint the active child
    Widget* cur = currentWidget();
    if (cur && cur->isVisible()) cur->paint(ctx);
}

// ═════════════════════════════════════════════════════════════════════════════
//  FormLayout - two-column label:widget
//  Children are in pairs: [label0, widget0, label1, widget1, ...]
// ═════════════════════════════════════════════════════════════════════════════

Widget::Vec2f FormLayout::sizeHint() const
{
    float maxLabelW = labelWidth_;
    float maxWidgetW = 0;
    float totalH = padding_.top + padding_.bottom;

    int count = 0;
    for (size_t i = 0; i + 1 < children_.size(); i += 2)
    {
        auto* label = children_[i];
        auto* widget = children_[i + 1];
        if (!label->isVisible() && !widget->isVisible()) continue;

        if (labelWidth_ <= 0)
        {
            float lw = label->sizeHint().x;
            if (lw > maxLabelW) maxLabelW = lw;
        }

        float ww = widget->sizeHint().x;
        if (ww > maxWidgetW) maxWidgetW = ww;

        float rh = std::max(label->sizeHint().y, widget->sizeHint().y);
        totalH += rh + (count > 0 ? spacingV_ : 0);
        ++count;
    }

    float w = padding_.left + padding_.right + maxLabelW + spacingH_ + maxWidgetW;
    return { w, totalH };
}

void FormLayout::layout()
{
    float availW = rect_.w - padding_.left - padding_.right;

    // Determine label column width
    float labelW = labelWidth_;
    if (labelW <= 0)
    {
        for (size_t i = 0; i + 1 < children_.size(); i += 2)
        {
            float lw = children_[i]->sizeHint().x;
            if (lw > labelW) labelW = lw;
        }
    }

    // (a long label leaves the fields some room)
    const float least = Math::min2(60.0f, Math::max2(0.0f, availW) * 0.4f);
    if (labelWidth_ <= 0 && availW - labelW - spacingH_ < least) labelW = Math::max2(0.0f, availW - spacingH_ - least);
    float widgetW = availW - labelW - spacingH_;
    if (widgetW < 0) widgetW = 0;

    float y = padding_.top;
    for (size_t i = 0; i + 1 < children_.size(); i += 2)
    {
        auto* label = children_[i];
        auto* widget = children_[i + 1];
        if (!label->isVisible() && !widget->isVisible()) continue;

        float rh = std::max(label->sizeHint().y, widget->sizeHint().y);

        // Label: right-aligned in its column, vertically centered
        float ly = y + (rh - label->sizeHint().y) * 0.5f;
        label->setRect({ padding_.left, ly, labelW, label->sizeHint().y });
        label->layout();

        // Widget: fills remaining width
        float wy = y + (rh - widget->sizeHint().y) * 0.5f;
        widget->setRect({ padding_.left + labelW + spacingH_, wy, widgetW, rh });
        widget->layout();

        y += rh + spacingV_;
    }
}

void FormLayout::paint(PaintContext& ctx)
{
    if (!visible_) return;
    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    for (auto* c: children_) c->paint(ctx);
}

// ═════════════════════════════════════════════════════════════════════════════
//  FlowLayout - wraps children like text
// ═════════════════════════════════════════════════════════════════════════════

Widget::Vec2f FlowLayout::sizeHint() const
{
    float availW = rect_.w > 0 ? rect_.w - padding_.left - padding_.right : 400.0f;
    float x = 0, y = 0, rowH = 0, maxW = 0;

    for (auto* c: children_)
    {
        if (!c->isVisible()) continue;
        auto hint = c->sizeHint();

        if (x > 0 && x + hint.x > availW)
        {
            // Wrap
            if (x > maxW) maxW = x - spacingH_;
            y += rowH + spacingV_;
            x = 0;
            rowH = 0;
        }

        x += hint.x + spacingH_;
        if (hint.y > rowH) rowH = hint.y;
    }

    if (x > maxW) maxW = x - spacingH_;
    y += rowH;

    return { padding_.left + padding_.right + maxW, padding_.top + padding_.bottom + y };
}

void FlowLayout::layout()
{
    float availW = rect_.w - padding_.left - padding_.right;
    float x = 0, y = 0, rowH = 0;

    // Two passes: first measure row heights, then position
    ct::Vector<Widget*> vis;
    for (auto* c: children_)
        if (c->isVisible()) vis.push_back(c);

    for (auto* c: vis)
    {
        auto hint = c->sizeHint();

        if (x > 0 && x + hint.x > availW)
        {
            // Wrap to next row
            y += rowH + spacingV_;
            x = 0;
            rowH = 0;
        }

        c->setRect({ padding_.left + x, padding_.top + y, hint.x, hint.y });
        c->layout();

        x += hint.x + spacingH_;
        if (hint.y > rowH) rowH = hint.y;
    }
}

void FlowLayout::paint(PaintContext& ctx)
{
    if (!visible_) return;
    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    for (auto* c: children_) c->paint(ctx);
}

// ═════════════════════════════════════════════════════════════════════════════
//  Overlay - children stacked in Z-order, all full area
// ═════════════════════════════════════════════════════════════════════════════

Widget::Vec2f Overlay::sizeHint() const
{
    float w = 0, h = 0;
    for (auto* c: children_)
    {
        if (!c->isVisible()) continue;
        auto hint = c->sizeHint();
        if (hint.x > w) w = hint.x;
        if (hint.y > h) h = hint.y;
    }
    return { w, h };
}

void Overlay::layout()
{
    for (auto* c: children_)
    {
        // All layers fill the full overlay area
        c->setRect({ 0, 0, rect_.w, rect_.h });
        c->layout();
    }
}

void Overlay::paint(PaintContext& ctx)
{
    if (!visible_) return;
    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    // Paint in order: first child = bottom, last = top
    for (auto* c: children_) c->paint(ctx);
}

// ═════════════════════════════════════════════════════════════════════════════
//  Splitter - two children with draggable divider
// ═════════════════════════════════════════════════════════════════════════════

Splitter::Splitter(LayoutDir dir)
        : dir_(dir)
{
    // cursor_ stays Arrow; set to SizeH/SizeV only when hovering the handle
}

void Splitter::setRatio(float r)
{
    r = ig::clamp(r, minRatio_, maxRatio_);
    if (ratio_ == r) return;
    ratio_ = r;
    restoreSize_ = -1.0f;
    invalidateLayout();
    WidgetApp::instance().emitGone(this, ratioChanged, ratio_);
}

Widget::Vec2f Splitter::sizeHint() const
{
    float w = 0, h = 0;
    for (auto* c: children_)
    {
        if (!c->isVisible()) continue;
        auto hint = c->sizeHint();
        if (dir_ == LayoutDir::Horizontal)
        {
            w += hint.x;
            if (hint.y > h) h = hint.y;
        }
        else
        {
            h += hint.y;
            if (hint.x > w) w = hint.x;
        }
    }
    if (dir_ == LayoutDir::Horizontal) w += handleSize_;
    else
        h += handleSize_;
    return { w, h };
}

// How much of `total` (the length along the split, less the handle) the first pane gets: the
// ratio of it, then each pane kept at least minSize when there is room for both, and never outside
// the splitter (a window narrower than two minimum panes used to give a negative pane). The
// handle is drawn, hit and dragged where this puts it, which is where the panes meet.
float Splitter::firstSize(float total) const
{
    if (!(total > 0.0f)) return 0.0f;
    float first = total * ratio_;
    float second = total - first;
    if (first < minSize_)
    {
        first = minSize_;
        second = total - first;
    }
    if (second < minSize_)
    {
        second = minSize_;
        first = total - second;
    }
    return first < 0.0f ? 0.0f : (first > total ? total : first);
}

bool Splitter::isCollapsible(int index) const
{
    return index >= 0 && index < 2 && collapsible_[index];
}

void Splitter::setCollapsible(int index, bool enabled)
{
    if (index < 0 || index >= 2 || collapsible_[index] == enabled) return;
    collapsible_[index] = enabled;
    acceptsFocus_ = collapsible_[0] || collapsible_[1];
    if (!acceptsFocus_ && focused_) WidgetApp::instance().setFocused(nullptr);
    markDirty();
    if (!enabled && isCollapsed(index)) changeCollapsed(-1, false);
}

void Splitter::setCollapsed(int index, bool collapsed)
{
    if (!isCollapsible(index) || collapsed == isCollapsed(index)) return;
    changeCollapsed(collapsed ? index : -1, true);
}

void Splitter::changeCollapsed(int index, bool animate, bool fromDrag)
{
    if (collapsed_ == index) return;
    const int previous = collapsed_;
    collapsed_ = index;
    auto& app = WidgetApp::instance();
    const float total = (dir_ == LayoutDir::Horizontal ? rect_.w : rect_.h) - handleSize_;
    const float oldRatio = ratio_;
    if (index >= 0)
    {
        const float first = fromDrag ? gesture_.start : first_;
        restoreSize_ = total > 0.0f ? (index == 0 ? first : total - first) : -1.0f;
        if (fromDrag)
        {
            if (previous < 0) ratio_ = dragRatio_;
            if (restoreSize_ <= 0.0f) restoreSize_ = -1.0f;
        }
    }
    else
    {
        if (!fromDrag && restoreSize_ >= 0.0f && total > 0.0f)
        {
            const float size = restoreSize_ / total;
            ratio_ = ig::clamp(previous == 0 ? size : 1.0f - size, minRatio_, maxRatio_);
        }
        restoreSize_ = -1.0f;
    }

    tween_.active = false;
    if (animate && total > 0.0f && Theme::instance().layout.splitAnimationSeconds > 0.0f)
        tween_.begin(first_ / total, app.clockSeconds());
    invalidateLayout();
    if (oldRatio != ratio_ && app.emitGone(this, ratioChanged, ratio_)) return;
    if (collapsed_ != index) return;
    if (previous >= 0 && app.emitGone(this, collapsedChanged, previous, false)) return;
    if (index >= 0 && collapsed_ == index) app.emitGone(this, collapsedChanged, index, true);
}

bool Splitter::childShown(const Widget* child) const
{
    return collapsed_ < 0 || static_cast<size_t>(collapsed_) >= children_.size() ||
            children_[collapsed_] != child;
}

void Splitter::layout()
{
    const bool vertical = dir_ == LayoutDir::Horizontal;
    const float available = (vertical ? rect_.w : rect_.h) - handleSize_;
    const float total = available > 0.0f ? available : 0.0f;
    first_ = collapsed_ == 0 ? 0.0f : collapsed_ == 1 ? total : firstSize(total);
    if (total > 0.0f && tween_.active)
    {
        const float duration = Theme::instance().layout.splitAnimationSeconds;
        const double now = WidgetApp::instance().clockSeconds();
        first_ = total * tween_.position(first_ / total, now, duration);
        tween_.active = tween_.running(now, duration);
    }

    for (int i = 0; i < 2 && i < static_cast<int>(children_.size()); ++i)
    {
        const float position = i == 0 ? 0.0f : first_ + handleSize_;
        const float length = i == 0 ? first_ : total - first_;
        Widget* child = children_[i];
        child->setRect(vertical ? Rect(position, 0, length, rect_.h)
                                : Rect(0, position, rect_.w, length));
        if (length > 0.0f || (!collapsible_[0] && !collapsible_[1])) child->layout();
    }
}

ig::detail::SplitterHandle Splitter::handle() const
{
    const Rect abs = absoluteRect();
    return ig::detail::splitterHandle({abs.x, abs.y, abs.w, abs.h}, first_, handleSize_,
            dir_ == LayoutDir::Horizontal);
}

void Splitter::paint(PaintContext& ctx)
{
    if (!visible_ || ctx.isClipped(absoluteRect())) return;
    if (tween_.active) WidgetApp::instance().requestRelayout();

    const bool enabled = collapsible_[0] || collapsible_[1];
    for (size_t i = 0; i < children_.size(); ++i)
    {
        Widget* child = children_[i];
        if (enabled && i < 2)
        {
            const Rect pane = child->absoluteRect();
            if (!(pane.w > 0.0f && pane.h > 0.0f)) continue;
            ctx.pushClip(pane);
            child->paint(ctx);
            ctx.popClip();
        }
        else
            child->paint(ctx);
    }

    const auto h = handle();
    const auto& colors = Theme::instance().layout;
    const bool hot = hover_ != ig::detail::SplitterPart::None;
    ctx.fill.SetColor(dragging_ ? colors.splitHandleDrag : focused_ ? Theme::instance().focusColor :
            hot ? colors.splitHandleHover : colors.splitHandle);

    if (enabled)
    {
        ctx.fillRect(h.rect.x, h.rect.y, h.rect.w, h.rect.h);
        const Color color = hover_ == ig::detail::SplitterPart::Grip ? colors.splitGripHot
                                                                    : colors.splitGrip;
        h.drawGrip([&](const ig::Vec2& point, float radius) {
            ctx.drawList.addCircleFilled({point.x, point.y}, radius, color, 12);
        });
    }
    else
    {
        ctx.fill.Rectangle(Math::toInt(h.rect.x), Math::toInt(h.rect.y),
                Math::toInt(h.rect.w), Math::toInt(h.rect.h), true);
        const ig::Vec2 center = h.center();
        ctx.fill.SetColor(dragging_ || hot ? colors.splitGripHot : colors.splitGrip);
        for (int i = -2; i <= 2; ++i)
            ctx.fillRect(Math::toInt(center.x + (h.vertical ? -1.0f : i * 6.0f)),
                    Math::toInt(center.y + (h.vertical ? i * 6.0f : -1.0f)), 2, 2);
    }
}

void Splitter::updateHover(float x, float y)
{
    const auto part = handle().hit(x, y, collapsible_[0] || collapsible_[1]);
    if (hover_ != part) markDirty();
    hover_ = part;
    const CursorType resize = dir_ == LayoutDir::Horizontal ? CursorType::SizeH : CursorType::SizeV;
    cursor_ = dragging_ && gesture_.moved ? resize
            : part == ig::detail::SplitterPart::Grip ? CursorType::Hand
            : part == ig::detail::SplitterPart::Handle ? resize : CursorType::Arrow;
}

void Splitter::onMousePress(MouseEvent& e)
{
    if (e.button != 0 || !isEnabledInTree()) return;
    const bool enabled = collapsible_[0] || collapsible_[1];
    const auto part = handle().hit(e.x, e.y, enabled);
    if (part == ig::detail::SplitterPart::None) return;
    dragging_ = true;
    dragRatio_ = ratio_;
    gesture_.begin({e.x, e.y}, first_, part, collapsed_ >= 0, enabled && e.clickCount == 2);
    updateHover(e.x, e.y);
    markDirty();
    e.consumed = true;
}

void Splitter::onMouseRelease(MouseEvent& e)
{
    if (e.button != 0 || !dragging_)
    {
        Widget::onMouseRelease(e);
        return;
    }
    dragging_ = false;
    updateHover(e.x, e.y);
    e.consumed = true;
    markDirty();
    if (gesture_.release({e.x, e.y})) toggleCollapse();
}

void Splitter::toggleCollapse()
{
    if (collapsed_ >= 0) changeCollapsed(-1, true);
    else if (collapsible_[0] || collapsible_[1])
        changeCollapsed(collapsible_[0] && (!collapsible_[1] || ratio_ <= 0.5f) ? 0 : 1, true);
}

void Splitter::onKeyPress(KeyEvent& e)
{
    if (!focused_ || !isEnabledInTree() || e.ctrl || e.alt || e.super) return;
    if (e.key == Key::Return || e.key == Key::KPEnter || e.key == Key::Space)
    {
        e.consumed = true;
        toggleCollapse();
        return;
    }

    const bool vertical = dir_ == LayoutDir::Horizontal;
    const int decrease = vertical ? Key::Left : Key::Up;
    const int increase = vertical ? Key::Right : Key::Down;
    if (e.key != decrease && e.key != increase) return;
    e.consumed = true;
    const float total = (vertical ? rect_.w : rect_.h) - handleSize_;
    if (total <= 0.0f) return;
    const float step = e.key == increase ? ig::detail::splitterKeyStep : -ig::detail::splitterKeyStep;
    if (collapsed_ >= 0)
    {
        if ((collapsed_ == 0) != (step > 0.0f)) return;
        auto& app = WidgetApp::instance();
        const auto seen = app.deletions();
        changeCollapsed(-1, false);
        if (app.hasGone(this, seen) || collapsed_ >= 0) return;
    }
    tween_.active = false;
    const float position = firstSize(total) + step;
    const float limited = total >= 2.0f * minSize_ ? ig::clamp(position, minSize_, total - minSize_) : position;
    setRatio(limited / total);
}

void Splitter::onMouseMove(MouseEvent& e)
{
    const bool vertical = dir_ == LayoutDir::Horizontal;
    if (!dragging_)
    {
        updateHover(e.x, e.y);
        return;
    }

    e.consumed = true;
    const float total = (vertical ? rect_.w : rect_.h) - handleSize_;
    const bool enabled = collapsible_[0] || collapsible_[1];
    float first = gesture_.move({e.x, e.y}, vertical);
    updateHover(e.x, e.y);
    if (!(total > 0.0f) || !gesture_.moved) return;
    if (!enabled)
    {
        const Rect abs = absoluteRect();
        first = vertical ? e.x - abs.x : e.y - abs.y;
    }
    const int next = ig::detail::splitterDragCollapse(first, total, minSize_, minSize_,
            collapsible_[0], collapsible_[1]);
    if (next >= 0)
    {
        changeCollapsed(next, false, true);
        return;
    }

    if (total >= 2.0f * minSize_) first = ig::clamp(first, minSize_, total - minSize_);
    auto& app = WidgetApp::instance();
    const float ratio = ig::clamp(first / total, minRatio_, maxRatio_);
    if (collapsed_ >= 0)
    {
        const auto seen = app.deletions();
        changeCollapsed(-1, false, true);
        if (!app.hasGone(this, seen) && collapsed_ < 0) setRatio(ratio);
    }
    else
    {
        if (tween_.active)
        {
            tween_.active = false;
            invalidateLayout();
        }
        setRatio(ratio);
    }
}

void Splitter::onMouseLeave()
{
    hover_ = ig::detail::SplitterPart::None;
    cursor_ = CursorType::Arrow;
    markDirty();
    Widget::onMouseLeave();
}

// ═════════════════════════════════════════════════════════════════════════════
//  TabLayout - tabbed container
// ═════════════════════════════════════════════════════════════════════════════

static const String kEmptyTabLabel;

void TabLayout::addTabWidget(const String& label, Widget* content)
{
    tabs_.push_back({ label, content, ElideMemo() });
    addChild(content);

    // First tab added → show it
    if (tabs_.size() == 1) currentIndex_ = 0;

    markDirty();
    WidgetApp::instance().requestLayout();
}

void TabLayout::setTabPosition(TabPosition pos)
{
    if (tabPosition_ != pos)
    {
        tabPosition_ = pos;
        markDirty();
        WidgetApp::instance().requestLayout();
    }
}

void TabLayout::removeTab(int index)
{
    if (index < 0 || index >= static_cast<int>(tabs_.size())) return;

    const int before = currentIndex_;
    removeChild(tabs_[index].content);
    tabs_.erase(tabs_.begin() + index);

    if (index < currentIndex_) --currentIndex_;
    else if (currentIndex_ >= static_cast<int>(tabs_.size()))
        currentIndex_ = static_cast<int>(tabs_.size()) - 1;

    markDirty();
    WidgetApp::instance().requestLayout();
    if (currentIndex_ != before || index == before) currentChanged.emit(currentIndex_);
}

void TabLayout::setCurrentIndex(int idx)
{
    if (idx < 0 || idx >= static_cast<int>(tabs_.size())) return;
    if (currentIndex_ != idx)
    {
        currentIndex_ = idx;
        markDirty();
        WidgetApp::instance().requestLayout();
        currentChanged.emit(idx);
    }
}

Widget* TabLayout::currentWidget() const
{
    if (currentIndex_ >= 0 && currentIndex_ < static_cast<int>(tabs_.size()))
        return tabs_[currentIndex_].content;
    return nullptr;
}

void TabLayout::setTabLabel(int index, const String& label)
{
    if (index >= 0 && index < static_cast<int>(tabs_.size()))
    {
        tabs_[index].label = label;
        markDirty();
    }
}

const String& TabLayout::tabLabel(int index) const
{
    if (index >= 0 && index < static_cast<int>(tabs_.size())) return tabs_[index].label;
    return kEmptyTabLabel;
}

void TabLayout::computeRects(Rect& barRect, Rect& contentRect) const
{
    float s = tabBarSize_;

    // For Left/Right, compute bar width from widest tab label
    auto barWidth = [&]() -> float
    {
        const auto& t = Theme::instance();
        float maxW = 60.0f;
        for (auto& tab: tabs_)
        {
            float tw = tab.label.size() * t.fontSize * 0.55f + t.padding * 2;
            if (closable_) tw += 18.0f;
            if (tw > maxW) maxW = tw;
        }
        return maxW + 4.0f; // 2px margin each side
    };

    switch (tabPosition_)
    {
        case TabPosition::Top:
            barRect = { 0, 0, rect_.w, s };
            contentRect = { 0, s, rect_.w, rect_.h - s };
            break;
        case TabPosition::Bottom:
            contentRect = { 0, 0, rect_.w, rect_.h - s };
            barRect = { 0, rect_.h - s, rect_.w, s };
            break;
        case TabPosition::Left:
        {
            float bw = barWidth();
            barRect = { 0, 0, bw, rect_.h };
            contentRect = { bw, 0, rect_.w - bw, rect_.h };
            break;
        }
        case TabPosition::Right:
        {
            float bw = barWidth();
            contentRect = { 0, 0, rect_.w - bw, rect_.h };
            barRect = { rect_.w - bw, 0, bw, rect_.h };
            break;
        }
    }
}

Rect TabLayout::tabRect(int index, const Rect& barRect, float& at) const
{
    const auto& t = Theme::instance();
    if (tabPosition_ == TabPosition::Top || tabPosition_ == TabPosition::Bottom)
    {
        const float x = index == 0 ? barRect.x + 2.0f : at;
        // Measure tab widths from font
        float tw = tabs_[index].label.size() * t.fontSize * 0.55f + t.padding * 2;
        if (closable_) tw += 18.0f; // space for X button
        if (tw < 60.0f) tw = 60.0f;
        // a tab does not go past the end of the bar: the last ones are cut short, and the ones after it have no room
        const float room = barRect.x + barRect.w - x;
        if (tw > room) tw = room > 0.0f ? room : 0.0f;
        at = x + tw + 1.0f;
        return { x, barRect.y, tw, barRect.h };
    }
    // Vertical tabs
    const float y = index == 0 ? barRect.y + 2.0f : at;
    at = y + tabBarSize_ + 1.0f;
    return { barRect.x, y, barRect.w, tabBarSize_ };
}

bool TabLayout::tabButtonRect(int index, Rect& out) const
{
    if (index < 0 || index >= static_cast<int>(tabs_.size())) return false;
    Rect barR, contentR;
    computeRects(barR, contentR);
    float at = 0.0f;
    Rect tr{};
    for (int i = 0; i <= index; ++i) tr = tabRect(i, barR, at);
    const float right = std::min(tr.x + tr.w, barR.x + barR.w);
    const float bottom = std::min(tr.y + tr.h, barR.y + barR.h);
    if (!(right > tr.x && bottom > tr.y)) return false;
    const Rect abs = absoluteRect();
    out = { abs.x + tr.x, abs.y + tr.y, right - tr.x, bottom - tr.y };
    return true;
}

Rect TabLayout::closeRect(const Rect& tabR) const
{
    float sz = 14.0f;
    bool horiz = (tabPosition_ == TabPosition::Top || tabPosition_ == TabPosition::Bottom);
    if (horiz) return { tabR.x + tabR.w - sz - 4.0f, tabR.y + (tabR.h - sz) * 0.5f, sz, sz };
    else
        return { tabR.x + (tabR.w - sz) * 0.5f, tabR.y + tabR.h - sz - 4.0f, sz, sz };
}

Widget::Vec2f TabLayout::sizeHint() const
{
    float w = 200, h = 200;
    for (auto& tab: tabs_)
    {
        if (!tab.content) continue;
        auto hint = tab.content->sizeHint();
        if (hint.x > w) w = hint.x;
        if (hint.y > h) h = hint.y;
    }

    bool horiz = (tabPosition_ == TabPosition::Top || tabPosition_ == TabPosition::Bottom);
    if (horiz) h += tabBarSize_;
    else
    {
        // Compute bar width from labels
        float maxW = 60.0f;
        const auto& t = Theme::instance();
        for (auto& tab: tabs_)
        {
            float tw = tab.label.size() * t.fontSize * 0.55f + t.padding * 2;
            if (closable_) tw += 18.0f;
            if (tw > maxW) maxW = tw;
        }
        w += maxW + 4.0f;
    }

    return { w, h };
}

void TabLayout::layout()
{
    Rect barR, contentR;
    computeRects(barR, contentR);

    for (int i = 0; i < static_cast<int>(tabs_.size()); ++i)
    {
        auto* c = tabs_[i].content;
        if (!c) continue;

        if (i == currentIndex_)
        {
            c->setVisible(true);
            c->setRect(contentR);
            c->layout();
        }
        else
        {
            c->setVisible(false);
        }
    }
}

void TabLayout::paint(PaintContext& ctx)
{
    if (!visible_) return;

    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    const auto& t = Theme::instance();

    Rect barR, contentR;
    computeRects(barR, contentR);
    FitClip fit(ctx, abs, barR.w, barR.h + 1.0f);

    // Tab bar background
    Rect absBar = { abs.x + barR.x, abs.y + barR.y, barR.w, barR.h };
    Rect clippedBar;
    if (ctx.clipRectIntersect(absBar, clippedBar))
    {
        ctx.fill.SetColor(t.layout.tabBarBg);
        ctx.fill.Rectangle(static_cast<int>(clippedBar.x), static_cast<int>(clippedBar.y),
                static_cast<int>(clippedBar.w), static_cast<int>(clippedBar.h), true);
    }

    // Draw each tab button
    bool horiz = (tabPosition_ == TabPosition::Top || tabPosition_ == TabPosition::Bottom);

    float tabAt = 0.0f;
    for (int i = 0; i < static_cast<int>(tabs_.size()); ++i)
    {
        Rect tr = tabRect(i, barR, tabAt);
        // a tab past the end of the bar has no room (width 0): nothing of it is drawn, not even its close button
        if (!(tr.w > 0.0f)) continue;
        Rect absTr = { abs.x + tr.x, abs.y + tr.y, tr.w, tr.h };
        Rect clippedTab;
        if (!ctx.clipRectIntersect(absTr, clippedTab)) continue;

        bool active = (i == currentIndex_);

        // Tab background
        Color bg = active ? t.layout.tabActiveBg : t.layout.tabBg;

        ctx.fill.SetColor(bg.r, bg.g, bg.b, bg.a);
        ctx.fill.Rectangle(static_cast<int>(absTr.x), static_cast<int>(absTr.y),
                static_cast<int>(absTr.w), static_cast<int>(absTr.h), true);

        // Active indicator line
        if (active)
        {
            ctx.fill.SetColor(t.layout.tabAccent);
            if (tabPosition_ == TabPosition::Top)
                ctx.fill.Rectangle(static_cast<int>(absTr.x),
                        static_cast<int>(absTr.y + absTr.h - 2), static_cast<int>(absTr.w), 2,
                        true);
            else if (tabPosition_ == TabPosition::Bottom)
                ctx.fill.Rectangle(static_cast<int>(absTr.x), static_cast<int>(absTr.y),
                        static_cast<int>(absTr.w), 2, true);
            else if (tabPosition_ == TabPosition::Left)
                ctx.fill.Rectangle(static_cast<int>(absTr.x + absTr.w - 2),
                        static_cast<int>(absTr.y), 2, static_cast<int>(absTr.h), true);
            else
                ctx.fill.Rectangle(static_cast<int>(absTr.x), static_cast<int>(absTr.y), 2,
                        static_cast<int>(absTr.h), true);
        }

        // Tab label
        ctx.font.SetFontSize(t.fontSize * 0.9f);
        ctx.font.SetColor(active ? t.textColor : (t.layout.tabTextInactive.a > 0 ? t.layout.tabTextInactive : t.textDisabled));
        ctx.font.SetBatch(&ctx.text);

        float asc = ctx.font.GetAscender();
        float textX = horiz ? absTr.x + t.padding : absTr.x + 4.0f;
        float textY = absTr.y + (absTr.h + asc) * 0.5f; // baseline-correct centering

        // the label is cut with "..." before the close button, or the edge of the tab
        const float labelRight = absTr.x + absTr.w - (closable_ ? 22.0f : (horiz ? t.padding : 4.0f));
        ctx.printElided({ textX, absTr.y, labelRight - textX, absTr.h }, tabs_[i].label, textY, asc, tabs_[i].memo);

        // Close button (X)
        if (closable_)
        {
            Rect cr = closeRect(tr);
            Rect absCr = { abs.x + cr.x, abs.y + cr.y, cr.w, cr.h };

            // X lines
            Color xc = active ? t.layout.tabCloseIconActive : t.layout.tabCloseIcon;
            ctx.line.SetColor(xc.r, xc.g, xc.b, xc.a);
            float m = 3.0f;
            ctx.line.Line2D(static_cast<int>(absCr.x + m), static_cast<int>(absCr.y + m),
                    static_cast<int>(absCr.x + absCr.w - m),
                    static_cast<int>(absCr.y + absCr.h - m));
            ctx.line.Line2D(static_cast<int>(absCr.x + absCr.w - m), static_cast<int>(absCr.y + m),
                    static_cast<int>(absCr.x + m), static_cast<int>(absCr.y + absCr.h - m));
        }
    }

    // Separator line between bar and content
    ctx.line.SetColor(t.borderColor.r, t.borderColor.g, t.borderColor.b, t.borderColor.a);
    Rect absContent = { abs.x + contentR.x, abs.y + contentR.y, contentR.w, contentR.h };
    if (tabPosition_ == TabPosition::Top)
        ctx.line.Line2D(static_cast<int>(absBar.x), static_cast<int>(absBar.y + absBar.h),
                static_cast<int>(absBar.x + absBar.w), static_cast<int>(absBar.y + absBar.h));
    else if (tabPosition_ == TabPosition::Bottom)
        ctx.line.Line2D(static_cast<int>(absBar.x), static_cast<int>(absBar.y),
                static_cast<int>(absBar.x + absBar.w), static_cast<int>(absBar.y));
    else if (tabPosition_ == TabPosition::Left)
        ctx.line.Line2D(static_cast<int>(absBar.x + absBar.w), static_cast<int>(absBar.y),
                static_cast<int>(absBar.x + absBar.w), static_cast<int>(absBar.y + absBar.h));
    else
        ctx.line.Line2D(static_cast<int>(absBar.x), static_cast<int>(absBar.y),
                static_cast<int>(absBar.x), static_cast<int>(absBar.y + absBar.h));

    // Paint active content (clip to content area)
    ctx.pushClip(absContent);
    Widget* cur = currentWidget();
    if (cur && cur->isVisible()) cur->paint(ctx);
    ctx.popClip();
}

void TabLayout::onMousePress(MouseEvent& e)
{
    if (!isEnabledInTree()) return;

    Rect abs = absoluteRect();
    Rect barR, contentR;
    computeRects(barR, contentR);

    // Check if click is in the tab bar
    Rect absBar = { abs.x + barR.x, abs.y + barR.y, barR.w, barR.h };
    if (!absBar.contains(e.x, e.y))
    {
        // Click in content area - let children handle it
        return;
    }

    // Find which tab was clicked
    float tabAt = 0.0f;
    for (int i = 0; i < static_cast<int>(tabs_.size()); ++i)
    {
        Rect tr = tabRect(i, barR, tabAt);
        if (!(tr.w > 0.0f)) continue; // past the end of the bar: nothing to hit
        Rect absTr = { abs.x + tr.x, abs.y + tr.y, tr.w, tr.h };

        if (!absTr.contains(e.x, e.y)) continue;

        // Check close button first
        if (closable_)
        {
            Rect cr = closeRect(tr);
            Rect absCr = { abs.x + cr.x, abs.y + cr.y, cr.w, cr.h };
            if (absCr.contains(e.x, e.y))
            {
                e.consumed = true;
                if (closeFilter_)
                {
                    // called on a copy: it may delete this widget
                    ct::Function<bool(int)> filter = closeFilter_;
                    if (!filter(i)) return;
                }
                if (WidgetApp::instance().emitGone(this, tabClosed, i)) return; // (a handler took the tabs out of the tree)
                removeTab(i);
                return;
            }
        }

        // Click on tab label → switch (skip if already active or only 1 tab)
        if (i == currentIndex_ || tabs_.size() <= 1)
        {
            e.consumed = true;
            return;
        }
        setCurrentIndex(i);
        e.consumed = true;
        return;
    }
}

// ═════════════════════════════════════════════════════════════════════════════
//  AnchorLayout - children positioned by anchors relative to parent
// ═════════════════════════════════════════════════════════════════════════════

static const char* kAnchorKey = "__anchor_rule__";

void AnchorLayout::setAnchors(Widget* child, const AnchorRule& rule)
{
    if (!child) return;
    child->setData(kAnchorKey, rule);
    child->markDirty();
    child->invalidateLayout();
}

AnchorRule AnchorLayout::anchors(const Widget* child)
{
    if (child && child->hasData(kAnchorKey)) return child->data<AnchorRule>(kAnchorKey);
    return {};
}

bool AnchorLayout::hasAnchors(const Widget* child)
{
    return child && child->hasData(kAnchorKey);
}

Widget::Vec2f AnchorLayout::sizeHint() const
{
    // AnchorLayout typically fills its parent; sizeHint = current rect or minimum
    float w = rect_.w > 0 ? rect_.w : 200.0f;
    float h = rect_.h > 0 ? rect_.h : 200.0f;
    return { w, h };
}

void AnchorLayout::layout()
{
    float pw = rect_.w - padding_.left - padding_.right;
    float ph = rect_.h - padding_.top - padding_.bottom;
    if (pw < 0) pw = 0;
    if (ph < 0) ph = 0;

    for (auto* c: children_)
    {
        if (!c->isVisible()) continue;

        AnchorRule a;
        if (hasAnchors(c)) a = anchors(c);
        else
        {
            // No anchors set: default fill
            c->setRect({ padding_.left, padding_.top, pw, ph });
            c->layout();
            continue;
        }

        float x0 = padding_.left + a.left * pw + a.leftOff;
        float x1 = padding_.left + a.right * pw + a.rightOff;
        float y0 = padding_.top + a.top * ph + a.topOff;
        float y1 = padding_.top + a.bottom * ph + a.bottomOff;

        float cx = x0;
        float cy = y0;
        float cw = x1 - x0;
        float ch = y1 - y0;
        if (cw < 0) cw = 0;
        if (ch < 0) ch = 0;

        c->setRect({ cx, cy, cw, ch });
        c->layout();
    }
}

void AnchorLayout::paint(PaintContext& ctx)
{
    if (!visible_) return;
    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    ctx.pushClip(abs);
    for (auto* c: children_) c->paint(ctx);
    ctx.popClip();
}

// ═════════════════════════════════════════════════════════════════════════════
//  Carousel
// ═════════════════════════════════════════════════════════════════════════════

unsigned int Carousel::arrowTexId_ = 0;

Carousel::Carousel() = default;

void Carousel::addPageWidget(Widget* page)
{
    pages_.push_back(page);
    addChild(page);
    // Every page keeps the content rect, so a page under the current one would
    // take its clicks: only the page on screen stays visible.
    page->setVisible(pages_.size() == 1);
    markDirty();
    WidgetApp::instance().requestLayout();
}

void Carousel::showOnlyCurrentPage()
{
    for (int i = 0; i < static_cast<int>(pages_.size()); ++i)
        pages_[i]->setVisible(i == currentPage_);
}

void Carousel::removePage(int index)
{
    if (index < 0 || index >= static_cast<int>(pages_.size())) return;
    Widget* p = pages_[index];
    pages_.erase(pages_.begin() + index);
    // removeChild() erases it, tells the widget manager (the hover/focus/press
    // pointers into a page would otherwise dangle) and deletes it.
    removeChild(p);
    animating_ = false; // (its page indices are the ones of before)
    if (index < currentPage_) --currentPage_; // the page on screen stays
    if (currentPage_ >= static_cast<int>(pages_.size()))
        currentPage_ = static_cast<int>(pages_.size()) - 1;
    if (currentPage_ < 0) currentPage_ = 0;
    showOnlyCurrentPage();
    markDirty();
}

Rect Carousel::contentRect() const
{
    float dy = (showDots_ && !pages_.empty()) ? dotsHeight() : 0.0f;
    return { 0, 0, rect_.w, rect_.h - dy };
}

Rect Carousel::arrowRect(bool rightSide) const
{
    Rect cr = contentRect();
    float aw = 36.0f;
    float ah = 60.0f;
    float ay = (cr.h - ah) * 0.5f;
    if (rightSide) return { cr.w - aw - 4.0f, ay, aw, ah };
    else
        return { 4.0f, ay, aw, ah };
}

void Carousel::startAnim(int from, int to, int dir)
{
    animFrom_ = from;
    animDir_ = dir;
    animProgress_ = 0.0f;
    animating_ = true;
    currentPage_ = to;
    // The page sliding in has to be visible to be painted; the one it replaces
    // is hidden when the animation ends (both are painted while it runs).
    if (to >= 0 && to < static_cast<int>(pages_.size())) pages_[to]->setVisible(true);
    markDirty();
}

void Carousel::setCurrentPage(int idx)
{
    if (pages_.empty()) return;
    int n = static_cast<int>(pages_.size());
    idx = idx < 0 ? 0 : (idx >= n ? n - 1 : idx);
    if (idx == currentPage_) return;
    int dir = (idx > currentPage_) ? 1 : -1;
    startAnim(currentPage_, idx, dir);
    pageChanged.emit(currentPage_);
}

void Carousel::next()
{
    if (pages_.empty()) return;
    int n = static_cast<int>(pages_.size());
    int next = currentPage_ + 1;
    if (next >= n)
    {
        if (!loop_) return;
        next = 0;
    }
    startAnim(currentPage_, next, 1);
    pageChanged.emit(currentPage_);
}

void Carousel::prev()
{
    if (pages_.empty()) return;
    int n = static_cast<int>(pages_.size());
    int prev = currentPage_ - 1;
    if (prev < 0)
    {
        if (!loop_) return;
        prev = n - 1;
    }
    startAnim(currentPage_, prev, -1);
    pageChanged.emit(currentPage_);
}

Widget::Vec2f Carousel::sizeHint() const
{
    return { rect_.w > 0 ? rect_.w : 200.0f, rect_.h > 0 ? rect_.h : 200.0f };
}

void Carousel::layout()
{
    Rect cr = contentRect();
    for (auto* p: pages_)
    {
        p->setRect({ 0, 0, cr.w, cr.h });
        p->layout();
    }
}

void Carousel::paint(PaintContext& ctx)
{
    if (!visible_) return;
    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;
    FitClip fit(ctx, abs, 90.0f, 60.0f + dotsHeight()); // (the arrows)

    const auto& theme = Theme::instance();

    // Advance animation
    if (animating_)
    {
        float dt = WidgetApp::instance().deltaTime();
        float step = (animDuration_ > 0.0f) ? (dt / animDuration_) : 1.0f;
        animProgress_ += step;
        if (animProgress_ >= 1.0f)
        {
            animProgress_ = 1.0f;
            animating_ = false;
            animFrom_ = -1;
            showOnlyCurrentPage();
        }
        markDirty();
    }

    // Auto-play
    if (autoPlay_ && !animating_ && !pages_.empty())
    {
        autoTimer_ += WidgetApp::instance().deltaTime();
        if (autoTimer_ >= autoInterval_)
        {
            autoTimer_ = 0.0f;
            next();
        }
        markDirty();
    }

    Rect cr = contentRect();
    Rect cra = { abs.x, abs.y, cr.w, cr.h };
    ctx.pushClip(cra);

    // Draw current page (and sliding-out page during animation)
    if (!pages_.empty())
    {
        float slideW = cr.w;

        if (animating_ && animFrom_ >= 0 && animFrom_ < static_cast<int>(pages_.size()))
        {
            float t = applyEasing(easeType_, animProgress_);
            float curOff = -animDir_ * slideW * (1.0f - t);
            float oldOff = animDir_ * slideW * t;

            Widget* oldPage = pages_[animFrom_];
            Widget* curPage = pages_[currentPage_];

            float savedOldX = oldPage->rect().x;
            float savedCurX = curPage->rect().x;

            oldPage->setRect({ oldOff, 0, cr.w, cr.h });
            curPage->setRect({ curOff, 0, cr.w, cr.h });

            oldPage->paint(ctx);
            curPage->paint(ctx);

            oldPage->setRect({ savedOldX, 0, cr.w, cr.h });
            curPage->setRect({ savedCurX, 0, cr.w, cr.h });
        }
        else
        {
            Widget* p = pages_[currentPage_];
            p->setRect({ 0, 0, cr.w, cr.h });
            p->paint(ctx);
        }
    }

    ctx.popClip();

    // Arrows
    if (showArrows_)
    {
        auto paintArrow = [&](bool right)
        {
            Rect ar = arrowRect(right);
            ar.x += abs.x;
            ar.y += abs.y;
            bool hov = (right ? hoveredArrow_ == 1 : hoveredArrow_ == -1);
            uint8_t a = hov ? 200 : 120;
            ctx.fill.SetColor(20, 20, 30, a);
            ctx.fillRoundedRect(ar.x, ar.y, ar.w, ar.h, 4.0f, 4);
            ctx.line.SetColor(200, 200, 200, a);
            // Draw triangle arrow
            float cx_ = ar.x + ar.w * 0.5f;
            float cy_ = ar.y + ar.h * 0.5f;
            float s = 8.0f;
            if (right)
                ctx.fillTriangle(cx_ - s * 0.5f, cy_ - s, cx_ + s * 0.5f, cy_, cx_ - s * 0.5f,
                        cy_ + s);
            else
                ctx.fillTriangle(cx_ + s * 0.5f, cy_ - s, cx_ - s * 0.5f, cy_, cx_ + s * 0.5f,
                        cy_ + s);
        };
        paintArrow(false);
        paintArrow(true);
    }

    // Dots
    if (showDots_ && !pages_.empty())
    {
        int n = static_cast<int>(pages_.size());
        float dotR = 5.0f;
        float dotGap = 14.0f;
        float totalW = n * dotGap - (dotGap - dotR * 2.0f);
        float startX = abs.x + (rect_.w - totalW) * 0.5f + dotR;
        float dotY = abs.y + cr.h + dotsHeight() * 0.5f;

        for (int i = 0; i < n; ++i)
        {
            float dx = startX + i * dotGap;
            if (i == currentPage_)
            {
                ctx.fill.SetColor(220, 220, 240, 255);
                ctx.fillCircle(dx, dotY, dotR);
            }
            else
            {
                ctx.fill.SetColor(100, 100, 120, 200);
                ctx.fillCircle(dx, dotY, dotR - 1.5f);
            }
        }
    }
}

void Carousel::onMousePress(MouseEvent& e)
{
    if (pages_.empty()) return;

    Rect abs = absoluteRect();
    float lx = e.x - abs.x;
    float ly = e.y - abs.y;

    // Arrow clicks
    if (showArrows_)
    {
        if (arrowRect(false).contains(lx, ly))
        {
            prev();
            e.consumed = true;
            return;
        }
        if (arrowRect(true).contains(lx, ly))
        {
            next();
            e.consumed = true;
            return;
        }
    }

    // Dot clicks
    if (showDots_)
    {
        Rect cr = contentRect();
        int n = static_cast<int>(pages_.size());
        float dotR = 5.0f;
        float dotGap = 14.0f;
        float totalW = n * dotGap - (dotGap - dotR * 2.0f);
        float startX = (rect_.w - totalW) * 0.5f + dotR;
        float dotY = cr.h + dotsHeight() * 0.5f;

        for (int i = 0; i < n; ++i)
        {
            float dx = startX + i * dotGap;
            float distX = lx - dx;
            float distY = ly - dotY;
            if (distX * distX + distY * distY <= (dotR + 4.0f) * (dotR + 4.0f))
            {
                setCurrentPage(i);
                e.consumed = true;
                return;
            }
        }
    }
}

void Carousel::onMouseMove(MouseEvent& e)
{
    int oldHover = hoveredArrow_;
    hoveredArrow_ = 0;
    bool overInteractive = false;

    Rect abs = absoluteRect();
    float lx = e.x - abs.x;
    float ly = e.y - abs.y;

    if (showArrows_)
    {
        if (arrowRect(false).contains(lx, ly))
        {
            hoveredArrow_ = -1;
            overInteractive = true;
        }
        else if (arrowRect(true).contains(lx, ly))
        {
            hoveredArrow_ = 1;
            overInteractive = true;
        }
    }

    // Check dot hover
    if (!overInteractive && showDots_ && !pages_.empty())
    {
        Rect cr = contentRect();
        int n = static_cast<int>(pages_.size());
        float dotR = 5.0f;
        float dotGap = 14.0f;
        float totalW = n * dotGap - (dotGap - dotR * 2.0f);
        float startX = (rect_.w - totalW) * 0.5f + dotR;
        float dotY = cr.h + dotsHeight() * 0.5f;

        for (int i = 0; i < n; ++i)
        {
            float dx = startX + i * dotGap;
            float distX = lx - dx;
            float distY = ly - dotY;
            if (distX * distX + distY * distY <= (dotR + 4.0f) * (dotR + 4.0f))
            {
                overInteractive = true;
                break;
            }
        }
    }

    setCursor(overInteractive ? CursorType::Hand : CursorType::Arrow);
    if (hoveredArrow_ != oldHover) markDirty();
}

void Carousel::onMouseLeave()
{
    hoveredArrow_ = 0;
    setCursor(CursorType::Arrow);
    markDirty();
}

// ═════════════════════════════════════════════════════════════════════════════
//  SlidePanel
// ═════════════════════════════════════════════════════════════════════════════

SlidePanel::SlidePanel(Side side, float width)
        : side_(side),
          panelWidth_(width)
{
    visible_ = false; // starts closed — hitTest skips it
}

void SlidePanel::open()
{
    if (open_ && !animating_) return;
    open_ = true;
    animating_ = true;
    visible_ = true; // make hittable
    // animProgress_ keeps its current value so reverse is smooth
    WidgetApp::instance().requestLayout();
    markDirty();
    openChanged.emit(true);
}

void SlidePanel::close()
{
    if (!open_ && !animating_) return;
    open_ = false;
    animating_ = true;
    markDirty();
    openChanged.emit(false);
}

void SlidePanel::toggle()
{
    if (open_) close();
    else
        open();
}

Widget::Vec2f SlidePanel::sizeHint() const
{
    return { rect_.w > 0 ? rect_.w : 300.0f, rect_.h > 0 ? rect_.h : 200.0f };
}

void SlidePanel::layout()
{
    // The SlidePanel itself fills its parent rect (it's an overlay).
    // Its first child is the drawer content, sized to panelWidth_ x full height.
    if (children_.empty()) return;

    const float drawerW = std::max(1.0f, std::min(panelWidth_, rect_.w));
    Widget* content = children_[0];
    content->setRect({ 0, 0, drawerW, rect_.h });
    content->layout();
}

void SlidePanel::paint(PaintContext& ctx)
{
    if (!visible_) return;

    // Advance animation
    if (animating_)
    {
        float dt = WidgetApp::instance().deltaTime();
        float step = (animDuration_ > 0.0f) ? (dt / animDuration_) : 1.0f;

        if (open_)
        {
            animProgress_ += step;
            if (animProgress_ >= 1.0f)
            {
                animProgress_ = 1.0f;
                animating_ = false;
            }
        }
        else
        {
            animProgress_ -= step;
            if (animProgress_ <= 0.0f)
            {
                animProgress_ = 0.0f;
                animating_ = false;
                visible_ = false; // fully closed — hitTest skips us
            }
        }
        markDirty();
    }

    // Nothing to draw when fully closed
    if (animProgress_ <= 0.0f && !animating_) return;

    Rect abs = absoluteRect();
    const float drawerW = std::max(1.0f, std::min(panelWidth_, abs.w));
    float t = applyEasing(easeType_, animProgress_);

    // Scrim (dim background)
    if (showScrim_)
    {
        uint8_t alpha = static_cast<uint8_t>(120.0f * t);
        ctx.fill.SetColor(0, 0, 0, alpha);
        ctx.fill.Rectangle(abs.x, abs.y, abs.w, abs.h, true);
    }

    // Drawer offset
    float drawerX;
    if (side_ == Left) drawerX = abs.x + (t - 1.0f) * drawerW; // slides from left
    else
        drawerX = abs.x + abs.w - t * drawerW; // slides from right

    Rect drawerRect = { drawerX, abs.y, drawerW, abs.h };
    ctx.pushClip(drawerRect);

    // Draw panel background
    const auto& theme = Theme::instance();
    ctx.fill.SetColor(theme.drawerBg.r, theme.drawerBg.g, theme.drawerBg.b, theme.drawerBg.a);
    ctx.fill.Rectangle(drawerRect.x, drawerRect.y, drawerRect.w, drawerRect.h, true);

    // Draw content child offset
    if (!children_.empty())
    {
        Widget* content = children_[0];
        // Temporarily shift child for painting
        float savedX = content->rect().x;
        content->setRect({ drawerX - abs.x, 0, drawerW, abs.h });
        content->paint(ctx);
        content->setRect({ savedX, 0, drawerW, abs.h });
    }

    // Right/left border line
    ctx.line.SetColor(theme.drawerBorder.r, theme.drawerBorder.g, theme.drawerBorder.b,
            theme.drawerBorder.a);
    if (side_ == Left)
        ctx.line.Line2D(drawerRect.x + drawerRect.w, drawerRect.y, drawerRect.x + drawerRect.w,
                drawerRect.y + drawerRect.h);
    else
        ctx.line.Line2D(drawerRect.x, drawerRect.y, drawerRect.x, drawerRect.y + drawerRect.h);

    ctx.popClip();
}

void SlidePanel::onMousePress(MouseEvent& e)
{
    if (animProgress_ <= 0.0f) return; // fully closed, ignore

    Rect abs = absoluteRect();
    const float drawerW = std::max(1.0f, std::min(panelWidth_, abs.w));
    float t = applyEasing(easeType_, animProgress_);

    // Compute drawer rect in screen coords
    float drawerX;
    if (side_ == Left) drawerX = abs.x + (t - 1.0f) * drawerW;
    else
        drawerX = abs.x + abs.w - t * drawerW;

    Rect drawerRect = { drawerX, abs.y, drawerW, abs.h };

    // If click is outside drawer, close it
    if (e.x < drawerRect.x || e.x > drawerRect.x + drawerRect.w || e.y < drawerRect.y ||
            e.y > drawerRect.y + drawerRect.h)
    {
        close();
        e.consumed = true;
        return;
    }

    // Otherwise bubble to children normally
}
