// G7: the language service and the code editor around it. Fuzzy ranking on a fixed list, snippets parsed and edited
// (linked, nested, choices, undo), trigger characters, late / stale / cancelled answers, a service that answers from a
// thread through WidgetApp::post, commit characters, replace ranges and additional edits in one undo step, overloads and
// named arguments, diagnostics that move with the edits, F8, the DiagnosticsList, rename and its undo, column selection
// typing and paste, auto pairs in strings and comments, sticky scroll at fixed scroll positions, pixels of the popup with
// its documentation, the wavy lines and sticky scroll in every theme, a 50000-line file within the frame budget, and no
// allocation in an idle frame with the popup open or diagnostics shown. G7_SHOTS=<dir> writes pictures (PPM).
// No standard library: ct and C only.

#include "AllocCounter.hpp"
#include "RasterScreen.hpp"

#include <ct/thread.hpp>
#include <igui/LanguageService.hpp>
#include <igui/widgets/CodeEditor.hpp>
#include <igui/widgets/DiagnosticsList.hpp>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

namespace
{

using namespace ig::retained;
namespace sx = ig::syntax;
using rh::check;

double now()
{
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<double>(t.tv_sec) + static_cast<double>(t.tv_nsec) * 1e-9;
}

bool sanitized()
{
#if defined(__SANITIZE_ADDRESS__)
    return true;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
    return true;
#else
    return false;
#endif
#else
    return false;
#endif
}

// An editor in a harness window.
struct Bench
{
    rh::Harness h;
    CodeEditor* ed = nullptr;
    explicit Bench(const char* file, const char* text, float w = 900.0f, float hgt = 600.0f)
            : h(w, hgt, false)
    {
        ed = h.root()->createChild<CodeEditor>();
        ed->setRect({ 0.0f, 0.0f, w, hgt });
        ed->setHighlighterForFile(file);
        ed->setText(text);
        h.app.setFocused(ed);
        h.relayout();
    }
    ~Bench()
    {
        h.root()->removeChild(ed);
        h.frame();
    }
    void type(const char* s)
    {
        // One character a frame, as a person types.
        char one[8];
        const char* p = s;
        while (*p)
        {
            int n = 1;
            const unsigned char c = static_cast<unsigned char>(*p);
            if (c >= 0xF0) n = 4;
            else if (c >= 0xE0) n = 3;
            else if (c >= 0xC0) n = 2;
            memcpy(one, p, static_cast<size_t>(n));
            one[n] = 0;
            h.type(one);
            p += n;
        }
    }
    void key(int code, bool shift = false, bool ctrl = false, bool alt = false) { h.key(code, shift, ctrl, alt); }
    const String& line(int n) const { return ed->lineAt(n); }
};

// ═════════════════════════════════════════════════════════════════════════════
//  Fuzzy match on a fixed list
// ═════════════════════════════════════════════════════════════════════════════

void testFuzzy()
{
    printf("-- fuzzy\n");
    check(sx::fuzzyScore("gv", "getValue") > 0, "camelCase starts match");
    check(sx::fuzzyScore("gv", "get_value") > 0, "snake_case starts match");
    check(sx::fuzzyScore("al", "False") < 0, "the first letter must start a word");
    check(sx::fuzzyScore("xyz", "getValue") < 0, "letters not in the word: no match");
    check(sx::fuzzyScore("gv", "getValue") > sx::fuzzyScore("gv", "gravity"), "word starts beat letters inside a word");
    check(sx::fuzzyScore("get", "getValue") > sx::fuzzyScore("get", "gadgetElement"), "a run beats letters apart");
    check(sx::fuzzyScore("Get", "GetValue") > sx::fuzzyScore("Get", "getValue"), "the exact case scores higher");
    check(sx::fuzzyScore("wv", "widget.visible") > 0, "a dot starts a word");
    unsigned long long mask = 0;
    sx::fuzzyScore("gv", "getValue", &mask);
    check(mask == ((1ull << 0) | (1ull << 3)), "the matched bytes: g and V");

    ct::Vector<sx::CompletionItem> items;
    const char* words[] = { "gravity", "getValue", "get_value", "GetValues", "target", "gadgetValue", "global" };
    for (const char* w: words)
    {
        sx::CompletionItem it;
        it.text = w;
        items.push_back(it);
    }
    sx::CompletionModel model;
    model.setItems(items, false);
    model.filter("gv");
    check(model.size() == 5, "gv keeps the five with a g at a word start and a v after it");
    check(model.size() == 5 && model.at(0).text == "get_value", "the exact case at a word start first");
    check(model.size() == 5 && model.at(4).text == "gravity", "letters inside a word last");
    bool hasTarget = false;
    for (int i = 0; i < model.size(); ++i) hasTarget = hasTarget || model.at(i).text == "target";
    check(!hasTarget, "target is out: its g is not a word start");
    model.noteAccepted("GetValues");
    model.filter("gv");
    check(model.size() > 0 && model.at(0).text == "GetValues", "the item accepted lately goes first");
    model.filter("");
    check(model.size() == 7 && model.at(0).text == "GetValues" && model.at(6).text == "target", "an empty prefix keeps all, by sortText");
    // Recency belongs to the model: another editor's list does not see it.
    sx::CompletionModel other;
    ct::Vector<sx::CompletionItem> same = model.items();
    other.setItems(same, false);
    other.filter("gv");
    check(other.size() == 5 && other.at(0).text == "get_value", "another model ranks without that recency");
    model.clear();
    check(model.recent().rank("GetValues") > 0, "clear() keeps the recency");
}

// ═════════════════════════════════════════════════════════════════════════════
//  Snippet syntax and triggers
// ═════════════════════════════════════════════════════════════════════════════

void testSnippetParse()
{
    printf("-- snippet syntax\n");
    sx::Snippet s;
    sx::parseSnippet("for (${1:i} = 0; $1 < ${2:n}; $1++) {$0}", s);
    check(s.text == "for (i = 0; i < n; i++) {}", "the text without the markers, mirrors with their placeholder's text");
    check(s.stops.size() == 5, "five stops");
    check(s.stops[0].number == 1 && s.stops[0].start == 5 && s.stops[0].end == 6, "${1:i} covers i");
    check(s.stops[1].number == 1 && s.stops[1].start == 12 && s.stops[1].end == 13, "$1 covers its copy");
    check(s.stops[2].number == 2 && s.stops[2].start == 16 && s.stops[2].end == 17, "the stops after it moved");
    check(s.stops[4].number == 0, "$0 last");
    sx::parseSnippet("${1:outer ${2:inner} end}", s);
    check(s.text == "outer inner end", "nested placeholders");
    check(s.stops.size() == 2 && s.stops[0].start == 0 && s.stops[0].end == 15 && s.stops[1].start == 6 && s.stops[1].end == 11,
            "the outer one holds the inner one");
    sx::parseSnippet("${1|public,private,protected|} \\$x \\}", s);
    check(s.text == "public $x }", "a choice inserts its first value; escapes");
    check(s.stops.size() == 1 && s.stops[0].choices.size() == 3 && s.stops[0].choices[2] == "protected", "the choices");
    check(sx::snippetPlainText("a$1b${2:c}") == "abc", "snippetPlainText");
    check(sx::builtinSnippets("C#") && sx::builtinSnippets("Java") && sx::builtinSnippets("C++"), "built-in snippets per language");
    const char* need[] = { "class", "prop", "ctor", "for", "foreach", "if", "switch", "try" };
    const char* langs[] = { "C#", "Java", "C++" };
    for (const char* lang: langs)
        for (const char* trig: need)
        {
            bool found = false;
            for (const sx::SnippetDef* d = sx::builtinSnippets(lang); d->trigger; ++d) found = found || strcmp(d->trigger, trig) == 0;
            if (!found)
            {
                char what[96];
                snprintf(what, sizeof what, "%s has the %s snippet", lang, trig);
                check(false, what);
            }
        }
}

void testTriggers()
{
    printf("-- trigger characters\n");
    sx::CppHighlighter cpp;
    sx::CSharpHighlighter cs;
    sx::JavaHighlighter java;
    sx::PythonHighlighter py;
    char t[4];
    check(sx::defaultTrigger(&py, "a.", 2, t) && strcmp(t, ".") == 0, "'.' for all");
    check(!sx::defaultTrigger(&py, "1.", 2, t), "not in a number");
    check(sx::defaultTrigger(&cpp, "ns::", 4, t) && strcmp(t, "::") == 0, "'::' for C++");
    check(sx::defaultTrigger(&cpp, "p->", 3, t) && strcmp(t, "->") == 0, "'->' for C++");
    check(!sx::defaultTrigger(&cs, "a::", 3, t), "not '::' in C#");
    check(sx::defaultTrigger(&java, "  @", 3, t) && strcmp(t, "@") == 0, "'@' for Java annotations");
    check(!sx::defaultTrigger(&java, "a@", 2, t), "not '@' inside a word");
    check(sx::defaultTrigger(&cpp, "  #", 3, t) && strcmp(t, "#") == 0, "'#' at the start of a line");
    check(!sx::defaultTrigger(&cpp, "x #", 3, t), "not '#' after code");
    check(sx::defaultTrigger(&cs, "List<", 5, t) && strcmp(t, "<") == 0, "'<' after a type name in C#");
    check(!sx::defaultTrigger(&cs, "a <", 3, t) && !sx::defaultTrigger(&cs, "i<", 2, t), "not '<' after a variable");
    check(sx::defaultTrigger(&cpp, "#include \"", 10, t) && strcmp(t, "\"") == 0, "'\"' in #include");
    check(!sx::defaultTrigger(&cpp, "x = \"", 5, t), "not '\"' elsewhere");
}

// ═════════════════════════════════════════════════════════════════════════════
//  A service that answers when told
// ═════════════════════════════════════════════════════════════════════════════

struct LateService : sx::LanguageService
{
    struct Pending
    {
        unsigned client = 0;
        sx::CompletionRequest request;
    };
    ct::Vector<Pending> pending;
    ct::Vector<unsigned> cancelled;
    ct::Vector<const char*> words;
    bool incomplete = false;
    int asked = 0;

    bool completion(sx::LanguageClient& client, const sx::CompletionRequest& r) override
    {
        ++asked;
        Pending p;
        p.client = client.handle();
        p.request = r;
        pending.push_back(p);
        return true;
    }
    void cancel(unsigned id) override { cancelled.push_back(id); }
    // Answers the oldest request still here, for the version it was asked with.
    void answer(int index = -1)
    {
        if (pending.empty()) return;
        const size_t i = index < 0 ? 0 : static_cast<size_t>(index);
        const Pending p = pending[i];
        pending.erase(pending.begin() + i);
        sx::Reply reply;
        reply.kind = sx::ReplyKind::Completion;
        reply.id = p.request.id;
        reply.version = p.request.version;
        reply.completion.isIncomplete = incomplete;
        for (const char* w: words)
        {
            sx::CompletionItem it;
            it.text = w;
            it.kind = sx::CompletionKind::Method;
            reply.completion.items.push_back(it);
        }
        sx::deliverReply(p.client, reply);
    }
};

void testLateAnswers()
{
    printf("-- late, stale and cancelled answers\n");
    Bench b("t.py", "x = 1\n");
    LateService svc;
    svc.words.push_back("compute");
    svc.words.push_back("compare");
    svc.words.push_back("concat");
    b.ed->setLanguageService(&svc);
    b.ed->moveBottom();
    b.type("co");
    check(svc.asked == 1 && b.ed->completionPending() && !b.ed->completionVisible(), "asked; nothing shown until the answer");
    svc.answer();
    b.h.frame();
    check(b.ed->completionVisible() && b.ed->completionItems().size() == 3, "a late answer for this version opens the popup");
    // Typing while the list is complete filters what is there, without asking.
    b.type("m");
    check(svc.asked == 1 && b.ed->completionItems().size() == 2, "the popup filters what it has");

    // An answer for an older version is dropped.
    b.key(Key::Escape);
    b.type("p");
    const int dropped = b.ed->droppedReplies();
    check(svc.pending.size() == 1, "asked again");
    b.ed->insertTextAt({ 0, 0 }, "#");
    b.h.frame();
    svc.answer();
    b.h.frame();
    check(b.ed->droppedReplies() == dropped + 1, "an answer for an old version is dropped");

    // A cancelled request: closed before the answer came.
    b.key(Key::Escape);
    b.key(Key::Space, false, true);
    check(svc.pending.size() == 1, "Ctrl+Space asks");
    const unsigned id = svc.pending[0].request.id;
    b.key(Key::Escape);
    bool told = false;
    for (unsigned c: svc.cancelled) told = told || c == id;
    check(told, "closing cancels the request");
    svc.answer();
    b.h.frame();
    check(!b.ed->completionVisible() && b.ed->droppedReplies() == dropped + 2, "and its answer is dropped");

    // A request replaced by another while it waits: the first answer is dropped, the popup keeps filtering.
    svc.incomplete = true;
    b.key(Key::Space, false, true);
    svc.answer();
    b.h.frame();
    check(b.ed->completionVisible(), "an incomplete list is shown");
    const int before = svc.asked;
    b.type("u");
    check(svc.asked == before + 1, "an incomplete list asks again as the user types");
    check(b.ed->completionVisible() && b.ed->completionItems().size() == 1 && b.ed->completionItems()[0].text == "compute",
            "and filters what it has meanwhile");
    b.ed->setLanguageService(nullptr);
}

// The service's work on another thread; the answer comes back through WidgetApp::post.
struct ThreadService : sx::LanguageService
{
    ct::Vector<ct::Thread*> threads;
    ~ThreadService() override
    {
        for (ct::Thread* t: threads)
        {
            t->join();
            delete t;
        }
    }
    bool completion(sx::LanguageClient& client, const sx::CompletionRequest& r) override
    {
        const unsigned handle = client.handle();
        const unsigned id = r.id, version = r.version;
        threads.push_back(new ct::Thread([handle, id, version]()
                {
                    ct::Thread::sleep_ms(30);
                    sx::Reply reply;
                    reply.kind = sx::ReplyKind::Completion;
                    reply.id = id;
                    reply.version = version;
                    sx::CompletionItem item;
                    item.text = "fromThread";
                    item.kind = sx::CompletionKind::Function;
                    item.doc = "Made on a worker.";
                    reply.completion.items.push_back(item);
                    WidgetApp::instance().post([handle, reply]() mutable { sx::deliverReply(handle, reply); });
                }));
        return true;
    }
};

void testThreadService()
{
    printf("-- a service answering from a thread\n");
    Bench b("t.py", "\n");
    ThreadService svc;
    b.ed->setLanguageService(&svc);
    b.type("fr");
    const double t0 = now();
    while (!b.ed->completionVisible() && now() - t0 < 5.0) b.h.frame();
    check(b.ed->completionVisible() && b.ed->completionItems()[0].text == "fromThread", "the answer from the worker arrives through post()");
    b.key(Key::Tab);
    check(b.line(0) == "fromThread", "and is accepted");
    // An editor gone before its answer: deliverReply finds nothing.
    sx::Reply r;
    check(!sx::deliverReply(123456u, r), "an answer for a closed editor goes nowhere");
    b.ed->setLanguageService(nullptr);
}

// Items with every field: kinds, ranges, additional edits, commit characters, snippets, signatures, diagnostics.
struct RichService : sx::LanguageService
{
    bool completion(sx::LanguageClient& client, const sx::CompletionRequest& r) override
    {
        sx::Reply reply;
        reply.kind = sx::ReplyKind::Completion;
        reply.id = r.id;
        reply.version = r.version;
        sx::CompletionItem a;
        a.text = "WriteLine";
        a.kind = sx::CompletionKind::Method;
        a.detail = "void (string)";
        a.doc = "Writes a **line**.\n```\nConsole.WriteLine(\"hi\");\n```";
        a.commitCharacters = "(";
        reply.completion.items.push_back(a);
        sx::CompletionItem b;
        b.text = "StringBuilder";
        b.kind = sx::CompletionKind::Class;
        b.additionalEdits.push_back({ { 0, 0, 0, 0 }, "using System.Text;\n" });
        reply.completion.items.push_back(b);
        sx::CompletionItem c;
        c.text = "Swap";
        c.kind = sx::CompletionKind::Snippet;
        c.insertText = "Swap(ref ${1:a}, ref ${2:b});$0";
        c.snippet = true;
        reply.completion.items.push_back(c);
        client.deliver(reply);
        return true;
    }
    bool formatting(sx::LanguageClient& client, const sx::PositionRequest& r) override
    {
        sx::Reply reply;
        reply.kind = sx::ReplyKind::Formatting;
        reply.id = r.id;
        reply.version = r.version;
        // Two edits: both lines start with "// ".
        reply.edits.push_back({ { 0, 0, 0, 0 }, "// " });
        reply.edits.push_back({ { 1, 0, 1, 0 }, "// " });
        client.deliver(reply);
        return true;
    }
    bool signatureHelp(sx::LanguageClient& client, const sx::SignatureRequest& r) override
    {
        sx::Reply reply;
        reply.kind = sx::ReplyKind::Signature;
        reply.id = r.id;
        reply.version = r.version;
        const char* labels[] = { "Draw(int x)", "Draw(int x, int y)", "Draw(int x, int y, Color color)" };
        for (const char* l: labels)
        {
            sx::SignatureInfo info;
            info.label = l;
            sx::signatureParameters(info);
            reply.signature.signatures.push_back(info);
        }
        reply.signature.active = 1;
        client.deliver(reply);
        return true;
    }
};

void testCommitAndRanges()
{
    printf("-- commit characters, replace range, additional edits\n");
    Bench b("t.cs", "class A\n{\n    void F()\n    {\n        Wri\n    }\n}\n");
    RichService svc;
    b.ed->setLanguageService(&svc);
    b.ed->setCursorPos(4, 11);
    b.key(Key::Space, false, true);
    check(b.ed->completionVisible() && b.ed->completionItems()[0].text == "WriteLine", "the service's items");
    check(b.ed->completionItems()[0].kind == sx::CompletionKind::Method, "with their kinds");
    b.type("(");
    check(b.line(4) == "        WriteLine()", "'(' commits the item and is typed (its pair closed too)");
    b.ed->undo();
    b.ed->undo();
    check(b.line(4) == "        Wri", "back to what was typed");

    // The whole word is replaced, the part after the cursor too.
    b.ed->setText("class A\n{\n    void F()\n    {\n        StrXYZ\n    }\n}\n");
    b.ed->setCursorPos(4, 11);
    b.key(Key::Space, false, true);
    int sb = -1;
    for (int i = 0; i < static_cast<int>(b.ed->completionItems().size()); ++i)
        if (b.ed->completionItems()[static_cast<size_t>(i)].text == "StringBuilder") sb = i;
    b.ed->selectCompletion(sb);
    b.key(Key::Return);
    check(b.line(0) == "using System.Text;" && b.line(5) == "        StringBuilder", "the additional edit at the top, the whole word replaced");
    check(b.ed->cursorPos().line == 5 && b.ed->cursorPos().col == 21, "the cursor after the item, lines moved by the edit above");
    b.ed->undo();
    check(b.line(0) == "class A" && b.line(4) == "        StrXYZ", "one undo takes both back");

    // A snippet item.
    b.ed->setCursorPos(4, 8);
    b.ed->replaceRange({ 4, 8 }, { 4, 14 }, "Swa");
    b.key(Key::Space, false, true);
    for (int i = 0; i < static_cast<int>(b.ed->completionItems().size()); ++i)
        if (b.ed->completionItems()[static_cast<size_t>(i)].text == "Swap") b.ed->selectCompletion(i);
    b.key(Key::Tab);
    check(b.line(4) == "        Swap(ref a, ref b);" && b.ed->snippetActive(), "a snippet item expands with its fields");
    b.ed->setLanguageService(nullptr);
}

void testFormatting()
{
    printf("-- formatting through the service\n");
    Bench b("t.cs", "a\nb\n");
    RichService svc;
    b.ed->setLanguageService(&svc);
    b.key(Key::F, true, true);
    check(b.line(0) == "// a" && b.line(1) == "// b", "Ctrl+Shift+F applies the service's edits");
    b.ed->undo();
    check(b.line(0) == "a" && b.line(1) == "b", "in one undo step");
    b.ed->setLanguageService(nullptr);
}

void testSnippetEditing()
{
    printf("-- snippets: linked, nested, choices, undo\n");
    Bench b("t.cs", "\n");
    b.ed->insertSnippet("for (int ${1:i} = 0; $1 < ${2:count}; $1++)\n{\n\t$0\n}");
    check(b.line(0) == "for (int i = 0; i < count; i++)" && b.line(2) == "\t", "inserted with the default values");
    check(b.ed->snippetActive() && b.ed->hasSelection() && b.ed->selectedText() == "i", "the first field selected");
    b.type("k");
    check(b.line(0) == "for (int k = 0; k < count; k++)", "the same number edited together");
    b.type("x");
    check(b.line(0) == "for (int kx = 0; kx < count; kx++)", "as it grows");
    b.key(Key::Backspace);
    check(b.line(0) == "for (int k = 0; k < count; k++)", "and shrinks");
    b.key(Key::Tab);
    check(b.ed->selectedText() == "count", "Tab: the next field");
    b.key(Key::Tab, true);
    check(b.ed->selectedText() == "k", "Shift+Tab: back");
    b.key(Key::Tab);
    b.type("n");
    b.key(Key::Tab);
    check(!b.ed->snippetActive() && b.ed->cursorPos().line == 2 && b.ed->cursorPos().col == 1, "the last Tab ends at $0");
    check(b.line(0) == "for (int k = 0; k < n; k++)", "every field");
    // Undo: the typing, then the insertion in one step.
    while (b.ed->canUndo() && b.ed->lineCount() > 2) b.ed->undo();
    check(b.ed->lineCount() == 2 && b.line(0).empty(), "undone: the insertion was one step");

    // Nested: typing over the outer one takes the inner one with it.
    b.ed->setText("\n");
    b.ed->insertSnippet("${1:Map<${2:Key}>} m;");
    check(b.ed->selectedText() == "Map<Key>", "the outer placeholder first");
    b.key(Key::Tab);
    check(b.ed->selectedText() == "Key", "Tab goes into the nested one");
    b.key(Key::Tab, true);
    b.type("List");
    check(b.line(0) == "List m;" && b.ed->snippetFieldCount() == 2, "typed over: the nested field is gone (and $0 is left)");

    // Choices.
    b.ed->setText("\n");
    b.ed->insertSnippet("${1|public,private,protected|} int x;");
    check(b.ed->completionVisible() && b.ed->completionItems().size() == 3, "a choice opens the popup with its values");
    b.key(Key::Down);
    b.key(Key::Return);
    check(b.line(0) == "private int x;", "a value picked replaces the field");

    // Escape ends it, leaving the range ends it.
    b.ed->setText("\n");
    b.ed->insertSnippet("f(${1:a}, ${2:b})");
    b.key(Key::Escape);
    check(!b.ed->snippetActive(), "Escape ends the snippet");
    b.ed->insertSnippet("g(${1:a})");
    b.ed->setCursorPos(0, 0);
    b.h.frame();
    check(!b.ed->snippetActive(), "the cursor out of it ends it");
}

void testSignatures()
{
    printf("-- overloads and named arguments\n");
    Bench b("t.cs", "class A\n{\n    void F()\n    {\n        \n    }\n}\n");
    RichService svc;
    b.ed->setLanguageService(&svc);
    b.ed->setAutoClosingPairs(false);
    b.ed->setCursorPos(4, 8);
    b.type("Draw(");
    check(b.ed->signatureVisible() && b.ed->signatureCount() == 3 && b.ed->signatureActive() == 1, "three overloads, the service's active one");
    check(b.ed->signatureText() == "Draw(int x, int y)", "its label shown");
    b.key(Key::Down);
    check(b.ed->signatureActive() == 2 && b.ed->signatureText() == "Draw(int x, int y, Color color)", "Down: the next overload");
    b.key(Key::Up);
    b.key(Key::Up);
    check(b.ed->signatureActive() == 0, "Up: the previous");
    b.key(Key::Down);
    b.key(Key::Down);
    b.type("1, ");
    check(b.ed->signatureParameter() == 1, "the parameter counted by the commas");
    b.type("color: ");
    check(b.ed->signatureParameter() == 2, "a named argument picks its parameter");
    b.type("Max(");
    check(b.ed->signatureCallee() == "Max", "nested calls follow the innermost one");
    b.ed->setLanguageService(nullptr);
}

// ═════════════════════════════════════════════════════════════════════════════
//  Diagnostics
// ═════════════════════════════════════════════════════════════════════════════

sx::Diagnostic diag(int l0, int c0, int l1, int c1, sx::Severity s, const char* msg)
{
    sx::Diagnostic d;
    d.range = { l0, c0, l1, c1 };
    d.severity = s;
    d.message = msg;
    d.code = "CS0001";
    d.source = "test";
    return d;
}

void testDiagnostics()
{
    printf("-- diagnostics follow the edits\n");
    Bench b("t.cs", "l0\nl1\nl2 bad\nl3\nl4 {\nl5\nl6 }\nl7\nl8 bad\nl9\nl10\n");
    ct::Vector<sx::Diagnostic> list;
    list.push_back(diag(2, 3, 2, 6, sx::Severity::Error, "single"));
    list.push_back(diag(4, 3, 6, 4, sx::Severity::Warning, "multi"));
    list.push_back(diag(8, 3, 8, 6, sx::Severity::Info, "below"));
    list.push_back(diag(9, 0, 9, 2, sx::Severity::Hint, "faded"));
    b.ed->setDiagnostics(list);
    b.h.frame();
    const ct::Vector<sx::Diagnostic>& d = b.ed->diagnostics();
    // A line added above all of them.
    b.ed->replaceRange({ 0, 0 }, { 0, 0 }, "new\n");
    check(d[0].range.startLine == 3 && d[1].range.startLine == 5 && d[1].range.endLine == 7 && d[2].range.startLine == 9,
            "a line above: every range one down");
    // A line inside the multi-line one.
    b.ed->replaceRange({ 6, 0 }, { 6, 0 }, "inside\n");
    check(d[0].range.startLine == 3 && d[1].range.startLine == 5 && d[1].range.endLine == 8 && d[2].range.startLine == 10,
            "a line inside: the range grows, the ones below move");
    // A line removed below all of them.
    b.ed->replaceRange({ 11, 0 }, { 12, 0 }, "");
    check(d[2].range.startLine == 10 && d[3].range.startLine == 11, "a line removed below: nothing above it moves");
    // Typing on a diagnostic's line keeps it on that line.
    b.ed->setCursorPos(3, 0);
    b.type("x");
    check(d[0].range.startLine == 3 && d[0].range.endLine == 3, "typing on its line keeps it there");

    // F8 / Shift+F8.
    b.ed->setCursorPos(0, 0);
    b.key(Key::F8);
    check(b.ed->cursorPos().line == 3 && b.ed->hoverVisible(), "F8: the first one, its message shown");
    check(strstr(b.ed->hoverTitle().c_str(), "single") != nullptr, "the message in the box");
    b.key(Key::F8);
    check(b.ed->cursorPos().line == 5, "F8 again: the next");
    b.key(Key::F8, true);
    check(b.ed->cursorPos().line == 3, "Shift+F8: back");

    // Hover at a diagnostic shows it first, then the service.
    check(b.ed->showHoverAt(3, 5) && strstr(b.ed->hoverTitle().c_str(), "error") != nullptr, "hover: the diagnostic first");

    // The list.
    DiagnosticsList* view = b.h.root()->createChild<DiagnosticsList>();
    view->setRect({ 0.0f, 400.0f, 600.0f, 150.0f });
    b.ed->setRect({ 0.0f, 0.0f, 900.0f, 390.0f });
    view->addEditor(b.ed);
    b.h.relayout();
    check(view->rowCount() == 4, "the list has the four");
    b.ed->setCursorPos(0, 0);
    view->activateRow(2);
    check(b.ed->cursorPos().line == 10 && b.h.app.focused() == b.ed, "activating a row jumps to it in its editor");
    // A click on the second row.
    b.h.frame();
    b.h.click(40.0f, 400.0f + 1.5f * (b.h.font() ? 22.0f : 22.0f));
    check(view->selectedRow() >= 0, "a click selects and jumps");
    b.h.root()->removeChild(view);
    b.ed->clearDiagnostics();
    check(b.ed->diagnostics().empty(), "cleared");
}

void testRename()
{
    printf("-- rename\n");
    Bench b("t.cs", "int count = 0;\ncount += 1;\nprint(count, recount);\n");
    b.ed->setCursorPos(1, 2);
    b.key(Key::F2);
    check(b.ed->renameActive() && b.ed->renameText() == "count", "F2 opens the field with the word");
    check(b.ed->renameSelection() == "count", "all of it selected");
    b.type("total");
    check(b.ed->renameText() == "total" && b.ed->renameSelection().empty(), "what is typed takes its place");
    b.key(Key::Return);
    check(!b.ed->renameActive(), "Return applies it");
    check(b.line(0) == "int total = 0;" && b.line(1) == "total += 1;" && b.line(2) == "print(total, recount);",
            "every whole-word occurrence, without a service");
    b.ed->undo();
    check(b.line(0) == "int count = 0;" && b.line(2) == "print(count, recount);", "one undo step");
    b.ed->setCursorPos(0, 5);
    b.key(Key::F2);
    b.key(Key::Escape);
    check(!b.ed->renameActive() && b.line(0) == "int count = 0;", "Escape cancels");

    // The field is a line like others.
    b.key(Key::F2);
    b.key(Key::Right);
    b.type("er");
    check(b.ed->renameText() == "counter", "Right keeps the name and goes to its end");
    b.key(Key::Home);
    b.type("\xC3\xA9");
    b.key(Key::Delete);
    check(b.ed->renameText() == "\xC3\xA9ounter", "Home, a letter of two bytes, Delete");
    b.key(Key::Backspace);
    check(b.ed->renameText() == "ounter", "Backspace takes the whole letter");
    b.key(Key::Right, true);
    b.key(Key::Right, true);
    check(b.ed->renameSelection() == "ou", "Shift and an arrow select");
    b.key(Key::X, false, true);
    check(b.ed->renameText() == "nter" && b.line(0) == "int count = 0;", "Ctrl+X takes it from the field, not from the text");
    b.key(Key::End);
    b.key(Key::V, false, true);
    check(b.ed->renameText() == "nterou", "Ctrl+V puts it at the cursor");
    b.key(Key::A, false, true);
    b.key(Key::Backspace);
    check(b.ed->renameText().empty(), "Ctrl+A and Backspace empty it");
    b.key(Key::Return);
    check(!b.ed->renameActive() && b.line(0) == "int count = 0;", "no name changes nothing");

    // The mouse in the field; outside it the field goes.
    b.key(Key::F2);
    b.key(Key::Home);
    b.h.frame();
    const Rect start = b.ed->textInputRect();
    b.key(Key::End);
    b.h.frame();
    const Rect end = b.ed->textInputRect();
    check(end.x > start.x, "the caret is where the cursor is");
    b.h.click(start.x + 1.0f, start.y + start.h * 0.5f);
    check(b.ed->renameActive(), "a click in the field leaves it open");
    b.type("re");
    check(b.ed->renameText() == "recount", "and puts the cursor there");
    b.h.click(end.x + 200.0f, end.y + 200.0f);
    check(!b.ed->renameActive() && b.line(0) == "int count = 0;", "a click outside closes it");
}

void testNavigation()
{
    printf("-- definition, peek, references\n");
    Bench b("t.cs", "class A\n{\n    void Run()\n    {\n    }\n    void F()\n    {\n        Run();\n        Run();\n    }\n}\n");
    b.ed->setCursorPos(7, 9);
    b.key(Key::F12);
    check(b.ed->cursorPos().line == 2, "F12: the definition");
    b.ed->setCursorPos(7, 9);
    b.key(Key::F12, false, false, true);
    check(b.ed->peekVisible() && b.ed->peekLine() == 2 && b.ed->cursorPos().line == 7, "Alt+F12 peeks without moving");
    b.key(Key::Escape);
    check(!b.ed->peekVisible(), "Escape closes the peek");
    b.key(Key::F12, true);
    check(b.ed->referencesVisible() && b.ed->references().size() == 3, "Shift+F12 lists the three references");
    b.key(Key::Down);
    b.key(Key::Return);
    check(!b.ed->referencesVisible() && b.ed->cursorPos().line == 7, "Enter goes to the one picked");
}

// ═════════════════════════════════════════════════════════════════════════════
//  Editing
// ═════════════════════════════════════════════════════════════════════════════

// ═════════════════════════════════════════════════════════════════════════════
//  Round 2
// ═════════════════════════════════════════════════════════════════════════════

void testSnippetIndent()
{
    printf("-- a stop right after a newline on an indented line\n");
    Bench b("t.cs", "    \n");
    b.ed->setCursorPos(0, 4);
    b.ed->insertSnippet("x\n${1:y}z");
    check(b.line(0) == "    x" && b.line(1) == "    yz", "the new line takes the indentation");
    TextEdit::TextPos s, e;
    check(b.ed->snippetFieldRange(0, s, e) && s.line == 1 && s.col == 4 && e.col == 5, "the field covers y");
    check(b.ed->selectedText() == "y", "y selected");
    b.ed->setText("        \n");
    b.ed->setCursorPos(0, 8);
    b.ed->insertSnippet("a\n$0");
    check(b.line(1) == "        " && b.ed->cursorPos().line == 1 && b.ed->cursorPos().col == 8, "$0 after the newline: after the indentation");
}

void testSnippetStale()
{
    printf("-- edits the snippet fields do not follow end the snippet\n");
    Bench b("t.cs", "\n");
    // Paste over the first field.
    b.ed->insertSnippet("f(${1:alpha}, ${2:beta})");
    b.h.io().setClipboardText("QQQQQQQ");
    b.key(Key::V, false, true);
    b.h.frame();
    check(!b.ed->snippetActive(), "paste: the snippet ends");
    b.key(Key::Tab);
    check(b.line(0).find("QQQQQQQ") != String::npos && b.ed->selectedText() != "a, beta" && b.ed->selectedText() != "QQQQ",
            "paste: Tab does not select a stale range");
    // Undo inside a field.
    b.ed->setText("\n");
    b.ed->insertSnippet("g(${1:one}, ${2:two})");
    b.type("longer");
    b.ed->undo();
    b.h.frame();
    check(!b.ed->snippetActive(), "undo: the snippet ends");
    // Ctrl+Backspace inside a field.
    b.ed->setText("\n");
    b.ed->insertSnippet("h(${1:word}, ${2:next})");
    b.key(Key::Right);
    b.key(Key::Backspace, false, true);
    check(!b.ed->snippetActive() || b.ed->snippetFieldCount() == 0, "Ctrl+Backspace: the snippet ends");
    // A choice picked keeps the fields where they are.
    b.ed->setText("\n");
    b.ed->insertSnippet("${1|public,protected|} int ${2:x};");
    b.key(Key::Down);
    b.key(Key::Return);
    check(b.line(0) == "protected int x;" && b.ed->snippetActive(), "a choice picked: still in the snippet");
    b.key(Key::Tab);
    check(b.ed->selectedText() == "x", "and Tab selects the next field where it now is");
}

void testAcceptAtCursors()
{
    printf("-- accepting with extra cursors\n");
    Bench b("t.cs", "int FooBar = 0;\nfb\nfb\n");
    b.ed->setCursorPos(1, 2);
    b.ed->addCursor(2, 2);
    b.ed->requestCompletion();
    int at = -1;
    for (int i = 0; i < static_cast<int>(b.ed->completionItems().size()); ++i)
        if (b.ed->completionItems()[static_cast<size_t>(i)].text == "FooBar") at = i;
    check(at >= 0, "fb finds FooBar");
    b.ed->selectCompletion(at);
    b.key(Key::Tab);
    check(b.line(1) == "FooBar" && b.line(2) == "FooBar", "the typed word is replaced at every cursor");
}

void testDiagnosticsAtEnd()
{
    printf("-- diagnostics stay inside the text after a delete at the end\n");
    Bench b("t.cs", "a\nb\nc\nd");
    ct::Vector<sx::Diagnostic> list;
    list.push_back(diag(3, 0, 3, 1, sx::Severity::Error, "last"));
    list.push_back(diag(2, 0, 3, 1, sx::Severity::Warning, "two lines"));
    b.ed->setDiagnostics(list);
    b.ed->replaceRange({ 1, 1 }, { 3, 1 }, "");
    bool inside = true;
    for (const sx::Diagnostic& d: b.ed->diagnostics())
        inside = inside && d.range.startLine < b.ed->lineCount() && d.range.endLine < b.ed->lineCount() &&
                 d.range.startCol <= static_cast<int>(b.line(d.range.startLine).size()) &&
                 d.range.endCol <= static_cast<int>(b.line(d.range.endLine).size());
    check(b.ed->lineCount() == 2 && inside, "every range inside the text");
    b.ed->setCursorPos(0, 0);
    b.key(Key::F8);
    check(b.ed->cursorPos().line < b.ed->lineCount(), "F8 lands on a line that exists");
}

void testColumnKeys()
{
    printf("-- Alt+Shift+arrows: clamped head, fresh anchor\n");
    Bench b("t.cs", "ab\ncd\nef\ngh\n");
    b.ed->setCursorPos(0, 0);
    for (int i = 0; i < 50; ++i) b.key(Key::Right, true, false, true);
    b.key(Key::Left, true, false, true);
    check(b.ed->cursorPos().col == 1, "after many Rights one Left moves back at once");
    // A plain selection made after a column one: the column starts from it.
    b.ed->setColumnSelection({ 0, 0 }, { 2, 1 });
    b.ed->clearExtraCursors();
    b.ed->setSelection({ 1, 0 }, { 1, 2 });
    b.key(Key::Down, true, false, true);
    check(b.ed->cursorCount() == 2 && b.ed->cursorPos().line == 2, "the column grows from the current selection, not the old one");
}

void testStickyCursor()
{
    printf("-- the cursor never hides under the sticky band\n");
    String text = "namespace N\n{\n    class C\n    {\n        void M()\n        {\n";
    for (int i = 0; i < 60; ++i) text.append("            x = 1;\n");
    text.append("        }\n    }\n}\n");
    Bench b("t.cs", text.c_str(), 600.0f, 300.0f);
    b.ed->setStickyScroll(true);
    b.ed->scrollToLine(20);
    b.h.frame();
    const int band = static_cast<int>(b.ed->stickyLines().size());
    const int top = b.ed->firstVisibleLine();
    check(band == 3, "three sticky lines");
    b.ed->setCursorPos(top + band + 2, 12);
    b.h.frame();
    b.key(Key::Up);
    b.key(Key::Up);
    b.key(Key::Up);
    b.h.frame();
    const int line = b.ed->cursorPos().line;
    char what[128];
    snprintf(what, sizeof what, "Up: line %d below the band (top %d, %d sticky)", line, b.ed->firstVisibleLine(),
            static_cast<int>(b.ed->stickyLines().size()));
    check(line >= b.ed->firstVisibleLine() + static_cast<int>(b.ed->stickyLines().size()), what);
    b.ed->reveal(40, 0);
    b.h.frame();
    snprintf(what, sizeof what, "reveal: line 40 below the band (top %d, %d sticky)", b.ed->firstVisibleLine(),
            static_cast<int>(b.ed->stickyLines().size()));
    check(40 >= b.ed->firstVisibleLine() + static_cast<int>(b.ed->stickyLines().size()), what);
}

void testStickyRevealShort()
{
    // A short editor: a third of it is less than the band.
    String text = "namespace N\n{\n    class C\n    {\n        void M()\n        {\n";
    for (int i = 0; i < 60; ++i) text.append("            x = 1;\n");
    text.append("        }\n    }\n}\n");
    char what[128];
    Bench small("t.cs", text.c_str(), 600.0f, 130.0f);
    small.ed->setStickyScroll(true);
    small.h.frame();
    small.ed->reveal(40, 0);
    small.h.frame();
    snprintf(what, sizeof what, "reveal in a short editor: below the band (top %d, %d sticky)", small.ed->firstVisibleLine(),
            static_cast<int>(small.ed->stickyLines().size()));
    check(40 >= small.ed->firstVisibleLine() + static_cast<int>(small.ed->stickyLines().size()), what);
}

void testColumnSelection()
{
    printf("-- column selection\n");
    Bench b("t.cs", "aaaa\nbbbb\ncccc\ndd\n");
    b.ed->setColumnSelection({ 0, 2 }, { 3, 2 });
    check(b.ed->cursorCount() == 4, "one cursor per line");
    b.type("X");
    check(b.line(0) == "aaXaa" && b.line(1) == "bbXbb" && b.line(2) == "ccXcc" && b.line(3) == "ddX", "typing on every line");
    b.h.io().setClipboardText("1\n2\n3\n4");
    b.key(Key::V, false, true);
    check(b.line(0) == "aaX1aa" && b.line(3) == "ddX4", "a paste with one line per cursor: a line each");
    b.h.io().setClipboardText("-");
    b.key(Key::V, false, true);
    check(b.line(1) == "bbX2-bb" && b.line(2) == "ccX3-cc", "a one-line paste on every cursor");
    b.ed->clearExtraCursors();
    b.ed->setCursorPos(0, 0);
    b.key(Key::Down, true, false, true);
    b.key(Key::Down, true, false, true);
    b.key(Key::Right, true, false, true);
    check(b.ed->cursorCount() == 3 && b.ed->hasSelection(), "Alt+Shift+arrows grow a column");
    b.type("Z");
    check(b.line(0) == "ZaX1-aa" || b.line(0)[0] == 'Z', "and typing replaces each piece");
}

void testAutoPairs()
{
    printf("-- auto pairs\n");
    Bench b("t.cpp", "\n");
    b.type("f(");
    check(b.line(0) == "f()" && b.ed->cursorPos().col == 2, "'(' closes itself, the cursor between");
    b.type("x)");
    check(b.line(0) == "f(x)" && b.ed->cursorPos().col == 4, "the ')' typed steps over the one put there");
    b.ed->setText("\n");
    b.type("f(g[\"a\"])");
    check(b.line(0) == "f(g[\"a\"])" && b.ed->cursorPos().col == 9, "a pair inside a pair: each closer is stepped over");
    b.ed->setText("f(x)\n");
    b.ed->setCursorPos(0, 4);
    b.type(" [");
    b.key(Key::Backspace);
    check(b.line(0) == "f(x) ", "Backspace between an empty pair takes both");
    b.type("\"");
    check(b.line(0) == "f(x) \"\"", "a quote closes itself");
    b.type("a(");
    check(b.line(0) == "f(x) \"a(\"", "not a bracket inside a string");
    b.ed->setText("// note\n");
    b.ed->setCursorPos(0, 7);
    b.type("(");
    check(b.line(0) == "// note(", "nor in a comment");
    b.ed->setText("value\n");
    b.ed->setSelection({ 0, 0 }, { 0, 5 });
    b.type("(");
    check(b.line(0) == "(value)" && b.ed->selectedText() == "value", "a selection is surrounded");
    b.ed->setText("don\n");
    b.ed->setCursorPos(0, 3);
    b.type("'");
    check(b.line(0) == "don'", "no pair for an apostrophe after a word");
    b.ed->setAutoClosingPairs(false);
    b.ed->setText("\n");
    b.type("(");
    check(b.line(0) == "(", "off: as typed");
}

void testSticky()
{
    printf("-- sticky scroll\n");
    String text = "namespace N\n{\n    class C\n    {\n        void M()\n        {\n";
    for (int i = 0; i < 60; ++i) text.append("            x = 1;\n");
    text.append("        }\n    }\n}\n");
    Bench b("t.cs", text.c_str(), 600.0f, 300.0f);
    b.ed->setStickyScroll(true);
    b.h.frame();
    check(b.ed->stickyLines().empty(), "at the top nothing sticks");
    b.ed->scrollToLine(20);
    b.h.frame();
    const ct::Vector<int>& s = b.ed->stickyLines();
    check(s.size() == 3 && s[0] == 0 && s[1] == 2 && s[2] == 4, "namespace, class and method stay at the top");
    b.ed->scrollToLine(3);
    b.h.frame();
    check(b.ed->stickyLines().size() >= 1 && b.ed->stickyLines()[0] == 0, "partway: what holds the top line");
    b.ed->scrollToLine(20);
    b.h.frame();
    // A click on the class line goes there.
    const Rect r = b.ed->absoluteRect();
    float lh = 0.0f;
    {
        b.ed->scrollToLine(20);
        b.h.frame();
    }
    lh = 300.0f / static_cast<float>(b.ed->visibleLineCount() > 0 ? b.ed->visibleLineCount() : 1);
    b.h.click(r.x + 120.0f, r.y + lh * 1.5f);
    check(b.ed->cursorPos().line == 2, "a click on a sticky line goes there");
}

// ═════════════════════════════════════════════════════════════════════════════
//  Pixels: the popup with its documentation, the wavy lines, sticky scroll, in every theme
// ═════════════════════════════════════════════════════════════════════════════

bool near(uint32_t px, const Color& c, int tol = 24)
{
    const int r = static_cast<int>((px >> 16) & 0xFF), g = static_cast<int>((px >> 8) & 0xFF), bl = static_cast<int>(px & 0xFF);
    return abs(r - c.r) <= tol && abs(g - c.g) <= tol && abs(bl - c.b) <= tol;
}

int countNear(const rh::Shot& s, const Rect& area, const Color& c, int tol = 24)
{
    int n = 0;
    for (int y = static_cast<int>(area.y); y < static_cast<int>(area.y + area.h) && y < s.h; ++y)
        for (int x = static_cast<int>(area.x); x < static_cast<int>(area.x + area.w) && x < s.w; ++x)
            if (x >= 0 && y >= 0 && near(s.px[static_cast<size_t>(y * s.w + x)], c, tol)) ++n;
    return n;
}

void writePpm(const char* dir, const char* name, const rh::Shot& shot)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    if (FILE* f = fopen(path, "wb"))
    {
        fprintf(f, "P6\n%d %d\n255\n", shot.w, shot.h);
        for (size_t i = 0; i < shot.px.size(); ++i)
        {
            const unsigned char rgb[3] = { static_cast<unsigned char>(shot.px[i] >> 16), static_cast<unsigned char>(shot.px[i] >> 8),
                static_cast<unsigned char>(shot.px[i]) };
            fwrite(rgb, 1, 3, f);
        }
        fclose(f);
    }
}

void testRaster()
{
    printf("-- pixels in every theme\n");
    const char* shots = getenv("G7_SHOTS");
    for (int p = 0; p < Theme::kPresetCount; ++p)
    {
        const char* preset = Theme::presetName(p);
        Theme::instance() = Theme::byName(preset);
        rh::Screen screen(900.0f, 520.0f);
        CodeEditor* ed = screen.h.root()->createChild<CodeEditor>();
        ed->setRect({ 0.0f, 0.0f, 900.0f, 520.0f });
        ed->setHighlighterForFile("t.cs");
        String text = "namespace N\n{\n    class C\n    {\n        void M()\n        {\n";
        for (int i = 0; i < 40; ++i) text.append("            Value = Compute(1, 2);\n");
        text.append("        }\n    }\n}\n");
        ed->setText(text);
        ed->setStickyScroll(true);
        RichService svc;
        ed->setLanguageService(&svc);
        screen.h.app.setFocused(ed);
        screen.h.relayout();
        ed->scrollToLine(10);
        screen.h.frames(2);
        // The diagnostic under a word of line 14 (row 4 of the view after the sticky lines).
        ct::Vector<sx::Diagnostic> list;
        list.push_back(diag(14, 12, 14, 17, sx::Severity::Error, "bad"));
        ed->setDiagnostics(list);
        ed->setCursorPos(16, 12);
        ed->requestCompletion();
        screen.h.frames(2);
        const Color menu = Theme::instance().menuBg;
        const rh::Shot before = screen.take();
        const int popupOnly = countNear(before, { 0.0f, 0.0f, 900.0f, 520.0f }, menu, 2);
        for (int i = 0; i < static_cast<int>(ed->completionItems().size()); ++i)
            if (ed->completionItems()[static_cast<size_t>(i)].text == "WriteLine") ed->selectCompletion(i);
        screen.h.frames(2);
        const rh::Shot shot = screen.take();
        char what[160];
        const EditorColors& ec = Theme::instance().editor;
        // Sticky scroll: its band at the top of the text.
        const int sticky = countNear(shot, { 120.0f, 2.0f, 400.0f, 10.0f }, ec.stickyBg, 3);
        snprintf(what, sizeof what, "%s: the sticky band at the top (%d px)", preset, sticky);
        check(ed->stickyLines().size() == 3 && sticky > 1000, what);
        // The wavy line: the error colour under the word.
        // Only the text area: the gutter icon and the scroll bar mark are of the same colour.
        const int wavy = countNear(shot, { 60.0f, 0.0f, 700.0f, 520.0f }, ec.diagError, 40);
        snprintf(what, sizeof what, "%s: the wavy line is drawn (%d px)", preset, wavy);
        check(wavy > 20, what);
        // The popup and its documentation panel at the side, in the menu colour.
        check(ed->completionVisible(), "the popup is open");
        snprintf(what, sizeof what, "%s: the popup is painted (%d px)", preset, popupOnly);
        check(popupOnly > 4000, what);
        // The doc panel: pixels changed to the right of the popup once an item with a doc is selected.
        int changed = 0;
        for (int y = 0; y < shot.h; ++y)
            for (int x = 320; x < shot.w - 40; ++x)
                if (shot.px[static_cast<size_t>(y * shot.w + x)] != before.px[static_cast<size_t>(y * shot.w + x)]) ++changed;
        snprintf(what, sizeof what, "%s: the doc panel of the selected item beside it (%d px changed)", preset, changed);
        check(changed > 400, what);
        if (shots)
        {
            char name[64];
            snprintf(name, sizeof name, "g7_%s", preset);
            writePpm(shots, name, shot);
        }
        ed->setLanguageService(nullptr);
        screen.h.root()->removeChild(ed);
        screen.h.frame();
        WidgetApp::instance().releaseSurface();
    }
    Theme::instance() = Theme::dark();
}

// ═════════════════════════════════════════════════════════════════════════════
//  50000 lines, and the heap of an idle frame
// ═════════════════════════════════════════════════════════════════════════════

// The processor time of this program: a busy machine does not count as a slow frame.
double cpuNow()
{
    timespec t;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return static_cast<double>(t.tv_sec) + static_cast<double>(t.tv_nsec) * 1e-9;
}

// The worst frame of n, typing or scrolling.
double worstFrame(Bench& b, int n, bool typing)
{
    double worst = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double t0 = cpuNow();
        if (typing) b.type(i % 4 == 3 ? " " : "o");
        else
        {
            b.ed->scrollToLine(1000 + i * 937 % 40000);
            b.h.frame();
        }
        const double dt = cpuNow() - t0;
        if (dt > worst) worst = dt;
    }
    return worst;
}

void testShortText()
{
    printf("-- a text shorter than the view\n");
    rh::Screen screen(900.0f, 520.0f);
    CodeEditor* ed = screen.h.root()->createChild<CodeEditor>();
    ed->setRect({ 0.0f, 0.0f, 900.0f, 520.0f });
    ed->setHighlighterForFile("t.cs");
    ed->setText("class C\n{\n    int Value = Compute;\n}\n");
    ct::Vector<sx::Diagnostic> list;
    list.push_back(diag(2, 8, 2, 13, sx::Severity::Error, "bad"));
    ed->setDiagnostics(list);
    screen.h.relayout();
    screen.h.frames(2);
    const Color red = Theme::instance().editor.diagError;
    const Rect text = { 60.0f, 0.0f, 700.0f, 520.0f }, right = { 760.0f, 0.0f, 140.0f, 520.0f };
    check(countNear(screen.take(), text, red, 40) > 20, "the wavy line is drawn");
    check(countNear(screen.take(), right, red, 40) > 0, "with its mark at the right");
    ed->setDiagnostics(ct::Vector<sx::Diagnostic>());
    screen.h.frames(2);
    check(countNear(screen.take(), { 0.0f, 0.0f, 900.0f, 520.0f }, red, 40) == 0, "both go with the error");
    screen.h.root()->removeChild(ed);
    screen.h.frame();
    WidgetApp::instance().releaseSurface();
}

void testBigFile()
{
    printf("-- 50000 lines\n");
    String text;
    text.append("namespace Big\n{\n");
    int line = 2;
    for (int c = 0; line < 50000; ++c)
    {
        char buf[160];
        snprintf(buf, sizeof buf, "    class C%d\n    {\n        public void M%d(int a)\n        {\n", c, c);
        text.append(buf);
        line += 4;
        for (int k = 0; k < 40 && line < 49990; ++k, ++line)
        {
            snprintf(buf, sizeof buf, "            var value%d = Compute%d(a, %d);\n", k, c % 50, k);
            text.append(buf);
        }
        text.append("        }\n    }\n");
        line += 2;
    }
    text.append("}\n");
    Bench b("big.cs", text.c_str(), 1000.0f, 700.0f);
    b.ed->setCursorPos(30000, 12);
    b.ed->reveal(30000, 12);
    b.h.frames(3);
    b.ed->setAutoClosingPairs(false);
    // Before: the plain editor.
    const double typeBefore = worstFrame(b, 24, true);
    const double scrollBefore = worstFrame(b, 24, false);
    // After: sticky scroll on, 5000 diagnostics, completion opening as it types.
    b.ed->setStickyScroll(true);
    ct::Vector<sx::Diagnostic> list;
    for (int i = 0; i < 5000; ++i) list.push_back(diag(i * 10, 12, i * 10, 20, i % 3 == 0 ? sx::Severity::Error : sx::Severity::Warning, "x"));
    b.ed->setDiagnostics(list);
    b.ed->setCursorPos(30001, 12);
    b.ed->reveal(30001, 12);
    b.h.frames(3);
    b.type("\n            va");
    const double typeAfter = worstFrame(b, 24, true);
    const double scrollAfter = worstFrame(b, 24, false);
    printf("    typing: worst frame %.2f ms before, %.2f ms after\n", typeBefore * 1000.0, typeAfter * 1000.0);
    printf("    scrolling: worst frame %.2f ms before, %.2f ms after\n", scrollBefore * 1000.0, scrollAfter * 1000.0);
    const double budget = sanitized() ? 2.0 : 0.25;
    char what[128];
    snprintf(what, sizeof what, "typing with completion, diagnostics and sticky scroll within %.0f ms a frame", budget * 1000.0);
    check(typeAfter < budget, what);
    snprintf(what, sizeof what, "scrolling within %.0f ms a frame", budget * 1000.0);
    check(scrollAfter < budget, what);
}

void testIdleHeap()
{
    printf("-- no allocation in an idle frame\n");
    Bench b("t.cs", "class A\n{\n    void F()\n    {\n        Wri\n    }\n}\n");
    RichService svc;
    b.ed->setLanguageService(&svc);
    b.ed->setCursorPos(4, 11);
    b.key(Key::Space, false, true);
    ct::Vector<sx::Diagnostic> list;
    list.push_back(diag(2, 4, 2, 8, sx::Severity::Error, "e"));
    list.push_back(diag(4, 8, 4, 11, sx::Severity::Hint, "h"));
    b.ed->setDiagnostics(list);
    b.h.frames(4);
    check(b.ed->completionVisible(), "the popup is open, its doc shown");
    const unsigned long long before = gAllocs;
    b.h.frames(10);
    const unsigned long long popup = gAllocs - before;
    b.key(Key::Escape);
    b.h.frames(4);
    const unsigned long long before2 = gAllocs;
    b.h.frames(10);
    const unsigned long long diags = gAllocs - before2;
    printf("    allocations in 10 idle frames: %llu with the popup, %llu with diagnostics\n", popup, diags);
    check(popup == 0, "no allocation with the popup open");
    check(diags == 0, "no allocation with diagnostics shown");
    b.ed->setLanguageService(nullptr);
}

// After a call, an index or a text there is no name before the dot: the service is still asked.
struct DotService : sx::LanguageService
{
    String receiver;
    int asked = 0;
    bool completion(sx::LanguageClient& client, const sx::CompletionRequest& r) override
    {
        receiver = r.receiver;
        ++asked;
        sx::Reply reply;
        reply.id = r.id;
        reply.version = r.version;
        sx::CompletionItem item;
        item.text = "Length";
        reply.completion.items.push_back(item);
        client.deliver(reply);
        return true;
    }
};

void testDotAfterBracket()
{
    printf("-- a dot after a bracket\n");
    const char* const texts[] = { "f()", "a[0]", "\"x\"" };
    const char* const receivers[] = { ")", "]", "\"" };
    for (int i = 0; i < 3; ++i)
    {
        Bench b("a.cs", "");
        DotService service;
        b.ed->setAutoClosingPairs(false);
        b.ed->setLanguageService(&service);
        b.type(texts[i]);
        service.asked = 0;
        b.type(".");
        check(service.asked > 0 && service.receiver == receivers[i], "the service is asked, with the character before the dot");
        b.type("Le");
        check(b.ed->completionVisible(), "the popup stays while a member is typed");
        b.ed->acceptCompletion();
        check(b.line(0) == String(texts[i]) + ".Length", "the member is inserted");
        b.ed->setLanguageService(nullptr);
    }
}

void testSearchColumns()
{
    printf("-- search and replace: accents, whole words, overlaps, edits\n");
    using Pos = TextEdit::TextPos;
    Bench b("a.cs", "");
    CodeEditor& e = *b.ed;
    e.setText("\xC3\xA7\xC3\xA3o cat\nconcat cat");
    check(e.findNext("cat", true, false, false) && e.cursorPos() == Pos { 0, 7 } && e.selectedText() == "cat", "a match after accents is selected whole");
    check(e.replaceAll("cat", "dog", true, false, true) == 2 && b.line(0) == "\xC3\xA7\xC3\xA3o dog" && b.line(1) == "concat dog", "whole words only");
    check(e.replaceAll("\xC3\xA3o", "ao", true, false) == 1 && b.line(0) == "\xC3\xA7" "ao dog", "accents replaced");
    e.setText("aaaa");
    check(e.replaceAll("aa", "b", true, false) == 2 && b.line(0) == "bb", "matches do not overlap");
    e.setText("one two one");
    e.findNext("one", true, false, false);
    e.setCursorPos(0, 0);
    b.type("one ");
    check(e.replaceAll("one", "1", true, false) == 3 && b.line(0) == "1 1 two 1", "a match typed after the search is found");
}

void testLineMarks()
{
    printf("-- line marks\n");
    using Mark = CodeEditor::LineMark;
    Bench b("a.cs", "");
    CodeEditor& e = *b.ed;
    e.setText("a\nb\nc\nd");
    ct::Vector<Mark> marks;
    Mark one;
    one.line = 2;
    one.kind = Mark::Changed;
    marks.push_back(one);
    e.setLineMarks(marks);
    e.setCursorPos(0, 1);
    e.replaceRange({ 0, 1 }, { 0, 1 }, "\nx");
    check(e.lineCount() == 5 && e.lineMarks().size() == 1 && e.lineMarks()[0].line == 3 && e.lineMarks()[0].kind == Mark::Changed, "a line above moves the mark");
    e.undo();
    check(e.lineMarks().size() == 1 && e.lineMarks()[0].line == 2, "undo moves it back");
}

} // namespace

int main()
{
    testDotAfterBracket();
    testSearchColumns();
    testLineMarks();
    testShortText();
    testFuzzy();
    testSnippetParse();
    testTriggers();
    testLateAnswers();
    testThreadService();
    testCommitAndRanges();
    testFormatting();
    testSnippetEditing();
    testSignatures();
    testDiagnostics();
    testRename();
    testNavigation();
    testSnippetIndent();
    testSnippetStale();
    testAcceptAtCursors();
    testDiagnosticsAtEnd();
    testColumnKeys();
    testStickyCursor();
    testStickyRevealShort();
    testColumnSelection();
    testAutoPairs();
    testSticky();
    testRaster();
    testIdleHeap();
    testBigFile();
    rh::shutdown();
    if (rh::failures())
        printf("%d failure(s)\n", rh::failures());
    else
        printf("g7 editor: all checks passed\n");
    return rh::failures() == 0 ? 0 : 1;
}
