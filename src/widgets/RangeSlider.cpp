#include "pch.hpp"
#include "RangeSlider.hpp"
#include "FitClip.hpp"
#include "Theme.hpp"
#include "WidgetApp.hpp"

namespace ig
{
namespace retained
{

namespace
{
constexpr float kRadius = 7.0f;

bool finite(double v)
{
    return fabs(v) <= 1.7e308;
}

double inside(double v, double lo, double hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}
}

RangeSlider::RangeSlider(double minimum, double maximum)
        : min_(0.0),
          max_(1.0),
          low_(0.0),
          high_(1.0)
{
    acceptsFocus_ = true;
    setRange(minimum, maximum);
    low_ = min_;
    high_ = max_;
}

double RangeSlider::snap(double v) const
{
    if (step_ > 0.0) v = min_ + floor((v - min_) / step_ + 0.5) * step_;
    return finite(v) ? inside(v, min_, max_) : min_;
}

void RangeSlider::setRange(double minimum, double maximum)
{
    if (!finite(minimum) || !finite(maximum) || !finite(maximum - minimum)) return;
    if (minimum > maximum)
    {
        const double held = minimum;
        minimum = maximum;
        maximum = held;
    }
    if (min_ == minimum && max_ == maximum) return;
    min_ = minimum;
    max_ = maximum;
    minSpan_ = inside(minSpan_, 0.0, max_ - min_);
    markDirty();
    apply(low_, high_);
}

void RangeSlider::setStep(double step)
{
    step_ = step > 0.0 && finite(step) ? step : 0.0;
    apply(low_, high_);
}

void RangeSlider::setMinSpan(double span)
{
    if (!finite(span)) return;
    minSpan_ = inside(span, 0.0, max_ - min_);
    apply(low_, high_);
}

void RangeSlider::setValues(double low, double high)
{
    if (low != low || high != high) return; // NaN
    if (low > high)
    {
        const double held = low;
        low = high;
        high = held;
    }
    apply(low, high);
}

void RangeSlider::apply(double low, double high)
{
    low = snap(low);
    high = snap(high);
    if (high - low < minSpan_)
    {
        high = inside(low + minSpan_, min_, max_);
        low = inside(high - minSpan_, min_, low);
    }
    if (low == low_ && high == high_) return;
    low_ = low;
    high_ = high;
    markDirty();
    rangeChanged.emit(low, high); // (last: a handler may delete the slider)
}

void RangeSlider::moveHandle(int handle, double value)
{
    value = snap(value);
    if (handle == Low) apply(inside(value, min_, inside(high_ - minSpan_, min_, max_)), high_);
    else
        apply(low_, inside(value, inside(low_ + minSpan_, min_, max_), max_));
}

void RangeSlider::setMarks(const ct::Vector<Mark>& marks)
{
    marks_.clear();
    for (const Mark& m: marks)
        if (finite(m.start) && finite(m.end)) marks_.push_back(m.end < m.start ? Mark{ m.end, m.start, m.color } : m);
    markDirty();
}

float RangeSlider::handleX(int handle) const
{
    const Rect abs = absoluteRect();
    const float inset = Math::min2(kRadius, abs.w * 0.5f);
    const double ratio = max_ > min_ ? ((handle == Low ? low_ : high_) - min_) / (max_ - min_) : (handle == Low ? 0.0 : 1.0);
    return abs.x + inset + (abs.w - inset * 2.0f) * static_cast<float>(ratio);
}

double RangeSlider::valueAt(float x) const
{
    const Rect abs = absoluteRect();
    const float inset = Math::min2(kRadius, abs.w * 0.5f);
    const float length = abs.w - inset * 2.0f;
    if (length <= 0.0f) return min_;
    return min_ + (max_ - min_) * static_cast<double>(Math::clamp((x - abs.x - inset) / length, 0.0f, 1.0f));
}

RangeSlider::Part RangeSlider::partAt(float x) const
{
    const float a = handleX(Low), b = handleX(High);
    const bool onLow = fabsf(x - a) <= kRadius + 1.0f, onHigh = fabsf(x - b) <= kRadius + 1.0f;
    if (onLow && onHigh)
    {
        // One over the other: the side of the pointer, and where one of them cannot go the other.
        if (low_ == high_ && high_ >= max_) return Low;
        if (low_ == high_ && low_ <= min_) return High;
        return x < (a + b) * 0.5f ? Low : High;
    }
    if (onLow) return Low;
    if (onHigh) return High;
    if (x > a && x < b) return Both;
    return x <= a ? Low : High;
}

Widget::Vec2f RangeSlider::sizeHint() const
{
    return { 160.0f, 24.0f };
}

void RangeSlider::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;
    FitClip fit(ctx, abs, kRadius * 2.0f, kRadius * 2.0f);

    const Theme& t = Theme::instance();
    const bool on = isEnabledInTree();
    const float y = abs.y + abs.h * 0.5f, a = handleX(Low), b = handleX(High);
    ctx.fill.SetColor(focused_ ? t.sliderTrackFocused : hovered_ ? t.sliderTrackHover : t.sliderTrack);
    ctx.fill.RoundedRectangle(abs.x, y - 2.0f, abs.w, 4.0f, 2.0f, 4, true);
    for (const Mark& m: marks_)
    {
        if (max_ <= min_ || m.end < min_ || m.start > max_) continue;
        const float inset = Math::min2(kRadius, abs.w * 0.5f), length = abs.w - inset * 2.0f;
        const float from = abs.x + inset + length * static_cast<float>((inside(m.start, min_, max_) - min_) / (max_ - min_));
        const float to = abs.x + inset + length * static_cast<float>((inside(m.end, min_, max_) - min_) / (max_ - min_));
        ctx.fill.SetColor(m.color);
        ctx.fillRect(from, y - 6.0f, Math::max2(2.0f, to - from), 12.0f);
    }
    ctx.fill.SetColor(!on ? t.textDisabled : hover_ == Both || drag_ == Both ? t.sliderFillHover : t.sliderFill);
    ctx.fillRect(a, y - 2.0f, b - a, 4.0f);
    for (int i = 0; i < 2; ++i)
    {
        const int handle = last_ == Low ? 1 - i : i; // the one used last on top
        ctx.fill.SetColor(!on ? t.textDisabled : drag_ == handle ? t.sliderThumbPressed : hover_ == handle ? t.sliderThumbHover : t.sliderThumb);
        ctx.fillCircle(handle == Low ? a : b, y, kRadius);
    }
    if (focused_)
    {
        ctx.line.SetColor(t.focusColor.r, t.focusColor.g, t.focusColor.b, t.focusColor.a);
        ctx.line.Circle(last_ == Low ? a : b, y, kRadius, false);
    }
    clearDirty();
}

void RangeSlider::onMousePress(MouseEvent& e)
{
    if (e.button != 0 || !isEnabledInTree())
    {
        Widget::onMousePress(e);
        return;
    }
    e.consumed = true;
    drag_ = hover_ = partAt(e.x);
    pressLow_ = low_;
    pressHigh_ = high_;
    markDirty();
    if (drag_ == Both)
    {
        grab_ = e.x - handleX(Low);
        dragSpan_ = high_ - low_;
        return;
    }
    last_ = drag_;
    grab_ = e.x - handleX(drag_);
    if (fabsf(grab_) <= kRadius + 1.0f) return;
    grab_ = 0.0f; // on the track beside the handle: the handle comes to the pointer
    moveHandle(drag_, valueAt(e.x));
}

void RangeSlider::onMouseMove(MouseEvent& e)
{
    if (drag_ == None)
    {
        const Part at = partAt(e.x);
        if (at != hover_)
        {
            hover_ = at;
            markDirty();
        }
        Widget::onMouseMove(e);
        return;
    }
    e.consumed = true;
    if (drag_ != Both)
    {
        moveHandle(drag_, valueAt(e.x - grab_));
        return;
    }
    const double low = inside(snap(valueAt(e.x - grab_)), min_, inside(max_ - dragSpan_, min_, max_));
    apply(low, low + dragSpan_);
}

void RangeSlider::onMouseRelease(MouseEvent& e)
{
    if (drag_ == None || e.button != 0)
    {
        Widget::onMouseRelease(e);
        return;
    }
    drag_ = None;
    e.consumed = true;
    markDirty();
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    Widget::onMouseRelease(e);
    if (!app.hasGone(this, seen) && (low_ != pressLow_ || high_ != pressHigh_)) rangeCommitted.emit(low_, high_);
}

void RangeSlider::onMouseLeave()
{
    if (hover_ != None)
    {
        hover_ = None;
        markDirty();
    }
    Widget::onMouseLeave();
}

void RangeSlider::onKeyPress(KeyEvent& e)
{
    if (!isEnabledInTree() || e.ctrl || e.alt || e.super)
    {
        Widget::onKeyPress(e);
        return;
    }
    const double step = step_ > 0.0 ? step_ : (max_ - min_) * 0.01;
    const double at = last_ == Low ? low_ : high_;
    double to = at;
    switch (e.key)
    {
        case Key::Left:
        case Key::Down:
            to = at - step;
            break;
        case Key::Right:
        case Key::Up:
            to = at + step;
            break;
        case Key::PageDown:
            to = at - step * 10.0;
            break;
        case Key::PageUp:
            to = at + step * 10.0;
            break;
        case Key::Home:
            to = min_;
            break;
        case Key::End:
            to = max_;
            break;
        default:
            Widget::onKeyPress(e);
            return;
    }
    e.consumed = true;
    if (drag_ != None) return;
    const double low = low_, high = high_;
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    moveHandle(last_, to);
    if (!app.hasGone(this, seen) && (low_ != low || high_ != high)) rangeCommitted.emit(low_, high_);
}

} // namespace retained
} // namespace ig
