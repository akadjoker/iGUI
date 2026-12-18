#pragma once

#include "Signal.hpp"
#include "TextClip.hpp"
#include "Theme.hpp"
#include "Widget.hpp"
#include <ct/deque.hpp>

// ═════════════════════════════════════════════════════════════════════════════
//  ConsoleWidget — full-featured developer console / log viewer
//
//    auto* con = parent->createChild<ConsoleWidget>();
//    con->log(LogLevel::Info,  "Server started on port 8080");
//    con->log(LogLevel::Warn,  "Texture not found: grass.png");
//    con->log(LogLevel::Error, "Shader compile failed");
//    con->onCommand.connect([](const String& cmd) { eval(cmd); });
//
//  Features:
//    - Log levels: Trace, Info, Warn, Error with per-level color + filter
//    - Toolbar: level toggle buttons, clear, search field, entry counts
//    - Auto-scroll with sticky bottom (pauses on manual scroll-up)
//    - Command input with history (Up/Down arrows)
//    - Text search / highlight (Ctrl+F or type in search box)
//    - Max line cap (oldest entries evicted)
//    - Copy selected line(s) to clipboard (Ctrl+C)
//    - Timestamps (optional, toggleable)
//    - Scrollbar
// ═════════════════════════════════════════════════════════════════════════════

namespace ig
{
namespace retained
{
enum class LogLevel
{
    Trace,
    Info,
    Warn,
    Error
};

struct LogEntry
{
    LogLevel level = LogLevel::Info;
    String message;
    float timestamp = 0; // seconds since app start
    int count = 1;       // collapse duplicate consecutive messages
};

class ConsoleWidget : public Widget, public LineClipTarget
{
public:
    IG_WIDGET_CLASS(ConsoleWidget, Widget);

    ConsoleWidget();

    /// @brief Log a message at a given level.
    void log(LogLevel level, const String& message);
    /// @brief Log a printf-style formatted message.
    void logf(LogLevel level, const char* fmt, ...);
    /// @brief Clear all log entries.
    void clear();

    /// @brief Set maximum log entries (oldest evicted).
    void setMaxLines(int n)
    {
        maxLines_ = n;
        trimEntries();
    }
    /// @brief Get the max line count.
    int maxLines() const
    {
        return maxLines_;
    }

    /// @brief Show or hide timestamps.
    void setShowTimestamp(bool v)
    {
        showTimestamp_ = v;
        markDirty();
    }
    /// @brief Check if timestamps are shown.
    bool showTimestamp() const
    {
        return showTimestamp_;
    }

    /// @brief Enable auto-scroll to bottom on new entries.
    void setAutoScroll(bool v)
    {
        autoScroll_ = v;
    }
    /// @brief Check if auto-scroll is enabled.
    bool autoScroll() const
    {
        return autoScroll_;
    }

    /// @brief Collapse consecutive duplicate messages.
    void setCollapseDuplicates(bool v)
    {
        collapse_ = v;
    }
    /// @brief Check if duplicate collapsing is enabled.
    bool collapseDuplicates() const
    {
        return collapse_;
    }

    /// @brief Show the bar of level filters and the clear button at the top (default true). A host that has
    ///        its own bar for them (setFilter, clear) hides it.
    void setShowToolbar(bool v)
    {
        showToolbar_ = v;
        if (!v) searchMode_ = false;
        markDirty();
    }
    bool showToolbar() const
    {
        return showToolbar_;
    }
    /// @brief Show the command line at the bottom (default true). Hidden, the console only shows the log and
    ///        onCommand is never emitted.
    void setShowInput(bool v)
    {
        showInput_ = v;
        if (!v) inputFocused_ = false;
        markDirty();
    }
    bool showInput() const
    {
        return showInput_;
    }

    /// @brief Show or hide a log level in the output.
    void setFilter(LogLevel level, bool show);
    /// @brief Check if a log level is visible.
    bool filter(LogLevel level) const;
    /// @brief Set text search/highlight filter.
    void setSearchText(const String& s);
    /// @brief Get the current search filter text.
    const String& searchText() const
    {
        return searchText_;
    }
    /// @brief Messages of @p level still in the log, repeats included.
    int messageCount(LogLevel level) const;

    /// @brief Set the console background color (alpha 0: follow the theme again).
    void setBgColor(const Color& c)
    {
        bgColor_ = c;
    }

    /// @brief Give this console colours of its own for the toolbar, the log, the level colours and the input row, in
    ///        place of the theme's (Theme::console). A theme change then leaves them alone: WidgetApp::themeChanged
    ///        is the place to set them again.
    void setColors(const ConsoleColors& c)
    {
        colors_ = c;
        ownColors_ = true;
    }
    /// @brief Follow the theme's colours again (the default).
    void useThemeColors()
    {
        ownColors_ = false;
    }
    /// @brief The colours this console paints with.
    const ConsoleColors& colors() const
    {
        return ownColors_ ? colors_ : Theme::instance().console;
    }

    /// @brief Emitted when a command is submitted.
    Signal<const String&> onCommand;
    /// @brief A press on a line of the log: the entry under the pointer. A
    /// host turns "file:line:" messages into a jump to the editor.
    Signal<const LogEntry&> entryActivated;
    /// @brief The line last pressed, or nullptr.
    const LogEntry* selectedEntry() const;

    // ── Overrides ────────────────────────────────────────────────────────
    Vec2f sizeHint() const override
    {
        return { 400, 250 };
    }
    void paint(PaintContext& ctx) override;
    void layout() override;
    void onMousePress(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseScroll(MouseEvent& e) override;
    void onKeyPress(KeyEvent& e) override;
    void onTextInput(KeyEvent& e) override;
    bool wantsTextInput() const override { return inputFocused_ || searchMode_; }

private:
    // ── Entries ──────────────────────────────────────────────────────────
    ct::Deque<LogEntry> entries_;
    int maxLines_ = 10000;
    bool collapse_ = true;
    bool showTimestamp_ = false;
    bool autoScroll_ = true;

    void trimEntries();

    // ── Filter state ─────────────────────────────────────────────────────
    bool showTrace_ = true;
    bool showInfo_ = true;
    bool showWarn_ = true;
    bool showError_ = true;
    String searchText_;

    bool passesFilter(const LogEntry& e) const;

    // Entries that pass the filters, by serial number (entries_[i] is serial
    // firstSerial_ + i): kept as lines are logged and trimmed, rebuilt when the
    // filters or the search differ from the ones the list was built with.
    size_t firstSerial_ = 0;
    mutable ct::Deque<size_t> shownLines_;
    mutable bool visibleValid_ = false;
    mutable bool builtTrace_ = true, builtInfo_ = true, builtWarn_ = true, builtError_ = true;
    mutable String builtSearch_;
    const ct::Deque<size_t>& visibleLines() const;
    const LogEntry& visibleEntry(int line) const;

    // ── Counts ───────────────────────────────────────────────────────────
    int countTrace_ = 0, countInfo_ = 0, countWarn_ = 0, countError_ = 0;
    void updateCount(LogLevel l, int delta);

    // ── Scroll ───────────────────────────────────────────────────────────
    float scrollY_ = 0;
    bool scrollLocked_ = false; // user scrolled up manually
    float barW_ = 8.0f;         // the thickness of its bar: the theme's (ScrollBar::thickness()) at the last layout, 8 before

    // ── Selection ────────────────────────────────────────────────────────
    int selectedLine_ = -1;

    // ── Command input ────────────────────────────────────────────────────
    String inputBuf_;
    bool inputFocused_ = false;
    int cursorPos_ = 0;
    IG_LINE_CLIP(inputBuf_, cursorPos_) // the clipboard keys of the input line (TextClip.hpp); Ctrl+C is still the copy of the selected line of the log

    // ── Command history ──────────────────────────────────────────────────
    ct::Vector<String> history_;
    int historyIdx_ = -1;

    // ── Search mode ──────────────────────────────────────────────────────
    bool searchMode_ = false;
    String searchBuf_;

    // ── Layout rects ─────────────────────────────────────────────────────
    static constexpr float kToolbarH = 24.f;
    static constexpr float kInputH = 26.f;
    bool showToolbar_ = true;
    bool showInput_ = true;
    float toolbarHeight() const
    {
        return showToolbar_ ? kToolbarH : 0.0f;
    }
    float inputHeight() const
    {
        return showInput_ ? kInputH : 0.0f;
    }
    static constexpr float kLineH = 18.f;

    Color bgColor_ = Color(0, 0, 0, 0); // alpha 0: follow the console colours' background
    ConsoleColors colors_;
    bool ownColors_ = false;

    // ── Helpers ──────────────────────────────────────────────────────────
    Color levelColor(LogLevel l) const;
    Color levelBgColor(LogLevel l) const;
    const char* levelTag(LogLevel l) const;

    void paintToolbar(PaintContext& ctx, const Rect& area);
    void paintLog(PaintContext& ctx, const Rect& area);
    void paintInput(PaintContext& ctx, const Rect& area);
    void paintScrollbar(PaintContext& ctx, const Rect& logArea, float totalH);

    void submitCommand();
    void historyUp();
    void historyDown();
};

} // namespace retained
} // namespace ig
