// Context menus of the last item and of the window, the cursor a widget of the application asks
// for, and a window whose visible title changes over one "###id".

#include "InteractionHarness.hpp"

#include <stdio.h>
#include <string.h>

namespace
{

int gFailures = 0;

void check(bool condition, const char* what)
{
    if (!condition)
    {
        ++gFailures;
        printf("FAIL %s\n", what);
    }
}

struct Backend : ig::TestBackend
{
    ig::PointerCursor cursor = ig::PointerCursor::Arrow;
    const char* wanted = "";
    bool seen = false;

    void setPointerCursor(ig::PointerCursor value) override { cursor = value; }
    ig::TextMetrics measureText(ig::FontId font, ig::StringView text, float size, float scale) override
    {
        if (text.size() == strlen(wanted) && memcmp(text.data(), wanted, text.size()) == 0) seen = true;
        return ig::TestBackend::measureText(font, text, size, scale);
    }
};

void testMenus()
{
    Backend backend;
    ig::Context context(backend);
    ig::Harness harness(context);
    bool overItems = true;
    ig::Rect withMenu, without, label, pick;
    int itemMenu = 0, labelMenu = 0, windowMenu = 0, picked = 0;
    const auto build = [&](ig::Context& c)
    {
        itemMenu = labelMenu = windowMenu = 0;
        if (c.beginWindow("main", ig::Rect(0.0f, 0.0f, 600.0f, 600.0f)))
        {
            c.button("with");
            withMenu = c.itemRect();
            if (c.beginItemContextMenu())
            {
                ++itemMenu;
                if (c.menuItem("pick")) ++picked;
                c.endContextMenu();
            }
            c.button("without");
            without = c.itemRect();
            c.label("text");
            label = c.itemRect();
            if (c.beginItemContextMenu("text menu"))
            {
                ++labelMenu;
                c.menuItem("of the text");
                c.endContextMenu();
            }
            if (c.beginWindowContextMenu("window", overItems))
            {
                ++windowMenu;
                c.menuItem("of the window");
                c.endContextMenu();
            }
        }
        c.endWindow();
    };
    const auto right = [&](float x, float y)
    {
        context.pushEvent(ig::Event::pointerMove(x, y));
        harness.frame(build);
        harness.click(x, y, build, ig::PointerButton::Right);
        harness.frame(build);
    };
    const auto middle = [](const ig::Rect& r) { return ig::Vec2(r.x + r.width * 0.5f, r.y + r.height * 0.5f); };
    harness.frame(build);
    check(itemMenu + labelMenu + windowMenu == 0, "closed at first");

    ig::Vec2 at = middle(withMenu);
    right(at.x, at.y);
    check(itemMenu == 1 && windowMenu == 0 && labelMenu == 0, "the item's menu wins over the window's");
    harness.click(at.x + 12.0f, at.y + 14.0f, build);
    harness.frame(build);
    check(picked == 1 && itemMenu == 0, "its entry is picked and it closes");

    right(400.0f, 400.0f);
    check(windowMenu == 1 && itemMenu == 0, "the window's menu on the empty space");
    right(at.x, at.y);
    check(itemMenu == 1 && windowMenu == 0, "a press on the item changes to its menu");
    right(400.0f, 400.0f);
    check(windowMenu == 1 && itemMenu == 0, "and back");
    right(300.0f, 500.0f);
    check(windowMenu == 1, "the same menu moves to the new place");
    context.pushEvent(ig::Event::pointerMove(at.x, at.y));
    overItems = false;
    harness.frame(build);
    check(windowMenu == 1, "an open menu stays when the pointer goes over an item");
    harness.click(500.0f, 500.0f, build);
    harness.frame(build);
    check(windowMenu == 0, "a press outside closes it");

    at = middle(without);
    right(at.x, at.y);
    check(windowMenu == 0, "overItems false leaves the widgets out");
    overItems = true;
    right(at.x, at.y);
    check(windowMenu == 1, "overItems true takes them");
    harness.click(500.0f, 500.0f, build);

    at = middle(label);
    right(at.x, at.y);
    check(labelMenu == 1 && windowMenu == 0, "a label with an id of its own");
    check(!context.beginItemContextMenu() && !context.beginWindowContextMenu(), "outside a window: nothing");
}

void testCursor()
{
    Backend backend;
    ig::Context context(backend);
    ig::Harness harness(context);
    bool ask = true;
    const auto build = [&](ig::Context& c)
    {
        if (ask) c.setPointerCursor(ig::PointerCursor::Crosshair);
    };
    harness.frame(build);
    check(backend.cursor == ig::PointerCursor::Crosshair, "the cursor asked for");
    ask = false;
    harness.frame(build);
    check(backend.cursor == ig::PointerCursor::Arrow, "back to the arrow when nobody asks");
}

void testTitle()
{
    const char* path = "igui_title_state_test.ini";
    remove(path);
    const char* title = "File: a###doc";
    const auto build = [&](ig::Context& c)
    {
        if (c.beginWindow(title, ig::Rect(100.0f, 100.0f, 300.0f, 200.0f))) c.label("x");
        c.endWindow();
    };
    {
        Backend backend;
        ig::Context context(backend);
        ig::Harness harness(context);
        context.setWindowStatePath(path);
        harness.frame(build);
        title = "File: b###doc";
        backend.wanted = "File: b";
        harness.frame(build);
        check(backend.seen, "the new title is drawn");
        check(context.setWindowPosition(title, ig::Vec2(222.0f, 133.0f)), "the window is found by its new title");
        harness.frame(build);
        check(context.frameStats().windows == 1u, "still one window");
        check(context.saveWindowState(), "saved");
    }
    {
        title = "File: c###doc";
        Backend backend;
        ig::Context context(backend);
        ig::Harness harness(context);
        context.setWindowStatePath(path);
        harness.frame(build);
        check(context.windowBounds(title).x == 222.0f, "another run finds its place under another title");
    }
    // A file of before, kept under the whole title.
    ct::Ini old;
    old.set("File: c###doc", "pos_x", 311.0);
    check(old.save(path), "old file written");
    {
        Backend backend;
        ig::Context context(backend);
        ig::Harness harness(context);
        context.setWindowStatePath(path);
        harness.frame(build);
        check(context.windowBounds(title).x == 311.0f, "an older file is still read");
        context.setWindowStatePath("");
    }
    remove(path);
}

} // namespace

int main()
{
    testMenus();
    testCursor();
    testTitle();
    if (gFailures == 0) printf("context menu tests passed\n");
    return gFailures == 0 ? 0 : 1;
}
