// Submenus several levels deep, with the pointer and with the arrow keys.

#include "InteractionHarness.hpp"

#include <stdio.h>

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

using ig::KeyCode;

enum Item
{
    New,
    Recent,
    First,
    More,
    Deep,
    Deeper,
    Bottom,
    Quit,
    Undo,
    Redo,
    Count
};

struct Scene
{
    ig::TestBackend backend;
    ig::Context context;
    ig::Harness harness;
    ig::Rect rects[Count];
    bool shown[Count];
    int clicked = -1;
    bool contextMenu = false;

    Scene()
            : backend(),
              context(backend),
              harness(context),
              rects(),
              shown()
    {
    }

    void item(Item which, const char* label, bool enabled = true)
    {
        if (context.menuItem(label, enabled)) clicked = which;
        rects[which] = context.itemRect();
        shown[which] = true;
    }

    bool sub(Item which, const char* label)
    {
        // The rect is the entry's while it is closed; opening it moves on to its content.
        const bool open = context.beginSubMenu(label);
        if (!open) rects[which] = context.itemRect();
        shown[which] = true;
        return open;
    }

    void fileItems()
    {
        item(New, "New");
        context.menuItem("Disabled", false);
        if (sub(Recent, "Recent"))
        {
            item(First, "First");
            if (sub(More, "More"))
            {
                item(Deep, "Deep");
                if (sub(Deeper, "Deeper"))
                {
                    item(Bottom, "Bottom");
                    context.endSubMenu();
                }
                context.endSubMenu();
            }
            context.endSubMenu();
        }
        item(Quit, "Quit");
    }

    void frame()
    {
        clicked = -1;
        for (bool& s: shown) s = false;
        harness.frame(
                [this](ig::Context& c)
                {
                    c.beginMainWindow("main");
                    if (contextMenu)
                    {
                        if (c.beginContextMenu("ctx", ig::Rect(0.0f, 0.0f, 600.0f, 600.0f)))
                        {
                            fileItems();
                            c.endContextMenu();
                        }
                    }
                    else if (c.beginMenuBar(ig::Rect(0.0f, 0.0f, 600.0f, 24.0f)))
                    {
                        if (c.beginMenu("File"))
                        {
                            fileItems();
                            c.endMenu();
                        }
                        if (c.beginMenu("Edit"))
                        {
                            item(Undo, "Undo");
                            item(Redo, "Redo");
                            c.endMenu();
                        }
                        c.endMenuBar();
                    }
                    c.endWindow();
                });
    }

    void key(KeyCode code)
    {
        context.pushEvent(ig::Event::keyDown(code));
        frame();
    }

    void point(float x, float y)
    {
        context.pushEvent(ig::Event::pointerMove(x, y));
        frame();
        frame();
    }

    void over(Item which)
    {
        point(rects[which].x + 10.0f, rects[which].y + rects[which].height * 0.5f);
    }

    int click(float x, float y, ig::PointerButton button = ig::PointerButton::Left)
    {
        context.pushEvent(ig::Event::pointerDown(button, x, y));
        frame();
        context.pushEvent(ig::Event::pointerUp(button, x, y));
        frame();
        const int result = clicked;
        frame();
        return result;
    }
};

void test_pointer_reaches_every_level(bool contextMenu)
{
    Scene s;
    s.contextMenu = contextMenu;
    s.frame();
    if (contextMenu) s.click(50.0f, 50.0f, ig::PointerButton::Right);
    else
        s.click(10.0f, 10.0f);
    check(s.shown[New], "the menu opens");
    s.over(Recent);
    check(s.shown[First], "the first level opens under the pointer");
    s.over(First);
    s.over(More);
    check(s.shown[Deep], "the second level opens");
    s.over(Deep);
    s.over(Deeper);
    check(s.shown[Bottom], "the third level opens");
    s.over(Bottom);
    check(s.shown[Bottom] && s.shown[Quit], "every level stays open below the pointer");
    const ig::Rect r = s.rects[Bottom];
    check(s.click(r.x + 10.0f, r.y + 5.0f) == Bottom, "a click at the bottom is that item's");
    check(!s.shown[New], "and closes the whole menu");
}

void test_leaving_closes_the_deeper_levels()
{
    Scene s;
    s.frame();
    s.click(10.0f, 10.0f);
    s.over(Recent);
    s.over(More);
    s.over(Deep);
    s.over(First);
    check(s.shown[First] && !s.shown[Deep], "another item closes the levels below it");
    s.over(New);
    check(!s.shown[First] && s.shown[New], "and so on to the top");
    s.click(500.0f, 500.0f);
    check(!s.shown[New], "a click outside closes the menu");
}

void test_keys()
{
    Scene s;
    s.frame();
    s.click(10.0f, 10.0f);
    s.key(KeyCode::Down);
    s.key(KeyCode::Down); // past the disabled one, on Recent
    s.key(KeyCode::Right);
    s.frame();
    check(s.shown[First], "Right opens a submenu");
    s.key(KeyCode::Down);
    s.key(KeyCode::Enter); // Enter opens it too
    s.frame();
    check(s.shown[Deep], "Enter opens a submenu");
    s.key(KeyCode::Left);
    s.frame();
    check(!s.shown[Deep] && s.shown[First], "Left goes back one level");
    s.key(KeyCode::Up);
    s.key(KeyCode::Enter);
    check(s.clicked == First, "Enter takes the lit item");
    s.frame();
    check(!s.shown[New], "and closes the menu");
}

void test_keys_wrap_and_change_menu()
{
    Scene s;
    s.frame();
    s.click(10.0f, 10.0f);
    s.key(KeyCode::Up);
    s.key(KeyCode::Enter);
    check(s.clicked == Quit, "Up from nothing starts at the last item");

    Scene t;
    t.frame();
    t.click(10.0f, 10.0f);
    t.key(KeyCode::Down);
    t.key(KeyCode::Right);
    t.frame();
    t.frame();
    check(t.shown[Undo] && !t.shown[New], "Right goes to the next menu of the bar");
    t.key(KeyCode::Enter);
    check(t.clicked == Undo, "with its first item lit");
    t.frame();

    t.click(10.0f, 10.0f);
    t.key(KeyCode::Left);
    t.frame();
    check(t.shown[Undo], "Left goes round to the last menu");
    t.point(12.0f, 10.0f);
    check(t.shown[New] && !t.shown[Undo], "the pointer takes over when it moves");
}

} // namespace

int main()
{
    test_pointer_reaches_every_level(false);
    test_pointer_reaches_every_level(true);
    test_leaving_closes_the_deeper_levels();
    test_keys();
    test_keys_wrap_and_change_menu();
    if (gFailures != 0)
    {
        printf("test_menu_levels: %d failure(s)\n", gFailures);
        return 1;
    }
    printf("test_menu_levels: all tests passed\n");
    return 0;
}
