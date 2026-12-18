#include "ConsoleWidget.hpp"
#include "ScrollWidgets.hpp"
#include "Utf8.hpp"
#include <cstdarg>

// ═════════════════════════════════════════════════════════════════════════════
//  Helpers
// ═════════════════════════════════════════════════════════════════════════════

namespace
{

inline float setupFont(PaintContext& ctx, const Color& color, float size = 14.f)
{
    ctx.font.SetFontSize(size);
    ctx.font.SetBatch(&ctx.text);
    ctx.font.SetColor(color);
    return ctx.font.GetAscender();
}

inline bool containsCI(const String& haystack, const String& needle)
{
    if (needle.empty()) return true;
    auto it = std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(),
            [](char a, char b)
            { return std::tolower((unsigned char) a) == std::tolower((unsigned char) b); });
    return it != haystack.end();
}

} // namespace

// ═════════════════════════════════════════════════════════════════════════════
//  Constructor
// ═════════════════════════════════════════════════════════════════════════════

ConsoleWidget::ConsoleWidget()
{
    acceptsFocus_ = true;
}

// ═════════════════════════════════════════════════════════════════════════════
//  Logging API
// ═════════════════════════════════════════════════════════════════════════════

void ConsoleWidget::log(LogLevel level, const String& message)
{
    float ts = ig::retained::GetIO().deltaTime; // approximate — callers can set real ts

    if (collapse_ && !entries_.empty())
    {
        auto& last = entries_.back();
        if (last.level == level && last.message == message)
        {
            last.count++;
            updateCount(level, 1);
            markDirty();
            return;
        }
    }

    entries_.push_back({ level, message, ts, 1 });
    if (visibleValid_ && passesFilter(entries_.back()))
        shownLines_.push_back(firstSerial_ + entries_.size() - 1);
    updateCount(level, 1);
    trimEntries();

    if (autoScroll_ && !scrollLocked_)
    {
        // Will snap to bottom in paint
    }
    markDirty();
}

void ConsoleWidget::logf(LogLevel level, const char* fmt, ...)
{
    char buf[2048];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    log(level, buf);
}

void ConsoleWidget::clear()
{
    firstSerial_ += entries_.size();
    entries_.clear();
    shownLines_.clear();
    countTrace_ = countInfo_ = countWarn_ = countError_ = 0;
    scrollY_ = 0;
    scrollLocked_ = false;
    selectedLine_ = -1;
    markDirty();
}

// ═════════════════════════════════════════════════════════════════════════════
//  Filter
// ═════════════════════════════════════════════════════════════════════════════

void ConsoleWidget::setFilter(LogLevel level, bool show)
{
    switch (level)
    {
        case LogLevel::Trace:
            showTrace_ = show;
            break;
        case LogLevel::Info:
            showInfo_ = show;
            break;
        case LogLevel::Warn:
            showWarn_ = show;
            break;
        case LogLevel::Error:
            showError_ = show;
            break;
    }
    markDirty();
}

bool ConsoleWidget::filter(LogLevel level) const
{
    switch (level)
    {
        case LogLevel::Trace:
            return showTrace_;
        case LogLevel::Info:
            return showInfo_;
        case LogLevel::Warn:
            return showWarn_;
        case LogLevel::Error:
            return showError_;
    }
    return true;
}

void ConsoleWidget::setSearchText(const String& s)
{
    searchText_ = s;
    markDirty();
}

const ct::Deque<size_t>& ConsoleWidget::visibleLines() const
{
    if (!visibleValid_ || builtTrace_ != showTrace_ || builtInfo_ != showInfo_ ||
            builtWarn_ != showWarn_ || builtError_ != showError_ || !(builtSearch_ == searchText_))
    {
        shownLines_.clear();
        for (size_t i = 0; i < entries_.size(); ++i)
            if (passesFilter(entries_[i])) shownLines_.push_back(firstSerial_ + i);
        builtTrace_ = showTrace_;
        builtInfo_ = showInfo_;
        builtWarn_ = showWarn_;
        builtError_ = showError_;
        builtSearch_ = searchText_;
        visibleValid_ = true;
    }
    return shownLines_;
}

const LogEntry& ConsoleWidget::visibleEntry(int line) const
{
    return entries_[visibleLines()[static_cast<size_t>(line)] - firstSerial_];
}

bool ConsoleWidget::passesFilter(const LogEntry& e) const
{
    switch (e.level)
    {
        case LogLevel::Trace:
            if (!showTrace_) return false;
            break;
        case LogLevel::Info:
            if (!showInfo_) return false;
            break;
        case LogLevel::Warn:
            if (!showWarn_) return false;
            break;
        case LogLevel::Error:
            if (!showError_) return false;
            break;
    }
    if (!searchText_.empty() && !containsCI(e.message, searchText_)) return false;
    return true;
}

// ═════════════════════════════════════════════════════════════════════════════
//  Internal
// ═════════════════════════════════════════════════════════════════════════════

void ConsoleWidget::trimEntries()
{
    while ((int) entries_.size() > maxLines_)
    {
        updateCount(entries_.front().level, -entries_.front().count);
        entries_.pop_front();
        ++firstSerial_;
        while (!shownLines_.empty() && shownLines_.front() < firstSerial_) shownLines_.pop_front();
    }
}

int ConsoleWidget::messageCount(LogLevel level) const
{
    switch (level)
    {
        case LogLevel::Trace:
            return countTrace_;
        case LogLevel::Info:
            return countInfo_;
        case LogLevel::Warn:
            return countWarn_;
        case LogLevel::Error:
            return countError_;
    }
    return 0;
}

void ConsoleWidget::updateCount(LogLevel l, int delta)
{
    switch (l)
    {
        case LogLevel::Trace:
            countTrace_ += delta;
            break;
        case LogLevel::Info:
            countInfo_ += delta;
            break;
        case LogLevel::Warn:
            countWarn_ += delta;
            break;
        case LogLevel::Error:
            countError_ += delta;
            break;
    }
}

// ═════════════════════════════════════════════════════════════════════════════
//  Colors
// ═════════════════════════════════════════════════════════════════════════════

Color ConsoleWidget::levelColor(LogLevel l) const
{
    const ConsoleColors& c = colors();
    switch (l)
    {
        case LogLevel::Trace:
            return c.trace;
        case LogLevel::Info:
            return c.text;
        case LogLevel::Warn:
            return c.warn;
        case LogLevel::Error:
            return c.error;
    }
    return c.text;
}

Color ConsoleWidget::levelBgColor(LogLevel l) const
{
    const ConsoleColors& c = colors();
    switch (l)
    {
        case LogLevel::Trace:
            return { 0, 0, 0, 0 };
        case LogLevel::Info:
            return { 0, 0, 0, 0 };
        case LogLevel::Warn:
            return c.warnBg;
        case LogLevel::Error:
            return c.errorBg;
    }
    return { 0, 0, 0, 0 };
}

const char* ConsoleWidget::levelTag(LogLevel l) const
{
    switch (l)
    {
        case LogLevel::Trace:
            return "[TRC]";
        case LogLevel::Info:
            return "[INF]";
        case LogLevel::Warn:
            return "[WRN]";
        case LogLevel::Error:
            return "[ERR]";
    }
    return "[???]";
}

// ═════════════════════════════════════════════════════════════════════════════
//  Layout
// ═════════════════════════════════════════════════════════════════════════════

void ConsoleWidget::layout()
{
    Widget::layout();
    barW_ = ScrollBar::thickness(); // (painting uses this one: the theme is asked at layout)
}

// ═════════════════════════════════════════════════════════════════════════════
//  Paint
// ═════════════════════════════════════════════════════════════════════════════

void ConsoleWidget::paint(PaintContext& ctx)
{
    if (!visible_) return;
    Rect r = absoluteRect();
    ctx.pushClip(r);

    // Background
    ctx.fill.SetColor(bgColor_.a > 0 ? bgColor_ : colors().bg);
    ctx.fillRect(r.x, r.y, r.w, r.h);

    // Sub-areas
    const float toolbarH = toolbarHeight();
    const float inputH = inputHeight();
    Rect toolbar = { r.x, r.y, r.w, toolbarH };
    Rect input = { r.x, r.bottom() - inputH, r.w, inputH };
    Rect logArea = { r.x, r.y + toolbarH, r.w, r.h - toolbarH - inputH };

    if (showToolbar_) paintToolbar(ctx, toolbar);
    paintLog(ctx, logArea);
    if (showInput_) paintInput(ctx, input);

    ctx.popClip();

    // Don't call Widget::paint for children — console is self-contained
}

// ─── Toolbar ─────────────────────────────────────────────────────────────────

namespace
{
constexpr float kClearWidth = 24.f;
}

void ConsoleWidget::paintToolbar(PaintContext& ctx, const Rect& area)
{
    const ConsoleColors& cc = colors();
    // Toolbar bg
    ctx.fill.SetColor(cc.toolbarBg);
    ctx.fillRect(area.x, area.y, area.w, area.h);

    // Separator line
    ctx.line.SetColor(cc.line);
    ctx.drawLine(area.x, area.bottom(), area.right(), area.bottom());

    float asc = setupFont(ctx, { 180, 180, 190, 255 }, 12.f);
    float px = area.x + 6.f;
    float cy = area.y + (area.h - 12.f) * 0.5f;

    // Filter toggle buttons: [T] [I] [W] [E]
    struct FilterBtn
    {
        const char* label;
        bool* active;
        Color onColor;
        int count;
    };
    FilterBtn btns[] = {
        { "T", &showTrace_, cc.trace, countTrace_ },
        { "I", &showInfo_, cc.infoTag, countInfo_ },
        { "W", &showWarn_, cc.warn, countWarn_ },
        { "E", &showError_, cc.error, countError_ },
    };

    for (auto& b: btns)
    {
        float bw = 32.f;
        float bh = 18.f;
        float by = area.y + (area.h - bh) * 0.5f;

        // Button bg
        if (*b.active)
        {
            ctx.fill.SetColor(b.onColor.r, b.onColor.g, b.onColor.b, 40);
        }
        else
        {
            ctx.fill.SetColor(cc.buttonOff);
        }
        ctx.fillRoundedRect(px, by, bw, bh, 3.f);

        // Label + count
        char buf[32];
        snprintf(buf, sizeof(buf), "%s%d", b.label, b.count);
        Color tc = *b.active ? b.onColor : cc.buttonOffText;
        setupFont(ctx, tc, 11.f);
        float tw = ctx.font.GetTextWidth(buf);
        ctx.font.Print(buf, px + (bw - tw) * 0.5f,
                by + (bh - 11.f) * 0.5f + ctx.font.GetAscender());

        px += bw + 4.f;
    }

    // Clear button: a bin, as the other icon-only buttons
    {
        float bw = kClearWidth, bh = 18.f;
        float by = area.y + (area.h - bh) * 0.5f;
        ctx.fill.SetColor(cc.clearBg);
        ctx.fillRoundedRect(px, by, bw, bh, 3.f);
        const float isz = 14.f;
        ctx.drawIcon(IconId::Trash, px + (bw - isz) * 0.5f, by + (bh - isz) * 0.5f, isz, cc.clearIcon);
        px += bw + 8.f;
    }

    // Search box
    if (searchMode_)
    {
        float sw = area.right() - px - 6.f;
        if (sw > 40.f)
        {
            float bh = 18.f;
            float by = area.y + (area.h - bh) * 0.5f;
            ctx.fill.SetColor(cc.searchBg);
            ctx.fillRoundedRect(px, by, sw, bh, 3.f);
            ctx.line.SetColor(cc.searchBorder);
            ctx.lineRoundedRect(px, by, sw, bh, 3.f);

            setupFont(ctx, cc.text, 12.f);
            const char* disp = searchBuf_.c_str();
            if (searchBuf_.empty())
            {
                setupFont(ctx, cc.searchHint, 12.f);
                disp = "Search...";
            }
            ctx.pushClip({ px + 4.f, by, sw - 8.f, bh });
            ctx.font.Print(disp, px + 4.f,
                    by + (bh - 12.f) * 0.5f + ctx.font.GetAscender());
            ctx.popClip();
        }
    }
}

// ─── Log area ────────────────────────────────────────────────────────────────

void ConsoleWidget::paintLog(PaintContext& ctx, const Rect& area)
{
    ctx.pushClip(area);
    const ConsoleColors& cc = colors();

    const ct::Deque<size_t>& visible = visibleLines();
    const int visCount = static_cast<int>(visible.size());
    float totalH = visCount * kLineH;

    // Auto-scroll: snap to bottom when not locked
    if (autoScroll_ && !scrollLocked_)
    {
        float maxScroll = std::max(0.f, totalH - area.h);
        scrollY_ = maxScroll;
    }

    // Clamp scroll
    float maxScroll = std::max(0.f, totalH - area.h);
    if (scrollY_ > maxScroll) scrollY_ = maxScroll;
    if (scrollY_ < 0) scrollY_ = 0;

    float y = area.y - scrollY_;

    // Lines above the one at the top of the view are skipped below anyway
    for (int visIdx = std::max(0, static_cast<int>(scrollY_ / kLineH) - 1); visIdx < visCount;
            visIdx++)
    {
        const LogEntry& e = entries_[visible[static_cast<size_t>(visIdx)] - firstSerial_];

        float lineY = y + visIdx * kLineH;

        // Skip if above or below viewport
        if (lineY + kLineH < area.y) continue;
        if (lineY > area.bottom()) break;

        // Row bg for warn/error levels
        Color bg = levelBgColor(e.level);
        if (bg.a > 0)
        {
            ctx.fill.SetColor(bg);
            ctx.fillRect(area.x, lineY, area.w, kLineH);
        }

        // Selection highlight
        if (visIdx == selectedLine_)
        {
            ctx.fill.SetColor(cc.selection);
            ctx.fillRect(area.x, lineY, area.w, kLineH);
        }

        float px = area.x + 6.f;
        float textY = lineY + (kLineH - 12.f) * 0.5f;

        // Timestamp
        if (showTimestamp_)
        {
            char ts[16];
            numtext::cformat(ts, sizeof(ts), "%.2f", e.timestamp);
            setupFont(ctx, cc.timestamp, 11.f);
            ctx.font.Print(ts, px, textY + ctx.font.GetAscender());
            px += 50.f;
        }

        // Level tag
        setupFont(ctx, levelColor(e.level), 12.f);
        ctx.font.Print(levelTag(e.level), px, textY + ctx.font.GetAscender());
        px += ctx.font.GetTextWidth(levelTag(e.level)) + 6.f;

        // Message
        setupFont(ctx, levelColor(e.level), 12.f);
        ctx.font.Print(e.message.c_str(), px, textY + ctx.font.GetAscender());

        // Collapse badge
        if (e.count > 1)
        {
            char badge[16];
            snprintf(badge, sizeof(badge), "x%d", e.count);
            float msgW = ctx.font.GetTextWidth(e.message.c_str());
            float bx = px + msgW + 8.f;
            setupFont(ctx, cc.badgeText, 10.f);
            float bw = ctx.font.GetTextWidth(badge) + 8.f;
            float bh = 14.f;
            float by = lineY + (kLineH - bh) * 0.5f;
            ctx.fill.SetColor(cc.badgeBg);
            ctx.fillRoundedRect(bx, by, bw, bh, 3.f);
            ctx.font.Print(badge, bx + 4.f, by + (bh - 10.f) * 0.5f + ctx.font.GetAscender());
        }
    }

    // Scrollbar
    if (totalH > area.h)
    {
        paintScrollbar(ctx, area, totalH);
    }

    ctx.popClip();
}

// ─── Scrollbar ───────────────────────────────────────────────────────────────

void ConsoleWidget::paintScrollbar(PaintContext& ctx, const Rect& logArea, float totalH)
{
    float sbW = barW_;
    float sbX = logArea.right() - sbW;
    float ratio = totalH > 0.f ? logArea.h / totalH : 1.f;
    float thumbH = std::max(20.f, logArea.h * ratio);
    float maxScroll = totalH - logArea.h;
    float t = (maxScroll > 0) ? scrollY_ / maxScroll : 0.f;
    float thumbY = logArea.y + t * (logArea.h - thumbH);

    // Track and thumb: the colours of every other scroll bar
    ctx.fill.SetColor(ScrollBar::trackColor());
    ctx.fillRect(sbX, logArea.y, sbW, logArea.h);

    ctx.fill.SetColor(ScrollBar::thumbColor());
    ctx.fillRoundedRect(sbX + 1.f, thumbY, sbW - 2.f, thumbH, 3.f);
}

// ─── Input bar ───────────────────────────────────────────────────────────────

void ConsoleWidget::paintInput(PaintContext& ctx, const Rect& area)
{
    const ConsoleColors& cc = colors();
    // Background
    ctx.fill.SetColor(cc.inputBg);
    ctx.fillRect(area.x, area.y, area.w, area.h);

    // Top separator
    ctx.line.SetColor(cc.line);
    ctx.drawLine(area.x, area.y, area.right(), area.y);

    // Prompt
    float px = area.x + 6.f;
    float textY = area.y + (area.h - 13.f) * 0.5f;
    setupFont(ctx, cc.prompt, 13.f);
    ctx.font.Print(">", px, textY + ctx.font.GetAscender());
    px += 14.f;

    // Input text
    setupFont(ctx, cc.text, 13.f);
    float asc = ctx.font.GetAscender();
    ctx.pushClip({ px, area.y, area.w - 20.f, area.h });
    ctx.font.Print(inputBuf_.c_str(), px, textY + asc);

    // Cursor blink
    if (inputFocused_)
    {
        float cw = 0;
        if (cursorPos_ > 0 && cursorPos_ <= (int) inputBuf_.size())
        {
            String sub = inputBuf_.substr(0, cursorPos_);
            cw = ctx.font.GetTextWidth(sub.c_str());
        }
        ctx.fill.SetColor(cc.caret);
        ctx.fillRect(px + cw, area.y + 4.f, 1.5f, area.h - 8.f);
    }
    ctx.popClip();
}

// ═════════════════════════════════════════════════════════════════════════════
//  Mouse events
// ═════════════════════════════════════════════════════════════════════════════

const LogEntry* ConsoleWidget::selectedEntry() const
{
    if (selectedLine_ < 0) return nullptr;
    int visIdx = 0;
    for (const auto& entry : entries_) {
        if (!passesFilter(entry)) continue;
        if (visIdx == selectedLine_) return &entry;
        visIdx++;
    }
    return nullptr;
}

void ConsoleWidget::onMousePress(MouseEvent& e)
{
    Rect r = absoluteRect();
    const float toolbarH = toolbarHeight();
    const float inputH = inputHeight();
    Rect toolbar = { r.x, r.y, r.w, toolbarH };
    Rect input = { r.x, r.bottom() - inputH, r.w, inputH };
    Rect logArea = { r.x, r.y + toolbarH, r.w, r.h - toolbarH - inputH };

    // Click in toolbar — check filter buttons & clear
    if (toolbar.contains(e.x, e.y))
    {
        float px = r.x + 6.f;
        float bh = 18.f;
        float by = toolbar.y + (toolbar.h - bh) * 0.5f;

        bool* filters[] = { &showTrace_, &showInfo_, &showWarn_, &showError_ };
        for (int i = 0; i < 4; i++)
        {
            float bw = 32.f;
            Rect btn = { px, by, bw, bh };
            if (btn.contains(e.x, e.y))
            {
                *filters[i] = !*filters[i];
                markDirty();
                e.consumed = true;
                return;
            }
            px += bw + 4.f;
        }

        // Clear button
        {
            float bw = kClearWidth;
            Rect btn = { px, by, bw, bh };
            if (btn.contains(e.x, e.y))
            {
                clear();
                e.consumed = true;
                return;
            }
        }
        e.consumed = true;
        return;
    }

    // Click in log area — select line
    if (logArea.contains(e.x, e.y))
    {
        float relY = e.y - logArea.y + scrollY_;
        int line = (int) (relY / kLineH);

        // Map to visible index
        const int visCount = static_cast<int>(visibleLines().size());

        if (line >= 0 && line < visCount) selectedLine_ = line;
        else
            selectedLine_ = -1;

        inputFocused_ = false;
        setFocused(true);
        markDirty();
        e.consumed = true;
        if (const LogEntry* entry = selectedEntry()) entryActivated.emit(*entry);
        return;
    }

    // Click in input area — focus input
    if (input.contains(e.x, e.y))
    {
        inputFocused_ = true;
        setFocused(true);

        // Rough cursor placement
        float px = r.x + 20.f;
        float clickX = e.x - px;
        if (clickX < 0) clickX = 0;

        // Binary-ish search for cursor pos
        int best = (int) inputBuf_.size();
        for (int i = 0; i <= (int) inputBuf_.size(); i++)
        {
            String sub = inputBuf_.substr(0, i);
            // Need a temp context but we don't have one — just set to end
        }
        cursorPos_ = best;

        markDirty();
        e.consumed = true;
        return;
    }
}

void ConsoleWidget::onMouseRelease(MouseEvent& e)
{
    e.consumed = true;
}

void ConsoleWidget::onMouseScroll(MouseEvent& e)
{
    Rect r = absoluteRect();
    Rect logArea = { r.x, r.y + toolbarHeight(), r.w, r.h - toolbarHeight() - inputHeight() };

    if (!logArea.contains(e.x, e.y)) return;

    scrollY_ -= e.scrollY * kLineH * 3.f;

    const int visCount = static_cast<int>(visibleLines().size());
    float totalH = visCount * kLineH;
    float maxScroll = std::max(0.f, totalH - logArea.h);

    if (scrollY_ < 0) scrollY_ = 0;
    if (scrollY_ > maxScroll) scrollY_ = maxScroll;

    // Determine if user is at bottom
    scrollLocked_ = (scrollY_ < maxScroll - 1.f);

    markDirty();
    e.consumed = true;
}

// ═════════════════════════════════════════════════════════════════════════════
//  Key events
// ═════════════════════════════════════════════════════════════════════════════

void ConsoleWidget::onKeyPress(KeyEvent& e)
{
    // Ctrl+F — toggle search
    if (e.ctrl && e.key == ig::retained::Key::F && showToolbar_)
    {
        searchMode_ = !searchMode_;
        if (!searchMode_)
        {
            searchBuf_.clear();
            searchText_.clear();
        }
        inputFocused_ = showInput_ && !searchMode_;
        markDirty();
        e.consumed = true;
        return;
    }

    // Ctrl+C — copy selected line
    if (e.ctrl && e.key == ig::retained::Key::C)
    {
        if (selectedLine_ >= 0 && selectedLine_ < static_cast<int>(visibleLines().size()))
        {
            auto& io = ig::retained::GetIO();
            if (io.setClipboardText)
                io.setClipboardText(visibleEntry(selectedLine_).message.c_str());
        }
        e.consumed = true;
        return;
    }

    // Ctrl+L — clear
    if (e.ctrl && e.key == ig::retained::Key::L)
    {
        clear();
        e.consumed = true;
        return;
    }

    // Escape — clear search or deselect
    if (e.key == ig::retained::Key::Escape)
    {
        if (searchMode_)
        {
            searchMode_ = false;
            searchBuf_.clear();
            searchText_.clear();
        }
        else
        {
            selectedLine_ = -1;
        }
        markDirty();
        e.consumed = true;
        return;
    }

    // If search mode, route keys to search buffer
    if (searchMode_ && !inputFocused_)
    {
        if (e.key == ig::retained::Key::Backspace)
        {
            const size_t prev = utf8PrevOffset(searchBuf_, searchBuf_.size());
            searchBuf_.erase(prev, searchBuf_.size() - prev);
            searchText_ = searchBuf_;
            markDirty();
            e.consumed = true;
            return;
        }
        if (e.key == ig::retained::Key::Return)
        {
            searchMode_ = false;
            inputFocused_ = showInput_;
            markDirty();
            e.consumed = true;
            return;
        }
        // Text handled in onTextInput
        e.consumed = true;
        return;
    }

    // Input focused — command line keys
    if (inputFocused_)
    {
        // the clipboard keys act on the input line (TextClip.hpp); Ctrl+C is above: it copies the selected line of the log, so the line is copied with Ctrl+Insert
        const textclip::Action clip = textclip::keyAction(e);
        if (clip == textclip::Action::Paste || clip == textclip::Action::Cut || (clip == textclip::Action::Copy && e.key == ig::retained::Key::Insert))
        {
            e.consumed = true;
            textclip::run(*this, clip);
            return;
        }
        switch (e.key)
        {
            case ig::retained::Key::Return:
            case ig::retained::Key::KPEnter:
                submitCommand();
                e.consumed = true;
                return;

            case ig::retained::Key::Backspace:
                if (cursorPos_ > 0)
                {
                    const int prev = static_cast<int>(utf8PrevOffset(inputBuf_, cursorPos_));
                    inputBuf_.erase(prev, cursorPos_ - prev);
                    cursorPos_ = prev;
                    markDirty();
                }
                e.consumed = true;
                return;

            case ig::retained::Key::Delete:
                if (cursorPos_ < (int) inputBuf_.size())
                {
                    const int next = static_cast<int>(utf8NextOffset(inputBuf_, cursorPos_));
                    inputBuf_.erase(cursorPos_, next - cursorPos_);
                    markDirty();
                }
                e.consumed = true;
                return;

            case ig::retained::Key::Left:
                if (cursorPos_ > 0)
                {
                    cursorPos_ = static_cast<int>(utf8PrevOffset(inputBuf_, cursorPos_));
                    markDirty();
                }
                e.consumed = true;
                return;

            case ig::retained::Key::Right:
                if (cursorPos_ < (int) inputBuf_.size())
                {
                    cursorPos_ = static_cast<int>(utf8NextOffset(inputBuf_, cursorPos_));
                    markDirty();
                }
                e.consumed = true;
                return;

            case ig::retained::Key::Home:
                cursorPos_ = 0;
                markDirty();
                e.consumed = true;
                return;

            case ig::retained::Key::End:
                cursorPos_ = (int) inputBuf_.size();
                markDirty();
                e.consumed = true;
                return;

            case ig::retained::Key::Up:
                historyUp();
                e.consumed = true;
                return;

            case ig::retained::Key::Down:
                historyDown();
                e.consumed = true;
                return;
        }
    }
    else
    {
        // Not in input — arrow keys scroll log / move selection
        if (e.key == ig::retained::Key::Up)
        {
            if (selectedLine_ > 0) selectedLine_--;
            markDirty();
            e.consumed = true;
            return;
        }
        if (e.key == ig::retained::Key::Down)
        {
            const int visCount = static_cast<int>(visibleLines().size());
            if (selectedLine_ < visCount - 1) selectedLine_++;
            markDirty();
            e.consumed = true;
            return;
        }
        // Tab to focus input
        if (e.key == ig::retained::Key::Tab && showInput_)
        {
            inputFocused_ = true;
            markDirty();
            e.consumed = true;
            return;
        }
    }
}

void ConsoleWidget::onTextInput(KeyEvent& e)
{
    if (e.text[0] == '\0') return;

    if (searchMode_ && !inputFocused_)
    {
        searchBuf_ += e.text;
        searchText_ = searchBuf_;
        markDirty();
        e.consumed = true;
        return;
    }

    if (inputFocused_)
    {
        String ins(e.text);
        inputBuf_.insert(cursorPos_, ins);
        cursorPos_ += (int) ins.size();
        markDirty();
        e.consumed = true;
    }
}

// ═════════════════════════════════════════════════════════════════════════════
//  Command history
// ═════════════════════════════════════════════════════════════════════════════

void ConsoleWidget::submitCommand()
{
    if (inputBuf_.empty()) return;

    // Add to history
    if (history_.empty() || history_.back() != inputBuf_) history_.push_back(inputBuf_);
    historyIdx_ = -1;

    // Log it as Info
    log(LogLevel::Info, "> " + inputBuf_);

    // Emit signal
    String cmd = inputBuf_;
    inputBuf_.clear();
    cursorPos_ = 0;
    markDirty();

    onCommand.emit(cmd);
}

void ConsoleWidget::historyUp()
{
    if (history_.empty()) return;
    if (historyIdx_ < 0) historyIdx_ = (int) history_.size() - 1;
    else if (historyIdx_ > 0)
        historyIdx_--;

    inputBuf_ = history_[historyIdx_];
    cursorPos_ = (int) inputBuf_.size();
    markDirty();
}

void ConsoleWidget::historyDown()
{
    if (history_.empty() || historyIdx_ < 0) return;
    historyIdx_++;
    if (historyIdx_ >= (int) history_.size())
    {
        historyIdx_ = -1;
        inputBuf_.clear();
    }
    else
    {
        inputBuf_ = history_[historyIdx_];
    }
    cursorPos_ = (int) inputBuf_.size();
    markDirty();
}
