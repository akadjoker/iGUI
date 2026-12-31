#include "MenuWidgets.hpp"
#include "WidgetApp.hpp"
#include "pch.hpp"
#include <algorithm>
#include <cmath>

// ═════════════════════════════════════════════════════════════════════════════
//  Menu
// ═════════════════════════════════════════════════════════════════════════════

Menu::Menu()
{
    acceptsFocus_ = true;
    scrollable_ = false;
}

int Action::shortcutCount_ = 0;

Action::Action(const String& text) : text_(text)
{
    static uint64_t nextId = 0;
    id_ = ++nextId;
}

Action::~Action()
{
    for (auto* frame = triggering_; frame; frame = frame->outer) frame->gone = true;
    if (shortcutKey_) --shortcutCount_;
    if (shortcutWidget_) shortcutWidget_->destroyed.disconnect(shortcutWidgetSlot_);
    destroyed.emit();
    if (submenuOwned_) delete submenu_;
}

void Action::setShortcutContext(ShortcutContext context, Widget* widget)
{
    if (context == ShortcutContext::Window) widget = nullptr;
    if (shortcutContext_ == context && shortcutWidget_ == widget) return;
    if (shortcutWidget_) shortcutWidget_->destroyed.disconnect(shortcutWidgetSlot_);
    shortcutContext_ = context;
    shortcutWidget_ = widget;
    if (widget)
        shortcutWidgetSlot_ = widget->destroyed.connect([this] { shortcutWidget_ = nullptr; });
    changed.emit();
}

static int shortcutKey(const String& name)
{
    if (name.empty()) return 0;
    if (name.size() == 1) return static_cast<unsigned char>(name[0]);
    if (name[0] == 'f' && (name.size() == 2 || name.size() == 3))
    {
        const int number = name.size() == 2 ? name[1] - '0' : 10 + name[2] - '0';
        if (number >= 1 && number <= 12 && (name.size() == 2 || name[1] == '1'))
            return Key::F1 + number - 1;
    }

    struct NamedKey { const char* name; int key; };
    static const NamedKey keys[] = {
        {"enter", Key::Return}, {"return", Key::Return}, {"escape", Key::Escape},
        {"esc", Key::Escape}, {"space", Key::Space}, {"tab", Key::Tab}, {"backspace", Key::Backspace},
        {"delete", Key::Delete}, {"insert", Key::Insert}, {"home", Key::Home}, {"end", Key::End},
        {"pageup", Key::PageUp}, {"pagedown", Key::PageDown}, {"left", Key::Left}, {"right", Key::Right},
        {"up", Key::Up}, {"down", Key::Down}, {"plus", '+'}, {"minus", '-'},
    };
    for (const auto& entry : keys)
        if (name == entry.name) return entry.key;
    return 0;
}

void Action::setShortcut(const String& text)
{
    if (shortcut_ == text) return;
    if (shortcutKey_) --shortcutCount_;
    shortcut_ = text;
    shortcutKey_ = 0;
    shortcutModifiers_ = 0;
    size_t start = 0;
    for (size_t end = 0; end <= text.size(); ++end)
    {
        if (end < text.size() && text[end] != '+') continue;
        String token;
        for (size_t i = start; i < end; ++i)
        {
            const char ch = text[i];
            if (ch == ' ' || ch == '	') continue;
            token += static_cast<char>(ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch);
        }
        if (end == text.size())
        {
            shortcutKey_ = shortcutKey(token);
            break;
        }
        const unsigned modifier = token == "ctrl" || token == "control" ? 1 :
                token == "shift" ? 2 : token == "alt" ? 4 :
                token == "super" || token == "meta" || token == "cmd" ? 8 : 0;
        if (!modifier || (shortcutModifiers_ & modifier)) break;
        shortcutModifiers_ |= modifier;
        start = end + 1;
        if (start + 1 == text.size() && text[start] == '+')
        {
            shortcutKey_ = '+';
            break;
        }
    }
    if (shortcutKey_) ++shortcutCount_;
    changed.emit();
}

void Action::trigger()
{
    if (!enabled_ || separator_ || submenu_) return;
    if (checkable_ && autoToggle_)
    {
        TriggerFrame frame{triggering_};
        triggering_ = &frame;
        checked_ = !checked_;
        changed.emit();
        if (frame.gone) return;
        toggled.emit(checked_);
        if (frame.gone) return;
        triggering_ = frame.outer;
    }
    triggered.emit();
}

void Action::setSubmenu(Menu* m, bool owned)
{
    if (m == submenu_)
    {
        submenuOwned_ = owned && m;
        return;
    }
    if (submenuOwned_) delete submenu_;
    submenu_ = m;
    submenuOwned_ = owned && m;
    changed.emit();
}

Menu::~Menu()
{
    if (deletedFlag_) *deletedFlag_ = true;
    releaseActions();
}

Action* Menu::insertAction(Action* action, bool owned)
{
    if (!action) return nullptr;
    for (const auto& entry : actions_)
        if (entry.action == action) return action;
    Entry entry{action, owned, 0, 0};
    entry.changed = action->changed.connect([this] { refreshActions(); });
    entry.destroyed = action->destroyed.connect([this, action]
    {
        hideSubmenu_();
        for (auto it = actions_.begin(); it != actions_.end(); ++it)
        {
            if (it->action != action) continue;
            actions_.erase(it);
            break;
        }
        hoveredIdx_ = -1;
        refreshActions();
    });
    actions_.push_back(entry);
    refreshActions();
    return action;
}

void Menu::releaseActions()
{
    ct::Vector<Entry> old;
    old.swap(actions_);
    for (const auto& entry : old)
    {
        entry.action->changed.disconnect(entry.changed);
        entry.action->destroyed.disconnect(entry.destroyed);
    }
    for (const auto& entry : old)
        if (entry.owned) delete entry.action;
}

void Menu::refreshActions()
{
    if (auto* app = WidgetApp::existing())
    {
        if (app->popup() == this)
        {
            const Vec2f size = sizeHint();
            rect_.w = size.x;
            rect_.h = std::min(size.y, static_cast<float>(app->height()));
            scrollTo_(scroll_);
        }
    }
    markDirty();
}

MenuAction* Menu::addAction(const String& text)
{
    return insertAction(new Action(text), true);
}

Action* Menu::addAction(Action* action)
{
    return insertAction(action, false);
}

MenuAction* Menu::addAction(const String& text, ct::Function<void()> cb)
{
    auto* a = addAction(text);
    a->triggered.connect(std::move(cb));
    return a;
}

MenuAction* Menu::addCheckable(const String& text, bool checked)
{
    auto* a = addAction(text);
    a->setCheckable(true);
    a->setChecked(checked);
    return a;
}

Menu* Menu::addSubmenu(const String& text)
{
    MenuAction* a = addAction(text);
    Menu* sub = new Menu();
    a->setSubmenu(sub, true);
    return sub;
}

MenuAction* Menu::addSeparator()
{
    auto* action = new Action();
    action->separator_ = true;
    return insertAction(action, true);
}

void Menu::clearActions()
{
    // an open submenu is about to go (or to lose its action): close it first, and forget the highlight
    hideSubmenu_();
    hoveredIdx_ = -1;
    releaseActions();
    refreshActions();
}

MenuAction* Menu::action(int idx) const
{
    if (idx < 0 || idx >= static_cast<int>(actions_.size())) return nullptr;
    return actions_[idx].action;
}

// ── Internal helpers ──────────────────────────────────────────────────────────

float Menu::rowY_(int idx) const
{
    const auto& t = Theme::instance();
    float y = rect_.y + 4.0f - scroll_;
    for (int i = 0; i < idx; ++i) y += actions_[i].action->isSeparator() ? kSepH : t.menuItemHeight;
    return y;
}

Rect Menu::actionRect(int idx) const
{
    if (idx < 0 || idx >= static_cast<int>(actions_.size())) return Rect();
    const auto& t = Theme::instance();
    const float h = actions_[idx].action->isSeparator() ? kSepH : t.menuItemHeight;
    return Rect(rect_.x, rowY_(idx), rect_.w, h);
}

int Menu::hitItem_(float screenY) const
{
    const auto& t = Theme::instance();
    float y = rect_.y + 4.0f - scroll_;
    for (int i = 0; i < static_cast<int>(actions_.size()); ++i)
    {
        float h = actions_[i].action->isSeparator() ? kSepH : t.menuItemHeight;
        if (screenY >= y && screenY < y + h) return i;
        y += h;
    }
    return -1;
}

float Menu::computeWidth_() const
{
    const auto& t = Theme::instance();
    float maxW = t.menuMinWidth;
    for (const auto& entry : actions_)
    {
        auto* a = entry.action;
        if (a->isSeparator()) continue;
        float tw = WidgetApp::instance().textWidth(a->text().c_str());
        float sw = a->shortcut().empty()
                           ? 0.0f
                           : WidgetApp::instance().textWidth(a->shortcut().c_str()) + kPadX * 2;
        float w = kIconW + kPadX + tw + sw + kPadX;
        if (a->submenu()) w += kArrowW;
        maxW = std::max(maxW, w);
    }
    return maxW;
}

// ── Public API ────────────────────────────────────────────────────────────────

Widget::Vec2f Menu::sizeHint() const
{
    return { computeWidth_(), fullHeight_() };
}

float Menu::fullHeight_() const
{
    const auto& t = Theme::instance();
    float h = 8.0f;
    for (const auto& entry : actions_) h += entry.action->isSeparator() ? kSepH : t.menuItemHeight;
    return h;
}

void Menu::scrollTo_(float to)
{
    const float most = std::max(0.0f, fullHeight_() - rect_.h);
    to = std::max(0.0f, std::min(to, most));
    if (to == scroll_) return;
    scroll_ = to;
    markDirty();
}

void Menu::showItem_(int idx)
{
    const Rect r = actionRect(idx);
    if (r.y < rect_.y + 4.0f) scrollTo_(scroll_ - (rect_.y + 4.0f - r.y));
    else if (r.y + r.h > rect_.y + rect_.h - 4.0f) scrollTo_(scroll_ + r.y + r.h - (rect_.y + rect_.h - 4.0f));
}

void Menu::exec(float x, float y, Widget* owner)
{
    place_(x, y, owner, false);
}

void Menu::execOwned(float x, float y, Widget* owner)
{
    place_(x, y, owner, true);
}

void Menu::place_(float x, float y, Widget* owner, bool owned)
{
    // The items are up to date before the size is worked out. A menu is no widget in a parent: its owner deletes it, from a
    // handler of this signal too (a menu rebuilt, or dropped, when it is about to show): then nothing of it is touched.
    bool deleted = false;
    deletedFlag_ = &deleted;
    aboutToShow.emit();
    if (deleted) return;
    deletedFlag_ = nullptr;
    Vec2f sz = sizeHint();
    float sw = static_cast<float>(WidgetApp::instance().width());
    float sh = static_cast<float>(WidgetApp::instance().height());
    sz.y = std::min(sz.y, sh); // (what does not fit is scrolled to)
    scroll_ = 0.0f;
    if (x + sz.x > sw) x = sw - sz.x;
    if (y + sz.y > sh) y = sh - sz.y;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    setPosition(x, y);
    setSize(sz.x, sz.y);
    hoveredIdx_ = -1;
    WidgetApp::instance().showPopup(this, owner, owned);
}

void Menu::resetPopupState()
{
    hideSubmenu_();
    hoveredIdx_ = -1;
    markDirty();
}

bool Menu::popupContains(float x, float y) const
{
    if (absoluteRect().contains(x, y)) return true;
    if (activeSubmenu_ && activeSubmenu_->popupContains(x, y)) return true;
    return false;
}

void Menu::showSubmenu_(int idx)
{
    if (activeSubmenuIdx_ == idx) return;
    hideSubmenu_();
    MenuAction* a = actions_[idx].action;
    Menu* sub = a->submenu();
    if (!sub) return;
    sub->aboutToShow.emit();
    // (a handler that rebuilt this menu took the action away: nothing to open)
    if (idx >= static_cast<int>(actions_.size()) || actions_[idx].action->submenu() != sub) return;

    Widget::Vec2f sz = sub->sizeHint();
    Rect abs = absoluteRect();
    float sw = static_cast<float>(WidgetApp::instance().width());
    float sh = static_cast<float>(WidgetApp::instance().height());

    sz.y = std::min(sz.y, sh);
    sub->scroll_ = 0.0f;
    float sx = abs.x + abs.w;
    float sy = rowY_(idx);
    if (sx + sz.x > sw) sx = abs.x - sz.x; // flip left
    if (sy + sz.y > sh) sy = sh - sz.y;    // flip up
    if (sx < 0) sx = 0;
    if (sy < 0) sy = 0;

    sub->setPosition(sx, sy);
    sub->setSize(sz.x, sz.y);
    sub->resetPopupState();
    activeSubmenu_ = sub;
    activeSubmenuIdx_ = idx;
    markDirty();
}

void Menu::hideSubmenu_()
{
    if (!activeSubmenu_) return;
    activeSubmenu_->hideSubmenu_();
    activeSubmenu_->resetPopupState();
    activeSubmenu_ = nullptr;
    activeSubmenuIdx_ = -1;
    markDirty();
}

// ── Paint ─────────────────────────────────────────────────────────────────────

void Menu::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const auto& t = Theme::instance();
    Rect abs = absoluteRect();

    // Background
    ctx.fill.SetColor(t.menuBg.r, t.menuBg.g, t.menuBg.b, 255);
    ctx.fill.RoundedRectangle(abs.x, abs.y, abs.w, abs.h, t.borderRadius, 6, true);

    ctx.pushClip(abs);

    ctx.font.SetFontSize(t.fontSize);
    ctx.font.SetBatch(&ctx.text);
    float asc = ctx.font.GetAscender();

    float y = abs.y + 4.0f - scroll_;
    for (int i = 0; i < static_cast<int>(actions_.size()); ++i)
    {
        MenuAction* a = actions_[i].action;
        float itemH = a->isSeparator() ? kSepH : t.menuItemHeight;

        if (a->isSeparator())
        {
            float sy = y + kSepH * 0.5f;
            ctx.line.SetColor(t.menuSeparator.r, t.menuSeparator.g, t.menuSeparator.b,
                    t.menuSeparator.a);
            ctx.line.Line2D(abs.x + 4, sy, abs.x + abs.w - 4, sy);
        }
        else
        {
            bool hov = (i == hoveredIdx_) && a->isEnabled();

            // Hover highlight
            if (hov)
            {
                ctx.fill.SetColor(t.menuItemHover.r, t.menuItemHover.g, t.menuItemHover.b, 255);
                ctx.fill.RoundedRectangle(abs.x + 2, y, abs.w - 4, itemH, t.borderRadius, 6, true);
            }

            Color tc = !a->isEnabled() ? t.menuItemDisabled
                       : hov           ? t.menuItemTextHover
                                       : t.menuItemText;

            // Icon, or checkmark, in the left column
            if (a->icon() != IconId::None)
            {
                const float cx = abs.x + kIconW * 0.5f;
                const float cy = y + itemH * 0.5f;
                Color tint = tc;
                if (!a->isEnabled() && ig::retained::imageIconColored(a->icon()))
                    tint.a = static_cast<unsigned char>(255 * ig::retained::kDisabledIconAlpha);
                ctx.drawIcon(a->icon(), cx - kIconSize * 0.5f, cy - kIconSize * 0.5f, kIconSize, tint);
                // checked: a frame around the icon, where an item with no icon has the tick
                if (a->isCheckable() && a->isChecked())
                {
                    ctx.line.SetColor(t.menuCheckMark.r, t.menuCheckMark.g, t.menuCheckMark.b, 255);
                    ctx.line.RoundedRectangle(cx - kIconSize * 0.5f - 2.0f, cy - kIconSize * 0.5f - 2.0f,
                            kIconSize + 4.0f, kIconSize + 4.0f, t.borderRadius, 6, false);
                }
            }
            else if (a->isCheckable() && a->isChecked())
            {
                float cx = abs.x + kIconW * 0.5f;
                float cy = y + itemH * 0.5f;
                ctx.line.SetColor(t.menuCheckMark.r, t.menuCheckMark.g, t.menuCheckMark.b, 255);
                ctx.line.Line2D(cx - 5, cy, cx - 1, cy + 4);
                ctx.line.Line2D(cx - 1, cy + 4, cx + 5, cy - 4);
            }

            // Item text
            ctx.font.SetColor(tc);
            float ty = y + (itemH + asc) * 0.5f;
            ctx.font.Print(a->text().c_str(), abs.x + kIconW + kPadX, ty);

            // Shortcut (right-aligned)
            if (!a->shortcut().empty())
            {
                Color sc = hov ? t.menuShortcutHover : t.menuShortcutText;
                ctx.font.SetColor(sc);
                float shw = ctx.font.GetTextWidth(a->shortcut().c_str());
                // an item with a submenu has its arrow in the last 16 pixels (computeWidth_ made the room): the
                // shortcut ends before it
                const float right = abs.x + abs.w - kPadX - (a->submenu() ? kArrowW : 0.0f);
                ctx.font.Print(a->shortcut().c_str(), right - shw, ty);
            }

            // Submenu arrow
            if (a->submenu())
            {
                float ax = abs.x + abs.w - 10;
                float ay = y + itemH * 0.5f;
                ctx.line.SetColor(t.menuSubmenuArrow.r, t.menuSubmenuArrow.g, t.menuSubmenuArrow.b,
                        255);
                ctx.line.Line2D(ax - 4, ay - 4, ax, ay);
                ctx.line.Line2D(ax, ay, ax - 4, ay + 4);
            }
        }

        y += itemH;
    }

    // An arrow at the end where there is more.
    const float rest = fullHeight_() - rect_.h - scroll_;
    for (int end = 0; end < 2; ++end)
    {
        if (end ? rest < 0.5f : scroll_ < 0.5f) continue;
        const float h = 14.0f, top = end ? abs.y + abs.h - h : abs.y, cx = abs.x + abs.w * 0.5f, cy = top + h * 0.5f, d = end ? 3.0f : -3.0f;
        ctx.fill.SetColor(t.menuBg.r, t.menuBg.g, t.menuBg.b, 255);
        ctx.fill.Rectangle(abs.x, top, abs.w, h, true);
        ctx.line.SetColor(t.menuSubmenuArrow.r, t.menuSubmenuArrow.g, t.menuSubmenuArrow.b, 255);
        ctx.line.Line2D(cx - 5.0f, cy - d, cx, cy + d);
        ctx.line.Line2D(cx, cy + d, cx + 5.0f, cy - d);
    }

    ctx.popClip();

    // Border — outside clip so it draws cleanly over the content
    ctx.line.SetColor(t.menuBorder.r, t.menuBorder.g, t.menuBorder.b, t.menuBorder.a);
    ctx.line.RoundedRectangle(abs.x, abs.y, abs.w, abs.h, t.borderRadius, 6, false);

    // Recursively paint any open submenu on top
    if (activeSubmenu_) activeSubmenu_->paint(ctx);
}

// ── Events ────────────────────────────────────────────────────────────────────

void Menu::onMousePress(MouseEvent& e)
{
    // Delegate to open submenu first
    if (activeSubmenu_ && activeSubmenu_->popupContains(e.x, e.y))
    {
        activeSubmenu_->onMousePress(e);
        return;
    }

    int idx = hitItem_(e.y);
    if (idx < 0 || idx >= static_cast<int>(actions_.size()))
    {
        e.consumed = true;
        return;
    }
    MenuAction* a = actions_[idx].action;
    if (a->isSeparator() || !a->isEnabled())
    {
        e.consumed = true;
        return;
    }

    // Submenu item: open on click (don't trigger or close)
    if (a->submenu())
    {
        showSubmenu_(idx);
        e.consumed = true;
        return;
    }

    e.consumed = true;
    WidgetApp::instance().closePopup();
    a->trigger();
}

void Menu::onMouseMove(MouseEvent& e)
{
    // Delegate move to submenu if cursor is over it
    if (activeSubmenu_ && activeSubmenu_->popupContains(e.x, e.y))
    {
        activeSubmenu_->onMouseMove(e);
        return;
    }

    int idx = hitItem_(e.y);
    if (idx != hoveredIdx_)
    {
        hoveredIdx_ = idx;
        markDirty();
    }

    if (idx >= 0 && idx < static_cast<int>(actions_.size()))
    {
        MenuAction* a = actions_[idx].action;
        if (a->submenu() && a->isEnabled()) showSubmenu_(idx); // open/switch submenu on hover
        else if (idx != activeSubmenuIdx_)
            hideSubmenu_(); // close submenu when on a non-submenu item
    }
}

void Menu::onMouseLeave()
{
    hoveredIdx_ = -1;
    markDirty();
}

void Menu::onMouseScroll(MouseEvent& e)
{
    if (activeSubmenu_ && activeSubmenu_->popupContains(e.x, e.y))
    {
        activeSubmenu_->onMouseScroll(e);
        return;
    }
    e.consumed = true;
    const float was = scroll_;
    scrollTo_(scroll_ - e.scrollY * Theme::instance().menuItemHeight * 2.0f);
    if (scroll_ == was) return;
    hideSubmenu_();
    hoveredIdx_ = hitItem_(e.y);
}

void Menu::choose_(int from, int way)
{
    const int n = static_cast<int>(actions_.size());
    for (int step = 0, i = from; step < n; ++step, i += way)
    {
        i = (i + n) % n;
        if (actions_[i].action->isSeparator() || !actions_[i].action->isEnabled()) continue;
        hideSubmenu_();
        hoveredIdx_ = i;
        showItem_(i);
        markDirty();
        return;
    }
}

void Menu::onKeyPress(KeyEvent& e)
{
    namespace Key = ig::retained::Key;
    if (e.ctrl || e.alt || e.super || actions_.empty()) return;
    // The deepest one that is open and has something chosen; Escape and Left close it.
    if (activeSubmenu_ && activeSubmenu_->hoveredIdx_ >= 0)
    {
        activeSubmenu_->onKeyPress(e);
        if (e.consumed) return;
        if (e.key == Key::Left || e.key == Key::Escape)
        {
            const int at = activeSubmenuIdx_;
            hideSubmenu_();
            hoveredIdx_ = at;
            markDirty();
            e.consumed = true;
            return;
        }
    }
    const int n = static_cast<int>(actions_.size());
    const auto top = [this] { return WidgetApp::instance().popup() == this; };
    const auto beside = [&](int way)
    {
        auto* bar = widget_cast<MenuBar>(WidgetApp::instance().popupOwner());
        if (bar) bar->openBeside(way);
    };
    switch (e.key)
    {
    case Key::Down: choose_(hoveredIdx_ < 0 ? 0 : hoveredIdx_ + 1, 1); break;
    case Key::Up: choose_(hoveredIdx_ < 0 ? n - 1 : hoveredIdx_ - 1, -1); break;
    case Key::Home: choose_(0, 1); break;
    case Key::End: choose_(n - 1, -1); break;
    case Key::Left:
        if (!top()) return; // (the menu that holds this one closes it)
        beside(-1);
        break;
    case Key::Right:
    case Key::Return:
    case Key::KPEnter:
    case Key::Space:
    {
        MenuAction* a = hoveredIdx_ >= 0 && hoveredIdx_ < n ? actions_[hoveredIdx_].action : nullptr;
        const bool usable = a && a->isEnabled() && !a->isSeparator();
        if (usable && a->submenu())
        {
            showSubmenu_(hoveredIdx_);
            if (activeSubmenu_) activeSubmenu_->choose_(0, 1);
            break;
        }
        if (e.key == Key::Right)
        {
            beside(1);
            break;
        }
        if (!usable) break;
        e.consumed = true;
        WidgetApp::instance().closePopup();
        a->trigger(); // (last: what it does may delete the menu)
        return;
    }
    default: return;
    }
    e.consumed = true;
}

// ═════════════════════════════════════════════════════════════════════════════
//  MenuBar
// ═════════════════════════════════════════════════════════════════════════════

MenuBar::MenuBar()
{
    acceptsFocus_ = false;
}

MenuBar::~MenuBar()
{
    for (auto& e: entries_) delete e.menu;
}

Menu* MenuBar::addMenu(const String& title)
{
    Entry e;
    e.title = title;
    e.menu = new Menu();
    entries_.push_back(std::move(e));
    return entries_.back().menu;
}

Menu* MenuBar::menu(int i) const
{
    if (i < 0 || i >= static_cast<int>(entries_.size())) return nullptr;
    return entries_[i].menu;
}

const String& MenuBar::menuTitle(int i) const
{
    static const String empty;
    if (i < 0 || i >= static_cast<int>(entries_.size())) return empty;
    return entries_[i].title;
}

// ── Internal helpers ──────────────────────────────────────────────────────────

void MenuBar::computeEntryWidths_()
{
    float x = 0;
    for (auto& e: entries_)
    {
        float tw = WidgetApp::instance().textWidth(e.title.c_str());
        e.w = tw + kPadX * 2;
        e.x = x;
        x += e.w;
    }
}

int MenuBar::hitEntry_(float localX) const
{
    for (int i = 0; i < static_cast<int>(entries_.size()); ++i)
        if (localX >= entries_[i].x && localX < entries_[i].x + entries_[i].w) return i;
    return -1;
}

int MenuBar::openMenuIdx_() const
{
    Widget* p = WidgetApp::instance().popup();
    if (!p) return -1;
    for (int i = 0; i < static_cast<int>(entries_.size()); ++i)
        if (entries_[i].menu == p) return i;
    return -1;
}

Rect MenuBar::titleRect(int i) const
{
    if (i < 0 || i >= static_cast<int>(entries_.size())) return Rect();
    const Rect abs = absoluteRect();
    return Rect(abs.x + entries_[i].x, abs.y, entries_[i].w, abs.h);
}

void MenuBar::openMenu_(int idx)
{
    if (idx < 0 || idx >= static_cast<int>(entries_.size())) return;
    closeMenu_();
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    app.takeTyped();
    if (app.hasGone(this, seen) || idx >= static_cast<int>(entries_.size())) return;
    auto& e = entries_[idx];
    Rect abs = absoluteRect();
    e.menu->exec(abs.x + e.x, abs.y + abs.h, this);
}

void MenuBar::openBeside(int way)
{
    const int n = static_cast<int>(entries_.size()), open = openMenuIdx_();
    if (n < 2 || open < 0) return;
    openMenu_((open + way + n) % n);
}

void MenuBar::closeMenu_()
{
    WidgetApp::instance().closePopup();
}

// ── Widget overrides ──────────────────────────────────────────────────────────

Widget::Vec2f MenuBar::sizeHint() const
{
    return { rect_.w, Theme::instance().menuBarHeight };
}

void MenuBar::layout()
{
    computeEntryWidths_();
}

void MenuBar::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const auto& t = Theme::instance();
    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    // Recompute widths each frame so font changes are reflected
    computeEntryWidths_();

    // Background
    ctx.fill.SetColor(t.menuBarBg.r, t.menuBarBg.g, t.menuBarBg.b, 255);
    ctx.fill.Rectangle(abs.x, abs.y, abs.w, abs.h, true);

    ctx.pushClip(abs);

    ctx.font.SetFontSize(t.fontSize);
    ctx.font.SetBatch(&ctx.text);
    float asc = ctx.font.GetAscender();
    int open = openMenuIdx_();

    for (int i = 0; i < static_cast<int>(entries_.size()); ++i)
    {
        auto& e = entries_[i];
        float ix = abs.x + e.x;
        bool hov = (i == hoveredIdx_) || (i == open);

        if (hov)
        {
            ctx.fill.SetColor(t.menuBarItemHover.r, t.menuBarItemHover.g, t.menuBarItemHover.b,
                    255);
            ctx.fill.RoundedRectangle(ix + 2, abs.y + 2, e.w - 4, abs.h - 4, t.borderRadius, 6,
                    true);
        }

        Color tc = hov ? t.menuItemTextHover : t.menuItemText;
        ctx.font.SetColor(tc);
        float tw = ctx.font.GetTextWidth(e.title.c_str());
        float tx = ix + (e.w - tw) * 0.5f;
        float ty = abs.y + (abs.h + asc) * 0.5f;
        ctx.font.Print(e.title.c_str(), tx, ty);
    }

    ctx.popClip();

    // Bottom border line
    ctx.line.SetColor(t.menuBorder.r, t.menuBorder.g, t.menuBorder.b, t.menuBorder.a);
    ctx.line.Line2D(abs.x, abs.y + abs.h - 1, abs.x + abs.w, abs.y + abs.h - 1);
}

void MenuBar::onMousePress(MouseEvent& e)
{
    Rect abs = absoluteRect();
    int idx = hitEntry_(e.x - abs.x);
    int open = openMenuIdx_();
    if (idx < 0)
    {
        if (open >= 0) closeMenu_();
        return;
    }
    if (open == idx) closeMenu_();
    else
        openMenu_(idx);
    e.consumed = true;
}

void MenuBar::onMouseMove(MouseEvent& e)
{
    Rect abs = absoluteRect();
    int idx = hitEntry_(e.x - abs.x);

    if (idx != hoveredIdx_)
    {
        hoveredIdx_ = idx;
        markDirty();
    }

    // If a menu is already open, hover to switch
    int open = openMenuIdx_();
    if (open >= 0 && idx >= 0 && idx != open) openMenu_(idx);
}

void MenuBar::onMouseLeave()
{
    hoveredIdx_ = -1;
    markDirty();
}

// ═════════════════════════════════════════════════════════════════════════════
//  PopupPanel
// ═════════════════════════════════════════════════════════════════════════════

PopupPanel::PopupPanel(LayoutDir dir)
        : BoxLayout(dir)
{
    acceptsFocus_ = true; // the focus lives here when no child has it: Escape reaches the panel
    setTabStop(false);    // but Tab goes between the children, not through the panel itself
    scrollable_ = false;
}

void PopupPanel::open(float x, float y, Widget* owner)
{
    WidgetApp& app = WidgetApp::instance();
    const Vec2f sz = sizeHint();
    const float sw = static_cast<float>(app.width());
    const float sh = static_cast<float>(app.height());
    if (x + sz.x > sw) x = sw - sz.x;
    if (y + sz.y > sh) y = sh - sz.y;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    setRect(Rect(x, y, sz.x, sz.y));
    layout();
    if (isOpen()) return; // moved: it is shown, with the focus where it was put
    app.showPopup(this, owner, false); // (this lets go of the panel if it was fading out: closed goes out for that opening)
    shown_ = true;
    app.lendFocus(this, focusTarget_ ? focusTarget_ : this);
}

void PopupPanel::openBelow(Widget* anchor)
{
    if (!anchor) return;
    const Rect a = anchor->absoluteRect();
    const Vec2f sz = sizeHint();
    float y = a.y + a.h + 2.0f;
    // no room below and room above: above
    if (y + sz.y > static_cast<float>(WidgetApp::instance().height()) && a.y - 2.0f - sz.y >= 0.0f) y = a.y - 2.0f - sz.y;
    open(a.x, y, anchor);
}

void PopupPanel::close()
{
    if (isOpen()) WidgetApp::instance().closePopup();
}

bool PopupPanel::isOpen() const
{
    return WidgetApp::instance().popup() == this;
}

void PopupPanel::resetPopupState()
{
    // Called when the popup system is done with the panel, in the middle of retiring it (and perhaps of showing another
    // popup): the signal does not go out from in here, where a handler that opens a popup, or the panel itself, would be
    // undone by the rest of the retirement. It goes out in the next update(), as a call the application makes after its
    // events (deferred calls are dropped if the panel is deleted before then).
    if (!shown_) return;
    shown_ = false;
    WidgetApp::instance().callDeferred(this, [this]() { closed.emit(); });
}

void PopupPanel::onKeyPress(KeyEvent& e)
{
    if (e.key == ig::retained::Key::Escape)
    {
        close();
        e.consumed = true;
        return;
    }
    BoxLayout::onKeyPress(e);
}

void PopupPanel::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const auto& t = Theme::instance();
    const Rect abs = absoluteRect();
    ctx.fill.SetColor(t.panelColor.r, t.panelColor.g, t.panelColor.b, 255);
    ctx.fill.RoundedRectangle(abs.x, abs.y, abs.w, abs.h, t.borderRadius, 6, true);
    BoxLayout::paint(ctx);
    ctx.line.SetColor(t.borderColor.r, t.borderColor.g, t.borderColor.b, t.borderColor.a);
    ctx.line.RoundedRectangle(abs.x, abs.y, abs.w, abs.h, t.borderRadius, 6, false);
}
