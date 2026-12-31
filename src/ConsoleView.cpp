#include "igui/ConsoleView.hpp"

#include <string.h>

namespace ig
{

namespace
{

bool startsWith(const String& word, StringView start)
{
    return word.size() >= start.size() && memcmp(word.data(), start.data(), start.size()) == 0;
}

} // namespace

void ConsoleView::addLine(StringView text, Level level, const Color* color)
{
    const uint64_t number = first_ + static_cast<uint64_t>(count_);
    const size_t slot = static_cast<size_t>(number % static_cast<uint64_t>(limit_));
    if (count_ == limit_)
        ++first_;
    else
        ++count_;
    if (slot >= lines_.size()) lines_.resize(slot + 1u);
    Line& line = lines_[slot];
    line.text.clear();
    line.text.append(text.data(), text.size());
    line.level = level;
    line.custom = color != nullptr;
    if (color) line.color = *color;
}

void ConsoleView::add(StringView text, Level level)
{
    size_t start = 0u;
    for (size_t i = 0u; i <= text.size(); ++i)
    {
        if (i < text.size() && text[i] != '\n') continue;
        // A break at the end closes the line, it does not open another.
        if (i < text.size() || i > start || text.empty())
            addLine(StringView(text.data() + start, i - start), level, nullptr);
        start = i + 1u;
    }
}

void ConsoleView::add(StringView text, const Color& color)
{
    size_t start = 0u;
    for (size_t i = 0u; i <= text.size(); ++i)
    {
        if (i < text.size() && text[i] != '\n') continue;
        if (i < text.size() || i > start || text.empty())
            addLine(StringView(text.data() + start, i - start), Level::Info, &color);
        start = i + 1u;
    }
}

void ConsoleView::clear()
{
    // The numbers go on, so nothing kept by number points at a new line.
    first_ += static_cast<uint64_t>(count_);
    count_ = 0;
    selected_ = false;
    lines_.clear();
    shown_.clear();
    shownStart_ = 0u;
    filtered_ = first_;
}

StringView ConsoleView::line(int index) const
{
    if (index < 0 || index >= count_) return StringView();
    return StringView(at(first_ + static_cast<uint64_t>(index)).text);
}

void ConsoleView::setMaxLines(int lines)
{
    if (lines < 1) lines = 1;
    if (lines == limit_) return;
    const int kept = count_ < lines ? count_ : lines;
    const uint64_t first = first_ + static_cast<uint64_t>(count_ - kept);
    ct::Vector<Line> next;
    next.resize(count_ < lines ? static_cast<size_t>(0u) : static_cast<size_t>(lines));
    for (int i = 0; i < kept; ++i)
    {
        const uint64_t number = first + static_cast<uint64_t>(i);
        const size_t slot = static_cast<size_t>(number % static_cast<uint64_t>(lines));
        if (slot >= next.size()) next.resize(slot + 1u);
        next[slot] = at(number);
    }
    lines_ = next;
    first_ = first;
    count_ = kept;
    limit_ = lines;
}

void ConsoleView::setCompletions(Span<const StringView> words)
{
    words_.clear();
    for (size_t i = 0u; i < words.size(); ++i)
        words_.push_back(String(words[i].data(), words[i].size()));
}

void ConsoleView::updateShown()
{
    if (filter.text.empty())
    {
        shown_.clear();
        shownStart_ = 0u;
        filterText_.clear();
        filtered_ = first_;
        return;
    }
    if (!(filterText_ == filter.text))
    {
        filterText_ = filter.text;
        shown_.clear();
        shownStart_ = 0u;
        filtered_ = first_;
    }
    if (filtered_ < first_) filtered_ = first_;
    const uint64_t end = first_ + static_cast<uint64_t>(count_);
    for (; filtered_ < end; ++filtered_)
        if (filter.passes(StringView(at(filtered_).text))) shown_.push_back(filtered_);
    while (shownStart_ < shown_.size() && shown_[shownStart_] < first_) ++shownStart_;
    if (shownStart_ > 1024u && shownStart_ * 2u > shown_.size())
    {
        const size_t left = shown_.size() - shownStart_;
        for (size_t i = 0u; i < left; ++i) shown_[i] = shown_[shownStart_ + i];
        shown_.resize(left);
        shownStart_ = 0u;
    }
}

int ConsoleView::shownCount() const
{
    return filterText_.empty() ? count_ : static_cast<int>(shown_.size() - shownStart_);
}

uint64_t ConsoleView::shownNumber(int row) const
{
    return filterText_.empty() ? first_ + static_cast<uint64_t>(row)
                               : shown_[shownStart_ + static_cast<size_t>(row)];
}

String ConsoleView::copyText() const
{
    const uint64_t low = anchor_ < cursor_ ? anchor_ : cursor_;
    const uint64_t high = anchor_ < cursor_ ? cursor_ : anchor_;
    String out;
    for (int i = 0; i < count_; ++i)
    {
        const uint64_t number = first_ + static_cast<uint64_t>(i);
        if (selected_ && (number < low || number > high)) continue;
        const String& text = at(number).text;
        if (!filter.passes(StringView(text))) continue;
        out.append(text.data(), text.size());
        out.push_back('\n');
    }
    return out;
}

void ConsoleView::drawLines(Context& ui, float height)
{
    const TextMetrics metrics = ui.textMetrics(StringView("Xg"), 0.0f);
    const float rowHeight = (metrics.height > 1.0f ? metrics.height : 14.0f) + 3.0f;
    const Theme& theme = ui.theme();
    const int rows = shownCount();
    const uint64_t low = anchor_ < cursor_ ? anchor_ : cursor_;
    const uint64_t high = anchor_ < cursor_ ? cursor_ : anchor_;
    int first = 0;
    int last = 0;
    if (!ui.beginVirtualList("##lines", rows, rowHeight, height, first, last)) return;
    if (last > rows) last = rows;
    if (followTail && ui.scrollY() >= ui.maximumScrollY() - 1.0f)
        ui.setScrollY(static_cast<float>(rows) * rowHeight);
    for (int row = first; row < last; ++row)
    {
        const uint64_t number = shownNumber(row);
        const Line& line = at(number);
        const Rect bounds = ui.virtualListItemRect(row);
        ui.pushId(number);
        if (ui.selectable("##line", selected_ && number >= low && number <= high, bounds))
        {
            if (!selected_ || !ui.pressedWithShift()) anchor_ = number;
            cursor_ = number;
            selected_ = true;
        }
        ui.popId();
        const Color color = line.custom                    ? line.color
                            : line.level == Level::Error   ? errorColor
                            : line.level == Level::Warning ? warningColor
                            : line.level == Level::Command ? theme.textDisabled
                                                           : theme.labelText;
        ui.pushStyleColor(&Theme::labelText, color);
        ui.label(StringView(line.text), Vec2(bounds.x + 4.0f, bounds.y + 1.5f));
        ui.popStyleColor();
    }
    ui.endVirtualList();
}

void ConsoleView::complete(Context& ui)
{
    const size_t caret = ui.inputTextCursor();
    size_t start = caret < command_.size() ? caret : command_.size();
    const size_t end = start;
    while (start > 0u && command_[start - 1u] != ' ') --start;
    const StringView written(command_.data() + start, end - start);
    int matches = 0;
    String shared;
    for (const String& word: words_)
    {
        if (!startsWith(word, written)) continue;
        if (++matches == 1)
        {
            shared = word;
            continue;
        }
        size_t same = 0u;
        while (same < shared.size() && same < word.size() && shared[same] == word[same]) ++same;
        // Never half of a character.
        while (same > 0u && same < shared.size() &&
                (static_cast<unsigned char>(shared[same]) & 0xc0u) == 0x80u)
            --same;
        shared.resize(same);
    }
    if (matches == 0) return;
    if (matches > 1 && shared.size() == written.size())
    {
        String list;
        for (const String& word: words_)
        {
            if (!startsWith(word, written)) continue;
            if (!list.empty()) list.append("  ");
            list.append(word.data(), word.size());
        }
        add(StringView(list), Level::Command);
        return;
    }
    String next(command_.data(), start);
    next.append(shared.data(), shared.size());
    if (matches == 1 && (end >= command_.size() || command_[end] != ' ')) next.push_back(' ');
    const size_t place = next.size();
    next.append(command_.data() + end, command_.size() - end);
    command_ = next;
    ui.setInputTextSelection(place, place);
}

bool ConsoleView::drawInput(Context& ui)
{
    const unsigned flags = Context::InputTextFlags::EnterReturnsTrue |
                           Context::InputTextFlags::CaptureTab |
                           Context::InputTextFlags::CaptureUpDown;
    const bool sent = ui.inputTextWithHint("##command", ">", command_, ui.availableWidth(), flags);
    const bool focused = ui.isItemFocused();
    if (focused && ui.isKeyPressed(KeyCode::Tab)) complete(ui);
    const bool up = focused && ui.isKeyPressed(KeyCode::Up);
    const int entries = static_cast<int>(history_.size());
    if (up != (focused && ui.isKeyPressed(KeyCode::Down)))
    {
        // -1 is the line being written, kept while the history is looked at.
        const int before = historyAt_;
        if (up)
            historyAt_ = historyAt_ < 0 ? entries - 1 : historyAt_ > 0 ? historyAt_ - 1 : 0;
        else if (historyAt_ >= 0)
            historyAt_ = historyAt_ + 1 < entries ? historyAt_ + 1 : -1;
        if (historyAt_ != before)
        {
            if (before < 0) draft_ = command_;
            command_ = historyAt_ < 0 ? draft_ : history_[static_cast<size_t>(historyAt_)];
            ui.setInputTextSelection(command_.size(), command_.size());
        }
    }
    if (!sent || command_.empty()) return false;
    lastCommand_ = command_;
    command_.clear();
    ui.setInputTextSelection(0u, 0u);
    historyAt_ = -1;
    if (history_.empty() || !(history_.back() == lastCommand_))
    {
        if (history_.size() >= 200u) history_.erase(history_.begin());
        history_.push_back(lastCommand_);
    }
    String echo("> ");
    echo.append(lastCommand_.data(), lastCommand_.size());
    add(StringView(echo), Level::Command);
    if (handler_)
    {
        // The handler may draw or clear: it gets a copy.
        const String copy = lastCommand_;
        handler_(*this, StringView(copy), handlerUser_);
    }
    return true;
}

bool ConsoleView::draw(Context& ui, StringView id, float height)
{
    ui.pushId(id);
    const float rowHeight = ui.textMetrics(StringView("Xg"), 0.0f).height;
    // One row of widgets, with the space after it.
    float widget = ui.theme().itemSpacing + rowHeight + ui.theme().padding * 2.0f;
    bool copy = false;
    if (toolbar)
    {
        if (ui.button("Clear")) clear();
        ui.sameLine();
        copy = ui.button("Copy");
        ui.sameLine();
        ui.checkbox("Follow", followTail);
        ui.sameLine();
        ui.inputTextWithHint("##filter", "Filter: word, -word", filter.text, ui.availableWidth());
        widget = ui.itemRect().height + ui.theme().itemSpacing;
    }
    float list = height - (toolbar ? widget : 0.0f) - (input ? widget : 0.0f);
    if (!(list > rowHeight * 2.0f)) list = rowHeight * 2.0f;
    updateShown();
    drawLines(ui, list);
    const Rect area = ui.itemRect();
    const Vec2 pointer = ui.pointerPosition();
    const bool over = pointer.x >= area.x && pointer.x < area.x + area.width &&
                      pointer.y >= area.y && pointer.y < area.y + area.height;
    if (copy || (selected_ && over && ui.isWindowFocused() && !ui.wantsTextInput() &&
                        ui.shortcut(KeyCode::C)))
        ui.setClipboardText(StringView(copyText()));
    const bool sent = input && drawInput(ui);
    ui.popId();
    return sent;
}

} // namespace ig
