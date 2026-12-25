// beginChild() with ChildOptions (sideways scroll, dragged edges, height of the content) and the
// sideways scroll of a window.

#include "InteractionHarness.hpp"

#include <math.h>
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

bool near(float a, float b)
{
    return fabsf(a - b) < 0.75f;
}

using Child = ig::Context::ChildOptions;
const ig::Rect kWindow(0.0f, 0.0f, 500.0f, 500.0f);

struct Backend : ig::TestBackend
{
    ig::PointerCursor cursor = ig::PointerCursor::Arrow;
    void setPointerCursor(ig::PointerCursor value) override { cursor = value; }
};

struct Scene
{
    Backend backend;
    ig::Context context;
    ig::Harness harness;

    Scene()
            : context(backend),
              harness(context)
    {
    }

    template<typename Build>
    void wheel(float x, float y, const Build& build)
    {
        ig::Event event;
        event.type = ig::EventType::PointerWheel;
        event.wheelX = x;
        event.wheelY = y;
        context.pushEvent(event);
        harness.frame(build);
        harness.frame(build);
    }
    template<typename Build>
    void point(float x, float y, const Build& build)
    {
        context.pushEvent(ig::Event::pointerMove(x, y));
        harness.frame(build);
        harness.frame(build);
    }
};

void testSideways(bool ofWindow)
{
    Scene s;
    float wide = 900.0f, x = 0.0f, most = 0.0f, y = 0.0f, fill = 0.0f, ask = -1.0f;
    int rows = 2;
    ig::Rect item, area;
    const auto content = [&](ig::Context& c)
    {
        fill = c.availableWidth();
        c.button("fills");
        if (wide > 0.0f) c.dummy(wide, 20.0f);
        item = c.itemRect();
        for (int i = 0; i < rows; ++i) c.label("row");
        if (ask >= 0.0f) c.setScrollX(ask);
        x = c.scrollX();
        y = c.scrollY();
        most = c.maximumScrollX();
    };
    const auto build = [&](ig::Context& c)
    {
        ig::Context::WindowOptions options;
        options.scroll = options.scrollX = ofWindow;
        if (c.beginWindow("w", ig::Rect(0.0f, 0.0f, 300.0f, 200.0f), options))
        {
            if (ofWindow) content(c);
            else
            {
                Child child;
                child.height = 150.0f;
                child.scrollX = true;
                if (c.beginChild("child", child))
                {
                    content(c);
                    c.endChild();
                }
                area = c.itemRect();
            }
        }
        c.endWindow();
    };
    for (int i = 0; i < 3; ++i) s.harness.frame(build);
    check(x == 0.0f && most > 600.0f && most < 660.0f, "how far it goes");
    const float firstFill = fill, firstX = item.x;

    s.point(100.0f, 90.0f, build);
    s.wheel(-2.0f, 0.0f, build);
    check(x > 0.0f && near(item.x, firstX - x), "wheelX moves the content");
    check(near(fill, firstFill), "what fills the width keeps the visible one");
    const float before = x;
    s.context.pushEvent(ig::Event::keyDown(ig::KeyCode::Shift));
    s.wheel(0.0f, -1.0f, build);
    s.context.pushEvent(ig::Event::keyUp(ig::KeyCode::Shift));
    check(x > before && y == 0.0f, "Shift and the wheel too");
    s.wheel(-1000.0f, 0.0f, build);
    check(near(x, most), "it stops at the end");

    ask = 40.0f;
    s.harness.frame(build);
    ask = -1.0f;
    s.harness.frame(build);
    check(near(x, 40.0f), "setScrollX");

    // The bar is at the bottom: a press at its right end goes to the end.
    const float barY = ofWindow ? 200.0f - s.context.theme().windowPadding - 3.0f
                                : area.y + area.height - s.context.theme().padding - 3.0f;
    s.harness.click(280.0f - s.context.theme().windowPadding, barY, build);
    s.harness.frame(build);
    check(x > most * 0.9f, "the bar is dragged");

    rows = 40;
    for (int i = 0; i < 3; ++i) s.harness.frame(build);
    s.point(100.0f, 90.0f, build);
    const float side = x;
    s.wheel(0.0f, -2.0f, build);
    check(y > 0.0f && near(x, side), "the plain wheel goes down");

    wide = 0.0f;
    for (int i = 0; i < 3; ++i) s.harness.frame(build);
    check(x == 0.0f && most == 0.0f, "content that fits goes back to the start");
}

void testWheelGoesToTheOneAround()
{
    Scene s;
    float outer = 0.0f;
    const auto build = [&](ig::Context& c)
    {
        ig::Context::WindowOptions options;
        options.scroll = true;
        if (c.beginWindow("w", ig::Rect(0.0f, 0.0f, 300.0f, 200.0f), options))
        {
            Child child;
            child.height = 100.0f;
            child.scrollX = true;
            if (c.beginChild("child", child))
            {
                c.dummy(900.0f, 20.0f);
                c.endChild();
            }
            for (int i = 0; i < 40; ++i) c.label("row");
            outer = c.scrollY();
        }
        c.endWindow();
    };
    for (int i = 0; i < 3; ++i) s.harness.frame(build);
    s.point(100.0f, 70.0f, build);
    s.wheel(0.0f, -1.0f, build);
    check(outer > 0.0f, "a child that only goes sideways leaves the plain wheel alone");
}

void testEdges()
{
    Scene s;
    Child child;
    child.width = 200.0f;
    child.height = 100.0f;
    child.resizeX = child.resizeY = true;
    child.maximumSize = ig::Vec2(300.0f, 0.0f);
    ig::Rect area;
    int clicks = 0;
    const auto build = [&](ig::Context& c)
    {
        if (c.beginWindow("w", kWindow))
        {
            if (c.beginChild("child", child))
            {
                if (c.button("inside")) ++clicks;
                c.endChild();
            }
            area = c.itemRect();
        }
        c.endWindow();
    };
    for (int i = 0; i < 2; ++i) s.harness.frame(build);
    check(near(area.width, 200.0f) && near(area.height, 100.0f), "the size asked for");
    s.point(area.right() - 2.0f, area.y + 60.0f, build);
    check(s.backend.cursor == ig::PointerCursor::ResizeHorizontal, "the cursor on the right edge");
    s.harness.drag(area.right() - 2.0f, area.y + 60.0f, area.right() + 48.0f, area.y + 90.0f, build);
    s.harness.frame(build);
    check(near(area.width, 250.0f) && near(area.height, 100.0f), "the right edge changes the width alone");
    s.harness.drag(area.x + 80.0f, area.bottom() - 2.0f, area.x + 90.0f, area.bottom() + 28.0f, build);
    s.harness.frame(build);
    check(near(area.width, 250.0f) && near(area.height, 130.0f), "the bottom edge the height");
    s.harness.drag(area.right() - 2.0f, area.bottom() - 2.0f, area.right() + 198.0f,
            area.bottom() + 18.0f, build);
    s.harness.frame(build);
    check(near(area.width, 300.0f) && near(area.height, 150.0f), "the corner both, up to the limit");
    s.harness.drag(area.right() - 2.0f, area.bottom() - 2.0f, area.x - 100.0f, area.y - 100.0f, build);
    s.harness.frame(build);
    check(area.width > 10.0f && area.height > 10.0f, "it never closes");
    check(clicks == 0, "the button inside is not pressed");
    child.resizeX = child.resizeY = false;
    s.harness.frame(build);
    check(near(area.width, 200.0f) && near(area.height, 100.0f), "without the option, its own size");
}

void testHeights()
{
    Scene s;
    Child child;
    child.autoHeight = true;
    int rows = 3;
    float hidden = 0.0f;
    ig::Rect area, last;
    const auto build = [&](ig::Context& c)
    {
        if (c.beginWindow("w", kWindow))
        {
            if (c.beginChild("child", child))
            {
                for (int i = 0; i < rows; ++i) c.label("row");
                last = c.itemRect();
                hidden = c.maximumScrollY();
                c.endChild();
            }
            area = c.itemRect();
        }
        c.endWindow();
    };
    for (int i = 0; i < 3; ++i) s.harness.frame(build);
    const float three = area.height;
    check(fabsf(area.bottom() - s.context.theme().padding - last.bottom()) <= 1.0f, "it ends after the last row");
    check(hidden == 0.0f, "nothing to scroll");
    rows = 8;
    for (int i = 0; i < 2; ++i) s.harness.frame(build);
    check(area.height > three * 1.8f, "it grows");
    child.maximumSize.y = 90.0f;
    for (int i = 0; i < 2; ++i) s.harness.frame(build);
    check(near(area.height, 90.0f) && hidden > 0.0f, "up to the limit, and then it scrolls");
    child = Child();
    for (int i = 0; i < 2; ++i) s.harness.frame(build);
    check(near(area.bottom(), 500.0f - s.context.theme().windowPadding), "no height: down to the end of the window");
    check(near(area.right(), 500.0f - s.context.theme().windowPadding), "no width: across it");
}

} // namespace

int main()
{
    testSideways(false);
    testSideways(true);
    testWheelGoesToTheOneAround();
    testEdges();
    testHeights();
    if (gFailures == 0) printf("child options tests passed\n");
    return gFailures == 0 ? 0 : 1;
}
