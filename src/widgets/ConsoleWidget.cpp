#include "ConsoleWidget.hpp"
#include "ScrollWidgets.hpp"
#include "Utf8.hpp"
#include "WidgetApp.hpp"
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

int countLines(const String& text)
{
    size_t end = text.size();
    while (end > 0 && (text[end - 1] == '\n' || text[end - 1] == '\r')) --end;
    int lines = 1;
    for (size_t i = 0; i < end; ++i)
        if (text[i] == '\n') ++lines;
    return lines;
}

// The whole text of a message. A double click still selects the word, and it hands over the line too.
class ConsoleDetails : public TextEdit
{
public:
    IG_WIDGET_CLASS(ConsoleDetails, TextEdit);

    Signal<const String&> lineActivated;

    ConsoleDetails()
    {
        setReadOnly(true);
        setShowLineNumbers(false);
        setWordWrap(true);
    }

    void onMousePress(MouseEvent& e) override
    {
        TextEdit::onMousePress(e);
        if (e.button == 0 && e.clickCount == 2 && isEnabledInTree()) activateLine();
    }

    void onKeyPress(KeyEvent& e) override
    {
        if (e.key == Key::Return || e.key == Key::KPEnter)
        {
            e.consumed = true;
            activateLine();
            return;
        }
        TextEdit::onKeyPress(e);
    }

private:
    void activateLine()
    {
        const String line = lineAt(cursorPos().line);
        if (!line.empty()) WidgetApp::instance().emitGone(this, lineActivated, line);
    }
};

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

void ConsoleWidget::log(LogLevel level, const String& message, uint64_t tag)
{
    float ts = ig::retained::GetIO().deltaTime; // approximate — callers can set real ts

    if (collapse_ && !entries_.empty())
    {
        auto& last = entries_.back();
        if (last.level == level && last.tag == tag && last.message == message)
        {
            last.count++;
            updateCount(level, 1);
            markDirty();
            return;
        }
    }

    entries_.push_back({ level, message, ts, 1, countLines(message), tag });
    if (visibleValid_ && passesFilter(entries_.back())) appendRow(firstSerial_ + entries_.size() - 1);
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
    shownRows_.clear();
    countTrace_ = countInfo_ = countWarn_ = countError_ = 0;
    scrollY_ = 0;
    scrollLocked_ = false;
    select(kNoSerial);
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
    syncDetails();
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
    syncDetails();
    markDirty();
}

const ct::Deque<ConsoleWidget::ShownRow>& ConsoleWidget::visibleRows() const
{
    if (!visibleValid_ || builtTrace_ != showTrace_ || builtInfo_ != showInfo_ ||
            builtWarn_ != showWarn_ || builtError_ != showError_ || !(builtSearch_ == searchText_))
    {
        shownRows_.clear();
        for (size_t i = 0; i < entries_.size(); ++i)
            if (passesFilter(entries_[i])) appendRow(firstSerial_ + i);
        builtTrace_ = showTrace_;
        builtInfo_ = showInfo_;
        builtWarn_ = showWarn_;
        builtError_ = showError_;
        builtSearch_ = searchText_;
        visibleValid_ = true;
    }
    return shownRows_;
}

int ConsoleWidget::linesOf(const LogEntry& e) const
{
    return e.lines < rowLines_ ? e.lines : rowLines_;
}

void ConsoleWidget::appendRow(size_t serial) const
{
    size_t top = 0;
    if (!shownRows_.empty())
    {
        const ShownRow& last = shownRows_.back();
        top = last.top + static_cast<size_t>(linesOf(entries_[last.serial - firstSerial_]));
    }
    shownRows_.push_back({ serial, top });
}

const LogEntry& ConsoleWidget::rowEntry(int row) const
{
    return entries_[visibleRows()[static_cast<size_t>(row)].serial - firstSerial_];
}

float ConsoleWidget::rowTop(int row) const
{
    const ct::Deque<ShownRow>& rows = visibleRows();
    return static_cast<float>(rows[static_cast<size_t>(row)].top - rows.front().top) * kLineH;
}

float ConsoleWidget::contentHeight() const
{
    const int count = static_cast<int>(visibleRows().size());
    return count > 0 ? rowTop(count - 1) + static_cast<float>(linesOf(rowEntry(count - 1))) * kLineH : 0.f;
}

// The last row that starts at or above y (from the top of the first one).
int ConsoleWidget::rowAt(float y) const
{
    int low = 0, high = static_cast<int>(visibleRows().size());
    while (high - low > 1)
    {
        const int middle = low + (high - low) / 2;
        if (rowTop(middle) <= y) low = middle;
        else
            high = middle;
    }
    return low;
}

// The first row whose message is `serial` or a later one; the number of rows when there is none.
int ConsoleWidget::firstRowFrom(size_t serial) const
{
    const ct::Deque<ShownRow>& rows = visibleRows();
    int low = 0, high = static_cast<int>(rows.size());
    while (low < high)
    {
        const int middle = low + (high - low) / 2;
        if (rows[static_cast<size_t>(middle)].serial < serial) low = middle + 1;
        else
            high = middle;
    }
    return low;
}

void ConsoleWidget::setRowLines(int n)
{
    if (n < 1) n = 1;
    if (n == rowLines_) return;
    rowLines_ = n;
    visibleValid_ = false;
    markDirty();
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
        const int frontLines = linesOf(entries_.front());
        entries_.pop_front();
        ++firstSerial_;
        while (!shownRows_.empty() && shownRows_.front().serial < firstSerial_)
        {
            if (scrollLocked_) scrollY_ -= static_cast<float>(frontLines) * kLineH; // what is in view stays there
            shownRows_.pop_front();
        }
    }
    if (selected_ != kNoSerial && selected_ < firstSerial_) select(kNoSerial);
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
    if (details_)
    {
        const float h = shownDetailsHeight();
        details_->setVisible(h > 0.f);
        details_->setFontScale(12.f / Theme::instance().fontSize);
        details_->setRect({ 0.f, rect_.h - inputHeight() - h, rect_.w, h });
        details_->layout();
    }
}

// ═════════════════════════════════════════════════════════════════════════════
//  Details
// ═════════════════════════════════════════════════════════════════════════════

void ConsoleWidget::setShowDetails(bool v)
{
    if (showDetails_ == v) return;
    showDetails_ = v;
    draggingHandle_ = hoverHandle_ = false;
    cursor_ = CursorType::Arrow;
    if (v && !details_)
    {
        ConsoleDetails* details = createChild<ConsoleDetails>();
        details->lineActivated.connect(
                [this](const String& line) { WidgetApp::instance().emitGone(this, detailActivated, line); });
        details_ = details;
    }
    syncDetails();
    invalidateLayout();
    markDirty();
}

void ConsoleWidget::setDetailsOnDemand(bool on)
{
    if (detailsOnDemand_ == on) return;
    detailsOnDemand_ = on;
    invalidateLayout();
    markDirty();
}

bool ConsoleWidget::detailsShown() const
{
    return showDetails_ && (!detailsOnDemand_ || detailsSerial_ != kNoSerial);
}

void ConsoleWidget::setDetailsHeight(float h)
{
    if (!(h >= 0.f) || (detailsSized_ && h == detailsH_)) return;
    detailsH_ = h;
    detailsSized_ = true;
    invalidateLayout();
    markDirty();
}

// What the list, the handle and the details share.
float ConsoleWidget::listSpace() const
{
    return Math::max2(0.f, rect_.h - toolbarHeight() - inputHeight());
}

float ConsoleWidget::shownDetailsHeight() const
{
    if (!detailsShown()) return 0.f;
    const float room = listSpace() - kHandleH;
    if (room < 2.f * kMinPartH) return Math::max2(0.f, room * 0.5f);
    const float most = detailsSized_ ? room - kMinPartH : room * 0.4f;
    return Math::max2(kMinPartH, Math::min2(detailsH_, most));
}

Rect ConsoleWidget::logRect(const Rect& abs) const
{
    const float taken = detailsShown() ? shownDetailsHeight() + kHandleH : 0.f;
    return { abs.x, abs.y + toolbarHeight(), abs.w, Math::max2(0.f, listSpace() - taken) };
}

ig::detail::SplitterHandle ConsoleWidget::handle(const Rect& abs) const
{
    const Rect log = logRect(abs);
    return { { abs.x, log.bottom(), abs.w, detailsShown() ? kHandleH : 0.f }, false };
}

void ConsoleWidget::syncDetails()
{
    if (!details_ || !showDetails_) return;
    const LogEntry* entry = selectedEntry();
    const size_t serial = entry ? selected_ : kNoSerial;
    if (serial == detailsSerial_) return;
    if (detailsOnDemand_ && (serial == kNoSerial) != (detailsSerial_ == kNoSerial)) invalidateLayout();
    detailsSerial_ = serial;
    details_->setText(entry ? entry->message : String());
    details_->setCursorPos(0, 0);
    details_->scrollToRow(0);
}

void ConsoleWidget::hoverAt(float x, float y)
{
    const bool over = detailsShown() && handle(absoluteRect()).rect.contains(x, y);
    if (over != hoverHandle_) markDirty();
    hoverHandle_ = over;
    cursor_ = over || draggingHandle_ ? CursorType::SizeV : CursorType::Arrow;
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

    if (showToolbar_) paintToolbar(ctx, toolbar);
    paintLog(ctx, logRect(r));
    if (detailsShown())
    {
        paintHandle(ctx, r);
        details_->paint(ctx);
    }
    if (showInput_) paintInput(ctx, input);

    ctx.popClip();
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

    const int visCount = static_cast<int>(visibleRows().size());
    const float totalH = contentHeight();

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

    const float y = area.y - scrollY_;

    for (int row = rowAt(scrollY_); row < visCount; ++row)
    {
        const LogEntry& e = rowEntry(row);
        const float lineY = y + rowTop(row);
        const float rowH = static_cast<float>(linesOf(e)) * kLineH;
        if (lineY > area.bottom()) break;

        // Row bg for warn/error levels
        Color bg = levelBgColor(e.level);
        if (bg.a > 0)
        {
            ctx.fill.SetColor(bg);
            ctx.fillRect(area.x, lineY, area.w, rowH);
        }

        // Selection highlight
        if (visibleRows()[static_cast<size_t>(row)].serial == selected_)
        {
            ctx.fill.SetColor(cc.selection);
            ctx.fillRect(area.x, lineY, area.w, rowH);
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

        paintMessage(ctx, e, area, px, lineY);
    }

    // Scrollbar
    if (totalH > area.h)
    {
        paintScrollbar(ctx, area, totalH);
    }

    ctx.popClip();
}

// The lines of a message its row shows, each on its own; x is where the text begins.
void ConsoleWidget::paintMessage(PaintContext& ctx, const LogEntry& e, const Rect& area, float x, float lineY)
{
    constexpr size_t kMaxBytes = 1024; // more than any list shows: the rest of the line is in the details
    const ConsoleColors& cc = colors();
    const int lines = linesOf(e);
    size_t start = 0;
    for (int i = 0; i < lines; ++i)
    {
        size_t end = start;
        while (end < e.message.size() && e.message[end] != '\n') ++end;
        size_t stop = end;
        if (stop > start && e.message[stop - 1] == '\r') --stop;
        if (stop - start > kMaxBytes)
        {
            stop = start + kMaxBytes;
            while (stop > start && (static_cast<unsigned char>(e.message[stop]) & 0xC0) == 0x80) --stop;
        }
        lineScratch_.assign(e.message.c_str() + start, stop - start);
        if (i == lines - 1 && e.lines > lines) lineScratch_ += " ...";
        start = end + 1;

        const float textY = lineY + static_cast<float>(i) * kLineH + (kLineH - 12.f) * 0.5f;
        setupFont(ctx, levelColor(e.level), 12.f);
        ctx.font.Print(lineScratch_.c_str(), x, textY + ctx.font.GetAscender());

        // Collapse badge
        if (i == 0 && e.count > 1)
        {
            char badge[16];
            snprintf(badge, sizeof(badge), "x%d", e.count);
            const float msgW = ctx.font.GetTextWidth(lineScratch_.c_str());
            setupFont(ctx, cc.badgeText, 10.f);
            const float bw = ctx.font.GetTextWidth(badge) + 8.f;
            const float bh = 14.f;
            const float bx = Math::min2(x + msgW + 8.f, area.right() - barW_ - bw - 4.f);
            const float by = lineY + (kLineH - bh) * 0.5f;
            if (bx < x + msgW)
            {
                // It covers the end of a message that does not fit
                ctx.fill.SetColor(bgColor_.a > 0 ? bgColor_ : cc.bg);
                ctx.fillRect(bx - 4.f, lineY, area.right() - bx + 4.f, kLineH);
            }
            ctx.fill.SetColor(cc.badgeBg);
            ctx.fillRoundedRect(bx, by, bw, bh, 3.f);
            ctx.font.Print(badge, bx + 4.f, by + (bh - 10.f) * 0.5f + ctx.font.GetAscender());
        }
    }
}

// ─── Handle of the details ───────────────────────────────────────────────────

void ConsoleWidget::paintHandle(PaintContext& ctx, const Rect& abs)
{
    const LayoutColors& lc = Theme::instance().layout;
    const ig::detail::SplitterHandle h = handle(abs);
    const bool hot = hoverHandle_ || draggingHandle_;
    ctx.fill.SetColor(draggingHandle_ ? lc.splitHandleDrag : hot ? lc.splitHandleHover : lc.splitHandle);
    ctx.fillRect(h.rect.x, h.rect.y, h.rect.w, h.rect.h);
    ctx.fill.SetColor(hot ? lc.splitGripHot : lc.splitGrip);
    h.drawGrip([&ctx](const ig::Vec2& at, float radius)
            { ctx.fillRect(at.x - radius, at.y - radius, 2.f * radius, 2.f * radius); });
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
    if (selected_ < firstSerial_ || selected_ - firstSerial_ >= entries_.size()) return nullptr;
    const LogEntry& entry = entries_[selected_ - firstSerial_];
    return passesFilter(entry) ? &entry : nullptr;
}

void ConsoleWidget::select(size_t serial)
{
    selected_ = serial;
    syncDetails();
    markDirty();
}

void ConsoleWidget::onMousePress(MouseEvent& e)
{
    Rect r = absoluteRect();
    const float toolbarH = toolbarHeight();
    const float inputH = inputHeight();
    Rect toolbar = { r.x, r.y, r.w, toolbarH };
    Rect input = { r.x, r.bottom() - inputH, r.w, inputH };
    const Rect logArea = logRect(r);

    if (e.button == 0 && detailsShown() && handle(r).rect.contains(e.x, e.y))
    {
        draggingHandle_ = true;
        handleGesture_.begin({ e.x, e.y }, shownDetailsHeight(), ig::detail::SplitterPart::Handle, false, false);
        hoverAt(e.x, e.y);
        markDirty();
        e.consumed = true;
        return;
    }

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
                syncDetails();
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
        const float at = e.y - logArea.y + scrollY_;
        const bool onRow = at >= 0.f && at < contentHeight();

        inputFocused_ = false;
        setFocused(true);
        select(onRow ? visibleRows()[static_cast<size_t>(rowAt(at))].serial : kNoSerial);
        e.consumed = true;
        if (!onRow) return;
        const LogEntry* entry = selectedEntry();
        if (entry && WidgetApp::instance().emitGone(this, entryActivated, *entry)) return;
        entry = selectedEntry();
        if (entry && e.button == 0 && e.clickCount == 2)
            WidgetApp::instance().emitGone(this, entryOpened, *entry);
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
    if (!draggingHandle_ || e.button != 0) return;
    draggingHandle_ = false;
    hoverAt(e.x, e.y);
    markDirty();
}

void ConsoleWidget::onMouseMove(MouseEvent& e)
{
    hoverAt(e.x, e.y);
    if (!draggingHandle_) return;
    e.consumed = true;
    const float bottom = 2.f * handleGesture_.start - handleGesture_.move({ e.x, e.y }, false);
    setDetailsHeight(Math::max2(kMinPartH, Math::min2(bottom, listSpace() - kHandleH - kMinPartH)));
}

void ConsoleWidget::onMouseLeave()
{
    Widget::onMouseLeave();
    if (hoverHandle_) markDirty();
    hoverHandle_ = false;
}

// Moves the view, and locks it where it is when that is not the end.
void ConsoleWidget::scrollBy(float dy)
{
    const float maxScroll = Math::max2(0.f, contentHeight() - logRect(absoluteRect()).h);
    scrollY_ = Math::max2(0.f, Math::min2(scrollY_ + dy, maxScroll));
    scrollLocked_ = scrollY_ < maxScroll - 1.f;
    markDirty();
}

void ConsoleWidget::showRow(int row)
{
    const float top = rowTop(row);
    const float bottom = top + static_cast<float>(linesOf(rowEntry(row))) * kLineH;
    const float h = logRect(absoluteRect()).h;
    if (top < scrollY_) scrollBy(top - scrollY_);
    else if (bottom > scrollY_ + h)
        scrollBy(bottom - h - scrollY_);
}

void ConsoleWidget::onMouseScroll(MouseEvent& e)
{
    Rect r = absoluteRect();
    if (!logRect(r).contains(e.x, e.y)) return;
    scrollBy(-e.scrollY * kLineH * 3.f);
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
            setSearchText(String());
        }
        inputFocused_ = showInput_ && !searchMode_;
        markDirty();
        e.consumed = true;
        return;
    }

    // Ctrl+C — copy selected line
    if (e.ctrl && e.key == ig::retained::Key::C)
    {
        if (const LogEntry* entry = selectedEntry())
        {
            auto& io = ig::retained::GetIO();
            if (io.setClipboardText) io.setClipboardText(entry->message.c_str());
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
            setSearchText(String());
        }
        else
        {
            select(kNoSerial);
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
            setSearchText(searchBuf_);
            e.consumed = true;
            return;
        }
        if (e.key == ig::retained::Key::Return || e.key == ig::retained::Key::KPEnter)
        {
            searchMode_ = false;
            inputFocused_ = showInput_;
            markDirty();
            e.consumed = true;
            return;
        }
        // Text handled in onTextInput
        if (e.key == ig::retained::Key::Delete) e.consumed = true;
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
        const bool up = e.key == ig::retained::Key::Up;
        if (up || e.key == ig::retained::Key::Down)
        {
            e.consumed = true;
            const int count = static_cast<int>(visibleRows().size());
            if (count == 0) return;
            const int from = selected_ == kNoSerial ? (up ? count : 0) : firstRowFrom(selected_);
            const bool onRow = from < count && visibleRows()[static_cast<size_t>(from)].serial == selected_;
            const int row = Math::max2(0, Math::min2(up ? from - 1 : from + (onRow ? 1 : 0), count - 1));
            showRow(row);
            select(visibleRows()[static_cast<size_t>(row)].serial);
            return;
        }
        if (e.key == ig::retained::Key::Return || e.key == ig::retained::Key::KPEnter)
        {
            if (const LogEntry* entry = selectedEntry())
            {
                e.consumed = true;
                WidgetApp::instance().emitGone(this, entryOpened, *entry);
            }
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
        setSearchText(searchBuf_);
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
