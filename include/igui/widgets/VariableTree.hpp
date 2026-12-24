#pragma once

#include "DataWidgets.hpp"

// ═════════════════════════════════════════════════════════════════════════════
//  VariableTree — the variables of a program that is stopped: a TreeGrid with the columns
//  Name, Value and Type whose rows come from a provider, by path
//
//    auto* tree = parent->createChild<VariableTree>();
//    tree->setProvider([](const String& path, ct::Vector<VariableTree::Variable>& out)
//            { debuggerMembers(path, out); });   // "" asks for the first level
//    tree->refresh();                            // each time the program stops
//
//  A variable is asked for its members the first time it is opened and, while it stays open, at every
//  refresh. What is open and what is selected is kept by path: it comes back when the variable does. A
//  value that is not what the refresh before said is drawn in the theme's gridCellMarked colour.
// ═════════════════════════════════════════════════════════════════════════════

namespace ig
{
namespace retained
{

class VariableTree : public TreeGrid
{
public:
    IG_WIDGET_CLASS(VariableTree, TreeGrid);

    struct Variable
    {
        String name;
        String value;
        String type;
        bool members = false;  // it can be opened
        bool editable = false; // its value can be typed over (valueEdited)
        String path;           // empty: the path of its parent, "." and its name, or "a[3]" for "[3]" in "a"
    };

    enum Column
    {
        NameColumn,
        ValueColumn,
        TypeColumn
    };

    using Provider = ct::Function<void(const String& path, ct::Vector<Variable>& out)>;

    VariableTree();

    /// @brief Who knows the variables: called on the UI thread, with the path of the one being opened, or an empty
    ///        path for the first level. Nothing is asked until refresh().
    void setProvider(Provider provider);
    /// @brief Ask again for the first level and for what is open under it, and mark the values that changed.
    void refresh();
    /// @brief Take the rows away. The next refresh() has nothing to compare with, and opens and selects by path
    ///        what was open and selected.
    void clearVariables();
    /// @brief Also forget what was open and what was selected.
    void forgetState();

    /// @brief The path of the selected variable (empty: none). It is remembered while the variable is not there.
    const String& selectedPath() const
    {
        return selectedPath_;
    }
    void setSelectedPath(const String& path);
    /// @brief Open or close a variable by its path; one that is not there yet opens when it comes.
    void setOpen(const String& path, bool open);
    bool isOpen(const String& path) const
    {
        return open_.contains(path);
    }
    /// @brief The row of a path, or nullptr.
    Node* find(const String& path) const;
    /// @brief Whether the last refresh found another value than the one before.
    bool changed(const String& path) const;

    /// @brief The whole value of the selected variable to the clipboard (Ctrl+C); false when none is selected.
    bool copyValue();
    bool copyPath();

    /// @brief The user typed another value for a variable: its path and the text. The row goes on showing the old
    ///        value until a refresh() brings the new one, so a value that is refused needs nothing.
    Signal<const String&, const String&> valueEdited;

    void onKeyPress(KeyEvent& e) override;

protected:
    bool acceptEdit(Node* node, int col, const String& text) override;

private:
    void fill(Node* parent, bool compare);
    Node* row(const Variable& variable, const String& path, Node* old, bool compare);
    static const String& valueOf(const Node& node);
    static Node* findIn(const ct::Vector<Node*>& nodes, const String& path);

    Provider provider_;
    ct::HashSet<String> open_;
    String selectedPath_;
    bool asking_ = false; // a provider that calls refresh() is not asked again inside itself
};

} // namespace retained
} // namespace ig
