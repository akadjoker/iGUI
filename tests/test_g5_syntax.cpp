// G5: C# and Java in the code editor. Every line of tests/data/g5/Sample.cs (taken from zenc's test programs) and
// Sample.java is checked against the token kind expected for each byte (Sample.*.kinds); the forms of the task are also
// checked one by one; multi-line states survive edits in the middle; long lines and long files stay linear; broken files
// end; the line states and fold deltas of a file are made without the heap and an idle editor does not allocate; the
// outline of both files. `--dump` prints each line with its kinds (to review a change of the lexers); G5_SHOTS=<dir>
// writes a picture of each sample in the editor (PPM; tools/ppm2png.py makes PNG).
// No standard library: ct and C only.

#include "AllocCounter.hpp"
#include "RasterScreen.hpp"

#include <igui/Symbols.hpp>
#include <igui/Syntax.hpp>
#include <igui/widgets/CodeEditor.hpp>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

namespace
{

using ig::syntax::CSharpHighlighter;
using ig::syntax::JavaHighlighter;
using ig::syntax::LineHighlightCache;
using ig::syntax::Symbol;
using ig::syntax::SymbolKind;
using ig::syntax::SymbolSyntax;
using SH = ig::syntax::SyntaxHighlighter;
using TT = SH::TokenType;
using ct::String;
using rh::check;

bool gDump = false;

String readFile(const char* name)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s", IGUI_G5_DATA_DIR, name);
    String text;
    FILE* f = fopen(path, "rb");
    if (!f)
    {
        printf("  cannot read %s\n", path);
        check(false, "the sample file is there");
        return text;
    }
    char buf[4096];
    size_t got;
    while ((got = fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, got);
    fclose(f);
    return text;
}

ct::Vector<String> splitLines(const String& text)
{
    ct::Vector<String> lines;
    size_t start = 0;
    for (size_t i = 0; i <= text.size(); ++i)
    {
        if (i < text.size() && text[i] != '\n') continue;
        size_t n = i - start;
        if (n > 0 && text[start + n - 1] == '\r') --n;
        if (i < text.size() || n > 0) lines.push_back(text.substr(start, n));
        start = i + 1;
    }
    return lines;
}

char kindChar(TT t)
{
    switch (t)
    {
    case TT::Default: return ' ';
    case TT::Keyword: return 'K';
    case TT::Type: return 'T';
    case TT::String: return 'S';
    case TT::Number: return 'N';
    case TT::Comment: return 'C';
    case TT::Preprocessor: return 'P';
    case TT::Operator: return 'O';
    case TT::Function: return 'F';
    case TT::Constant: return 'L';
    case TT::Attribute: return 'A';
    case TT::Bracket: return 'B';
    case TT::MatchedBracket: return 'M';
    case TT::Error: return 'E';
    case TT::CommentTag: return 'D';
    }
    return '?';
}

String trimRight(String s)
{
    while (!s.empty() && s[s.size() - 1] == ' ') s.resize(s.size() - 1);
    return s;
}

String maskOf(const SH::HighlightResult& r, size_t length)
{
    String mask;
    for (size_t i = 0; i < length; ++i) mask += ' ';
    for (size_t k = 0; k < r.spans.size(); ++k)
        for (int c = r.spans[k].startCol; c < r.spans[k].endCol && c < static_cast<int>(length); ++c)
            mask[static_cast<size_t>(c)] = kindChar(r.spans[k].type);
    return trimRight(mask);
}

// Each line highlighted from the state the previous one ended in.
ct::Vector<SH::HighlightResult> highlightAll(const SH& hl, const ct::Vector<String>& lines)
{
    ct::Vector<SH::HighlightResult> out;
    int state = 0;
    for (size_t i = 0; i < lines.size(); ++i)
    {
        out.push_back(hl.highlightLine(static_cast<int>(i), lines[i], state));
        state = out.back().state;
    }
    return out;
}

// ── the kind of every byte, against the .kinds file ─────────────────────

void testKinds(const SH& hl, const char* source, const char* kinds)
{
    printf("%s: the kind of every token, line by line\n", source);
    const ct::Vector<String> lines = splitLines(readFile(source));
    const ct::Vector<String> expected = splitLines(readFile(kinds));
    const ct::Vector<SH::HighlightResult> got = highlightAll(hl, lines);
    check(!lines.empty() && lines.size() == expected.size(), "a line of kinds for every line of the sample");
    int wrong = 0;
    for (size_t i = 0; i < lines.size(); ++i)
    {
        const String mask = maskOf(got[i], lines[i].size());
        if (gDump) printf("%4zu |%s\n     |%s\n", i + 1, lines[i].c_str(), mask.c_str());
        const String want = i < expected.size() ? trimRight(expected[i]) : String();
        if (mask != want)
        {
            ++wrong;
            printf("  line %zu: %s\n    want |%s\n    got  |%s\n", i + 1, lines[i].c_str(), want.c_str(), mask.c_str());
        }
    }
    check(wrong == 0, "every line has the kinds of the .kinds file");
}

// ── the forms of the task, one by one ───────────────────────────────────

struct Doc
{
    ct::Vector<String> lines;
    ct::Vector<SH::HighlightResult> spans;
};

Doc load(const SH& hl, const char* source)
{
    Doc d;
    d.lines = splitLines(readFile(source));
    d.spans = highlightAll(hl, d.lines);
    return d;
}

int lineWith(const Doc& d, const char* text)
{
    for (size_t i = 0; i < d.lines.size(); ++i)
        if (strstr(d.lines[i].c_str(), text)) return static_cast<int>(i);
    printf("  no line has \"%s\"\n", text);
    return -1;
}

TT kindAt(const SH::HighlightResult& r, int col)
{
    for (size_t k = 0; k < r.spans.size(); ++k)
        if (r.spans[k].startCol <= col && col < r.spans[k].endCol) return r.spans[k].type;
    return TT::Default;
}

// Every byte of the `nth` (from 0) `token` on the first line that has `where` is of kind `want`.
void expectKind(const Doc& d, const char* where, const char* token, int nth, TT want, const char* what)
{
    const int line = lineWith(d, where);
    bool ok = line >= 0;
    if (ok)
    {
        const char* text = d.lines[static_cast<size_t>(line)].c_str();
        const char* at = strstr(text, token);
        for (int k = 0; k < nth && at; ++k) at = strstr(at + 1, token);
        ok = at != nullptr;
        if (ok)
            for (size_t c = 0; c < strlen(token); ++c)
                if (kindAt(d.spans[static_cast<size_t>(line)], static_cast<int>(at - text + c)) != want)
                {
                    printf("  \"%s\" in \"%s\": byte %zu is %c, not %c\n", token, text, c, kindChar(kindAt(d.spans[static_cast<size_t>(line)], static_cast<int>(at - text + c))), kindChar(want));
                    ok = false;
                    break;
                }
    }
    check(ok, what);
}

// The token is one span of its own: [start, end) exactly.
void expectSpan(const Doc& d, const char* where, const char* token, TT want, const char* what)
{
    const int line = lineWith(d, where);
    bool ok = false;
    if (line >= 0)
    {
        const char* text = d.lines[static_cast<size_t>(line)].c_str();
        const char* at = strstr(text, token);
        if (at)
        {
            const int start = static_cast<int>(at - text), end = start + static_cast<int>(strlen(token));
            const SH::HighlightResult& r = d.spans[static_cast<size_t>(line)];
            for (size_t k = 0; k < r.spans.size(); ++k)
                ok = ok || (r.spans[k].startCol == start && r.spans[k].endCol == end && r.spans[k].type == want);
        }
    }
    check(ok, what);
}

void testCSharpForms()
{
    printf("c#: the forms one by one\n");
    CSharpHighlighter hl;
    const Doc d = load(hl, "Sample.cs");
    // contextual keywords only where they are keywords
    expectKind(d, "var x = 1;", "var", 0, TT::Keyword, "var as a type is a keyword");
    expectKind(d, "int var = 2;", "var", 0, TT::Default, "var as a name is a name");
    expectKind(d, "int value = 3;", "value", 0, TT::Default, "value outside a setter is a name");
    expectKind(d, "int @if = var + value;", "@if", 0, TT::Default, "@if is a name");
    expectKind(d, "int @if = var + value;", "value", 0, TT::Default, "value in a method is a name");
    expectKind(d, "set => count = value * 2;", "set", 0, TT::Keyword, "set of an expression-bodied setter");
    expectKind(d, "set => count = value * 2;", "value", 0, TT::Keyword, "value in an expression-bodied setter");
    expectKind(d, "count = value;", "value", 0, TT::Keyword, "value in a setter whose { is on the next line");
    expectKind(d, "get => count;", "get", 0, TT::Keyword, "get =>");
    expectKind(d, "{ get; init; }", "init", 0, TT::Keyword, "init;");
    expectKind(d, "string Name { get; }", "get", 0, TT::Keyword, "get; in an interface");
    expectKind(d, "public record Person", "record", 0, TT::Keyword, "record");
    expectKind(d, "public record struct Pair", "struct", 0, TT::Keyword, "record struct");
    expectKind(d, "case int i when i > 10", "when", 0, TT::Keyword, "when in a case");
    expectKind(d, "where T : IComparable<T>", "where", 0, TT::Keyword, "where of a constraint");
    expectKind(d, "x is not null and > 0 or < -5", "not", 0, TT::Keyword, "not in a pattern");
    expectKind(d, "x is not null and > 0 or < -5", "and", 0, TT::Keyword, "and in a pattern");
    expectKind(d, "x is not null and > 0 or < -5", "or", 0, TT::Keyword, "or in a pattern");
    expectKind(d, "x is not null and > 0 or < -5", "null", 0, TT::Constant, "null");
    expectKind(d, "with { Age = 4 }", "with", 0, TT::Keyword, "with");
    expectKind(d, "nameof(Main)", "nameof", 0, TT::Keyword, "nameof");
    expectKind(d, "static async", "async", 0, TT::Keyword, "async");
    expectKind(d, "await System", "await", 0, TT::Keyword, "await");
    expectKind(d, "var evens = from n", "from", 0, TT::Keyword, "from of a query");
    expectKind(d, "var evens = from n", "where", 0, TT::Keyword, "where of a query");
    expectKind(d, "var evens = from n", "select", 0, TT::Keyword, "select of a query");
    // built-in types and constants
    expectKind(d, "public List<Dictionary<string, int>> Table", "string", 0, TT::Type, "string");
    expectKind(d, "long big = ", "long", 0, TT::Type, "long");
    expectKind(d, "Console.WriteLine(@\"C:", "Console", 0, TT::Default, "a class name");
    expectKind(d, "Console.WriteLine(@\"C:", "WriteLine", 0, TT::Function, "a call");
    // strings
    expectSpan(d, "char c = 'a'", "'a'", TT::String, "a char");
    expectSpan(d, "char c = 'a'", "'\\n'", TT::String, "an escaped char");
    expectSpan(d, "char c = 'a'", "'\\''", TT::String, "an escaped quote");
    expectSpan(d, "Console.WriteLine(@\"C:", "@\"C:\\games\\save.txt\"", TT::String, "a verbatim string with backslashes");
    expectSpan(d, "Console.WriteLine(@\"C:", "@\"say \"\"hi\"\"\"", TT::String, "a verbatim string with \"\" inside");
    expectKind(d, "#..@#", "#..@#", 0, TT::String, "a verbatim string over lines (not a directive)");
    expectKind(d, "#####\";", "#####\"", 0, TT::String, "the end of a verbatim string");
    expectKind(d, "string s1 = $\"", "$\"v=", 0, TT::String, "an interpolated string");
    expectKind(d, "string s1 = $\"", "x", 1, TT::Default, "the code of a hole");
    expectKind(d, "string s1 = $\"", "4", 0, TT::Number, "the alignment of a hole");
    expectKind(d, "string s1 = $\"", ":D3", 0, TT::String, "the format of a hole");
    expectKind(d, "string s1 = $\"", "{{literal}}", 0, TT::String, "{{ }} in an interpolated string");
    expectKind(d, "string s1 = $\"", ">", 0, TT::Operator, "an operator in a hole");
    expectKind(d, "string s1 = $\"", "\"pos\"", 0, TT::String, "a string in a hole");
    expectKind(d, "string s1 = $\"", "Kind", 0, TT::Function, "a call in a hole");
    expectKind(d, "string s2 = $@\"", "map", 0, TT::Default, "a hole of a verbatim interpolated string");
    expectKind(d, "second {x + 1} line", "second ", 0, TT::String, "a verbatim interpolated string over lines");
    expectKind(d, "second {x + 1} line", "+", 0, TT::Operator, "its hole on the next line");
    expectKind(d, "second {x + 1} line", "1", 0, TT::Number, "a number in that hole");
    expectKind(d, "raw \"quoted\" text", "raw \"quoted\" text", 0, TT::String, "a raw string over lines");
    expectKind(d, "{\"name\": \"{{x}}\"", "{\"name\": \"", 0, TT::String, "single braces are text in $$\"\"\"");
    expectKind(d, "{\"name\": \"{{x}}\"", "{{", 0, TT::Bracket, "{{ opens a hole in $$\"\"\"");
    expectKind(d, "{\"name\": \"{{x}}\"", "x", 0, TT::Default, "the code of a $$ hole");
    expectKind(d, "{\"name\": \"{{x}}\"", "*", 0, TT::Operator, "an operator in a $$ hole");
    expectKind(d, "string s5 = $\"outer", "inner ", 0, TT::String, "an interpolated string in a hole");
    expectKind(d, "string s6 = $\"hole", "@\"verbatim", 0, TT::String, "a verbatim string opened in a hole");
    expectKind(d, "inside\"} end\";", "inside\"", 0, TT::String, "that verbatim string on the next line");
    expectKind(d, "inside\"} end\";", "}", 0, TT::Bracket, "then the hole closes");
    expectKind(d, "inside\"} end\";", " end\"", 0, TT::String, "and the outer string goes on");
    // numbers
    expectSpan(d, "long big = ", "0xFF_FFul", TT::Number, "hex with _ and ul");
    expectSpan(d, "long big = ", "1_000L", TT::Number, "L");
    expectSpan(d, "long big = ", "0x1Fu", TT::Number, "u");
    expectSpan(d, "double d = ", "1.5e-3", TT::Number, "an exponent");
    expectSpan(d, "double d = ", "2d", TT::Number, "d");
    expectSpan(d, "double d = ", "3.0f", TT::Number, "f");
    expectSpan(d, "double d = ", "4m", TT::Number, "m");
    expectKind(d, "double d = ", ".5", 1, TT::Number, "a leading dot");
    expectSpan(d, "static volatile int v", "0b1011", TT::Number, "binary");
    expectSpan(d, "static int Old()", "0b_1111_0000", TT::Number, "binary with _");
    // comments, doc comments, preprocessor
    expectKind(d, "/// <summary>A point", "///", 0, TT::Comment, "///");
    expectSpan(d, "/// <summary>A point", "<summary>", TT::CommentTag, "a doc tag");
    expectKind(d, "/// <summary>A point", "A point with ", 0, TT::Comment, "doc text");
    expectSpan(d, "/// <summary>A point", "<see cref=\"X\"/>", TT::CommentTag, "a doc tag with an attribute");
    expectSpan(d, "/// <param name=", "<param name=\"x\">", TT::CommentTag, "a param tag");
    expectKind(d, "#nullable enable", "#nullable enable", 0, TT::Preprocessor, "#nullable");
    expectKind(d, "#pragma warning", "#pragma warning disable CS0168", 0, TT::Preprocessor, "#pragma");
    expectKind(d, "#pragma warning", "// unused", 0, TT::Comment, "a comment after a directive");
    expectKind(d, "#region fields", "#region fields", 0, TT::Preprocessor, "#region with its name");
    expectKind(d, "#endregion", "#endregion", 0, TT::Preprocessor, "#endregion");
    expectKind(d, "/* a comment", "/* a comment", 0, TT::Comment, "a block comment");
    expectKind(d, "over lines */", "over lines */", 0, TT::Comment, "a block comment over lines");
    expectKind(d, "over lines */", "WriteLine", 0, TT::Function, "code after it");
    // attributes, generics
    expectSpan(d, "[Obsolete(\"x\")]", "Obsolete", TT::Attribute, "an attribute with arguments");
    expectSpan(d, "[Obsolete(\"x\")]", "\"x\"", TT::String, "its argument");
    expectSpan(d, "[Serializable, NoAlloc]", "Serializable", TT::Attribute, "an attribute");
    expectSpan(d, "[Serializable, NoAlloc]", "NoAlloc", TT::Attribute, "a second attribute in the section");
    expectSpan(d, "[MethodImpl(", "MethodImpl", TT::Attribute, "[MethodImpl(...)]");
    expectKind(d, "[MethodImpl(", "MethodImplOptions", 0, TT::Default, "the argument of MethodImpl");
    expectKind(d, "public int this[int i]", "int", 1, TT::Type, "an indexer's [ is not an attribute");
    expectKind(d, "public List<Dictionary<string, int>> Table", "<", 0, TT::Bracket, "< of a generic");
    expectKind(d, "public List<Dictionary<string, int>> Table", "<", 1, TT::Bracket, "a nested <");
    expectKind(d, "public List<Dictionary<string, int>> Table", ">>", 0, TT::Bracket, ">> closing two generics");
    expectKind(d, "public static T Max<T>", "Max", 0, TT::Function, "a generic method");
    expectKind(d, "where T : IComparable<T>", "<", 1, TT::Bracket, "a generic in a constraint");
    expectKind(d, "case int i when i > 10", ">", 0, TT::Operator, "a comparison is an operator");
    expectKind(d, "public static Vec2 operator +", "+", 0, TT::Operator, "operator +");
}

void testJavaForms()
{
    printf("java: the forms one by one\n");
    JavaHighlighter hl;
    const Doc d = load(hl, "Sample.java");
    expectKind(d, "Hello, \"world\"", "Hello, \"world\"", 0, TT::String, "a text block over lines");
    expectKind(d, "with \\\"\"\" inside", "with \\\"\"\" inside", 0, TT::String, "an escaped \"\"\" in a text block");
    expectKind(d, "            \"\"\";", "\"\"\"", 0, TT::String, "the end of the text block");
    expectSpan(d, "    @Override", "@Override", TT::Attribute, "@Override");
    expectSpan(d, "@SuppressWarnings", "@SuppressWarnings", TT::Attribute, "an annotation with arguments");
    expectSpan(d, "@interface Tag", "@interface", TT::Keyword, "@interface");
    expectKind(d, "record Circle(", "record", 0, TT::Keyword, "record");
    expectKind(d, "public sealed interface", "sealed", 0, TT::Keyword, "sealed");
    expectKind(d, "public sealed interface", "permits", 0, TT::Keyword, "permits");
    expectSpan(d, "non-sealed class Square", "non-sealed", TT::Keyword, "non-sealed");
    expectKind(d, "var list = List.of", "var", 0, TT::Keyword, "var as a type");
    expectKind(d, "int var = 1;", "var", 0, TT::Default, "var as a name");
    expectKind(d, "int yield = 2;", "yield", 0, TT::Default, "yield as a name");
    expectKind(d, "int record = 3;", "record", 0, TT::Default, "record as a name");
    expectKind(d, "yield \"int \"", "yield", 0, TT::Keyword, "yield in a switch");
    expectKind(d, "case Circle c when", "when", 0, TT::Keyword, "when of a guard");
    expectSpan(d, "case Circle c ->", "->", TT::Operator, "the switch arrow");
    expectSpan(d, "static final long BIG", "0xFFFF_FFFFL", TT::Number, "hex with _ and L");
    expectSpan(d, "static final long BIG", "1_000_000L", TT::Number, "_ and L");
    expectSpan(d, "static final long BIG", "0b1010", TT::Number, "binary");
    expectSpan(d, "static final double D", "2d", TT::Number, "d");
    expectSpan(d, "static final double D", "3.0f", TT::Number, "f");
    expectSpan(d, "static final double D", "0x1.8p1", TT::Number, "a hex float");
    expectSpan(d, " * @param <T>", "@param", TT::CommentTag, "@param in Javadoc");
    expectKind(d, " * @param <T>", "the kind, see ", 0, TT::Comment, "Javadoc text");
    expectSpan(d, " * @param <T>", "{@link Shape}", TT::CommentTag, "{@link}");
    expectSpan(d, " * @author", "<b>", TT::CommentTag, "html in Javadoc");
    expectKind(d, "public static <T extends", "<", 0, TT::Bracket, "a type parameter list");
    expectKind(d, "List<? extends T> xs", "<", 1, TT::Bracket, "a wildcard");
    expectKind(d, "public static <T extends", "max", 0, TT::Function, "a generic method");
    expectKind(d, "x.compareTo(best) > 0", ">", 0, TT::Operator, "a comparison");
    expectKind(d, "comment */ System", "System", 0, TT::Default, "code after a block comment");
}

// ── multi-line states survive edits ─────────────────────────────────────

bool sameSpans(const SH::HighlightResult& a, const SH::HighlightResult& b)
{
    if (a.spans.size() != b.spans.size() || a.state != b.state) return false;
    for (size_t k = 0; k < a.spans.size(); ++k)
        if (a.spans[k].startCol != b.spans[k].startCol || a.spans[k].endCol != b.spans[k].endCol || a.spans[k].type != b.spans[k].type) return false;
    return true;
}

// The cache, walked forward from the edited line, colours every line as a full pass does.
bool cacheAgrees(LineHighlightCache& cache, const SH& hl, const ct::Vector<String>& lines, int edited)
{
    cache.rehighlightFrom(edited, static_cast<int>(lines.size()), [&](int i) -> const String& { return lines[static_cast<size_t>(i)]; });
    const ct::Vector<SH::HighlightResult> fresh = highlightAll(hl, lines);
    for (size_t i = 0; i < lines.size(); ++i)
        if (!sameSpans(cache.highlightLine(static_cast<int>(i), lines[i]), fresh[i]))
        {
            printf("  line %zu differs after an edit of line %d: %s\n", i + 1, edited + 1, lines[i].c_str());
            return false;
        }
    return true;
}

void editAndCompare(const char* lang, LineHighlightCache& cache, const SH& hl, ct::Vector<String>& lines, const char* where, const char* from, const char* to, const char* what)
{
    int line = -1;
    for (size_t i = 0; i < lines.size() && line < 0; ++i)
        if (strstr(lines[i].c_str(), where)) line = static_cast<int>(i);
    if (line < 0)
    {
        check(false, what);
        return;
    }
    String& text = lines[static_cast<size_t>(line)];
    const char* at = strstr(text.c_str(), from);
    if (!at)
    {
        check(false, what);
        return;
    }
    const size_t pos = static_cast<size_t>(at - text.c_str());
    text = text.substr(0, pos) + to + text.substr(pos + strlen(from));
    char label[200];
    snprintf(label, sizeof label, "%s: %s", lang, what);
    check(cacheAgrees(cache, hl, lines, line), label);
}

void testEditsKeepStates()
{
    printf("multi-line states survive edits in the middle\n");
    {
        CSharpHighlighter* hl = new CSharpHighlighter();
        LineHighlightCache cache;
        cache.setHighlighter(hl);
        ct::Vector<String> lines = splitLines(readFile("Sample.cs"));
        cache.rehighlightAll(static_cast<int>(lines.size()), [&](int i) -> const String& { return lines[static_cast<size_t>(i)]; });
        editAndCompare("c#", cache, *hl, lines, "#..@#", "..", "..x..", "typing inside a verbatim string");
        editAndCompare("c#", cache, *hl, lines, "#####\";", "\";", ";", "taking the end of a verbatim string away");
        editAndCompare("c#", cache, *hl, lines, "#####;", "#####;", "#####\";", "and putting it back");
        editAndCompare("c#", cache, *hl, lines, "public double X, Y;", "public", "/* public", "opening a comment in the middle");
        editAndCompare("c#", cache, *hl, lines, "/* public double X, Y;", "/* ", "", "and closing it again");
        editAndCompare("c#", cache, *hl, lines, "raw \"quoted\" text", "quoted", "\"\"\" quoted", "closing a raw string early");
        editAndCompare("c#", cache, *hl, lines, "raw \"\"\"", "\"\"\" ", "", "and opening it again");
        editAndCompare("c#", cache, *hl, lines, "string s6 = $\"hole", "@\"verbatim", "@\"verb{a}tim", "typing in a verbatim string opened in a hole");
        editAndCompare("c#", cache, *hl, lines, "inside\"} end\";", "inside\"", "inside", "taking away the end of the verbatim string in the hole");
        editAndCompare("c#", cache, *hl, lines, "inside} end\";", "inside", "inside\"", "and putting it back");
        editAndCompare("c#", cache, *hl, lines, "second {x + 1} line", "{x + 1}", "{x + ", "leaving a hole open over lines");
        editAndCompare("c#", cache, *hl, lines, "second {x + ", "{x + ", "{x + 1}", "and closing it");
        editAndCompare("c#", cache, *hl, lines, "set => count = value * 2;", "set => count = value * 2;", "set", "a setter whose body moves to the next line");
    }
    {
        JavaHighlighter* hl = new JavaHighlighter();
        LineHighlightCache cache;
        cache.setHighlighter(hl);
        ct::Vector<String> lines = splitLines(readFile("Sample.java"));
        cache.rehighlightAll(static_cast<int>(lines.size()), [&](int i) -> const String& { return lines[static_cast<size_t>(i)]; });
        editAndCompare("java", cache, *hl, lines, "Hello, \"world\"", "Hello", "\"\"\"Hello", "closing a text block early");
        editAndCompare("java", cache, *hl, lines, "\"\"\"Hello, \"world\"", "\"\"\"Hello", "Hello", "and opening it again");
        editAndCompare("java", cache, *hl, lines, " * Shapes and their areas.", "areas.", "areas. */", "closing Javadoc early");
        editAndCompare("java", cache, *hl, lines, " * Shapes and their areas. */", " */", "", "and opening it again");
        editAndCompare("java", cache, *hl, lines, "/* a block", "/* a block", "a block", "taking a comment's start away");
    }
}

// The same through the retained CodeEditor: lines added and taken in the middle of a multi-line string.
class ProbeEditor : public ig::retained::CodeEditor
{
public:
    using TextEdit::logicalToVisualRow;
    const ct::Vector<ColorSpan>* spansOf(int line)
    {
        return syntaxSpanCb_ ? syntaxSpanCb_(line, lineAt(line)) : nullptr;
    }
};

bool editorAgrees(ProbeEditor& ed, const SH& hl)
{
    ct::Vector<String> lines;
    for (int i = 0; i < ed.lineCount(); ++i) lines.push_back(ed.lineAt(i));
    const ct::Vector<SH::HighlightResult> fresh = highlightAll(hl, lines);
    // from the last line up: the callback stores the state of each line it colours, so top-down would
    // repair stale states on the way instead of finding them
    for (int i = ed.lineCount() - 1; i >= 0; --i)
    {
        const ct::Vector<ig::retained::TextEdit::ColorSpan>* got = ed.spansOf(i);
        const SH::HighlightResult& want = fresh[static_cast<size_t>(i)];
        bool ok = got && got->size() == want.spans.size();
        for (size_t k = 0; ok && k < want.spans.size(); ++k)
        {
            const ig::Color c = hl.colorFor(want.spans[k].type, ig::retained::Theme::instance().isLight());
            const ig::retained::TextEdit::ColorSpan& s = (*got)[k];
            ok = s.startCol == want.spans[k].startCol && s.endCol == want.spans[k].endCol && s.color.r == c.r && s.color.g == c.g && s.color.b == c.b;
        }
        if (!ok)
        {
            printf("  editor line %d differs: %s\n", i + 1, lines[static_cast<size_t>(i)].c_str());
            return false;
        }
    }
    return true;
}

int editorLineWith(ProbeEditor& ed, const char* text)
{
    for (int i = 0; i < ed.lineCount(); ++i)
        if (strstr(ed.lineAt(i).c_str(), text)) return i;
    return -1;
}

void testEditorEdits()
{
    printf("the retained editor keeps the states through lines added and taken away\n");
    rh::Harness h(1000.0f, 700.0f);
    ProbeEditor* ed = h.root()->createChild<ProbeEditor>();
    ed->setRect({ 0.0f, 0.0f, 1000.0f, 700.0f });
    ed->setHighlighterForFile("Sample.cs");
    ed->setText(readFile("Sample.cs"));
    h.relayout();
    h.frames(2);
    CSharpHighlighter hl;
    check(editorAgrees(*ed, hl), "c# editor: a full pass");
    int line = editorLineWith(*ed, "#..@#");
    ed->insertTextAt({ line, 2 }, "\"\nnew line\n\"");
    h.frames(2);
    check(editorAgrees(*ed, hl), "c# editor: a string closed and opened again over new lines");
    ed->undo();
    h.frames(2);
    check(editorAgrees(*ed, hl), "c# editor: undo");
    line = editorLineWith(*ed, "public double X, Y;");
    ed->insertTextAt({ line, 0 }, "/*\n\n");
    h.frames(2);
    check(editorAgrees(*ed, hl), "c# editor: a comment opened above lines");
    ed->setSelection({ line, 0 }, { line + 2, 0 });
    ed->clipReplaceSelection("");
    h.frames(2);
    check(editorAgrees(*ed, hl), "c# editor: and taken away");
    line = editorLineWith(*ed, "#region fields");
    const int end = editorLineWith(*ed, "#endregion");
    check(hl.foldDelta(line, ed->lineAt(line)) == 1 && hl.foldDelta(end, ed->lineAt(end)) == -1, "#region opens a fold, #endregion closes it");
    const int before = ed->logicalToVisualRow(end + 1) - ed->logicalToVisualRow(line);
    ed->foldAt(line);
    h.frames(2);
    const int after = ed->logicalToVisualRow(end + 1) - ed->logicalToVisualRow(line);
    check(ed->isFolded(line) && before == end + 1 - line && after <= 2, "#region folds to its #endregion");
    ig::retained::WidgetApp::instance().releaseSurface();
}

// ── long lines and long files ───────────────────────────────────────────

double now()
{
    timespec t;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return static_cast<double>(t.tv_sec) + static_cast<double>(t.tv_nsec) * 1e-9;
}

String repeat(const char* unit, size_t length)
{
    String s;
    while (s.size() < length) s += unit;
    s.resize(length);
    return s;
}

double timeLine(const SH& hl, const String& line)
{
    const double t0 = now();
    const SH::HighlightResult r = hl.highlightLine(0, line, 0);
    const double t = now() - t0;
    return r.spans.empty() && !line.empty() ? 1e9 : t;
}

double timeFile(const SH& hl, const ct::Vector<String>& lines, size_t count)
{
    const double t0 = now();
    int state = 0;
    size_t spans = 0;
    for (size_t i = 0; i < count; ++i)
    {
        const SH::HighlightResult r = hl.highlightLine(static_cast<int>(i), lines[i % lines.size()], state);
        state = r.state;
        spans += r.spans.size();
    }
    const double t = now() - t0;
    return spans > 0 ? t : 1e9;
}

// The best time of the half and of the whole, measured in turns: a busy machine slows both alike. More turns are taken while
// the ratio looks bad; noise goes away with them, a quadratic cost (four times) does not.
template <typename Half, typename Full>
void checkLinear(const char* what, Half timeHalf, Full timeFull)
{
    double half = 1e9, full = 1e9, ratio = 0;
    for (int run = 0; run < 15; ++run)
    {
        const double h = timeHalf(), f = timeFull();
        if (h < half) half = h;
        if (f < full) full = f;
        ratio = full / (half > 1e-9 ? half : 1e-9);
        if (run >= 2 && ratio < 3.2) break;
    }
    printf("  %-54s %8.3f ms for half, %8.3f ms for all (x%.2f)\n", what, half * 1e3, full * 1e3, ratio);
    char label[160];
    snprintf(label, sizeof label, "%s: no quadratic slowdown", what);
    check(ratio < 3.2 || full < 0.002, label);
}

void testLongLinesAndFiles()
{
    printf("a line of 100000 characters and a file of 50000 lines\n");
    CSharpHighlighter cs;
    JavaHighlighter java;
    struct Case
    {
        const SH* hl;
        const char* name;
        const char* unit;
    };
    const Case lines[] = {
        { &cs, "c#: code", "var x = $\"{a,5:F2}\" + @\"v\" + List<int>.Count + 0x1F; [A] Foo(b) " },
        { &cs, "c#: a<a<a<... (generic lookahead)", "a<" },
        { &cs, "c#: $\"{$\"{... (nested interpolation)", "$\"{" },
        { &cs, "c#: [[[[ (attribute lookahead)", "[" },
        { &cs, "c#: \"\"\"\"\"\" (quote runs)", "\"\"\"\"\"\"x" },
        { &cs, "c#: words", "value when where and not " },
        { &java, "java: code", "var x = List.<String>of(\"a\") + 0x1FL; @Ann Foo<T> f(b) -> c " },
        { &java, "java: a<a<a<...", "a<" },
    };
    for (const Case& c: lines)
    {
        const String half = repeat(c.unit, 50000), full = repeat(c.unit, 100000);
        checkLinear(c.name, [&] { return timeLine(*c.hl, half); }, [&] { return timeLine(*c.hl, full); });
    }
    const ct::Vector<String> csLines = splitLines(readFile("Sample.cs"));
    const ct::Vector<String> javaLines = splitLines(readFile("Sample.java"));
    checkLinear("c#: a file of 50000 lines (the sample over and over)", [&] { return timeFile(cs, csLines, 25000); }, [&] { return timeFile(cs, csLines, 50000); });
    checkLinear("java: a file of 50000 lines", [&] { return timeFile(java, javaLines, 25000); }, [&] { return timeFile(java, javaLines, 50000); });
    // the outline of the same files
    String big;
    for (int k = 0; k < 420; ++k)
        for (size_t i = 0; i < csLines.size(); ++i)
        {
            big += csLines[i];
            big += '\n';
        }
    const double t0 = now();
    const ct::Vector<Symbol> symbols = ig::syntax::scanSymbols(big, SymbolSyntax::CSharp);
    const double t1 = now();
    printf("  c#: the outline of %zu lines: %.1f ms, %zu symbols\n", csLines.size() * 420, (t1 - t0) * 1e3, symbols.size());
    check(!symbols.empty() && t1 - t0 < 5.0, "c#: the outline of a long file");
}

// ── broken files ────────────────────────────────────────────────────────

void testBrokenFiles()
{
    printf("broken files end and keep their spans inside the line\n");
    const char* broken[] = {
        "string s = \"never closed",
        "string s = $\"{",
        "string s = $\"{x",
        "string s = $@\"{",
        "string s = $$\"\"\"{{",
        "string s = \"\"\"",
        "string s = @\"",
        "char c = '",
        "char c = '\\",
        "x = \"\\",
        "/* open",
        "/// <summary",
        "[Attr(",
        "[",
        "List<",
        "#region",
        "#",
        "@",
        "$",
        "0x",
        "1e",
        "1_",
        "$\"{$\"{$\"{$\"{$\"{$\"{$\"{$\"{$\"{$\"{$\"{",
        "$@\"{@\"{$@\"{\"\"\"{",
        "}}}}}}",
        "set {",
        "value",
        "non-",
        "non-sealed",
        "@interface",
        "/**",
        "/** @param",
        "{@link",
        "\"\"\"",
        "'",
    };
    CSharpHighlighter cs;
    JavaHighlighter java;
    const SH* hls[] = { &cs, &java };
    for (const SH* hl: hls)
    {
        // each alone, then all chained through their states, then garbage states
        int state = 0;
        bool inside = true;
        for (const char* text: broken)
        {
            const String line(text);
            for (int start: { 0, state, -1, 0x7fffffff, 12345 })
            {
                const SH::HighlightResult r = hl->highlightLine(0, line, start);
                for (size_t k = 0; k < r.spans.size(); ++k)
                    inside = inside && r.spans[k].startCol >= 0 && r.spans[k].startCol < r.spans[k].endCol && r.spans[k].endCol <= static_cast<int>(line.size()) &&
                             (k == 0 || r.spans[k].startCol >= r.spans[k - 1].endCol);
                (void) hl->foldDelta(0, line);
                (void) hl->endState(0, line, start);
            }
            state = hl->highlightLine(0, line, state).state;
        }
        check(inside, "the spans of a broken line are inside it, in order");
        String all;
        for (const char* text: broken)
        {
            all += text;
            all += '\n';
        }
        const ct::Vector<Symbol> outline = ig::syntax::scanSymbols(all, hl == &cs ? SymbolSyntax::CSharp : SymbolSyntax::Java);
        (void) outline;
        // the end of a file that stops inside a hole
        const SH::HighlightResult r = hl->highlightLine(0, "x = $\"{", 0);
        check(r.state == hl->endState(0, "x = $\"{", 0), "endState is the state highlightLine ends in");
    }
}

// ── the heap ────────────────────────────────────────────────────────────

void testAllocations()
{
    printf("no allocation per line in the steady state\n");
    CSharpHighlighter cs;
    JavaHighlighter java;
    const ct::Vector<String> csLines = splitLines(readFile("Sample.cs"));
    const ct::Vector<String> javaLines = splitLines(readFile("Sample.java"));
    struct Case
    {
        const SH* hl;
        const ct::Vector<String>* lines;
        const char* name;
    };
    const Case cases[] = { { &cs, &csLines, "c#" }, { &java, &javaLines, "java" } };
    for (const Case& c: cases)
    {
        ct::Vector<int> states;
        states.resize(c.lines->size() * 40, 0);
        unsigned long long before = gAllocs;
        int state = 0;
        for (size_t i = 0; i < states.size(); ++i)
        {
            state = c.hl->endState(static_cast<int>(i), (*c.lines)[i % c.lines->size()], state);
            states[i] = state;
        }
        const unsigned long long stateAllocs = gAllocs - before;
        before = gAllocs;
        int folds = 0;
        for (size_t i = 0; i < states.size(); ++i) folds += c.hl->foldDelta(static_cast<int>(i), (*c.lines)[i % c.lines->size()]);
        const unsigned long long foldAllocs = gAllocs - before;
        printf("  %s: %zu lines: %llu allocations for the states, %llu for the fold deltas (net fold %d)\n", c.name, states.size(), stateAllocs, foldAllocs, folds);
        char label[120];
        snprintf(label, sizeof label, "%s: the states of a file without the heap", c.name);
        check(stateAllocs == 0, label);
        snprintf(label, sizeof label, "%s: the fold deltas without the heap", c.name);
        check(foldAllocs == 0, label);
    }
    // highlightLine: the span list grows (doubling), nothing per token: long names cost the same as short ones
    const String shortNames = repeat("ab + cd + ", 4000);
    const String longNames = repeat("a_name_longer_than_the_small_string + ", 4000);
    unsigned long long before = gAllocs;
    SH::HighlightResult r1 = cs.highlightLine(0, shortNames, 0);
    const unsigned long long shortAllocs = gAllocs - before;
    before = gAllocs;
    SH::HighlightResult r2 = cs.highlightLine(0, longNames, 0);
    const unsigned long long longAllocs = gAllocs - before;
    printf("  c#: a line of %zu spans: %llu allocations; one of %zu spans with long names: %llu\n", r1.spans.size(), shortAllocs, r2.spans.size(), longAllocs);
    check(shortAllocs <= 24 && longAllocs <= 24, "c#: highlightLine allocates only its span list");
    // the line cache of a whole file
    {
        LineHighlightCache cache;
        cache.setHighlighter(new CSharpHighlighter());
        cache.rehighlightAll(static_cast<int>(csLines.size()), [&](int i) -> const String& { return csLines[static_cast<size_t>(i)]; });
        before = gAllocs;
        cache.rehighlightAll(static_cast<int>(csLines.size()), [&](int i) -> const String& { return csLines[static_cast<size_t>(i)]; });
        cache.rehighlightFrom(40, static_cast<int>(csLines.size()), [&](int i) -> const String& { return csLines[static_cast<size_t>(i)]; });
        const unsigned long long cacheAllocs = gAllocs - before;
        printf("  c#: the line cache over the sample again: %llu allocations\n", cacheAllocs);
        check(cacheAllocs == 0, "c#: the line cache walks a file without the heap");
    }
    // an editor showing each file, idle
    const char* files[] = { "Sample.cs", "Sample.java" };
    for (const char* file: files)
    {
        rh::Harness h(1000.0f, 700.0f);
        ig::retained::CodeEditor* ed = h.root()->createChild<ig::retained::CodeEditor>();
        ed->setRect({ 0.0f, 0.0f, 1000.0f, 700.0f });
        ed->setHighlighterForFile(file);
        ed->setShowFolding(true);
        ed->setShowMinimap(true);
        ed->setText(readFile(file));
        h.relayout();
        h.frames(5);
        before = gAllocs;
        h.frames(10);
        const unsigned long long idle = gAllocs - before;
        ed->scrollToLine(60);
        h.frames(5);
        before = gAllocs;
        h.frames(10);
        const unsigned long long idleScrolled = gAllocs - before;
        printf("  %s in the editor: %llu allocations in 10 idle frames, %llu after a scroll\n", file, idle, idleScrolled);
        char label[120];
        snprintf(label, sizeof label, "%s: an idle editor does not allocate", file);
        check(idle == 0 && idleScrolled == 0, label);
        ig::retained::WidgetApp::instance().releaseSurface();
    }
}

// ── the outline ─────────────────────────────────────────────────────────

void printOutline(const ct::Vector<Symbol>& symbols)
{
    for (size_t i = 0; i < symbols.size(); ++i)
    {
        int depth = 0;
        for (int p = symbols[i].parent; p >= 0; p = symbols[static_cast<size_t>(p)].parent) ++depth;
        printf("    %*s%s %s %d-%d %s\n", depth * 2, "", ig::syntax::symbolKindName(symbols[i].kind), symbols[i].name.c_str(), symbols[i].line + 1, symbols[i].endLine + 1, symbols[i].signature.c_str());
    }
}

// The tree as text, one symbol a line: depth, kind, name, first and last line (1-based).
String outlineText(const ct::Vector<Symbol>& symbols)
{
    String s;
    for (size_t i = 0; i < symbols.size(); ++i)
    {
        int depth = 0;
        for (int p = symbols[i].parent; p >= 0; p = symbols[static_cast<size_t>(p)].parent) ++depth;
        char row[256];
        snprintf(row, sizeof row, "%*s%s %s %d-%d\n", depth * 2, "", ig::syntax::symbolKindName(symbols[i].kind), symbols[i].name.c_str(), symbols[i].line + 1, symbols[i].endLine + 1);
        s += row;
    }
    return s;
}

void testOutline(const char* source, SymbolSyntax syntax, const char* expected)
{
    printf("%s: the outline\n", source);
    const ct::Vector<Symbol> symbols = ig::syntax::scanSymbols(readFile(source), syntax);
    const String got = outlineText(symbols);
    if (got != expected || gDump)
    {
        printf("  got:\n");
        printOutline(symbols);
    }
    check(got == expected, "the outline is the expected tree");
}

const char* kCSharpOutline =
    "import System 1-1\n"
    "import System.Collections.Generic 2-2\n"
    "import System.Math 3-3\n"
    "import IO 4-4\n"
    "namespace Sim 8-120\n"
    "  struct Vec2 12-23\n"
    "    variable X 14-14\n"
    "    variable Y 14-14\n"
    "    method Vec2 15-15\n"
    "    method operator + 16-16\n"
    "    method operator == 17-17\n"
    "    method operator != 18-18\n"
    "    method implicit operator float 19-19\n"
    "    property LengthSq 20-20\n"
    "    method ToString 21-21\n"
    "    method Equals 22-22\n"
    "  interface IShape 25-30\n"
    "    method Area 27-27\n"
    "    property Name 28-28\n"
    "    method Bounds 29-29\n"
    "  class Person 32-32\n"
    "  struct Pair 33-33\n"
    "  class Point 35-67\n"
    "    variable v 38-38\n"
    "    method Old 39-39\n"
    "    variable count 40-40\n"
    "    variable X 42-42\n"
    "    variable Y 42-42\n"
    "    method Point 43-47\n"
    "    method ~Point 48-48\n"
    "    property Count 49-53\n"
    "    property Total 54-61\n"
    "    property this[] 62-62\n"
    "    property Table 63-63\n"
    "    method Max 66-66\n"
    "  class Program 69-119\n"
    "    method Kind 71-80\n"
    "    method Main 81-118\n"
    "      function Sq 111-111\n"
    "      function Add 112-115\n";

const char* kCSharpFileScoped =
    "namespace Game.Core 1-13\n"
    "  import System.Text 2-2\n"
    "  class Board 3-12\n"
    "    method Board 5-5\n"
    "    property Width 6-6\n"
    "    method Step 7-11\n"
    "      function Clamp 9-9\n";

const char* kJavaOutline =
    "namespace demo.shapes 1-86\n"
    "  import java.util.List 3-3\n"
    "  import java.util.function.Function 4-4\n"
    "  import java.lang.Math.* 5-5\n"
    "  interface Shape 12-17\n"
    "    method area 13-13\n"
    "    class Empty 14-16\n"
    "      method area 15-15\n"
    "  class Circle 19-25\n"
    "    method Circle 20-22\n"
    "    method area 24-24\n"
    "  class Square 27-31\n"
    "    variable side 28-28\n"
    "    method Square 29-29\n"
    "    method area 30-30\n"
    "  interface Tag 34-36\n"
    "    method value 35-35\n"
    "  enum Op 38-44\n"
    "    variable symbol 41-41\n"
    "    method Op 42-42\n"
    "    method apply 43-43\n"
    "  class Sample 46-85\n"
    "    variable BIG 47-47\n"
    "    variable D 48-48\n"
    "    method max 51-55\n"
    "    method describe 57-66\n"
    "    class Inner 68-72\n"
    "      variable var 69-69\n"
    "      variable yield 70-70\n"
    "      variable record 71-71\n"
    "    method main 74-84\n";

void testOutlines()
{
    testOutline("Sample.cs", SymbolSyntax::CSharp, kCSharpOutline);
    testOutline("Sample.java", SymbolSyntax::Java, kJavaOutline);
    printf("c#: a file-scoped namespace\n");
    const char* fileScoped =
        "namespace Game.Core;\n"                                   // 1
        "using System.Text;\n"
        "public sealed partial class Board\n"                      // 3
        "{\n"
        "    public Board(int w) => Width = w;\n"                  // 5
        "    public int Width { get; private set; }\n"
        "    public void Step()\n"                                 // 7
        "    {\n"
        "        static int Clamp(int v) => v < 0 ? 0 : v;\n"      // 9
        "        Clamp(Width);\n"
        "    }\n"                                                  // 11
        "}\n";                                                     // 12
    const ct::Vector<Symbol> symbols = ig::syntax::scanSymbols(String(fileScoped), SymbolSyntax::CSharp);
    const String got = outlineText(symbols);
    if (got != kCSharpFileScoped) printOutline(symbols);
    check(got == kCSharpFileScoped, "the outline of a file-scoped namespace");
    const Symbol* step = nullptr;
    for (size_t i = 0; i < symbols.size(); ++i)
        if (symbols[i].name == "Step") step = &symbols[i];
    check(step && step->signature == "()", "a method keeps its parameter list");
}

void testMembers()
{
    printf("c#: fields, constants, events and enum members\n");
    const char* source =
        "namespace Demo;\n"                                           // 1
        "\n"
        "enum Kind { A, [Obsolete] B = 2,\n"                          // 3
        "    C }\n"
        "class Item\n"                                                // 5
        "{\n"
        "    int local = 0;\n"
        "    const int Max = 8;\n"                                    // 8
        "    string Name = \"\";\n"
        "    List<string> names = new List<string>();\n"              // 10
        "    float X, Y;\n"
        "    event Action Changed;\n"                                 // 12
        "    int Count { get; set; }\n"
        "    void Run() { int inner = 1; inner = 2; }\n"              // 14
        "}\n";
    const ct::Vector<Symbol> symbols = ig::syntax::scanSymbols(String(source), SymbolSyntax::CSharp);
    const String got = outlineText(symbols);
    if (gDump) printOutline(symbols);
    check(got.find("variable inner") == String::npos, "a local is not a member");
    check(got.find("constant B") != String::npos && got.find("constant C") != String::npos, "the members of an enum, with an attribute and the last one");
    check(got.find("constant Max") != String::npos && got.find("variable X") != String::npos && got.find("variable Y") != String::npos, "a const and the names of one declaration");
    check(got.find("variable Changed") != String::npos && got.find("variable names") != String::npos, "an event and a field with an initializer");
}

// ── pictures ────────────────────────────────────────────────────────────

void writeShots(const char* dir)
{
    const char* files[] = { "Sample.cs", "Sample.java" };
    for (const char* file: files)
    {
        rh::Screen screen(1000.0f, 760.0f);
        ig::retained::CodeEditor* ed = screen.h.root()->createChild<ig::retained::CodeEditor>();
        ed->setRect({ 0.0f, 0.0f, 1000.0f, 760.0f });
        ed->setHighlighterForFile(file);
        ed->setShowFolding(true);
        ed->setText(readFile(file));
        if (strcmp(file, "Sample.cs") == 0) ed->scrollToLine(80);
        screen.h.relayout();
        screen.h.frames(3);
        const rh::Shot shot = screen.take();
        char path[512];
        snprintf(path, sizeof path, "%s/%s.ppm", dir, file);
        if (FILE* f = fopen(path, "wb"))
        {
            fprintf(f, "P6\n%d %d\n255\n", shot.w, shot.h);
            for (size_t i = 0; i < shot.px.size(); ++i)
            {
                const unsigned char rgb[3] = { static_cast<unsigned char>(shot.px[i] >> 16), static_cast<unsigned char>(shot.px[i] >> 8), static_cast<unsigned char>(shot.px[i]) };
                fwrite(rgb, 1, 3, f);
            }
            fclose(f);
            printf("  wrote %s\n", path);
        }
        ig::retained::WidgetApp::instance().releaseSurface();
    }
}

} // namespace

int main(int argc, char** argv)
{
    for (int i = 1; i < argc; ++i)
        if (strcmp(argv[i], "--dump") == 0) gDump = true;
    {
        CSharpHighlighter cs;
        JavaHighlighter java;
        testKinds(cs, "Sample.cs", "Sample.cs.kinds");
        testKinds(java, "Sample.java", "Sample.java.kinds");
    }
    testCSharpForms();
    testJavaForms();
    testEditsKeepStates();
    testEditorEdits();
    testLongLinesAndFiles();
    testBrokenFiles();
    testAllocations();
    testOutlines();
    testMembers();
    if (const char* dir = getenv("G5_SHOTS")) writeShots(dir);
    rh::shutdown();
    if (rh::failures())
        printf("%d failure(s)\n", rh::failures());
    else
        printf("g5 syntax: all checks passed\n");
    return rh::failures() == 0 ? 0 : 1;
}
