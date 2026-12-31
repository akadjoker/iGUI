#pragma once

#include "MenuWidgets.hpp"
#include "Signal.hpp"
#include "TextInputWidgets.hpp"

// ═════════════════════════════════════════════════════════════════════════════
//  CommandPalette — type a few letters of a command and press Return
//
//      palette.addMenu(fileMenu);                        // the actions of a menu and its submenus
//      const int id = palette.addCommand("Go to line", "Ctrl+G");
//      palette.chosen.connect([](int id) { ... });       // an action is triggered besides
//      palette.openCentered();
//
//  The letters have to be in the text in their order, not together ("svas" finds
//  "Save As"); what starts words and runs together comes first. Up, Down, PageUp
//  and PageDown move, Return or a click chooses, Escape or a click outside closes.
//  The application owns it, as any PopupPanel.
// ═════════════════════════════════════════════════════════════════════════════

namespace ig
{
namespace retained
{

class CommandPalette : public PopupPanel
{
public:
    IG_WIDGET_CLASS(CommandPalette, PopupPanel);

    CommandPalette();
    ~CommandPalette() override;

    /// @brief Add a command; returns its id. @p detail is written on the right, dimmed (its shortcut).
    int addCommand(const String& text, const String& detail = "");
    /// @brief Add an action, which is triggered when it is chosen. An action that is deleted leaves the list; one that is
    ///        disabled is not listed. @p prefix goes before its text ("File: ").
    int addAction(Action* action, const String& prefix = "");
    /// @brief Add the actions of a menu and its submenus, each with the path to it.
    void addMenu(const Menu* menu, const String& name = "");
    void removeCommand(int id);
    void clearCommands();
    int commandCount() const
    {
        return static_cast<int>(commands_.size());
    }

    void setPlaceholder(const String& text);
    /// @brief The most rows shown at once (default 10).
    void setMaxRows(int rows);
    /// @brief The width of the panel, less in a smaller window (default 480).
    void setPaletteWidth(float w);

    /// @brief Open it in the middle of the window, near the top, with nothing typed.
    void openCentered();

    // ── What is found ─────────────────────────────────────────────────────
    int matchCount() const
    {
        return static_cast<int>(found_.size());
    }
    /// @brief The id of a row of the result, best first; -1 for a bad index.
    int matchAt(int row) const;
    int currentRow() const
    {
        return current_;
    }
    void setCurrentRow(int row);
    /// @brief How well @p text answers @p typed: -1 when it does not, more is better, 0 for nothing typed.
    static int score(const char* typed, const char* text);

    /// @brief The window rectangle of a row on screen; false when it is scrolled away.
    bool rowRect(int row, Rect& out) const;
    TextInput* input() const
    {
        return input_;
    }

    /// @brief A command was chosen (its id), after the panel closed and before its action is triggered.
    Signal<int> chosen;

    /// @brief Run the command on the current row, as Return does.
    void chooseCurrent();

    Vec2f sizeHint() const override;

private:
    class Input;
    class List;
    friend class Input;
    friend class List;
    struct Command
    {
        int id = 0;
        String text;
        String detail;
        String prefix;
        Action* action = nullptr;
        Signal<>::SlotId gone = 0;
    };
    struct Found
    {
        int command = 0;
        int score = 0;
    };
    int shownRows() const;
    void filter();
    void visitMenu(const Menu* menu, const String& path, int depth);
    bool moveKey(int key); // the keys of the list, pressed in the field

    ct::Vector<Command> commands_;
    ct::Vector<Found> found_;
    TextInput* input_ = nullptr;
    List* list_ = nullptr;
    int nextId_ = 1;
    int current_ = -1;
    int top_ = 0;
    int maxRows_ = 10;
    float width_ = 480.0f;
};

} // namespace retained
} // namespace ig
