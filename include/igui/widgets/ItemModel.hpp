#pragma once

#include "Signal.hpp"
#include <cstdint>
#include <ct/hashmap.hpp>
#include <ct/vector.hpp>
#include <igui/widgets/String.hpp>

namespace ig
{
namespace retained
{
// ═════════════════════════════════════════════════════════════════════════════
//  Model/View Architecture  (Qt-inspired)
//
//  AbstractItemModel   → interface for data sources
//  ListModel           → flat list (rows × columns)
//  TreeModel           → hierarchical data
//  ModelIndex           → lightweight handle into the model
//  SortFilterProxyModel → filter/sort wrapper
//
//  DataGrid, TreeView, ListView attach to a model via setModel().
//  The model emits signals when data changes; views react automatically.
// ═════════════════════════════════════════════════════════════════════════════

// ─────────────────────────────────────────────────────────────────────────────
//  ModelIndex — a (row, column, parentPtr) triple identifying one cell
// ─────────────────────────────────────────────────────────────────────────────
class ModelIndex
{
public:
    ModelIndex() = default;
    ModelIndex(int row, int col, void* internal = nullptr)
            : row_(row),
              col_(col),
              internal_(internal)
    {
    }

    /// @brief Get the row index.
    int row() const
    {
        return row_;
    }
    /// @brief Get the column index.
    int column() const
    {
        return col_;
    }
    /// @brief Get the internal data pointer.
    void* internal() const
    {
        return internal_;
    }

    /// @brief Check if the index points to a valid cell.
    bool isValid() const
    {
        return row_ >= 0 && col_ >= 0;
    }

    bool operator==(const ModelIndex& o) const
    {
        return row_ == o.row_ && col_ == o.col_ && internal_ == o.internal_;
    }

    bool operator!=(const ModelIndex& o) const
    {
        return !(*this == o);
    }

private:
    int row_ = -1;
    int col_ = -1;
    void* internal_ = nullptr; // opaque node pointer for trees
};

// ─────────────────────────────────────────────────────────────────────────────
//  Data roles
// ─────────────────────────────────────────────────────────────────────────────
enum class ItemRole
{
    Display = 0, // string shown in the cell
    Edit = 1,    // editable string (defaults to Display)
    ToolTip = 2,
    Icon = 3,       // icon name (string)
    Check = 4,      // "0" / "1"
    UserRole = 256, // start of custom roles
};

// ═════════════════════════════════════════════════════════════════════════════
//  AbstractItemModel — base class for all data models
// ═════════════════════════════════════════════════════════════════════════════
class AbstractItemModel
{
public:
    virtual ~AbstractItemModel()
    {
        destroyed.emit();
    }

    /// @brief Get the row count under a parent index.
    virtual int rowCount(const ModelIndex& parent = {}) const = 0;
    /// @brief Get the column count under a parent index.
    virtual int columnCount(const ModelIndex& parent = {}) const = 0;

    /// @brief Retrieve cell data for a given role.
    virtual String data(const ModelIndex& index, ItemRole role = ItemRole::Display) const = 0;

    /// @brief Set cell data (returns true on success).
    virtual bool setData(const ModelIndex& index, const String& value,
            ItemRole role = ItemRole::Edit)
    {
        (void) index;
        (void) value;
        (void) role;
        return false;
    }

    /// @brief Get the header label for a section.
    virtual String headerData(int section, bool horizontal = true) const
    {
        (void) horizontal;
        return String::number(section);
    }

    /// @brief Get item flags for a cell index.
    enum Flag
    {
        None = 0,
        Selectable = 1,
        Editable = 2,
        Checkable = 4,
        Enabled = 8
    };
    virtual int flags(const ModelIndex& index) const
    {
        (void) index;
        return Selectable | Enabled;
    }

    /// @brief Get the parent index for a child.
    virtual ModelIndex parent(const ModelIndex& index) const
    {
        (void) index;
        return {};
    }

    virtual ModelIndex index(int row, int col, const ModelIndex& parent = {}) const
    {
        (void) parent;
        return ModelIndex(row, col);
    }

    virtual bool hasChildren(const ModelIndex& parent) const
    {
        return rowCount(parent) > 0;
    }

    /// @brief Sort the model by a column.
    virtual void sort(int column, bool ascending = true)
    {
        (void) column;
        (void) ascending;
    }

    using ItemId = uint64_t;

    // IDs identify rows within this model. Zero means the model only supplies positional indices.
    virtual ItemId itemId(const ModelIndex&) const { return 0; }
    virtual ModelIndex indexForId(ItemId, int = 0) const { return {}; }

    struct Change
    {
        enum Kind { Reset, Insert, Remove, Move, Data, Layout };
        Kind kind;
        ModelIndex parent;
        int first = -1;
        int last = -1;
        ModelIndex destinationParent;
        int destination = -1;
        ModelIndex cell;

        explicit Change(Kind type) : kind(type) {}
        int remapRootRow(int row) const;
    };

    AbstractItemModel();
    void beginResetModel() {}
    void endResetModel() { modelReset.emit(); }

    void beginInsertRows(const ModelIndex& parent, int first, int last);
    void endInsertRows() { rowsInserted.emit(); }
    void beginRemoveRows(const ModelIndex& parent, int first, int last);
    void endRemoveRows() { rowsRemoved.emit(); }
    // The destination is the first moved row's position after removal from its old parent.
    void beginMoveRows(const ModelIndex& parent, int first, int last,
            const ModelIndex& destinationParent, int destination);
    void endMoveRows() { rowsMoved.emit(); }

    Signal<const Change&> modelChanged;
    Signal<> rowsMoved;

    /// @brief Emitted after a full model reset.
    Signal<> modelReset;
    /// @brief Emitted after rows are inserted.
    Signal<> rowsInserted;
    /// @brief Emitted after rows are removed.
    Signal<> rowsRemoved;
    /// @brief Emitted when a single cell changes.
    Signal<ModelIndex> dataChanged;
    /// @brief Emitted when sort/reorder occurs.
    Signal<> layoutChanged;
    /// @brief Emitted when the model is destroyed.
    Signal<> destroyed;

    struct Connections
    {
        Signal<>::SlotId changed = 0;
        Signal<>::SlotId destroyed = 0;
    };

    void disconnect(Connections& c)
    {
        modelChanged.disconnect(c.changed);
        destroyed.disconnect(c.destroyed);
        c = Connections();
    }

private:
    void publishStructure(Change::Kind kind);
    Change pending_{Change::Layout};

};

// ═════════════════════════════════════════════════════════════════════════════
//  ListModel — simple flat list backed by vector<vector<string>>
// ═════════════════════════════════════════════════════════════════════════════
class ListModel : public AbstractItemModel
{
public:
    ListModel() = default;
    explicit ListModel(int columns)
            : numCols_(columns)
    {
    }

    // ── Structure ─────────────────────────────────────────────────────────
    int rowCount(const ModelIndex& parent = {}) const override
    {
        return parent.isValid() ? 0 : static_cast<int>(rows_.size());
    }
    int columnCount(const ModelIndex& = {}) const override
    {
        return numCols_;
    }

    // ── Data ──────────────────────────────────────────────────────────────
    String data(const ModelIndex& idx, ItemRole role = ItemRole::Display) const override
    {
        if (role == ItemRole::Check && idx.row() >= 0 &&
                idx.row() < static_cast<int>(checked_.size()))
            return checked_[idx.row()] ? "1" : "0";
        if (idx.row() < 0 || idx.row() >= static_cast<int>(rows_.size())) return {};
        if (idx.column() < 0 || idx.column() >= static_cast<int>(rows_[idx.row()].size()))
            return {};
        return rows_[idx.row()][idx.column()];
    }

    bool setData(const ModelIndex& idx, const String& value,
            ItemRole role = ItemRole::Edit) override
    {
        if (role == ItemRole::Check)
        {
            if (idx.row() >= 0 && idx.row() < static_cast<int>(checked_.size()))
            {
                checked_[idx.row()] = (value == "1");
                dataChanged.emit(idx);
                return true;
            }
            return false;
        }
        if (idx.row() < 0 || idx.row() >= static_cast<int>(rows_.size())) return false;
        if (idx.column() < 0 || idx.column() >= static_cast<int>(rows_[idx.row()].size()))
            return false;
        rows_[idx.row()][idx.column()] = value;
        dataChanged.emit(idx);
        return true;
    }

    // ── Headers ───────────────────────────────────────────────────────────
    String headerData(int section, bool horizontal = true) const override
    {
        if (horizontal && section >= 0 && section < static_cast<int>(headers_.size()))
            return headers_[section];
        return AbstractItemModel::headerData(section, horizontal);
    }

    void setHeaders(const ct::Vector<String>& h)
    {
        headers_ = h;
    }

    // ── Flags ─────────────────────────────────────────────────────────────
    int flags(const ModelIndex& idx) const override
    {
        int f = Selectable | Enabled;
        if (!readOnly_.empty() && idx.column() >= 0 &&
                idx.column() < static_cast<int>(readOnly_.size()) && !readOnly_[idx.column()])
            f |= Editable;
        else if (readOnly_.empty())
            f |= Editable;
        if (checkable_) f |= Checkable;
        return f;
    }

    int addRow(const ct::Vector<String>& cells) { return insertRow(rowCount(), cells); }
    int insertRow(int row, const ct::Vector<String>& cells);
    void removeRow(int row);
    bool moveRow(int row, int destination);
    void clear();
    ItemId itemId(const ModelIndex& idx) const override;
    ModelIndex indexForId(ItemId id, int column = 0) const override;

    /// @brief Set a column as read-only.
    void setColumnReadOnly(int col, bool ro)
    {
        if (static_cast<int>(readOnly_.size()) <= col) readOnly_.resize(col + 1, false);
        readOnly_[col] = ro;
    }

    /// @brief Enable checkboxes for all rows.
    void setCheckable(bool c)
    {
        checkable_ = c;
    }

    // ── Sorting ───────────────────────────────────────────────────────────
    void sort(int column, bool ascending = true) override;

    /// @brief Get all rows as string vectors.
    const ct::Vector<ct::Vector<String>>& rows() const
    {
        return rows_;
    }

private:
    int numCols_ = 0;
    ct::Vector<String> headers_;
    ct::Vector<ct::Vector<String>> rows_;
    ct::Vector<bool> checked_;
    ct::Vector<ItemId> ids_;
    ct::HashMap<ItemId, int> positions_;
    ItemId nextId_ = 1;
    void updatePositions(int first, int last);
    ct::Vector<bool> readOnly_;
    bool checkable_ = false;
};

// ═════════════════════════════════════════════════════════════════════════════
//  TreeModel — hierarchical model backed by a node tree
// ═════════════════════════════════════════════════════════════════════════════
class TreeModel : public AbstractItemModel
{
public:
    struct Node
    {
        ct::Vector<String> cells;
        ct::Vector<Node*> children;
        Node* parent = nullptr;
        bool expanded = true;
        String iconName;

        ~Node()
        {
            for (auto* c: children) delete c;
        }

        Node* addChild(const ct::Vector<String>& data);

    private:
        friend class TreeModel;
        TreeModel* model_ = nullptr;
        ItemId id_ = 0;
    };

    TreeModel() = default;
    explicit TreeModel(int columns)
            : numCols_(columns)
    {
    }
    ~TreeModel() override
    {
        for (auto* root : roots_) delete root;
    }

    // ── Structure ─────────────────────────────────────────────────────────
    int rowCount(const ModelIndex& parent = {}) const override
    {
        if (!parent.isValid()) return static_cast<int>(roots_.size());
        auto* pn = nodeFromIndex(parent);
        return pn ? static_cast<int>(pn->children.size()) : 0;
    }

    int columnCount(const ModelIndex& = {}) const override
    {
        return numCols_;
    }

    // ── Data ──────────────────────────────────────────────────────────────
    String data(const ModelIndex& idx, ItemRole role = ItemRole::Display) const override
    {
        (void) role;
        auto* n = nodeFromIndex(idx);
        if (!n || idx.column() < 0 || idx.column() >= static_cast<int>(n->cells.size())) return {};
        return n->cells[idx.column()];
    }

    bool setData(const ModelIndex& idx, const String& value, ItemRole = ItemRole::Edit) override
    {
        auto* n = nodeFromIndex(idx);
        if (!n || idx.column() < 0 || idx.column() >= static_cast<int>(n->cells.size()))
            return false;
        n->cells[idx.column()] = value;
        dataChanged.emit(idx);
        return true;
    }

    // ── Headers ───────────────────────────────────────────────────────────
    String headerData(int section, bool horizontal = true) const override
    {
        if (horizontal && section >= 0 && section < static_cast<int>(headers_.size()))
            return headers_[section];
        return AbstractItemModel::headerData(section, horizontal);
    }

    void setHeaders(const ct::Vector<String>& h)
    {
        headers_ = h;
    }

    // ── Hierarchy ─────────────────────────────────────────────────────────
    ModelIndex parent(const ModelIndex& idx) const override
    {
        auto* n = nodeFromIndex(idx);
        if (!n || !n->parent) return {};
        auto* pp = n->parent->parent;
        const auto& siblings = pp ? pp->children : roots_;
        for (int i = 0; i < static_cast<int>(siblings.size()); ++i)
            if (siblings[i] == n->parent) return indexFromNode(n->parent, i);
        return {};
    }

    ModelIndex index(int row, int col, const ModelIndex& parent = {}) const override
    {
        auto* node = nodeFromIndex(parent);
        if (parent.isValid() && !node) return {};
        const auto& children = node ? node->children : roots_;
        if (row < 0 || row >= static_cast<int>(children.size())) return {};
        return ModelIndex(row, col, children[row]);
    }

    bool hasChildren(const ModelIndex& parent) const override
    {
        if (!parent.isValid()) return !roots_.empty();
        auto* n = nodeFromIndex(parent);
        return n && !n->children.empty();
    }

    // ── Convenience mutations ─────────────────────────────────────────────
    Node* addRoot(const ct::Vector<String>& cells) { return insertNode(nullptr, rowCount(), cells); }
    Node* insertNode(Node* parent, int row, const ct::Vector<String>& cells);
    void removeNode(Node* node);
    bool moveNode(Node* node, Node* parent, int destination);
    void clear();

    ItemId itemId(const ModelIndex& idx) const override;
    ModelIndex indexForId(ItemId id, int column = 0) const override;

    // ── Node ↔ Index ──────────────────────────────────────────────────────
    Node* nodeFromIndex(const ModelIndex& idx) const
    {
        return static_cast<Node*>(idx.internal());
    }

    ModelIndex indexFromNode(Node* n, int row = -1) const
    {
        if (!n) return {};
        if (row < 0)
        {
            const auto& siblings = n->parent ? n->parent->children : roots_;
            for (int i = 0; i < static_cast<int>(siblings.size()); ++i)
                if (siblings[i] == n)
                {
                    row = i;
                    break;
                }
        }
        return ModelIndex(row, 0, n);
    }

    const ct::Vector<Node*>& roots() const
    {
        return roots_;
    }

private:
    int numCols_ = 0;
    ct::Vector<String> headers_;
    ct::Vector<Node*> roots_;
    ct::HashMap<ItemId, Node*> nodes_;
    ItemId nextId_ = 1;
    void forgetSubtree(Node* node);
};

// ═════════════════════════════════════════════════════════════════════════════
//  SortFilterProxyModel — wraps another model with sort + text filter
// ═════════════════════════════════════════════════════════════════════════════
class SortFilterProxyModel : public AbstractItemModel
{
public:
    explicit SortFilterProxyModel(AbstractItemModel* source);
    ~SortFilterProxyModel() override;

    void setFilterColumn(int col)
    {
        filterCol_ = col;
        invalidate();
    }
    void setFilterText(const String& t)
    {
        filterText_ = t;
        invalidate();
    }
    void setFilterCaseSensitive(bool cs)
    {
        caseSensitive_ = cs;
        invalidate();
    }

    // ── AbstractItemModel interface ───────────────────────────────────────
    int rowCount(const ModelIndex& parent = {}) const override;
    int columnCount(const ModelIndex& parent = {}) const override;
    String data(const ModelIndex& idx, ItemRole role = ItemRole::Display) const override;
    bool setData(const ModelIndex& idx, const String& value,
            ItemRole role = ItemRole::Edit) override;
    String headerData(int section, bool horizontal = true) const override;
    int flags(const ModelIndex& idx) const override;

    void sort(int column, bool ascending = true) override;

    ItemId itemId(const ModelIndex& idx) const override;
    ModelIndex indexForId(ItemId id, int column = 0) const override;

    // Map between proxy and source indices
    ModelIndex mapToSource(const ModelIndex& proxyIdx) const;
    ModelIndex mapFromSource(const ModelIndex& sourceIdx) const;

    AbstractItemModel* sourceModel() const
    {
        return source_;
    }

private:
    void invalidate();
    void sourceChanged(const Change& change);
    void rebuild() const;

    AbstractItemModel* source_;
    Connections sourceSlots_;
    int filterCol_ = -1;
    String filterText_;
    bool caseSensitive_ = false;
    int sortCol_ = -1;
    bool sortAscending_ = true;
    mutable bool dirty_ = true;
    mutable ct::Vector<int> inverse_;
    mutable ct::Vector<int> mapping_; // proxy row → source row
};

} // namespace retained
} // namespace ig
