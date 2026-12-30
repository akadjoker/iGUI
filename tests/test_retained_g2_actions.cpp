#include "RetainedHarness.hpp"
#include <igui/widgets/BasicWidgets.hpp>
#include <igui/widgets/MenuWidgets.hpp>
#include <igui/widgets/ToolBar.hpp>

using namespace rh;

static void menuShortcut()
{
    Harness h(320, 220);
    auto* bar = h.root()->addChild(new MenuBar);
    bar->setRect({0, 0, 320, 24});
    auto* file = bar->addMenu("File");
    auto* recent = file->addSubmenu("Recent");
    auto* save = recent->addAction("Save");
    save->setShortcut("Ctrl+S");
    int calls = 0;
    save->triggered.connect([&] { ++calls; });
    h.relayout();
    h.key(Key::S, false, true);
    check(calls == 1, "Ctrl+S invokes the action in a closed submenu");
    h.key(Key::S, true, true);
    check(calls == 1, "the shortcut matches its exact modifiers");
    save->setEnabled(false);
    h.key(Key::S, false, true);
    check(calls == 1, "a disabled action does not run");
}

static void sharedAction()
{
    Harness h(320, 220);
    auto* bar = h.root()->addChild(new MenuBar);
    auto* menu = bar->addMenu("File");
    auto* tools = h.root()->addChild(new ToolBar);
    tools->setRect({0, 40, 320, 36});
    auto* button = h.root()->addChild(new Button);
    button->setRect({0, 100, 110, 32});
    auto* action = new Action("Save");
    action->setShortcut("Ctrl+S");
    action->setCheckable(true);
    int calls = 0;
    action->triggered.connect([&] { ++calls; });

    menu->addAction(action);
    const int id = tools->addAction(action);
    button->setAction(action);
    h.relayout();
    h.key(Key::S, false, true);
    check(calls == 1, "an action presented three times runs once");
    check(menu->action(0)->isChecked() && tools->isItemChecked(id) && button->isChecked(),
            "a shortcut updates the check state of all presenters");

    action->setText("Save as");
    action->setIcon(IconId::Folder);
    action->setEnabled(false);
    check(button->text() == "Save as" && tools->itemTooltip(id) == "Save as", "text stays in sync");
    check(button->iconId() == IconId::Folder && tools->itemIcon(id) == IconId::Folder,
            "icons stay in sync");
    check(!button->isEnabled() && !tools->isItemEnabled(id) && !menu->action(0)->isEnabled(),
            "enabled state stays in sync");
    h.clickWidget(button);
    check(calls == 1, "the disabled action ignores a button click");

    action->setEnabled(true);
    Rect item;
    check(tools->itemRect(id, item), "toolbar item is laid out");
    h.click(item.x + item.w * 0.5f, item.y + item.h * 0.5f);
    check(calls == 2 && !action->isChecked(), "toolbar clicks trigger the same action");
    h.clickWidget(button);
    check(calls == 3 && action->isChecked(), "button clicks trigger the same action");
    menu->exec(0, 0);
    h.frames(20);
    const auto row = menu->actionRect(0);
    h.click(row.x + 10, row.y + row.h * 0.5f);
    check(calls == 4 && !action->isChecked(), "menu clicks trigger the same action");

    delete action;
    check(!button->action() && tools->itemCount() == 0 && menu->actionCount() == 0,
            "destroying an action detaches its presenters");
}

static void shortcutContextsAndConflicts()
{
    Harness h(320, 220);
    auto* bar = h.root()->addChild(new MenuBar);
    auto* menu = bar->addMenu("File");
    auto* field = h.root()->addChild(new Button("Target"));
    field->setRect({0, 65, 110, 32});
    auto* window = menu->addAction("Window");
    auto* local = menu->addAction("Focus");
    int windowCalls = 0, localCalls = 0, conflicts = 0;
    window->setShortcut("Ctrl+Shift+S");
    local->setShortcut("shift+CTRL+s");
    local->setShortcutContext(Action::ShortcutContext::WidgetFocus, field);
    window->triggered.connect([&] { ++windowCalls; });
    local->triggered.connect([&] { ++localCalls; });
    const auto slot = h.app.shortcutConflict.connect([&](const String&) { ++conflicts; });

    h.relayout();
    h.key(Key::S, true, true);
    check(windowCalls == 1 && localCalls == 0, "window shortcut works outside the focus context");
    h.clickWidget(field);
    h.key(Key::S, true, true);
    check(windowCalls == 1 && localCalls == 1 && conflicts == 0,
            "the exact focus context takes precedence over a window shortcut");

    auto* duplicate = menu->addAction("Duplicate");
    duplicate->setShortcut("ctrl+shift+s");
    h.app.setFocused(nullptr);
    h.key(Key::S, true, true);
    h.key(Key::S, true, true);
    check(windowCalls == 1 && localCalls == 1 && conflicts == 1,
            "a duplicate in the same context fires neither action and reports once");
    duplicate->setShortcut("Alt+S");
    h.key(Key::S, true, true);
    check(windowCalls == 2, "changing a conflicting shortcut restores dispatch");
    h.app.shortcutConflict.disconnect(slot);
}

static void contextMenuShortcuts()
{
    Harness h(320, 220);
    auto* bar = h.root()->addChild(new MenuBar);
    bar->setRect({ 0, 0, 320, 24 });
    auto* edit = bar->addMenu("Edit");
    auto* panel = h.root()->addChild(new Widget);
    panel->setRect({ 0, 40, 320, 80 });
    auto* inner = panel->addChild(new Button("Inner"));
    inner->setRect({ 0, 0, 100, 30 });
    auto* other = h.root()->addChild(new Button("Other"));
    other->setRect({ 0, 130, 100, 30 });
    auto* outside = h.root()->addChild(new Button("Outside"));
    outside->setRect({ 0, 170, 100, 30 });
    auto* panelMenu = new Menu;
    auto* otherMenu = new Menu;
    panel->setContextMenu(panelMenu);
    other->setContextMenu(otherMenu);

    int menuCalls = 0, panelCalls = 0, otherCalls = 0, innerCalls = 0, conflicts = 0;
    const auto add = [](Menu* menu, const char* keys, int& calls)
    {
        auto* action = menu->addAction(keys);
        action->setShortcut(keys);
        action->triggered.connect([&calls] { ++calls; });
        return action;
    };
    add(edit, "Ctrl+D", menuCalls);
    auto* panelCopy = add(panelMenu, "Ctrl+D", panelCalls);
    add(otherMenu, "Ctrl+D", otherCalls);
    add(otherMenu, "Ctrl+R", otherCalls);
    const auto slot = h.app.shortcutConflict.connect([&](const String&) { ++conflicts; });
    h.relayout();

    h.app.setFocused(outside);
    h.key(Key::D, false, true);
    check(menuCalls == 1 && panelCalls == 0 && otherCalls == 0 && conflicts == 0,
            "a window action wins over context menus elsewhere");
    h.key(Key::R, false, true);
    check(otherCalls == 1, "a key only a context menu has works without its focus");

    h.app.setFocused(inner);
    h.key(Key::D, false, true);
    check(menuCalls == 1 && panelCalls == 1, "the context menu of an ancestor of the focus wins");

    auto* innerMenu = new Menu;
    inner->setContextMenu(innerMenu);
    auto* innerAction = add(innerMenu, "Ctrl+D", innerCalls);
    h.key(Key::D, false, true);
    check(innerCalls == 1 && panelCalls == 1, "the nearest context menu wins");

    innerAction->setEnabled(false);
    h.key(Key::D, false, true);
    check(innerCalls == 1 && panelCalls == 2, "a disabled candidate falls to the next ancestor");
    panelCopy->setEnabled(false);
    h.key(Key::D, false, true);
    check(menuCalls == 2 && panelCalls == 2 && conflicts == 0,
            "disabled context actions fall to the window action");

    panelMenu->exec(200, 100, panel);
    h.frames(20);
    h.app.setFocused(inner);
    innerAction->setEnabled(true);
    panelCopy->setEnabled(true);
    h.key(Key::D, false, true);
    h.frames(20);
    check(menuCalls == 2 && panelCalls == 3 && innerCalls == 1 && conflicts == 0,
            "the open context menu wins over the one of the focus and the window action");
    check(h.app.popup() != panelMenu, "the key closes the menu");
    h.app.setFocused(outside);
    h.key(Key::D, false, true);
    check(menuCalls == 3 && panelCalls == 3, "a closed context menu is elsewhere again");

    edit->exec(0, 24, bar);
    h.frames(20);
    h.app.setFocused(inner);
    h.key(Key::D, false, true);
    check(innerCalls == 2 && menuCalls == 3, "a menu of the menu bar keeps its rank");
    h.app.closePopup();
    h.frames(20);

    h.app.setFocused(outside);
    add(edit, "Ctrl+D", menuCalls);
    h.key(Key::D, false, true);
    check(menuCalls == 3 && conflicts == 1, "two window actions are a conflict");
    h.app.shortcutConflict.disconnect(slot);
}

int main()
{
    menuShortcut();
    sharedAction();
    shortcutContextsAndConflicts();
    contextMenuShortcuts();
    shutdown();
    return failures() != 0;
}
