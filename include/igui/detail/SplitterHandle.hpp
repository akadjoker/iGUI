#pragma once

#include <igui/Math.hpp>

namespace ig
{
namespace detail
{

enum class SplitterPart
{
    None,
    Handle,
    Grip
};

struct SplitterHandle
{
    Rect rect;
    bool vertical;

    Vec2 center() const
    {
        return {rect.x + rect.w * 0.5f, rect.y + rect.h * 0.5f};
    }

    float length() const
    {
        return vertical ? rect.h : rect.w;
    }

    SplitterPart hit(float x, float y, bool hasGrip = true) const
    {
        if (!rect.contains(x, y)) return SplitterPart::None;
        const Vec2 middle = center();
        const float distance = vertical ? y - middle.y : x - middle.x;
        return hasGrip && distance >= -10.0f && distance <= 10.0f ? SplitterPart::Grip
                                                               : SplitterPart::Handle;
    }

    template<typename Dot>
    void drawGrip(Dot dot) const
    {
        const float size = vertical ? rect.w : rect.h;
        if (!(size > 0.0f && length() > 0.0f)) return;
        const float radius = clamp(size * 0.32f, 0.0f, clamp(length() / 10.0f, 0.0f, 1.6f));
        const float spacing = clamp(length() * 0.3f, 0.0f, 5.0f);
        const Vec2 middle = center();
        for (int i = -1; i <= 1; ++i)
            dot(Vec2(middle.x + (vertical ? 0.0f : i * spacing),
                        middle.y + (vertical ? i * spacing : 0.0f)), radius);
    }
};

inline SplitterHandle splitterHandle(const Rect& area, float first, float thickness, bool vertical)
{
    return {vertical ? Rect(area.x + first, area.y, thickness, area.h)
                     : Rect(area.x, area.y + first, area.w, thickness), vertical};
}

inline int splitterDragCollapse(float first, float total, float minFirst, float minSecond,
        bool firstCollapsible, bool secondCollapsible)
{
    if (firstCollapsible && first < minFirst * 0.5f) return 0;
    if (secondCollapsible && total - first < minSecond * 0.5f) return 1;
    return -1;
}

constexpr float splitterKeyStep = 8.0f;

struct SplitterGesture
{
    Vec2 press;
    float start = 0.0f;
    bool moved = false;
    bool click = false;
    bool lastClickToggled = false;

    void begin(const Vec2& point, float position, SplitterPart part, bool collapsed, bool doubled)
    {
        press = point;
        start = position;
        moved = false;
        click = (part == SplitterPart::Grip || collapsed || doubled) &&
                !(doubled && lastClickToggled);
        lastClickToggled = false;
    }

    float move(const Vec2& point, bool vertical)
    {
        moved = moved || point.x != press.x || point.y != press.y;
        return start + (vertical ? point.x - press.x : point.y - press.y);
    }

    bool release(const Vec2& point)
    {
        lastClickToggled = click && !moved && point.x == press.x && point.y == press.y;
        return lastClickToggled;
    }
};

struct SplitterTween
{
    float from = 0.0f;
    double start = 0.0;
    bool active = false;

    bool running(double now, float seconds) const
    {
        return active && seconds > 0.0f && now - start < seconds;
    }

    float position(float target, double now, float seconds) const
    {
        if (!running(now, seconds)) return target;
        const float t = clamp(static_cast<float>((now - start) / seconds), 0.0f, 1.0f);
        return from + (target - from) * (t * t * (3.0f - 2.0f * t));
    }

    void begin(float position, double now)
    {
        from = position;
        start = now;
        active = true;
    }
};

} // namespace detail
} // namespace ig
