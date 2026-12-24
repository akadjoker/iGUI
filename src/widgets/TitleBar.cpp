#include "pch.hpp"
#include "TitleBar.hpp"
#include "BasicWidgets.hpp"
#include "FitClip.hpp"
#include "Theme.hpp"
#include "WidgetApp.hpp"

namespace ig
{
namespace retained
{

namespace
{
constexpr float kRound = 24.0f;    // the disc of a round button
constexpr float kRoundGap = 12.0f; // between two of them, and after the last
constexpr float kFlat = 46.0f;     // the width of a flat button
constexpr float kSign = 5.0f;      // half the size of the sign
const Color kCloseHover(196, 43, 28, 255);

int indexOf(TitleBar::Button b)
{
    return static_cast<int>(b) - 1;
}

bool hasVisibleChild(const Widget* w)
{
    for (const Widget* c: w->children())
        if (c->isVisible()) return true;
    return false;
}
} // namespace

TitleBar::TitleBar(const String& title)
        : title_(title)
{
    leading_ = createChild<BoxLayout>(LayoutDir::Horizontal);
    center_ = createChild<BoxLayout>(LayoutDir::Horizontal);
    trailing_ = createChild<BoxLayout>(LayoutDir::Horizontal);
}

void TitleBar::setTitle(const String& title)
{
    if (title_ == title) return;
    title_ = title;
    markDirty();
}

void TitleBar::setBarHeight(float h)
{
    h = Math::sane(h, barHeight_, 16.0f, 400.0f);
    if (barHeight_ == h) return;
    barHeight_ = h;
    markDirty();
    invalidateLayout();
}

void TitleBar::setButtonStyle(ButtonStyle s)
{
    if (style_ == s) return;
    style_ = s;
    markDirty();
    invalidateLayout();
}

void TitleBar::setButtonVisible(Button b, bool visible)
{
    if (b == Button::None || shown_[indexOf(b)] == visible) return;
    shown_[indexOf(b)] = visible;
    if (hover_ == b) hover_ = Button::None;
    if (press_ == b) press_ = Button::None;
    markDirty();
    invalidateLayout();
}

bool TitleBar::isButtonVisible(Button b) const
{
    return b != Button::None && shown_[indexOf(b)];
}

void TitleBar::setMaximized(bool m)
{
    if (maximized_ == m) return;
    maximized_ = m;
    markDirty();
}

void TitleBar::setActive(bool a)
{
    if (active_ == a) return;
    active_ = a;
    markDirty();
}

float TitleBar::buttonsWidth() const
{
    const int n = shown_[0] + shown_[1] + shown_[2];
    if (n == 0) return 0.0f;
    return static_cast<float>(n) * (style_ == ButtonStyle::Flat ? kFlat : kRound + kRoundGap);
}

bool TitleBar::buttonRect(Button b, Rect& out) const
{
    if (!isButtonVisible(b)) return false;
    int after = 0; // the buttons on its right
    for (int i = indexOf(b) + 1; i < 3; ++i) after += shown_[i];
    const Rect abs = absoluteRect();
    if (style_ == ButtonStyle::Flat)
        out = { abs.x + abs.w - kFlat * static_cast<float>(after + 1), abs.y, kFlat, abs.h };
    else
        out = { abs.x + abs.w - (kRound + kRoundGap) * static_cast<float>(after + 1), abs.y + (abs.h - kRound) * 0.5f, kRound,
            kRound };
    return true;
}

TitleBar::Button TitleBar::buttonAt(float x, float y) const
{
    if (!absoluteRect().contains(x, y)) return Button::None;
    for (Button b: { Button::Minimize, Button::Maximize, Button::Close })
    {
        Rect r;
        if (buttonRect(b, r) && r.contains(x, y)) return b;
    }
    return Button::None;
}

bool TitleBar::isDragArea(float x, float y) const
{
    const Widget* top = WidgetApp::instance().widgetAt(x, y);
    if (top == this) return buttonAt(x, y) == Button::None;
    if (widget_cast<Label>(top)) top = top->parent();
    return top && (top == leading_ || top == center_ || top == trailing_);
}

Widget::Vec2f TitleBar::sizeHint() const
{
    return { buttonsWidth() + leading_->sizeHint().x + trailing_->sizeHint().x, barHeight_ };
}

Rect TitleBar::centerRoom() const
{
    const float from = hasVisibleChild(leading_) ? leading_->rect().right() : 8.0f;
    const float to = hasVisibleChild(trailing_) ? trailing_->rect().x : rect_.w - buttonsWidth() - 8.0f;
    return { from, 0.0f, Math::max2(0.0f, to - from), rect_.h };
}

void TitleBar::layout()
{
    const float room = Math::max2(0.0f, rect_.w - buttonsWidth());
    const float right = hasVisibleChild(trailing_) ? Math::min2(trailing_->sizeHint().x, room) : 0.0f;
    const float left = hasVisibleChild(leading_) ? Math::min2(leading_->sizeHint().x, room - right) : 0.0f;
    leading_->setRect({ 0.0f, 0.0f, left, rect_.h });
    trailing_->setRect({ room - right, 0.0f, right, rect_.h });

    const Rect between = centerRoom();
    const float w = hasVisibleChild(center_) ? Math::min2(center_->sizeHint().x, between.w) : 0.0f;
    const float x = Math::clamp((rect_.w - w) * 0.5f, between.x, between.x + between.w - w);
    center_->setRect({ x, 0.0f, w, rect_.h });

    for (Widget* row: { static_cast<Widget*>(leading_), static_cast<Widget*>(center_), static_cast<Widget*>(trailing_) })
        row->layout();
}

void TitleBar::paintButton(PaintContext& ctx, Button b, const Rect& r) const
{
    const Theme& t = Theme::instance();
    const bool over = hover_ == b && isEnabledInTree();
    const bool down = over && press_ == b;
    const bool red = over && b == Button::Close;
    Color back = down ? t.buttonPressed : over ? t.buttonHover : t.menuBarItemHover;
    if (red) back = kCloseHover;
    if (red && down) back.a = 190;
    ctx.fill.SetColor(back.r, back.g, back.b, back.a);
    const float cx = floorf(r.x + r.w * 0.5f), cy = floorf(r.y + r.h * 0.5f);
    if (style_ == ButtonStyle::Round) ctx.fill.Circle(cx, cy, r.w * 0.5f, true);
    else if (over)
        ctx.fillRect(r.x, r.y, r.w, r.h);

    const Color sign = red ? Color(255, 255, 255, 255) : active_ ? t.textColor : t.textDisabled;
    ctx.line.SetColor(sign.r, sign.g, sign.b, sign.a);
    switch (b)
    {
        case Button::Minimize:
            ctx.line.Line2D(cx - kSign, cy + 2.0f, cx + kSign, cy + 2.0f);
            break;
        case Button::Maximize:
            if (maximized_)
            {
                ctx.line.Rectangle(cx - kSign, cy - kSign + 3.0f, kSign * 2.0f - 3.0f, kSign * 2.0f - 3.0f, false);
                ctx.line.Line2D(cx - kSign + 3.0f, cy - kSign, cx + kSign, cy - kSign);
                ctx.line.Line2D(cx + kSign, cy - kSign, cx + kSign, cy + kSign - 3.0f);
            }
            else
                ctx.line.Rectangle(cx - kSign, cy - kSign, kSign * 2.0f, kSign * 2.0f, false);
            break;
        case Button::Close:
            ctx.line.Line2D(cx - kSign, cy - kSign, cx + kSign, cy + kSign);
            ctx.line.Line2D(cx - kSign, cy + kSign, cx + kSign, cy - kSign);
            break;
        case Button::None:
            break;
    }
}

void TitleBar::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;
    FitClip fit(ctx, abs, buttonsWidth(), Math::max2(kRound, ctx.font.GetFontSize()));

    const Theme& t = Theme::instance();
    ctx.fill.SetColor(t.menuBarBg.r, t.menuBarBg.g, t.menuBarBg.b, t.menuBarBg.a);
    ctx.fillRect(abs.x, abs.y, abs.w, abs.h);

    if (!title_.empty() && !hasVisibleChild(center_))
    {
        const Rect between = centerRoom();
        const float w = ctx.font.GetTextWidth(title_.c_str());
        // Centred in the window; beside its middle when a row reaches there, cut when it does not fit.
        const float x = Math::clamp((abs.w - w) * 0.5f, between.x, Math::max2(between.x, between.x + between.w - w));
        ctx.font.SetColor(active_ ? t.textColor : t.textDisabled);
        const bool cut = w > between.w;
        if (cut) ctx.pushClip({ abs.x + between.x, abs.y, between.w, abs.h });
        ctx.font.Print(title_.c_str(), abs.x + floorf(x),
                abs.y + floorf((abs.h - ctx.font.GetFontSize()) * 0.5f) + ctx.font.GetAscender());
        if (cut) ctx.popClip();
    }

    for (Button b: { Button::Minimize, Button::Maximize, Button::Close })
    {
        Rect r;
        if (buttonRect(b, r)) paintButton(ctx, b, r);
    }

    for (Widget* row: { static_cast<Widget*>(leading_), static_cast<Widget*>(center_), static_cast<Widget*>(trailing_) })
    {
        if (!row->isVisible() || row->rect().w <= 0.0f) continue;
        FitClip cut(ctx, row->absoluteRect(), row->sizeHint().x, row->sizeHint().y);
        row->paint(ctx);
    }
    clearDirty();
}

void TitleBar::onMouseMove(MouseEvent& e)
{
    const Button at = buttonAt(e.x, e.y);
    if (at != hover_)
    {
        hover_ = at;
        markDirty();
    }
    Widget::onMouseMove(e);
}

void TitleBar::onMouseLeave()
{
    if (hover_ != Button::None)
    {
        hover_ = Button::None;
        markDirty();
    }
    Widget::onMouseLeave();
}

void TitleBar::onMousePress(MouseEvent& e)
{
    if (e.button == 0 && isEnabledInTree())
    {
        press_ = hover_ = buttonAt(e.x, e.y);
        if (press_ != Button::None)
        {
            e.consumed = true;
            markDirty();
            return;
        }
    }
    Widget::onMousePress(e);
}

void TitleBar::onMouseRelease(MouseEvent& e)
{
    if (e.button != 0 || press_ == Button::None)
    {
        Widget::onMouseRelease(e);
        return;
    }
    const Button clicked = buttonAt(e.x, e.y) == press_ && isEnabledInTree() ? press_ : Button::None;
    press_ = Button::None;
    e.consumed = true;
    markDirty();
    // (last: a handler may close the window and delete the bar)
    if (clicked == Button::Minimize) minimizeClicked.emit();
    else if (clicked == Button::Maximize)
        maximizeClicked.emit();
    else if (clicked == Button::Close)
        closeClicked.emit();
}

} // namespace retained
} // namespace ig
