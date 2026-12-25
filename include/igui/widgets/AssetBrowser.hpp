#pragma once

#include "IconAtlas.hpp"
#include "Widget.hpp"

namespace ig
{
namespace retained
{
// ═════════════════════════════════════════════════════════════════════════════
//  AssetBrowser — thumbnail grid (or list) file/asset browser
//
//  No real filesystem I/O — items are added programmatically.
//  Thumbnails are colored rectangles + icon, or a texture (setItemTexture).
//
//  Usage:
//    auto* ab = parent->createChild<AssetBrowser>();
//    ab->setPath("Assets/Textures");
//    ab->addItem({"sky.png",    AssetType::Image,  Color(80,140,200,255)});
//    ab->addItem({"models",     AssetType::Folder, Color(200,160,60,255)});
//    ab->onOpen.connect([](const AssetItem& it){ ... });
// ═════════════════════════════════════════════════════════════════════════════

enum class AssetType
{
    Folder,
    Image,
    Audio,
    Mesh,
    Script,
    Material,
    Scene,
    Generic
};

struct AssetItem
{
    String name;
    AssetType type = AssetType::Generic;
    Color thumbColor = Color(60, 64, 72, 255);
    bool selected = false; // kept by the browser
    TextureHandle thumb;   // drawn in place of the colour when set
    Rect thumbUv = { 0.f, 0.f, 1.f, 1.f };
    float thumbAspect = 1.f; // width over height
};

class AssetBrowser : public Widget
{
public:
    IG_WIDGET_CLASS(AssetBrowser, Widget);

    AssetBrowser();

    /// @brief Add an asset item.
    void addItem(const AssetItem& item);
    /// @brief Remove all items.
    void clearItems();
    /// @brief The item at an index, null when there is none.
    const AssetItem* item(int idx) const;
    /// @brief Replace an item; it stays selected if it was.
    void setItem(int idx, const AssetItem& item);
    /// @brief Remove an item.
    void removeItem(int idx);
    /// @brief Scroll until the item can be seen.
    void scrollToItem(int idx);
    /// @brief A real thumbnail for an item: the part @p uv of the texture, kept in shape. @p width and @p height are its size in
    ///        pixels; without them the shape is that of @p uv.
    void setItemTexture(int idx, TextureHandle tex, Rect uv = { 0.f, 0.f, 1.f, 1.f }, float width = 0.f, float height = 0.f);

    /// @brief The current item, -1 for none.
    int selected() const
    {
        return selected_;
    }
    /// @brief Select one item, or none with -1. No signal.
    void setSelected(int idx);
    /// @brief Let Ctrl and Shift, a box dragged over the empty space and Ctrl+A select several items; Escape selects none
    ///        (off by default).
    void setMultiSelect(bool on);
    bool multiSelect() const
    {
        return multiSelect_;
    }
    bool isItemSelected(int idx) const;
    /// @brief The selected items, in ascending order.
    void selectedItems(ct::Vector<int>& out) const;
    /// @brief Select these items (only the first good one without multi selection). No signal.
    void setSelectedItems(const ct::Vector<int>& ids);
    /// @brief Select every item the filter shows (multi selection only). No signal.
    void selectAll();
    /// @brief Emitted once for each gesture that changed the set of selected items (multi selection only).
    Signal<> selectionSetChanged;

    /// @brief Show only the items whose name holds this (any case). Indices stay those of the items.
    void setFilter(const String& text);
    const String& filter() const
    {
        return filter_;
    }

    /// @brief Let F2 name an item in place (off by default).
    void setRenameEnabled(bool on)
    {
        renameEnabled_ = on;
    }
    bool renameEnabled() const
    {
        return renameEnabled_;
    }
    void beginRename(int idx);
    void cancelRename();
    bool isRenaming() const
    {
        return renameIdx_ >= 0;
    }
    /// @brief Emitted after an item was renamed in place (its name is already the new one).
    Signal<int, const String&> itemRenamed;

    /// @brief Emitted on a right press, after selecting what it hit (-1 over empty space), with window coordinates. With nothing
    ///        connected a right press is left alone.
    Signal<int, float, float> onContextMenu;
    /// @brief Emitted by Backspace: the app shows the folder above.
    Signal<> parentRequested;

    /// @brief Let items be dragged: what a dragged item carries, so it can be dropped on another widget.
    void setDragPayload(ct::Function<DragPayload(int)> make)
    {
        dragPayload_ = static_cast<ct::Function<DragPayload(int)>&&>(make);
    }
    /// @brief Get the number of items.
    int itemCount() const
    {
        return static_cast<int>(items_.size());
    }

    /// @brief Set the displayed path.
    void setPath(const String& path)
    {
        path_ = path;
        markDirty();
    }
    /// @brief Get the current path.
    const String& path() const
    {
        return path_;
    }

    enum class ViewMode
    {
        Grid,
        List
    };
    /// @brief Set the view mode (Grid or List).
    void setViewMode(ViewMode m)
    {
        viewMode_ = m;
        markDirty();
    }
    /// @brief Get the current view mode.
    ViewMode viewMode() const
    {
        return viewMode_;
    }

    /// @brief Set the thumbnail cell size.
    void setThumbSize(float s)
    {
        thumbSize_ = s > 24.f ? (s < 10000.f ? s : 10000.f) : 24.f;
        markDirty();
    }
    /// @brief Get the thumbnail cell size.
    float thumbSize() const
    {
        return thumbSize_;
    }

    /// @brief Emitted when an item is selected.
    Signal<AssetItem> onSelect;
    /// @brief Emitted when an item is opened (double-click).
    Signal<AssetItem> onOpen;

    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseScroll(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onKeyPress(KeyEvent& e) override;

    bool isDragSource() const override;
    DragPayload onDragBegin() override;

private:
    struct GridLayout
    {
        int cols = 1;
        float cellW = 64, cellH = 80;
        float startX = 0, startY = 0;
        float totalH = 0;
    };
    ct::Vector<AssetItem> items_;
    String path_ = "/";
    ViewMode viewMode_ = ViewMode::Grid;
    float thumbSize_ = 64.f;
    float scrollY_ = 0.f;
    ElideMemo pathMemo_; // what paint worked out for the path (cut before the view buttons)
    int selected_ = -1;
    int lastClick_ = -1;
    float lastClickT_ = 0.f;
    float timeAcc_ = 0.f;

    bool multiSelect_ = false;
    int anchor_ = -1;            // where a Shift range starts
    bool reducePending_ = false; // a press on a selected item: the release selects only it, unless it was a drag
    int hover_ = -1;
    int pressed_ = -1;
    float pressX_ = 0.f, pressY_ = 0.f;
    bool boxing_ = false, boxStarted_ = false, boxAdd_ = false;
    float boxAnchorX_ = 0.f, boxAnchorY_ = 0.f; // from the top left corner, down the content
    float boxX_ = 0.f, boxY_ = 0.f;             // the pointer, window coordinates
    ct::Vector<uint8_t> before_;                // the set when the box began

    String filter_;
    mutable ct::Vector<int> shown_; // the items the filter shows, ascending (unused without one)
    mutable bool shownStale_ = true;

    bool renameEnabled_ = false;
    int renameIdx_ = -1;
    class RenameInput;
    RenameInput* renameInput_ = nullptr;

    ct::Function<DragPayload(int)> dragPayload_;

    // The items on screen are numbered by position; without a filter a position is an index.
    void refreshShown() const;
    int shownCount() const;
    int shownAt(int pos) const;
    int positionOf(int idx) const;
    float viewHeight() const
    {
        return rect_.h - 28.f;
    }
    float contentHeight() const;
    void clampScroll();
    void itemsChanged(); // closes a box, forgets the double click
    Rect cellRect(const GridLayout& g, int pos) const;

    void readSelection(ct::Vector<uint8_t>& out) const;
    bool selectionDiffers(const ct::Vector<uint8_t>& before) const;
    void selectOnly(int idx);
    void selectRange(int fromPos, int toPos, bool add);
    bool emitChanges(const ct::Vector<uint8_t>& before, int wasCurrent); // true when the browser was taken out of the tree
    void pressMulti(MouseEvent& e, int idx);
    void releaseMulti();
    void updateBox();
    void cancelBox();
    void paintBox(PaintContext& ctx, const Rect& b);
    bool noteClick(int idx); // true when this click completes a double one

    void finishRename(bool keep, bool refocus);
    void placeRename();

    IconId typeToIcon(AssetType t) const;
    Color typeToColor(AssetType t) const;
    int hitItem(float mx, float my) const;
    void itemsInSight(float top, float pitch, int cols, const Rect& view, int& first, int& end) const;

    GridLayout computeGrid(const Rect& b) const;
};

} // namespace retained
} // namespace ig
