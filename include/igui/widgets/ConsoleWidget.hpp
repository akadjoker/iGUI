#pragma once

#include "Signal.hpp"
#include "TextClip.hpp"
#include "TextInputWidgets.hpp"
#include "Theme.hpp"
#include "Widget.hpp"
#include <ct/deque.hpp>
#include <igui/detail/SplitterHandle.hpp>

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
//    - Messages of several lines: a row shows the first ones (setRowLines), and the
//      details below the list the whole text of the selected one (setShowDetails)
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
    int lines = 1;       // lines of the message (ConsoleWidget::log counts them)
    uint64_t tag = 0;    // of the host: what the message is about
};

class ConsoleWidget : public Widget, public LineClipTarget
{
public:
    IG_WIDGET_CLASS(ConsoleWidget, Widget);

    ConsoleWidget();

    /// @brief Log a message at a given level. The tag comes back in the entry (LogEntry::tag).
    void log(LogLevel level, const String& message, uint64_t tag = 0);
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

    /// @brief The most lines of a message its row shows (default 2, never less than 1). A row is as tall as the
    ///        lines it shows; a message that has more ends with "...".
    void setRowLines(int n);
    int rowLines() const
    {
        return rowLines_;
    }

    /// @brief Show below the list the whole text of the selected message, read only, to select and copy, with a
    ///        handle between the two that is dragged (default false).
    void setShowDetails(bool v);
    bool showDetails() const
    {
        return showDetails_;
    }
    /// @brief Give the details room only while a message is selected (default false).
    void setDetailsOnDemand(bool on);
    /// @brief The height the details ask for; the list and the details each keep a minimum when there is room.
    ///        Until it is set, or the handle dragged, they take no more than two fifths.
    void setDetailsHeight(float h);
    float detailsHeight() const
    {
        return detailsH_;
    }
    /// @brief The text of the details; nullptr until setShowDetails(true).
    TextEdit* detailsView() const
    {
        return details_;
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
    /// @brief A double click on a message of the list, or Return with it selected.
    Signal<const LogEntry&> entryOpened;
    /// @brief A double click on a line of the details, or Return on it: the text of the line (a frame of a stack
    ///        trace, the place of an error). What it means is up to the host.
    Signal<const String&> detailActivated;
    /// @brief The message last pressed, or nullptr: none, or it is filtered out or gone from the log.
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
    void onMouseMove(MouseEvent& e) override;
    void onMouseLeave() override;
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
    // filters or the search differ from the ones the list was built with. A row
    // is 1 to rowLines_ lines tall; `top` is the lines of the rows before it,
    // counted from the first one ever put in the list (the front may be past 0),
    // so the row at a height is found by bisection.
    struct ShownRow
    {
        size_t serial;
        size_t top;
    };
    size_t firstSerial_ = 0;
    int rowLines_ = 2;
    mutable ct::Deque<ShownRow> shownRows_;
    mutable bool visibleValid_ = false;
    mutable bool builtTrace_ = true, builtInfo_ = true, builtWarn_ = true, builtError_ = true;
    mutable String builtSearch_;
    const ct::Deque<ShownRow>& visibleRows() const;
    void appendRow(size_t serial) const;
    const LogEntry& rowEntry(int row) const;
    int linesOf(const LogEntry& e) const;
    float rowTop(int row) const;
    float contentHeight() const;
    int rowAt(float y) const;
    int firstRowFrom(size_t serial) const;

    // ── Counts ───────────────────────────────────────────────────────────
    int countTrace_ = 0, countInfo_ = 0, countWarn_ = 0, countError_ = 0;
    void updateCount(LogLevel l, int delta);

    // ── Scroll ───────────────────────────────────────────────────────────
    float scrollY_ = 0;
    bool scrollLocked_ = false; // user scrolled up manually
    float barW_ = 8.0f;         // the thickness of its bar: the theme's (ScrollBar::thickness()) at the last layout, 8 before

    void scrollBy(float dy);
    void showRow(int row);

    // ── Selection ────────────────────────────────────────────────────────
    static constexpr size_t kNoSerial = static_cast<size_t>(-1);
    size_t selected_ = kNoSerial;
    void select(size_t serial);

    // ── Details ──────────────────────────────────────────────────────────
    static constexpr float kHandleH = 5.f;
    static constexpr float kMinPartH = 36.f;
    bool showDetails_ = false;
    bool detailsOnDemand_ = false;
    bool detailsShown() const;
    float detailsH_ = 96.f;
    bool detailsSized_ = false;
    TextEdit* details_ = nullptr;
    size_t detailsSerial_ = kNoSerial; // the message details_ shows
    bool draggingHandle_ = false;
    bool hoverHandle_ = false;
    ig::detail::SplitterGesture handleGesture_;
    float listSpace() const;
    float shownDetailsHeight() const;
    Rect logRect(const Rect& abs) const;
    ig::detail::SplitterHandle handle(const Rect& abs) const;
    void syncDetails();
    void hoverAt(float x, float y);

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

    String lineScratch_; // the line being painted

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
    void paintMessage(PaintContext& ctx, const LogEntry& e, const Rect& area, float x, float lineY);
    void paintScrollbar(PaintContext& ctx, const Rect& logArea, float totalH);
    void paintHandle(PaintContext& ctx, const Rect& abs);

    void submitCommand();
    void historyUp();
    void historyDown();
};

} // namespace retained
} // namespace ig
