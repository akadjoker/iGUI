// G3: every highlighter (the dedicated lexers and the declarative languages), driven over hostile text: lines of every shape chained
// through their lexer state, strings and comments that never close, bytes that are not UTF-8, NUL, very long lines and many spans. The
// spans of a line must be inside the line, in order, non-overlapping and non-empty; a state is a number the next line can take;
// foldDelta answers for any line; colours can be set; the line cache walks forward the same way as a full pass.
// No standard library: ct and C only.

#include <igui/Syntax.hpp>

#include <stdio.h>
#include <string.h>

using namespace ig::syntax;
using ct::String;

namespace
{

int gFailures = 0;

void check(bool ok, const char* what)
{
    if (!ok)
    {
        ++gFailures;
        printf("FAIL %s\n", what);
    }
}

String repeat(const char* unit, int n)
{
    String s;
    for (int i = 0; i < n; ++i) s += unit;
    return s;
}

ct::Vector<String> hostileLines()
{
    ct::Vector<String> v;
    v.push_back(String());
    v.push_back(String(" "));
    v.push_back("int main(int argc, char** argv) { return 0; }");
    v.push_back("#include <stdio.h> // a comment");
    v.push_back("/* a block comment that opens");
    v.push_back("   and goes on */ int after = 1;");
    v.push_back("\"a string that never closes");
    v.push_back("'c' '\\n' '\\'' '");
    v.push_back("0x1F 0b101 1.5e-3 .5 5. 1_000 08 0xZZ 1e 1e+ 0x");
    v.push_back("R\"x(raw\nstring)x\"");
    v.push_back("\"\\\"escaped\\\\\" and \"next\"");
    v.push_back("def f(x): return x ** 2  # comment");
    v.push_back("\"\"\"triple quoted");
    v.push_back("still in it\"\"\" and out");
    v.push_back("@decorator [[attr]] #define X 1");
    v.push_back("--[[ lua long comment");
    v.push_back("]] print('x') -- line");
    v.push_back("local s = [==[ long string");
    v.push_back("]==] end");
    v.push_back("<?xml version=\"1.0\"?> <a b='c'>text</a> <!-- c -->");
    v.push_back("SELECT * FROM t WHERE a = 'x' AND b <> 2; -- sql");
    v.push_back("{\"k\": [1, 2.5, true, null, \"v\"]}");
    v.push_back("func main() { fmt.Println(`raw`) }");
    v.push_back("uniform vec3 p; void main() { gl_FragColor = vec4(1.0); }");
    v.push_back("Function F%(a%, b$) Return a% + Len(b$) End Function ; rem");
    v.push_back("a\x80\x80 b\xC0\x80 c\xED\xA0\x80 d\xE2\x82 e\xFF\xFE f\xF8\x88\x80\x80\x80 g\xF0\x9F");
    v.push_back(String("with\0nul and \"str\0ing\" /*c\0c*/", 31));
    v.push_back("\x01\x02\x07\x08\x1B\x7F tab\there\r");
    v.push_back("\xE2\x80\x8B\xEF\xBB\xBF \xF0\x9F\x98\x80 \xD7\x90\xD7\x91 \"\xF0\x9F\x98\x80\" /*\xF0\x9F\x98\x80*/");
    v.push_back(repeat("(", 5000));
    v.push_back(repeat("{[(", 3000) + repeat(")]}", 3000));
    v.push_back(repeat("word ", 20000));
    v.push_back(repeat("\"a\" ", 20000));
    v.push_back(repeat("+-*/=<>!&|^~%", 3000));
    v.push_back(repeat("/", 50000));
    v.push_back(repeat("*/", 20000));
    v.push_back(repeat("0123456789", 20000));
    v.push_back(repeat("\\", 20000));
    v.push_back("/*" + repeat("x", 100000));
    v.push_back(repeat("x", 100000) + "*/");
    return v;
}

void checkSpans(const SyntaxHighlighter::HighlightResult& r, size_t length, const char* who)
{
    int last = 0;
    bool ok = true;
    for (size_t i = 0; i < r.spans.size(); ++i)
    {
        const SyntaxHighlighter::Span& s = r.spans[i];
        if (s.startCol < 0 || s.endCol <= s.startCol || static_cast<size_t>(s.endCol) > length || s.startCol < last) ok = false;
        if (static_cast<int>(s.type) < 0 || static_cast<int>(s.type) >= SyntaxHighlighter::TokenTypeCount) ok = false;
        last = s.endCol;
    }
    if (!ok)
    {
        char what[160];
        snprintf(what, sizeof what, "%s: the spans of a line are inside it, in order, not empty (%zu spans, %zu bytes)", who, r.spans.size(), length);
        check(false, what);
    }
}

void drive(SyntaxHighlighter& hl, const char* who)
{
    const ct::Vector<String> lines = hostileLines();
    int state = 0;
    for (int pass = 0; pass < 2; ++pass)
        for (size_t i = 0; i < lines.size(); ++i)
        {
            const SyntaxHighlighter::HighlightResult r = hl.highlightLine(static_cast<int>(i), lines[i], state);
            checkSpans(r, lines[i].size(), who);
            state = r.state;
            (void) hl.foldDelta(static_cast<int>(i), lines[i]);
        }
    SyntaxHighlighter::HighlightResult odd = hl.highlightLine(-1, "x", 123456789);
    checkSpans(odd, 1, who);
    odd = hl.highlightLine(0, "\"x", -1);
    checkSpans(odd, 2, who);
    for (int t = 0; t < SyntaxHighlighter::TokenTypeCount; ++t)
    {
        const ig::Color before = hl.colorFor(static_cast<SyntaxHighlighter::TokenType>(t));
        const ig::Color light = hl.colorFor(static_cast<SyntaxHighlighter::TokenType>(t), true);
        (void) before;
        (void) light;
        hl.setColor(static_cast<SyntaxHighlighter::TokenType>(t), ig::Color(1, 2, 3, 255));
        const ig::Color after = hl.colorFor(static_cast<SyntaxHighlighter::TokenType>(t));
        check(after.r == 1 && after.g == 2 && after.b == 3, "setColor changes the colour of that token");
    }
    check(hl.languageName() != nullptr && hl.languageName()[0] != '\0', "a highlighter has a name");
    check(!hl.extensions().empty(), "a highlighter has extensions");
    (void) hl.symbolSyntax();
    (void) hl.keywordSet();
    (void) hl.typeSet();
    (void) hl.constantSet();
}

void testCache(const char* file)
{
    LineHighlightCache cache;
    SyntaxHighlighter* hl = cache.setHighlighterForFile(file);
    if (!hl)
    {
        check(false, "a highlighter for a known extension");
        return;
    }
    ct::Vector<String> lines;
    lines.push_back("int a = 1; /* open");
    lines.push_back("still comment");
    lines.push_back("end */ int b;");
    lines.push_back("int c;");
    auto at = [&](int i) -> const String& { return lines[static_cast<size_t>(i)]; };
    cache.rehighlightAll(static_cast<int>(lines.size()), at);
    const SyntaxHighlighter::HighlightResult before = cache.highlightLine(3, lines[3]);
    lines[0] = "int a = 1; // closed";
    cache.rehighlightFrom(0, static_cast<int>(lines.size()), at);
    const SyntaxHighlighter::HighlightResult after = cache.highlightLine(1, lines[1]);
    cache.rehighlightAll(static_cast<int>(lines.size()), at);
    const SyntaxHighlighter::HighlightResult full = cache.highlightLine(1, lines[1]);
    check(after.spans.size() == full.spans.size() && after.state == full.state, "walking forward from the edit is a full pass");
    (void) before;
    cache.rehighlightFrom(-5, 100, [&](int i) -> const String& { return lines[static_cast<size_t>(i) % lines.size()]; });
    cache.markDirty();
    check(cache.dirty(), "markDirty");
    cache.clear();
    cache.setHighlighter(nullptr);
    check(cache.highlightLine(0, "x").spans.empty(), "no highlighter, no spans");
    cache.rehighlightAll(3, at);
    cache.rehighlightFrom(0, 3, at);
    check(cache.setHighlighterForFile("noextension") == nullptr, "no extension, no highlighter");
    check(cache.setHighlighterForFile("a.unknownext") == nullptr, "an extension nobody knows, no highlighter");
}

} // namespace

int main()
{
    const char* files[] = {"a.c", "a.cpp", "a.hpp", "a.inl", "a.py", "a.pyi", "a.js", "a.ts", "a.tsx", "a.lua", "a.glsl", "a.frag", "a.comp",
            "a.java", "a.bb", "a.bmx", "a.decls", "a.json", "a.sql", "a.go", "A.CPP", "a.xml", "a.html", "a.css", "a.md", "a.rs", "a.cs",
            "a.zp", "a.zc", "a.sh", "a.yaml", "a.toml", "a.ini", "a.cmake", "a.txt", "a.php", "a.rb", "a.kt", "a.swift", "a.pas", "a.bas"};
    int made = 0;
    for (const char* f: files)
    {
        SyntaxHighlighter* hl = makeHighlighterForFile(f);
        if (!hl) continue;
        ++made;
        drive(*hl, f);
        delete hl;
    }
    check(made >= 18, "the dedicated lexers and the declarative languages are all made");

    SyntaxLanguage custom;
    custom.name = "Custom";
    custom.extensions.push_back("cst");
    custom.keywords.push_back("when");
    custom.keywords.push_back("then");
    custom.types.push_back("num");
    custom.constants.push_back("nil");
    custom.lineComment = "#";
    custom.blockCommentStart = "{-";
    custom.blockCommentEnd = "-}";
    custom.caseSensitive = false;
    custom.verbatimPrefix = "@";
    custom.rawQuote = '`';
    registerLanguage(custom);
    SyntaxHighlighter* hl = makeHighlighterForFile("x.CST");
    check(hl != nullptr, "a registered language is found by its extension in any case");
    if (hl)
    {
        drive(*hl, "custom");
        const SyntaxHighlighter::HighlightResult r = hl->highlightLine(0, "WHEN x THEN nil # c", 0);
        bool keyword = false, constant = false, comment = false;
        for (size_t i = 0; i < r.spans.size(); ++i)
        {
            keyword = keyword || r.spans[i].type == SyntaxHighlighter::TokenType::Keyword;
            constant = constant || r.spans[i].type == SyntaxHighlighter::TokenType::Constant;
            comment = comment || r.spans[i].type == SyntaxHighlighter::TokenType::Comment;
        }
        check(keyword && constant && comment, "a case-insensitive language finds its keywords, constants and comments");
        delete hl;
    }
    testCache("a.cpp");
    testCache("a.py");
    testCache("a.json");
    if (gFailures)
    {
        printf("%d FAILED\n", gFailures);
        return 1;
    }
    printf("syntax: %d highlighters driven over hostile lines\n", made + 1);
    return 0;
}
