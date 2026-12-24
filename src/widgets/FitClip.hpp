#pragma once
// A clip to a widget's rectangle, only while the widget is smaller than what it draws: a clip is a draw command of its
// own, and a widget with the room it asks for paints inside its rectangle without one.

#include "Widget.hpp"

namespace ig
{
namespace retained
{

class FitClip
{
public:
    FitClip(PaintContext& ctx, const Rect& rect, float needW, float needH)
            : ctx_(ctx),
              on_(rect.w < needW || rect.h < needH)
    {
        if (on_) ctx_.pushClip(rect);
    }
    ~FitClip()
    {
        if (on_) ctx_.popClip();
    }
    FitClip(const FitClip&) = delete;
    FitClip& operator=(const FitClip&) = delete;

private:
    PaintContext& ctx_;
    bool on_;
};

} // namespace retained
} // namespace ig
