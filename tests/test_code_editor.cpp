// codeEditor with multi-byte UTF-8: the caret, Backspace and Delete move and
// erase whole code points, so the buffer stays valid UTF-8 whatever is typed.

#include "InteractionHarness.hpp"

#include <igui/CodeEditor.hpp>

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

bool validUtf8(const ig::String& text)
{
    size_t i = 0u;
    while (i < text.size())
    {
        const unsigned char first = static_cast<unsigned char>(text[i]);
        size_t length = first < 0x80u                        ? 1u
                        : (first >= 0xC2u && first <= 0xDFu) ? 2u
                        : (first >= 0xE0u && first <= 0xEFu) ? 3u
                        : (first >= 0xF0u && first <= 0xF4u) ? 4u
                                                             : 0u;
        if (length == 0u || i + length > text.size()) return false;
        for (size_t k = 1u; k < length; ++k)
            if ((static_cast<unsigned char>(text[i + k]) & 0xC0u) != 0x80u) return false;
        i += length;
    }
    return true;
}

bool drewText(const ig::DrawData& data, const char* expected)
{
    for (size_t i = 0u; i < data.commands.size(); ++i)
    {
        const ig::DrawCommand& command = data.commands[i];
        if (command.type != ig::DrawCommandType::Text) continue;
        const ig::TextCommand& text = command.payload.text;
        if (static_cast<size_t>(text.textOffset) + text.textSize > data.textBytes.size()) continue;
        const ig::StringView drawn(data.textBytes.data() + text.textOffset, text.textSize);
        if (drawn == ig::StringView(expected)) return true;
    }
    return false;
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
    ig::String clipboardText() override
    {
        return clipboard;
    }
};

struct Editor
{
    ClipboardBackend backend;
    ig::Context context;
    ig::Harness harness;
    ig::CodeEditorState state;
    ig::CodeEditorOptions options;

    explicit Editor(const char* text)
            : backend(),
              context(backend),
              harness(context),
              state()
    {
        state.setText(text);
        frame();
        // Click below the text: caret at the end of the last line.
        harness.click(480.0f, 200.0f, [this](ig::Context& c) { build(c); });
    }

    void build(ig::Context& c)
    {
        c.beginMainWindow("main");
        c.codeEditor("code", state, ig::Rect(10.0f, 10.0f, 500.0f, 200.0f), options);
        c.endWindow();
    }

    void frame()
    {
        harness.frame([this](ig::Context& c) { build(c); });
    }

    void key(ig::KeyCode code, bool control = false, bool shift = false)
    {
        context.pushEvent(ig::Event::keyDown(code, control, shift));
        frame();
    }

    void type(const char* text)
    {
        context.pushEvent(ig::Event::textInput(text));
        frame();
    }
};

void expectText(Editor& editor, const char* expected, const char* what)
{
    const ig::String text = editor.state.text();
    if (text != expected)
    {
        ++gFailures;
        printf("FAIL %s: got '%s', expected '%s'\n", what, text.c_str(), expected);
    }
}

void test_caret_and_erase_by_code_point()
{
    {
        Editor e("a\xC3\xA9");
        e.key(ig::KeyCode::Left);
        e.type("X");
        expectText(e, "aX\xC3\xA9", "Left steps over a 2-byte character");
    }
    {
        Editor e("a\xF0\x9F\x98\x80"
                 "b");
        e.key(ig::KeyCode::Home);
        e.key(ig::KeyCode::Right);
        e.key(ig::KeyCode::Right);
        e.type("X");
        expectText(e,
                "a\xF0\x9F\x98\x80"
                "Xb",
                "Right steps over a 4-byte character");
    }
    {
        Editor e("a\xC3\xA9");
        e.key(ig::KeyCode::Backspace);
        expectText(e, "a", "Backspace erases a whole 2-byte character");
    }
    {
        Editor e("\xE2\x82\xAC"
                 "b");
        e.key(ig::KeyCode::Home);
        e.key(ig::KeyCode::Delete);
        expectText(e, "b", "Delete erases a whole 3-byte character");
    }
    {
        // Caret at byte 1 of "ab", Up into "éé": byte 1 is inside the first
        // é, so the caret must land on a character boundary.
        Editor e("\xC3\xA9\xC3\xA9\nab");
        e.key(ig::KeyCode::Left);
        e.key(ig::KeyCode::Up);
        e.type("X");
        check(validUtf8(e.state.text()), "Up into a line of 2-byte characters splits one");
    }
    {
        // Undo restores exactly what was erased.
        Editor e("a\xC3\xA9");
        e.key(ig::KeyCode::Backspace);
        e.key(ig::KeyCode::Z, true);
        expectText(e, "a\xC3\xA9", "Undo after erasing a 2-byte character");
    }
}

// Random editing, multi-cursor included: the buffer must stay valid UTF-8.
void test_random_editing_keeps_utf8_valid()
{
    const char* const texts[] = { "a", "\xC3\xA9", "\xE2\x82\xAC", "\xF0\x9F\x98\x80", " ", "\n",
        "x\xC3\xA7y" };
    struct Key
    {
        ig::KeyCode code;
        bool control;
        bool shift;
    };
    const Key keys[] = {
        { ig::KeyCode::Left, false, false },
        { ig::KeyCode::Right, false, false },
        { ig::KeyCode::Up, false, false },
        { ig::KeyCode::Down, false, false },
        { ig::KeyCode::Left, false, true },
        { ig::KeyCode::Right, false, true },
        { ig::KeyCode::Home, false, false },
        { ig::KeyCode::End, false, false },
        { ig::KeyCode::Backspace, false, false },
        { ig::KeyCode::Delete, false, false },
        { ig::KeyCode::Enter, false, false },
        { ig::KeyCode::D, true, false },
        { ig::KeyCode::A, true, false },
        { ig::KeyCode::Z, true, false },
        { ig::KeyCode::Y, true, false },
        { ig::KeyCode::Escape, false, false },
    };
    uint32_t seed = 7u;
    for (int run = 0; run < 20; ++run)
    {
        Editor e("\xC3\xA9t\xC3\xA9 \xE2\x82\xAC\xE2\x82\xAC\n\xF0\x9F\x98\x80 "
                 "\xC3\xA9t\xC3\xA9\nplain");
        for (int step = 0; step < 300; ++step)
        {
            seed = seed * 1664525u + 1013904223u;
            const uint32_t r = seed >> 8;
            if (r % 3u == 0u) e.type(texts[(r / 3u) % (sizeof(texts) / sizeof(texts[0]))]);
            else
            {
                const Key& k = keys[(r / 3u) % (sizeof(keys) / sizeof(keys[0]))];
                if (k.code == ig::KeyCode::Escape)
                    e.harness.click(480.0f, 200.0f,
                            [&e](ig::Context& c) { e.build(c); }); // refocus after Escape
                else
                    e.key(k.code, k.control, k.shift);
            }
            if (!validUtf8(e.state.text()))
            {
                char message[96];
                snprintf(message, sizeof(message),
                        "random editing produced invalid UTF-8 (run %d, step %d)", run, step);
                check(false, message);
                return;
            }
        }
    }
}


// Several cursors can cover the same text: Ctrl+A leaves the extra ones where
// they were, so by the time the second one is erased its span is already gone.
// Asking the line for it used to call ct::String::substr past the end, and ct
// aborts the whole process for that - not just a failed edit.
static void test_overlapping_multi_cursor_erase_does_not_abort()
{
    ig::CodeEditorState state;
    state.setText("foo foo");
    state.cursorLine = 0;
    state.cursorColumn = 1;
    state.clearSelection();
    state.addNextOccurrenceCursor(); // no selection yet: selects the word
    state.addNextOccurrenceCursor(); // now adds a cursor on the next one
    assert(state.extraCursorCount() == 1);

    // Select the whole line with the primary cursor, leaving the extra one on a
    // span this selection already covers.
    state.selectionAnchorLine = 0;
    state.selectionAnchorColumn = 0;
    state.cursorLine = 0;
    state.cursorColumn = 7;
    assert(state.eraseSelectionsAtAllCursors());

    assert(state.lineCount() == 1);
    assert(state.text().empty());
}

// Substituir em texto simples apanha ocorrências que não se sobrepõem, e cada
// uma é a do texto original: "aaaa" com "aa" por "b" dá "bb".
static void test_replace_all_does_not_overlap()
{
    ig::CodeEditorState state;
    state.setText("aaaa");
    const int replaced = state.replaceAll("aa", "b", true, false);
    check(replaced == 2, "replaceAll: aaaa has two aa");
    check(state.text() == "bb", "replaceAll: aaaa becomes bb");

    state.setText("x----y");
    state.replaceAll("--", "+", true, false);
    check(state.text() == "x++y", "replaceAll: x----y becomes x++y");

    state.setText("AAAA");
    state.replaceAll("aa", "b", false, false);
    check(state.text() == "bb", "replaceAll ignoring case: AAAA becomes bb");
}

// Um clique nos números de linha leva o cursor para o início dessa linha e não
// seleciona nada: escrever a seguir não substitui o texto entre o cursor antigo
// e a margem.
static void test_gutter_click_moves_the_cursor()
{
    Editor editor("line one\nline two\nline three\nline four\nline five\nline six");
    editor.state.cursorLine = 0;
    editor.state.cursorColumn = 5;
    editor.state.clearSelection();
    editor.frame();

    editor.harness.click(14.0f, 60.0f, [&editor](ig::Context& c) { editor.build(c); });
    check(!editor.state.hasSelection(), "gutter click: no selection");
    check(editor.state.cursorColumn == 0, "gutter click: the cursor goes to the start of the line");
    check(editor.state.cursorLine > 0, "gutter click: the cursor goes to the clicked line");

    editor.type("x");
    check(editor.state.lineCount() == 6, "gutter click: typing after it keeps every line");

    // Com fold: nenhum clique simples na margem (números ou chevrons) deixa uma
    // seleção.
    Editor folded("int main()\n{\n    one();\n    two();\n}\n");
    folded.state.setHighlighterForFile("main.cpp");
    folded.frame();
    bool selected = false;
    for (float x = 12.0f; x < 90.0f; x += 3.0f)
    {
        folded.state.cursorLine = 0;
        folded.state.cursorColumn = 5;
        folded.state.clearSelection();
        for (float y = 20.0f; y < 120.0f; y += 9.0f)
        {
            folded.harness.click(x, y, [&folded](ig::Context& c) { folded.build(c); });
            selected = selected || folded.state.hasSelection();
        }
    }
    check(!selected, "gutter click with folding: no click leaves a selection");
}

// Com vários cursores (Ctrl+D), o Ctrl+X corta todas as seleções e o Ctrl+V cola
// em todos os cursores, em vez de só no principal.
static void test_cut_and_paste_at_every_cursor()
{
    Editor editor("foo foo");
    editor.state.cursorLine = 0;
    editor.state.cursorColumn = 1;
    editor.state.clearSelection();
    editor.state.addNextOccurrenceCursor();
    editor.state.addNextOccurrenceCursor();
    check(editor.state.extraCursorCount() == 1, "multi-cursor: two occurrences selected");
    editor.key(ig::KeyCode::X, true);
    check(editor.state.text() == " ", "multi-cursor Ctrl+X: both selections are cut");
    check(editor.backend.clipboard == "foo\nfoo", "multi-cursor Ctrl+X: the clipboard has both");

    Editor pasted("foo foo");
    pasted.backend.clipboard = "bar";
    pasted.state.cursorLine = 0;
    pasted.state.cursorColumn = 1;
    pasted.state.clearSelection();
    pasted.state.addNextOccurrenceCursor();
    pasted.state.addNextOccurrenceCursor();
    pasted.key(ig::KeyCode::V, true);
    check(pasted.state.text() == "bar bar", "multi-cursor Ctrl+V: pasted at both cursors");

    Editor single("ab");
    single.backend.clipboard = "cd";
    single.key(ig::KeyCode::V, true);
    single.type("x");
    check(single.state.text() == "abcdx", "single cursor Ctrl+V: the caret ends after the paste");
}

// A lista de completion mostra 8 itens e a escolha pode ir até ao 50: a lista rola
// com a escolha, e o item escolhido está sempre desenhado.
static void test_completion_list_follows_the_selection()
{
    ig::String text;
    for (int i = 0; i < 20; ++i)
    {
        char word[16];
        snprintf(word, sizeof(word), "word%02d ", i);
        text += word;
    }
    text += "\n";
    Editor editor(text.c_str());
    editor.type("wo");
    check(editor.state.completion.visible, "completion: the list opens");
    check(editor.state.completion.items.size() > 8u, "completion: more items than the list shows");
    for (int i = 0; i < 12; ++i) editor.key(ig::KeyCode::Down);
    const int selected = editor.state.completion.selected;
    check(selected == 12, "completion: Down moves the selection");
    const ig::String item = editor.state.completion.items[static_cast<size_t>(selected)];
    const ig::DrawData& data = editor.harness.frame([&editor](ig::Context& c) { editor.build(c); });
    check(drewText(data, item.c_str()), "completion: the selected item is drawn");
}

// A service with kinds, docs and an edit at the top; answers when told to.
struct LateService : ig::syntax::LanguageService
{
    unsigned client = 0;
    ig::syntax::CompletionRequest request;
    int asked = 0;
    bool completion(ig::syntax::LanguageClient& c, const ig::syntax::CompletionRequest& r) override
    {
        client = c.handle();
        request = r;
        ++asked;
        return true;
    }
    void answer()
    {
        ig::syntax::Reply reply;
        reply.kind = ig::syntax::ReplyKind::Completion;
        reply.id = request.id;
        reply.version = request.version;
        ig::syntax::CompletionItem a;
        a.text = "getValue";
        a.kind = ig::syntax::CompletionKind::Method;
        a.detail = "int ()";
        a.doc = "Returns the **value**.";
        reply.completion.items.push_back(a);
        ig::syntax::CompletionItem b;
        b.text = "gravity";
        b.kind = ig::syntax::CompletionKind::Field;
        b.additionalEdits.push_back({ { 0, 0, 0, 0 }, "#include \"world.h\"\n" });
        reply.completion.items.push_back(b);
        ig::syntax::deliverReply(client, reply);
    }
};

// codeEditor() asks the LanguageService of its options: the answer can come
// later, it is ranked by fuzzy match, the kind, the detail and the doc are
// drawn, and an item with an edit at the top is one undo step.
void test_completion_through_the_language_service()
{
    Editor editor("x\n");
    LateService service;
    editor.options.languageService = &service;
    editor.frame();
    editor.type("gv");
    check(service.asked == 1 && !editor.state.completion.visible, "service: asked, nothing shown until it answers");
    service.answer();
    editor.frame();
    check(editor.state.completion.visible && editor.state.completion.items.size() == 2u, "service: the late answer opens the popup");
    check(editor.state.completion.items.size() == 2u && editor.state.completion.items[0] == "getValue",
            "service: the word starts rank first (g-V)");
    check(editor.state.completion.entries.size() == 2u &&
                    editor.state.completion.entries[0].kind == ig::syntax::CompletionKind::Method,
            "service: the kind kept");
    const ig::DrawData& data = editor.harness.frame([&editor](ig::Context& c) { editor.build(c); });
    check(drewText(data, "int ()"), "service: the detail is drawn");
    check(drewText(data, "Returns the value."), "service: the doc is drawn beside the list");
    check(drewText(data, "M"), "service: the kind letter is drawn");
    // The word grows: the list it has is filtered, the service is not asked again.
    const int asked = service.asked;
    editor.type("a");
    check(service.asked == asked && editor.state.completion.visible && editor.state.completion.items.size() == 1u,
            "service: a growing word filters without asking again");

    Editor second("x\n");
    second.options.languageService = &service;
    second.frame();
    second.type("gr");
    service.answer();
    second.frame();
    int gravity = -1;
    for (size_t i = 0; i < second.state.completion.items.size(); ++i)
        if (second.state.completion.items[i] == "gravity") gravity = static_cast<int>(i);
    check(gravity >= 0, "service: gravity offered");
    second.state.completion.selected = gravity < 0 ? 0 : gravity;
    second.key(ig::KeyCode::Down);
    second.key(ig::KeyCode::Up);
    second.key(ig::KeyCode::Enter);
    expectText(second, "#include \"world.h\"\nx\ngravity", "service: the edit at the top and the item");
    second.state.undo();
    expectText(second, "x\ngr", "service: one undo takes both back");

    // An answer for an old version is dropped.
    Editor third("x\n");
    third.options.languageService = &service;
    third.frame();
    third.type("ge");
    third.state.insertText(0, 0, "z");
    third.state.cursorLine = 1;
    third.state.cursorColumn = 2;
    third.state.clearSelection();
    service.answer();
    third.frame();
    check(!third.state.completion.visible, "service: an answer for an old version is dropped");
}

} // namespace

int main()
{
    test_caret_and_erase_by_code_point();
    test_random_editing_keeps_utf8_valid();
    test_overlapping_multi_cursor_erase_does_not_abort();
    test_replace_all_does_not_overlap();
    test_gutter_click_moves_the_cursor();
    test_cut_and_paste_at_every_cursor();
    test_completion_list_follows_the_selection();
    test_completion_through_the_language_service();
    if (gFailures != 0)
    {
        printf("test_code_editor: %d failure(s)\n", gFailures);
        return 1;
    }
    printf("test_code_editor: all tests passed\n");
    return 0;
}
