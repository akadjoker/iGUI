#include "VariableTree.hpp"
#include "MenuWidgets.hpp"
#include "WidgetApp.hpp"

namespace
{

// The whole value, when the one shown is not it: a cell the grid has no column for.
constexpr size_t kWholeValue = 3;
// Paths a provider makes up could lead back to themselves.
constexpr int kMaxDepth = 100;

// A value on one line: the line ends as they are written in a text.
String oneLine(const String& value)
{
    String out;
    out.reserve(value.size());
    for (const char c: value)
    {
        if (c == '\n') out += "\\n";
        else if (c == '\r')
            out += "\\r";
        else if (c == '\t')
            out += "\\t";
        else
            out += c;
    }
    return out;
}

bool hasBreaks(const String& value)
{
    for (const char c: value)
        if (c == '\n' || c == '\r' || c == '\t') return true;
    return false;
}

String pathOf(const VariableTree::Variable& variable, const String& parent)
{
    if (!variable.path.empty()) return variable.path;
    if (parent.empty()) return variable.name;
    return !variable.name.empty() && variable.name[0] == '[' ? parent + variable.name
                                                             : parent + "." + variable.name;
}

} // namespace

VariableTree::VariableTree()
{
    addColumn("Name", 160.f, false);
    addColumn("Value", 220.f, false);
    addColumn("Type", 120.f, false);
    setColumnReadOnly(NameColumn, true);
    setColumnReadOnly(TypeColumn, true);
    setStretchLastColumn(true);
    setKeyEditColumn(ValueColumn);
    setZebraStripes(false);

    setChildProvider([this](Node* node) { fill(node, false); });
    nodeExpanded.connect([this](Node* node) { open_.insert(node->key); });
    nodeCollapsed.connect([this](Node* node) { open_.erase(node->key); });
    selectionChanged.connect([this](Node* node) { selectedPath_ = node ? node->key : String(); });

    Menu* menu = new Menu();
    MenuAction* value = menu->addAction("Copy Value");
    value->triggered.connect([this]() { copyValue(); });
    MenuAction* path = menu->addAction("Copy Path");
    path->triggered.connect([this]() { copyPath(); });
    menu->aboutToShow.connect(
            [this, value, path]()
            {
                value->setEnabled(selectedNode() != nullptr);
                path->setEnabled(selectedNode() != nullptr);
            });
    setContextMenu(menu);
}

void VariableTree::setProvider(Provider provider)
{
    provider_ = static_cast<Provider&&>(provider);
}

void VariableTree::refresh()
{
    if (asking_) return;
    fill(nullptr, true);
    if (selectedNode() || selectedPath_.empty()) return;
    if (Node* node = find(selectedPath_)) setSelectedNode(node);
}

void VariableTree::clearVariables()
{
    ct::Vector<Node*> none;
    replaceChildren(nullptr, none);
}

void VariableTree::forgetState()
{
    open_.clear();
    selectedPath_.clear();
    clearSelection();
}

// The rows under `parent` become what the provider says now. A row of the same path stays the same node, so what
// points at it (the selection, an edit under way) does too.
void VariableTree::fill(Node* parent, bool compare)
{
    if (!provider_ || asking_ || (parent && parent->depth >= kMaxDepth)) return;
    const String path = parent ? parent->key : String();
    ct::Vector<Variable> variables;
    asking_ = true;
    provider_(path, variables);
    asking_ = false;

    const ct::Vector<Node*>& old = parent ? parent->children : roots();
    ct::HashMap<String, Node*> byPath; // made when a row is not where it was
    bool mapped = false;
    ct::Vector<Node*> next;
    next.reserve(variables.size());
    for (size_t i = 0; i < variables.size(); ++i)
    {
        const String key = pathOf(variables[i], path);
        Node* found = i < old.size() && !mapped && old[i]->key == key ? old[i] : nullptr;
        if (!found && !old.empty())
        {
            if (!mapped)
                for (size_t k = i; k < old.size(); ++k)
                    if (!byPath.contains(old[k]->key)) byPath[old[k]->key] = old[k];
            mapped = true;
            if (Node** at = byPath.find(key))
            {
                found = *at;
                byPath.erase(key); // two of the same name: the second is another row
            }
        }
        next.push_back(row(variables[i], key, found, compare));
    }
    replaceChildren(parent, next);

    for (Node* node: next)
    {
        if (!node->hasRows()) continue;
        const bool open = open_.contains(node->key);
        if (!open)
        {
            // Its members are asked for again when it is opened: what they were is old by then.
            ct::Vector<Node*> none;
            if (!node->children.empty()) replaceChildren(node, none);
            node->lazyChildren = true;
            node->expanded = false;
        }
        else
        {
            const bool known = !node->lazyChildren;
            node->lazyChildren = false;
            node->expanded = true;
            fill(node, compare && known);
        }
    }
}

VariableTree::Node* VariableTree::row(const Variable& variable, const String& path, Node* old, bool compare)
{
    ct::Vector<String> cells;
    cells.push_back(variable.name);
    const bool breaks = hasBreaks(variable.value);
    cells.push_back(breaks ? oneLine(variable.value) : variable.value);
    cells.push_back(variable.type);
    if (breaks) cells.push_back(variable.value);

    Node* node = old ? old : makeNode(ct::Vector<String>());
    const bool changed = old && compare && !(valueOf(*old) == variable.value);
    node->cells.swap(cells);
    node->setCellMarked(ValueColumn, changed);
    node->key = path;
    node->readOnly = !variable.editable;
    if (!variable.members)
    {
        ct::Vector<Node*> none;
        if (!node->children.empty()) replaceChildren(node, none);
        node->lazyChildren = false;
    }
    else if (node->children.empty())
        node->lazyChildren = true;
    return node;
}

const String& VariableTree::valueOf(const Node& node)
{
    static const String none;
    const size_t at = node.cells.size() > kWholeValue ? kWholeValue : ValueColumn;
    return at < node.cells.size() ? node.cells[at] : none;
}

VariableTree::Node* VariableTree::findIn(const ct::Vector<Node*>& nodes, const String& path)
{
    for (Node* node: nodes)
    {
        if (node->key == path) return node;
        if (Node* found = findIn(node->children, path)) return found;
    }
    return nullptr;
}

VariableTree::Node* VariableTree::find(const String& path) const
{
    return findIn(roots(), path);
}

bool VariableTree::changed(const String& path) const
{
    const Node* node = find(path);
    return node && node->cellMarked(ValueColumn);
}

void VariableTree::setSelectedPath(const String& path)
{
    selectedPath_ = path;
    setSelectedNode(path.empty() ? nullptr : find(path), true);
}

void VariableTree::setOpen(const String& path, bool open)
{
    if (open) open_.insert(path);
    else
        open_.erase(path);
    Node* node = find(path);
    if (node && node->hasRows() && node->isOpen() != open) toggle(node, open);
}

bool VariableTree::copyValue()
{
    const Node* node = selectedNode();
    if (!node) return false;
    WidgetApp::instance().setClipboardText(valueOf(*node).c_str());
    return true;
}

bool VariableTree::copyPath()
{
    const Node* node = selectedNode();
    if (!node) return false;
    WidgetApp::instance().setClipboardText(node->key.c_str());
    return true;
}

bool VariableTree::acceptEdit(Node* node, int col, const String& text)
{
    if (col != ValueColumn || node->cells[ValueColumn] == text) return false;
    const String path = node->key;
    valueEdited.emit(path, text); // (last: a handler may refresh, or take the tree out of its parent)
    return false;
}

void VariableTree::onKeyPress(KeyEvent& e)
{
    if (e.ctrl && e.key == Key::C && !wantsTextInput() && copyValue())
    {
        e.consumed = true;
        return;
    }
    TreeGrid::onKeyPress(e);
}
