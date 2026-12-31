// The colour tools (reference colour, options menu, HSV input, field rows, hidden alpha bar), the
// speed tweaks, the style and font selectors, the text log and the multi-select storage.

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

bool near(float a, float b, float tolerance = 0.01f)
{
    return fabsf(a - b) < tolerance;
}

const ig::Rect kWindow(0.0f, 0.0f, 600.0f, 700.0f);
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
    ig::Harness harness;

    Scene()
            : context(backend),
              harness(context)
    {
    }

    template<typename Build>
    const ig::DrawData& frame(const Build& build)
    {
        return harness.frame(build);
    }
    template<typename Build>
    void clickAt(float x, float y, const Build& build,
            ig::PointerButton button = ig::PointerButton::Left)
    {
        context.pushEvent(ig::Event::pointerMove(x, y));
        harness.frame(build);
        harness.click(x, y, build, button);
        harness.frame(build);
        harness.frame(build);
    }
};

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

// Clicks the text drawn last frame; false when it is not there.
template<typename Build>
bool clickText(Scene& s, const char* wanted, const Build& build)
{
    const ig::TextCommand* text = drawn(s.frame(build), wanted);
    if (!text) return false;
    s.clickAt(text->position.x + 2.0f, text->position.y + 2.0f, build);
    return true;
}

bool colorBox(const ig::DrawData& data, const ig::Color& color, ig::Rect& box)
{
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (size_t i = 0u; i < data.vertices.size(); ++i)
    {
        const ig::Color& c = data.vertices[i].color;
        if (c.r != color.r || c.g != color.g || c.b != color.b || c.a != color.a) continue;
        const ig::Vec2& p = data.vertices[i].position;
        x0 = fminf(x0, p.x);
        y0 = fminf(y0, p.y);
        x1 = fmaxf(x1, p.x);
        y1 = fmaxf(y1, p.y);
    }
    if (x1 < x0) return false;
    box = ig::Rect(x0, y0, x1 - x0, y1 - y0);
    return true;
}

void testReference()
{
    Scene s;
    ig::Color value(10u, 200u, 30u, 255u);
    const ig::Color reference(201u, 17u, 93u, 255u);
    bool with = false;
    int changes = 0;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        if (c.colorEdit("##p", value, 400.0f, 160.0f, 0u, with ? &reference : nullptr)) ++changes;
        c.endWindow();
    };
    check(drawn(s.frame(build), "Original") == nullptr, "no swatches without a reference");
    with = true;
    const ig::DrawData& data = s.frame(build);
    check(drawn(data, "Current") && drawn(data, "Original"), "both swatches are labelled");
    ig::Rect box;
    const bool found = colorBox(data, reference, box);
    check(found, "the original colour is drawn");
    if (!found) return;
    s.clickAt(box.x + box.width * 0.5f, box.y + box.height * 0.5f, build);
    check(value == reference && changes == 1, "a click on the original restores it once");
    s.clickAt(box.x + box.width * 0.5f, box.y + box.height * 0.5f, build);
    check(changes == 1, "restoring the same colour is no change");
}

void testNoAlphaBar()
{
    Scene s;
    ig::Color value(10u, 200u, 30u, 128u);
    unsigned flags = 0u;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        c.colorEdit("##p", value, 400.0f, 160.0f, flags);
        c.endWindow();
    };
    const ig::Color checker(68u, 68u, 75u, 255u);
    ig::Rect box;
    check(colorBox(s.frame(build), checker, box), "the alpha bar is there by default");
    flags = Colour::NoAlphaBar;
    check(!colorBox(s.frame(build), checker, box), "NoAlphaBar hides it");
    check(value.a == 128u, "alpha is kept");
}

void testInputHsv()
{
    Scene s;
    float hsv[4] = { 0.6f, 0.0f, 0.5f, 1.0f };
    unsigned flags = Colour::InputHsv | Colour::DisplayHex;
    ig::Rect item;
    int changes = 0;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        if (c.colorEdit4("c", hsv, 300.0f, flags)) ++changes;
        c.endWindow();
    };
    const ig::DrawData& data = s.frame(build);
    check(drawn(data, "#808080FF") != nullptr, "HSV is converted for the hex field");
    for (int i = 0; i < 3; ++i) s.frame(build);
    check(changes == 0 && hsv[0] == 0.6f && hsv[1] == 0.0f, "idle frames write nothing");

    flags = Colour::InputHsv | Colour::DisplayRgb;
    hsv[0] = 0.6f;
    hsv[1] = 1.0f;
    hsv[2] = 1.0f;
    s.frame(build);
    check(drawn(s.frame(build), "G:102") != nullptr, "HSV is converted for the RGB fields");
    // Drag the value down to black in the HSV fields: hue and saturation stay.
    flags = Colour::InputHsv | Colour::DisplayHsv;
    s.frame(build);
    const ig::TextCommand* value = drawn(s.frame(build), "V:255");
    check(value != nullptr, "the HSV fields show the stored value");
    if (value)
    {
        const float x = value->position.x + 2.0f, y = value->position.y + 2.0f;
        s.harness.drag(x, y, x - 600.0f, y, build);
        s.frame(build);
        check(hsv[2] == 0.0f && near(hsv[0], 0.6f) && near(hsv[1], 1.0f),
                "black keeps the hue and saturation");
    }

    float bad[3] = { NAN, INFINITY, -1.0f };
    const auto hostile = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        c.colorEdit3("bad", bad, 300.0f, Colour::InputHsv);
        c.colorEdit3("null", nullptr, 300.0f, Colour::InputHsv);
        c.endWindow();
    };
    s.frame(hostile);
    check(bad[0] != bad[0] && bad[2] == -1.0f, "bad channels are tolerated and not rewritten");
}

void testRows()
{
    Scene s;
    ig::Color value(255u, 0u, 0u, 255u);
    unsigned flags = 0u;
    ig::Rect item;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        c.colorEdit("##p", value, 400.0f, 120.0f, flags);
        item = c.itemRect();
        c.endWindow();
    };
    s.context.setColorEditOptions(Colour::DisplayHsv);
    check(drawn(s.frame(build), "H:0") == nullptr, "a default display draws no rows in the picker");
    const float plain = item.height;
    s.context.setColorEditOptions(0u);
    flags = Colour::DisplayRgb | Colour::DisplayHsv | Colour::DisplayHex;
    s.frame(build);
    const ig::DrawData& data = s.frame(build);
    check(drawn(data, "R:255") && drawn(data, "H:0") && drawn(data, "#FF0000FF"),
            "three rows of fields");
    check(item.height > plain + 30.0f, "the rows take height of their own");

    // Dragging V to zero and back keeps the red hue and saturation.
    const ig::TextCommand* field = drawn(s.frame(build), "V:255");
    if (field)
    {
        const float x = field->position.x + 2.0f, y = field->position.y + 2.0f;
        s.harness.drag(x, y, x - 600.0f, y, build);
        const ig::DrawData& black = s.frame(build);
        check(value.r == 0u && drawn(black, "S:255") && drawn(black, "R:0"),
                "black keeps the saturation in the HSV row");
    }
    else
        check(false, "value field drawn");
}

void testOptionsMenu()
{
    Scene s;
    float rgb[3] = { 1.0f, 0.5f, 0.0f };
    unsigned flags = 0u;
    ig::Rect row;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        c.colorEdit3("c", rgb, 300.0f, flags);
        c.endWindow();
    };
    s.frame(build);
    const ig::TextCommand* field = drawn(s.frame(build), "R:255");
    check(field != nullptr, "fields drawn");
    if (!field) return;
    const float x = field->position.x + 2.0f, y = field->position.y + 2.0f;
    s.clickAt(x, y, build, ig::PointerButton::Right);
    check(drawn(s.frame(build), "HSV") == nullptr, "no menu without the flag");

    flags = Colour::OptionsMenu;
    s.clickAt(x, y, build, ig::PointerButton::Right);
    check(clickText(s, "HSV", build), "the menu offers HSV");
    check(drawn(s.frame(build), "H:21") || drawn(s.frame(build), "H:22"), "the choice is applied");
    check(drawn(s.frame(build), "Copy as hex") == nullptr, "the menu closes on a choice");

    s.clickAt(x, y, build, ig::PointerButton::Right);
    check(clickText(s, "Copy as hex", build), "copy entry");
    check(strcmp(s.backend.clipboard, "#FF8000") == 0, "hex copied");

    // A display fixed by the call is not offered.
    flags = Colour::OptionsMenu | Colour::DisplayRgb;
    s.clickAt(x, y, build, ig::PointerButton::Right);
    const ig::DrawData& fixed = s.frame(build);
    check(!drawn(fixed, "HSV") && drawn(fixed, "0.0..1.0"), "fixed groups are left out");
    check(clickText(s, "Copy as floats", build), "copy floats");
    check(strcmp(s.backend.clipboard, "(1.000f, 0.500f, 0.000f)") == 0, "floats copied");

    // The picker offers the hue bar or wheel.
    ig::Color value(10u, 20u, 30u, 255u);
    const auto picker = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        c.colorEdit("##p", value, 400.0f, 160.0f, Colour::OptionsMenu);
        row = c.itemRect();
        c.endWindow();
    };
    s.frame(picker);
    s.clickAt(row.x + 40.0f, row.y + 40.0f, picker, ig::PointerButton::Right);
    check(value == ig::Color(10u, 20u, 30u, 255u), "a right click picks nothing");
    check(clickText(s, "Hue wheel", picker), "the picker menu offers the wheel");
    s.clickAt(row.x + 40.0f, row.y + 40.0f, picker, ig::PointerButton::Right);
    check(drawn(s.frame(picker), "Hue wheel") != nullptr, "the menu opens again");
}

void testSpeedTweaks()
{
    Scene s;
    float value = 0.0f, slid = 50.0f;
    int whole = 50;
    unsigned flags = 0u;
    ig::Rect box, track, integer;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        c.dragFloat("d", value, -10000.0f, 10000.0f, 1.0f, 200.0f, flags);
        box = c.itemRect();
        c.sliderFloat("s", slid, 0.0f, 100.0f, 300.0f, flags);
        track = c.itemRect();
        c.sliderInt("i", whole, 0, 10000, 300.0f, flags);
        integer = c.itemRect();
        c.endWindow();
    };
    const auto key = [&](ig::KeyCode code, bool down)
    {
        s.context.pushEvent(down ? ig::Event::keyDown(code) : ig::Event::keyUp(code));
        s.frame(build);
    };
    const auto drag = [&]()
    {
        value = 0.0f;
        const float x = box.x + 40.0f, y = box.y + box.height * 0.5f;
        s.harness.drag(x, y, x + 100.0f, y, build);
        s.frame(build);
        return value;
    };
    s.frame(build);
    check(near(drag(), 100.0f), "a plain drag");
    key(ig::KeyCode::Alt, true);
    check(near(drag(), 100.0f), "Alt does nothing without the flag");
    flags = ig::Context::SliderFlags::SpeedTweaks;
    check(near(drag(), 1.0f), "Alt drags at a hundredth");
    key(ig::KeyCode::Alt, false);
    key(ig::KeyCode::Shift, true);
    check(near(drag(), 1000.0f), "Shift drags ten times faster");
    key(ig::KeyCode::Shift, false);

    // Changing the factor during a drag keeps what was dragged.
    value = 0.0f;
    const float x = box.x + 40.0f, y = box.y + box.height * 0.5f;
    s.context.pushEvent(ig::Event::pointerDown(ig::PointerButton::Left, x, y));
    s.frame(build);
    s.context.pushEvent(ig::Event::pointerMove(x + 50.0f, y));
    s.frame(build);
    key(ig::KeyCode::Alt, true);
    check(near(value, 50.0f), "no jump when Alt goes down");
    s.context.pushEvent(ig::Event::pointerMove(x + 150.0f, y));
    s.frame(build);
    check(near(value, 51.0f), "the rest is slow");
    s.context.pushEvent(ig::Event::pointerUp(ig::PointerButton::Left, x + 150.0f, y));
    s.frame(build);
    key(ig::KeyCode::Alt, false);

    s.context.setKeyboardNavigation(true);
    const auto arrow = [&](bool control, bool shift)
    {
        s.context.pushEvent(ig::Event::keyDown(ig::KeyCode::Right, control, shift));
        s.frame(build);
        s.context.pushEvent(ig::Event::keyUp(ig::KeyCode::Right));
        s.frame(build);
    };
    const auto focus = [&](const ig::Rect& rect, float& variable, float reset)
    {
        s.clickAt(rect.x + rect.width * 0.5f, rect.y + rect.height * 0.5f, build);
        variable = reset;
        s.frame(build);
    };
    focus(track, slid, 50.0f);
    arrow(false, false);
    check(near(slid, 51.0f), "a key step is a hundredth of the range");
    arrow(true, false);
    check(near(slid, 51.1f), "Control makes it ten times smaller");
    arrow(false, true);
    check(near(slid, 61.1f), "Shift makes it ten times larger");
    float dummy = 0.0f;
    focus(integer, dummy, 0.0f);
    whole = 50;
    s.frame(build);
    arrow(true, false);
    check(whole == 51, "the slow integer step is one");
    flags = 0u;
    arrow(false, true);
    check(whole == 151, "Shift does nothing without the flag");
}

} // namespace

// Lists three faces and leaves the drawing to text commands.
struct Faces : ig::TextProvider
{
    uint32_t count = 3u;
    ig::TextMetrics measureText(ig::FontId, ig::StringView text, float size) const override
    {
        ig::TextMetrics metrics;
        metrics.width = static_cast<float>(text.size()) * size * 0.5f;
        metrics.height = size;
        return metrics;
    }
    bool appendText(ig::DrawList&, ig::FontId, ig::StringView, const ig::Vec2&, float,
            const ig::Color&, const ig::Rect&) const override
    {
        return false;
    }
    float bakedSize(ig::FontId font) const override
    {
        return 10.0f + 4.0f * static_cast<float>(font.value);
    }
    uint32_t faceCount() const override
    {
        return count;
    }
};

void testSelectors()
{
    Backend backend;
    Faces faces;
    ig::Context context(backend, &faces);
    ig::Harness harness(context);
    context.theme().borderRadius = 9.0f;
    context.theme().fontSize = 14.0f;
    int styles = 0, fonts = 0;
    bool pushed = false;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        if (pushed) c.pushFont(ig::FontId(3u));
        if (c.styleSelector("style", 250.0f)) ++styles;
        if (c.fontSelector("font", 250.0f)) ++fonts;
        if (pushed) c.popFont();
        c.endWindow();
    };
    const auto click = [&](const char* wanted)
    {
        const ig::TextCommand* text = drawn(harness.frame(build), wanted);
        if (!text) return false;
        const float x = text->position.x + 2.0f, y = text->position.y + 2.0f;
        context.pushEvent(ig::Event::pointerMove(x, y));
        harness.frame(build);
        harness.click(x, y, build, ig::PointerButton::Left);
        harness.frame(build);
        harness.frame(build);
        return true;
    };

    check(click("Dark"), "the preview names the theme in use");
    check(click("Light"), "the presets are listed");
    const ig::Theme light = ig::makeTheme(ig::ThemePreset::Light);
    check(styles == 1 && context.theme().windowBackground == light.windowBackground,
            "a preset replaces the colours");
    check(context.theme().borderRadius == 9.0f && context.theme().fontSize == 14.0f,
            "the sizes are kept");
    check(drawn(harness.frame(build), "Light") != nullptr, "the preview follows");
    context.theme().textColor = ig::Color(1u, 2u, 3u, 255u);
    check(drawn(harness.frame(build), "Light") == nullptr, "an edited theme names no preset");

    check(click("Font 1, 14 px"), "the preview names the face in use");
    check(click("Font 2, 18 px"), "the faces are listed");
    check(fonts == 1 && context.theme().font == ig::FontId(2u) &&
                    context.theme().fontSize == 18.0f,
            "a face becomes the font at its own size");

    pushed = true;
    check(click("Font 2, 18 px"), "the base face is shown under a push");
    check(click("Font 1, 14 px"), "another face is chosen under a push");
    harness.frame(build);
    check(fonts == 2 && context.theme().font == ig::FontId(1u) &&
                    context.theme().fontSize == 14.0f,
            "the choice survives the pop");

    pushed = false;
    faces.count = 0u;
    check(drawn(harness.frame(build), "Font 1, 14 px") == nullptr, "no faces, no combo");
    faces.count = 1000u;
    harness.frame(build);
    check(fonts == 2, "a long list of faces is cut and tolerated");
}

bool equals(const ig::String& out, const char* wanted)
{
    const size_t length = strlen(wanted);
    if (out.size() == length && memcmp(out.data(), wanted, length) == 0) return true;
    printf("log was [%.*s]\n", static_cast<int>(out.size()), out.data());
    return false;
}

void testLog()
{
    Scene s;
    ig::String out, other;
    bool expanded = true, ticked = false;
    int mode = 0;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        c.label("before");
        if (mode == 1) c.logToString(out);
        if (mode == 2) c.logToClipboard();
        c.label("first");
        c.sameLine();
        c.label("beside");
        c.treeNode("node##id", expanded);
        c.indent();
        c.checkbox("leaf", ticked);
        c.unindent();
        c.unindent();
        c.logText("raw\n");
        if (mode != 0) c.logToString(other);
        c.label("after");
        if (mode != 3) c.logFinish();
        c.label("outside");
        c.endWindow();
    };

    s.frame(build);
    check(out.empty() && !s.context.isLogging(), "nothing is logged unasked");
    mode = 1;
    s.frame(build);
    check(equals(out, "first beside\nnode\n    leafraw\nafter\n"), "lines and indentation");
    check(other.empty() && !s.context.isLogging(), "a second log is ignored while one is open");
    out.clear();
    mode = 2;
    s.frame(build);
    check(strcmp(s.backend.clipboard, "first beside\nnode\n    leafraw\nafter\n") == 0,
            "the log reaches the clipboard");
    s.frame(build);
    check(strcmp(s.backend.clipboard, "first beside\nnode\n    leafraw\nafter\n") == 0,
            "the clipboard log starts empty again");

    // Off screen items are logged too.
    ig::String all;
    int clicks = 0;
    const auto tall = [&](ig::Context& c)
    {
        if (!c.beginWindow("tall", ig::Rect(0.0f, 0.0f, 300.0f, 120.0f))) return;
        c.logToString(all);
        for (int i = 0; i < 30; ++i)
        {
            c.pushId(static_cast<uint64_t>(i));
            if (c.button(i == 29 ? "last" : "row")) ++clicks;
            c.popId();
        }
        c.endWindow();
    };
    Scene t;
    t.frame(tall);
    check(all.size() > 5u && memcmp(all.data() + all.size() - 5u, "last\n", 5u) == 0,
            "a button scrolled out of view is logged, and endFrame closes the log");
    check(!t.context.isLogging(), "no log survives the frame");
    t.context.logText("nothing");
    t.context.logFinish();
    check(clicks == 0, "logging presses nothing");

    // With room in the string and no log open, frames do not allocate.
    mode = 2;
    for (int i = 0; i < 4; ++i) s.frame(build);
    const unsigned long long allocations = gAllocs;
    for (int i = 0; i < 4; ++i) s.frame(build);
    check(gAllocs == allocations, "a clipboard log does not allocate every frame");
}

void testSelectionStorage()
{
    typedef ig::Context::SelectionRequest Request;
    ig::SelectionStorage storage;
    const auto idAt = [](int index) { return static_cast<uint64_t>(100 + index); };
    Request requests[2];
    requests[0].first = -5;
    requests[0].last = 2;
    requests[0].selected = true;
    requests[1].first = 1;
    requests[1].last = 1;
    storage.apply(ig::Span<const Request>(requests, 2u), 5, idAt);
    check(storage.size() == 2u && storage.contains(100u) && storage.contains(102u) &&
                    !storage.contains(101u),
            "requests apply in order and are clamped");
    check(storage.focusAfterDeletion(5, 1, idAt) == 1, "a focused item that stays keeps it");
    check(storage.focusAfterDeletion(5, 2, idAt) == 3, "the next item that stays");
    storage.set(103u, true);
    storage.set(104u, true);
    check(storage.focusAfterDeletion(5, 3, idAt) == 1, "else the previous one");
    check(storage.focusAfterDeletion(5, 99, idAt) == 1 &&
                    storage.focusAfterDeletion(5, -3, idAt) == 1,
            "a bad focus index starts from the top");
    check(storage.focusAfterDeletion(0, 0, idAt) == -1, "an empty list");

    Request clear;
    clear.last = 1000;
    storage.set(7u, true);
    storage.apply(ig::Span<const Request>(&clear, 1u), 5, idAt);
    check(storage.empty(), "deselecting everything forgets hidden ids too");
    clear.selected = true;
    storage.apply(ig::Span<const Request>(&clear, 1u), 3);
    check(storage.size() == 3u && storage.focusAfterDeletion(3, 1) == -1, "ids by index");
    storage.apply(ig::Span<const Request>(&clear, 1u), 0);
    storage.apply(ig::Span<const Request>(&clear, 1u), -4);
    check(storage.size() == 3u, "no items, no change");

    // With a real block, and the focus put back after a deletion.
    Scene s;
    ig::SelectionStorage chosen;
    ct::Vector<int> items;
    for (int i = 0; i < 6; ++i) items.push_back(i);
    static const char* const names[] = {"i0", "i1", "i2", "i3", "i4", "i5"};
    int focusId = -1, focused = -1;
    const auto list = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        const int count = static_cast<int>(items.size());
        c.beginMultiSelect("list", count);
        for (int i = 0; i < count; ++i)
        {
            const int id = items[static_cast<size_t>(i)];
            if (id == focusId)
            {
                c.setKeyboardFocusHere();
                focusId = -1;
            }
            c.selectable(names[id], chosen.contains(static_cast<uint64_t>(id)));
            if (c.isItemFocused()) focused = i;
        }
        c.endMultiSelect();
        chosen.apply(c.multiSelectRequests(), count,
                [&](int index) { return items[static_cast<size_t>(index)]; });
        c.endWindow();
    };
    check(clickText(s, "i2", list), "the item is there");
    check(chosen.size() == 1u && chosen.contains(2u) && focused == 2, "a click selects by id");
    const auto itemId = [&](int index) { return items[static_cast<size_t>(index)]; };
    const int next = chosen.focusAfterDeletion(6, focused, itemId);
    check(next == 3, "the item after the deleted one");
    focusId = items[static_cast<size_t>(next)];
    items.erase(items.begin() + 2);
    chosen.clear();
    s.frame(list);
    s.frame(list);
    check(focused == 2 && items[2] == 3, "the focus lands on it");
}

// Two blocks over the same bools share the owner: the second must not take, in the frame
// of the press, a click meant for an item further down.
void testSharedSelectionLeavesClicks()
{
    Scene s;
    bool shared[2] = {};
    bool clicked = false;
    const auto page = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        const ig::Span<bool> items(shared, 2u);
        c.beginMultiSelect(items, ig::Context::MultiSelectFlags::BoxSelect);
        c.selectable("a0", shared[0]);
        c.selectable("a1", shared[1]);
        c.endMultiSelect();
        c.beginMultiSelect(items, ig::Context::MultiSelectFlags::SingleSelect);
        c.selectable("b0", shared[0]);
        c.selectable("b1", shared[1]);
        c.endMultiSelect();
        if (c.button("below")) clicked = true;
        c.endWindow();
    };
    check(clickText(s, "below", page) && clicked, "an item below gets its click");
    check(clickText(s, "b1", page) && shared[1] && !shared[0], "the second block selects");
}

int main()
{
    testReference();
    testNoAlphaBar();
    testInputHsv();
    testRows();
    testOptionsMenu();
    testSpeedTweaks();
    testSelectors();
    testLog();
    testSelectionStorage();
    testSharedSelectionLeavesClicks();
    if (gFailures == 0) printf("all colour and tools checks passed\n");
    return gFailures == 0 ? 0 : 1;
}
