#pragma once

#include "Signal.hpp"
#include "Theme.hpp"
#include "Widget.hpp"
#include <ct/function.hpp>
#include <ct/vector.hpp>
#include <igui/widgets/String.hpp>

// ═════════════════════════════════════════════════════════════════════════════
//  ScrollBar
//
//  Thin bar (horizontal or vertical) for navigating a virtual range.
//  The thumb size is proportional to viewSize / contentSize.
//  Emits scrolled(value) when the user drags or clicks in the track.
// ═════════════════════════════════════════════════════════════════════════════

namespace ig
{
namespace retained
{
enum class ScrollBarOrientation
{
    Horizontal,
    Vertical
};

class ScrollBar : public Widget
{
public:
    IG_WIDGET_CLASS(ScrollBar, Widget);

    explicit ScrollBar(ScrollBarOrientation orientation = ScrollBarOrientation::Vertical);
    /// @brief Whether the bar is vertical or horizontal.
    ScrollBarOrientation orientation() const
    {
        return orientation_;
    }

    /// @brief Set the total content size.
    void setContentSize(float cs)
    {
        const float before = scrollValue_;
        const bool changed = contentSize_ != cs;
        contentSize_ = cs;
        clampScroll();
        if (changed || scrollValue_ != before) markDirty(); // (what asks for a frame: setting what the bar already has asks for none)
    }
    /// @brief Set the visible viewport size.
    void setViewSize(float vs)
    {
        const float before = scrollValue_;
        const bool changed = viewSize_ != vs;
        viewSize_ = vs;
        clampScroll();
        if (changed || scrollValue_ != before) markDirty();
    }
    /// @brief Set the scroll position.
    void setValue(float v)
    {
        const float before = scrollValue_;
        scrollValue_ = v;
        clampScroll();
        if (scrollValue_ != before) markDirty();
    }
    /// @brief Get the current scroll position.
    float value() const
    {
        return scrollValue_;
    }
    /// @brief Get the maximum scroll value.
    float maxValue() const
    {
        return max2(0.0f, contentSize_ - viewSize_);
    }
    /// @brief Check if scrolling is needed (content > view).
    bool needed() const
    {
        return neededFor(contentSize_, viewSize_);
    }
    /// @brief Check if a content of @p content needs scrolling in a view of @p view.
    static bool neededFor(float content, float view)
    {
        return content > view + 0.5f;
    }

    Widget::Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;

    /// @brief Emitted when scroll value changes.
    Signal<float> scrolled;

    /// @brief The thickness of a scroll bar, from the theme (Theme::scrollbarWidth, 8 in every preset, kept to 4 to 100,
    ///        NaN gives 8): what the scroll views, the lists, the grids, the timeline, the thumbnail grid, the tree view,
    ///        the console and the text edit all use. An application that draws a bar of its own, or reserves room for one,
    ///        should read this, so that its bars follow the theme with the library's.
    static float thickness();
    /// @brief The colour a scroll bar paints its track in: the theme's panel colour, faint. Widgets that draw a bar of their
    ///        own (TreeView, ConsoleWidget) use this and thumbColor(), so that every bar follows the theme the same way.
    static Color trackColor();
    /// @brief The colour of a scroll bar's thumb: the theme's scrollbarThumb, brighter while @p active (under the pointer or dragged).
    static Color thumbColor(bool active = false);
    /// @brief Deprecated: the thickness the bars had before they followed the theme, always 8. It is no longer what the
    ///        library's bars use (they use thickness(), which is 8 until the theme says otherwise); kept so code that
    ///        reads it still compiles and still gets 8.
    static constexpr float kBarThickness = 8.0f;
    static constexpr float kMinThumbLen = 20.0f;

private:
    void clampScroll();
    Rect thumbRect() const;

    ScrollBarOrientation orientation_;
    float contentSize_ = 100.0f;
    float viewSize_ = 50.0f;
    float scrollValue_ = 0.0f;

    bool dragging_ = false;
    float dragStart_ = 0.0f;
    float dragOrigin_ = 0.0f;
};

// ═════════════════════════════════════════════════════════════════════════════
//  ScrollView
//
//  A clipping container with optional vertical (and/or horizontal) scroll.
//  Usage:
//    auto* sv = parent->createChild<ScrollView>();
//    auto* col = sv->setContent<BoxLayout>(LayoutDir::Vertical);
//    col->createChild<Label>("item");
// ═════════════════════════════════════════════════════════════════════════════

class ScrollView : public Widget
{
public:
    IG_WIDGET_CLASS(ScrollView, Widget);

    ScrollView();

    // Set the single content widget (takes ownership). Returns it for chaining.
    template<typename T, typename... Args>
    T* setContent(Args&&... args)
    {
        auto* w = createChild<T>(std::forward<Args>(args)...);
        contentWidget_ = w;
        return w;
    }

    /// @brief Off: the content is laid out at the width of the view and never scrolls sideways.
    void setHorizontalScroll(bool on);
    /// @brief Set the horizontal scroll offset.
    void setScrollX(float v);
    /// @brief Set the vertical scroll offset.
    void setScrollY(float v);
    /// @brief Get the horizontal scroll offset.
    float scrollX() const
    {
        return scrollX_;
    }
    /// @brief Get the vertical scroll offset.
    float scrollY() const
    {
        return scrollY_;
    }

    // Widget overrides
    Vec2f scrollOffset() const override
    {
        return { scrollX_, scrollY_ };
    }
    void layout() override;
    void paint(PaintContext& ctx) override;
    void onMouseScroll(MouseEvent& e) override;

private:
    void updateBars();

    Widget* contentWidget_ = nullptr;
    ScrollBar* vbar_ = nullptr;
    ScrollBar* hbar_ = nullptr;
    float scrollX_ = 0.0f;
    float scrollY_ = 0.0f;
    float contentW_ = 0.0f;
    float contentH_ = 0.0f;
    bool horizontal_ = true;
    float barRoom_ = ScrollBar::kBarThickness + 2.0f; // the room a bar takes (its thickness and the gap), the theme's at the last layout

    static constexpr float kBarGap = 2.0f;
};

// ═════════════════════════════════════════════════════════════════════════════
//  ListBox
//
//  Single-column list with optional string items and selection.
//  Has built-in ScrollBar when items exceed the visible area.
// ═════════════════════════════════════════════════════════════════════════════

class ListBox : public Widget
{
public:
    IG_WIDGET_CLASS(ListBox, Widget);

    ListBox()
    {
        acceptsFocus_ = true;
    }

    /// @brief Add a string item to the list.
    void addItem(const String& text);
    /// @brief Remove an item by index.
    void removeItem(int index);
    /// @brief Remove all items.
    void clearItems();
    /// @brief Get the number of items.
    int itemCount() const
    {
        return static_cast<int>(items_.size());
    }
    /// @brief Get the text of an item.
    const String& itemText(int index) const;

    /// @brief Get the selected item index (-1 if none).
    int selectedIndex() const
    {
        return selectedIdx_;
    }
    /// @brief Set the selected item by index.
    void setSelectedIndex(int idx);
    /// @brief Deselect the current item.
    void clearSelection();
    /// @brief Window-space rectangle of an item, scrolled into view first; false for a bad index.
    bool itemRect(int index, Rect& out);
    /// @brief Like itemRect, without scrolling: the part of the item that is in sight, false when
    ///        nothing of it is.
    bool visibleItemRect(int index, Rect& out) const;

    void layout() override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseScroll(MouseEvent& e) override;
    void onKeyPress(KeyEvent& e) override;

    /// @brief Emitted when the selected item changes (-1 = deselected). The handler may take the list out of its parent
    ///        (removeChild): it touches nothing of itself after that (see WidgetApp::hasGone).
    /// @brief Emitted when the selected row changes. The handler may take the list out of its parent (removeChild): it touches
    ///        nothing of itself after that (see WidgetApp::hasGone).
    Signal<int> selectionChanged;

private:
    void clampScroll();
    void syncScrollBar();
    void scrollToItem(int idx);
    float itemHeight() const;
    int itemAtY(float absY) const;

    ct::Vector<String> items_;
    int selectedIdx_ = -1;
    float scrollOffset_ = 0.0f;
    float barRoom_ = ScrollBar::kBarThickness + 2.0f; // the room of the bar (its thickness and the 2 pixel gap): the theme's at the last layout
    ScrollBar* vbar_ = nullptr;
};

// ═════════════════════════════════════════════════════════════════════════════
//  ListWidget
//
//  Like ListBox but each row can be an arbitrary widget subtree.
//  The caller creates row widgets via addRow<T>(...) which returns the root
//  widget of that row. Clicking a row selects it (highlights the row).
// ═════════════════════════════════════════════════════════════════════════════

class ListWidget : public Widget
{
public:
    IG_WIDGET_CLASS(ListWidget, Widget);

    ListWidget()
    {
        acceptsFocus_ = true;
    }

    // Add a new row — creates a child widget of type T inside the list.
    // The widget is the "row root"; it will be sized to fill the row width.
    template<typename T, typename... Args>
    T* addRow(Args&&... args)
    {
        auto* w = createChild<T>(std::forward<Args>(args)...);
        rows_.push_back(w);
        w->setScrollable(true);
        // Forward clicks from any descendant to select the row
        connectRowPress(w, w);
        placeRow(static_cast<int>(rows_.size()) - 1);
        syncScrollBar();
        return static_cast<T*>(w);
    }

    /// @brief Remove a row by index.
    void removeRow(int index);
    /// @brief Remove all rows.
    void clearRows();
    /// @brief Get the number of rows.
    int rowCount() const
    {
        return static_cast<int>(rows_.size());
    }

    /// @brief Get the selected row index (-1 if none).
    int selectedIndex() const
    {
        return selectedIdx_;
    }
    /// @brief Set the selected row by index.
    void setSelectedIndex(int idx);
    /// @brief Deselect the current row.
    void clearSelection();

    void layout() override;
    void paint(PaintContext& ctx) override;
    void onMouseScroll(MouseEvent& e) override;
    void onMousePress(MouseEvent& e) override;
    void onKeyPress(KeyEvent& e) override;
    // The rows scroll as children: hit testing and absoluteRect see the offset.
    Vec2f scrollOffset() const override
    {
        return { 0.0f, scrollOffset_ };
    }

    Signal<int> selectionChanged;

private:
    void clampScroll();
    void syncScrollBar();
    void placeRow(int index);
    void scrollToRow(int index);
    void connectRowPress(Widget* target, Widget* row);
    int rowAtY(float absY) const;
    float rowH() const;

    ct::Vector<Widget*> rows_;
    int selectedIdx_ = -1;
    float scrollOffset_ = 0.0f;
    float barRoom_ = ScrollBar::kBarThickness + 2.0f; // the room of the bar (its thickness and the 2 pixel gap): the theme's at the last layout
    ScrollBar* vbar_ = nullptr;

    static constexpr float kRowPad = 4.0f;
};

} // namespace retained
} // namespace ig
