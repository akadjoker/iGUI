#pragma once

#include "Signal.hpp"
#include "Widget.hpp"

// ═════════════════════════════════════════════════════════════════════════════
//  RangeSlider — two handles on one track: the part of a range that is taken
//  (a time window, the levels of an image, a price filter)
//
//      auto* window = panel->createChild<RangeSlider>(0.0f, 60.0f);
//      window->setValues(10.0f, 25.0f);
//      window->rangeChanged.connect([](double low, double high) { ... });
//      window->rangeCommitted.connect([](double low, double high) { ... }); // the drag ended
//
//  The values are doubles: hours in seconds, or a Unix time, keep their parts of a second.
//  Dragging between the handles moves both. With the focus, the arrows move the
//  handle used last by a step, Home and End take it to its limit.
// ═════════════════════════════════════════════════════════════════════════════

namespace ig
{
namespace retained
{

class RangeSlider : public Widget
{
public:
    IG_WIDGET_CLASS(RangeSlider, Widget);

    /// @brief A part of the track in a colour, behind the handles: a moment when end is start.
    struct Mark
    {
        double start = 0.0;
        double end = 0.0;
        Color color;
    };

    explicit RangeSlider(double minimum = 0.0, double maximum = 1.0);

    /// @brief The limits (either order); the values are kept inside them.
    void setRange(double minimum, double maximum);
    double minValue() const
    {
        return min_;
    }
    double maxValue() const
    {
        return max_;
    }

    /// @brief Both values, either order. rangeChanged is emitted when one of them really changes.
    void setValues(double low, double high);
    double low() const
    {
        return low_;
    }
    double high() const
    {
        return high_;
    }

    /// @brief The values snap to multiples of this from the minimum; 0 (default) for none.
    void setStep(double step);
    double step() const
    {
        return step_;
    }
    /// @brief The least distance between the two values (default 0).
    void setMinSpan(double span);
    double minSpan() const
    {
        return minSpan_;
    }

    /// @brief The middle of a handle in window coordinates (0 the low one, 1 the high one).
    float handleX(int handle) const;

    /// @brief What is drawn on the track: events, chapters, the parts with data. Those that are no number are left out.
    void setMarks(const ct::Vector<Mark>& marks);
    const ct::Vector<Mark>& marks() const
    {
        return marks_;
    }
    bool isDragging() const
    {
        return drag_ != None;
    }

    /// @brief A value changed, also while it is dragged.
    Signal<double, double> rangeChanged;
    /// @brief The person is done with a change: the button went up, or a key moved a handle.
    Signal<double, double> rangeCommitted;

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseLeave() override;
    void onKeyPress(KeyEvent& e) override;

private:
    enum Part
    {
        None = -1,
        Low = 0,
        High = 1,
        Both = 2
    };
    double snap(double v) const;
    double valueAt(float x) const; // x in window coordinates
    Part partAt(float x) const;
    void moveHandle(int handle, double value); // (emits)
    void apply(double low, double high);        // (emits)

    double min_, max_, low_, high_;
    double step_ = 0.0;
    double minSpan_ = 0.0;
    Part drag_ = None;
    Part hover_ = None;
    ct::Vector<Mark> marks_;
    double pressLow_ = 0.0, pressHigh_ = 0.0; // the values when the drag began
    int last_ = Low;        // the handle the keys move
    float grab_ = 0.0f;     // from the pointer to the middle of the handle, or to the low one
    double dragSpan_ = 0.0; // high - low while both move
};

} // namespace retained
} // namespace ig
