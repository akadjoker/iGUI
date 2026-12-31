#pragma once
#include "IconAtlas.hpp"
#include "ItemModel.hpp"
#include "TextClip.hpp"
#include "Widget.hpp"
#include <ct/function.hpp>
#include <ct/hashset.hpp>
#include <ct/vector.hpp>
#include <igui/widgets/String.hpp>
#include <numeric>

namespace ig
{
namespace retained
{
// The memos (ElideMemo) of the cells of a grid that are in sight, and of its headers. A table of `rows` by
// `cols`, found by the position of the row in the list (not in the window: a row keeps its slot as the
// list scrolls) and the column, each modulo the table, so as many as the cells in sight and no more:
// what it holds is bounded by them, not by the rows of the grid. A slot is only used while the text, the
// room and the font are the ones it was made for (PaintContext::printElided), so the one a different row
// takes over is made again, and nothing in it can be taken for what is not.
class ElideMemos
{
public:
    /// Makes room for @p rows by @p cols cells in sight. What it holds is lost when it has to grow, or
    /// when it is more than four times what is asked for.
    void reserve(int rows, int cols)
    {
        if (rows < 1) rows = 1;
        if (cols < 1) cols = 1;
        if (rows <= rows_ && cols <= cols_ && rows_ * cols_ <= 4 * rows * cols) return;
        rows_ = rows;
        cols_ = cols;
        cells_.clear();
        cells_.resize(static_cast<size_t>(rows_) * static_cast<size_t>(cols_));
        headers_.clear();
        headers_.resize(static_cast<size_t>(cols_));
    }
    /// The memos of the row at position @p row of the list (never negative): cols() of them, the one
    /// of column c at c % cols() (a paint walks the columns counting round, and divides once a row).
    ElideMemo* row(int row)
    {
        return &cells_[static_cast<size_t>(row % rows_) * static_cast<size_t>(cols_)];
    }
    /// How many columns a row of memos has.
    int cols() const
    {
        return cols_;
    }
    ElideMemo& header(int col)
    {
        return headers_[static_cast<size_t>(col % cols_)];
    }
    /// How many cells it has room for.
    size_t capacity() const
    {
        return cells_.size();
    }

private:
    ct::Vector<ElideMemo> cells_;
    ct::Vector<ElideMemo> headers_;
    int rows_ = 0;
    int cols_ = 0;
};

// ═════════════════════════════════════════════════════════════════════════════
//  DataGrid — spreadsheet table with sortable columns, inline edit,
//             checkboxes, multi-select, zebra stripes
// ═════════════════════════════════════════════════════════════════════════════
class DataGrid : public Widget, public LineClipTarget
{
public:
    IG_WIDGET_CLASS(DataGrid, Widget);

    /// @brief Sort order for column headers.
    enum class SortOrder
    {
        None,
        Ascending,
        Descending
    };

    DataGrid();
    ~DataGrid() override;

    /// @brief Add a column with name, width and sortability.
    int addColumn(const String& name, float width, bool sortable = true);
    /// @brief Set a column's width.
    void setColumnWidth(int col, float w);
    /// @brief The width a column has now, which is what painting, hit testing and the scroll range use:
    ///        its own width, or its share of the room when it stretches.
    float columnWidth(int col) const;
    /// @brief Make a column stretch (like QHeaderView::Stretch): the stretching columns share
    ///        equally the width the other columns leave over in the grid, and follow the grid as
    ///        it is resized. The width given to a column (addColumn, setColumnWidth) is the least
    ///        it gets: when the columns do not fit in the grid the stretching ones keep it, and
    ///        the grid scrolls sideways as it does for columns that do not stretch. A stretching
    ///        column is not resized by dragging, as in Qt: its edge is not a resize edge (a press
    ///        on it is a press on the header, the column's or its neighbour's, wherever it falls).
    ///        The columns end where the vertical scroll bar begins (8 pixels from the right edge) when
    ///        the rows need it, and fill the whole width when they do not. Off by default.
    void setColumnStretch(int col, bool stretch);
    /// @brief Whether a column was asked to stretch (not whether it is the last and stretches
    ///        because of setStretchLastColumn).
    bool columnStretch(int col) const;
    /// @brief Stretch the last column, whichever it is as columns are added (like
    ///        QHeaderView::setStretchLastSection): it is a stretching column for everything
    ///        setColumnStretch says. Off by default.
    void setStretchLastColumn(bool stretch);
    /// @brief Whether the last column stretches because of setStretchLastColumn.
    bool stretchLastColumn() const
    {
        return stretchLast_;
    }
    /// @brief Set a column as read-only.
    void setColumnReadOnly(int col, bool ro);

    /// @brief Add a row with cell values.
    int addRow(const ct::Vector<String>& cells);
    /// @brief Set a cell value.
    void setCell(int row, int col, const String& value);
    /// @brief Get a cell value.
    String cell(int row, int col) const;
    /// @brief Remove a row by index.
    void removeRow(int row);
    /// @brief Clear all rows.
    void clearRows();

    /// @brief Check if a row's checkbox is checked.
    bool isRowChecked(int row) const;
    /// @brief Set a row's checkbox state.
    void setRowChecked(int row, bool checked);
    /// @brief Get indices of all checked rows.
    ct::Vector<int> checkedRows() const;

    /// @brief Select a single row.
    void setSelectedRow(int row);
    /// @brief Deselect all rows.
    void clearSelection();
    /// @brief Check if a row is selected.
    bool isSelected(int row) const;
    /// @brief Get the primary selected row index.
    int selectedRow() const
    {
        return selectedRow_;
    }
    /// @brief Get all selected row indices.
    const ct::Vector<int>& selectedRows() const
    {
        return selectedRows_;
    }
    /// @brief Set a data model (overrides internal row storage).
    void setModel(AbstractItemModel* model);
    /// @brief Get the attached data model.
    AbstractItemModel* model() const
    {
        return model_;
    }
    /// @brief Enable multi-row selection.
    void setMultiSelect(bool m)
    {
        multiSelect_ = m;
    }
    /// @brief Show checkbox column.
    void setShowCheckboxes(bool s)
    {
        showCheckboxes_ = s;
        invalidateColumns();
        markDirty();
    }
    /// @brief Enable alternating row colors.
    void setZebraStripes(bool z)
    {
        zebraStripes_ = z;
        markDirty();
    }
    /// @brief Set the entire grid as read-only.
    void setReadOnly(bool r)
    {
        readOnly_ = r;
    }

    /// @brief Emitted when row selection changes.
    Signal<int> selectionChanged;
    /// @brief Emitted when a column sort is applied.
    Signal<int> columnSorted;
    /// @brief Emitted when a cell is edited (row, col).
    Signal<int, int> cellEdited;
    /// @brief Emitted when a row checkbox changes.
    Signal<int, bool> rowCheckChanged;

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseLeave() override;
    void onMouseScroll(MouseEvent& e) override;
    void onKeyPress(KeyEvent& e) override;
    void onTextInput(KeyEvent& e) override;
    bool wantsTextInput() const override { return editing_; }

private:
    struct Column
    {
        String name;
        float width = 100.f; // the least it has when it stretches
        float minWidth = 40.f;
        bool sortable = true;
        bool readOnly = false;
        bool stretch = false;
    };
    struct Row
    {
        ct::Vector<String> cells;
        bool checked = false;
    };

    void rebuildSortOrder() const;
    void sortByColumn(int col) const;
    void ensureSortOrder() const
    {
        if (sortDirty_) rebuildSortOrder();
    }
    void startEdit(int row, int col);
    void commitEdit();
    void cancelEdit();
    // The width of every column and their total, worked out once and kept until a column changes:
    // the one place that says how wide a column is (colW_ is read by nothing else).
    void ensureColumns() const;
    void invalidateColumns()
    {
        colDirty_ = true;
    }
    void reserveMemos(const Rect& abs); // sizes memos_ for the cells in sight
    float totalColumnsWidth() const;
    float minColumnsWidth() const; // the checkbox column and the own width of every column
    float columnX(int col) const;
    int hitColumn(float localX) const;
    int hitRow(float localY) const;
    int hitResizeEdge(float localX) const;
    int displayRow(int idx) const;
    float contentX() const
    {
        return showCheckboxes_ ? checkboxColW_ : 0.f;
    }

    ct::Vector<Column> columns_;
    ElideMemos memos_; // what paint worked out for the text of the cells and headers in sight
    bool stretchLast_ = false;
    mutable ct::Vector<float> colW_;
    mutable float colTotal_ = 0.f;  // the checkbox column and every column
    mutable float colGridW_ = -1.f; // the width and the height of the grid, the height of the rows and the
    mutable float colGridH_ = -1.f; // header colW_ and the view were worked out for
    mutable float colContentH_ = -1.f;
    mutable float colHeaderH_ = -1.f;
    mutable float colBarW_ = 8.f; // and the thickness of the scroll bars (ScrollBar::thickness())
    mutable float viewW_ = 0.f;     // the part of the grid that shows cells: what the scroll bars leave
    mutable float viewH_ = 0.f;
    mutable bool vbar_ = false;     // the scroll bars that are shown (the content is bigger than the view)
    mutable bool hbar_ = false;
    mutable bool colDirty_ = true;
    ct::Vector<Row> rows_;
    mutable ct::Vector<int> sortedIndices_;
    mutable bool sortDirty_ = true; // rows changed: the order is rebuilt before it is read

    int selectedRow_ = -1;
    ct::Vector<int> selectedRows_;
    ct::HashSet<int> selectedSet_; // O(1) lookup for isSelected
    int hoveredRow_ = -1;
    int hoveredCol_ = -1;

    bool multiSelect_ = false;
    bool showCheckboxes_ = false;
    bool zebraStripes_ = true;
    bool readOnly_ = false;

    float rowHeight_ = 24.f;
    float headerHeight_ = 28.f;
    float checkboxColW_ = 24.f;
    mutable float scrollX_ = 0.f; // kept inside the content by ensureColumns
    mutable float scrollY_ = 0.f;

    int sortCol_ = -1;
    SortOrder sortOrder_ = SortOrder::None;

    bool editing_ = false;
    int editRow_ = -1;
    int editCol_ = -1;
    String editBuf_;
    String editStart_; // as it was when the edit began
    int editCursor_ = 0;
    IG_LINE_CLIP(editBuf_, editCursor_) // the clipboard keys of the cell being edited (TextClip.hpp)
    float editScroll_ = 0.f; // how far the text of the edited cell is moved left to keep the cursor in sight

    int resizeCol_ = -1;
    float resizeStartX_ = 0.f;
    float resizeStartW_ = 0.f;

    bool hScrollDrag_ = false;
    float hScrollDragStartX_ = 0.f;
    float hScrollDragStartSX_ = 0.f;
    bool vScrollDrag_ = false;
    float vScrollDragStartY_ = 0.f;
    float vScrollDragStartSY_ = 0.f;

    // Double-click detection (per-instance)
    uint32_t lastClickTime_ = 0;
    int lastClickRow_ = -1;

    // Model/View
    void rememberModelSelection();
    void modelChanged(const AbstractItemModel::Change& change);
    AbstractItemModel::ItemId modelRowId(int row) const;
    AbstractItemModel::ItemId selectedId_ = 0;
    AbstractItemModel::ItemId editId_ = 0;
    ct::Vector<AbstractItemModel::ItemId> selectedIds_;
    AbstractItemModel* model_ = nullptr;
    AbstractItemModel::Connections modelSlots_;
    void detachModel();

    // Model data accessors (use model if set, otherwise internal rows_)
    int modelRowCount() const;
    int modelColCount() const;
    String modelCell(int row, int col) const;
    // The same text without a copy when the grid holds the rows itself; a model's comes by value
    // into `scratch`.
    const String& cellRef(int row, int col, String& scratch) const;
    String modelHeader(int col) const;
    bool modelIsChecked(int row) const;
    bool modelIsEditable(int row, int col) const;
};

// ═════════════════════════════════════════════════════════════════════════════
//  TreeGrid — hierarchical table (tree + columns)
// ═════════════════════════════════════════════════════════════════════════════
class TreeGrid : public Widget, public LineClipTarget
{
public:
    IG_WIDGET_CLASS(TreeGrid, Widget);

    /// @brief What the text of the value column of a node is: its colour is the one the code editor gives the same kind of
    ///        token (SyntaxHighlighter::paletteColor, dark or light by the theme), unless setKindColor changed it.
    enum class ValueKind : uint8_t
    {
        None,    ///< the column's own colour
        Integer, ///< Number
        Float,   ///< Number
        String,  ///< String
        Bool,    ///< Keyword
        Enum,    ///< Type
        Time,    ///< Function
        Invalid, ///< Error, faded: null, NaN, infinity
        Bytes,   ///< Comment: bytes and arrays shown as a summary
    };
    static constexpr int ValueKindCount = 9;

    enum class CheckState : uint8_t
    {
        Unchecked,
        Partial, ///< some of what is under it is checked, and some is not
        Checked
    };

    struct Node
    {
        ct::Vector<String> cells;
        ct::Vector<Node*> children;
        Node* parent = nullptr;
        TreeGrid* owner_ = nullptr;
        int depth = 0;
        bool expanded = true;
        bool readOnly = false;
        uint32_t markedCells = 0; // a bit for each marked column (setCellMarked)
        String key;               // the application's own name for the node; the grid does not look at it
        IconId iconId = IconId::None;
        /// Tint of the icon: alpha 0 (the default) follows the theme's iconColor, so a sprite icon recolours with the theme; a colour wins.
        Color iconColor = Color(0, 0, 0, 0);
        /// A bar at the left of the node's row and of every row under it, at the node's indent (alpha 0: none).
        Color groupColor = Color(0, 0, 0, 0);
        /// The background of the row, under the selection (alpha 0: none).
        Color rowColor = Color(0, 0, 0, 0);
        /// The text of the cells, but a value cell with a kind keeps the kind's colour (alpha 0: the grid's).
        Color textColor = Color(0, 0, 0, 0);
        bool bold = false;
        /// The text at half its alpha (a zero, a default).
        bool dimmed = false;
        ValueKind valueKind = ValueKind::None;
        /// The node has children that are not made yet: it shows an arrow, and the first time it is expanded the grid's child
        /// provider (setChildProvider) makes them.
        bool lazyChildren = false;
        /// Shown when the pointer rests on the row (empty: none).
        String tooltip;
        /// The application's own: which part of its data the node shows.
        uint64_t tag = 0;

        /// @brief Add a child node with cell data.
        Node* addChild(const ct::Vector<String>& cellData);
        /// @brief Set whether this node is expanded or collapsed; expanding a lazy node makes its children.
        void setExpanded(bool e);
        /// @brief Change the text of a cell in place (the row, its expansion and the selection stay).
        void setCell(int col, const String& text);
        /// @brief Delete the children; the node keeps its row. With @p lazy the node closes and keeps its arrow; the next expand makes them again.
        ///        A selected node among them is no longer selected (no signal).
        void clearChildren(bool lazy = false);
        /// @brief The box of the node (setShowCheckboxes); that of a node with children follows theirs, unless setCheckFollows(false).
        CheckState checkState() const;
        /// @brief Check or uncheck the node and all that is under it; no signal. Children made later start checked under a
        ///        checked node, so a lazy node can be checked before it has any. A partial node whose children are cleared to be
        ///        made again stays partial; they start unchecked, and which ones were checked is for the application to put back.
        void setChecked(bool checked);

        /// @brief Draw a cell in the theme's gridCellMarked colour (a value that changed); columns 0 to 31.
        void setCellMarked(int col, bool marked);
        bool cellMarked(int col) const
        {
            return col >= 0 && col < 32 && (markedCells >> col & 1u) != 0;
        }
        /// @brief Whether it can be opened: it has children, or it will when asked for them.
        bool hasRows() const
        {
            return lazyChildren || !children.empty();
        }
        /// @brief Whether its children are shown: a lazy node is closed until it is opened, whatever `expanded` says.
        bool isOpen() const
        {
            return expanded && !lazyChildren;
        }

    private:
        friend class TreeGrid;
        void staleAbove();
        mutable CheckState check_ = CheckState::Unchecked;
        mutable bool checkStale_ = false; // to be made again from the children; then it is so for every node above
        uint32_t pulseStart_ = 0;
        bool pulsing_ = false;
        bool match_ = false;
        bool subMatch_ = false;
        int8_t filterOpen_ = 0;
    };

    TreeGrid();
    ~TreeGrid() override;

    /// @brief Add a root-level node with cell data.
    Node* addRoot(const ct::Vector<String>& cells);
    /// @brief Clear all nodes.
    void clearAll();
    /// @brief Get total visible node count.
    int nodeCount() const;
    /// @brief Rebuild the flat list after structural changes.
    void rebuild()
    {
        rebuildFlatList();
        markDirty();
    }
    /// @brief Get the root nodes.
    const ct::Vector<Node*>& roots() const
    {
        return roots_;
    }

    // ── Columns ───────────────────────────────────────────────────────────
    /// @brief Add a column with name, width and sortability.
    int addColumn(const String& name, float width, bool sortable = true);
    /// @brief Set a column as read-only.
    void setColumnReadOnly(int col, bool ro);
    /// @brief Set a column's own width (never less than its minimum; a width that is not a number is
    ///        ignored), as DataGrid::setColumnWidth does. For a column that stretches it is the least
    ///        the column gets.
    void setColumnWidth(int col, float w);
    /// @brief The width a column has now, which is what painting, hit testing and the scroll range use:
    ///        its own width, or its share of the room when it stretches.
    float columnWidth(int col) const;
    /// @brief Make a column stretch (like QHeaderView::Stretch): the stretching columns share
    ///        equally the width the other columns leave over in the grid, and follow the grid as
    ///        it is resized. The width given to a column (addColumn) is the least it gets: when
    ///        the columns do not fit in the grid the stretching ones keep it, and the grid scrolls
    ///        sideways as it does for columns that do not stretch. A stretching column is not
    ///        resized by dragging, as in Qt: its edge is not a resize edge (a press on it is a
    ///        press on the header, the column's or its neighbour's, wherever it falls). The
    ///        columns end where the vertical scroll bar begins (8 pixels from the right edge) when the
    ///        rows need it, and fill the whole width when they do not. Off by default.
    void setColumnStretch(int col, bool stretch);
    /// @brief Whether a column was asked to stretch (not whether it is the last and stretches
    ///        because of setStretchLastColumn).
    bool columnStretch(int col) const;
    /// @brief Stretch the last column, whichever it is as columns are added (like
    ///        QHeaderView::setStretchLastSection): it is a stretching column for everything
    ///        setColumnStretch says. Off by default.
    void setStretchLastColumn(bool stretch);
    /// @brief Whether the last column stretches because of setStretchLastColumn.
    bool stretchLastColumn() const
    {
        return stretchLast_;
    }
    /// @brief Where the texts of a column that do not fit it are cut (ElideMode::End, the default).
    void setColumnElide(int col, ElideMode mode);
    /// @brief Where a column cuts its texts; End for a column that does not exist.
    ElideMode columnElide(int col) const;

    // ── Selection ─────────────────────────────────────────────────────────
    /// @brief Deselect all nodes.
    void clearSelection();
    /// @brief Make a node the only selected one (also for the keyboard): its ancestors open and the row scrolls into view.
    ///        nullptr clears the selection. selectionChanged is emitted only with notify.
    void selectNode(Node* n, bool notify = false);
    /// @brief Check if a node is selected.
    bool isSelected(Node* n) const;
    /// @brief Get the primary selected node.
    Node* selectedNode() const
    {
        return selectedNode_;
    }
    /// @brief Select a node (nullptr: none) without a signal; with @p reveal, open what it is in and scroll to it.
    void setSelectedNode(Node* n, bool reveal = false);
    /// @brief Get all selected nodes.
    const ct::Vector<Node*>& selectedNodes() const
    {
        return selectedNodes_;
    }

    // ── Config ────────────────────────────────────────────────────────────
    /// @brief Enable multi-node selection.
    void setMultiSelect(bool m)
    {
        multiSelect_ = m;
    }
    /// @brief Enable alternating row colors.
    void setZebraStripes(bool z)
    {
        zebraStripes_ = z;
        markDirty();
    }
    /// @brief The column Return edits (default 0); a double click edits the one under the pointer.
    void setKeyEditColumn(int col)
    {
        keyEditCol_ = col;
    }
    /// @brief Set the entire tree as read-only.
    void setReadOnly(bool r)
    {
        readOnly_ = r;
    }
    /// @brief Show a check box in each node, before its icon. Space turns over those of the selected nodes.
    void setShowCheckboxes(bool show)
    {
        showChecks_ = show;
        markDirty();
    }
    bool showCheckboxes() const
    {
        return showChecks_;
    }
    /// @brief Whether a node and what is under it are checked together (the default). Without it each box is its own
    ///        (what is locked, what is seen).
    void setCheckFollows(bool follows);
    bool checkFollows() const
    {
        return checkFollows_;
    }
    /// @brief The nodes checked (not those that are partial), top to bottom, hidden ones too; with @p leavesOnly those without children.
    ct::Vector<Node*> checkedNodes(bool leavesOnly = false) const;
    /// @brief Set the indent width per depth level.
    void setIndentWidth(float w)
    {
        indentWidth_ = w;
    }

    /// @brief Called the first time a node with lazyChildren is expanded, to add its children (Node::addChild). Without
    ///        one a lazy node expands to nothing.
    void setChildProvider(ct::Function<void(Node*)> provider)
    {
        childProvider_ = std::move(provider);
    }

    // ── Values ────────────────────────────────────────────────────────────
    /// @brief The column whose text takes the colour of the node's valueKind (-1, the default: none).
    void setValueColumn(int col)
    {
        valueColumn_ = col;
        markDirty();
    }
    int valueColumn() const
    {
        return valueColumn_;
    }
    /// @brief The colour of a kind, in place of the editor's (alpha 0: back to the editor's).
    void setKindColor(ValueKind kind, const Color& color);
    /// @brief The colour a kind is drawn with now: setKindColor's, else the editor's for the theme.
    Color kindColor(ValueKind kind) const;

    // ── Change pulse ──────────────────────────────────────────────────────
    /// @brief How long a pulse lasts and its colour at the start (alpha 0, the default: the theme's gridPulse). It fades
    ///        to nothing in that time.
    void setPulse(uint32_t durationMs, const Color& color = Color(0, 0, 0, 0))
    {
        pulseMs_ = durationMs;
        pulseColor_ = color;
    }
    /// @brief Light the row of @p node and let it fade: a value that changed.
    void pulse(Node* node);
    /// @brief Whether the row of @p node is still fading.
    bool isPulsing(const Node* node) const;

    // ── Filter ────────────────────────────────────────────────────────────
    /// @brief Show only the nodes whose cells hold @p text (ASCII case ignored) and the nodes above them, which open; a
    ///        branch without a match is hidden, and a match's own children are closed until the user opens it. The text
    ///        found is marked. The children of a lazy node that are not made yet are not searched. Empty: no filter.
    void setFilter(const String& text);
    const String& filter() const
    {
        return filter_;
    }
    /// @brief The nodes whose own cells hold the filter text.
    int filterMatchCount() const;

    // ── Rows ──────────────────────────────────────────────────────────────
    /// @brief The row height (24 by default).
    void setRowHeight(float h)
    {
        h = h > 4.0f ? h : 4.0f;
        if (rowHeight_ == h) return;
        rowHeight_ = h;
        invalidateColumns();
        markDirty();
        invalidateLayout();
    }
    float rowHeight() const
    {
        return rowHeight_;
    }
    /// @brief The nodes shown, top to bottom, as rows (after the filter and the expansion).
    int visibleRowCount() const;
    /// @brief The node of a shown row, nullptr out of range.
    Node* visibleNode(int row) const;
    /// @brief Window-space rectangle of the row of @p node, false when it is not shown.
    bool rowRect(const Node* node, Rect& out) const;
    /// @brief Scroll so the row of @p node is in sight.
    void scrollTo(const Node* node);

    /// @brief Let a row be dragged out to another widget: @p make fills the payload for the node and says whether it can be
    ///        dragged. Unset (the default): no drag.
    void setDragPayload(ct::Function<bool(Node*, DragPayload&)> make)
    {
        dragPayload_ = std::move(make);
    }

    // ── Signals ───────────────────────────────────────────────────────────
    /// @brief Emitted when node selection changes.
    Signal<Node*> selectionChanged;
    /// @brief Emitted when a node is expanded.
    Signal<Node*> nodeExpanded;
    /// @brief Emitted when a node is collapsed.
    Signal<Node*> nodeCollapsed;
    /// @brief Emitted when a column sort is applied.
    Signal<int> columnSorted;
    /// @brief Emitted when a tree cell is edited.
    Signal<Node*, int> cellEdited; // node, col
    /// @brief The person checked or unchecked a node: once for it, not for those that follow it.
    Signal<Node*, bool> nodeCheckChanged;
    /// @brief Emitted on a double click or on Enter that does not start an edit: the grid, the column or the node is read-only
    ///        (a file list, a tree of results), where an editable cell edits as before. The node says which row (its identity
    ///        does not change when the rows are sorted or expanded); the column is the one clicked, 0 for Enter. The handler
    ///        may take the grid out of the tree.
    Signal<Node*, int> nodeActivated; // node, col
    /// @brief Emitted on a right press on a row (selected first): the node, the column, and the window-space point for a menu.
    Signal<Node*, int, float, float> contextRequested;

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseScroll(MouseEvent& e) override;
    void onKeyPress(KeyEvent& e) override;
    void onTextInput(KeyEvent& e) override;
    void onMouseLeave() override;
    bool wantsTextInput() const override { return editing_; }
    bool isDragSource() const override;
    DragPayload onDragBegin() override;

protected:
    /// @brief An edit was accepted by the user: true puts the text in the cell and emits cellEdited. The last thing
    ///        commitEdit does when it returns false, so it may emit a signal of its own.
    virtual bool acceptEdit(Node*, int, const String&)
    {
        return true;
    }
    /// @brief A node that is not in the tree yet, for replaceChildren.
    Node* makeNode(const ct::Vector<String>& cells);
    /// @brief The children of @p parent (nullptr: the roots) become @p next, in that order: nodes of makeNode and any
    ///        of the present ones, which keep their children, their selection and their edit. The others are deleted.
    void replaceChildren(Node* parent, ct::Vector<Node*>& next);
    /// @brief Opens or closes a node, asking for its children when it is lazy; true when a handler took the grid
    ///        out of the tree.
    bool toggle(Node* n, bool expand)
    {
        return setNodeExpanded(n, expand, false);
    }

private:
    struct Column
    {
        String name;
        float width = 100.f; // the least it has when it stretches
        float minWidth = 40.f;
        bool sortable = true;
        bool readOnly = false;
        bool stretch = false;
        ElideMode elide = ElideMode::End;
    };
    float checkWidth() const // of the box and what is left after it
    {
        return showChecks_ ? 18.0f : 0.0f;
    }
    static void setCheckBelow(Node* n, CheckState state);
    static void staleBelow(Node* n);
    void toggleChecks(); // of the selected nodes (emits)
    bool showChecks_ = false;
    bool checkFollows_ = true;
    struct FlatEntry
    {
        Node* node;
        int depth;
        bool filtered = false;
    };

    void rebuildFlatList() const;
    void flattenNode(Node* n, int depth, bool filtered) const;
    bool rowOpen(const FlatEntry& e) const;
    int rowOf(const Node* n) const;
    bool setNodeExpanded(Node* n, bool e, bool filteredRow); // true: a handler took the grid out of the tree
    bool markMatches(Node* n) const;
    bool cellMatch(const String& text, size_t& at) const;
    bool filterOpen(const Node* n) const;
    void forgetSubtree(Node* n);
    void paintGroupBars(PaintContext& ctx, Node* node, float cx, float ry, float colW);
    void paintMatch(PaintContext& ctx, const String& text, float x, float ry, float right);
    void printNodeCell(PaintContext& ctx, const Node* node, int col, const Rect& bounds, const String& text, float y, float asc,
            ElideMemo& memo, uint32_t fontId, const Color& base);
    void ensureFlatList() const
    {
        if (flatDirty_) rebuildFlatList();
    }
    void deleteNodes(Node* n);
    void setDepth(Node* n, int depth);
    void startEdit(Node* node, int col);
    void commitEdit();
    void cancelEdit();
    // The width of every column and their total, worked out once and kept until a column changes:
    // the one place that says how wide a column is (colW_ is read by nothing else).
    void ensureColumns() const;
    void invalidateColumns()
    {
        colDirty_ = true;
    }
    void reserveMemos(const Rect& abs); // sizes memos_ for the cells in sight
    float totalColumnsWidth() const;
    float minColumnsWidth() const; // the own width of every column
    float columnX(int col) const;
    int hitColumn(float localX) const;
    int hitRow(float localY) const;
    int hitResizeEdge(float localX) const;

    ct::Vector<Node*> roots_;
    ct::Vector<Column> columns_;
    ElideMemos memos_; // what paint worked out for the text of the cells and headers in sight
    bool stretchLast_ = false;
    mutable ct::Vector<float> colW_;
    mutable float colTotal_ = 0.f;
    mutable float colGridW_ = -1.f; // the width and the height of the grid, the height of the rows and the
    mutable float colGridH_ = -1.f; // header colW_ and the view were worked out for
    mutable float colContentH_ = -1.f;
    mutable float colHeaderH_ = -1.f;
    mutable float colBarW_ = 8.f; // and the thickness of the scroll bars (ScrollBar::thickness())
    mutable float viewW_ = 0.f;     // the part of the grid that shows cells: what the scroll bars leave
    mutable float viewH_ = 0.f;
    mutable bool vbar_ = false;     // the scroll bars that are shown (the content is bigger than the view)
    mutable bool hbar_ = false;
    mutable bool colDirty_ = true;
    mutable ct::Vector<FlatEntry> flatList_;
    mutable bool flatDirty_ = true; // a node was added: the flat list is rebuilt before it is read
    mutable bool filterDirty_ = false;
    mutable int filterMatches_ = 0;
    String filter_;
    String filterLower_;
    ct::Function<void(Node*)> childProvider_;
    ct::Function<bool(Node*, DragPayload&)> dragPayload_;
    int valueColumn_ = -1;
    Color kindColors_[ValueKindCount];
    uint32_t pulseMs_ = 600;
    Color pulseColor_ = Color(0, 0, 0, 0);
    float hoverX_ = 0.f;

    Node* selectedNode_ = nullptr;
    ct::Vector<Node*> selectedNodes_;
    int hoveredRow_ = -1;

    bool multiSelect_ = false;
    bool zebraStripes_ = true;
    bool readOnly_ = false;
    int keyEditCol_ = 0;
    float indentWidth_ = 16.f;

    float rowHeight_ = 24.f;
    float headerHeight_ = 28.f;
    mutable float scrollX_ = 0.f; // kept inside the content by ensureColumns
    mutable float scrollY_ = 0.f;

    int sortCol_ = -1;
    DataGrid::SortOrder sortOrder_ = DataGrid::SortOrder::None;

    void sortChildren(Node* parent);

    bool editing_ = false;
    Node* editNode_ = nullptr;
    uint32_t lastClickTime_ = 0;     // the last click on a row, for the double click that edits (this grid's own)
    Node* lastClickNode_ = nullptr;  // the node it was on, forgotten when the nodes go
    int editCol_ = -1;
    String editBuf_;
    String editStart_; // as it was when the edit began
    int editCursor_ = 0;
    IG_LINE_CLIP(editBuf_, editCursor_)
    float editScroll_ = 0.f; // how far the text of the edited cell is moved left to keep the cursor in sight

    int resizeCol_ = -1;
    float resizeStartX_ = 0.f;
    float resizeStartW_ = 0.f;

    bool hScrollDrag_ = false; // a scroll bar thumb being dragged, and where the drag started
    bool vScrollDrag_ = false;
    float hScrollDragStartX_ = 0.f;
    float hScrollDragStartSX_ = 0.f;
    float vScrollDragStartY_ = 0.f;
    float vScrollDragStartSY_ = 0.f;
};

} // namespace retained
} // namespace ig
