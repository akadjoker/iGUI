// The text filter and its field, disabled menus of the bar, flags and format of the vertical and
// component sliders and drags, the flags of inputTextMultiline and the alignment of a selectable.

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

bool passes(const char* filter, const char* value)
{
    ig::TextFilter f;
    f.text = filter;
    return f.passes(value);
}

void testFilterTerms()
{
    check(passes("", "anything") && passes("", ""), "empty passes all");
    check(passes("  , ,\t,-, - ", "anything"), "blank terms are no terms");
    check(passes("abc", "xxAbCxx") && passes("ABC", "abc"), "case does not count");
    check(!passes("abc", "ab") && !passes("abc", ""), "a term longer than the value");
    check(passes("  one ,  two  ", "a two b"), "blanks trimmed, any term");
    check(!passes("one,two", "three"), "no term");
    check(passes("-one", "two") && !passes("-one", "the ONE"), "only exclusions");
    check(!passes("-one,-two", "two") && passes("-one,-two", "three"), "two exclusions");
    check(passes("a,-b", "a") && !passes("a,-b", "ab") && !passes("a,-b", "c"), "mixed");
    check(!passes("-b,a", "ab"), "the order does not matter");
    check(!passes("- b", "b"), "blank after the dash");
    check(passes("a b", "xa by") && !passes("a b", "ab"), "a blank inside a term counts");
    check(passes("x-y", "x-y") && !passes("x-y", "x"), "a dash inside a term counts");

    ig::TextFilter filter;
    filter.text = " Apple, -pie , banana";
    const char* bytes = "applepie";
    check(filter.passes(ig::StringView(bytes, 5u)), "a view that is not terminated");
    check(filter.passes(ig::StringView()) == false, "an empty view");
    bool right = true;
    const unsigned long long before = gAllocs;
    for (int i = 0; i < 100; ++i)
        right = right && filter.passes("green apple") && !filter.passes("apple pie");
    check(right && gAllocs == before, "passes does not allocate");
}

void testFilterField()
{
    Scene s;
    ig::TextFilter filter;
    bool changed = false;
    ig::Rect field;
    const auto build = [&](ig::Context& c)
    {
        c.beginWindow("w", kWindow);
        changed = c.inputTextFilter("filter", filter, 200.0f) || changed;
        field = c.itemRect();
        c.endWindow();
    };
    s.harness.frame(build);
    s.harness.frame(build);
    check(!changed && near(field.width, 200.0f), "drawn, not changed");
    s.harness.click(field.x + 10.0f, field.y + field.height * 0.5f, build);
    s.type("ab", build);
    check(changed && filter.text == "ab", "typing changes it");
    changed = false;
    s.harness.frame(build);
    check(!changed, "true only when it changed");
}

void testDisabledMenu()
{
    Scene s;
    bool enabled = false, open[3] = {};
    ig::Rect titles[3];
    const auto build = [&](ig::Context& c)
    {
        c.beginWindow("w", kWindow);
        if (c.beginMenuBar(ig::Rect(0.0f, 0.0f, 500.0f, 26.0f)))
        {
            const char* names[3] = { "File", "Edit", "View" };
            for (int i = 0; i < 3; ++i)
            {
                open[i] = c.beginMenu(names[i], i != 1 || enabled);
                if (open[i])
                {
                    c.menuItem("item");
                    c.endMenu();
                }
                else if (i == 1 && !enabled)
                    check(!c.isItemClicked() && !c.isItemHovered(), "no click or hover");
            }
            c.endMenuBar();
        }
        c.endWindow();
    };
    s.harness.frame(build);
    const ig::DrawData& data = s.harness.frame(build);
    const ig::TextCommand* file = drawn(data, "File");
    const ig::TextCommand* edit = drawn(data, "Edit");
    const ig::TextCommand* view = drawn(data, "View");
    check(file && edit && view, "titles drawn");
    if (!file || !edit || !view) return;
    check(edit->color == s.context.theme().menuItemDisabled &&
                    file->color == s.context.theme().menuItemText,
            "greyed");
    const ig::Vec2 at[3] = { ig::Vec2(file->position.x + 4.0f, file->position.y + 4.0f),
        ig::Vec2(edit->position.x + 4.0f, edit->position.y + 4.0f),
        ig::Vec2(view->position.x + 4.0f, view->position.y + 4.0f) };

    s.harness.click(at[1].x, at[1].y, build);
    s.harness.frame(build);
    check(!open[1], "the mouse does not open it");

    s.harness.click(at[0].x, at[0].y, build);
    s.harness.frame(build);
    check(open[0], "a neighbour opens");
    s.point(at[1].x, at[1].y, build);
    check(open[0] && !open[1], "hovering from a neighbour does not open it");

    s.key(ig::KeyCode::Right, build);
    s.harness.frame(build);
    check(open[2] && !open[1], "Right skips it");
    s.key(ig::KeyCode::Left, build);
    s.harness.frame(build);
    check(open[0] && !open[1], "Left skips it");

    s.key(ig::KeyCode::Escape, build);
    s.point(300.0f, 300.0f, build);
    enabled = true;
    s.harness.frame(build);
    s.harness.click(at[1].x, at[1].y, build);
    s.harness.frame(build);
    check(open[1], "enabled opens");
    enabled = false;
    s.harness.frame(build);
    s.harness.frame(build);
    check(!open[1], "disabled while open closes");
    enabled = true;
    s.harness.frame(build);
    check(!open[1], "and stays closed");
}

void testVerticalSliders()
{
    Scene s;
    float value = 1.0f, plain = 2.5f;
    int number = 3;
    unsigned flags = Flags::None;
    const char* format = nullptr;
    const char* intFormat = nullptr;
    float minimum = 1.0f;
    const auto build = [&](ig::Context& c)
    {
        c.beginWindow("w", kWindow);
        c.vSliderFloat("##v", value, minimum, 100.0f, ig::Rect(10.0f, 10.0f, 80.0f, 200.0f),
                flags, format);
        c.vSliderFloat("##p", plain, 0.0f, 10.0f, ig::Rect(100.0f, 10.0f, 80.0f, 200.0f));
        c.vSliderInt("##i", number, 0, 10, ig::Rect(190.0f, 10.0f, 80.0f, 200.0f), flags,
                intFormat);
        c.endWindow();
    };
    s.harness.frame(build);
    {
        const ig::DrawData& data = s.harness.frame(build);
        check(drawn(data, "1.000") && drawn(data, "2.500") && drawn(data, "3"), "default text");
    }
    format = "%.1f dB";
    intFormat = "%02d x";
    {
        const ig::DrawData& data = s.harness.frame(build);
        check(drawn(data, "1.0 dB") && drawn(data, "03 x") && drawn(data, "2.500"), "format");
    }
    format = "%s%n";
    intFormat = "%*d";
    {
        const ig::DrawData& data = s.harness.frame(build);
        check(drawn(data, "1") && drawn(data, "3"), "a bad format falls back");
    }
    format = intFormat = nullptr;

    // The rects are local to the content of the window.
    float originY = 0.0f;
    {
        const ig::DrawData& data = s.harness.frame(build);
        const ig::TextCommand* text = drawn(data, "1.000");
        if (text) originY = text->position.y - s.context.theme().padding - 10.0f;
    }
    const float middle = originY + 10.0f + 100.0f;
    const float x = s.context.theme().windowPadding + 50.0f;
    s.harness.click(x, middle, build);
    check(near(value, 50.5f), "linear middle");
    flags = Flags::Logarithmic;
    s.harness.click(x, middle, build);
    check(near(value, 10.0f), "logarithmic middle");
    minimum = 0.0f;
    s.harness.click(x, middle, build);
    check(near(value, 50.0f), "logarithmic needs a minimum above zero");
}

void testComponents()
{
    Scene s;
    float f[4] = { 1.0f, 2.0f, 3.0f, 4.0f };
    int n[4] = { 1, 2, 3, 4 };
    float d[4] = { 1.0f, 2.0f, 3.0f, 4.0f };
    int m[4] = { 1, 2, 3, 4 };
    unsigned flags = Flags::NoInput;
    bool formatted = true;
    ig::Rect last;
    const auto build = [&](ig::Context& c)
    {
        c.beginWindow("w", kWindow);
        const char* rf = formatted ? "%.1f m" : nullptr;
        const char* nf = formatted ? "%d px" : nullptr;
        c.sliderFloat2("a", f[0], f[1], 0.0f, 10.0f, 400.0f, flags, rf);
        last = c.itemRect();
        c.sliderFloat3("b", f[0], f[1], f[2], 0.0f, 10.0f, 400.0f, flags, rf);
        c.sliderFloat4("c", f[0], f[1], f[2], f[3], 0.0f, 10.0f, 400.0f, flags, rf);
        c.sliderInt2("d", n[0], n[1], 0, 10, 400.0f, flags, nf);
        c.sliderInt3("e", n[0], n[1], n[2], 0, 10, 400.0f, flags, nf);
        c.sliderInt4("g", n[0], n[1], n[2], n[3], 0, 10, 400.0f, flags, nf);
        c.dragFloat2("h", d[0], d[1], 0.0f, 10.0f, 0.1f, 400.0f, Flags::None, rf);
        c.dragFloat3("i", d[0], d[1], d[2], 0.0f, 10.0f, 0.1f, 400.0f, Flags::None, rf);
        c.dragFloat4("j", d[0], d[1], d[2], d[3], 0.0f, 10.0f, 0.1f, 400.0f, Flags::None, rf);
        c.dragInt2("k", m[0], m[1], 0, 10, 1, 400.0f, Flags::None, nf);
        c.dragInt3("l", m[0], m[1], m[2], 0, 10, 1, 400.0f, Flags::None, nf);
        c.dragInt4("o", m[0], m[1], m[2], m[3], 0, 10, 1, 400.0f, Flags::None, nf);
        c.endWindow();
    };
    s.harness.frame(build);
    {
        const ig::DrawData& data = s.harness.frame(build);
        check(drawn(data, "1.0 m") && drawn(data, "4.0 m"), "format on the drags");
        check(drawn(data, "1 px") && drawn(data, "4 px"), "format on the int drags");
    }
    // NoInput: the track takes the whole cell of the last component of sliderFloat2.
    s.harness.click(last.x + last.width - 1.0f, last.y + last.height * 0.5f, build);
    check(near(f[1], 10.0f), "NoInput gives the track the whole cell");

    flags = Flags::None;
    formatted = false;
    s.harness.frame(build);
    {
        const ig::DrawData& data = s.harness.frame(build);
        check(!drawn(data, "1.0 m") && !drawn(data, "1 px") && drawn(data, "10"),
                "without format as before");
    }
    formatted = true;
    s.harness.frame(build);
    {
        const ig::DrawData& data = s.harness.frame(build);
        check(drawn(data, "10.0 m") != nullptr, "format on the value field of the sliders");
    }

    // AllowOutOfRange reaches the component drags.
    Scene typed;
    float a = 1.0f, b = 2.0f;
    int p = 1, q = 2;
    unsigned range = Flags::None;
    ig::Rect second, fourth;
    const auto two = [&](ig::Context& c)
    {
        c.beginWindow("w", kWindow);
        c.dragFloat2("h", a, b, 0.0f, 10.0f, 0.1f, 400.0f, range);
        second = c.itemRect();
        c.dragInt2("k", p, q, 0, 10, 1, 400.0f, range);
        fourth = c.itemRect();
        c.endWindow();
    };
    const auto write = [&](const ig::Rect& r)
    {
        typed.harness.click(r.x + r.width * 0.5f, r.y + r.height * 0.5f, two);
        typed.key(ig::KeyCode::A, two, true);
        typed.type("25", two);
        typed.key(ig::KeyCode::Enter, two);
    };
    typed.harness.frame(two);
    typed.harness.frame(two);
    write(second);
    write(fourth);
    check(b == 10.0f && q == 10, "typed values are limited by default");
    range = Flags::AllowOutOfRange;
    write(second);
    write(fourth);
    check(b == 25.0f && q == 25, "AllowOutOfRange");
}

struct Area
{
    Scene s;
    ig::String value;
    unsigned flags = Input::None;
    bool follow = false;
    int edits = 0;
    ig::Rect rect = ig::Rect(10.0f, 10.0f, 300.0f, 120.0f);
    ig::Rect screen;

    void build(ig::Context& c)
    {
        c.beginWindow("w", kWindow);
        if (c.inputTextMultiline("text", value, rect, follow, flags)) ++edits;
        screen = c.itemRect();
        c.button("next");
        c.endWindow();
    }
    void frame()
    {
        s.harness.frame([&](ig::Context& c) { build(c); });
    }
    void focus()
    {
        frame();
        frame();
        s.harness.click(screen.x + 200.0f, screen.y + 100.0f, [&](ig::Context& c) { build(c); });
    }
    void key(ig::KeyCode code, bool control = false)
    {
        s.key(code, [&](ig::Context& c) { build(c); }, control);
    }
    void type(const char* text)
    {
        s.type(text, [&](ig::Context& c) { build(c); });
    }
};

void testMultiline()
{
    {
        Area a;
        a.value = "abc";
        a.focus();
        a.type("d");
        check(a.value == "abcd" && a.s.context.wantsTextInput(), "without flags it types");
    }
    {
        Area a;
        a.value = "one\ntwo";
        a.flags = Input::ReadOnly;
        a.focus();
        check(a.s.context.wantsKeyboard() && !a.s.context.wantsTextInput(), "no text input");
        a.type("x");
        a.key(ig::KeyCode::Enter);
        a.key(ig::KeyCode::Backspace);
        a.key(ig::KeyCode::Delete);
        a.s.backend.clipboard = "zz";
        a.key(ig::KeyCode::V, true);
        check(a.value == "one\ntwo" && a.edits == 0, "read only does not change");
        a.key(ig::KeyCode::A, true);
        a.key(ig::KeyCode::C, true);
        check(a.s.backend.clipboard == "one\ntwo", "read only copies");
        a.s.backend.clipboard = "";
        a.key(ig::KeyCode::X, true);
        check(a.value == "one\ntwo" && a.s.backend.clipboard == "one\ntwo", "cut only copies");
    }
    {
        Area a;
        a.flags = Input::CharsDecimal;
        a.focus();
        a.type("a1b");
        a.key(ig::KeyCode::Enter);
        a.s.backend.clipboard = "x 2\ny3";
        a.key(ig::KeyCode::V, true);
        check(a.value == "1\n2\n3", "decimal filter keeps the line breaks");
        a.flags = Input::CharsUppercase | Input::CharsNoBlank;
        a.value = "";
        a.type("a b\tc");
        a.key(ig::KeyCode::Enter);
        check(a.value == "ABC\n", "uppercase and no blank");
    }
    {
        Area a;
        a.flags = Input::AllowTabInput | Input::CharsNoBlank;
        a.focus();
        a.key(ig::KeyCode::Tab);
        a.type("q");
        check(a.value == "\tq", "Tab writes a tab and the focus stays");
        a.flags = Input::None;
        a.value = "";
        a.key(ig::KeyCode::Tab);
        a.type("q");
        check(a.value == "", "without the flag Tab leaves");
    }
    {
        Area a;
        a.value = "old\ntext";
        a.flags = Input::AutoSelectAll;
        a.focus();
        check(a.s.context.inputTextSelectionStart() == 0u &&
                        a.s.context.inputTextSelectionEnd() == a.value.size(),
                "everything selected on focus");
        a.type("new");
        check(a.value == "new", "typing replaces it");
        a.s.harness.click(a.screen.x + 200.0f, a.screen.y + 100.0f,
                [&](ig::Context& c) { a.build(c); });
        a.type("!");
        check(a.value == "new!", "a second click places the caret");
    }
    {
        Area a;
        a.value = "keep";
        a.flags = Input::EnterReturnsTrue | Input::Password;
        a.focus();
        a.type("s");
        check(a.edits == 0 && a.value == "keeps", "EnterReturnsTrue does not report typing");
        a.key(ig::KeyCode::Enter);
        check(a.edits == 0 && a.value == "keeps\n", "Enter is still a line");
        a.key(ig::KeyCode::Enter, true);
        check(a.edits == 1 && a.value == "keeps\n", "Ctrl+Enter confirms and breaks no line");
    }
    {
        Area a;
        a.flags = Input::ReadOnly;
        a.follow = true;
        for (int i = 0; i < 30; ++i) a.value += "line\n";
        a.value += "first";
        a.frame();
        a.frame();
        const auto top = [&](const char* text)
        {
            const ig::DrawData& data = a.s.harness.frame([&](ig::Context& c) { a.build(c); });
            const ig::TextCommand* command = drawn(data, text);
            return command ? command->position.y : 0.0f;
        };
        // Starting at the top it stays; taken to the end it follows.
        a.s.context.pushEvent(ig::Event::pointerMove(100.0f, 90.0f));
        a.frame();
        ig::Event wheel;
        wheel.type = ig::EventType::PointerWheel;
        wheel.wheelY = -100.0f;
        for (int i = 0; i < 40; ++i)
        {
            a.s.context.pushEvent(wheel);
            a.frame();
        }
        const float before = top(a.value.c_str());
        a.value += "\nmore";
        a.frame();
        check(top(a.value.c_str()) < before, "followTail with flags");
    }
    {
        // The layout form takes them too.
        Scene s;
        ig::String value = "fixed";
        ig::Rect field;
        const auto build = [&](ig::Context& c)
        {
            c.beginWindow("w", kWindow);
            c.inputTextMultiline("text", value, 200.0f, 80.0f, false, Input::ReadOnly);
            field = c.itemRect();
            c.endWindow();
        };
        s.harness.frame(build);
        s.harness.frame(build);
        s.harness.click(field.x + 100.0f, field.y + 40.0f, build);
        s.type("x", build);
        check(value == "fixed", "read only in the layout form");
    }
}

void testSelectableAlign()
{
    Scene s;
    const char* wide = "a text much wider than the item that holds it";
    ig::Rect item;
    int clicks = 0;
    const auto build = [&](ig::Context& c)
    {
        c.beginWindow("w", kWindow);
        if (c.selectable("abcd", false, 200.0f)) ++clicks;
        item = c.itemRect();
        c.selectable(wide, false, 100.0f);
        c.endWindow();
    };
    float left = 0.0f, width = 0.0f, wideLeft = 0.0f;
    const auto at = [&](float align, const char* what, float expected)
    {
        s.context.theme().selectableTextAlign = align;
        const ig::DrawData& data = s.harness.frame(build);
        const ig::TextCommand* text = drawn(data, "abcd");
        const ig::TextCommand* long_ = drawn(data, wide);
        check(text && near(text->position.x, left + expected), what);
        check(long_ && near(long_->position.x, wideLeft), "a wide text stays left");
    };
    s.harness.frame(build);
    {
        const ig::DrawData& data = s.harness.frame(build);
        const ig::TextCommand* text = drawn(data, "abcd");
        const ig::TextCommand* long_ = drawn(data, wide);
        check(text && long_, "drawn");
        if (!text || !long_) return;
        left = text->position.x;
        wideLeft = long_->position.x;
        check(near(left, item.x + s.context.theme().windowPadding * 0.5f), "left by default");
        width = item.width - s.context.theme().windowPadding -
                4.0f * s.context.theme().fontSize * 0.5f;
    }
    at(0.5f, "centre", width * 0.5f);
    at(1.0f, "right", width);
    at(7.0f, "clamped above", width);
    at(HUGE_VALF, "infinity", width);
    at(-1.0f, "clamped below", 0.0f);
    at(NAN, "NaN", 0.0f);
    s.context.theme().selectableTextAlign = 0.0f;
    const auto pushed = [&](ig::Context& c)
    {
        c.pushStyleVar(&ig::Theme::selectableTextAlign, 1.0f);
        build(c);
        c.popStyleVar();
    };
    const ig::DrawData& data = s.harness.frame(pushed);
    const ig::TextCommand* text = drawn(data, "abcd");
    check(text && near(text->position.x, left + width), "pushStyleVar");
    s.harness.click(item.x + 3.0f, item.y + 3.0f, build);
    check(clicks == 1, "the whole item still clicks");
}

} // namespace

int main()
{
    testFilterTerms();
    testFilterField();
    testDisabledMenu();
    testVerticalSliders();
    testComponents();
    testMultiline();
    testSelectableAlign();
    if (gFailures) printf("%d failures\n", gFailures);
    else printf("ok\n");
    return gFailures ? 1 : 0;
}
