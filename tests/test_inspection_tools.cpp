// The ID stack tool, the user guide, keyPressedAmount(), hover over disabled items and the colour
// edit without previews.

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

const ig::Rect kWindow(0.0f, 0.0f, 600.0f, 700.0f);
typedef ig::Context::ItemHoverFlags Hover;
typedef ig::Context::ColorEditFlags Colour;

struct Backend : ig::TestBackend
{
    char clipboard[2048] = "";
    bool setClipboardText(ig::StringView text) override
    {
        snprintf(clipboard, sizeof clipboard, "%.*s", static_cast<int>(text.size()), text.data());
        return true;
    }
};

struct Scene
{
    Backend backend;
    ig::Context context;

    Scene()
            : context(backend)
    {
    }

    template<typename Build>
    const ig::DrawData& frame(const Build& build, float seconds = 1.0f / 60.0f)
    {
        ig::FrameInfo info(1280.0f, 800.0f);
        info.deltaSeconds = seconds;
        context.beginFrame(info);
        build(context);
        return context.endFrame();
    }
    template<typename Build>
    void hover(float x, float y, const Build& build)
    {
        context.pushEvent(ig::Event::pointerMove(x, y));
        for (int i = 0; i < 3; ++i) frame(build);
    }
};

ig::Vec2 centre(const ig::Rect& rect)
{
    return ig::Vec2(rect.x + rect.width * 0.5f, rect.y + rect.height * 0.5f);
}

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

bool same(const ig::String& text, const char* wanted)
{
    return text.size() == strlen(wanted) && memcmp(text.data(), wanted, text.size()) == 0;
}

void testIdStack()
{
    Scene s;
    bool open = false;
    ig::Rect button, plain;
    const auto page = [&](ig::Context& c)
    {
        if (c.beginWindow("w", kWindow))
        {
            c.pushId("node");
            c.pushId(static_cast<uint64_t>(7));
            c.button("go");
            button = c.itemRect();
            c.popId();
            c.popId();
            c.button("plain");
            plain = c.itemRect();
            c.endWindow();
        }
        c.idStackWindow(&open);
    };
    s.frame(page);
    s.hover(centre(button).x, centre(button).y, page);
    check(s.context.idStackPath().empty(), "nothing kept while closed");
    open = true;
    s.hover(centre(button).x, centre(button).y, page);
    check(same(s.context.idStackPath(), "w/node/7/go"), "names of every level");
    s.hover(centre(plain).x, centre(plain).y, page);
    check(same(s.context.idStackPath(), "w/plain"), "follows the pointer");

    s.hover(500.0f, 600.0f, page);
    check(same(s.context.idStackPath(), "w/plain"), "stays over nothing");

    const ig::DrawData* data = &s.frame(page);
    const ig::TextCommand* copy = drawn(*data, "Copy path");
    check(copy != nullptr, "the copy button shows");
    if (copy)
    {
        const float x = copy->position.x + 2.0f;
        const float y = copy->position.y + 2.0f;
        s.hover(x, y, page);
        check(same(s.context.idStackPath(), "w/plain"), "its own items are not followed");
        s.context.pushEvent(ig::Event::pointerDown(ig::PointerButton::Left, x, y));
        s.frame(page);
        s.context.pushEvent(ig::Event::pointerUp(ig::PointerButton::Left, x, y));
        s.frame(page);
        check(strcmp(s.backend.clipboard, "w/plain") == 0, "copies the path");
    }

    s.hover(centre(button).x, centre(button).y, page);
    open = false;
    s.frame(page);
    check(s.context.idStackPath().empty(), "freed when closed");
    for (int i = 0; i < 5; ++i) s.frame(page);
    const unsigned long long idle = gAllocs;
    for (int i = 0; i < 10; ++i) s.frame(page);
    check(gAllocs == idle, "closed: no allocations");
}

// A level pushed without a name, and more levels than the tool keeps.
void testIdStackLimits()
{
    Scene s;
    ig::Rect deep;
    const auto page = [&](ig::Context& c)
    {
        if (c.beginWindow("w", kWindow))
        {
            for (int i = 0; i < 60; ++i) c.pushId("a name longer than the thirty-one bytes kept");
            c.button("deep");
            deep = c.itemRect();
            for (int i = 0; i < 60; ++i) c.popId();
            c.endWindow();
        }
        c.idStackWindow();
    };
    s.frame(page);
    s.hover(centre(deep).x, centre(deep).y, page);
    const ig::String path = s.context.idStackPath();
    check(path.size() > 31u * 31u && path.size() < 33u * 33u, "deep path is cut");
    check(memcmp(path.data() + path.size() - 5u, "/deep", 5u) == 0, "and ends in the item");
}

void testItemPicker()
{
    Scene s;
    ig::Rect button;
    bool window = false;
    int clicks = 0, picked = 0;
    const auto page = [&](ig::Context& c)
    {
        if (c.beginWindow("w", kWindow))
        {
            c.pushId("node");
            if (c.button("go")) ++clicks;
            button = c.itemRect();
            c.popId();
            c.endWindow();
        }
        if (c.itemPicked()) ++picked;
        if (window) c.idStackWindow();
    };
    const auto click = [&](float x, float y)
    {
        s.hover(x, y, page);
        s.context.pushEvent(ig::Event::pointerDown(ig::PointerButton::Left, x, y));
        s.frame(page);
        s.context.pushEvent(ig::Event::pointerUp(ig::PointerButton::Left, x, y));
        s.frame(page);
    };
    s.frame(page);
    const ig::Vec2 at = centre(button);
    click(at.x, at.y);
    check(clicks == 1 && picked == 0, "not picking: a click is a click");

    s.context.startItemPicker();
    click(500.0f, 600.0f);
    check(s.context.isPickingItem() && picked == 0, "a click on nothing goes on");
    s.context.pushEvent(ig::Event::pointerMove(at.x, at.y));
    s.frame(page);
    const size_t before = s.frame(page).vertices.size();
    check(same(s.context.idStackPath(), "w/node/go"), "the path while picking");
    window = true;
    click(at.x, at.y);
    check(clicks == 1, "the item does not get the click");
    check(picked == 1 && !s.context.isPickingItem(), "picked once");
    s.hover(500.0f, 600.0f, page);
    check(same(s.context.idStackPath(), "w/node/go"), "the window stays on it");
    click(at.x, at.y);
    check(clicks == 2 && picked == 1, "and the next click is the item's");

    window = false;
    s.frame(page);
    s.hover(at.x, at.y, page);
    const size_t plain = s.frame(page).vertices.size();
    check(before > plain, "outlined while picking");
    s.context.startItemPicker();
    s.context.pushEvent(ig::Event::keyDown(ig::KeyCode::Escape));
    s.frame(page);
    check(!s.context.isPickingItem() && !s.context.itemPicked(), "Escape gives up");
    click(at.x, at.y);
    check(clicks == 3, "and gives the clicks back");
}

void testUserGuide()
{
    Scene s;
    const auto page = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        c.userGuide();
        c.endWindow();
    };
    s.frame(page);
    check(drawn(s.frame(page), "Tab and Shift+Tab go through the fields.") != nullptr,
            "the guide is text in the window");
}

void testKeyAmount()
{
    Scene s;
    int amount = 0;
    float delay = 0.25f;
    float interval = 0.125f;
    ig::KeyCode key = ig::KeyCode::A;
    const auto page = [&](ig::Context& c)
    { amount = c.keyPressedAmount(key, delay, interval); };
    s.frame(page, 0.0625f);
    check(amount == 0, "a key that is up counts 0");
    s.context.pushEvent(ig::Event::keyDown(ig::KeyCode::A));
    s.frame(page, 0.0625f);
    check(amount == 1, "1 when it goes down");
    int total = 0;
    int first = 0;
    for (int i = 1; i <= 16; ++i)
    {
        // The system's own repeats do not count.
        s.context.pushEvent(ig::Event::keyDown(ig::KeyCode::A));
        s.frame(page, 0.0625f);
        if (amount > 0 && first == 0) first = i;
        total += amount;
    }
    // One second held: at 0.25 and every 0.125 after it.
    check(first == 4 && total == 7, "its own rate");
    s.frame(page, 0.5f);
    check(amount == 4, "a long frame counts them all");
    interval = 0.0f;
    s.frame(page, 0.5f);
    check(amount == 0, "no interval: nothing after the delay");
    interval = NAN;
    delay = NAN;
    s.frame(page, 0.5f);
    check(amount == 0, "NaN is no interval");
    s.context.pushEvent(ig::Event::keyUp(ig::KeyCode::A));
    s.frame(page, 0.5f);
    check(amount == 0, "0 after the release");

    delay = 0.25f;
    interval = 0.125f;
    s.context.pushEvent(ig::Event::keyDown(ig::KeyCode::A));
    s.context.pushEvent(ig::Event::keyUp(ig::KeyCode::A));
    s.frame(page);
    check(amount == 1, "a tap inside one frame counts");
    key = static_cast<ig::KeyCode>(9999);
    s.frame(page);
    check(amount == 0, "an unknown key counts 0");
}

void testDisabledHover()
{
    Scene s;
    ig::Rect rect;
    bool plain = false, allowed = false, delayed = false, tipped = false;
    const auto page = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        c.beginDisabled();
        c.button("off");
        c.endDisabled();
        rect = c.itemRect();
        plain = c.isItemHovered();
        allowed = c.isItemHovered(Hover::AllowWhenDisabled);
        delayed = c.isItemHovered(Hover::AllowWhenDisabled | Hover::Delay);
        c.tooltip("why it is off");
        c.button("on");
        c.endWindow();
    };
    s.frame(page);
    s.hover(centre(rect).x, centre(rect).y, page);
    check(!plain && allowed && !delayed, "answers only when asked");
    for (int i = 0; i < 60; ++i) s.frame(page);
    check(!plain && delayed, "the delay counts");
    check(drawn(s.frame(page), "why it is off") == nullptr, "no tooltip by default");
    ig::ContextConfig config = s.context.config();
    check(!config.disabledTooltips, "off by default");
    config.disabledTooltips = true;
    s.context.setConfig(config);
    for (int i = 0; i < 60; ++i) tipped = drawn(s.frame(page), "why it is off") != nullptr;
    check(tipped, "a tooltip when the configuration asks");
    s.hover(500.0f, 600.0f, page);
    check(!allowed && drawn(s.frame(page), "why it is off") == nullptr, "gone with the pointer");
    s.hover(centre(rect).x, centre(rect).y, page);
    check(allowed && !delayed, "the delay starts again");
}

void testNoPreviews()
{
    Scene s;
    ig::Color value(10u, 200u, 30u, 255u);
    const ig::Color reference(201u, 17u, 93u, 255u);
    unsigned flags = Colour::None;
    ig::Rect with, without;
    const auto rows = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        c.colorEdit4("tint", value, 300.0f, flags);
        with = c.itemRect();
        c.button("next");
        without = c.itemRect();
        c.endWindow();
    };
    s.frame(rows);
    const float y = without.y;
    const size_t vertices = s.frame(rows).vertices.size();
    check(drawn(s.frame(rows), "tint") != nullptr, "the label shows");
    flags = Colour::NoSmallPreview;
    s.frame(rows);
    check(s.frame(rows).vertices.size() < vertices, "no swatch");
    check(drawn(s.frame(rows), "tint") != nullptr, "the label stays");
    check(without.y == y, "the row is as tall");
    flags = Colour::NoSmallPreview | Colour::NoLabel;
    s.frame(rows);
    check(drawn(s.frame(rows), "tint") == nullptr, "NoLabel still holds");

    flags = Colour::None;
    const auto picker = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        c.colorEdit("pick", value, ig::Rect(0.0f, 0.0f, 400.0f, 400.0f), flags, &reference);
        c.endWindow();
    };
    s.frame(picker);
    check(drawn(s.frame(picker), "Original") != nullptr, "the reference shows");
    flags = Colour::NoSidePreview;
    s.frame(picker);
    check(drawn(s.frame(picker), "Original") == nullptr, "and does not with the flag");
}

// A real double click: every press and release in a frame of its own.
void testSlowDoubleClick()
{
    Scene s;
    int doubles = 0;
    int other = 0;
    ig::Rect row;
    const auto rows = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        c.selectable("first", false);
        if (c.isItemDoubleClicked()) ++doubles;
        row = c.itemRect();
        c.selectable("second", false);
        if (c.isItemDoubleClicked()) ++other;
        c.endWindow();
    };
    s.frame(rows);
    const float x = row.x + 20.0f;
    const float y = row.y + row.height * 0.5f;
    const auto click = [&]()
    {
        s.context.pushEvent(ig::Event::pointerMove(x, y));
        s.frame(rows);
        s.context.pushEvent(ig::Event::pointerDown(ig::PointerButton::Left, x, y));
        s.frame(rows);
        s.frame(rows);
        s.context.pushEvent(ig::Event::pointerUp(ig::PointerButton::Left, x, y));
        s.frame(rows);
    };
    click();
    check(doubles == 0, "one click is not a double one");
    click();
    check(doubles == 1 && other == 0, "the second press counts once, on its item");
    click();
    check(doubles == 1, "the third press starts again");
}

} // namespace

int main()
{
    testIdStack();
    testIdStackLimits();
    testItemPicker();
    testUserGuide();
    testKeyAmount();
    testDisabledHover();
    testNoPreviews();
    testSlowDoubleClick();
    if (gFailures == 0) printf("all inspection tools checks passed\n");
    return gFailures == 0 ? 0 : 1;
}
