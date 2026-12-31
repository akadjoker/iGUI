#pragma once

#include "IconAtlas.hpp" // IconId for fallback icons
#include "Retained.hpp"  // TextureHandle
#include "Signal.hpp"
#include "Widget.hpp"
#include <ct/vector.hpp>
#include <igui/widgets/String.hpp>

// ═════════════════════════════════════════════════════════════════════════════
//  ToolBar — Delphi-style icon toolbar with sprite-sheet grid
//
//  Load a sprite sheet (grid of icons), then add buttons by cell index.
//  Supports: push buttons, toggle buttons, separators, spacers.
//  Items can be reordered by dragging.
//
//  Usage:
//      auto* tb = parent->createChild<ToolBar>();
//      tb->setImageGrid(&myImage, 24, 24);   // 24×24 px cells
//      int b0 = tb->addButton(0, "New");      // cell 0
//      int b1 = tb->addButton(1, "Open");     // cell 1
//      tb->addSeparator();
//      int b2 = tb->addToggle(5, "Bold");     // toggle, cell 5
//      tb->buttonClicked.connect([](int id) { ... });
//
//  The sprite sheet is uploaded as a GL texture on first paint
//  (requires a valid GL context at that point).
// ═════════════════════════════════════════════════════════════════════════════

namespace ig
{
namespace retained
{

class Menu;
class ToolBar : public Widget
{
public:
    IG_WIDGET_CLASS(ToolBar, Widget);

    ToolBar();
    ~ToolBar() override;

    // ── Sprite sheet ──────────────────────────────────────────────────────
    /// @brief Set the icon sprite sheet image (takes ownership).
    void setImageGrid(ig::retained::BuImage* img, int cellW, int cellH);

    /// @brief Load a sprite sheet from a file path.
    bool loadImageGrid(const String& path, int cellW, int cellH);

    /// @brief Set texture manually (if uploaded externally).
    void setTexture(ig::retained::TextureHandle tex, int texW, int texH, int cellW, int cellH);

    // Alternative: use existing IconAtlas icons (no sprite sheet needed).
    // Buttons added with addButton(IconId, ...) will draw from the atlas.

    /// @brief Get cell width in pixels.
    int cellWidth() const
    {
        return cellW_;
    }
    /// @brief Get cell height in pixels.
    int cellHeight() const
    {
        return cellH_;
    }
    /// @brief Get total number of cells in the grid.
    int cellCount() const;

    // ── Item management ───────────────────────────────────────────────────
    enum class ItemType
    {
        Button,
        Toggle,
        Separator,
        Spacer
    };

    /// @brief Add a push button by grid cell index.
    int addButton(int iconIndex, const String& tooltip = "");

    /// @brief Add a push button using an IconAtlas icon.
    int addButton(IconId icon, const String& tooltip = "");
    int addAction(Action* action);
    Action* itemAction(int id) const;

    /// @brief Add a toggle button by grid cell index.
    int addToggle(int iconIndex, const String& tooltip = "", bool checked = false);
    /// @brief Add a toggle button using an IconAtlas icon.
    int addToggle(IconId icon, const String& tooltip = "", bool checked = false);

    /// @brief Add a button that opens @p menu under it when clicked (a Layout or a Gizmos dropdown), drawn with a small
    ///        arrow in its corner. The bar owns the menu and deletes it with the item. buttonClicked is emitted first,
    ///        so the application can fill or check the menu's actions before it shows.
    int addDropdown(IconId icon, const String& tooltip, Menu* menu);
    /// @brief The menu of a dropdown item (nullptr for any other item).
    Menu* itemMenu(int id) const;

    /// @brief Put a toggle in an exclusive group (a number above 0; 0 takes it out): a click on a toggle of the group
    ///        checks it and unchecks the other toggles of the group, a click on the one that is checked leaves it
    ///        checked. toggleChanged is emitted for the toggle clicked only. setItemChecked does not look at groups.
    void setItemGroup(int id, int group);
    int itemGroup(int id) const;

    /// @brief Add a visual separator line.
    int addSeparator();

    /// @brief Add a flexible spacer.
    int addSpacer();

    /// @brief Add an item with the id it is to have: what a bar that is loaded does, so that the ids it was saved with (after
    ///        items were removed or dragged to another place they are not 1, 2, 3 in the order of the bar) are the ids the
    ///        application's handlers know. @p id is kept when it is from 1 to 2^30 and no item has it; otherwise (zero,
    ///        negative, huge, or taken) the item gets the next id, as addButton does, and that is what is returned. The next
    ///        id of addButton and the others goes on from the biggest there is. @p iconIndex (a grid cell, -1 for none) or
    ///        @p icon, @p tooltip and @p checked are used by the kinds that have them (Button, Toggle); a Separator or Spacer
    ///        takes only the id.
    int addItemWithId(int id, ItemType type, int iconIndex = -1, IconId icon = IconId::None, const String& tooltip = "",
            bool checked = false);

    /// @brief Remove an item by id.
    void removeItem(int id);

    /// @brief Enable or disable an item.
    void setItemEnabled(int id, bool enabled);
    /// @brief Check if an item is enabled.
    bool isItemEnabled(int id) const;

    /// @brief Set the checked state of a toggle item.
    void setItemChecked(int id, bool checked);
    /// @brief Check if a toggle item is checked.
    bool isItemChecked(int id) const;

    /// @brief Show or hide an item.
    void setItemVisible(int id, bool visible);
    /// @brief Check if an item is visible.
    bool isItemVisible(int id) const;

    /// @brief Change the atlas icon of an item (a play button that turns into pause).
    void setItemIcon(int id, IconId icon);

    /// @brief Set an item's tooltip text.
    void setItemTooltip(int id, const String& tip);

    /// @brief How many items the bar has (buttons, toggles, separators and spacers, hidden ones too).
    int itemCount() const
    {
        return static_cast<int>(items_.size());
    }
    /// @brief The id of the item at a position in the bar, in the order they are drawn (after any
    ///        drag reordering); -1 when there is none.
    int itemIdAt(int index) const
    {
        return index >= 0 && index < static_cast<int>(items_.size()) ? items_[index].id : -1;
    }
    /// @brief What kind of item an id is (Button for an unknown id).
    ItemType itemType(int id) const;
    /// @brief The grid cell of an item added by cell index, -1 for one that uses an atlas icon (or for
    ///        an unknown id).
    int itemCell(int id) const;
    /// @brief The atlas icon of an item (IconId::None for one added by cell index, or an unknown id).
    IconId itemIcon(int id) const;
    /// @brief An item's tooltip text (empty for an unknown id).
    String itemTooltip(int id) const;

    /// @brief Window-space rectangle of an item; false when the id is unknown or the item is
    /// hidden.
    bool itemRect(int id, Rect& out) const;
    /// @brief The id of the item whose tooltip is the text (ignoring case) or else starts with it;
    /// -1 if none.
    int itemByTooltip(const String& text) const;

    /// @brief Draw the icons in their own colours, as they are, instead of tinting them with the
    ///        theme's toolbarIcon colour: for an application's coloured tiles (registerImageIcon,
    ///        or the sprite sheet). The state shows in how faint they are drawn (a toggle that is off
    ///        and not hovered a little, a disabled button a lot) instead of in their colour. Default
    ///        false.
    void setColoredIcons(bool c)
    {
        coloredIcons_ = c;
        markDirty();
    }
    bool coloredIcons() const
    {
        return coloredIcons_;
    }

    /// @brief Draw (default) or leave out the line along the bottom edge of the bar, in the theme's
    ///        border colour: a bar inside a panel of its own, or above another bar, has no use for it.
    void setBottomBorder(bool on)
    {
        bottomBorder_ = on;
        markDirty();
    }
    bool bottomBorder() const
    {
        return bottomBorder_;
    }

    /// @brief Set whether an item can be reordered by drag.
    void setItemDraggable(int id, bool draggable);
    /// @brief Check if an item is draggable.
    bool isItemDraggable(int id) const;

    /// @brief Set the button size in pixels.
    void setButtonSize(float sz)
    {
        if (btnSize_ == sz) return;
        btnSize_ = sz;
        markDirty();
        invalidateLayout();
    }
    /// @brief Get the button size.
    float buttonSize() const
    {
        return btnSize_;
    }

    /// @brief Set padding inside each button.
    void setIconPadding(float p)
    {
        iconPad_ = p;
        markDirty();
    }
    /// @brief Get the icon padding.
    float iconPadding() const
    {
        return iconPad_;
    }

    /// @brief Set spacing between items.
    void setSpacing(float s)
    {
        if (spacing_ == s) return;
        spacing_ = s;
        markDirty();
        invalidateLayout();
    }
    /// @brief Get spacing between items.
    float spacing() const
    {
        return spacing_;
    }

    /// @brief Enable drag reordering of items.
    void setDraggable(bool d)
    {
        draggable_ = d;
    }
    /// @brief Check if drag reordering is enabled.
    bool isDraggable() const
    {
        return draggable_;
    }

    /// @brief Emitted on push button click (item id).
    Signal<int> buttonClicked;
    /// @brief Emitted on toggle change (item id, checked).
    Signal<int, bool> toggleChanged;

    // ── Widget overrides ──────────────────────────────────────────────────
    Vec2f sizeHint() const override;
    void layout() override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;

private:
    struct Item
    {
        int id = 0;
        ItemType type = ItemType::Button;
        int iconIndex = -1; // grid cell index (-1 = use iconId)
        IconId iconId = IconId::None;
        String tooltip;
        bool enabled = true;
        bool visible = true;
        bool checked = false; // for Toggle
        int group = 0;        // exclusive group of a Toggle (0: none)
        Menu* menu = nullptr; // owned: the menu a dropdown Button opens
        bool draggable = true;
        bool hovered = false;
        bool pressed = false;
        Rect rect; // computed layout rect (local coords)
        Action* action = nullptr;
        Signal<>::SlotId actionChanged = 0;
        Signal<>::SlotId actionDestroyed = 0;
    };

    bool takesRoom(size_t index) const;
    void syncAction(int id);
    static void disconnectAction(Item& item);
    Item* findItem(int id);
    const Item* findItem(int id) const;

    // Sprite sheet
    ig::retained::BuImage* gridImg_ = nullptr; // owned
    ig::retained::TextureHandle gridTex_{};    // uploaded on first paint
    int gridTexW_ = 0;
    int gridTexH_ = 0;
    int cellW_ = 24;
    int cellH_ = 24;
    int gridCols_ = 0;
    bool texDirty_ = true;

    void ensureTexture(PaintContext& ctx);
    void drawGridIcon(PaintContext& ctx, int cellIdx, float x, float y, float sz, const Color& tint = Color(255, 255, 255, 255));

    // Items
    ct::Vector<Item> items_;
    int nextId_ = 1;

    // Visual
    float btnSize_ = 28.f;
    float iconPad_ = 4.f;
    float spacing_ = 2.f;
    bool draggable_ = true;
    bool coloredIcons_ = false;
    bool bottomBorder_ = true;

    // Drag reorder
    struct DragState
    {
        bool active = false;
        int itemId = -1;
        int origIdx = -1;
        float startX = 0;
        float curX = 0;
    } drag_;

    int hitItem(float absX, float absY) const; // returns item id or -1
};

} // namespace retained
} // namespace ig
