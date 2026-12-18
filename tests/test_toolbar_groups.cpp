// The ToolBar's exclusive toggle groups and dropdown buttons, and the ConsoleWidget with its filter
// bar and command line hidden, driven through clicks and keys in the real frame loop.

#include "RetainedHarness.hpp"

#include <igui/widgets/ConsoleWidget.hpp>
#include <igui/widgets/MenuWidgets.hpp>
#include <igui/widgets/ToolBar.hpp>

using namespace rh;

namespace
{

void clickItem(Harness& h, ToolBar* bar, int id)
{
    Rect r;
    if (!bar->itemRect(id, r)) return;
    const Rect abs = bar->absoluteRect();
    h.click(abs.x + r.x + r.w * 0.5f, abs.y + r.y + r.h * 0.5f);
}

void testGroups()
{
    Harness h(800.0f, 400.0f);
    check(h.ok(), "the font atlas builds");
    ToolBar* bar = h.root()->createChild<ToolBar>();
    bar->setRect({ 20.0f, 20.0f, 400.0f, 36.0f });
    const int a = bar->addToggle(IconId::Folder, "a", true);
    const int b = bar->addToggle(IconId::File, "b", false);
    const int c = bar->addToggle(IconId::Search, "c", false);
    const int free = bar->addToggle(IconId::Gear, "free", true);
    bar->setItemGroup(a, 1);
    bar->setItemGroup(b, 1);
    bar->setItemGroup(c, 1);
    check(bar->itemGroup(b) == 1 && bar->itemGroup(free) == 0, "itemGroup reads the group set");
    int changes = 0;
    int lastId = -1;
    bool lastChecked = false;
    bar->toggleChanged.connect(
            [&](int id, bool checked)
            {
                ++changes;
                lastId = id;
                lastChecked = checked;
            });
    h.relayout();
    h.frames(2);

    clickItem(h, bar, b);
    check(bar->isItemChecked(b), "a click checks the toggle of the group");
    check(!bar->isItemChecked(a) && !bar->isItemChecked(c),
            "the other toggles of the group are unchecked");
    check(bar->isItemChecked(free), "a toggle out of the group is left alone");
    check(changes == 1 && lastId == b && lastChecked, "toggleChanged once, for the toggle clicked");

    clickItem(h, bar, b);
    check(bar->isItemChecked(b), "a click on the checked toggle of a group leaves it checked");
    check(changes == 1, "and emits nothing");

    clickItem(h, bar, free);
    check(!bar->isItemChecked(free) && bar->isItemChecked(b),
            "a toggle out of a group still flips alone");

    bar->setItemGroup(b, 0);
    clickItem(h, bar, b);
    check(!bar->isItemChecked(b), "group 0 takes the toggle out of the group");
}

void testDropdown()
{
    Harness h(800.0f, 400.0f);
    ToolBar* bar = h.root()->createChild<ToolBar>();
    bar->setRect({ 20.0f, 20.0f, 400.0f, 36.0f });
    Menu* menu = new Menu();
    bool picked = false;
    menu->addAction("Default", [&]() { picked = true; });
    const int plain = bar->addButton(IconId::Folder, "plain");
    const int drop = bar->addDropdown(IconId::Gear, "layout", menu);
    check(bar->itemMenu(drop) == menu && bar->itemMenu(plain) == nullptr,
            "itemMenu gives the dropdown's menu only");
    int shown = 0;
    menu->aboutToShow.connect([&]() { ++shown; });
    int clicked = -1;
    bar->buttonClicked.connect([&](int id) { clicked = id; });
    h.relayout();
    h.frames(2);

    clickItem(h, bar, drop);
    h.frames(12);
    check(clicked == drop, "buttonClicked is emitted for a dropdown");
    check(shown == 1, "a click on a dropdown opens its menu");

    const Rect ar = menu->actionRect(0);
    h.click(ar.x + ar.w * 0.5f, ar.y + ar.h * 0.5f);
    h.frames(2);
    check(picked, "an action of the opened menu can be picked");

    bar->removeItem(drop);
    check(bar->itemMenu(drop) == nullptr, "removing the item deletes its menu");
}

void testConsoleParts()
{
    Harness h(800.0f, 400.0f);
    ConsoleWidget* con = h.root()->createChild<ConsoleWidget>();
    con->setRect({ 0.0f, 0.0f, 600.0f, 300.0f });
    int commands = 0;
    con->onCommand.connect([&](const String&) { ++commands; });
    h.relayout();
    h.frames(2);
    const Rect cr = con->absoluteRect();
    const float inputX = cr.x + cr.w * 0.5f;
    const float inputY = cr.y + cr.h - 6.0f;

    h.click(inputX, inputY);
    h.type("help");
    h.key(Key::Return);
    check(commands == 1, "with the command line shown, Enter runs a command");

    con->setShowInput(false);
    con->setShowToolbar(false);
    check(!con->showInput() && !con->showToolbar(), "both parts read as hidden");
    h.frames(2);
    h.click(inputX, inputY);
    h.type("help");
    h.key(Key::Return);
    check(commands == 1, "with the command line hidden, no command runs");
    h.key(Key::F, false, true);
    h.type("x");
    check(con->searchText().empty(), "with the bar hidden, Ctrl+F opens no search");
}

} // namespace

int main()
{
    testGroups();
    testDropdown();
    testConsoleParts();
    shutdown();
    if (failures()) printf("%d failure(s)\n", failures());
    else
        printf("toolbar groups: all checks passed\n");
    return failures() == 0 ? 0 : 1;
}
