// Pointer queries, Alt and Super in shortcut(), context menus over the background and on other
// buttons, per item hover delay and overlap, rounding of dragged values, text input flags and
// filter, window options, image button colours, labelText and the text wrap position.

#include "AllocCounter.hpp"
#include "InteractionHarness.hpp"

#include <math.h>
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

bool near(float a, float b)
{
    return fabsf(a - b) < 0.75f;
}

using Flags = ig::Context::SliderFlags;
using Input = ig::Context::InputTextFlags;
using Popup = ig::Context::PopupFlags;
const ig::Rect kWindow(0.0f, 0.0f, 600.0f, 500.0f);

struct Backend : ig::TestBackend
{
    ig::String clipboard;
    bool setClipboardText(ig::StringView text) override
    {
        clipboard = ig::String(text.data(), text.size());
        return true;
    }
    ig::String clipboardText() override { return clipboard; }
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
    void key(ig::KeyCode code, const Build& build, bool control = false)
    {
        context.pushEvent(ig::Event::keyDown(code, control));
        harness.frame(build);
        context.pushEvent(ig::Event::keyUp(code, control));
        harness.frame(build);
    }
    template<typename Build>
    void type(const char* text, const Build& build)
    {
        context.pushEvent(ig::Event::textInput(text));
        harness.frame(build);
    }
    template<typename Build>
    void point(float x, float y, const Build& build)
    {
        context.pushEvent(ig::Event::pointerMove(x, y));
        harness.frame(build);
        harness.frame(build);
    }
    template<typename Build>
    void wheel(float x, float y, float amount, const Build& build)
    {
        point(x, y, build);
        ig::Event event;
        event.type = ig::EventType::PointerWheel;
        event.wheelY = amount;
        context.pushEvent(event);
        harness.frame(build);
        harness.frame(build);
    }
};

// The first text drawn that is exactly `wanted`, or null.
const ig::TextCommand* drawn(const ig::DrawData& data, const char* wanted)
{
    const size_t length = strlen(wanted);
    for (size_t i = 0u; i < data.commands.size(); ++i)
    {
        const ig::DrawCommand& command = data.commands[i];
        if (command.type != ig::DrawCommandType::Text) continue;
        const ig::TextCommand& text = command.payload.text;
        if (text.textSize == length &&
                memcmp(data.textBytes.data() + text.textOffset, wanted, length) == 0)
            return &text;
    }
    return nullptr;
}

bool hasColor(const ig::DrawData& data, const ig::Color& color)
{
    for (size_t i = 0u; i < data.vertices.size(); ++i)
    {
        const ig::Color& c = data.vertices[i].color;
        if (c.r == color.r && c.g == color.g && c.b == color.b && c.a == color.a) return true;
    }
    return false;
}

void testPointerQueries()
{
    Scene s;
    const auto build = [](ig::Context&) {};
    const ig::PointerButton left = ig::PointerButton::Left;
    s.harness.frame(build);
    check(!s.context.isPointerClicked() && !s.context.isPointerReleased() &&
                    !s.context.isPointerDragging(),
            "nothing pressed");
    s.context.pushEvent(ig::Event::pointerDown(left, 100.0f, 100.0f));
    s.harness.frame(build);
    check(s.context.isPointerClicked() && !s.context.isPointerReleased(), "clicked");
    check(!s.context.isPointerClicked(ig::PointerButton::Right), "other button");
    s.context.pushEvent(ig::Event::pointerMove(103.0f, 100.0f));
    s.harness.frame(build);
    check(!s.context.isPointerClicked(), "clicked for one frame");
    check(!s.context.isPointerDragging(), "under the default threshold");
    check(s.context.pointerDragDelta().x == 0.0f, "no delta under the threshold");
    check(s.context.isPointerDragging(left, 2.0f), "own threshold");
    check(near(s.context.pointerDragDelta(left, 0.0f).x, 3.0f), "delta with no threshold");
    check(s.context.isPointerDragging(left, NAN) == s.context.isPointerDragging(), "NaN threshold");
    check(!s.context.isPointerDragging(left, INFINITY), "infinite threshold");
    s.context.pushEvent(ig::Event::pointerMove(130.0f, 90.0f));
    s.harness.frame(build);
    check(s.context.isPointerDragging(), "dragging");
    check(near(s.context.pointerDragDelta().x, 30.0f) && near(s.context.pointerDragDelta().y, -10.0f),
            "delta");
    s.context.pushEvent(ig::Event::pointerMove(101.0f, 100.0f));
    s.harness.frame(build);
    check(s.context.isPointerDragging() && near(s.context.pointerDragDelta().x, 1.0f),
            "coming back is still a drag");
    s.context.pushEvent(ig::Event::pointerUp(left, 140.0f, 100.0f));
    s.harness.frame(build);
    check(s.context.isPointerReleased() && !s.context.isPointerDragging(), "released");
    check(near(s.context.pointerDragDelta().x, 40.0f), "delta on the release frame");
    s.harness.frame(build);
    check(!s.context.isPointerReleased() && s.context.pointerDragDelta().x == 0.0f, "after");
}

void testShortcut()
{
    Scene s;
    bool three = false, plain = false, alt = false, super = false, both = false;
    const auto build = [&](ig::Context& c)
    {
        const ig::KeyCode k = ig::KeyCode::S;
        three = three || c.shortcut(k, true, false);
        plain = plain || c.shortcut(k, true, false, false);
        alt = alt || c.shortcut(k, true, false, true);
        super = super || c.shortcut(k, true, false, false, true);
        both = both || c.shortcut(k, true, false, true, true);
    };
    const auto press = [&](bool a, bool sup)
    {
        three = plain = alt = super = both = false;
        s.context.pushEvent(ig::Event::keyDown(ig::KeyCode::S, true, false, a, sup));
        s.harness.frame(build);
        s.context.pushEvent(ig::Event::keyUp(ig::KeyCode::S, true, false, a, sup));
        s.harness.frame(build);
    };
    press(false, false);
    check(three && plain && !alt && !super && !both, "no Alt, no Super");
    press(true, false);
    check(three && !plain && alt && !super && !both, "Alt");
    press(false, true);
    check(three && !plain && !alt && super && !both, "Super");
    press(true, true);
    check(three && !plain && !alt && !super && both, "Alt and Super");
}

void testVoidMenu()
{
    Scene s;
    bool open = false;
    int chosen = 0, under = 0;
    unsigned flags = Popup::None;
    bool insideWindow = false;
    const auto build = [&](ig::Context& c)
    {
        if (c.beginWindow("w", ig::Rect(0.0f, 0.0f, 200.0f, 200.0f)))
        {
            insideWindow = insideWindow || c.beginVoidContextMenu("inside", flags);
            if (c.button("under", ig::Rect(10.0f, 10.0f, 80.0f, 30.0f))) ++under;
            c.endWindow();
        }
        open = c.beginVoidContextMenu("void", flags);
        if (open)
        {
            if (c.menuItem("choose")) ++chosen;
            c.endContextMenu();
        }
    };
    const ig::PointerButton right = ig::PointerButton::Right;
    s.harness.frame(build);
    s.harness.click(50.0f, 100.0f, build, right);
    check(!open && !insideWindow, "not over a window");
    s.harness.click(400.0f, 300.0f, build);
    check(!open, "not with the left button");
    s.harness.click(400.0f, 300.0f, build, right);
    check(open, "over the background");
    s.harness.frame(build);
    const ig::DrawData& data = s.harness.frame(build);
    const ig::TextCommand* item = drawn(data, "choose");
    check(item && item->position.x >= 400.0f, "drawn where pressed");
    if (item) s.harness.click(item->position.x + 4.0f, item->position.y + 4.0f, build);
    s.harness.frame(build);
    check(chosen == 1 && !open, "the item is chosen and the menu closes");
    s.harness.click(400.0f, 300.0f, build, right);
    s.harness.click(700.0f, 600.0f, build);
    s.harness.frame(build);
    check(!open, "a press elsewhere closes it");

    flags = Popup::MouseButtonMiddle;
    s.harness.click(400.0f, 300.0f, build, right);
    check(!open, "right is not the button asked for");
    s.harness.click(400.0f, 300.0f, build, ig::PointerButton::Middle);
    check(open, "middle");
    s.key(ig::KeyCode::Escape, build);
    check(!open, "Escape closes");
}

void testContextButtons()
{
    Scene s;
    unsigned flags = Popup::MouseButtonLeft;
    bool itemOpen = false, windowOpen = false;
    ig::Rect button;
    const auto build = [&](ig::Context& c)
    {
        if (c.beginWindow("w", kWindow))
        {
            c.button("item", ig::Rect(10.0f, 10.0f, 80.0f, 30.0f));
            button = c.itemRect();
            itemOpen = c.beginItemContextMenu("menu", flags);
            if (itemOpen)
            {
                c.menuItem("one");
                c.endContextMenu();
            }
            windowOpen = c.beginWindowContextMenu("window", false, flags);
            if (windowOpen)
            {
                c.menuItem("two");
                c.endContextMenu();
            }
            c.endWindow();
        }
    };
    s.harness.frame(build);
    s.harness.click(button.x + 5.0f, button.y + 5.0f, build, ig::PointerButton::Right);
    check(!itemOpen, "right ignored when left is asked for");
    s.key(ig::KeyCode::Escape, build);
    s.harness.click(button.x + 5.0f, button.y + 5.0f, build);
    check(itemOpen, "left opens the item menu");
    s.key(ig::KeyCode::Escape, build);
    s.harness.click(300.0f, 300.0f, build);
    check(windowOpen, "left opens the window menu");
    s.key(ig::KeyCode::Escape, build);
    flags = Popup::None;
    s.harness.click(button.x + 5.0f, button.y + 5.0f, build, ig::PointerButton::Right);
    check(itemOpen, "right by default");
}

void testHoverDelay()
{
    Scene s;
    float delay = 5.0f;
    bool use = true, delayed = false, other = false;
    ig::Rect a, b;
    s.context.setHoverDelay(0.0f);
    s.context.setTooltipDelay(0.0f);
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        if (use) c.setNextItemHoverDelay(delay);
        c.button("slow", ig::Rect(10.0f, 10.0f, 80.0f, 30.0f));
        a = c.itemRect();
        delayed = c.isItemHovered(ig::Context::ItemHoverFlags::Delay);
        c.tooltip("late tip");
        c.button("fast", ig::Rect(10.0f, 60.0f, 80.0f, 30.0f));
        b = c.itemRect();
        other = c.isItemHovered(ig::Context::ItemHoverFlags::Delay);
        c.tooltip("early tip");
        c.endWindow();
    };
    const auto tip = [&](const char* text) { return drawn(s.harness.frame(build), text) != nullptr; };
    s.harness.frame(build);
    s.point(a.x + 5.0f, a.y + 5.0f, build);
    check(!delayed && !tip("late tip"), "own delay holds back");
    s.point(b.x + 5.0f, b.y + 5.0f, build);
    check(other && tip("early tip"), "the other keeps the global one");
    delay = NAN;
    s.point(a.x + 5.0f, a.y + 5.0f, build);
    check(delayed && tip("late tip"), "NaN is no delay");
    s.context.setHoverDelay(10.0f);
    s.context.setTooltipDelay(10.0f);
    delay = -3.0f;
    s.point(a.x + 6.0f, a.y + 6.0f, build);
    check(delayed && tip("late tip"), "negative is no delay, over a long global one");
    use = false;
    s.point(a.x + 7.0f, a.y + 7.0f, build);
    check(!delayed && !tip("late tip"), "off by default");
}

void testRounding()
{
    Scene s;
    float value = 0.0f, dragged = 0.0f, upright = 0.0f;
    unsigned flags = Flags::None;
    ig::Rect slider, drag, vertical;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        c.sliderFloat("s", value, 0.0f, 1.0f, ig::Rect(10.0f, 10.0f, 300.0f, 24.0f), flags, "%.1f");
        slider = c.itemRect();
        c.dragFloat("d", dragged, 0.0f, 10.0f, 0.013f, ig::Rect(10.0f, 60.0f, 300.0f, 24.0f), flags,
                "%.1f");
        drag = c.itemRect();
        c.vSliderFloat("v", upright, 0.0f, 1.0f, ig::Rect(400.0f, 10.0f, 30.0f, 200.0f), flags,
                "%.1f");
        vertical = c.itemRect();
        c.endWindow();
    };
    const auto tenth = [](float v) { return fabsf(v * 10.0f - floorf(v * 10.0f + 0.5f)) < 1e-4f; };
    s.harness.frame(build);
    s.harness.drag(slider.x + 60.0f, slider.y + 5.0f, slider.x + 151.0f, slider.y + 5.0f, build);
    check(!tenth(value), "not rounded by default");
    flags = Flags::RoundToFormat;
    s.harness.drag(slider.x + 60.0f, slider.y + 5.0f, slider.x + 151.0f, slider.y + 5.0f, build);
    check(tenth(value) && value > 0.0f, "slider rounded");
    s.harness.drag(drag.x + 10.0f, drag.y + 5.0f, drag.x + 111.0f, drag.y + 5.0f, build);
    check(tenth(dragged) && dragged > 0.0f, "drag rounded");
    s.harness.drag(vertical.x + 5.0f, vertical.y + 150.0f, vertical.x + 5.0f, vertical.y + 77.0f,
            build);
    check(tenth(upright) && upright > 0.0f, "vertical rounded");

    // The arrows still move when a step is smaller than the format shows.
    s.context.setKeyboardNavigation(true);
    value = 0.5f;
    s.harness.click(slider.x + slider.width * 0.5f, slider.y + 5.0f, build);
    const float before = value;
    s.key(ig::KeyCode::Right, build);
    check(value > before && tenth(value), "arrow on a rounded slider");
}

bool noDigits(uint32_t codepoint, void* user)
{
    ++*static_cast<int*>(user);
    return codepoint < '0' || codepoint > '9';
}

void testTextInput()
{
    Scene s;
    ig::String text, many, other;
    unsigned flags = Input::None;
    bool filtered = true;
    int calls = 0;
    ig::Rect line, multi, plain;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        if (filtered) c.setNextInputTextFilter(noDigits, &calls);
        c.inputText("t", text, ig::Rect(10.0f, 10.0f, 200.0f, 24.0f), flags);
        line = c.itemRect();
        if (filtered) c.setNextInputTextFilter(noDigits, &calls);
        c.inputTextMultiline("m", many, ig::Rect(10.0f, 60.0f, 200.0f, 100.0f), false, flags);
        multi = c.itemRect();
        c.inputText("o", other, ig::Rect(10.0f, 200.0f, 200.0f, 24.0f), flags);
        plain = c.itemRect();
        c.endWindow();
    };
    s.harness.frame(build);
    s.harness.click(line.x + 5.0f, line.y + 5.0f, build);
    s.type("a1\xc3\xa9" "2b", build);
    check(text == "a\xc3\xa9" "b" && calls == 5, "filtered by code point");
    s.backend.clipboard = "3c4";
    s.key(ig::KeyCode::V, build, true);
    check(text == "a\xc3\xa9" "bc", "paste is filtered");
    s.harness.click(multi.x + 5.0f, multi.y + 5.0f, build);
    s.type("x1", build);
    s.key(ig::KeyCode::Enter, build);
    s.type("2y", build);
    check(many == "x\ny", "multiline filtered, breaks kept");
    s.harness.click(plain.x + 5.0f, plain.y + 5.0f, build);
    s.type("77", build);
    check(other == "77", "only the next field");
    filtered = false;
    s.harness.click(line.x + 5.0f, line.y + 5.0f, build);
    s.key(ig::KeyCode::End, build);
    s.type("9", build);
    check(text == "a\xc3\xa9" "bc9", "off by default");
    s.key(ig::KeyCode::Z, build, true);
    check(text == "a\xc3\xa9" "bc", "undo by default");
    flags = Input::NoUndoRedo;
    s.type("Q", build);
    s.key(ig::KeyCode::Z, build, true);
    check(text == "a\xc3\xa9" "bcQ", "no undo");
    s.key(ig::KeyCode::Y, build, true);
    check(text == "a\xc3\xa9" "bcQ", "no redo");
}

void testEmptyRef()
{
    Scene s;
    int whole = 0;
    double real = 0.0;
    unsigned flags = Input::None;
    ig::Rect a, b;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        c.inputInt("i", whole, ig::Rect(10.0f, 10.0f, 200.0f, 24.0f), nullptr, flags);
        a = c.itemRect();
        c.inputDouble("d", real, ig::Rect(10.0f, 60.0f, 200.0f, 24.0f), 6, nullptr, flags);
        b = c.itemRect();
        c.endWindow();
    };
    check(drawn(s.harness.frame(build), "0") != nullptr, "zero is written by default");
    flags = Input::DisplayEmptyRefVal;
    s.harness.frame(build);
    check(drawn(s.harness.frame(build), "0") == nullptr, "zero shown empty");
    whole = 42;
    flags = Input::None;
    s.harness.click(a.x + 5.0f, a.y + 5.0f, build);
    s.key(ig::KeyCode::A, build, true);
    s.key(ig::KeyCode::Backspace, build);
    check(whole == 42, "empty text keeps the value by default");
    s.key(ig::KeyCode::Escape, build);
    flags = Input::ParseEmptyRefVal;
    s.harness.click(a.x + 5.0f, a.y + 5.0f, build);
    s.key(ig::KeyCode::A, build, true);
    s.key(ig::KeyCode::Backspace, build);
    check(whole == 0, "empty text is zero");
    s.key(ig::KeyCode::Escape, build);
    real = 2.5;
    s.harness.click(b.x + 5.0f, b.y + 5.0f, build);
    s.key(ig::KeyCode::A, build, true);
    s.key(ig::KeyCode::Backspace, build);
    check(real == 0.0, "empty double is zero");
    s.type("7", build);
    check(real == 7.0, "and can be typed again");
}

void testWindowOptions()
{
    Scene s;
    ig::Context::WindowOptions options;
    float scroll = 0.0f, childScroll = 0.0f;
    bool focused = false, otherFocused = false, second = false;
    float value = 0.5f;
    ig::Rect slider, row;
    const auto build = [&](ig::Context& c)
    {
        if (c.beginWindow("first", ig::Rect(0.0f, 0.0f, 300.0f, 200.0f)))
        {
            otherFocused = c.isWindowFocused();
            c.endWindow();
        }
        if (second && c.beginWindow("second", ig::Rect(320.0f, 0.0f, 300.0f, 300.0f), options))
        {
            focused = c.isWindowFocused();
            c.sliderFloat("s", value, 0.0f, 1.0f, ig::Rect(10.0f, 10.0f, 200.0f, 24.0f));
            slider = c.itemRect();
            if (c.beginChild("child", 200.0f))
            {
                for (int i = 0; i < 20; ++i)
                {
                    c.label("row");
                    if (i == 4) row = c.itemRect(); // still visible once the window has moved
                }
                childScroll = c.scrollY();
                c.endChild();
            }
            for (int i = 0; i < 40; ++i) c.label("line");
            scroll = c.scrollY();
            c.endWindow();
        }
    };
    s.harness.frame(build);
    options.focusOnAppearing = false;
    options.scroll = true;
    second = true;
    s.harness.frame(build);
    s.harness.frame(build);
    check(!focused && otherFocused, "does not take the focus");
    s.harness.click(600.0f, 250.0f, build);
    s.harness.frame(build);
    check(focused, "a click still gives it");

    s.wheel(600.0f, 250.0f, -2.0f, build);
    check(scroll > 0.0f, "wheel scrolls by default");
    const float kept = scroll;
    options.scrollWithMouse = false;
    s.wheel(600.0f, 250.0f, -2.0f, build);
    check(scroll == kept, "wheel ignored");
    s.wheel(row.x + 2.0f, row.y + 2.0f, -1.0f, build);
    check(childScroll > 0.0f, "the child inside still scrolls");

    s.wheel(600.0f, 250.0f, 10.0f, build);
    options.scrollWithMouse = true;
    s.wheel(600.0f, 250.0f, 10.0f, build);
    s.context.setKeyboardNavigation(true);
    options.navigation = false;
    s.harness.click(slider.x + 100.0f, slider.y + 5.0f, build);
    const float before = value;
    s.key(ig::KeyCode::Right, build);
    check(value == before, "no arrows without navigation");
    options.navigation = true;
    s.harness.click(slider.x + 100.0f, slider.y + 5.0f, build);
    s.key(ig::KeyCode::Right, build);
    check(value > before, "arrows with it");
}

void testTabOrder()
{
    Scene s;
    ig::Context::WindowOptions options;
    options.navigation = false;
    float value = 0.5f;
    bool focused = false;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("tab", kWindow, options)) return;
        c.sliderFloat("s", value, 0.0f, 1.0f, ig::Rect(10.0f, 10.0f, 200.0f, 24.0f));
        focused = c.isItemFocused();
        c.endWindow();
    };
    s.harness.frame(build);
    s.key(ig::KeyCode::Tab, build);
    check(!focused, "out of the Tab order without navigation");
    options.navigation = true;
    s.harness.frame(build);
    s.key(ig::KeyCode::Tab, build);
    check(focused, "in it by default");
}

void testImageAndLabels()
{
    Scene s;
    const ig::Color back(11u, 22u, 33u, 255u), tint(44u, 55u, 66u, 255u);
    bool colored = false, hovered = false;
    ig::Rect label;
    float wrap = 0.0f;
    bool pushed = false;
    ig::Vec2 size;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        const ig::TextureId texture(1u);
        if (colored) c.imageButton("img", texture, 40.0f, 40.0f, ig::Vec2(0.0f, 0.0f),
                ig::Vec2(1.0f, 1.0f), tint, back);
        else c.imageButton("img", texture, 40.0f, 40.0f);
        c.labelText("name##id", "value");
        label = c.itemRect();
        hovered = c.isItemHovered();
        if (pushed) c.pushTextWrapPos(wrap);
        c.textWrapped("aaaa bbbb cccc dddd");
        size = ig::Vec2(c.itemRect().width, c.itemRect().height);
        if (pushed && wrap != 1.0f) c.popTextWrapPos();
        c.endWindow();
    };
    check(!hasColor(s.harness.frame(build), back), "no background colour by default");
    colored = true;
    const ig::DrawData& data = s.harness.frame(build);
    check(hasColor(data, back) && hasColor(data, tint), "background and tint");
    check(drawn(data, "value") && drawn(data, "name"), "value and label drawn");
    const ig::TextCommand* value = drawn(data, "value");
    const ig::TextCommand* name = drawn(data, "name");
    check(value && name && value->position.x < name->position.x, "value first");
    check(name && label.x + label.width >= name->position.x, "one rect with both");
    check(label.x + label.width <= kWindow.width, "the label stays inside the window");
    s.point(label.x + 3.0f, label.y + 3.0f, build);
    check(hovered, "hovered as one item");

    const float oneLine = size.y;
    pushed = true;
    wrap = 90.0f;
    s.harness.frame(build);
    check(size.y > oneLine * 1.5f && size.x <= 90.0f, "wraps at the position");
    wrap = -1.0f;
    s.harness.frame(build);
    check(near(size.y, oneLine), "negative is the edge");
    wrap = NAN;
    s.harness.frame(build);
    check(near(size.y, oneLine), "NaN is the edge");
    wrap = 1.0f;
    s.harness.frame(build);
    check(size.y > oneLine, "tiny position still draws");
    pushed = false;
    s.harness.frame(build);
    check(near(size.y, oneLine), "a push with no pop does not last");
    s.context.beginFrame(ig::FrameInfo(1280.0f, 800.0f));
    s.context.popTextWrapPos();
    s.context.labelText("outside", "window");
    s.context.endFrame();
}

void testOverlap()
{
    Scene s;
    int under = 0, over = 0;
    bool allow = false, hoveredUnder = false;
    ig::Rect big, small;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        if (allow) c.setNextItemAllowOverlap();
        if (c.button("big", ig::Rect(10.0f, 10.0f, 200.0f, 60.0f))) ++under;
        big = c.itemRect();
        hoveredUnder = c.isItemHovered();
        if (c.button("small", ig::Rect(150.0f, 20.0f, 40.0f, 30.0f))) ++over;
        small = c.itemRect();
        c.endWindow();
    };
    s.harness.frame(build);
    s.point(small.x + 5.0f, small.y + 5.0f, build);
    s.harness.click(small.x + 5.0f, small.y + 5.0f, build);
    check(under == 1 && over == 0, "the first one takes the click by default");
    allow = true;
    under = over = 0;
    s.point(small.x + 6.0f, small.y + 6.0f, build);
    check(!hoveredUnder, "not hovered under another");
    s.harness.click(small.x + 6.0f, small.y + 6.0f, build);
    check(under == 0 && over == 1, "the one on top takes the click");
    s.point(big.x + 5.0f, big.y + 5.0f, build);
    check(hoveredUnder, "hovered where it is free");
    s.harness.click(big.x + 5.0f, big.y + 5.0f, build);
    check(under == 1 && over == 1, "and clicks there");
}

} // namespace

int main()
{
    testPointerQueries();
    testShortcut();
    testVoidMenu();
    testContextButtons();
    testHoverDelay();
    testRounding();
    testTextInput();
    testEmptyRef();
    testWindowOptions();
    testTabOrder();
    testImageAndLabels();
    testOverlap();
    if (gFailures) printf("%d failures\n", gFailures);
    else printf("ok\n");
    return gFailures ? 1 : 0;
}
