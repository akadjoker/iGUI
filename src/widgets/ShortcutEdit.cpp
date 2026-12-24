#include "pch.hpp"
#include "ShortcutEdit.hpp"
#include "FitClip.hpp"
#include "Theme.hpp"
#include "WidgetApp.hpp"

namespace ig
{
namespace retained
{

namespace
{
const char* const kListening = "Press a key...";
const char* const kNothing = "None";

const char* keyName(int key)
{
    switch (key)
    {
        case Key::Return:
        case Key::KPEnter: return "Enter";
        case Key::Escape: return "Escape";
        case Key::Space: return "Space";
        case Key::Tab: return "Tab";
        case Key::Backspace: return "Backspace";
        case Key::Delete: return "Delete";
        case Key::Insert: return "Insert";
        case Key::Home: return "Home";
        case Key::End: return "End";
        case Key::PageUp: return "PageUp";
        case Key::PageDown: return "PageDown";
        case Key::Left: return "Left";
        case Key::Right: return "Right";
        case Key::Up: return "Up";
        case Key::Down: return "Down";
        case '+': return "Plus";
        case '-': return "Minus";
        default: return nullptr;
    }
}
} // namespace

ShortcutEdit::ShortcutEdit(const String& shortcut)
        : shortcut_(shortcut)
{
    acceptsFocus_ = true;
    cursor_ = CursorType::Hand;
}

String ShortcutEdit::textOf(const KeyEvent& e)
{
    char name[8] = {};
    const char* text = keyName(e.key);
    if (!text && e.key >= Key::F1 && e.key <= Key::F12) snprintf(name, sizeof name, "F%d", e.key - Key::F1 + 1);
    else if (!text && e.key > ' ' && e.key < 127)
        name[0] = static_cast<char>(e.key >= 'a' && e.key <= 'z' ? e.key - 'a' + 'A' : e.key);
    if (!text && !name[0]) return String();
    String s;
    if (e.ctrl) s += "Ctrl+";
    if (e.shift) s += "Shift+";
    if (e.alt) s += "Alt+";
    if (e.super) s += "Super+";
    s += text ? text : name;
    return s;
}

void ShortcutEdit::setShortcut(const String& s)
{
    listening_ = false;
    markDirty();
    shortcut_ = s;
}

void ShortcutEdit::startListening()
{
    if (listening_ || !isEnabledInTree()) return;
    WidgetApp::instance().setFocused(this);
    listening_ = true;
    markDirty();
}

void ShortcutEdit::stopListening()
{
    if (!listening_) return;
    listening_ = false;
    markDirty();
}

void ShortcutEdit::choose(const String& s)
{
    listening_ = false;
    markDirty();
    if (shortcut_ == s) return;
    shortcut_ = s;
    const String told = s;
    shortcutChanged.emit(told); // (last: a handler may delete the field)
}

void ShortcutEdit::onMousePress(MouseEvent& e)
{
    Widget::onMousePress(e);
    if (e.button != 0 || !isEnabledInTree()) return;
    e.consumed = true;
    if (listening_) stopListening();
    else
        startListening();
}

void ShortcutEdit::onKeyPress(KeyEvent& e)
{
    const bool alone = !e.ctrl && !e.shift && !e.alt && !e.super;
    if (!listening_)
    {
        if (alone && (e.key == Key::Return || e.key == Key::KPEnter || e.key == Key::Space))
        {
            startListening();
            e.consumed = true;
        }
        else
            Widget::onKeyPress(e);
        return;
    }
    e.consumed = true;
    if (alone && e.key == Key::Escape) stopListening();
    else if (alone && (e.key == Key::Backspace || e.key == Key::Delete))
        choose(String());
    else
    {
        const String s = textOf(e);
        if (!s.empty()) choose(s);
    }
}

void ShortcutEdit::onFocusLost()
{
    stopListening();
    Widget::onFocusLost();
}

Widget::Vec2f ShortcutEdit::sizeHint() const
{
    return { 140.0f, 28.0f };
}

void ShortcutEdit::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;
    const Theme& t = Theme::instance();
    const bool on = isEnabledInTree();
    const char* text = listening_ ? kListening : shortcut_.empty() ? kNothing : shortcut_.c_str();
    FitClip fit(ctx, abs, ctx.font.GetTextWidth(text) + 16.0f, ctx.font.GetFontSize());

    const Color back = on && hovered_ ? t.buttonHover : t.buttonNormal;
    ctx.fill.SetColor(back.r, back.g, back.b, back.a);
    ctx.fill.RoundedRectangle(abs.x, abs.y, abs.w, abs.h, t.borderRadius, 6, true);
    const Color edge = listening_ || focused_ ? t.focusColor : t.borderColor;
    ctx.line.SetColor(edge.r, edge.g, edge.b, edge.a);
    ctx.line.RoundedRectangle(abs.x, abs.y, abs.w, abs.h, t.borderRadius, 6, false);
    ctx.font.SetColor(!on || (!listening_ && shortcut_.empty()) ? t.textDisabled : listening_ ? t.focusColor : t.textColor);
    ctx.font.Print(text, abs.x + 8.0f, abs.y + floorf((abs.h - ctx.font.GetFontSize()) * 0.5f) + ctx.font.GetAscender());
    clearDirty();
}

} // namespace retained
} // namespace ig
