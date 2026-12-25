// Text selection (pointer, keys, clipboard), captured keys, stepped and vector
// inputs, colour rows, button repeat and frame statistics.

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

using ig::KeyCode;
using Flags = ig::Context::InputTextFlags;

const float FieldX = 20.0f;
const float FieldY = 40.0f;

struct ClipboardBackend : ig::TestBackend
{
    ig::String clipboard;

    ig::String clipboardText() override
    {
        return clipboard;
    }
    bool setClipboardText(ig::StringView text) override
    {
        clipboard = ig::String(text);
        return true;
    }
};

struct Scene
{
    ClipboardBackend backend;
    ig::Context context;
    ig::Harness harness;
    ig::String text;
    unsigned flags = 0u;
    float width = 300.0f;
    bool multiline = false;
    bool returned = false;
    ig::Rect rect;

    Scene()
            : backend(),
              context(backend),
              harness(context)
    {
    }

    void frame()
    {
        harness.frame(
                [this](ig::Context& c)
                {
                    if (c.beginWindow("W", ig::Rect(0.0f, 0.0f, 600.0f, 400.0f)))
                    {
                        returned = multiline ? c.inputTextMultiline("##t", text, width, 120.0f)
                                             : c.inputText("##t", text, width, flags);
                        rect = c.itemRect();
                    }
                    c.endWindow();
                });
    }

    // The test font is half the size wide per byte.
    float glyph() const
    {
        return context.theme().fontSize * 0.5f;
    }

    float xAt(int column) const
    {
        const float padding = multiline ? context.theme().textEditPadding
                                        : context.theme().windowPadding * 0.5f;
        return rect.x + padding + glyph() * static_cast<float>(column) + 1.0f;
    }

    float yAt(int line) const
    {
        if (!multiline) return rect.y + rect.height * 0.5f;
        return rect.y + context.theme().textEditPadding +
               context.theme().fontSize * (static_cast<float>(line) + 0.5f);
    }

    void press(int column, int line = 0)
    {
        context.pushEvent(ig::Event::pointerDown(ig::PointerButton::Left, xAt(column), yAt(line)));
        frame();
    }

    void move(int column, int line = 0)
    {
        context.pushEvent(ig::Event::pointerMove(xAt(column), yAt(line)));
        frame();
    }

    void release(int column, int line = 0)
    {
        context.pushEvent(ig::Event::pointerUp(ig::PointerButton::Left, xAt(column), yAt(line)));
        frame();
    }

    void key(KeyCode code, bool control = false, bool shift = false)
    {
        context.pushEvent(ig::Event::keyDown(code, control, shift));
        context.pushEvent(ig::Event::keyUp(code, control, shift));
        frame();
    }

    void type(const char* what)
    {
        context.pushEvent(ig::Event::textInput(what));
        frame();
    }

    bool is(const char* expected) const
    {
        return text == ig::String(expected);
    }
};

void test_click_places_the_caret()
{
    Scene s;
    s.text = "hello world";
    s.frame();
    s.press(5);
    s.release(5);
    check(s.context.inputTextCursor() == 5u, "a click puts the caret where it lands");
    s.type(",");
    check(s.is("hello, world"), "typing goes in at the clicked place");
}

void test_drag_selects_and_typing_replaces()
{
    Scene s;
    s.text = "hello world";
    s.frame();
    s.press(6);
    s.move(8);
    s.move(11);
    s.release(11);
    check(s.context.inputTextSelectionStart() == 6u && s.context.inputTextSelectionEnd() == 11u,
            "a drag selects");
    s.type("you");
    check(s.is("hello you"), "typing replaces the selection");
    s.key(KeyCode::Z, true);
    check(s.is("hello world"), "one undo brings it back");
    check(s.context.inputTextSelectionStart() == 6u && s.context.inputTextSelectionEnd() == 11u,
            "undo restores the selection");
}

void test_double_click_selects_a_word()
{
    Scene s;
    s.text = "one two_2 three";
    s.frame();
    s.press(6);
    s.release(6);
    s.press(6);
    s.release(6);
    check(s.context.inputTextSelectionStart() == 4u && s.context.inputTextSelectionEnd() == 9u,
            "a double click takes the word");
    s.key(KeyCode::Backspace);
    check(s.is("one  three"), "Backspace erases the selection");
}

void test_keyboard_selection_and_clipboard()
{
    Scene s;
    s.text = "alpha beta gamma";
    s.frame();
    s.press(0);
    s.release(0);
    s.key(KeyCode::Right, true, true);
    check(s.context.inputTextSelectionEnd() == 6u, "Ctrl+Shift+Right selects a word");
    s.key(KeyCode::X, true);
    check(s.is("beta gamma"), "Ctrl+X cuts the selection");
    check(s.backend.clipboardText() == ig::String("alpha "), "the cut text is in the clipboard");
    s.key(KeyCode::End);
    s.key(KeyCode::V, true);
    check(s.is("beta gammaalpha "), "Ctrl+V pastes at the caret");
    s.key(KeyCode::A, true);
    s.key(KeyCode::C, true);
    check(s.backend.clipboardText() == ig::String("beta gammaalpha "), "Ctrl+A, Ctrl+C");
    s.key(KeyCode::Left);
    check(s.context.inputTextCursor() == 0u && s.context.inputTextSelectionEnd() == 0u,
            "Left leaves the selection at its start");
    s.key(KeyCode::Delete, true);
    check(s.is("gammaalpha "), "Ctrl+Delete erases the next word");
    s.key(KeyCode::End);
    s.key(KeyCode::Backspace, true);
    check(s.is(""), "Ctrl+Backspace erases the word before");
}

void test_read_only_and_password()
{
    Scene s;
    s.flags = Flags::ReadOnly;
    s.text = "fixed text";
    s.frame();
    s.press(0);
    s.move(5);
    s.release(5);
    s.key(KeyCode::C, true);
    check(s.backend.clipboardText() == ig::String("fixed"), "a read-only field copies its selection");
    s.key(KeyCode::X, true);
    s.key(KeyCode::Backspace);
    s.type("no");
    check(s.is("fixed text"), "and is never changed");

    Scene p;
    p.flags = Flags::Password;
    p.text = "s\xC3\xA3o"; // three characters in four bytes
    p.backend.setClipboardText("before");
    p.frame();
    p.press(2);
    p.release(2);
    check(p.context.inputTextCursor() == 3u, "a dot is a character for the pointer");
    p.key(KeyCode::A, true);
    p.key(KeyCode::X, true);
    check(p.text.size() == 4u && p.backend.clipboardText() == ig::String("before"),
            "a password is not cut or copied");
}

void test_long_text_keeps_its_view()
{
    Scene s;
    s.width = 100.0f;
    s.text = "0123456789012345678901234567890123456789";
    s.frame();
    s.press(3);
    s.release(3);
    s.key(KeyCode::Home);
    s.press(4);
    s.release(4);
    check(s.context.inputTextCursor() == 4u, "after Home the start is what the pointer sees");
    s.press(2);
    s.release(2);
    check(s.context.inputTextCursor() == 2u, "a click does not move the view");
    s.key(KeyCode::End);
    check(s.context.inputTextCursor() == 40u, "End");
}

void test_select_all_on_focus_and_captured_keys()
{
    Scene s;
    s.flags = Flags::AutoSelectAll;
    s.text = "old";
    s.frame();
    s.press(1);
    s.release(1);
    s.type("new");
    check(s.is("new"), "AutoSelectAll: the first key replaces the text");

    // A console: Tab completes, Up brings the previous command.
    ig::TestBackend backend;
    ig::Context context(backend);
    ig::Harness harness(context);
    context.setKeyboardNavigation(true);
    ig::String line("sp");
    bool other = false;
    const auto build = [&](ig::Context& c)
    {
        if (c.beginWindow("Console", ig::Rect(0.0f, 0.0f, 400.0f, 300.0f)))
        {
            c.setKeyboardFocusHere();
            c.inputText("##cmd", line, 200.0f,
                    Flags::EnterReturnsTrue | Flags::CaptureTab | Flags::CaptureUpDown);
            if (c.isItemFocused() && c.isKeyPressed(KeyCode::Tab))
            {
                line = "spawn ";
                c.setInputTextSelection(line.size(), line.size());
            }
            if (c.isItemFocused() && c.isKeyPressed(KeyCode::Up))
            {
                line = "last command";
                c.setInputTextSelection(line.size(), line.size());
            }
            c.button("Other");
            other = other || c.isItemFocused();
        }
        c.endWindow();
    };
    harness.frame(build);
    context.pushEvent(ig::Event::keyDown(KeyCode::Tab));
    harness.frame(build);
    context.pushEvent(ig::Event::textInput("box"));
    harness.frame(build);
    check(line == ig::String("spawn box"), "Tab completes and typing goes on after it");
    context.pushEvent(ig::Event::keyDown(KeyCode::Up));
    harness.frame(build);
    harness.frame(build);
    check(line == ig::String("last command") && !other, "Up stays with the field");
}

void test_multiline_selection()
{
    Scene s;
    s.multiline = true;
    s.text = "first\nsecond\nthird";
    s.frame();
    s.press(2, 0);
    check(s.context.inputTextCursor() == 2u, "a click in the first line");
    s.move(3, 1);
    s.release(3, 1);
    check(s.context.inputTextSelectionStart() == 2u && s.context.inputTextSelectionEnd() == 9u,
            "a drag over two lines");
    s.key(KeyCode::Delete);
    check(s.is("fiond\nthird"), "Delete joins them");
    s.key(KeyCode::Down, false, true);
    check(s.context.inputTextSelectionEnd() == 8u, "Shift+Down extends to the next line");
    s.key(KeyCode::Home, true);
    check(s.context.inputTextCursor() == 0u, "Ctrl+Home goes to the start");
    s.key(KeyCode::End, true);
    check(s.context.inputTextCursor() == s.text.size(), "Ctrl+End goes to the end");
}

void test_multiline_wheel_leaves_the_caret()
{
    Scene s;
    s.multiline = true;
    for (int i = 0; i < 40; ++i) s.text.append("line\n", 5u);
    s.frame();
    s.press(0, 0);
    s.release(0, 0);
    s.key(KeyCode::Home, true);
    for (int i = 0; i < 5; ++i)
    {
        ig::Event wheel;
        wheel.type = ig::EventType::PointerWheel;
        wheel.wheelY = -1.0f;
        s.context.pushEvent(wheel);
        s.frame();
    }
    s.press(2, 0);
    s.release(2, 0);
    check(s.context.inputTextCursor() == 27u, "the wheel scrolls a focused field away from the caret");
}

template<typename Build>
void clickAt(ig::Harness& harness, const ig::Rect& r, Build build)
{
    harness.click(r.x + r.width * 0.5f, r.y + r.height * 0.5f, build);
}

void test_steps_and_vectors()
{
    ig::TestBackend backend;
    ig::Context context(backend);
    ig::Harness harness(context);
    int value = 5;
    const int step = 2;
    const int fast = 10;
    uint8_t bytes[3] = { 1u, 2u, 3u };
    ig::Rect field;
    ig::Rect row;
    const auto build = [&](ig::Context& c)
    {
        if (c.beginWindow("W", ig::Rect(0.0f, 0.0f, 600.0f, 400.0f)))
        {
            c.inputScalar("n", ig::Context::ScalarType::S32, &value, nullptr, 200.0f, 0u, &step,
                    &fast);
            field = c.itemRect();
            c.inputScalarN("v", ig::Context::ScalarType::U8, bytes, 3, nullptr, 300.0f);
            row = c.itemRect();
            c.dragScalarN("d", ig::Context::ScalarType::U8, bytes, 3, 1.0f, nullptr, nullptr,
                    nullptr, 300.0f);
            c.sliderScalarN("s", ig::Context::ScalarType::U8, bytes, 3, bytes, bytes + 2, nullptr,
                    300.0f);
        }
        c.endWindow();
    };
    harness.frame(build);
    check(fabsf(field.width - 200.0f) < 0.1f, "the buttons are part of the width");
    const ig::Rect plus(field.right() - field.height, field.y, field.height, field.height);
    const ig::Rect minus(plus.x - plus.width - context.theme().itemSpacing * 0.5f, plus.y,
            plus.width, plus.height);
    clickAt(harness, plus, build);
    check(value == 7, "+ adds the step");
    clickAt(harness, minus, build);
    clickAt(harness, minus, build);
    check(value == 3, "- takes it away");
    context.pushEvent(ig::Event::keyDown(KeyCode::Control));
    clickAt(harness, plus, build);
    context.pushEvent(ig::Event::keyUp(KeyCode::Control));
    check(value == 13, "Control uses the fast step");
    // The last field of the row holds the third byte.
    clickAt(harness, row, build);
    context.pushEvent(ig::Event::keyDown(KeyCode::A, true));
    harness.frame(build);
    context.pushEvent(ig::Event::textInput("77"));
    harness.frame(build);
    check(bytes[0] == 1u && bytes[1] == 2u && bytes[2] == 77u, "each field edits its own value");
}

void test_button_repeat()
{
    ig::TestBackend backend;
    ig::Context context(backend);
    ig::Rect rect;
    int clicks = 0;
    bool repeat = true;
    const auto frame = [&](float delta)
    {
        context.beginFrame(ig::FrameInfo(800.0f, 600.0f, 1.0f, delta));
        if (context.beginWindow("W", ig::Rect(0.0f, 0.0f, 300.0f, 200.0f)))
        {
            context.pushButtonRepeat(repeat);
            if (context.button("Hold")) ++clicks;
            rect = context.itemRect();
            context.popButtonRepeat();
        }
        context.endWindow();
        context.endFrame();
    };
    frame(0.01f);
    const float x = rect.x + 4.0f;
    const float y = rect.y + 4.0f;
    context.pushEvent(ig::Event::pointerDown(ig::PointerButton::Left, x, y));
    frame(0.01f);
    check(clicks == 1, "the press counts");
    for (int i = 0; i < 10; ++i) frame(0.02f);
    check(clicks == 1, "nothing more before the delay");
    for (int i = 0; i < 10; ++i) frame(0.06f);
    check(clicks >= 6, "held, it repeats");
    const int held = clicks;
    context.pushEvent(ig::Event::pointerUp(ig::PointerButton::Left, x, y));
    frame(0.01f);
    check(clicks == held, "the release is not a click");
    repeat = false;
    context.pushEvent(ig::Event::pointerDown(ig::PointerButton::Left, x, y));
    frame(0.01f);
    check(clicks == held, "without repeat the press is not a click");
    context.pushEvent(ig::Event::pointerUp(ig::PointerButton::Left, x, y));
    frame(0.01f);
    check(clicks == held + 1, "the release is");
}

void test_colour_row()
{
    ig::TestBackend backend;
    ig::Context context(backend);
    ig::Harness harness(context);
    float colour[4] = { 1.0f, 0.5f, 0.0f, 1.0f };
    float light[3] = { 4.0f, 2.0f, 1.0f };
    ig::Rect swatch;
    ig::Rect lightSwatch;
    bool changed = false;
    const auto build = [&](ig::Context& c)
    {
        if (c.beginWindow("W", ig::Rect(0.0f, 0.0f, 600.0f, 500.0f)))
        {
            changed = c.colorEdit4("Tint", colour, 300.0f) || changed;
            swatch = c.itemRect();
            c.colorEdit3("Light", light, 300.0f, ig::Context::ColorEditFlags::Hdr);
            lightSwatch = c.itemRect();
        }
        c.endWindow();
    };
    for (int i = 0; i < 3; ++i) harness.frame(build);
    check(!changed && colour[1] == 0.5f, "drawing it changes nothing");
    const float half = context.theme().widgetHeight * 0.5f;
    harness.click(swatch.x + half, swatch.y + half, build);
    harness.frame(build);
    check(context.isPopupOpen("", ig::Context::PopupFlags::AnyPopupId), "the swatch opens the picker");
    // Somewhere inside the saturation square of the picker.
    harness.click(swatch.x + 60.0f, swatch.y + half * 2.0f + 90.0f, build);
    check(changed && colour[1] != 0.5f && colour[3] == 1.0f, "the picker writes the channels");
    check(light[0] == 4.0f && light[1] == 2.0f, "a bright colour is left alone");
}

void test_box_select()
{
    ig::TestBackend backend;
    ig::Context context(backend);
    ig::Harness harness(context);
    bool selected[4] = { true, false, false, false };
    ig::Rect tiles[4];
    ig::Rect after;
    bool pressed = false;
    const auto build = [&](ig::Context& c)
    {
        if (c.beginWindow("W", ig::Rect(0.0f, 0.0f, 500.0f, 400.0f)))
        {
            if (c.beginMultiSelect(ig::Span<bool>(selected),
                        ig::Context::MultiSelectFlags::BoxSelect))
            {
                for (int i = 0; i < 4; ++i)
                {
                    c.pushId(static_cast<uint64_t>(i));
                    c.selectable("tile", false, 80.0f);
                    tiles[i] = c.itemRect();
                    c.popId();
                }
                c.endMultiSelect();
            }
            pressed = c.button("After") || pressed;
            after = c.itemRect();
        }
        c.endWindow();
    };
    harness.frame(build);
    harness.drag(300.0f, tiles[1].y + 2.0f, 40.0f, tiles[2].y + 5.0f, build, 4);
    check(!selected[0] && selected[1] && selected[2] && !selected[3],
            "the box selects what it touches and nothing else");
    context.pushEvent(ig::Event::pointerDown(ig::PointerButton::Left, 300.0f, tiles[3].y + 2.0f, true));
    harness.frame(build);
    context.pushEvent(ig::Event::pointerMove(60.0f, tiles[3].y + 6.0f));
    harness.frame(build);
    context.pushEvent(ig::Event::pointerUp(ig::PointerButton::Left, 60.0f, tiles[3].y + 6.0f, true));
    harness.frame(build);
    check(selected[1] && selected[2] && selected[3] && !selected[0], "with Control it adds");
    harness.click(after.x + 5.0f, after.y + 5.0f, build);
    check(pressed && selected[1], "a button below the list keeps its click");
    harness.click(300.0f, tiles[1].y + 2.0f, build);
    harness.frame(build);
    check(!selected[0] && !selected[1] && !selected[2] && !selected[3],
            "a click on nothing selects nothing");
}

// A long virtual list whose selection the application keeps: only requests come out.
void test_selection_requests()
{
    using Select = ig::Context::MultiSelectFlags;
    ig::TestBackend backend;
    ig::Context context(backend);
    ig::Harness harness(context);
    context.setKeyboardNavigation(true);
    static bool picked[1000];
    memset(picked, 0, sizeof(picked));
    ig::Rect rows[1000];
    int firstShown = 0;
    int requests = 0;
    unsigned flags = Select::BoxSelect;
    const auto build = [&](ig::Context& c)
    {
        if (c.beginWindow("W", ig::Rect(0.0f, 0.0f, 500.0f, 400.0f)))
        {
            int first = 0;
            int last = 0;
            if (c.beginVirtualList("rows", 1000, 20.0f, 200.0f, first, last))
            {
                firstShown = first;
                c.beginMultiSelect("sel", 1000, flags);
                for (int i = first; i < last; ++i)
                {
                    c.pushId(static_cast<uint64_t>(i));
                    ig::Rect at = c.virtualListItemRect(i);
                    at.width = 80.0f;
                    c.selectable("row", picked[i], at);
                    rows[i] = c.itemRect();
                    c.popId();
                }
                c.endMultiSelect();
                const ig::Span<const ig::Context::SelectionRequest> asked = c.multiSelectRequests();
                requests = static_cast<int>(asked.size());
                for (int r = 0; r < requests; ++r)
                    for (int i = asked[r].first; i <= asked[r].last; ++i) picked[i] = asked[r].selected;
                c.endVirtualList();
            }
        }
        c.endWindow();
    };
    const auto count = [&]()
    {
        int n = 0;
        for (int i = 0; i < 1000; ++i) n += picked[i] ? 1 : 0;
        return n;
    };
    const auto click = [&](int row, bool control, bool shift)
    {
        const float x = rows[row].x + 5.0f;
        const float y = rows[row].y + 10.0f;
        context.pushEvent(ig::Event::pointerDown(ig::PointerButton::Left, x, y, control, shift));
        harness.frame(build);
        context.pushEvent(ig::Event::pointerUp(ig::PointerButton::Left, x, y, control, shift));
        harness.frame(build);
    };
    const auto key = [&](KeyCode code, bool control, bool shift)
    {
        context.pushEvent(ig::Event::keyDown(code, control, shift));
        harness.frame(build);
        context.pushEvent(ig::Event::keyUp(code));
        harness.frame(build);
        harness.frame(build);
    };
    harness.frame(build);
    harness.frame(build);
    click(2, false, false);
    check(count() == 1 && picked[2] && requests == 2, "a click asks to clear and to select one");
    harness.frame(build);
    check(requests == 0, "nothing is asked when nothing happens");
    click(5, false, true);
    check(count() == 4 && picked[2] && picked[5], "shift asks for the range");
    click(3, true, false);
    check(count() == 3 && !picked[3], "control asks for one off");
    click(5, true, true);
    check(count() == 1 && picked[2], "control and shift copy the state of the first");

    click(2, false, false);
    key(KeyCode::Down, false, false);
    check(count() == 1 && picked[3], "an arrow selects where it goes");
    key(KeyCode::Down, false, true);
    key(KeyCode::Down, false, true);
    check(count() == 3 && picked[3] && picked[5], "with shift it extends");
    key(KeyCode::Up, false, true);
    check(count() == 2 && picked[4] && !picked[5], "and takes back");
    key(KeyCode::Down, true, false);
    check(count() == 2 && !picked[5], "with control it only moves");
    key(KeyCode::Space, true, false);
    check(count() == 3 && picked[5], "control and space toggle it");
    key(KeyCode::Enter, false, false);
    check(count() == 1 && picked[5], "enter selects it alone");
    for (int i = 0; i < 30; ++i) key(KeyCode::Down, false, false);
    check(count() == 1 && picked[35] && firstShown > 20, "the list follows the arrows down");
    for (int i = 0; i < 33; ++i) key(KeyCode::Up, false, false);
    check(count() == 1 && picked[2] && firstShown <= 2, "and up, past the first row shown");
    flags = Select::BoxSelect | Select::NoAutoSelect;
    key(KeyCode::Down, false, false);
    check(count() == 1 && picked[2], "NoAutoSelect leaves the selection");
    flags = Select::BoxSelect;
    for (int i = 0; i < 5; ++i) key(KeyCode::Up, false, false);
    check(count() == 1 && picked[0] && firstShown == 0, "back at the top");
    key(KeyCode::A, true, false);
    check(count() == 1000, "control A asks for all");

    // The box, over empty space at the right of the rows
    click(0, false, false);
    const float top = rows[1].y + 5.0f;
    context.pushEvent(ig::Event::pointerDown(ig::PointerButton::Left, 300.0f, top));
    harness.frame(build);
    context.pushEvent(ig::Event::pointerMove(30.0f, rows[3].y + 5.0f));
    harness.frame(build);
    harness.frame(build);
    check(count() == 3 && picked[1] && picked[3], "the box asks for what it touches");
    context.pushEvent(ig::Event::pointerMove(30.0f, rows[2].y + 5.0f));
    harness.frame(build);
    check(count() == 2 && !picked[3], "and gives back what it leaves");
    context.pushEvent(ig::Event::pointerMove(30.0f, rows[0].y + 260.0f));
    for (int i = 0; i < 20; ++i) harness.frame(build);
    const int bottom = firstShown;
    check(bottom > 3 && picked[1] && !picked[0] && count() > 12, "dragged past the edge it goes on");
    bool whole = true;
    for (int i = 1; i <= bottom; ++i) whole = whole && picked[i];
    check(whole, "with no row left out");
    context.pushEvent(ig::Event::pointerUp(ig::PointerButton::Left, 30.0f, 300.0f));
    harness.frame(build);
    const int kept = count();
    harness.frame(build);
    check(count() == kept && requests == 0, "and stays when released");
}

// Two lists side by side: each keeps where its ranges start, and the keys are for one.
void test_two_selections()
{
    ig::TestBackend backend;
    ig::Context context(backend);
    ig::Harness harness(context);
    bool a[4] = {};
    bool b[4] = {};
    ig::Rect rows[2][4];
    const auto build = [&](ig::Context& c)
    {
        if (c.beginWindow("W", ig::Rect(0.0f, 0.0f, 500.0f, 400.0f)))
            for (int list = 0; list < 2; ++list)
            {
                c.beginMultiSelect(ig::Span<bool>(list == 0 ? a : b));
                for (int i = 0; i < 4; ++i)
                {
                    c.pushId(static_cast<uint64_t>(list * 10 + i));
                    c.selectable("row", false, 80.0f);
                    rows[list][i] = c.itemRect();
                    c.popId();
                }
                c.endMultiSelect();
            }
        c.endWindow();
    };
    const auto click = [&](const ig::Rect& row, bool shift)
    {
        context.pushEvent(ig::Event::pointerDown(ig::PointerButton::Left, row.x + 5.0f, row.y + 5.0f, false, shift));
        harness.frame(build);
        context.pushEvent(ig::Event::pointerUp(ig::PointerButton::Left, row.x + 5.0f, row.y + 5.0f, false, shift));
        harness.frame(build);
    };
    harness.frame(build);
    click(rows[0][0], false);
    click(rows[0][2], true);
    check(a[0] && a[1] && a[2] && !a[3], "a range works with another list in the window");
    context.pushEvent(ig::Event::keyDown(KeyCode::A, true));
    harness.frame(build);
    check(a[3] && !b[0], "control A is for the list used last");
}

// The corner of the box stays on the content of a window that scrolls.
void test_box_scrolls_with_window()
{
    ig::TestBackend backend;
    ig::Context context(backend);
    ig::Harness harness(context);
    static bool selected[60];
    memset(selected, 0, sizeof(selected));
    ig::Rect rows[60];
    const auto build = [&](ig::Context& c)
    {
        ig::Context::WindowOptions options;
        options.scroll = true;
        if (c.beginWindow("W", ig::Rect(0.0f, 0.0f, 400.0f, 200.0f), options))
        {
            c.beginMultiSelect(ig::Span<bool>(selected), ig::Context::MultiSelectFlags::BoxSelect);
            for (int i = 0; i < 60; ++i)
            {
                c.pushId(static_cast<uint64_t>(i));
                c.selectable("row", false, 80.0f);
                rows[i] = c.itemRect();
                c.popId();
            }
            c.endMultiSelect();
        }
        c.endWindow();
    };
    harness.frame(build);
    harness.frame(build);
    const float start = rows[1].y;
    context.pushEvent(ig::Event::pointerDown(ig::PointerButton::Left, 200.0f, rows[1].y + 5.0f));
    harness.frame(build);
    context.pushEvent(ig::Event::pointerMove(30.0f, 300.0f));
    for (int i = 0; i < 12; ++i) harness.frame(build);
    check(rows[1].y < start - 100.0f, "the window scrolled under the box");
    check(!selected[0] && selected[1] && selected[2] && selected[5], "and its first corner went along");
}

// Tabs wider than the bar: arrows and wheel scroll them, what is outside the strip takes no click, and the
// selected tab comes into view.
void test_tabs_scroll()
{
    ig::TestBackend backend;
    ig::Context context(backend);
    ig::Harness harness(context);
    const int Count = 12;
    ig::Rect tabs[Count];
    ig::Rect add;
    ig::Rect middle;
    int count = Count;
    int open = -1;
    int force = -1;
    int added = 0;
    bool withButton = false;
    unsigned flags = 0u;
    const auto build = [&](ig::Context& c)
    {
        if (c.beginWindow("W", ig::Rect(0.0f, 0.0f, 400.0f, 200.0f)))
        {
            if (c.beginTabBar("bar", flags))
            {
                if (c.tabItemButton("+", ig::Context::TabItemFlags::Trailing)) ++added;
                add = c.itemRect();
                for (int i = 0; i < count; ++i)
                {
                    char name[32];
                    snprintf(name, sizeof(name), "document %d", i);
                    const bool shown = c.beginTabItem(name, nullptr,
                            i == force ? ig::Context::TabItemFlags::SetSelected : ig::Context::TabItemFlags::None);
                    tabs[i] = c.itemRect();
                    if (shown)
                    {
                        open = i;
                        c.endTabItem();
                    }
                }
                if (withButton)
                {
                    c.tabItemButton("more");
                    middle = c.itemRect();
                }
                c.endTabBar();
            }
        }
        c.endWindow();
        force = -1;
    };
    const auto click = [&](float x, float y)
    {
        context.pushEvent(ig::Event::pointerMove(x, y));
        harness.frame(build);
        context.pushEvent(ig::Event::pointerDown(ig::PointerButton::Left, x, y));
        harness.frame(build);
        context.pushEvent(ig::Event::pointerUp(ig::PointerButton::Left, x, y));
        harness.frame(build);
        harness.frame(build);
        harness.frame(build);
    };
    for (int i = 0; i < 3; ++i) harness.frame(build);
    const float left = tabs[0].x;
    const float y = tabs[0].y + tabs[0].height * 0.5f;
    check(open == 0 && tabs[Count - 1].x > add.x, "the last tabs do not fit");

    force = Count - 1;
    for (int i = 0; i < 4; ++i) harness.frame(build);
    check(open == Count - 1 && tabs[Count - 1].right() <= add.x && tabs[Count - 1].x > left, "a selected tab comes into view");
    check(tabs[0].right() < left, "and the first ones leave");

    const float arrows = tabs[Count - 1].right();
    const float arrow = (add.x - arrows) * 0.5f;
    check(arrow > 4.0f, "there is room for two arrows");
    const float before = tabs[0].x;
    click(arrows + arrow * 1.5f, y);
    check(tabs[0].x == before && open == Count - 1, "at the end the right arrow does nothing");
    click(arrows + arrow * 0.5f, y);
    check(tabs[0].x > before && open == Count - 1, "the left arrow scrolls and selects nothing");

    context.pushEvent(ig::Event::pointerMove(left + 20.0f, y));
    for (int i = 0; i < 40; ++i)
    {
        ig::Event wheel;
        wheel.type = ig::EventType::PointerWheel;
        wheel.wheelY = 1.0f;
        context.pushEvent(wheel);
        harness.frame(build);
    }
    harness.frame(build);
    harness.frame(build);
    check(tabs[0].x == left, "the wheel goes back to the first one, and no further");

    click(add.x + add.width * 0.5f, y);
    check(added == 1 && open == Count - 1, "a tab under the button at the end is not clicked");

    withButton = true;
    count = 2;
    for (int i = 0; i < 4; ++i) harness.frame(build);
    check(tabs[0].x == left && open == 0, "tabs that fit do not scroll");
    check(fabsf(middle.x - tabs[1].right()) < 0.5f, "a button between the ends goes after the tabs");
    click(middle.x + middle.width * 0.5f, y);
    check(open == 0, "and is not a tab");
    count = 0;
    for (int i = 0; i < 3; ++i) harness.frame(build);
    count = Count;
    flags = ig::Context::TabBarFlags::Fitting;
    for (int i = 0; i < 4; ++i) harness.frame(build);
    check(open == 0 && middle.right() <= add.x + 0.5f, "with Fitting everything fits, the button too");
}

void test_multi_list_box()
{
    ig::TestBackend backend;
    ig::Context context(backend);
    ig::Harness harness(context);
    const ig::StringView names[] = { "a", "b", "c", "d", "e", "f", "g", "h" };
    bool selected[8] = {};
    ig::Rect box;
    int changes = 0;
    const auto build = [&](ig::Context& c)
    {
        if (c.beginWindow("W", ig::Rect(0.0f, 0.0f, 500.0f, 400.0f)))
        {
            if (c.listBox("list", ig::Span<bool>(selected), ig::Span<const ig::StringView>(names), 120.0f, 4))
                ++changes;
            box = c.itemRect();
        }
        c.endWindow();
    };
    const auto count = [&]()
    {
        int n = 0;
        for (bool value: selected) n += value ? 1 : 0;
        return n;
    };
    const auto click = [&](int row, bool control, bool shift)
    {
        const float y = box.y + box.height * (static_cast<float>(row) + 0.5f) / 4.0f;
        context.pushEvent(ig::Event::pointerDown(ig::PointerButton::Left, box.x + 5.0f, y, control, shift));
        harness.frame(build);
        context.pushEvent(ig::Event::pointerUp(ig::PointerButton::Left, box.x + 5.0f, y, control, shift));
        harness.frame(build);
    };
    const auto key = [&](KeyCode code, bool control, bool shift)
    {
        context.pushEvent(ig::Event::keyDown(code, control, shift));
        harness.frame(build);
    };
    harness.frame(build);
    click(1, false, false);
    check(count() == 1 && selected[1] && changes == 1, "a click in the list box selects one");
    click(1, false, false);
    check(changes == 1, "the same click again changes nothing");
    click(3, true, false);
    check(count() == 2 && selected[1] && selected[3], "control adds");
    click(1, false, true);
    check(count() == 3 && selected[2], "shift selects the range");
    key(KeyCode::Down, false, false);
    check(count() == 1 && selected[2], "an arrow moves the selection");
    key(KeyCode::End, false, true);
    check(count() == 6 && selected[7], "shift and End reach the last");
    key(KeyCode::Up, true, false);
    check(count() == 6, "control and an arrow only move");
    key(KeyCode::Space, true, false);
    check(count() == 5 && !selected[6], "control and space take one out");
    key(KeyCode::A, true, false);
    check(count() == 8, "control A selects all");
}

void test_row_wide_selectable()
{
    using Select = ig::Context::SelectableFlags;
    ig::TestBackend backend;
    ig::Context context(backend);
    ig::Harness harness(context);
    int row = 0;
    int button = 0;
    ig::Rect rowRect;
    ig::Rect buttonRect;
    const float weights[] = { 1.0f, 1.0f, 1.0f };
    const auto build = [&](ig::Context& c)
    {
        if (c.beginWindow("W", ig::Rect(0.0f, 0.0f, 600.0f, 300.0f)))
        {
            if (c.beginTable("t", ig::Span<const float>(weights)))
            {
                c.tableNextColumn();
                if (c.selectable("row", false, Select::SpanColumns | Select::AllowOverlap, 0.0f))
                    ++row;
                rowRect = c.itemRect();
                c.tableNextColumn();
                c.label("text");
                c.tableNextColumn();
                if (c.button("X")) ++button;
                buttonRect = c.itemRect();
                c.endTable();
            }
        }
        c.endWindow();
    };
    harness.frame(build);
    check(rowRect.width > 500.0f && buttonRect.x > rowRect.x + 300.0f, "the item is the whole row");
    harness.click(rowRect.x + rowRect.width * 0.5f, rowRect.y + 5.0f, build);
    check(row == 1 && button == 0, "a click over another cell is the row's");
    const float x = buttonRect.x + 4.0f;
    const float y = buttonRect.y + 4.0f;
    context.pushEvent(ig::Event::pointerMove(x, y));
    harness.frame(build);
    harness.frame(build);
    harness.click(x, y, build);
    check(row == 1 && button == 1, "a button in the row keeps its click");
}

void test_statistics_and_draw_list()
{
    ig::TestBackend backend;
    ig::Context context(backend);
    ig::Harness harness(context);
    bool open = true;
    const auto build = [&](ig::Context& c)
    {
        if (c.beginWindow("W", ig::Rect(400.0f, 0.0f, 300.0f, 300.0f)))
        {
            const ig::Rect clip = c.windowDrawClip();
            c.windowDrawList().addRectFilled(ig::Rect(clip.x + 10.0f, clip.y + 10.0f, 20.0f, 20.0f),
                    ig::Color(9, 8, 7, 255), clip);
            check(clip.x >= 400.0f && clip.right() <= 700.0f, "the clip is the window's");
        }
        c.endWindow();
        c.metricsWindow(&open);
    };
    const ig::DrawData& data = harness.frame(build);
    const ig::Context::FrameStats& stats = context.frameStats();
    check(stats.vertices == data.vertices.size() && stats.indices == data.indices.size() &&
                    stats.commands == data.commands.size() && stats.windows == 2u,
            "the statistics are the frame's");
    bool found = false;
    for (size_t i = 0; i < data.vertices.size(); ++i)
        found = found || data.vertices[i].color == ig::Color(9, 8, 7, 255);
    check(found, "the window's list is drawn");
    open = false;
    harness.frame(build);
    check(context.frameStats().windows == 1u, "a closed metrics window is not submitted");
}

} // namespace

int main()
{
    test_click_places_the_caret();
    test_drag_selects_and_typing_replaces();
    test_double_click_selects_a_word();
    test_keyboard_selection_and_clipboard();
    test_read_only_and_password();
    test_long_text_keeps_its_view();
    test_select_all_on_focus_and_captured_keys();
    test_multiline_selection();
    test_multiline_wheel_leaves_the_caret();
    test_steps_and_vectors();
    test_button_repeat();
    test_colour_row();
    test_box_select();
    test_selection_requests();
    test_two_selections();
    test_box_scrolls_with_window();
    test_tabs_scroll();
    test_multi_list_box();
    test_row_wide_selectable();
    test_statistics_and_draw_list();
    if (gFailures != 0)
    {
        printf("test_immediate_fields: %d failure(s)\n", gFailures);
        return 1;
    }
    printf("test_immediate_fields: all tests passed\n");
    return 0;
}
