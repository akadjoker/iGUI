#pragma once

#include "Signal.hpp"
#include "Widget.hpp"

// ═════════════════════════════════════════════════════════════════════════════
//  ShortcutEdit — a field that takes the next key combination as its value, for
//  the page of the settings where the shortcuts are chosen
//
//      auto* edit = form->createChild<ShortcutEdit>(save->shortcut());
//      edit->shortcutChanged.connect([save](const String& s) { save->setShortcut(s); });
//
//  A click, Return or Space starts to listen: the next combination is the value,
//  Escape leaves it as it was, Backspace or Delete alone clear it. While it
//  listens no shortcut of the application runs. The text is the one
//  Action::setShortcut() reads.
// ═════════════════════════════════════════════════════════════════════════════

namespace ig
{
namespace retained
{

class ShortcutEdit : public Widget
{
public:
    IG_WIDGET_CLASS(ShortcutEdit, Widget);

    explicit ShortcutEdit(const String& shortcut = "");

    /// @brief Set the value; no signal.
    void setShortcut(const String& s);
    const String& shortcut() const
    {
        return shortcut_;
    }

    bool isListening() const
    {
        return listening_;
    }
    void startListening();
    void stopListening();

    /// @brief The text of a key and its modifiers ("Ctrl+Shift+S"); empty for a key that has no name (a modifier alone).
    static String textOf(const KeyEvent& e);

    /// @brief The person chose another combination, or cleared it (empty).
    Signal<const String&> shortcutChanged;

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onKeyPress(KeyEvent& e) override;
    void onFocusLost() override;

private:
    void choose(const String& s); // (emits)

    String shortcut_;
    bool listening_ = false;
};

} // namespace retained
} // namespace ig
