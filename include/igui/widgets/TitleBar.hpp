#pragma once

#include "Signal.hpp"
#include "Widget.hpp"

// ═════════════════════════════════════════════════════════════════════════════
//  TitleBar — the bar of a window that draws its own: widgets on the left, in
//  the middle and on the right, the title, and the buttons that minimize,
//  maximize and close.
//
//      auto* bar = root->createChild<TitleBar>("capture.mcap");
//      bar->leading()->createChild<ToolBar>();
//      bar->trailing()->createChild<ToolBar>();
//      app.setTitleBar(bar);              // ig::zen::App: the window is dragged by it
//
//  Without ig::zen::App the host asks isDragArea() where a press drags the
//  window, tells the state (setMaximized, setActive) and connects the signals.
// ═════════════════════════════════════════════════════════════════════════════

namespace ig
{
namespace retained
{

class TitleBar : public Widget
{
public:
    IG_WIDGET_CLASS(TitleBar, Widget);

    enum class Button
    {
        None,
        Minimize,
        Maximize, // or restore, when the window is maximized
        Close
    };
    enum class ButtonStyle
    {
        Round, // a disc round each sign
        Flat   // the whole height of the bar, the last one in the corner
    };

    explicit TitleBar(const String& title = "");

    /// @brief The rows for the application's widgets. What is left between them drags the window, as do the labels in them.
    ///        The middle one is centred in the bar and stands in for the title while it has a visible child. In a narrow
    ///        window the left one is cut first, then the right one; the window buttons stay.
    BoxLayout* leading() const
    {
        return leading_;
    }
    BoxLayout* center() const
    {
        return center_;
    }
    BoxLayout* trailing() const
    {
        return trailing_;
    }

    void setTitle(const String& title);
    const String& title() const
    {
        return title_;
    }

    /// @brief The height sizeHint() asks for (default 38).
    void setBarHeight(float h);
    float barHeight() const
    {
        return barHeight_;
    }

    // ── Window buttons ────────────────────────────────────────────────────
    void setButtonStyle(ButtonStyle s);
    ButtonStyle buttonStyle() const
    {
        return style_;
    }
    /// @brief Show or leave out one of the buttons (all three are shown at first).
    void setButtonVisible(Button b, bool visible);
    bool isButtonVisible(Button b) const;
    /// @brief The rectangle of a button in window coordinates; false when it is not shown.
    bool buttonRect(Button b, Rect& out) const;
    /// @brief The button under a point in window coordinates.
    Button buttonAt(float x, float y) const;

    // ── State of the window ───────────────────────────────────────────────
    void setMaximized(bool m);
    bool isMaximized() const
    {
        return maximized_;
    }
    /// @brief False dims the title: another window has the focus.
    void setActive(bool a);
    bool isActive() const
    {
        return active_;
    }

    /// @brief Whether a press at this point of the window drags it: the bar is there, with nothing over it (a menu, a
    ///        floating window) and no button or widget of its own.
    bool isDragArea(float x, float y) const;

    // ── Signals ───────────────────────────────────────────────────────────
    Signal<> minimizeClicked;
    Signal<> maximizeClicked;
    Signal<> closeClicked;

    void layout() override;
    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseLeave() override;

private:
    float buttonsWidth() const;
    Rect centerRoom() const; // between the two rows, in the bar's own coordinates
    void paintButton(PaintContext& ctx, Button b, const Rect& r) const;

    BoxLayout* leading_ = nullptr;
    BoxLayout* center_ = nullptr;
    BoxLayout* trailing_ = nullptr;
    String title_;
    float barHeight_ = 38.0f;
    ButtonStyle style_ = ButtonStyle::Round;
    bool shown_[3] = { true, true, true };
    bool maximized_ = false;
    bool active_ = true;
    Button hover_ = Button::None;
    Button press_ = Button::None;
};

} // namespace retained
} // namespace ig
