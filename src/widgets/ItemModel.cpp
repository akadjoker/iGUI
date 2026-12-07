#include "ItemModel.hpp"
#include <ct/sort.hpp>

AbstractItemModel::AbstractItemModel()
{
    modelReset.connect([this] { modelChanged.emit(Change(Change::Reset)); });
    rowsInserted.connect([this] { publishStructure(Change::Insert); });
    rowsRemoved.connect([this] { publishStructure(Change::Remove); });
    rowsMoved.connect([this] { publishStructure(Change::Move); });
    layoutChanged.connect([this] { modelChanged.emit(Change(Change::Layout)); });
    dataChanged.connect([this](ModelIndex index)
    {
        Change change(Change::Data);
        change.cell = index;
        modelChanged.emit(change);
    });
}

void AbstractItemModel::publishStructure(Change::Kind kind)
{
    const Change change = pending_.kind == kind ? pending_ : Change(kind);
    pending_ = Change(Change::Layout);
    modelChanged.emit(change);
}

void AbstractItemModel::beginInsertRows(const ModelIndex& parent, int first, int last)
{
    pending_ = Change(Change::Insert);
    pending_.parent = parent;
    pending_.first = first;
    pending_.last = last;
}

void AbstractItemModel::beginRemoveRows(const ModelIndex& parent, int first, int last)
{
    beginInsertRows(parent, first, last);
    pending_.kind = Change::Remove;
}

void AbstractItemModel::beginMoveRows(const ModelIndex& parent, int first, int last,
        const ModelIndex& destinationParent, int destination)
{
    beginInsertRows(parent, first, last);
    pending_.kind = Change::Move;
    pending_.destinationParent = destinationParent;
    pending_.destination = destination;
}

int AbstractItemModel::Change::remapRootRow(int row) const
{
    if (row < 0 || kind == Reset) return -1;
    if (kind == Data) return row;
    if (kind == Layout || first < 0) return -1;

    const int count = last - first + 1;
    if (!parent.isValid())
    {
        if (kind == Insert) return row < first ? row : row + count;
        if (row >= first && row <= last)
            return kind == Move && !destinationParent.isValid() ? destination + row - first : -1;
        if (row > last) row -= count;
    }
    if (kind == Move && !destinationParent.isValid() && row >= destination) row += count;
    return row;
}

int ListModel::insertRow(int row, const ct::Vector<String>& cells)
{
    if (row < 0 || row > rowCount()) return -1;
    beginInsertRows({}, row, row);
    rows_.insert(rows_.begin() + row, cells);
    checked_.insert(checked_.begin() + row, false);
    ids_.insert(ids_.begin() + row, nextId_++);
    updatePositions(row, rowCount() - 1);
    endInsertRows();
    return row;
}

void ListModel::removeRow(int row)
{
    if (row < 0 || row >= rowCount()) return;
    beginRemoveRows({}, row, row);
    positions_.erase(ids_[row]);
    ids_.erase(ids_.begin() + row);
    rows_.erase(rows_.begin() + row);
    checked_.erase(checked_.begin() + row);
    updatePositions(row, rowCount() - 1);
    endRemoveRows();
}

bool ListModel::moveRow(int row, int destination)
{
    if (row < 0 || row >= rowCount() || destination < 0 || destination >= rowCount()) return false;
    if (row == destination) return true;
    beginMoveRows({}, row, row, {}, destination);
    auto cells = static_cast<ct::Vector<String>&&>(rows_[row]);
    const bool checked = checked_[row];
    const ItemId id = ids_[row];
    rows_.erase(rows_.begin() + row);
    checked_.erase(checked_.begin() + row);
    ids_.erase(ids_.begin() + row);
    rows_.insert(rows_.begin() + destination, static_cast<ct::Vector<String>&&>(cells));
    checked_.insert(checked_.begin() + destination, checked);
    ids_.insert(ids_.begin() + destination, id);
    updatePositions(row < destination ? row : destination, row > destination ? row : destination);
    endMoveRows();
    return true;
}

void ListModel::clear()
{
    beginResetModel();
    rows_.clear();
    checked_.clear();
    ids_.clear();
    positions_.clear();
    endResetModel();
}

void ListModel::updatePositions(int first, int last)
{
    for (int row = first; row <= last; ++row) positions_[ids_[row]] = row;
}

AbstractItemModel::ItemId ListModel::itemId(const ModelIndex& idx) const
{
    return idx.row() >= 0 && idx.row() < rowCount() ? ids_[idx.row()] : 0;
}

ModelIndex ListModel::indexForId(ItemId id, int column) const
{
    auto found = positions_.find(id);
    return !found ? ModelIndex() : index(*found, column);
}

void ListModel::sort(int column, bool ascending)
{
    if (column < 0 || column >= numCols_) return;

    ct::Vector<int> order(rows_.size());
    for (int i = 0; i < rowCount(); ++i) order[i] = i;
    ct::sort(order.begin(), order.end(), [&](int a, int b)
    {
        const String empty;
        const auto& va = column < static_cast<int>(rows_[a].size()) ? rows_[a][column] : empty;
        const auto& vb = column < static_cast<int>(rows_[b].size()) ? rows_[b][column] : empty;
        if (va == vb) return a < b;
        return ascending ? va < vb : va > vb;
    });

    ct::Vector<ct::Vector<String>> rows;
    ct::Vector<bool> checked;
    ct::Vector<ItemId> ids;
    rows.reserve(rows_.size());
    checked.reserve(rows_.size());
    ids.reserve(rows_.size());
    for (int row : order)
    {
        rows.push_back(static_cast<ct::Vector<String>&&>(rows_[row]));
        checked.push_back(checked_[row]);
        ids.push_back(ids_[row]);
    }
    rows_.swap(rows);
    checked_.swap(checked);
    ids_.swap(ids);
    updatePositions(0, rowCount() - 1);
    layoutChanged.emit();
}

TreeModel::Node* TreeModel::Node::addChild(const ct::Vector<String>& data)
{
    if (model_) return model_->insertNode(this, static_cast<int>(children.size()), data);
    auto* node = new Node;
    node->cells = data;
    node->parent = this;
    children.push_back(node);
    return node;
}

TreeModel::Node* TreeModel::insertNode(Node* parent, int row, const ct::Vector<String>& cells)
{
    if (parent && parent->model_ != this) return nullptr;
    auto& siblings = parent ? parent->children : roots_;
    if (row < 0 || row > static_cast<int>(siblings.size())) return nullptr;
    auto* node = new Node;
    node->cells = cells;
    node->parent = parent;
    node->model_ = this;
    node->id_ = nextId_++;
    beginInsertRows(indexFromNode(parent), row, row);
    siblings.insert(siblings.begin() + row, node);
    nodes_[node->id_] = node;
    endInsertRows();
    return node;
}

void TreeModel::forgetSubtree(Node* node)
{
    for (auto* child : node->children) forgetSubtree(child);
    nodes_.erase(node->id_);
}

void TreeModel::removeNode(Node* node)
{
    if (!node || node->model_ != this) return;
    auto& siblings = node->parent ? node->parent->children : roots_;
    const int row = indexFromNode(node).row();
    if (row < 0) return;
    beginRemoveRows(indexFromNode(node->parent), row, row);
    siblings.erase(siblings.begin() + row);
    forgetSubtree(node);
    delete node;
    endRemoveRows();
}

bool TreeModel::moveNode(Node* node, Node* parent, int destination)
{
    if (!node || node->model_ != this || (parent && parent->model_ != this)) return false;
    for (auto* ancestor = parent; ancestor; ancestor = ancestor->parent)
        if (ancestor == node) return false;
    auto& from = node->parent ? node->parent->children : roots_;
    auto& to = parent ? parent->children : roots_;
    const int row = indexFromNode(node).row();
    const int limit = static_cast<int>(to.size()) - (&from == &to ? 1 : 0);
    if (row < 0 || destination < 0 || destination > limit) return false;
    if (&from == &to && row == destination) return true;
    beginMoveRows(indexFromNode(node->parent), row, row, indexFromNode(parent), destination);
    from.erase(from.begin() + row);
    to.insert(to.begin() + destination, node);
    node->parent = parent;
    endMoveRows();
    return true;
}

void TreeModel::clear()
{
    beginResetModel();
    for (auto* root : roots_) delete root;
    roots_.clear();
    nodes_.clear();
    endResetModel();
}

AbstractItemModel::ItemId TreeModel::itemId(const ModelIndex& idx) const
{
    auto* node = nodeFromIndex(idx);
    return node && node->model_ == this ? node->id_ : 0;
}

ModelIndex TreeModel::indexForId(ItemId id, int column) const
{
    auto found = nodes_.find(id);
    if (!found) return {};
    return ModelIndex(indexFromNode(*found).row(), column, *found);
}

SortFilterProxyModel::SortFilterProxyModel(AbstractItemModel* source)
        : source_(source)
{
    if (!source_) return;
    sourceSlots_.changed = source_->modelChanged.connect([this](const Change& change) { sourceChanged(change); });
    sourceSlots_.destroyed = source_->destroyed.connect([this]
    {
        source_ = nullptr;
        sourceSlots_ = Connections();
        dirty_ = true;
        modelReset.emit();
    });
}

SortFilterProxyModel::~SortFilterProxyModel()
{
    if (source_) source_->disconnect(sourceSlots_);
}

int SortFilterProxyModel::rowCount(const ModelIndex&) const
{
    rebuild();
    return static_cast<int>(mapping_.size());
}

int SortFilterProxyModel::columnCount(const ModelIndex& parent) const
{
    return source_ ? source_->columnCount(parent) : 0;
}

String SortFilterProxyModel::data(const ModelIndex& idx, ItemRole role) const
{
    const auto source = mapToSource(idx);
    return source.isValid() ? source_->data(source, role) : String();
}

bool SortFilterProxyModel::setData(const ModelIndex& idx, const String& value, ItemRole role)
{
    const auto source = mapToSource(idx);
    return source.isValid() && source_->setData(source, value, role);
}

String SortFilterProxyModel::headerData(int section, bool horizontal) const
{
    return source_ ? source_->headerData(section, horizontal) : String();
}

int SortFilterProxyModel::flags(const ModelIndex& idx) const
{
    const auto source = mapToSource(idx);
    return source.isValid() ? source_->flags(source) : None;
}

void SortFilterProxyModel::sort(int column, bool ascending)
{
    sortCol_ = column;
    sortAscending_ = ascending;
    invalidate();
}

ModelIndex SortFilterProxyModel::mapToSource(const ModelIndex& proxyIdx) const
{
    rebuild();
    int row = proxyIdx.row();
    if (row < 0 || row >= static_cast<int>(mapping_.size())) return {};
    return source_->index(mapping_[row], proxyIdx.column());
}

ModelIndex SortFilterProxyModel::mapFromSource(const ModelIndex& sourceIdx) const
{
    rebuild();
    const int row = sourceIdx.row();
    if (!sourceIdx.isValid() || row >= static_cast<int>(inverse_.size()) ||
            inverse_[row] < 0 || source_->parent(sourceIdx).isValid()) return {};
    return index(inverse_[row], sourceIdx.column());
}

AbstractItemModel::ItemId SortFilterProxyModel::itemId(const ModelIndex& idx) const
{
    const auto source = mapToSource(idx);
    return source.isValid() ? source_->itemId(source) : 0;
}

ModelIndex SortFilterProxyModel::indexForId(ItemId id, int column) const
{
    return source_ ? mapFromSource(source_->indexForId(id, column)) : ModelIndex();
}

void SortFilterProxyModel::invalidate()
{
    dirty_ = true;
    layoutChanged.emit();
}

void SortFilterProxyModel::sourceChanged(const Change& change)
{
    if (change.kind == Change::Reset)
    {
        dirty_ = true;
        modelReset.emit();
        return;
    }
    if (change.kind != Change::Data)
    {
        invalidate();
        return;
    }

    const int column = change.cell.column();
    if ((column == filterCol_ && !filterText_.empty()) || column == sortCol_)
    {
        rebuild();
        ct::Vector<int> previous = mapping_;
        dirty_ = true;
        rebuild();
        if (previous != mapping_)
        {
            layoutChanged.emit();
            return;
        }
    }

    const auto proxy = mapFromSource(change.cell);
    if (proxy.isValid()) dataChanged.emit(proxy);
}

static unsigned char asciiLower(unsigned char ch)
{
    return ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch;
}

static bool containsIgnoringCase(const String& text, const String& needle)
{
    for (size_t start = 0; start + needle.size() <= text.size(); ++start)
    {
        size_t i = 0;
        while (i < needle.size() && asciiLower(text[start + i]) == asciiLower(needle[i])) ++i;
        if (i == needle.size()) return true;
    }
    return false;
}

void SortFilterProxyModel::rebuild() const
{
    if (!dirty_) return;
    dirty_ = false;
    mapping_.clear();
    const int rows = source_ ? source_->rowCount() : 0;
    inverse_.clear();
    inverse_.resize(rows, -1);

    for (int row = 0; row < rows; ++row)
    {
        if (filterCol_ >= 0 && !filterText_.empty())
        {
            const auto cell = source_->data(source_->index(row, filterCol_));
            if (caseSensitive_ ? cell.find(filterText_) == String::npos :
                    !containsIgnoringCase(cell, filterText_)) continue;
        }
        mapping_.push_back(row);
    }
    if (sortCol_ >= 0)
    {
        ct::sort(mapping_.begin(), mapping_.end(), [&](int a, int b)
        {
            const auto va = source_->data(source_->index(a, sortCol_));
            const auto vb = source_->data(source_->index(b, sortCol_));
            if (va == vb) return a < b;
            return sortAscending_ ? va < vb : va > vb;
        });
    }
    for (int row = 0; row < static_cast<int>(mapping_.size()); ++row) inverse_[mapping_[row]] = row;
}
