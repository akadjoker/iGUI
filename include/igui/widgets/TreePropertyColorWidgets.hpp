#pragma once
#include "DataWidgets.hpp"
#include "IconAtlas.hpp"
#include "ItemModel.hpp"
#include "TextClip.hpp"
#include "Widget.hpp"
#include <ct/function.hpp>
#include <ct/vector.hpp>
#include <igui/widgets/String.hpp>
#include <variant>


namespace ig
{
namespace retained
{
// ─────────────────────────────────────────────────────────────────────────────
//  Forward declarations
// ─────────────────────────────────────────────────────────────────────────────
class ColorPicker;
class PropertyGrid;
class TreeView;
class Outliner;

// ═════════════════════════════════════════════════════════════════════════════
//  TreeNode — node in a tree hierarchy (not a Widget)
// ═════════════════════════════════════════════════════════════════════════════
class TreeNode
{
public:
    explicit TreeNode(const String& text);
    ~TreeNode();

    /// @brief Add a child node with the given text.
    TreeNode* addChild(const String& text);
    /// @brief Remove a child by index.
    void removeChild(int index);
    /// @brief Remove all children.
    void clear();
    /// @brief Set the icon by name.
    void setIcon(const String& name);
    /// @brief Set the icon by id (built-in or registerImageIcon).
    void setIconId(IconId id)
    {
        iconId_ = id;
        iconStr_.clear();
        bumpRevision();
        tellOutliner();
    }

    /// @brief Tint of the icon of the row (setIconId, setIcon): without one (alpha 0, the default) the icon follows the theme's iconColor,
    ///        so a sprite icon recolours when the theme changes and an application need not bake one icon per colour. An explicit
    ///        colour wins over the theme.
    void setIconColor(const Color& color);
    /// @brief Go back to following the theme's iconColor.
    void clearIconColor();
    /// @brief Colour of the label of the row. Alpha 0 (the default) follows the theme. The selected row keeps the selection text colour.
    void setTextColor(const Color& color);
    /// @brief Go back to the theme's textColor.
    void clearTextColor()
    {
        setTextColor(Color(0, 0, 0, 0));
    }
    const Color& textColor() const
    {
        return textColor_;
    }
    /// @brief The tint set with setIconColor (alpha 0: none, the theme's).
    const Color& iconColor() const
    {
        return iconColor_;
    }

    /// @brief A second text on the row, dim and right-aligned (a type, a count, a shortcut). It keeps its room first (at most
    ///        half of what is left of the row); the label gives way with an ellipsis. Empty: none.
    void setSecondaryText(const String& text);
    const String& secondaryText() const
    {
        return secondary_;
    }

    /// @brief Get the node's display text.
    const String& text() const
    {
        return text_;
    }

    /// @brief Change the label of the node in place; the rows and the expansion stay as they are.
    void setText(const String& text);
    /// @brief Draw the label dimmed (a value that is a default, for example).
    void setDimmed(bool dim);
    bool dimmed() const
    {
        return dimmed_;
    }
    /// @brief Check if the node has children.
    bool hasChildren() const
    {
        return !children_.empty();
    }
    /// @brief Get child nodes.
    const ct::Vector<TreeNode*>& children() const
    {
        return children_;
    }
    /// @brief Check if the node is expanded.
    bool isExpanded() const
    {
        return expanded_;
    }
    /// @brief Set expanded state.
    void setExpanded(bool e)
    {
        expanded_ = e;
        bumpRevision();
        tellOutliner();
    }

    /// @brief Counter of every structural change to any tree node. A view that
    ///        caches a flattened list compares it to know when the cache it
    ///        holds no longer describes the tree (a node added or removed
    ///        directly does not tell the view about it).
    static unsigned int revision()
    {
        return sRevision_;
    }
    /// @brief Note a structural change.
    static void bumpRevision()
    {
        ++sRevision_;
    }
    /// @brief Get the icon identifier.
    IconId iconId() const
    {
        return iconId_;
    }
    /// @brief Get the parent node.
    TreeNode* parent()
    {
        return parent_;
    }

    /// @brief A clickable icon at the right edge of the row (an eye, a padlock).
    struct Toggle
    {
        IconId iconOn = IconId::None;
        IconId iconOff = IconId::None; // None: iconOn is drawn dimmed while off
        bool on = false;
        String tipOn;
        String tipOff;
        Color color = Color(0, 0, 0, 0); // alpha 0: the theme's iconColor (it follows a theme change, as the icon of a row does)
    };
    /// @brief Add a toggle to the row; returns its index. The first one is the leftmost. @p color tints the icon (alpha 0, the default: the
    ///        theme's iconColor, so the toggle follows the theme like the icon of a row without setIconColor); while off with no off icon it is
    ///        drawn dimmed, in the same tint.
    int addToggle(IconId iconOn, IconId iconOff, bool on, const String& tipOn = "",
            const String& tipOff = "", const Color& color = Color(0, 0, 0, 0));
    /// @brief The tint of a toggle (alpha 0: the theme's iconColor).
    void setToggleColor(int index, const Color& color);
    /// @brief Go back to following the theme's iconColor.
    void clearToggleColor(int index)
    {
        setToggleColor(index, Color(0, 0, 0, 0));
    }
    /// @brief The tint set for a toggle (alpha 0: none, the theme's).
    Color toggleColor(int index) const
    {
        return index >= 0 && index < toggleCount() ? toggles_[index].color : Color(0, 0, 0, 0);
    }
    /// @brief Number of toggles on the row.
    int toggleCount() const
    {
        return static_cast<int>(toggles_.size());
    }
    /// @brief State of a toggle.
    bool toggleState(int index) const
    {
        return index >= 0 && index < toggleCount() && toggles_[index].on;
    }
    /// @brief Set the state of a toggle without emitting TreeView::toggleChanged.
    void setToggleState(int index, bool on);

private:
    friend class TreeView;
    friend class Outliner;

    String text_;
    String secondary_;
    Color iconColor_ = Color(0, 0, 0, 0); // alpha 0: the theme's iconColor
    Color textColor_ = Color(0, 0, 0, 0); // alpha 0: the theme's textColor
    float textW_ = -1.0f;                 // the width of the text for the font textWFont_ (a FontStamp id), measured when a row needs to know; < 0: not yet
    uint32_t textWFont_ = 0;
    ct::Vector<Toggle> toggles_;
    String iconStr_;
    IconId iconId_ = IconId::None;
    TreeNode* parent_ = nullptr;
    TreeView* view_ = nullptr; // the view showing this node, told when it is deleted
    Outliner* outliner_ = nullptr; // the same for a node of an Outliner
    void tellOutliner();
    ct::Vector<TreeNode*> children_;
    bool expanded_ = true;
    bool dimmed_ = false;
    AbstractItemModel::ItemId modelId_ = 0;
    bool modelExpanded_ = true;
    bool inModel_ = false;
    static unsigned int sRevision_;
};

// ═════════════════════════════════════════════════════════════════════════════
//  TreeView
// ═════════════════════════════════════════════════════════════════════════════
class TreeView : public Widget
{
public:
    IG_WIDGET_CLASS(TreeView, Widget);

    TreeView();
    ~TreeView() override;

    /// @brief Add a root-level tree node.
    TreeNode* addRoot(const String& text);
    /// @brief Clear all tree nodes.
    void clear();
    /// @brief Set the selected node.
    void setSelectedNode(TreeNode* n);

    /// @brief Set a tree data model.
    void setModel(TreeModel* model);
    /// @brief Get the tree data model.
    TreeModel* model() const
    {
        return model_;
    }

    /// @brief Get the selected node.
    TreeNode* selectedNode() const
    {
        return selected_;
    }
    /// @brief Let Ctrl+click add or take away a row and Shift+click take the rows
    ///        between the selected one and the clicked one (off by default).
    ///        selectedNode() stays the row clicked first; a plain click goes back to one.
    ///        Shift with the arrows, Home, End or a page key stretches the rows from the selected one; Ctrl+A takes them all.
    void setMultiSelect(bool on)
    {
        multiSelect_ = on;
    }
    bool multiSelect() const
    {
        return multiSelect_;
    }
    /// @brief Whether the node is the selected one or one of the rows added to it.
    bool isNodeSelected(const TreeNode* n) const;
    /// @brief The selected node first, then the rows added to it.
    void selectedNodes(ct::Vector<TreeNode*>& out) const;
    /// @brief The rows selected besides selectedNode(), set from code without signals.
    void setExtraSelection(const ct::Vector<TreeNode*>& nodes);
    /// @brief Get root-level nodes.
    const ct::Vector<TreeNode*>& roots() const
    {
        return roots_;
    }

    /// @brief Window-space rectangle of a node's row, scrolled into view first; false when the node
    /// is not shown.
    bool rowRect(const TreeNode* node, Rect& out);
    /// @brief Like rowRect, without scrolling: the part of the row that is in sight, false when
    ///        nothing of it is.
    bool visibleRowRect(const TreeNode* node, Rect& out) const;
    /// @brief The node whose row is under a window-space point; nullptr outside the rows or on the
    /// scrollbar.
    TreeNode* nodeAt(float x, float y);
    /// @brief Scrolls the node's row into view, when it is shown.
    void scrollTo(const TreeNode* node);
    /// @brief Opens the parents of the node, then scrolls its row into view.
    void reveal(TreeNode* node);
    /// @brief Opens or closes every node that has children, without signals.
    void expandAll();
    void collapseAll();

    /// @brief Show only the nodes whose text contains this (the case of ASCII letters does not count) and the parents that
    ///        lead to them, dimmed and open. Which nodes are expanded is kept for when the filter is taken off (empty text).
    void setFilter(const String& text);
    const String& filter() const
    {
        return filter_;
    }
    /// @brief How many nodes match the filter; 0 without one.
    int filterMatchCount();

    /// @brief Let F2 change the text of the selected node in its row (off by default).
    void setRenameEnabled(bool on)
    {
        renameEnabled_ = on;
    }
    bool renameEnabled() const
    {
        return renameEnabled_;
    }
    /// @brief Opens a text field on the row of the node: Enter or a click elsewhere keeps the text, Escape does not.
    ///        False when the node has no row (a closed parent, a filter).
    bool beginRename(TreeNode* node);
    /// @brief The node being renamed; nullptr when none is.
    TreeNode* renamingNode() const
    {
        return renaming_;
    }
    bool isRenaming() const
    {
        return renaming_ != nullptr;
    }
    /// @brief Closes the field and leaves the text as it was.
    void cancelRename();
    /// @brief Emitted when the user gave a node another text: the node, which has it already (and the model of the view too),
    ///        and the text it had. An empty text is not taken.
    Signal<TreeNode*, const String&> nodeRenamed;

    /// @brief Emitted when a row is double-clicked.
    Signal<TreeNode*> nodeActivated;
    /// @brief Window-space point at the start of a node's text, for pointing at it.
    bool labelPoint(const TreeNode* node, float& x, float& y);
    /// @brief Window-space rectangle of one of a node's toggles, scrolled into view first.
    bool toggleRect(const TreeNode* node, int index, Rect& out);

    /// @brief Emitted when the selection changes.
    Signal<TreeNode*> selectionChanged;
    /// @brief Emitted when the mouse or the keys changed the rows selected with selectedNode().
    Signal<> selectionSetChanged;
    /// @brief Emitted when a node is expanded.
    Signal<TreeNode*> nodeExpanded;
    /// @brief Emitted when a node is collapsed.
    Signal<TreeNode*> nodeCollapsed;
    /// @brief Emitted when the user clicks a toggle of a node: node, toggle index, new state.
    Signal<TreeNode*, int, bool> toggleChanged;

    /// @brief Where a dragged node lands relative to the row under the pointer.
    enum class DropZone
    {
        Before,
        Inside,
        After
    };

    /// @brief Let rows be dragged onto other rows (off by default). It uses the
    ///        WidgetApp drag and drop, as Outliner does; the view only reports the
    ///        drop, moving the node is up to the handler of nodeDropped.
    void setDragEnabled(bool enabled)
    {
        dragEnabled_ = enabled;
    }
    bool dragEnabled() const
    {
        return dragEnabled_;
    }
    /// @brief Which nodes may be picked up. Unset allows all of them.
    void setDragFilter(ct::Function<bool(TreeNode*)> filter)
    {
        dragFilter_ = std::move(filter);
    }
    /// @brief Where a node may be dropped: dragged, target, zone. The target is null over the
    ///        empty area below the last row. Unset allows every spot but the node's own branch.
    void setDropFilter(ct::Function<bool(TreeNode*, TreeNode*, DropZone)> filter)
    {
        dropFilter_ = std::move(filter);
    }
    /// @brief Emitted when a dragged node is released on a spot the drop filter allows.
    Signal<TreeNode*, TreeNode*, DropZone> nodeDropped;
    /// @brief Take payloads dragged from other widgets (assets onto objects, say):
    ///        the filter says which. Unset, only the view's own nodes are dropped.
    void setExternalDrop(ct::Function<bool(const DragPayload&)> accept)
    {
        externalAccept_ = std::move(accept);
    }
    /// @brief Emitted when an outside payload is dropped: the payload and the node
    ///        under the pointer (nullptr below the last row).
    Signal<const DragPayload&, TreeNode*> externalDropped;

    Vec2f sizeHint() const override;
    void layout() override;
    void paint(PaintContext& ctx) override;
    void onContextMenu(float x, float y) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseScroll(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseLeave() override;
    void onKeyPress(KeyEvent& e) override;

    bool isDragSource() const override;
    DragPayload onDragBegin() override;
    void onDragEnd(bool accepted) override;
    bool acceptsDrop(const DragPayload& p) override;
    void onDropReceive(const DragPayload& p) override;

private:
    friend class TreeNode;
    struct DropSpot
    {
        int row = -1;
        DropZone zone = DropZone::Inside;
        TreeNode* target = nullptr;
        bool valid = false;
    };
    DropSpot dropSpotAt(float localY);
    void endDrag();
    struct FlatRow
    {
        TreeNode* node;
        int depth;
        bool open;  // its children are shown
        bool match; // false: only there to lead to a node the filter found
    };

    float toggleSlot() const;
    float toggleEdge(const Rect& abs) const;
    int toggleAt(const Rect& abs, const TreeNode* node, float x) const;
    void showToggleTip(MouseEvent& e);

    void rebuildFlat();
    void forgetNode(TreeNode* n);
    void reportLostSelection();
    int rowOf(const TreeNode* n) const;
    void scrollToRow(int row);
    void flattenNode(TreeNode* n, int depth);
    bool flattenMatches(TreeNode* n, int depth);
    void setAllExpanded(bool on);
    void selectRows(int from, int to);
    float labelX(const FlatRow& row) const;

    class RenameInput;
    void finishRename(bool keep, bool refocus);
    void placeRename();
    void refocusAfterRename();
    float maxScroll() const;
    // Track and thumb of the vertical scrollbar; false when every row fits.
    bool scrollbar(Rect& track, Rect& thumb) const;

    ct::Vector<TreeNode*> roots_;
    ct::Vector<FlatRow> flatRows_;
    TreeNode* selected_ = nullptr;
    ct::Vector<TreeNode*> extra_;
    bool multiSelect_ = false;
    bool selectionLost_ = false;
    TreeNode* lead_ = nullptr; // the end of the rows taken with Shift that moves
    String filter_;
    int matches_ = 0;
    bool renameEnabled_ = false;
    TreeNode* renaming_ = nullptr;
    RenameInput* renameInput_ = nullptr;
    TreeModel* model_ = nullptr;
    AbstractItemModel::Connections modelSlots_;
    void detachModel();
    void syncModel();
    TreeNode* syncNode(TreeModel::Node* source, TreeNode* parent);
    void updateModelNode(TreeNode* node, const TreeModel::Node* source);
    ct::HashMap<AbstractItemModel::ItemId, TreeNode*> modelNodes_;
    float scrollOffset_ = 0.0f;
    float rowHeight_ = 24.0f;
    float indent_ = 16.0f;
    float barW_ = 8.0f;             // the thickness of its bar: the theme's (ScrollBar::thickness()) at the last layout, 8 before
    unsigned int revisionSeen_ = 0; // revision the rows were built from
    bool flatDirty_ = true;
    bool draggingBar_ = false;
    float barGrab_ = 0.0f;

    bool dragEnabled_ = false;
    ct::Function<bool(TreeNode*)> dragFilter_;
    ct::Function<bool(TreeNode*, TreeNode*, DropZone)> dropFilter_;
    ct::Function<bool(const DragPayload&)> externalAccept_;
    TreeNode* dragCandidate_ = nullptr; // the row pressed, before the drag starts
    TreeNode* dragNode_ = nullptr;
    DropSpot dropSpot_;
    int hoverRow_ = -1;
    float hoverX_ = 0.0f;
    ElideMemos memos_; // the label (column 0) and the second text (column 1) of the rows in sight: measured once, kept while text, room and font hold
};

// ═════════════════════════════════════════════════════════════════════════════
//  PropertyGrid
// ═════════════════════════════════════════════════════════════════════════════
class SpinSlider;

class PropertyGrid : public Widget, public LineClipTarget
{
public:
    IG_WIDGET_CLASS(PropertyGrid, Widget);

    PropertyGrid();
    ~PropertyGrid() override;

    /// @brief Add a section header.
    int addSection(const String& title);
    /// @brief Add a string property.
    int addString(const String& name, const String& value,
            ct::Function<void(const String&)> onChange = nullptr, const String& desc = "");
    /// @brief Add a float property with range.
    int addFloat(const String& name, float value, float minVal, float maxVal,
            ct::Function<void(float)> onChange = nullptr, const String& desc = "");
    /// @brief Add an integer property with range.
    int addInt(const String& name, int value, int minVal, int maxVal,
            ct::Function<void(int)> onChange = nullptr, const String& desc = "");
    /// @brief Add a boolean toggle property.
    int addBool(const String& name, bool value, ct::Function<void(bool)> onChange = nullptr,
            const String& desc = "");
    /// @brief Add a color property with picker.
    int addColor(const String& name, const Color& value,
            ct::Function<void(const Color&)> onChange = nullptr, const String& desc = "");
    /// @brief Add a combo-box property.
    int addCombo(const String& name, const ct::Vector<String>& options, int selected,
            ct::Function<void(int)> onChange = nullptr, const String& desc = "");
    /// @brief Add a 2D vector property with range.
    int addVec2(const String& name, float x, float y, float minVal, float maxVal,
            ct::Function<void(float, float)> onChange = nullptr, const String& desc = "");
    /// @brief Add a 3D vector property with range.
    int addVec3(const String& name, float x, float y, float z, float minVal, float maxVal,
            ct::Function<void(float, float, float)> onChange = nullptr, const String& desc = "");
    /// @brief Add a 4D vector property with range.
    int addVec4(const String& name, float x, float y, float z, float w, float minVal, float maxVal,
            ct::Function<void(float, float, float, float)> onChange = nullptr,
            const String& desc = "");
    /// @brief Add a clickable button property.
    int addButton(const String& name, ct::Function<void()> onClick = nullptr,
            const String& desc = "");
    /// @brief The icon before the words of a button row.
    void setButtonIcon(int row, IconId icon);
    /// @brief A command of one row: an icon at its right end, or at the end of the title of a section.
    void addRowAction(int row, IconId icon, const String& tooltip, ct::Function<void()> onClick);
    /// @brief Add a visual separator row.
    int addSeparator();
    /// @brief Add a min/max range slider property. On the selected row Left and Right move one end of it, by the row's
    ///        setDragStep value or else 1/100 of the range (Shift: ten times more): the end last taken with the mouse,
    ///        or the lower one; with Ctrl the other end. A press that changes it calls onChange and propertyChanged.
    int addRange(const String& name, float lo, float hi, float minVal, float maxVal,
            ct::Function<void(float, float)> onChange = nullptr, const String& desc = "");

    /// @brief Set a string property value by row.
    void setString(int row, const String& v);
    /// @brief Set a float property value by row.
    void setFloat(int row, float v);
    /// @brief Set an integer property value by row.
    void setInt(int row, int v);
    /// @brief Set a boolean property value by row.
    void setBool(int row, bool v);
    /// @brief Set a color property value by row.
    void setColor(int row, const Color& c);
    /// @brief Set a combo-box selection by row.
    void setCombo(int row, int idx);
    /// @brief Replace the options of a combo-box row and select one of them.
    void setComboOptions(int row, const ct::Vector<String>& options, int idx);
    /// @brief Set a Vec2 property value by row.
    void setVec2(int row, float x, float y);
    /// @brief Set a Vec3 property value by row.
    void setVec3(int row, float x, float y, float z);
    /// @brief Set a Vec4 property value by row.
    void setVec4(int row, float x, float y, float z, float w);
    /// @brief Set a range property value by row.
    void setRange(int row, float lo, float hi);

    /// @brief How much a drag changes a number or vector row per pixel (0, the default, spreads the
    ///        whole range over the field). Shift drags ten times slower and Ctrl ten times faster.
    void setDragStep(int row, float perPixel);
    /// @brief Make a vector row hold whole numbers: its components are drawn without decimals and a drag or a typed
    ///        number is rounded to the nearest integer (a Vector2i).
    void setIntegerVector(int row, bool integer);
    /// @brief What is drawn before the numbers of a vector row in place of X, Y, Z, W ("W" and "H" of a size).
    void setVectorLabels(int row, const char* first, const char* second, const char* third = "Z", const char* fourth = "W");
    /// @brief Set the unit drawn after the number of a float or int row (addFloat and addInt take
    ///        it from the row name when that ends with the unit in brackets, "Length (m)").
    void setSuffix(int row, const String& suffix);
    /// @brief Let the number of a float or int row go past its range typed or dragged.
    void setAllowOutOfRange(int row, bool greater, bool lesser);
    /// @brief True while a value is typed or dragged, so the application does not overwrite it.
    bool isEditing() const;
    /// @brief Emitted when any property value changes.
    Signal<int> propertyChanged;

    /// @brief Mark a row as changed from its default (a bar at the left edge, in the focus colour). Off by default.
    void setRowMarked(int row, bool marked);
    /// @brief Put a dot at the left of a row whose value is not the one it starts with. With the pointer over the row it
    ///        is the reset icon, and a click there emits resetRequested. It needs the room of setLabelInset.
    void setRowChanged(int row, bool changed);
    bool rowChanged(int row) const
    {
        return row >= 0 && row < (int) rows_.size() && rows_[row].changed;
    }
    void setResetIcon(IconId icon)
    {
        resetIcon_ = icon;
        markDirty();
    }
    Signal<int> resetRequested;
    /// @brief The icon before the title of a section.
    void setSectionIcon(int row, IconId icon, const Color& tint);
    /// @brief The same as setSectionExpanded.
    void setSectionOpen(int row, bool open);
    /// @brief How much of the width the names have (0.4), and where they start (8 pixels).
    void setLabelRatio(float ratio)
    {
        labelRatio_ = ratio;
        markDirty();
    }
    float labelRatio() const
    {
        return labelRatio_;
    }
    /// @brief Whether the line between the names and the values can be dragged; labelRatioChanged is for the ones a person moves.
    void setLabelDraggable(bool on)
    {
        labelDraggable_ = on;
    }
    Signal<float> labelRatioChanged;
    /// @brief The command of the row under the pointer; -1 for none.
    int hoveredAction() const
    {
        return hoveredAction_;
    }
    void setLabelInset(float pixels)
    {
        labelInset_ = pixels;
        markDirty();
    }
    bool rowMarked(int row) const
    {
        return row >= 0 && row < (int) rows_.size() && rows_[row].marked;
    }
    /// @brief The row under a window-space y; -1 outside the rows.
    int rowAt(float y) const;

    /// @brief Take every row out, to fill the grid again. It may be called from the callback of a row or from propertyChanged:
    ///        the gesture that ran it ends there. The filter and the options stay.
    void clearRows();
    int rowCount() const
    {
        return static_cast<int>(rows_.size());
    }
    /// @brief The row selected with a click or the arrows; -1 when none is.
    int selectedRow() const
    {
        return selectedRow_;
    }
    /// @brief Show only the rows whose name contains this (the case of ASCII letters does not count), with their section shown
    ///        open; a section whose name does shows all of its rows. Empty: every row, the sections as they were.
    void setFilter(const String& text);
    const String& filter() const
    {
        return filter_;
    }
    /// @brief Open or close a section, without the signal.
    void setSectionExpanded(int row, bool expanded);
    bool sectionExpanded(int row) const;
    /// @brief Emitted when the user opens or closes a section: its row, the new state.
    Signal<int, bool> sectionToggled;
    /// @brief Open the section of the row and scroll until it is in sight; false when the filter hides it.
    bool revealRow(int row);
    /// @brief Draw a button on the marked rows (setRowMarked) that asks for the default value back (off by default). The
    ///        application sets the value and takes the mark off in resetRequested.
    void setResetButtons(bool on);
    bool resetButtons() const
    {
        return resetButtons_;
    }
    /// @brief Window-space rectangle of the reset button of a row; false when it has none in sight.
    bool resetRect(int row, Rect& out) const;

    /// @brief Window-space rectangle of a row; false when it is hidden (a collapsed section) or scrolled out of the grid.
    bool rowRect(int row, Rect& out) const;
    /// @brief Like rowRect, cut to the part of the grid that shows rows.
    bool visibleRowRect(int row, Rect& out) const;
    /// @brief The name of a row; empty for a bad row.
    const String& rowName(int row) const;
    /// @brief The value of a row as text; false for a section, a button or a separator.
    bool rowValueText(int row, String& out) const;

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseLeave() override;
    void onMouseScroll(MouseEvent& e) override;
    void onKeyPress(KeyEvent& e) override;
    void onTextInput(KeyEvent& e) override;
    void onFocusLost() override;
    bool wantsTextInput() const override { return editing_; }

    // Public for ColorPickerPopup_ internal access
    enum class PropType
    {
        Section,
        String,
        Float,
        Int,
        Bool,
        Color,
        Combo,
        Vec2,
        Vec3,
        Vec4,
        Button,
        Separator,
        Range
    };

    // ── Per-type value structs ───────────────────────────────────────────
    struct PropSection
    {
        bool expanded = true;
        IconId icon = IconId::None;
        Color tint = { 255, 255, 255, 255 };
    };
    struct PropString
    {
        String value;
        ct::Function<void(const String&)> onChange;
    };
    // Float and int rows host a SpinSlider child (the number field with the bar under it); `spin`
    // belongs to the grid.
    struct PropFloat
    {
        float value = 0.f, min = 0.f, max = 1.f;
        ct::Function<void(float)> onChange;
        SpinSlider* spin = nullptr;
    };
    struct PropInt
    {
        int value = 0, min = 0, max = 100;
        ct::Function<void(int)> onChange;
        SpinSlider* spin = nullptr;
    };
    struct PropBool
    {
        bool value = false;
        ct::Function<void(bool)> onChange;
    };
    struct PropColor
    {
        Color value = { 255, 255, 255, 255 };
        ct::Function<void(const Color&)> onChange;
    };
    struct PropCombo
    {
        ct::Vector<String> options;
        int index = 0;
        ct::Function<void(int)> onChange;
    };
    struct PropVec
    {
        float value[4] = { 0, 0, 0, 0 };
        int components = 2;
        float min = 0.f, max = 1.f;
        bool integer = false;
        const char* labels[4] = { "X", "Y", "Z", "W" };
        ct::Function<void(float, float)> onChange2;
        ct::Function<void(float, float, float)> onChange3;
        ct::Function<void(float, float, float, float)> onChange4;
    };
    struct PropButton
    {
        ct::Function<void()> onClick;
        IconId icon = IconId::None;
    };
    struct PropSeparator
    {
    };
    struct PropRange
    {
        float lo = 0, hi = 1, min = 0, max = 1;
        ct::Function<void(float, float)> onChange;
    };

    using PropData = std::variant<PropSection, PropString, PropFloat, PropInt, PropBool, PropColor,
            PropCombo, PropVec, PropButton, PropSeparator, PropRange>;

    struct RowAction
    {
        IconId icon = IconId::None;
        String tooltip;
        ct::Function<void()> onClick;
    };
    struct PropRow
    {
        PropType type;
        String name;
        String description;
        PropData data;
        float dragStep = 0.0f; // value per pixel when dragged; 0 = the range over the field width
        bool marked = false;
        bool changed = false;
        ct::Vector<RowAction> actions;
    };

    // ── Typed accessors (convenience) ────────────────────────────────────
    template<typename T>
    T& propData(int row)
    {
        return std::get<T>(rows_[row].data);
    }
    template<typename T>
    const T& propData(int row) const
    {
        return std::get<T>(rows_[row].data);
    }

    ct::Vector<PropRow> rows_; // accessible by ColorPickerPopup_
    /// @brief Set the description panel height.
    void setDescHeight(float h)
    {
        if (descHeight_ == h) return;
        descHeight_ = h;
        markDirty();
        invalidateLayout();
    }

private:
    friend class PropPopup_;
    // Whether a handler took the grid out of the tree or its rows out of the grid: what was going on for a row stops there.
    static bool left(const PropertyGrid* grid, uint32_t seen, uint32_t generation);
    void toggleSection(int row);
    void clampScroll();
    void scrollToRow(int row);
    bool hasReset(int row) const;

    String filter_;
    bool resetButtons_ = false;
    int hoveredReset_ = -1;
    Widget* popup_ = nullptr;      // the popup of a row; it tells when it goes
    uint32_t generation_ = 0;      // counts clearRows()
    ct::Vector<ct::Vector<PropRow>> retired_; // rows taken out, kept until the next paint: the callback of one may be running

    void spinStep(int row, int dir);
    void nudgeRange(int row, int dir, bool coarse, bool other);
    int rangeHandle_ = 0; // the end of the selected range row the keys move: 0 lower, 1 upper
    void startEdit(int row);
    void activateRow(int idx);
    void tabFromEdit(int dir);
    void tabFromSpin(int row, int dir);
    void tabFromRow(int row, int dir);
    bool openNextRow(int from, int dir);
    void leaveByTab(int dir);
    int editOffsetAt(float x) const;
    void leaveEdit(); // the value typed is taken, or dropped when it is no value
    void pressInEdit(const MouseEvent& e, float boxX);
    bool textDragging_ = false;
    float editFieldX_ = 0.f;
    Rect popupRect(int row, float width, float height);
    void openCombo(int row);
    void openColor(int row);
    bool spinFromKeys_ = false; // the number being typed was opened by Enter on the grid
    void commitEdit();
    void cancelEdit();
    void paintNumber(PaintContext& ctx, const Rect& box, const PropVec& data, int component, float textY);
    void paintRow(PaintContext& ctx, const Rect& abs, int idx, float y);
    void paintDescPanel(PaintContext& ctx, const Rect& abs);
    // The room of the icons at the right end of a row; which one is at x (-1 none); whether x is on the line of the names.
    float actionsWidth(const PropRow& row) const;
    int actionAt(int row, float x) const;
    bool overLabelLine(int row, float x) const;
    float gridHeight() const;
    float maxScroll() const;
protected:
    float visibleTotalHeight() const;

private:
    float totalHeight() const;
    const ct::Vector<int>& visibleRows() const; // the cached list: a reference, valid until the rows change
    int hitRow(float localY) const;

    mutable ct::Vector<int> cachedVisibleRows_;
    mutable bool visDirty_ = true;

    int selectedRow_ = -1;
    int hoveredRow_ = -1;
    float scrollOffset_ = 0.f;
    float rowHeight_ = 24.f;
    float labelRatio_ = 0.4f;
    float labelInset_ = 8.f;
    bool labelDraggable_ = false;
    bool draggingLabel_ = false;
    int hoveredAction_ = -1;
    IconId resetIcon_ = IconId::None;
    float descHeight_ = 0.f;

    bool editing_ = false;
    int activeRow_ = -1;
    String editBuf_;
    int editCursor_ = 0;
    IG_LINE_CLIP(editBuf_, editCursor_) // the clipboard keys of the value being edited (TextClip.hpp)
    // The other end of the selection of the value being edited; the same as the cursor: none.
    int editAnchor_ = 0;
    bool editTouched_ = false;
    bool clipHasSelection() const override;
    bool clipHasText() const override;
    String clipSelection() const override;
    void clipReplaceSelection(const String& text) override;
    void clipSelectAll() override;
    bool eraseEditSelection();
    void moveEditCursor(int offset, bool extend);
    float editScroll_ = 0.f; // how far the text being edited is moved to the left (kept between frames)

    // What paint worked out for the texts it prints (PaintContext::printElided): a few for each row, and
    // one for the name and one for the text of the description panel.
    ct::Vector<ElideMemo> memos_;
    String textScratch_;
    ElideMemo descNameMemo_;
    ElideMemo descTextMemo_;

    SpinSlider* makeSpin(int row, double value, double minimum, double maximum, bool integer,
            const String& name);
    void spinChanged(int row, double value);
    void placeSpins(float gridY, float gh);
    int typing_ = 0; // SpinSliders with their text field open

    bool draggingSlider_ = false;
    float dragStartX_ = 0.f;
    float dragStartVal_ = 0.f;
    int dragComponent_ = 0;
};

// ═════════════════════════════════════════════════════════════════════════════
//  ColorPicker
// ═════════════════════════════════════════════════════════════════════════════
class ColorPicker : public Widget
{
public:
    IG_WIDGET_CLASS(ColorPicker, Widget);

    ColorPicker();
    ~ColorPicker() override;

    /// @brief Set the picker color.
    void setColor(const Color& c);
    /// @brief Get the current color.
    Color color() const;

    /// @brief Show or hide the alpha channel bar.
    void setShowAlpha(bool show)
    {
        showAlpha_ = show;
        markDirty();
    }
    /// @brief Check if the alpha bar is shown.
    bool showAlpha() const
    {
        return showAlpha_;
    }

    /// @brief Emitted when the color changes, on every step of a drag.
    Signal<Color> colorChanged;
    /// @brief Emitted once when a drag that changed the color ends: one edit, for undo.
    Signal<Color> colorCommitted;

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseScroll(MouseEvent& e) override;
    void onKeyPress(KeyEvent& e) override;

private:
    enum DragTarget
    {
        DragNone,
        DragWheel,
        DragValueBar,
        DragAlphaBar
    };
    Color dragStart_; // the color when the drag began

    float wheelRadius(const Rect& abs) const;
    float wheelCenterX(const Rect& abs) const;
    float wheelCenterY(const Rect& abs) const;
    Rect valueBarRect(const Rect& abs) const;
    Rect alphaBarRect(const Rect& abs) const;
    Rect previewRect(const Rect& abs) const;
    Rect hexRect(const Rect& abs) const;

    void updateFromWheel(float mx, float my, const Rect& abs);
    void updateFromValueBar(float my, const Rect& abs);
    void updateFromAlphaBar(float my, const Rect& abs);
    void adjustColor(float hue, float value);

    static Color hsvToRgb(float h, float s, float v, float a);
    static void rgbToHsv(const Color& c, float& h, float& s, float& v);

    float hue_ = 0.f;
    float sat_ = 0.5f;
    float val_ = 1.f;
    float alpha_ = 1.f;
    bool showAlpha_ = false;
    DragTarget dragTarget_ = DragNone;

    // The wheel and the bars are rendered per pixel at twice the size into
    // textures, so their edges are anti-aliased and the gradients continuous.
    void releaseTextures();
    TextureHandle buildWheelTexture(float radius);
    TextureHandle buildBarTexture(int height, bool alphaBar);
    TextureHandle wheelTex_{};
    TextureHandle valueTex_{};
    TextureHandle alphaTex_{};
    float wheelTexRadius_ = 0.f;
    float wheelTexVal_ = -1.f;
    float barTexHue_ = -1.f;
    float barTexSat_ = -1.f;
    float barTexVal_ = -1.f;
    int barTexHeight_ = 0;
    ct::Vector<unsigned char> texPixels_;
};


// ═════════════════════════════════════════════════════════════════════════════
//  ColorButton — a swatch of a color that opens a ColorPicker
//
//    auto* tint = row->createChild<ColorButton>(Color(255, 128, 0, 255));
//    tint->setShowAlpha(true);
//    tint->colorChanged.connect([](Color c) { ... });     // live, while picking
//    tint->colorCommitted.connect([](Color c) { ... });   // once per drag: undo
//
//  The swatch shows the color over a checkerboard, so its alpha reads, and its
//  hex beside it when there is room. A click opens the picker in a popup below
//  (above when there is no room), which closes with a click outside.
// ═════════════════════════════════════════════════════════════════════════════
class ColorButton : public Widget
{
public:
    IG_WIDGET_CLASS(ColorButton, Widget);

    explicit ColorButton(const Color& color = Color(255, 255, 255, 255));

    /// @brief Set the color without emitting a signal.
    void setColor(const Color& color);
    /// @brief Get the color.
    const Color& color() const
    {
        return color_;
    }
    /// @brief Let the picker edit the alpha too (off by default).
    void setShowAlpha(bool show)
    {
        if (showAlpha_ == show) return;
        showAlpha_ = show;
        markDirty();
        invalidateLayout();
    }
    bool showAlpha() const
    {
        return showAlpha_;
    }
    /// @brief Open the picker.
    void openPicker();
    /// @brief The picker while it is open, nullptr otherwise.
    ColorPicker* picker() const;

    /// @brief Emitted on every change while picking.
    Signal<Color> colorChanged;
    /// @brief Emitted when a drag in the picker ends having changed the color.
    Signal<Color> colorCommitted;

    /// @brief Room for the swatch and the whole hex (#RRGGBB, or #RRGGBBAA with alpha).
    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;

private:
    Color color_;
    bool showAlpha_ = false;
    Widget* popup_ = nullptr; // ours while WidgetApp shows it
};

} // namespace retained
} // namespace ig
