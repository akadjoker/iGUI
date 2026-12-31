#include "pch.hpp"
#include "CommandPalette.hpp"
#include "Theme.hpp"
#include "WidgetApp.hpp"

#include "ct/sort.hpp"

namespace ig
{
namespace retained
{

namespace
{
constexpr float kRowHeight = 26.0f;

char lower(char c)
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}
bool wordChar(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c & 0x80);
}
} // namespace

// The keys of the list are taken before the field sees them.
class CommandPalette::Input : public TextInput
{
public:
    explicit Input(CommandPalette* palette)
            : palette_(palette)
    {
    }
    void onKeyPress(KeyEvent& e) override
    {
        if (!e.ctrl && !e.alt && !e.shift && !e.super)
        {
            if (e.key == Key::Return || e.key == Key::KPEnter)
            {
                e.consumed = true;
                palette_->chooseCurrent();
                return;
            }
            if (palette_->moveKey(e.key))
            {
                e.consumed = true;
                return;
            }
        }
        TextInput::onKeyPress(e);
    }

private:
    CommandPalette* palette_;
};

class CommandPalette::List : public Widget
{
public:
    explicit List(CommandPalette* palette)
            : palette_(palette)
    {
    }
    Vec2f sizeHint() const override
    {
        return { palette_->width_, kRowHeight * static_cast<float>(palette_->shownRows()) };
    }
    int rowAt(float y) const
    {
        const Rect abs = absoluteRect();
        if (y < abs.y || y >= abs.bottom()) return -1;
        const int row = palette_->top_ + static_cast<int>((y - abs.y) / kRowHeight);
        return row < palette_->matchCount() ? row : -1;
    }
    void onMouseMove(MouseEvent& e) override
    {
        const int row = rowAt(e.y);
        if (row >= 0) palette_->setCurrentRow(row);
        Widget::onMouseMove(e);
    }
    void onMousePress(MouseEvent& e) override
    {
        press_ = e.button == 0 ? rowAt(e.y) : -1;
        e.consumed = true;
    }
    void onMouseRelease(MouseEvent& e) override
    {
        const int row = absoluteRect().contains(e.x, e.y) ? rowAt(e.y) : -1;
        const bool click = e.button == 0 && row >= 0 && row == press_;
        press_ = -1;
        e.consumed = true;
        if (!click) return;
        palette_->setCurrentRow(row);
        palette_->chooseCurrent();
    }
    void onMouseScroll(MouseEvent& e) override
    {
        const int most = Math::max2(0, palette_->matchCount() - palette_->shownRows());
        const int top = Math::clamp(palette_->top_ - static_cast<int>(Math::sane(e.scrollY, 0.0f, -100.0f, 100.0f) * 3.0f), 0, most);
        if (top != palette_->top_)
        {
            palette_->top_ = top;
            markDirty();
        }
        e.consumed = true;
    }
    void paint(PaintContext& ctx) override
    {
        if (!visible_) return;
        const Rect abs = absoluteRect();
        const Theme& t = Theme::instance();
        const float text = floorf((kRowHeight - ctx.font.GetFontSize()) * 0.5f) + ctx.font.GetAscender();
        ctx.pushClip(abs);
        for (int i = 0; i < palette_->shownRows(); ++i)
        {
            const int row = palette_->top_ + i;
            if (row >= palette_->matchCount()) break;
            const Command& c = palette_->commands_[static_cast<size_t>(palette_->found_[static_cast<size_t>(row)].command)];
            const float y = abs.y + kRowHeight * static_cast<float>(i);
            if (row == palette_->current_)
            {
                ctx.fill.SetColor(t.menuBarItemHover.r, t.menuBarItemHover.g, t.menuBarItemHover.b, t.menuBarItemHover.a);
                ctx.fill.RoundedRectangle(abs.x, y, abs.w, kRowHeight, t.borderRadius, 6, true);
            }
            const String& detail = c.action ? c.action->shortcut() : c.detail;
            const float right = detail.empty() ? 0.0f : ctx.font.GetTextWidth(detail.c_str()) + 16.0f;
            ctx.pushClip({ abs.x, y, Math::max2(0.0f, abs.w - right), kRowHeight });
            float x = abs.x + 8.0f;
            if (!c.prefix.empty())
            {
                ctx.font.SetColor(t.textDisabled);
                ctx.font.Print(c.prefix.c_str(), x, y + text);
                x += ctx.font.GetTextWidth(c.prefix.c_str());
            }
            ctx.font.SetColor(t.textColor);
            ctx.font.Print(c.action ? c.action->text().c_str() : c.text.c_str(), x, y + text);
            ctx.popClip();
            if (right > 0.0f)
            {
                ctx.font.SetColor(t.textDisabled);
                ctx.font.Print(detail.c_str(), abs.right() - right + 8.0f, y + text);
            }
        }
        ctx.popClip();
        clearDirty();
    }

private:
    CommandPalette* palette_;
    int press_ = -1;
};

CommandPalette::CommandPalette()
        : PopupPanel(LayoutDir::Vertical)
{
    setPadding(8.0f);
    setSpacing(6.0f);
    input_ = addChild(static_cast<TextInput*>(new Input(this)));
    input_->setPlaceholder("Type a command");
    input_->textChanged.connect([this](const String&) { filter(); });
    list_ = addChild(new List(this));
    setFocusTarget(input_);
}

CommandPalette::~CommandPalette()
{
    clearCommands();
}

int CommandPalette::addCommand(const String& text, const String& detail)
{
    Command c;
    c.id = nextId_++;
    c.text = text;
    c.detail = detail;
    commands_.push_back(c);
    if (isOpen()) filter();
    return c.id;
}

int CommandPalette::addAction(Action* action, const String& prefix)
{
    if (!action) return -1;
    Command c;
    const int id = c.id = nextId_++;
    c.prefix = prefix;
    c.action = action;
    c.gone = action->destroyed.connect([this, id] {
        for (Command& each: commands_)
            if (each.id == id) each.action = nullptr; // (its signals are going away: nothing to disconnect)
        removeCommand(id);
    });
    commands_.push_back(c);
    if (isOpen()) filter();
    return id;
}

void CommandPalette::addMenu(const Menu* menu, const String& name)
{
    visitMenu(menu, name.empty() ? String() : name + ": ", 0);
}

void CommandPalette::visitMenu(const Menu* menu, const String& path, int depth)
{
    if (!menu || depth > 16) return; // (a submenu may lead back to its menu)
    for (int i = 0; i < menu->actionCount(); ++i)
    {
        Action* a = menu->action(i);
        if (!a || a->isSeparator()) continue;
        if (a->submenu()) visitMenu(a->submenu(), path + a->text() + ": ", depth + 1);
        else
            addAction(a, path);
    }
}

void CommandPalette::removeCommand(int id)
{
    for (size_t i = 0; i < commands_.size(); ++i)
    {
        if (commands_[i].id != id) continue;
        if (commands_[i].action) commands_[i].action->destroyed.disconnect(commands_[i].gone);
        commands_.erase(commands_.begin() + static_cast<int>(i));
        filter(); // (what was found names the commands by their place)
        return;
    }
}

void CommandPalette::clearCommands()
{
    for (Command& c: commands_)
        if (c.action) c.action->destroyed.disconnect(c.gone);
    commands_.clear();
    found_.clear();
    current_ = -1;
    top_ = 0;
    markDirty();
}

void CommandPalette::setPlaceholder(const String& text)
{
    input_->setPlaceholder(text);
}

void CommandPalette::setMaxRows(int rows)
{
    maxRows_ = Math::clamp(rows, 1, 100);
    setCurrentRow(current_);
    invalidateLayout();
}

void CommandPalette::setPaletteWidth(float w)
{
    width_ = Math::sane(w, width_, 80.0f, 4000.0f);
    invalidateLayout();
}

int CommandPalette::shownRows() const
{
    return Math::min2(maxRows_, Math::max2(1, commandCount()));
}

Widget::Vec2f CommandPalette::sizeHint() const
{
    const float room = static_cast<float>(WidgetApp::instance().width()) - 16.0f;
    return { Math::max2(80.0f, Math::min2(width_, room)), BoxLayout::sizeHint().y };
}

void CommandPalette::openCentered()
{
    input_->setText("");
    current_ = -1;
    top_ = 0;
    filter();
    const Vec2f size = sizeHint();
    WidgetApp& app = WidgetApp::instance();
    open(floorf((static_cast<float>(app.width()) - size.x) * 0.5f), floorf(static_cast<float>(app.height()) * 0.12f));
}

int CommandPalette::score(const char* typed, const char* text)
{
    int total = 0, run = 0;
    const char* at = text;
    for (const char* t = typed; *t; ++t)
    {
        if (*t == ' ') continue;
        const char* found = nullptr;
        // The start of a word is taken before a letter in the middle of one, unless the letters run together.
        if (run && lower(*at) == lower(*t)) found = at;
        for (const char* p = at; !found && *p; ++p)
            if (lower(*p) == lower(*t) && (p == text || !wordChar(p[-1]))) found = p;
        if (found && found != at)
        {
            // only if what is left can still be found after it
            const char* rest = found + 1;
            for (const char* q = t + 1; *q; ++q)
            {
                if (*q == ' ') continue;
                while (*rest && lower(*rest) != lower(*q)) ++rest;
                if (!*rest)
                {
                    found = nullptr;
                    break;
                }
                ++rest;
            }
        }
        for (const char* p = at; !found && *p; ++p)
            if (lower(*p) == lower(*t)) found = p;
        if (!found) return -1;
        const bool start = found == text || !wordChar(found[-1]);
        run = found == at && t != typed ? run + 1 : 1;
        total += 1 + (run > 1 ? 6 : 0) + (start ? 5 : 0) + (found == text ? 3 : 0);
        at = found + 1;
    }
    return total;
}

void CommandPalette::filter()
{
    const int chosenId = matchAt(current_);
    found_.clear();
    const char* typed = input_->text().c_str();
    for (size_t i = 0; i < commands_.size(); ++i)
    {
        const Command& c = commands_[i];
        if (c.action && !c.action->isEnabled()) continue;
        const char* text = c.action ? c.action->text().c_str() : c.text.c_str();
        Found f;
        f.command = static_cast<int>(i);
        f.score = score(typed, text);
        if (f.score < 0 && !c.prefix.empty())
        {
            f.score = score(typed, (c.prefix + text).c_str());
            if (f.score > 0) f.score = 1 + f.score / 4; // (the text itself is the better answer)
        }
        if (f.score >= 0) found_.push_back(f);
    }
    ct::sort(found_.begin(), found_.end(),
            [](const Found& a, const Found& b) { return a.score != b.score ? a.score > b.score : a.command < b.command; });
    int row = 0;
    if (!*typed)
        for (int i = 0; i < matchCount(); ++i)
            if (matchAt(i) == chosenId) row = i;
    top_ = 0;
    current_ = -1;
    setCurrentRow(row);
    list_->markDirty();
}

int CommandPalette::matchAt(int row) const
{
    if (row < 0 || row >= matchCount()) return -1;
    const size_t at = static_cast<size_t>(found_[static_cast<size_t>(row)].command);
    return at < commands_.size() ? commands_[at].id : -1;
}

void CommandPalette::setCurrentRow(int row)
{
    row = matchCount() ? Math::clamp(row, 0, matchCount() - 1) : -1;
    if (row >= 0)
    {
        if (row < top_) top_ = row;
        if (row >= top_ + shownRows()) top_ = row - shownRows() + 1;
    }
    if (row == current_) return;
    current_ = row;
    list_->markDirty();
}

bool CommandPalette::moveKey(int key)
{
    if (key != Key::Up && key != Key::Down && key != Key::PageUp && key != Key::PageDown) return false;
    if (matchCount()) setCurrentRow(listKeyTarget(key, current_, matchCount(), shownRows()));
    return true;
}

bool CommandPalette::rowRect(int row, Rect& out) const
{
    if (row < top_ || row >= top_ + shownRows() || row >= matchCount()) return false;
    const Rect abs = list_->absoluteRect();
    out = { abs.x, abs.y + kRowHeight * static_cast<float>(row - top_), abs.w, kRowHeight };
    return true;
}

void CommandPalette::chooseCurrent()
{
    const int id = matchAt(current_);
    if (id < 0) return;
    close();
    // The panel or the action may be deleted by a handler: each is looked for again before it is used.
    bool gone = false;
    const Signal<>::SlotId slot = destroyed.connect([&gone] { gone = true; });
    chosen.emit(id);
    if (gone) return;
    destroyed.disconnect(slot);
    for (const Command& c: commands_)
        if (c.id == id)
        {
            if (c.action) c.action->trigger(); // (last)
            return;
        }
}

} // namespace retained
} // namespace ig
