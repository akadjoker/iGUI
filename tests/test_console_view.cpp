// The console of the immediate API: lines, limit, filter, selection, copy, history, completion.

#include "InteractionHarness.hpp"
#include "igui/ConsoleView.hpp"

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

bool same(ig::StringView text, const char* expected)
{
    const bool equal =
            text.size() == strlen(expected) && memcmp(text.data(), expected, text.size()) == 0;
    if (!equal) printf("  got <%.*s>\n", static_cast<int>(text.size()), text.data());
    return equal;
}

class ClipboardBackend : public ig::TestBackend
{
public:
    ig::String clipboard;
    bool setClipboardText(ig::StringView text) override
    {
        clipboard = ig::String(text.data(), text.size());
        return true;
    }
};

struct Scene
{
    ClipboardBackend backend;
    ig::Context context;
    ig::Harness harness;
    ig::ConsoleView console;
    bool sent = false;
    ig::Rect field;

    Scene()
            : backend(),
              context(backend),
              harness(context)
    {
    }

    void frame()
    {
        harness.frame([this](ig::Context& ui) { build(ui); });
    }
    void build(ig::Context& ui)
    {
        if (ui.beginWindow("w", ig::Rect(0.0f, 0.0f, 500.0f, 400.0f)))
        {
            sent = console.draw(ui, "console", 300.0f);
            field = ui.itemRect();
            ui.endWindow();
        }
    }
    void click(float x, float y, bool shift = false)
    {
        harness.queue(ig::Event::pointerMove(x, y));
        harness.queue(ig::Event::pointerDown(ig::PointerButton::Left, x, y, false, shift));
        frame();
        harness.queue(ig::Event::pointerUp(ig::PointerButton::Left, x, y, false, shift));
        frame();
    }
    void wheel(float lines)
    {
        ig::Event event;
        event.type = ig::EventType::PointerWheel;
        event.wheelY = lines;
        harness.queue(event);
    }
    void key(ig::KeyCode code, bool control = false)
    {
        harness.queue(ig::Event::keyDown(code, control));
        frame();
        const bool answer = sent;
        harness.queue(ig::Event::keyUp(code));
        frame();
        sent = answer;
    }
    void type(const char* text)
    {
        harness.queue(ig::Event::textInput(text));
        frame();
    }
    void focusField()
    {
        click(field.x + 30.0f, field.y + field.height * 0.5f);
    }
};

void testLines()
{
    ig::ConsoleView c;
    c.add("one\ntwo\n");
    c.add("");
    c.add("a\n\nb", ig::Color(1u, 2u, 3u, 255u));
    check(c.lineCount() == 6, "a line for each break");
    check(same(c.line(1), "two") && same(c.line(2), "") && same(c.line(5), "b"), "in order");
    check(c.line(-1).empty() && c.line(6).empty(), "no line, no text");
    c.setMaxLines(3);
    check(c.lineCount() == 3 && same(c.line(0), "a") && same(c.line(2), "b"), "the last ones stay");
    for (int i = 0; i < 10; ++i)
    {
        char text[8];
        snprintf(text, sizeof(text), "%d", i);
        c.add(text);
    }
    check(c.lineCount() == 3 && same(c.line(0), "7") && same(c.line(2), "9"), "the oldest go");
    c.setMaxLines(5);
    c.add("x");
    c.add("y");
    c.add("z");
    check(c.lineCount() == 5 && same(c.line(0), "8") && same(c.line(4), "z"), "a larger limit");
    c.setMaxLines(-4);
    check(c.lineCount() == 1 && same(c.line(0), "z"), "one line at the least");
    c.clear();
    check(c.lineCount() == 0 && c.copyText().empty(), "clear");
    c.add("new");
    check(same(c.line(0), "new"), "and on");
}

void testFilterAndCopy()
{
    Scene s;
    s.console.add("load map");
    s.console.add("error: no map", ig::ConsoleView::Level::Error);
    s.console.add("load sound");
    s.frame();
    check(same(s.console.copyText(), "load map\nerror: no map\nload sound\n"), "copies every line");
    s.console.filter.text = "load";
    s.frame();
    check(same(s.console.copyText(), "load map\nload sound\n"), "or those the filter shows");
    s.console.add("unload");
    s.console.add("other");
    s.frame();
    check(same(s.console.copyText(), "load map\nload sound\nunload\n"), "with the new ones");
    s.console.setMaxLines(3);
    s.frame();
    s.frame();
    check(same(s.console.copyText(), "load sound\nunload\n"), "without the old ones");
}

void testSelection()
{
    Scene s;
    s.console.input = false;
    s.console.toolbar = false;
    for (int i = 0; i < 6; ++i)
    {
        char text[8];
        snprintf(text, sizeof(text), "n%d", i);
        s.console.add(text);
    }
    s.frame();
    s.frame();
    const float row = s.context.textMetrics("Xg", 0.0f).height + 3.0f;
    const float top = s.field.y + 6.0f;
    s.click(60.0f, top + row * 1.5f);
    const ig::String one = s.console.copyText();
    check(one.size() == 3u, "a click selects one line");
    s.click(60.0f, top + row * 3.5f, true);
    const ig::String three = s.console.copyText();
    check(three.size() == 9u && memcmp(three.data(), one.data(), 3u) == 0, "Shift takes the range");
    s.key(ig::KeyCode::C, true);
    check(s.backend.clipboard == three, "Ctrl+C copies it");
    s.click(60.0f, top + row * 0.5f);
    check(same(s.console.copyText(), "n0\n"), "a click alone starts again");
}

void testCommands()
{
    Scene s;
    int calls = 0;
    ig::String got;
    struct Told
    {
        int* calls;
        ig::String* got;
    } told = { &calls, &got };
    s.console.setCommandHandler(
            [](ig::ConsoleView& console, ig::StringView command, void* user)
            {
                Told& t = *static_cast<Told*>(user);
                ++*t.calls;
                *t.got = ig::String(command.data(), command.size());
                console.add("done");
            },
            &told);
    s.frame();
    s.focusField();
    s.type("first");
    s.key(ig::KeyCode::Enter);
    check(s.sent && calls == 1 && same(got, "first"), "Enter sends the command");
    check(s.console.lineCount() == 2 && same(s.console.line(0), "> first") &&
                    same(s.console.line(1), "done"),
            "the command and its answer are lines");
    s.key(ig::KeyCode::Enter);
    check(!s.sent && calls == 1, "nothing written, nothing sent");
    s.type("second");
    s.key(ig::KeyCode::Enter);
    check(calls == 2 && same(s.console.lastCommand(), "second"), "the field keeps the focus");
    s.type("dra");
    s.key(ig::KeyCode::Up);
    s.key(ig::KeyCode::Up);
    s.key(ig::KeyCode::Up);
    s.key(ig::KeyCode::Enter);
    check(same(got, "first"), "Up goes back in the history");
    s.type("draft");
    s.key(ig::KeyCode::Up);
    s.key(ig::KeyCode::Down);
    s.key(ig::KeyCode::Enter);
    check(same(got, "draft"), "Down comes back to what was being written");
}

void testCompletion()
{
    Scene s;
    const ig::StringView words[] = { "help", "map_load", "map_list", "quit" };
    s.console.setCompletions(ig::Span<const ig::StringView>(words, 4u));
    s.frame();
    s.focusField();
    s.type("he");
    s.key(ig::KeyCode::Tab);
    s.type("ma");
    s.key(ig::KeyCode::Tab);
    const int before = s.console.lineCount();
    s.key(ig::KeyCode::Tab);
    check(s.console.lineCount() == before + 1 &&
                    same(s.console.line(before), "map_load  map_list"),
            "several words are listed");
    s.type("o");
    s.key(ig::KeyCode::Tab);
    s.key(ig::KeyCode::Enter);
    check(same(s.console.lastCommand(), "help map_load "), "Tab completes the word at the caret");
}

void testFollow()
{
    Scene s;
    for (int i = 0; i < 200; ++i) s.console.add("line");
    for (int i = 0; i < 4; ++i) s.frame();
    const auto shows = [&]()
    {
        const ig::DrawData& data = s.harness.frame([&](ig::Context& ui) { s.build(ui); });
        bool found = false;
        for (size_t i = 0u; i < data.commands.size(); ++i)
        {
            const ig::DrawCommand& command = data.commands[i];
            if (command.type != ig::DrawCommandType::Text) continue;
            const ig::Color color = command.payload.text.color;
            found = found || (color.r == 250u && color.g == 1u);
        }
        return found;
    };
    s.console.add("red", ig::Color(250u, 1u, 9u, 255u));
    for (int i = 0; i < 3; ++i) s.frame();
    check(shows(), "the view follows the last line");
    ig::ConsoleView& c = s.console;
    c.clear();
    s.frame();
    s.frame();
    c.followTail = false;
    for (int i = 0; i < 200; ++i) c.add("line");
    for (int i = 0; i < 3; ++i) s.frame();
    c.add("red", ig::Color(250u, 1u, 9u, 255u));
    for (int i = 0; i < 3; ++i) s.frame();
    check(!shows(), "unless told not to");
    c.followTail = true;
    s.harness.queue(ig::Event::pointerMove(60.0f, 120.0f));
    s.wheel(-9999.0f);
    for (int i = 0; i < 3; ++i) s.frame();
    check(shows(), "the wheel goes to the end");
    s.wheel(20.0f);
    for (int i = 0; i < 3; ++i) s.frame();
    c.add("red", ig::Color(250u, 1u, 9u, 255u));
    for (int i = 0; i < 3; ++i) s.frame();
    check(!shows(), "nor while looking back");
}

} // namespace

int main()
{
    testLines();
    testFilterAndCopy();
    testSelection();
    testCommands();
    testCompletion();
    testFollow();
    if (gFailures == 0) printf("console view: ok\n");
    return gFailures == 0 ? 0 : 1;
}
