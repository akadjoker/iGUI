#pragma once

#include "Gui.hpp"

namespace ig
{

/// @brief A console for the immediate API: lines of coloured text with a filter, selection
///        and copy, and an input line with history and completion. The application keeps the
///        object, adds lines when it likes and calls draw() inside a window. Only the lines in
///        view cost anything in a frame.
class ConsoleView
{
public:
    enum class Level : uint8_t
    {
        Info,
        Warning,
        Error,
        Command
    };
    using CommandHandler = void (*)(ConsoleView& console, StringView command, void* user);

    /// @brief Shows the lines the filter lets through.
    TextFilter filter;
    /// @brief While the view is at the last line it stays there when more come.
    bool followTail = true;
    /// @brief The row with Clear, Copy, the follow switch and the filter.
    bool toolbar = true;
    /// @brief The line to write commands in.
    bool input = true;

    Color warningColor = Color(230u, 180u, 70u, 255u);
    Color errorColor = Color(235u, 95u, 90u, 255u);

    /// @brief Adds the text, one line for each '\n' in it.
    void add(StringView text, Level level = Level::Info);
    /// @brief The same in a colour of the caller's.
    void add(StringView text, const Color& color);
    void clear();
    int lineCount() const
    {
        return count_;
    }
    /// @brief A line by its place, 0 for the oldest kept; empty when there is none.
    StringView line(int index) const;
    /// @brief How many lines are kept, 5000 at first; the oldest go. 1 at the least.
    void setMaxLines(int lines);
    /// @brief Called by draw() for each command written, after it was added as a line.
    void setCommandHandler(CommandHandler handler, void* user = nullptr)
    {
        handler_ = handler;
        handlerUser_ = user;
    }
    /// @brief The words Tab completes, copied. When several fit, what they share is written
    ///        and they are listed.
    void setCompletions(Span<const StringView> words);
    /// @brief The selected lines, or every one the filter shows when none is.
    String copyText() const;
    /// @brief Submits the console at the layout cursor, `height` in all. True when a command
    ///        was written; lastCommand() has it.
    bool draw(Context& ui, StringView id, float height = 240.0f);
    const String& lastCommand() const
    {
        return lastCommand_;
    }

private:
    struct Line
    {
        String text;
        Color color;
        Level level = Level::Info;
        bool custom = false;
    };
    // The lines are a ring; a line is known by its number, that never changes.
    ct::Vector<Line> lines_;
    ct::Vector<String> history_;
    ct::Vector<String> words_;
    // With a filter: the numbers of the lines shown, from shownStart_.
    ct::Vector<uint64_t> shown_;
    size_t shownStart_ = 0u;
    uint64_t first_ = 0u;
    uint64_t filtered_ = 0u;
    uint64_t anchor_ = 0u;
    uint64_t cursor_ = 0u;
    String filterText_;
    String command_;
    String draft_;
    String lastCommand_;
    CommandHandler handler_ = nullptr;
    void* handlerUser_ = nullptr;
    int count_ = 0;
    int limit_ = 5000;
    int historyAt_ = -1;
    bool selected_ = false;

    const Line& at(uint64_t number) const
    {
        return lines_[static_cast<size_t>(number % static_cast<uint64_t>(limit_))];
    }
    void addLine(StringView text, Level level, const Color* color);
    void updateShown();
    int shownCount() const;
    uint64_t shownNumber(int row) const;
    void drawLines(Context& ui, float height);
    bool drawInput(Context& ui);
    void complete(Context& ui);
};

} // namespace ig
