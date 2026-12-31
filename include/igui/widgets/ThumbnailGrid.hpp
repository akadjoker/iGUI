#pragma once

#include "Signal.hpp"
#include "Widget.hpp"
#include <ct/function.hpp>
#include <ct/vector.hpp>
#include <igui/widgets/String.hpp>


namespace ig
{
namespace retained
{
class ScrollBar;

// ═════════════════════════════════════════════════════════════════════════════
//  ThumbnailGrid — Grid of thumbnail cards with label + selection
//
//  Each item is a coloured rectangle (placeholder for future image support)
//  arranged in a responsive grid that wraps to fit the available width.
//
//  Usage:
//    auto* grid = parent->createChild<ThumbnailGrid>();
//    grid->addItem("photo_001.jpg", Color(180, 60, 60, 255));
//    grid->addItem("photo_002.jpg", Color(60, 180, 60, 255));
//    grid->onItemClicked.connect([](int idx) { ... });
//    grid->onItemDoubleClicked.connect([](int idx) { ... });
// ═════════════════════════════════════════════════════════════════════════════

struct ThumbnailItem
{
    String label;
    Color color = Color(80, 90, 110, 255);
    ig::retained::TextureHandle tex = {};
    bool selected = false;
    float texW = 0.f; // with a size, the image keeps its aspect in the cell
    float texH = 0.f;
    IconId icon = IconId::None; // drawn over the colour when there is no image
};

class ThumbnailGrid : public Widget
{
public:
    IG_WIDGET_CLASS(ThumbnailGrid, Widget);

    ThumbnailGrid();

    /// @brief Add a thumbnail item with label and color.
    int addItem(const String& label, const Color& color = Color(80, 90, 110, 255));
    /// @brief Remove a thumbnail by index.
    void removeItem(int idx);
    /// @brief Remove all thumbnails.
    void clearItems();

    /// @brief Set the texture for an existing item.
    void setItemTexture(int idx, ig::retained::TextureHandle tex);
    /// @brief Set the texture with its size, so the image keeps its aspect in the cell.
    void setItemTexture(int idx, ig::retained::TextureHandle tex, float width, float height);
    /// @brief Set the icon drawn in the middle of an item without an image.
    void setItemIcon(int idx, IconId icon);
    /// @brief Let items be dragged: the provider gives the payload for an item. The
    ///        drag goes through WidgetApp, so any widget whose acceptsDrop takes the
    ///        payload's type can receive it. Unset (the default), nothing is dragged.
    void setDragPayload(ct::Function<DragPayload(int)> provider)
    {
        dragPayload_ = std::move(provider);
    }

    /// @brief Let drags be dropped on the grid: the filter says whether the item
    ///        under the drop (-1 for the empty space) takes the payload, and
    ///        itemDropped says where it went. While a drag passes over an item
    ///        that takes it, the item is outlined.
    void setDropFilter(ct::Function<bool(const DragPayload&, int)> filter)
    {
        dropFilter_ = std::move(filter);
    }
    /// @brief The item at a point in window coordinates, -1 for none.
    int itemAt(float x, float y) const;
    /// @brief Window-space rectangle of what is in sight of an item (picture and label); false when
    ///        nothing of it is. Never scrolls.
    bool itemRect(int index, Rect& out) const;

    /// @brief Get the number of items.
    int itemCount() const
    {
        return static_cast<int>(items_.size());
    }
    /// @brief Get a const item reference.
    const ThumbnailItem& item(int idx) const
    {
        return items_[idx];
    }

    /// @brief Select an item by index.
    void setSelected(int idx);
    /// @brief Get the selected item index (the current one with several).
    int selected() const
    {
        return selected_;
    }

    /// @brief Several items at once (off by default): Ctrl and Shift clicks, a selection box from an
    ///        empty spot, Shift with the navigation keys, Ctrl+A and Escape. Turning it off keeps the
    ///        current item.
    void setMultiSelect(bool on);
    /// @brief Whether several items can be selected.
    bool multiSelect() const
    {
        return multiSelect_;
    }
    /// @brief The selected items in ascending order; @p out is cleared first.
    void selectedItems(ct::Vector<int>& out) const;
    /// @brief Select these items and no other; bad indices are ignored, no signal. Without multi
    ///        selection only the first good one is taken.
    void setSelectedItems(const ct::Vector<int>& ids);
    /// @brief Whether the item is selected; false for a bad index.
    bool isItemSelected(int idx) const
    {
        return idx >= 0 && idx < static_cast<int>(items_.size()) && items_[idx].selected;
    }
    /// @brief Select every item (multi selection only); no signal.
    void selectAll();

    /// @brief Let F2 rename the current item (off by default).
    void setRenameEnabled(bool on)
    {
        renameEnabled_ = on;
    }
    /// @brief Whether F2 renames.
    bool renameEnabled() const
    {
        return renameEnabled_;
    }
    /// @brief Name an item in place. Enter and loss of focus accept, Escape cancels.
    void beginRename(int idx);
    /// @brief Whether a name is being typed.
    bool isRenaming() const
    {
        return renameIdx_ >= 0;
    }
    /// @brief Drop the name being typed.
    void cancelRename();

    /// @brief Set the thumbnail cell size.
    void setThumbSize(float w, float h)
    {
        thumbW_ = w;
        thumbH_ = h;
        syncScroll();
    }
    /// @brief Set the spacing between thumbnails.
    void setSpacing(float s)
    {
        spacing_ = s;
        syncScroll();
    }
    /// @brief Show or hide item labels.
    void setShowLabels(bool s)
    {
        showLabels_ = s;
        syncScroll();
    }
    /// @brief Items as cards: pictures with round corners, a face under the pointer, the selected
    ///        one in the theme's dialogBtnPrimary, and a label of that height.
    void setCards(float radius, float labelSize)
    {
        cardRadius_ = radius;
        labelSize_ = labelSize;
        syncScroll();
    }
    /// @brief Set the background color.
    void setBgColor(const Color& c)
    {
        bgColor_ = c;
        markDirty();
    }

    /// @brief Scroll the grid to @p y pixels from the top, kept within the content.
    void setScrollY(float y);
    /// @brief Get the vertical scroll offset in pixels.
    float scrollY() const
    {
        return scrollY_;
    }

    /// @brief Emitted when the selected item changes (-1 = none).
    Signal<int> selectionChanged;
    /// @brief Emitted when an item is clicked.
    Signal<int> onItemClicked;
    /// @brief Emitted when an item is double-clicked.
    Signal<int> onItemDoubleClicked;
    /// @brief Emitted by Enter on the current item.
    Signal<int> itemActivated;
    /// @brief Multi selection: emitted once per user gesture that changed the set of selected items.
    Signal<> selectionSetChanged;
    /// @brief Emitted when a name typed in place was accepted (the label is already the new one).
    Signal<int, const String&> itemRenamed;
    /// @brief Emitted on a right press, after selecting what it hit: the item
    ///        (-1 for the empty space) and the window coordinates, for a menu.
    Signal<int, float, float> onItemContextMenu;
    /// @brief Emitted when a drag the filter took is dropped: the item (-1 for
    ///        the empty space).
    Signal<const DragPayload&, int> itemDropped;

    Vec2f sizeHint() const override
    {
        return { 300, 200 };
    }
    void layout() override;
    void paint(PaintContext& ctx) override;
    void onContextMenu(float x, float y) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseScroll(MouseEvent& e) override;
    void onKeyPress(KeyEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseLeave() override;
    bool isDragSource() const override;
    DragPayload onDragBegin() override;
    bool acceptsDrop(const DragPayload& p) override;
    void onDropReceive(const DragPayload& p) override;
    void onDragHover(const DragPayload& p, float x, float y) override;

private:
    ct::Function<DragPayload(int)> dragPayload_;
    ct::Function<bool(const DragPayload&, int)> dropFilter_;
    int hover_ = -1;
    int pressed_ = -1;
    ct::Vector<ThumbnailItem> items_;
    int selected_ = -1;
    float thumbW_ = 80.f;
    float thumbH_ = 80.f;
    float spacing_ = 8.f;
    bool showLabels_ = true;
    float cardRadius_ = 0.f; // 0: no cards
    float labelSize_ = 9.f;
    Color bgColor_ = Color(0, 0, 0, 0); // alpha 0: follow the theme's editor.thumbBg
    ScrollBar* vbar_ = nullptr;
    float scrollY_ = 0.f;

    // The grid as the current size lays it out: the columns leave room for the
    // scroll bar when the rows do not fit, and the scroll is kept in range.
    struct Metrics
    {
        float labelH, cellW, cellH, viewW, contentH, scroll;
        int cols;
        bool bar;
    };
    Metrics metrics() const;
    void syncScroll();
    void scrollToItem(int idx);
    int hitTest(float mx, float my) const;

    // Multi selection
    bool multiSelect_ = false;
    int anchor_ = -1;                // where a Shift range starts
    bool reducePending_ = false;     // a press on a selected item that may still become a drag
    bool boxing_ = false;            // a press on an empty spot is held
    bool boxStarted_ = false;        // and went past the threshold
    bool boxAdd_ = false;
    bool boxStale_ = false;          // the items changed under the box
    float boxAnchorX_ = 0.f, boxAnchorY_ = 0.f; // content coordinates, so scrolling keeps the corner
    float boxX_ = 0.f, boxY_ = 0.f;             // window coordinates
    float pressX_ = 0.f, pressY_ = 0.f;
    int boxCols_ = 0;                // the columns the cells below were counted with
    int boxC0_ = 0, boxC1_ = 0, boxR0_ = 0, boxR1_ = 0; // cells the box touches, half open
    ct::Vector<uint8_t> before_;     // the set at the press of a box

    void readSelection(ct::Vector<uint8_t>& out) const;
    bool selectionDiffers(const ct::Vector<uint8_t>& before) const;
    void selectOnly(int idx);
    void selectRange(int from, int to, bool add);
    // Tells what a gesture changed; true when a handler took the grid away
    bool emitChanges(const ct::Vector<uint8_t>& before, int wasCurrent);
    void pressMulti(MouseEvent& e);
    void releaseMulti();
    void updateBox();
    void cancelBox();
    void autoScrollBox();
    void paintBox(PaintContext& ctx, const Rect& b, float scroll);
    bool keyMulti(KeyEvent& e);

    // Rename in place
    class RenameInput;
    RenameInput* renameInput_ = nullptr;
    int renameIdx_ = -1;
    bool renameEnabled_ = false;
    void placeRename();
    void finishRename(bool keep, bool refocus);
};

} // namespace retained
} // namespace ig
