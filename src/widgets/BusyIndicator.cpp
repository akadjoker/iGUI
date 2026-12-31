#include "pch.hpp"
#include "BusyIndicator.hpp"
#include "Theme.hpp"
#include "WidgetApp.hpp"

namespace ig
{
namespace retained
{

namespace
{
constexpr int kDots = 10;
constexpr float kStep = 0.09f; // seconds a dot leads
}

BusyIndicator::BusyIndicator(float size)
        : size_(Math::sane(size, 24.0f, 8.0f, 512.0f))
{
}

void BusyIndicator::setRunning(bool on)
{
    if (running_ == on) return;
    running_ = on;
    markDirty();
}

void BusyIndicator::setIndicatorSize(float size)
{
    size = Math::sane(size, size_, 8.0f, 512.0f);
    if (size_ == size) return;
    size_ = size;
    markDirty();
    invalidateLayout();
}

Widget::Vec2f BusyIndicator::sizeHint() const
{
    return { size_, size_ };
}

void BusyIndicator::paint(PaintContext& ctx)
{
    if (!visible_) return;
    clearDirty();
    const Rect abs = absoluteRect();
    const float side = Math::min2(abs.w, abs.h);
    if (!running_ || side < 4.0f || ctx.isClipped(abs)) return;

    WidgetApp& app = WidgetApp::instance();
    const double steps = app.clockSeconds() / static_cast<double>(kStep);
    const int head = static_cast<int>(fmod(steps, static_cast<double>(kDots)));
    const float dot = Math::max2(1.0f, side * 0.075f), ring = side * 0.5f - dot;
    const Color c = isEnabledInTree() ? Theme::instance().focusColor : Theme::instance().textDisabled;
    for (int i = 0; i < kDots; ++i)
    {
        const int behind = (head - i + kDots) % kDots;
        const float angle = Math::TwoPi * static_cast<float>(i) / static_cast<float>(kDots) - Math::HalfPi;
        ctx.fill.SetColor(c.r, c.g, c.b, static_cast<uint8_t>(255 - behind * 22));
        ctx.fillCircle(abs.x + abs.w * 0.5f + cosf(angle) * ring, abs.y + abs.h * 0.5f + sinf(angle) * ring, dot);
    }
    app.requestFrameIn(kStep * static_cast<float>(1.0 - (steps - floor(steps))) + 0.001f);
}

} // namespace retained
} // namespace ig
