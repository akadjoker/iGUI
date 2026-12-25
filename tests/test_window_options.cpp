// Window options (size from content, scrolling, overlays), scroll requests, focus
// by request, keyboard navigation and key state.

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

using Options = ig::Context::WindowOptions;

struct Scene
{
    ig::TestBackend backend;
    ig::Context context;
    ig::Harness harness;

    Scene()
            : backend(),
              context(backend),
              harness(context)
    {
    }

    void key(ig::KeyCode code)
    {
        context.pushEvent(ig::Event::keyDown(code));
    }
};

void test_auto_resize_follows_the_content()
{
    Scene scene;
    int rows = 2;
    ig::Rect last;
    const auto build = [&](ig::Context& c)
    {
        Options options;
        options.autoResize = true;
        if (c.beginWindow("Auto", ig::Rect(20.0f, 20.0f, 0.0f, 0.0f), options))
        {
            for (int i = 0; i < rows; ++i)
            {
                c.pushId(static_cast<uint64_t>(i));
                c.button("A button with text");
                c.popId();
            }
            last = c.itemRect();
        }
        c.endWindow();
    };
    for (int i = 0; i < 3; ++i) scene.harness.frame(build);
    const ig::Rect two = scene.context.windowBounds("Auto");
    const float padding = scene.context.theme().windowPadding;
    check(near(two.right(), ceilf(last.right() + padding)), "width is not the content's");
    check(near(two.bottom(), ceilf(last.bottom() + padding)), "height is not the content's");
    rows = 5;
    for (int i = 0; i < 3; ++i) scene.harness.frame(build);
    const ig::Rect five = scene.context.windowBounds("Auto");
    check(five.height > two.height && near(five.width, two.width), "did not grow with the rows");
    scene.harness.frame(build);
    check(near(scene.context.windowBounds("Auto").height, five.height), "the size does not settle");
    rows = 2;
    for (int i = 0; i < 3; ++i) scene.harness.frame(build);
    check(near(scene.context.windowBounds("Auto").height, two.height), "did not shrink back");
}

void test_auto_resize_settles_with_items_that_fill()
{
    Scene scene;
    float value = 0.5f;
    const auto build = [&](ig::Context& c)
    {
        Options options;
        options.autoResize = true;
        if (c.beginWindow("Fill", ig::Rect(20.0f, 20.0f, 0.0f, 0.0f), options))
        {
            c.sliderFloat("speed", value, 0.0f, 1.0f);
            c.separator();
            c.label("x");
        }
        c.endWindow();
    };
    for (int i = 0; i < 3; ++i) scene.harness.frame(build);
    const ig::Rect a = scene.context.windowBounds("Fill");
    check(a.width > 150.0f, "a slider has no room in a window that takes its size");
    for (int i = 0; i < 5; ++i)
    {
        scene.harness.frame(build);
        check(near(scene.context.windowBounds("Fill").width, a.width), "the width wobbles");
    }
}

void test_pivot_holds_a_corner()
{
    Scene scene;
    const char* text = "short";
    const auto build = [&](ig::Context& c)
    {
        Options options;
        options.titleBar = false;
        options.autoResize = true;
        options.fixedBounds = true;
        options.inputs = false;
        options.backgroundAlpha = 0.35f;
        options.pivot = ig::Vec2(1.0f, 0.0f);
        if (c.beginWindow("Overlay", ig::Rect(1270.0f, 10.0f, 0.0f, 0.0f), options)) c.label(text);
        c.endWindow();
    };
    for (int i = 0; i < 3; ++i) scene.harness.frame(build);
    const ig::Rect before = scene.context.windowBounds("Overlay");
    check(near(before.right(), 1270.0f) && before.width > 10.0f, "not at the right edge");
    text = "a much longer line of text";
    for (int i = 0; i < 3; ++i) scene.harness.frame(build);
    const ig::Rect after = scene.context.windowBounds("Overlay");
    check(after.width > before.width && near(after.right(), 1270.0f), "the corner moved");
}

void test_window_without_inputs_lets_the_pointer_through()
{
    Scene scene;
    int below = 0, above = 0;
    bool inputs = false;
    const auto build = [&](ig::Context& c)
    {
        if (c.beginWindow("Below", ig::Rect(100.0f, 100.0f, 300.0f, 200.0f)))
            if (c.button("press", ig::Rect(0.0f, 0.0f, 200.0f, 100.0f))) ++below;
        c.endWindow();
        Options options;
        options.titleBar = false;
        options.inputs = inputs;
        if (c.beginWindow("Above", ig::Rect(100.0f, 100.0f, 300.0f, 200.0f), options))
            if (c.button("press", ig::Rect(0.0f, 0.0f, 250.0f, 150.0f))) ++above;
        c.endWindow();
    };
    scene.harness.frame(build);
    scene.harness.frame(build);
    scene.harness.click(180.0f, 170.0f, build);
    check(below == 1 && above == 0, "the overlay took the click");
    inputs = true;
    scene.harness.frame(build);
    scene.context.raiseWindow("Above", true);
    scene.harness.frame(build);
    scene.harness.click(180.0f, 170.0f, build);
    check(below == 1 && above == 1, "with inputs the window on top takes the click");
}

void test_size_limits()
{
    Scene scene;
    const auto build = [&](ig::Context& c)
    {
        Options options;
        options.minimumSize = ig::Vec2(200.0f, 150.0f);
        options.maximumSize = ig::Vec2(400.0f, 300.0f);
        c.beginWindow("Limits", ig::Rect(100.0f, 100.0f, 300.0f, 200.0f), options);
        c.endWindow();
    };
    scene.harness.frame(build);
    scene.harness.frame(build);
    scene.harness.drag(396.0f, 296.0f, 900.0f, 700.0f, build);
    ig::Rect bounds = scene.context.windowBounds("Limits");
    check(near(bounds.width, 400.0f) && near(bounds.height, 300.0f), "grew past the maximum");
    scene.harness.drag(496.0f, 396.0f, 110.0f, 110.0f, build);
    bounds = scene.context.windowBounds("Limits");
    check(near(bounds.width, 200.0f) && near(bounds.height, 150.0f), "shrank past the minimum");
    check(scene.context.setWindowSize("Limits", ig::Vec2(1000.0f, 1000.0f)), "size refused");
    check(near(scene.context.windowBounds("Limits").width, 400.0f), "setWindowSize ignores limits");
    check(scene.context.setWindowPosition("Limits", ig::Vec2(30.0f, 40.0f)), "position refused");
    bounds = scene.context.windowBounds("Limits");
    check(near(bounds.x, 30.0f) && near(bounds.y, 40.0f), "the window did not move");
    check(!scene.context.setWindowPosition("Nobody", ig::Vec2()), "moved a window that is not there");
}

struct Rows
{
    ig::Rect rects[30];
    int clicked = -1;
    int target = -1;
    float ratio = 0.5f;
    float scroll = 0.0f, maximum = 0.0f, width = 0.0f;
    bool enabled = true;

    void operator()(ig::Context& c)
    {
        Options options;
        options.scroll = enabled;
        if (c.beginWindow("Rows", ig::Rect(100.0f, 100.0f, 300.0f, 200.0f), options))
        {
            width = c.availableWidth();
            for (int i = 0; i < 30; ++i)
            {
                c.pushId(static_cast<uint64_t>(i));
                if (c.button("row")) clicked = i;
                rects[i] = c.itemRect();
                if (i == target) c.scrollToItem(ratio);
                c.popId();
            }
            scroll = c.scrollY();
            maximum = c.maximumScrollY();
        }
        c.endWindow();
    }
};

void test_window_scrolls()
{
    Scene scene;
    Rows rows;
    const auto build = [&](ig::Context& c) { rows(c); };
    rows.enabled = false;
    scene.harness.frame(build);
    scene.harness.frame(build);
    const float plain = rows.width;
    check(rows.maximum == 0.0f, "a window scrolls without asking for it");
    rows.enabled = true;
    scene.harness.frame(build);
    scene.harness.frame(build);
    check(rows.maximum > 100.0f, "content taller than the window does not scroll");
    check(rows.width < plain, "the bar takes no room from the content");
    const float first = rows.rects[0].y;
    scene.context.pushEvent(ig::Event::pointerMove(150.0f, 200.0f));
    scene.harness.frame(build);
    ig::Event wheel;
    wheel.type = ig::EventType::PointerWheel;
    wheel.wheelY = -2.0f;
    scene.context.pushEvent(wheel);
    scene.harness.frame(build);
    check(rows.rects[0].y < first, "the wheel does not move the content");
    wheel.wheelY = -1000.0f;
    scene.context.pushEvent(wheel);
    scene.harness.frame(build);
    check(near(rows.scroll, rows.maximum), "the wheel does not stop at the end");
    const ig::Rect last = rows.rects[29];
    check(last.bottom() <= 300.0f, "the last row cannot be reached");
    scene.harness.click(last.x + 5.0f, last.y + 5.0f, build);
    check(rows.clicked == 29, "the last row does not take a click");

    rows.target = 10;
    rows.ratio = 0.0f;
    scene.harness.frame(build);
    rows.target = -1;
    scene.harness.frame(build);
    const float top = 100.0f + scene.context.theme().titleBarHeight +
                      scene.context.theme().windowPadding;
    check(near(rows.rects[10].y, top), "scrollToItem(0) is not at the top");

    // The bar: pressing near its end goes there.
    const float barX = 400.0f - scene.context.theme().windowPadding - 2.0f;
    scene.harness.drag(barX, 200.0f, barX, 295.0f, build);
    check(near(rows.scroll, rows.maximum), "dragging the bar does not reach the end");
}

void test_scroll_requests_of_a_child()
{
    Scene scene;
    int lines = 5;
    float scroll = 0.0f, maximum = 0.0f;
    float inWindow = -1.0f;
    const auto build = [&](ig::Context& c)
    {
        if (c.beginWindow("Log", ig::Rect(100.0f, 100.0f, 300.0f, 300.0f)))
        {
            if (c.beginChild("lines", 120.0f))
            {
                for (int i = 0; i < lines; ++i) c.label("a line");
                if (c.scrollY() >= c.maximumScrollY()) c.scrollToItem(1.0f);
                scroll = c.scrollY();
                maximum = c.maximumScrollY();
                c.endChild();
            }
            inWindow = c.scrollY();
        }
        c.endWindow();
    };
    for (int i = 0; i < 40; ++i)
    {
        ++lines;
        scene.harness.frame(build);
    }
    scene.harness.frame(build);
    check(maximum > 100.0f && near(scroll, maximum), "a log does not follow its end");
    check(inWindow == 0.0f, "a window without scroll reports one");
}

void test_inner_area_keeps_the_wheel()
{
    Scene scene;
    float outer = 0.0f, inner = 0.0f;
    const auto build = [&](ig::Context& c)
    {
        Options options;
        options.scroll = true;
        if (c.beginWindow("Outer", ig::Rect(100.0f, 100.0f, 300.0f, 200.0f), options))
        {
            if (c.beginChild("inner", 100.0f))
            {
                for (int i = 0; i < 30; ++i) c.label("inner");
                inner = c.scrollY();
                c.endChild();
            }
            for (int i = 0; i < 30; ++i) c.label("outer");
            outer = c.scrollY();
        }
        c.endWindow();
    };
    for (int i = 0; i < 3; ++i) scene.harness.frame(build);
    scene.context.pushEvent(ig::Event::pointerMove(150.0f, 180.0f));
    scene.harness.frame(build);
    ig::Event wheel;
    wheel.type = ig::EventType::PointerWheel;
    wheel.wheelY = -1.0f;
    scene.context.pushEvent(wheel);
    scene.harness.frame(build);
    scene.harness.frame(build);
    check(inner > 0.0f && outer == 0.0f, "the window took the wheel of the area inside it");
}

void test_captures_pointer()
{
    Scene scene;
    const auto build = [&](ig::Context& c)
    {
        c.beginWindow("Panel", ig::Rect(100.0f, 100.0f, 300.0f, 200.0f));
        c.endWindow();
    };
    scene.harness.frame(build);
    scene.context.pushEvent(ig::Event::pointerMove(250.0f, 250.0f));
    scene.harness.frame(build);
    check(scene.context.capturesPointer(), "over the empty part of a window");
    check(!scene.context.wantsPointer(), "wantsPointer() is about widgets");
    scene.context.pushEvent(ig::Event::pointerMove(800.0f, 600.0f));
    scene.harness.frame(build);
    check(!scene.context.capturesPointer(), "outside every window");
    scene.context.pushEvent(ig::Event::pointerDown(ig::PointerButton::Right, 800.0f, 600.0f));
    scene.harness.frame(build);
    scene.context.pushEvent(ig::Event::pointerMove(250.0f, 250.0f));
    scene.harness.frame(build);
    check(!scene.context.capturesPointer(), "a drag of the game was taken by the panel");
    scene.context.pushEvent(ig::Event::pointerUp(ig::PointerButton::Right, 250.0f, 250.0f));
    scene.harness.frame(build);
    check(scene.context.capturesPointer(), "after the drag the panel has the pointer again");
}

void test_focus_by_request()
{
    Scene scene;
    ig::String text;
    bool ask = false, focused = false;
    const auto build = [&](ig::Context& c)
    {
        if (c.beginWindow("Form", ig::Rect(100.0f, 100.0f, 300.0f, 200.0f)))
        {
            c.button("first");
            if (ask) c.setKeyboardFocusHere();
            ask = false;
            c.inputText("name", text);
            focused = c.isItemFocused();
        }
        c.endWindow();
    };
    scene.harness.frame(build);
    ask = true;
    scene.harness.frame(build);
    check(focused, "the field did not take the keyboard");
    scene.context.pushEvent(ig::Event::textInput("ola"));
    scene.harness.frame(build);
    check(text == ig::String("ola"), "typed text did not reach the field");
}

void test_navigation()
{
    Scene scene;
    float value = 0.5f;
    int count = 3;
    int pressed = 0, focus = 0;
    const auto build = [&](ig::Context& c)
    {
        focus = 0;
        if (c.beginWindow("Nav", ig::Rect(100.0f, 100.0f, 400.0f, 300.0f)))
        {
            if (c.button("one")) pressed = 1;
            if (c.isItemFocused()) focus = 1;
            c.sameLine();
            if (c.button("two")) pressed = 2;
            if (c.isItemFocused()) focus = 2;
            if (c.button("three")) pressed = 3;
            if (c.isItemFocused()) focus = 3;
            c.dragInt("count", count, 0, 10);
            if (c.isItemFocused()) focus = 4;
            c.sliderFloat("value", value, 0.0f, 1.0f, 0.0f, ig::Context::SliderFlags::NoInput);
            if (c.isItemFocused()) focus = 5;
        }
        c.endWindow();
    };
    const auto press = [&](ig::KeyCode code)
    {
        scene.key(code);
        scene.harness.frame(build);
        scene.harness.frame(build);
    };
    scene.harness.frame(build);
    press(ig::KeyCode::Down);
    check(focus == 0, "the arrows move the focus with navigation off");
    scene.context.setKeyboardNavigation(true);
    press(ig::KeyCode::Down);
    check(focus == 1, "the first arrow does not pick the first item");
    check(scene.context.wantsKeyboard(), "the keyboard is not taken while navigating");
    press(ig::KeyCode::Right);
    check(focus == 2, "right");
    press(ig::KeyCode::Enter);
    check(pressed == 2, "Enter does not press the focused button");
    press(ig::KeyCode::Left);
    check(focus == 1, "left");
    press(ig::KeyCode::Up);
    check(focus == 1, "up from the first row left it");
    press(ig::KeyCode::Down);
    check(focus == 3, "down");
    press(ig::KeyCode::Down);
    check(focus == 4, "down to the drag");
    press(ig::KeyCode::Right);
    check(focus == 4 && count == 4, "right does not step the drag");
    press(ig::KeyCode::Down);
    check(focus == 5, "down to the slider");
    press(ig::KeyCode::Left);
    check(focus == 5 && value < 0.5f && value > 0.45f, "left does not step the slider");
    press(ig::KeyCode::Up);
    press(ig::KeyCode::Up);
    check(focus == 3, "up");
}

void test_navigation_scrolls()
{
    Scene scene;
    Rows rows;
    const auto build = [&](ig::Context& c) { rows(c); };
    scene.context.setKeyboardNavigation(true);
    scene.harness.frame(build);
    scene.harness.frame(build);
    for (int i = 0; i < 30; ++i)
    {
        scene.key(ig::KeyCode::Down);
        scene.harness.frame(build);
    }
    scene.harness.frame(build);
    check(near(rows.scroll, rows.maximum), "the focused row is out of view");
    scene.key(ig::KeyCode::Enter);
    scene.harness.frame(build);
    check(rows.clicked == 29, "Enter on the last row");
}

void test_enter_edits_a_drag()
{
    Scene scene;
    float value = 1.0f;
    const auto build = [&](ig::Context& c)
    {
        if (c.beginWindow("Drag", ig::Rect(100.0f, 100.0f, 300.0f, 200.0f)))
            c.dragFloat("v", value, 0.0f, 100.0f);
        c.endWindow();
    };
    scene.harness.frame(build);
    scene.key(ig::KeyCode::Tab);
    scene.harness.frame(build);
    scene.key(ig::KeyCode::Enter);
    scene.harness.frame(build);
    scene.context.pushEvent(ig::Event::textInput("12"));
    scene.harness.frame(build);
    check(value == 12.0f, "Enter on a focused drag does not open its field with the number selected");
    scene.key(ig::KeyCode::Enter);
    scene.harness.frame(build);
    scene.context.pushEvent(ig::Event::textInput("9"));
    scene.harness.frame(build);
    check(value == 12.0f, "the second Enter does not close the field");
}

void test_key_state()
{
    Scene scene;
    const auto build = [](ig::Context&) {};
    scene.key(ig::KeyCode::W);
    scene.harness.frame(build);
    check(scene.context.isKeyDown(ig::KeyCode::W) && scene.context.isKeyPressed(ig::KeyCode::W),
            "W is not down");
    scene.harness.frame(build);
    check(scene.context.isKeyDown(ig::KeyCode::W) && !scene.context.isKeyPressed(ig::KeyCode::W),
            "W is not held");
    scene.context.pushEvent(ig::Event::keyUp(ig::KeyCode::W));
    scene.harness.frame(build);
    check(!scene.context.isKeyDown(ig::KeyCode::W) && scene.context.isKeyReleased(ig::KeyCode::W),
            "W was not released");
    scene.key(ig::KeyCode::Grave);
    scene.harness.frame(build);
    scene.context.pushEvent(ig::Event::focusLost());
    scene.harness.frame(build);
    check(!scene.context.isKeyDown(ig::KeyCode::Grave), "a key stays down after the focus is lost");
}

void test_background()
{
    Scene scene;
    float alpha = 1.0f;
    const auto build = [&](ig::Context& c)
    {
        Options options;
        options.titleBar = false;
        options.resize = false;
        options.backgroundAlpha = alpha;
        c.beginWindow("Clear", ig::Rect(100.0f, 100.0f, 300.0f, 200.0f), options);
        c.endWindow();
    };
    check(scene.harness.frame(build).vertices.size() > 0u, "no background");
    alpha = 0.0f;
    check(scene.harness.frame(build).vertices.size() == 0u, "alpha 0 still draws");
}

void test_window_kept_behind()
{
    Scene scene;
    int back = 0, front = 0;
    const auto build = [&](ig::Context& c)
    {
        if (c.beginWindow("Front", ig::Rect(200.0f, 100.0f, 300.0f, 200.0f)))
            if (c.button("f", ig::Rect(0.0f, 0.0f, 100.0f, 100.0f))) ++front;
        c.endWindow();
        Options options;
        options.raiseOnFocus = false;
        options.titleBar = false;
        if (c.beginWindow("Back", ig::Rect(0.0f, 0.0f, 1280.0f, 800.0f), options))
            if (c.button("b", ig::Rect(0.0f, 0.0f, 600.0f, 400.0f))) ++back;
        c.endWindow();
    };
    scene.harness.frame(build);
    scene.harness.click(50.0f, 50.0f, build);
    check(back == 1, "the window behind takes no clicks");
    scene.harness.click(240.0f, 180.0f, build);
    check(front == 1 && back == 1, "clicking the window behind brought it to the front");
}

} // namespace

int main()
{
    test_auto_resize_follows_the_content();
    test_auto_resize_settles_with_items_that_fill();
    test_pivot_holds_a_corner();
    test_window_without_inputs_lets_the_pointer_through();
    test_size_limits();
    test_window_scrolls();
    test_scroll_requests_of_a_child();
    test_inner_area_keeps_the_wheel();
    test_captures_pointer();
    test_focus_by_request();
    test_navigation();
    test_navigation_scrolls();
    test_enter_edits_a_drag();
    test_key_state();
    test_background();
    test_window_kept_behind();
    if (gFailures != 0)
    {
        printf("test_window_options: %d failure(s)\n", gFailures);
        return 1;
    }
    printf("test_window_options: all tests passed\n");
    return 0;
}
