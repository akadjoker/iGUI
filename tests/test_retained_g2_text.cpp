#include "RasterScreen.hpp"
#include <igui/widgets/BasicWidgets.hpp>
#include <igui/widgets/LayoutWidgets.hpp>
#include <igui/widgets/TextInputWidgets.hpp>

using namespace rh;

namespace
{

const char* const accent = "e\xCC\x81";
const char* const thumbs = "\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD";
const char* const flagPT = "\xF0\x9F\x87\xB5\xF0\x9F\x87\xB9";
const char* const flagBR = "\xF0\x9F\x87\xA7\xF0\x9F\x87\xB7";
const char* const family = "\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7";

struct Field
{
    Harness& h;
    TextInput* input;
    explicit Field(Harness& harness) : h(harness)
    {
        input = h.root()->createChild<BoxLayout>(LayoutDir::Vertical)->createChild<TextInput>("");
        h.relayout();
        h.app.setFocused(input);
    }
    void set(const String& text)
    {
        input->setText(text);
        input->setCursorPos(1000);
    }
};

String join(const char* a, const char* b = "")
{
    String s(a);
    s += b;
    return s;
}

void graphemesInTextInput()
{
    const char* const clusters[] = { accent, thumbs, flagPT, family };
    const char* const names[] = {
        "combining acute", "emoji with modifier", "flag", "joined family"
    };
    for (int i = 0; i < 4; ++i)
    {
        Harness h(320, 100);
        Field f(h);
        f.set(join("x", clusters[i]));
        h.key(Key::Backspace);
        check(f.input->text() == "x", names[i]);

        f.set(join("x", clusters[i]));
        f.input->setCursorPos(1);
        h.key(Key::Delete);
        check(f.input->text() == "x", names[i]);

        f.set(join("x", clusters[i]));
        h.key(Key::Left);
        check(f.input->cursorPos() == 1, names[i]);
        h.key(Key::Right);
        check(f.input->cursorPos() == utf8Length(f.input->text()), names[i]);
        h.key(Key::Left, true);
        check(f.input->selectedText() == clusters[i], names[i]);
    }

    Harness h(320, 100);
    Field f(h);
    f.set(join("ab", join(flagBR, flagPT).c_str()));
    h.key(Key::Backspace);
    check(f.input->text() == join("ab", flagBR), "two flags in a row go one at a time");
    h.key(Key::Backspace);
    check(f.input->text() == "ab", "the second flag goes next");

    f.set("e\xCC\x81"
          "e");
    f.input->setCursorPos(0);
    h.key(Key::Delete);
    check(f.input->text() == "e", "Delete takes the letter with its accent");
}

void graphemesInTextEdit()
{
    Harness h(320, 160);
    auto* edit = h.root()->createChild<BoxLayout>(LayoutDir::Vertical)->createChild<TextEdit>("");
    h.relayout();
    h.app.setFocused(edit);
    const char* const clusters[] = { accent, thumbs, flagPT, family };
    for (int i = 0; i < 4; ++i)
    {
        edit->setText(join("x", clusters[i]));
        edit->setCursorPos(0, 1000);
        h.key(Key::Backspace);
        check(edit->text() == "x", "TextEdit Backspace removes the cluster");
        edit->setText(join("x", clusters[i]));
        edit->setCursorPos(0, 1);
        h.key(Key::Delete);
        check(edit->text() == "x", "TextEdit Delete removes the cluster");
        edit->setText(join("x", clusters[i]));
        edit->setCursorPos(0, 1000);
        h.key(Key::Left);
        check(edit->cursorPos().col == 1, "TextEdit Left steps over the cluster");
    }
}

void undoInTextInput()
{
    Harness h(320, 100);
    Field f(h);
    const char* const letters[] = { "h", "e", "l", "l", "o" };
    for (const char* letter: letters) h.type(letter);
    check(f.input->text() == "hello", "typing");
    h.key(Key::Z, false, true);
    check(f.input->text().empty(), "typing in a row is one undo step");
    h.key(Key::Z, true, true);
    check(f.input->text() == "hello", "Ctrl+Shift+Z redoes it");
    h.key(Key::Z, false, true);
    h.key(Key::Y, false, true);
    check(f.input->text() == "hello", "Ctrl+Y redoes it too");

    f.set("");
    h.type("a");
    h.type("b");
    h.type("c");
    h.key(Key::Backspace);
    h.key(Key::Backspace);
    check(f.input->text() == "a", "backspaces");
    h.key(Key::Z, false, true);
    check(f.input->text() == "abc", "deleting in a row is one step, apart from the typing");
    h.key(Key::Z, false, true);
    check(f.input->text().empty(), "and the typing is the step before");
    h.key(Key::Y, false, true);
    h.key(Key::Y, false, true);
    check(f.input->text() == "a", "redo walks forward through both");

    f.set("");
    h.type("a");
    h.type("b");
    clipboardText() = "XY";
    h.key(Key::V, false, true);
    h.type("c");
    check(f.input->text() == "abXYc", "typing, pasting, typing");
    h.key(Key::Z, false, true);
    check(f.input->text() == "abXY", "the typing after a paste is a step");
    h.key(Key::Z, false, true);
    check(f.input->text() == "ab", "the paste is a step");
    h.key(Key::Z, false, true);
    check(f.input->text().empty(), "and the typing before it");
    h.type("z");
    h.key(Key::Y, false, true);
    check(f.input->text() == "z", "typing clears what could be redone");

    int changes = 0;
    f.input->textChanged.connect([&](const String&) { ++changes; });
    h.key(Key::Z, false, true);
    check(f.input->text().empty() && changes == 1, "undo reports one change");

    f.set("fixed");
    h.key(Key::Z, false, true);
    check(f.input->text() == "fixed", "setText is not part of the history");

    f.input->setMode(TextInput::Mode::ReadOnly);
    h.key(Key::Z, false, true);
    check(f.input->text() == "fixed", "a read only field does not undo");
}

void undoInTextEdit()
{
    Harness h(320, 160);
    auto* edit = h.root()->createChild<BoxLayout>(LayoutDir::Vertical)->createChild<TextEdit>("");
    h.relayout();
    h.app.setFocused(edit);
    h.type("a");
    h.type("b");
    h.key(Key::Return);
    h.type("c");
    check(edit->text() == "ab\nc", "typing over two lines");
    h.key(Key::Z, false, true);
    check(edit->text() == "ab\n", "the typing after Enter is a step");
    h.key(Key::Z, false, true);
    check(edit->text() == "ab", "Enter is a step");
    h.key(Key::Z, false, true);
    check(edit->text().empty(), "typing before Enter is a step");
    h.key(Key::Z, true, true);
    h.key(Key::Y, false, true);
    check(edit->text() == "ab\n", "redo in a TextEdit");
    check(edit->cursorPos().line == 1 && edit->cursorPos().col == 0, "redo puts the cursor back");
}

int longestRun(const Shot& shot, const Rect& area)
{
    const uint32_t background = shot.px[static_cast<size_t>(static_cast<int>(area.y) * shot.w + static_cast<int>(area.x))];
    int best = 0;
    for (int y = static_cast<int>(area.y); y < static_cast<int>(area.y + area.h); ++y)
    {
        int run = 0;
        for (int x = static_cast<int>(area.x); x < static_cast<int>(area.x + area.w); ++x)
        {
            run = shot.px[static_cast<size_t>(y * shot.w + x)] != background ? run + 1 : 0;
            if (run > best) best = run;
        }
    }
    return best;
}

void preEdit()
{
    Theme::instance() = Theme::dark();
    Screen screen(320, 100);
    Harness& h = screen.h;
    Field f(h);
    f.set("ab");
    h.frame();
    const Rect box = f.input->absoluteRect();
    const Rect inside = { box.x + 8, box.y + 4, box.w - 16, box.h - 8 };
    const Shot plain = screen.take();
    const int plainRun = longestRun(plain, inside);

    h.app.feedPreEdit("WWWW", 2);
    h.frame();
    const Shot composing = screen.take();
    check(f.input->text() == "ab", "the composition is not in the text");
    check(composing.px != plain.px, "the composition is drawn");
    check(longestRun(composing, inside) >= plainRun + 20, "the composition is underlined");

    h.app.feedText("x");
    h.frame();
    const Shot done = screen.take();
    check(f.input->text() == "abx", "the committed text goes in");
    check(longestRun(done, inside) < plainRun + 20, "and the underline is gone");

    h.app.feedPreEdit("W", 1);
    h.frame();
    h.app.feedPreEdit("", 0);
    h.frame();
    const Shot ended = screen.take();
    check(longestRun(ended, inside) < plainRun + 20, "an empty composition ends it");
}

} // namespace

int main()
{
    graphemesInTextInput();
    graphemesInTextEdit();
    undoInTextInput();
    undoInTextEdit();
    preEdit();
    shutdown();
    printf("g2 text: %d failures\n", failures());
    return failures() != 0;
}
