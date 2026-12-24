#pragma once

#include "Widget.hpp"

namespace ig
{
namespace retained
{

// ═════════════════════════════════════════════════════════════════════════════
//  BusyIndicator — a ring of dots that turns while something of unknown length
//  goes on (a ProgressBar is for a length that is known). It asks for frames
//  only while it runs and is on screen; stopped, it draws nothing and keeps its place.
// ═════════════════════════════════════════════════════════════════════════════

class BusyIndicator : public Widget
{
public:
    IG_WIDGET_CLASS(BusyIndicator, Widget);

    explicit BusyIndicator(float size = 24.0f);

    void setRunning(bool on);
    bool isRunning() const
    {
        return running_;
    }
    /// @brief The size sizeHint() asks for; the ring is as big as the rectangle allows.
    void setIndicatorSize(float size);
    float indicatorSize() const
    {
        return size_;
    }

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;

private:
    float size_;
    bool running_ = true;
};

} // namespace retained
} // namespace ig
