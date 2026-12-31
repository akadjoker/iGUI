#include "igui/Syntax.hpp"
#include "igui/detail/TextScan.hpp"

namespace ig
{
namespace syntax
{

namespace
{
// ASCII-only character classification, matching the immediate-mode core's
// no-cctype contract (see cmake/CheckNoStd.cmake). Source code identifiers
// are always ASCII/UTF-8 here, so a locale-aware classifier would only add
// risk (undefined behavior on a negative char) for no benefit.
inline bool asciiIsAlpha(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}
inline bool asciiIsDigit(char c)
{
    return c >= '0' && c <= '9';
}
inline bool asciiIsAlnum(char c)
{
    return asciiIsAlpha(c) || asciiIsDigit(c);
}
inline bool asciiIsSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}
inline char asciiToLower(char c)
{
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}
inline bool isOneOf(char c, const char* set)
{
    for (; *set; ++set)
        if (*set == c) return true;
    return false;
}
} // anonymous namespace

// ═════════════════════════════════════════════════════════════════════════════
//  SyntaxHighlighter — base class
// ═════════════════════════════════════════════════════════════════════════════

Color SyntaxHighlighter::colorFor(TokenType type) const
{
    int idx = static_cast<int>(type);
    if (idx >= 0 && idx < TokenTypeCount) return colors_[idx];
    return colors_[0];
}

SyntaxHighlighter::SyntaxHighlighter()
{
    for (int i = 0; i < TokenTypeCount; ++i) colors_[i] = paletteColor(static_cast<TokenType>(i), false);
}

Color SyntaxHighlighter::paletteColor(TokenType type, bool lightBackground)
{
    static const Color dark[TokenTypeCount] = {
        { 220, 220, 220, 255 }, // Default      — light gray
        { 198, 120, 221, 255 }, // Keyword       — purple
        { 86, 182, 194, 255 },  // Type          — cyan
        { 152, 195, 121, 255 }, // String        — green
        { 209, 154, 102, 255 }, // Number        — orange
        { 106, 115, 125, 255 }, // Comment       — dim gray
        { 224, 108, 97, 255 },  // Preprocessor  — red
        { 220, 220, 170, 255 }, // Operator      — yellow-ish
        { 97, 175, 239, 255 },  // Function      — blue
        { 209, 154, 102, 255 }, // Constant      — orange (like numbers)
        { 152, 195, 121, 255 }, // Attribute     — green (like strings)
        { 220, 220, 220, 255 }, // Bracket       — same as default
        { 255, 210, 80, 255 },  // MatchedBracket — bright yellow
        { 244, 71, 71, 255 },   // Error         — bright red
        { 120, 150, 140, 255 }, // CommentTag    — muted teal, softer than code
    };
    // for a white background (WCAG contrast 4.5 or more against it)
    static const Color light[TokenTypeCount] = {
        { 30, 30, 30, 255 },   // Default
        { 150, 40, 150, 255 }, // Keyword
        { 0, 110, 160, 255 },  // Type
        { 40, 120, 40, 255 },  // String
        { 150, 95, 0, 255 },   // Number
        { 100, 108, 118, 255 }, // Comment
        { 190, 50, 40, 255 },  // Preprocessor
        { 120, 90, 0, 255 },   // Operator
        { 0, 92, 197, 255 },   // Function
        { 150, 95, 0, 255 },   // Constant
        { 40, 120, 40, 255 },  // Attribute
        { 30, 30, 30, 255 },   // Bracket
        { 170, 90, 0, 255 },   // MatchedBracket
        { 190, 20, 20, 255 },  // Error
        { 60, 110, 100, 255 }, // CommentTag
    };
    int idx = static_cast<int>(type);
    if (idx < 0 || idx >= TokenTypeCount) idx = 0;
    return lightBackground ? light[idx] : dark[idx];
}

Color SyntaxHighlighter::colorFor(TokenType type, bool lightBackground) const
{
    const int idx = static_cast<int>(type);
    if (lightBackground && idx >= 0 && idx < TokenTypeCount && !(customColors_ & (1u << idx))) return paletteColor(type, true);
    return colorFor(type);
}

void SyntaxHighlighter::setColor(TokenType type, const Color& c)
{
    int idx = static_cast<int>(type);
    if (idx >= 0 && idx < TokenTypeCount)
    {
        colors_[idx] = c;
        customColors_ |= 1u << idx;
        ++colorVersion_;
    }
}

bool SyntaxHighlighter::isKeyword(const String& word) const
{
    return keywords_.contains(word);
}

bool SyntaxHighlighter::isType(const String& word) const
{
    return types_.contains(word);
}

bool SyntaxHighlighter::isConstant(const String& word) const
{
    return constants_.contains(word);
}

void SyntaxHighlighter::indexWords()
{
    memset(wordLengths_, 0, sizeof wordLengths_);
    for (const ct::HashSet<String>* set: { &keywords_, &types_, &constants_ })
        for (const String& w: *set)
            if (!w.empty()) wordLengths_[static_cast<unsigned char>(w[0]) & 127u] |= 1u << (w.size() < 31 ? w.size() : 31u);
    indexed_ = keywords_.size() + types_.size() + constants_.size();
}

SyntaxHighlighter::TokenType SyntaxHighlighter::wordType(const char* text, size_t size) const
{
    if (size == 0) return TokenType::Default;
    if (indexed_ == keywords_.size() + types_.size() + constants_.size() &&
            !(wordLengths_[static_cast<unsigned char>(text[0]) & 127u] >> (size < 31 ? size : 31u) & 1u))
        return TokenType::Default;
    const String word(text, size);
    if (isKeyword(word)) return TokenType::Keyword;
    if (isType(word)) return TokenType::Type;
    return isConstant(word) ? TokenType::Constant : TokenType::Default;
}

static bool isBlankByte(char c)
{
    return c == ' ' || (c >= '\t' && c <= '\r');
}

// Only what the edit touched is read, from the span before it until a token that starts where one started: from there on the spans
// are the old ones, moved.
bool SyntaxHighlighter::highlightEdited(const String& before, const String& text, int, ct::Vector<Span>& spans, int& state, LineMarks&) const
{
    size_t head = 0, tail = 0;
    detail::commonEnds(before.c_str(), before.size(), text.c_str(), text.size(), head, tail);
    const int n = static_cast<int>(text.size()), delta = n - static_cast<int>(before.size());
    const int editEnd = n - static_cast<int>(tail);
    const size_t count = spans.size();

    // The last span that ends some letters before the edit; what is before it looked no further than those
    size_t low = 0, high = count;
    while (low < high)
    {
        const size_t middle = (low + high) / 2;
        if (spans[middle].endCol + 8 <= static_cast<int>(head)) low = middle + 1;
        else high = middle;
    }
    size_t keep = low > 0 ? low - 1 : 0;
    while (keep > 0 && isBlankByte(text[static_cast<size_t>(spans[keep].startCol)])) --keep; // (a name looks past the blanks after it)
    if (keep < 1) return false;

    HighlightResult read;
    read.state = 0;
    int at = spans[keep].startCol;
    size_t old = keep, sync = 0;
    bool joined = false;
    for (int reach = 256; !joined; reach *= 2)
    {
        const size_t first = read.spans.size();
        const int to = editEnd + reach < n ? editEnd + reach : n;
        at = lexFrom(text, at, to, read);
        if (at < 0) return false;
        for (sync = first; sync < read.spans.size() && !joined; ++sync)
        {
            const int start = read.spans[sync].startCol;
            if (start <= editEnd) continue; // (a token may look at the letter before it)
            while (old < count && spans[old].startCol + delta < start) ++old;
            joined = old < count && spans[old].startCol + delta == start;
            if (joined) break;
        }
        if (at >= n || read.state != 0) break;
    }
    if (!joined)
    {
        old = count;
        sync = read.spans.size();
        state = read.state;
    }
    spliceSpans(spans, keep, read.spans, sync, old, delta);
    return true;
}

void SyntaxHighlighter::spliceSpans(ct::Vector<Span>& spans, size_t keep, const ct::Vector<Span>& fresh, size_t freshCount, size_t old, int delta)
{
    const size_t count = spans.size(), rest = count - old, to = keep + freshCount, total = to + rest;
    if (total > count) spans.resize(total);
    if (to > old)
        for (size_t k = rest; k-- > 0;) spans[to + k] = { spans[old + k].startCol + delta, spans[old + k].endCol + delta, spans[old + k].type };
    else if (to < old || delta != 0)
        for (size_t k = 0; k < rest; ++k) spans[to + k] = { spans[old + k].startCol + delta, spans[old + k].endCol + delta, spans[old + k].type };
    for (size_t k = 0; k < freshCount; ++k) spans[keep + k] = fresh[k];
    if (total < count) spans.resize(total);
}

void SyntaxHighlighter::setKeywords(const ct::Vector<const char*>& words)
{
    keywords_.clear();
    for (auto* w: words) keywords_.insert(w);
    indexWords();
}

void SyntaxHighlighter::setTypes(const ct::Vector<const char*>& words)
{
    types_.clear();
    for (auto* w: words) types_.insert(w);
    indexWords();
}

void SyntaxHighlighter::setConstants(const ct::Vector<const char*>& words)
{
    constants_.clear();
    for (auto* w: words) constants_.insert(w);
    indexWords();
}

// ═════════════════════════════════════════════════════════════════════════════
//  C-like lexer helpers (shared by C++, JS, GLSL, Java)
// ═════════════════════════════════════════════════════════════════════════════

namespace
{

using TT = SyntaxHighlighter::TokenType;
using Span = SyntaxHighlighter::Span;

inline bool isIdStart(char c)
{
    return asciiIsAlpha(c) || c == '_';
}
inline bool isIdChar(char c)
{
    return asciiIsAlnum(c) || c == '_';
}
inline bool isDigit(char c)
{
    return c >= '0' && c <= '9';
}
inline bool isHexDigit(char c)
{
    return isDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
inline bool isOperatorChar(char c)
{
    return c == '+' || c == '-' || c == '*' || c == '/' || c == '%' || c == '=' || c == '!' ||
           c == '<' || c == '>' || c == '&' || c == '|' || c == '^' || c == '~' || c == '?' ||
           c == ':';
}
inline bool isBracket(char c)
{
    return c == '(' || c == ')' || c == '{' || c == '}' || c == '[' || c == ']';
}

// State constants for multi-line constructs
enum LexState
{
    StateNormal = 0,
    StateBlockComment = 1, // inside /* ... */
    StateTripleDQ = 2,     // inside """ ... """ (Python)
    StateTripleSQ = 3,     // inside ''' ... ''' (Python)
    StateLuaBlock = 4,     // inside --[[ ... ]]
    StateLuaString = 5,    // inside [[ ... ]]
};

// Scan a number literal (int, float, hex, bin, oct)
int scanNumber(const String& text, int i)
{
    int n = static_cast<int>(text.size());
    if (i >= n) return i;
    if (text[i] == '0' && i + 1 < n)
    {
        char next = text[i + 1];
        if (next == 'x' || next == 'X')
        { // hex
            i += 2;
            while (i < n && isHexDigit(text[i])) i++;
            return i;
        }
        if (next == 'b' || next == 'B')
        { // bin
            i += 2;
            while (i < n && (text[i] == '0' || text[i] == '1')) i++;
            return i;
        }
    }
    while (i < n && isDigit(text[i])) i++;
    if (i < n && text[i] == '.')
    {
        i++;
        while (i < n && isDigit(text[i])) i++;
    }
    if (i < n && (text[i] == 'e' || text[i] == 'E'))
    {
        i++;
        if (i < n && (text[i] == '+' || text[i] == '-')) i++;
        while (i < n && isDigit(text[i])) i++;
    }
    // Suffixes: f, u, l, ll, etc.
    while (i < n && (text[i] == 'f' || text[i] == 'F' || text[i] == 'u' || text[i] == 'U' ||
                            text[i] == 'l' || text[i] == 'L'))
        i++;
    return i;
}

// Count leading whitespace bytes (for syntax highlighter char-index comparisons)
int leadingSpaceBytes(const String& text)
{
    int i = 0, n = static_cast<int>(text.size());
    while (i < n && (text[i] == ' ' || text[i] == '\t')) i++;
    return i;
}

// Count net brace delta (for C-like languages)
int braceDelta(const String& text)
{
    int delta = 0;
    bool inStr = false;
    char strCh = 0;
    const char* p = text.c_str();
    const int n = static_cast<int>(text.size());
    static const detail::CharSet stops("\\\"'/{}");
    for (int i = 0; i < n; i++)
    {
        i = static_cast<int>(stops.next(p, static_cast<size_t>(i), static_cast<size_t>(n)));
        if (i >= n) break;
        char c = p[i];
        if (inStr)
        {
            if (c == '\\')
            {
                i++;
                continue;
            }
            if (c == strCh) inStr = false;
            continue;
        }
        if (c == '"' || c == '\'')
        {
            if (c == '\'' && i > 0 && isDigit(p[i - 1]) && !(i > 1 && p[i - 2] == 'u')) continue; // 1'000
            inStr = true;
            strCh = c;
            continue;
        }
        if (c == '/' && i + 1 < n)
        {
            if (p[i + 1] == '/') break; // line comment — stop
            if (p[i + 1] == '*')
            {
                const size_t close = text.find("*/", static_cast<size_t>(i) + 2);
                if (close == String::npos) break; // the comment goes on in the next line
                i = static_cast<int>(close) + 1;
                continue;
            }
        }
        if (c == '{') delta++;
        if (c == '}') delta--;
    }
    return delta;
}

} // anonymous namespace

// ═════════════════════════════════════════════════════════════════════════════
//  CppHighlighter
// ═════════════════════════════════════════════════════════════════════════════

CppHighlighter::CppHighlighter()
{
    setKeywords({
        "alignas",
        "alignof",
        "and",
        "and_eq",
        "asm",
        "auto",
        "bitand",
        "bitor",
        "break",
        "case",
        "catch",
        "class",
        "compl",
        "concept",
        "const",
        "consteval",
        "constexpr",
        "constinit",
        "const_cast",
        "continue",
        "co_await",
        "co_return",
        "co_yield",
        "decltype",
        "default",
        "delete",
        "do",
        "dynamic_cast",
        "else",
        "enum",
        "explicit",
        "export",
        "extern",
        "for",
        "friend",
        "goto",
        "if",
        "inline",
        "mutable",
        "namespace",
        "new",
        "noexcept",
        "not",
        "not_eq",
        "operator",
        "or",
        "or_eq",
        "private",
        "protected",
        "public",
        "register",
        "reinterpret_cast",
        "requires",
        "return",
        "sizeof",
        "static",
        "static_assert",
        "static_cast",
        "struct",
        "switch",
        "template",
        "this",
        "throw",
        "try",
        "typedef",
        "typeid",
        "typename",
        "union",
        "using",
        "virtual",
        "volatile",
        "while",
        "xor",
        "xor_eq",
        "override",
        "final",
    });
    setTypes({
        "bool",
        "char",
        "char8_t",
        "char16_t",
        "char32_t",
        "double",
        "float",
        "int",
        "long",
        "short",
        "signed",
        "unsigned",
        "void",
        "wchar_t",
        "int8_t",
        "int16_t",
        "int32_t",
        "int64_t",
        "uint8_t",
        "uint16_t",
        "uint32_t",
        "uint64_t",
        "size_t",
        "ptrdiff_t",
        "intptr_t",
        "uintptr_t",
        "string",
        "vector",
        "map",
        "set",
        "array",
        "pair",
        "tuple",
        "optional",
        "variant",
        "unique_ptr",
        "shared_ptr",
        "weak_ptr",
        "function",
    });
    setConstants({
        "true",
        "false",
        "nullptr",
        "NULL",
        "EOF",
    });
}

SyntaxHighlighter::HighlightResult CppHighlighter::highlightLine(int /*lineIndex*/,
        const String& text, int prevState) const
{
    HighlightResult result;
    int n = static_cast<int>(text.size());
    int i = 0;
    int state = prevState;

    auto push = [&](int start, int end, TT type)
    {
        if (start < end) result.spans.push_back({ start, end, type });
    };

    // Continue block comment from previous line
    if (state == StateBlockComment)
    {
        while (i < n)
        {
            if (text[i] == '*' && i + 1 < n && text[i + 1] == '/')
            {
                i += 2;
                push(0, i, TT::Comment);
                state = StateNormal;
                break;
            }
            i++;
        }
        if (state == StateBlockComment)
        {
            push(0, n, TT::Comment);
            result.state = StateBlockComment;
            return result;
        }
    }

    lex(text, i, n, result);
    return result;
}

int CppHighlighter::lex(const String& text, int from, int to, HighlightResult& result) const
{
    const int n = static_cast<int>(text.size());
    int i = from;
    auto push = [&](int start, int end, TT type)
    {
        if (start < end) result.spans.push_back({ start, end, type });
    };

    while (i < to)
    {
        char c = text[i];

        // Whitespace
        if (c == ' ' || c == '\t')
        {
            i++;
            continue;
        }

        // Preprocessor directive
        if (c == '#' && leadingSpaceBytes(text) == i)
        {
            push(i, n, TT::Preprocessor);
            i = n;
            continue;
        }

        // Single-line comment
        if (c == '/' && i + 1 < n && text[i + 1] == '/')
        {
            push(i, n, TT::Comment);
            i = n;
            continue;
        }

        // Block comment start
        if (c == '/' && i + 1 < n && text[i + 1] == '*')
        {
            int start = i;
            i += 2;
            while (i < n)
            {
                if (text[i] == '*' && i + 1 < n && text[i + 1] == '/')
                {
                    i += 2;
                    break;
                }
                i++;
            }
            bool closed = (i <= n && i >= 2 && text[i - 2] == '*' && text[i - 1] == '/');
            push(start, i, TT::Comment);
            if (!closed)
            {
                result.state = StateBlockComment;
                return i;
            }
            continue;
        }

        // String / char literal
        if (c == '"' || c == '\'')
        {
            int start = i;
            char quote = c;
            i++;
            while (i < n)
            {
                if (text[i] == '\\')
                {
                    i += 2;
                    continue;
                }
                if (text[i] == quote)
                {
                    i++;
                    break;
                }
                i++;
            }
            push(start, i, TT::String);
            continue;
        }

        // Number
        if (isDigit(c) || (c == '.' && i + 1 < n && isDigit(text[i + 1])))
        {
            int start = i;
            i = scanNumber(text, i);
            push(start, i, TT::Number);
            continue;
        }

        // Identifier / keyword / type / function
        if (isIdStart(c))
        {
            int start = i;
            while (i < n && isIdChar(text[i])) i++;
            TT type = wordType(text.c_str() + start, static_cast<size_t>(i - start));
            if (type == TT::Default)
            {
                // Check if followed by '(' → function
                int j = i;
                while (j < n && text[j] == ' ') j++;
                if (j < n && text[j] == '(') type = TT::Function;
            }
            push(start, i, type);
            continue;
        }

        // Brackets
        if (isBracket(c))
        {
            push(i, i + 1, TT::Bracket);
            i++;
            continue;
        }

        // Operators
        if (isOperatorChar(c))
        {
            int start = i;
            while (i < n && isOperatorChar(text[i])) i++;
            push(start, i, TT::Operator);
            continue;
        }

        // Anything else (semicolons, commas, dots...)
        i++;
    }

    result.state = StateNormal;
    return i;
}

int CppHighlighter::foldDelta(int /*lineIndex*/, const String& text) const
{
    return braceDelta(text);
}

// ═════════════════════════════════════════════════════════════════════════════
//  PythonHighlighter
// ═════════════════════════════════════════════════════════════════════════════

PythonHighlighter::PythonHighlighter()
{
    setKeywords({
        "False",
        "None",
        "True",
        "and",
        "as",
        "assert",
        "async",
        "await",
        "break",
        "class",
        "continue",
        "def",
        "del",
        "elif",
        "else",
        "except",
        "finally",
        "for",
        "from",
        "global",
        "if",
        "import",
        "in",
        "is",
        "lambda",
        "nonlocal",
        "not",
        "or",
        "pass",
        "raise",
        "return",
        "try",
        "while",
        "with",
        "yield",
    });
    setTypes({
        "int",
        "float",
        "str",
        "bool",
        "list",
        "dict",
        "set",
        "tuple",
        "bytes",
        "bytearray",
        "complex",
        "frozenset",
        "range",
        "type",
        "object",
        "Exception",
        "BaseException",
    });
    setConstants({
        "True",
        "False",
        "None",
        "__name__",
        "__file__",
        "__doc__",
    });
}

SyntaxHighlighter::HighlightResult PythonHighlighter::highlightLine(int /*lineIndex*/,
        const String& text, int prevState) const
{
    HighlightResult result;
    int n = static_cast<int>(text.size());
    int i = 0;
    int state = prevState;

    auto push = [&](int start, int end, TT type)
    {
        if (start < end) result.spans.push_back({ start, end, type });
    };

    // Continue multi-line string from previous line
    if (state == StateTripleDQ || state == StateTripleSQ)
    {
        const char* delim = (state == StateTripleDQ) ? "\"\"\"" : "'''";
        while (i < n)
        {
            if (text[i] == '\\')
            {
                i += 2;
                continue;
            }
            if (i + 2 < n && text[i] == delim[0] && text[i + 1] == delim[0] &&
                    text[i + 2] == delim[0])
            {
                i += 3;
                push(0, i, TT::String);
                state = StateNormal;
                break;
            }
            i++;
        }
        if (state != StateNormal)
        {
            push(0, n, TT::String);
            result.state = state;
            return result;
        }
    }

    lex(text, i, n, result);
    return result;
}

int PythonHighlighter::lex(const String& text, int from, int to, HighlightResult& result) const
{
    const int n = static_cast<int>(text.size());
    int i = from;
    auto push = [&](int start, int end, TT type)
    {
        if (start < end) result.spans.push_back({ start, end, type });
    };

    while (i < to)
    {
        char c = text[i];

        if (c == ' ' || c == '\t')
        {
            i++;
            continue;
        }

        // Comment
        if (c == '#')
        {
            push(i, n, TT::Comment);
            i = n;
            continue;
        }

        // Decorator
        if (c == '@' && leadingSpaceBytes(text) == i)
        {
            int start = i;
            i++;
            while (i < n && isIdChar(text[i])) i++;
            push(start, i, TT::Attribute);
            continue;
        }

        // Triple-quoted string
        if ((c == '"' || c == '\'') && i + 2 < n && text[i + 1] == c && text[i + 2] == c)
        {
            int start = i;
            char q = c;
            int tripleState = (q == '"') ? StateTripleDQ : StateTripleSQ;
            i += 3;
            bool closed = false;
            while (i < n)
            {
                if (text[i] == '\\')
                {
                    i += 2;
                    continue;
                }
                if (i + 2 < n && text[i] == q && text[i + 1] == q && text[i + 2] == q)
                {
                    i += 3;
                    closed = true;
                    break;
                }
                i++;
            }
            push(start, i, TT::String);
            if (!closed)
            {
                result.state = tripleState;
                return i;
            }
            continue;
        }

        // Single/double string
        if (c == '"' || c == '\'')
        {
            int start = i;
            char q = c;
            // Handle f-string prefix
            if (start > 0 && (text[start - 1] == 'f' || text[start - 1] == 'F' ||
                                     text[start - 1] == 'r' || text[start - 1] == 'R' ||
                                     text[start - 1] == 'b' || text[start - 1] == 'B'))
            {
                // prefix already consumed as identifier; just handle quote
            }
            i++;
            while (i < n)
            {
                if (text[i] == '\\')
                {
                    i += 2;
                    continue;
                }
                if (text[i] == q)
                {
                    i++;
                    break;
                }
                i++;
            }
            push(start, i, TT::String);
            continue;
        }

        // Number
        if (isDigit(c) || (c == '.' && i + 1 < n && isDigit(text[i + 1])))
        {
            int start = i;
            i = scanNumber(text, i);
            push(start, i, TT::Number);
            continue;
        }

        // Identifier / keyword
        if (isIdStart(c))
        {
            int start = i;
            while (i < n && isIdChar(text[i])) i++;
            TT type = wordType(text.c_str() + start, static_cast<size_t>(i - start));
            if (type == TT::Default)
            {
                int j = i;
                while (j < n && text[j] == ' ') j++;
                if (j < n && text[j] == '(') type = TT::Function;
            }
            push(start, i, type);
            continue;
        }

        if (isBracket(c))
        {
            push(i, i + 1, TT::Bracket);
            i++;
            continue;
        }
        if (isOperatorChar(c))
        {
            int start = i;
            while (i < n && isOperatorChar(text[i])) i++;
            push(start, i, TT::Operator);
            continue;
        }
        i++;
    }

    result.state = StateNormal;
    return i;
}

int PythonHighlighter::foldDelta(int /*lineIndex*/, const String& text) const
{
    // 1 when the code of the line ends in ':' (def, class, if, for...); foldsByIndent() finds where the block ends.
    // Most lines are told by their last letter, and only one with a '#' is read from the start
    const char* p = text.c_str();
    size_t n = text.size();
    static const detail::CharSet stops("#\"'");
    if (n > 0 && memchr(p, '#', n))
    {
        char quote = 0;
        for (size_t i = stops.next(p, 0, n); i < n; i = stops.next(p, i, n))
        {
            if (p[i] == '#')
            {
                n = i;
                break;
            }
            quote = p[i++];
            while (i < n && p[i] != quote) i += p[i] == '\\' ? 2 : 1;
            ++i;
        }
    }
    while (n > 0 && isBlankByte(p[n - 1])) --n;
    return n > 0 && p[n - 1] == ':' ? 1 : 0;
}

int SyntaxHighlighter::foldValue(int lineIndex, const String& text, int prevState) const
{
    if (foldsByIndent())
    {
        if (prevState != 0) return -1;
        // (a line that ends inside a string opens nothing, whatever its last letter)
        return IndentFolds::measure(text, foldDelta(lineIndex, text) > 0 && endState(lineIndex, text, 0) == 0);
    }
    if (prevState == 0) return foldDelta(lineIndex, text);
    const HighlightResult whole = highlightLine(lineIndex, text, prevState);
    int delta = 0;
    if (foldDeltaOf(text, whole.spans, delta)) return delta;
    size_t from = 0;
    for (const Span& span: whole.spans)
    {
        if (span.type != TokenType::Comment && span.type != TokenType::CommentTag && span.type != TokenType::String) break;
        from = static_cast<size_t>(span.endCol);
    }
    return from >= text.size() ? 0 : foldDelta(lineIndex, text.substr(from));
}

int IndentFolds::measure(const String& text, bool opens)
{
    int indent = 0;
    for (size_t i = 0; i < text.size(); ++i)
    {
        const char c = text[i];
        if (c == ' ') ++indent;
        else if (c == '\t') indent += 8 - indent % 8;
        else if (c == '#' || c == '\r') return -1;
        else return indent * 2 + (opens ? 1 : 0);
    }
    return -1;
}

// ═════════════════════════════════════════════════════════════════════════════
//  JsHighlighter
// ═════════════════════════════════════════════════════════════════════════════

JsHighlighter::JsHighlighter()
{
    setKeywords({
        "async",
        "await",
        "break",
        "case",
        "catch",
        "class",
        "const",
        "continue",
        "debugger",
        "default",
        "delete",
        "do",
        "else",
        "export",
        "extends",
        "finally",
        "for",
        "from",
        "function",
        "if",
        "import",
        "in",
        "instanceof",
        "let",
        "new",
        "of",
        "return",
        "static",
        "super",
        "switch",
        "this",
        "throw",
        "try",
        "typeof",
        "var",
        "void",
        "while",
        "with",
        "yield",
        // TypeScript
        "abstract",
        "as",
        "declare",
        "enum",
        "implements",
        "interface",
        "module",
        "namespace",
        "private",
        "protected",
        "public",
        "readonly",
        "type",
    });
    setTypes({
        "Array",
        "Boolean",
        "Date",
        "Error",
        "Function",
        "Map",
        "Number",
        "Object",
        "Promise",
        "RegExp",
        "Set",
        "String",
        "Symbol",
        "WeakMap",
        "WeakSet",
        // TypeScript types
        "any",
        "boolean",
        "never",
        "number",
        "string",
        "unknown",
        "void",
    });
    setConstants({
        "true",
        "false",
        "null",
        "undefined",
        "NaN",
        "Infinity",
    });
}

SyntaxHighlighter::HighlightResult JsHighlighter::highlightLine(int /*lineIndex*/,
        const String& text, int prevState) const
{
    HighlightResult result;
    int n = static_cast<int>(text.size());
    int i = 0;
    int state = prevState;

    auto push = [&](int start, int end, TT type)
    {
        if (start < end) result.spans.push_back({ start, end, type });
    };

    if (state == StateBlockComment)
    {
        while (i < n)
        {
            if (text[i] == '*' && i + 1 < n && text[i + 1] == '/')
            {
                i += 2;
                push(0, i, TT::Comment);
                state = StateNormal;
                break;
            }
            i++;
        }
        if (state == StateBlockComment)
        {
            push(0, n, TT::Comment);
            result.state = StateBlockComment;
            return result;
        }
    }

    lex(text, i, n, result);
    return result;
}

int JsHighlighter::lex(const String& text, int from, int to, HighlightResult& result) const
{
    const int n = static_cast<int>(text.size());
    int i = from;
    auto push = [&](int start, int end, TT type)
    {
        if (start < end) result.spans.push_back({ start, end, type });
    };

    while (i < to)
    {
        char c = text[i];
        if (c == ' ' || c == '\t')
        {
            i++;
            continue;
        }

        if (c == '/' && i + 1 < n && text[i + 1] == '/')
        {
            push(i, n, TT::Comment);
            i = n;
            continue;
        }
        if (c == '/' && i + 1 < n && text[i + 1] == '*')
        {
            int start = i;
            i += 2;
            while (i < n)
            {
                if (text[i] == '*' && i + 1 < n && text[i + 1] == '/')
                {
                    i += 2;
                    break;
                }
                i++;
            }
            bool closed = (i >= 2 && text[i - 2] == '*' && text[i - 1] == '/');
            push(start, i, TT::Comment);
            if (!closed)
            {
                result.state = StateBlockComment;
                return i;
            }
            continue;
        }

        // Template literal
        if (c == '`')
        {
            int start = i;
            i++;
            while (i < n && text[i] != '`')
            {
                if (text[i] == '\\')
                {
                    i += 2;
                    continue;
                }
                i++;
            }
            if (i < n) i++; // skip closing `
            push(start, i, TT::String);
            continue;
        }

        if (c == '"' || c == '\'')
        {
            int start = i;
            char q = c;
            i++;
            while (i < n)
            {
                if (text[i] == '\\')
                {
                    i += 2;
                    continue;
                }
                if (text[i] == q)
                {
                    i++;
                    break;
                }
                i++;
            }
            push(start, i, TT::String);
            continue;
        }

        if (isDigit(c) || (c == '.' && i + 1 < n && isDigit(text[i + 1])))
        {
            int start = i;
            i = scanNumber(text, i);
            push(start, i, TT::Number);
            continue;
        }

        if (isIdStart(c) || c == '$')
        {
            int start = i;
            while (i < n && (isIdChar(text[i]) || text[i] == '$')) i++;
            TT type = wordType(text.c_str() + start, static_cast<size_t>(i - start));
            if (type == TT::Default)
            {
                int j = i;
                while (j < n && text[j] == ' ') j++;
                if (j < n && text[j] == '(') type = TT::Function;
            }
            push(start, i, type);
            continue;
        }

        if (c == '=' && i + 1 < n && text[i + 1] == '>')
        {
            push(i, i + 2, TT::Operator);
            i += 2;
            continue;
        }

        if (isBracket(c))
        {
            push(i, i + 1, TT::Bracket);
            i++;
            continue;
        }
        if (isOperatorChar(c))
        {
            int start = i;
            while (i < n && isOperatorChar(text[i])) i++;
            push(start, i, TT::Operator);
            continue;
        }
        i++;
    }

    result.state = StateNormal;
    return i;
}

int JsHighlighter::foldDelta(int /*lineIndex*/, const String& text) const
{
    return braceDelta(text);
}

// ═════════════════════════════════════════════════════════════════════════════
//  LuaHighlighter
// ═════════════════════════════════════════════════════════════════════════════

LuaHighlighter::LuaHighlighter()
{
    setKeywords({
        "and",
        "break",
        "do",
        "else",
        "elseif",
        "end",
        "for",
        "function",
        "goto",
        "if",
        "in",
        "local",
        "not",
        "or",
        "repeat",
        "return",
        "then",
        "until",
        "while",
    });
    setTypes({
        "string",
        "table",
        "math",
        "io",
        "os",
        "coroutine",
        "debug",
        "package",
        "utf8",
    });
    setConstants({
        "true",
        "false",
        "nil",
        "_G",
        "_VERSION",
    });
}

SyntaxHighlighter::HighlightResult LuaHighlighter::highlightLine(int /*lineIndex*/,
        const String& text, int prevState) const
{
    HighlightResult result;
    int n = static_cast<int>(text.size());
    int i = 0;
    int state = prevState;

    auto push = [&](int start, int end, TT type)
    {
        if (start < end) result.spans.push_back({ start, end, type });
    };

    // Continue multi-line block comment --[[ ... ]]
    if (state == StateLuaBlock)
    {
        while (i < n)
        {
            if (text[i] == ']' && i + 1 < n && text[i + 1] == ']')
            {
                i += 2;
                push(0, i, TT::Comment);
                state = StateNormal;
                break;
            }
            i++;
        }
        if (state == StateLuaBlock)
        {
            push(0, n, TT::Comment);
            result.state = StateLuaBlock;
            return result;
        }
    }

    // Continue multi-line string [[ ... ]]
    if (state == StateLuaString)
    {
        while (i < n)
        {
            if (text[i] == ']' && i + 1 < n && text[i + 1] == ']')
            {
                i += 2;
                push(0, i, TT::String);
                state = StateNormal;
                break;
            }
            i++;
        }
        if (state == StateLuaString)
        {
            push(0, n, TT::String);
            result.state = StateLuaString;
            return result;
        }
    }

    lex(text, i, n, result);
    return result;
}

int LuaHighlighter::lex(const String& text, int from, int to, HighlightResult& result) const
{
    const int n = static_cast<int>(text.size());
    int i = from;
    auto push = [&](int start, int end, TT type)
    {
        if (start < end) result.spans.push_back({ start, end, type });
    };

    while (i < to)
    {
        char c = text[i];
        if (c == ' ' || c == '\t')
        {
            i++;
            continue;
        }

        // Block comment --[[ ... ]]
        if (c == '-' && i + 3 < n && text[i + 1] == '-' && text[i + 2] == '[' && text[i + 3] == '[')
        {
            int start = i;
            i += 4;
            while (i < n)
            {
                if (text[i] == ']' && i + 1 < n && text[i + 1] == ']')
                {
                    i += 2;
                    break;
                }
                i++;
            }
            bool closed = (i >= 2 && text[i - 2] == ']' && text[i - 1] == ']');
            push(start, i, TT::Comment);
            if (!closed)
            {
                result.state = StateLuaBlock;
                return i;
            }
            continue;
        }

        // Line comment --
        if (c == '-' && i + 1 < n && text[i + 1] == '-')
        {
            push(i, n, TT::Comment);
            i = n;
            continue;
        }

        // Multi-line string [[ ... ]]
        if (c == '[' && i + 1 < n && text[i + 1] == '[')
        {
            int start = i;
            i += 2;
            while (i < n)
            {
                if (text[i] == ']' && i + 1 < n && text[i + 1] == ']')
                {
                    i += 2;
                    break;
                }
                i++;
            }
            bool closed = (i >= 2 && text[i - 2] == ']' && text[i - 1] == ']');
            push(start, i, TT::String);
            if (!closed)
            {
                result.state = StateLuaString;
                return i;
            }
            continue;
        }

        if (c == '"' || c == '\'')
        {
            int start = i;
            char q = c;
            i++;
            while (i < n)
            {
                if (text[i] == '\\')
                {
                    i += 2;
                    continue;
                }
                if (text[i] == q)
                {
                    i++;
                    break;
                }
                i++;
            }
            push(start, i, TT::String);
            continue;
        }

        if (isDigit(c) || (c == '.' && i + 1 < n && isDigit(text[i + 1])))
        {
            int start = i;
            i = scanNumber(text, i);
            push(start, i, TT::Number);
            continue;
        }

        if (isIdStart(c))
        {
            int start = i;
            while (i < n && isIdChar(text[i])) i++;
            TT type = wordType(text.c_str() + start, static_cast<size_t>(i - start));
            if (type == TT::Default)
            {
                int j = i;
                while (j < n && text[j] == ' ') j++;
                if (j < n && (text[j] == '(' || text[j] == '{')) type = TT::Function;
            }
            push(start, i, type);
            continue;
        }

        if (isBracket(c))
        {
            push(i, i + 1, TT::Bracket);
            i++;
            continue;
        }
        if (isOperatorChar(c) || c == '.' || c == '#')
        {
            int start = i;
            while (i < n && (isOperatorChar(text[i]) || text[i] == '.' || text[i] == '#')) i++;
            push(start, i, TT::Operator);
            continue;
        }
        i++;
    }

    result.state = StateNormal;
    return i;
}

int LuaHighlighter::foldDelta(int /*lineIndex*/, const String& text) const
{
    // The words that open or close a block ("then" and "elseif" do neither), outside strings and comments
    int delta = 0;
    const char* p = text.c_str();
    const size_t n = text.size();
    static const detail::CharSet stops("-[\"'defiru");
    for (size_t i = stops.next(p, 0, n); i < n; i = stops.next(p, i, n))
    {
        const char c = p[i];
        if (c == '-')
        {
            if (i + 1 < n && p[i + 1] == '-' && !(i + 3 < n && p[i + 2] == '[' && p[i + 3] == '[')) break;
            ++i; // (a block comment is skipped by its "[[")
        }
        else if (c == '[')
        {
            ++i;
            if (i >= n || p[i] != '[') continue;
            const size_t close = text.find("]]", i + 1);
            if (close == String::npos) break;
            i = close + 2;
        }
        else if (c == '"' || c == '\'')
        {
            ++i;
            while (i < n && p[i] != c) i += p[i] == '\\' ? 2 : 1;
            ++i;
        }
        else
        {
            const size_t start = i;
            while (i < n && isIdChar(p[i])) ++i;
            if (start > 0 && isIdChar(p[start - 1])) continue;
            const size_t size = i - start;
            const auto is = [&](const char* word, size_t length) { return size == length && memcmp(p + start, word, length) == 0; };
            if (is("function", 8) || is("do", 2) || is("if", 2) || is("repeat", 6)) ++delta;
            else if (is("end", 3) || is("until", 5)) --delta;
        }
    }
    return delta;
}

// ═════════════════════════════════════════════════════════════════════════════
//  GlslHighlighter
// ═════════════════════════════════════════════════════════════════════════════

GlslHighlighter::GlslHighlighter()
{
    setKeywords({
        "attribute",
        "break",
        "case",
        "centroid",
        "const",
        "continue",
        "default",
        "discard",
        "do",
        "else",
        "flat",
        "for",
        "highp",
        "if",
        "in",
        "inout",
        "invariant",
        "layout",
        "lowp",
        "mediump",
        "noperspective",
        "out",
        "precision",
        "return",
        "smooth",
        "struct",
        "subroutine",
        "switch",
        "uniform",
        "varying",
        "while",
        "buffer",
        "coherent",
        "readonly",
        "restrict",
        "volatile",
        "writeonly",
        "shared",
    });
    setTypes({
        "void",
        "bool",
        "int",
        "uint",
        "float",
        "double",
        "vec2",
        "vec3",
        "vec4",
        "bvec2",
        "bvec3",
        "bvec4",
        "ivec2",
        "ivec3",
        "ivec4",
        "uvec2",
        "uvec3",
        "uvec4",
        "dvec2",
        "dvec3",
        "dvec4",
        "mat2",
        "mat3",
        "mat4",
        "mat2x2",
        "mat2x3",
        "mat2x4",
        "mat3x2",
        "mat3x3",
        "mat3x4",
        "mat4x2",
        "mat4x3",
        "mat4x4",
        "sampler1D",
        "sampler2D",
        "sampler3D",
        "samplerCube",
        "sampler2DShadow",
        "samplerCubeShadow",
        "sampler1DArray",
        "sampler2DArray",
        "isampler2D",
        "usampler2D",
        "image2D",
        "iimage2D",
        "uimage2D",
    });
    setConstants({
        "true",
        "false",
        "gl_Position",
        "gl_FragColor",
        "gl_FragCoord",
        "gl_VertexID",
        "gl_InstanceID",
        "gl_PointSize",
        "gl_FrontFacing",
    });
}

SyntaxHighlighter::HighlightResult GlslHighlighter::highlightLine(int lineIndex, const String& text,
        int prevState) const
{
    // GLSL uses the same comment/string/number syntax as C++
    // Reuse CppHighlighter's logic (we just have different keywords/types)
    // But since we can't call Cpp's method, we duplicate the core scanner.
    // (In a production codebase we'd factor out a shared C-like scanner.)

    HighlightResult result;
    int n = static_cast<int>(text.size());
    int i = 0;
    int state = prevState;

    auto push = [&](int start, int end, TT type)
    {
        if (start < end) result.spans.push_back({ start, end, type });
    };

    if (state == StateBlockComment)
    {
        while (i < n)
        {
            if (text[i] == '*' && i + 1 < n && text[i + 1] == '/')
            {
                i += 2;
                push(0, i, TT::Comment);
                state = StateNormal;
                break;
            }
            i++;
        }
        if (state == StateBlockComment)
        {
            push(0, n, TT::Comment);
            result.state = StateBlockComment;
            return result;
        }
    }

    (void) lineIndex;
    lex(text, i, n, result);
    return result;
}

int GlslHighlighter::lex(const String& text, int from, int to, HighlightResult& result) const
{
    const int n = static_cast<int>(text.size());
    int i = from;
    auto push = [&](int start, int end, TT type)
    {
        if (start < end) result.spans.push_back({ start, end, type });
    };

    while (i < to)
    {
        char c = text[i];
        if (c == ' ' || c == '\t')
        {
            i++;
            continue;
        }

        if (c == '#' && leadingSpaceBytes(text) == i)
        {
            push(i, n, TT::Preprocessor);
            i = n;
            continue;
        }

        if (c == '/' && i + 1 < n && text[i + 1] == '/')
        {
            push(i, n, TT::Comment);
            i = n;
            continue;
        }
        if (c == '/' && i + 1 < n && text[i + 1] == '*')
        {
            int start = i;
            i += 2;
            while (i < n)
            {
                if (text[i] == '*' && i + 1 < n && text[i + 1] == '/')
                {
                    i += 2;
                    break;
                }
                i++;
            }
            bool closed = (i >= 2 && text[i - 2] == '*' && text[i - 1] == '/');
            push(start, i, TT::Comment);
            if (!closed)
            {
                result.state = StateBlockComment;
                return i;
            }
            continue;
        }

        if (c == '"' || c == '\'')
        {
            int start = i;
            char q = c;
            i++;
            while (i < n)
            {
                if (text[i] == '\\')
                {
                    i += 2;
                    continue;
                }
                if (text[i] == q)
                {
                    i++;
                    break;
                }
                i++;
            }
            push(start, i, TT::String);
            continue;
        }

        if (isDigit(c) || (c == '.' && i + 1 < n && isDigit(text[i + 1])))
        {
            int start = i;
            i = scanNumber(text, i);
            push(start, i, TT::Number);
            continue;
        }

        if (isIdStart(c))
        {
            int start = i;
            while (i < n && isIdChar(text[i])) i++;
            TT type = wordType(text.c_str() + start, static_cast<size_t>(i - start));
            if (type == TT::Default)
            {
                int j = i;
                while (j < n && text[j] == ' ') j++;
                if (j < n && text[j] == '(') type = TT::Function;
            }
            push(start, i, type);
            continue;
        }

        if (isBracket(c))
        {
            push(i, i + 1, TT::Bracket);
            i++;
            continue;
        }
        if (isOperatorChar(c))
        {
            int start = i;
            while (i < n && isOperatorChar(text[i])) i++;
            push(start, i, TT::Operator);
            continue;
        }
        i++;
    }

    result.state = StateNormal;
    return i;
}

int GlslHighlighter::foldDelta(int /*lineIndex*/, const String& text) const
{
    return braceDelta(text);
}

// ═════════════════════════════════════════════════════════════════════════════
//  BlitzHighlighter
//
//  BASIC-family dialect (BlitzBasic/BlitzMax-style): case-insensitive
//  keywords, REM/' line comments (no block comments), "..." strings with no
//  backslash escapes (a doubled quote "" is the escape), $ (hex) and % (bin)
//  numeric prefixes as well as decimal/float, and type sigils (%, #, $) that
//  may trail an identifier (Count%, X#, Name$) - those are scanned as part
//  of the identifier rather than as separate operators.
// ═════════════════════════════════════════════════════════════════════════════

namespace
{

inline char lower(char c)
{
    return asciiToLower(c);
}

String toLowerCopy(const String& s)
{
    String out = s;
    for (char& c: out) c = lower(c);
    return out;
}

} // anonymous namespace

BlitzHighlighter::BlitzHighlighter()
{
    // Stored lowercase; highlightLine folds identifiers to lowercase before
    // lookup so the language reads as case-insensitive, matching BlitzBasic.
    setKeywords({
        "and",
        "or",
        "not",
        "xor",
        "mod",
        "shl",
        "shr",
        "sar",
        "if",
        "then",
        "else",
        "elseif",
        "endif",
        "end if",
        "for",
        "to",
        "step",
        "next",
        "each",
        "in",
        "while",
        "wend",
        "repeat",
        "until",
        "forever",
        "select",
        "case",
        "default",
        "end select",
        "function",
        "end function",
        "return",
        "type",
        "end type",
        "field",
        "new",
        "delete",
        "insert",
        "before",
        "after",
        "global",
        "local",
        "const",
        "dim",
        "redim",
        "include",
        "import",
        "module",
        "true",
        "false",
        "null",
        "goto",
        "gosub",
        "exit",
        "continue",
    });
    setTypes({
        "int",
        "float",
        "double",
        "string",
        "byte",
        "short",
        "long",
        "object",
        "array",
    });
    setConstants({
        "true",
        "false",
        "null",
        "pi",
    });
}

SyntaxHighlighter::HighlightResult BlitzHighlighter::highlightLine(int /*lineIndex*/,
        const String& text, int /*prevState*/) const
{
    // Blitz has no multi-line comments or strings, so there is no
    // cross-line state to propagate - every line lexes independently.
    HighlightResult result;
    result.state = StateNormal;
    int n = static_cast<int>(text.size());
    int i = 0;

    lex(text, i, n, result);
    return result;
}

int BlitzHighlighter::lex(const String& text, int from, int to, HighlightResult& result) const
{
    const int n = static_cast<int>(text.size());
    int i = from;
    auto push = [&](int start, int end, TT type)
    {
        if (start < end) result.spans.push_back({ start, end, type });
    };

    result.state = StateNormal;
    while (i < to)
    {
        char c = text[i];
        if (c == ' ' || c == '\t')
        {
            i++;
            continue;
        }

        // Line comment: ; ... , REM ... or ' ...
        if (c == ';' || c == '\'')
        {
            push(i, n, TT::Comment);
            i = n;
            continue;
        }
        if ((c == 'r' || c == 'R') && i + 2 < n && lower(text[i + 1]) == 'e' &&
                lower(text[i + 2]) == 'm' && (i + 3 >= n || !isIdChar(text[i + 3])) &&
                (i == 0 || !isIdChar(text[i - 1])))
        {
            push(i, n, TT::Comment);
            i = n;
            continue;
        }

        // String literal: "..."; "" inside is an escaped quote, not a close
        if (c == '"')
        {
            int start = i;
            i++;
            while (i < n)
            {
                if (text[i] == '"')
                {
                    if (i + 1 < n && text[i + 1] == '"')
                    {
                        i += 2;
                        continue;
                    }
                    i++;
                    break;
                }
                i++;
            }
            push(start, i, TT::String);
            continue;
        }

        // Hex number: $FF
        if (c == '$' && i + 1 < n && isHexDigit(text[i + 1]))
        {
            int start = i;
            i++;
            while (i < n && isHexDigit(text[i])) i++;
            push(start, i, TT::Number);
            continue;
        }

        // Binary number: %1010
        if (c == '%' && i + 1 < n && (text[i + 1] == '0' || text[i + 1] == '1'))
        {
            int start = i;
            i++;
            while (i < n && (text[i] == '0' || text[i] == '1')) i++;
            push(start, i, TT::Number);
            continue;
        }

        // Decimal / float number
        if (isDigit(c) || (c == '.' && i + 1 < n && isDigit(text[i + 1])))
        {
            int start = i;
            i = scanNumber(text, i);
            push(start, i, TT::Number);
            continue;
        }

        // Identifier / keyword / type, with an optional trailing type sigil
        if (isIdStart(c))
        {
            int start = i;
            while (i < n && isIdChar(text[i])) i++;
            if (i < n && (text[i] == '%' || text[i] == '#' || text[i] == '$'))
                i++; // type sigil is part of the identifier
            String word = toLowerCopy(text.substr(start, i - start));
            TT type = wordType(word.c_str(), word.size());
            if (type == TT::Default)
            {
                int j = i;
                while (j < n && text[j] == ' ') j++;
                if (j < n && text[j] == '(') type = TT::Function;
            }
            push(start, i, type);
            continue;
        }

        if (isBracket(c))
        {
            push(i, i + 1, TT::Bracket);
            i++;
            continue;
        }
        if (isOperatorChar(c) || c == '.')
        {
            int start = i;
            while (i < n && (isOperatorChar(text[i]) || text[i] == '.')) i++;
            push(start, i, TT::Operator);
            continue;
        }
        i++;
    }

    return i;
}

int BlitzHighlighter::foldDelta(int /*lineIndex*/, const String& text) const
{
    int delta = 0;
    const char* p = text.c_str();
    const size_t n = text.size();
    bool afterEnd = false, afterElse = false; // the word before was "End", "Else"
    bool oneLine = false;                     // an "If a Then b", that no "End If" closes
    char word[16];
    for (size_t i = 0; i < n;)
    {
        const char c = p[i];
        if (c == '\'') break; // the rest of the line is a comment
        if (c == '"')
        {
            const void* close = memchr(p + i + 1, '"', n - i - 1);
            if (!close) break;
            i = static_cast<size_t>(static_cast<const char*>(close) - p) + 1;
            afterEnd = afterElse = false;
            continue;
        }
        if (!isIdStart(c))
        {
            if (!isBlankByte(c)) afterEnd = afterElse = false;
            i += isDigit(c) ? 0 : 1;
            while (i < n && isDigit(c) && isIdChar(p[i])) ++i; // (a number, with the letters after it)
            continue;
        }
        const size_t start = i;
        while (i < n && isIdChar(p[i])) ++i;
        const size_t size = i - start;
        const bool ended = afterEnd, elsed = afterElse;
        afterEnd = afterElse = false;
        if (size >= sizeof(word)) continue;
        for (size_t k = 0; k < size; ++k) word[k] = lower(p[start + k]);
        word[size] = 0;
        const auto is = [&](const char* what) { return strcmp(word, what) == 0; };
        if (is("rem") && start == 0) break;
        if (is("end")) afterEnd = true; // (alone it ends the program)
        else if (is("else")) afterElse = true;
        else if (is("then"))
        {
            size_t next = i;
            while (next < n && isBlankByte(p[next])) ++next;
            if (next < n && p[next] != '\'' && !oneLine)
            {
                oneLine = true;
                --delta;
            }
        }
        else if (is("if"))
        {
            if (!oneLine && !elsed) delta += ended ? -1 : 1;
        }
        else if (is("endif"))
        {
            if (!oneLine) --delta;
        }
        else if (is("function") || is("type") || is("select") || is("while")) delta += ended ? -1 : 1;
        else if (is("for") || is("repeat")) ++delta;
        else if (is("endfunction") || is("endtype") || is("endselect") || is("endwhile") || is("next") || is("wend") || is("until") || is("forever")) --delta;
    }
    return delta;
}

// ═════════════════════════════════════════════════════════════════════════════
//  DefinedHighlighter — declarative language definitions
// ═════════════════════════════════════════════════════════════════════════════

namespace
{

String syntaxWord(String word, bool sensitive)
{
    if (!sensitive)
        for (char& c: word) c = lower(c);
    return word;
}

ct::Vector<SyntaxLanguage>& syntaxLanguages()
{
    static ct::Vector<SyntaxLanguage> languages = []
    {
        ct::Vector<SyntaxLanguage> result;
        SyntaxLanguage json;
        json.name = "JSON";
        json.constants = { "true", "false", "null" };
        json.quotes = "\"";
        json.lineComment.clear();
        json.blockCommentStart.clear();
        json.blockCommentEnd.clear();
        json.extensions = { "json" };
        result.push_back(json);
        json.name = "JSONC";
        json.extensions = { "jsonc" };
        json.lineComment = "//";
        json.blockCommentStart = "/*";
        json.blockCommentEnd = "*/";
        result.push_back(json);
        SyntaxLanguage sql;
        sql.name = "SQL";
        sql.extensions = { "sql" };
        sql.lineComment = "--";
        sql.caseSensitive = false;
        sql.keywords = { "select", "from", "where", "join", "left", "right", "inner", "outer", "on",
            "as", "insert", "into", "values", "update", "set", "delete", "create", "table", "drop",
            "alter", "group", "by", "order", "having", "limit", "distinct", "union", "and", "or",
            "not", "in", "is", "like", "case", "when", "then", "else", "end", "with" };
        sql.types = { "int", "integer", "text", "varchar", "boolean", "date", "timestamp",
            "decimal" };
        sql.constants = { "null", "true", "false" };
        result.push_back(sql);
        SyntaxLanguage go;
        go.name = "Go";
        go.extensions = { "go" };
        go.rawQuote = '`';
        go.keywords = { "package", "import", "func", "var", "const", "type", "struct", "interface",
            "map", "chan", "go", "defer", "select", "case", "default", "if", "else", "for", "range",
            "return", "break", "continue", "switch", "fallthrough" };
        go.types = { "string", "bool", "byte", "rune", "int", "int64", "uint", "float32", "float64",
            "error" };
        go.constants = { "true", "false", "nil", "iota" };
        result.push_back(go);
        return result;
    }();
    return languages;
}

} // anonymous namespace

DefinedHighlighter::DefinedHighlighter(const SyntaxLanguage& language)
        : language_(language)
{
    for (const auto& w: language.keywords) keywords_.insert(syntaxWord(w, language.caseSensitive));
    for (const auto& w: language.types) types_.insert(syntaxWord(w, language.caseSensitive));
    for (const auto& w: language.constants)
        constants_.insert(syntaxWord(w, language.caseSensitive));
    indexWords();
}

SyntaxHighlighter::HighlightResult DefinedHighlighter::highlightLine(int, const String& text,
        int prevState) const
{
    HighlightResult result;
    result.state = prevState == 1 || (prevState == 2 && language_.rawQuote) ||
                                   (prevState == 3 && !language_.verbatimPrefix.empty())
                           ? prevState
                           : 0;
    lex(text, 0, static_cast<int>(text.size()), result);
    return result;
}

int DefinedHighlighter::lexFrom(const String& text, int from, int to, HighlightResult& out) const
{
    // (a mark longer than the letters highlightEdited() leaves before an edit could be cut by it)
    const size_t longest = 8;
    for (const String* mark: { &language_.lineComment, &language_.blockCommentStart, &language_.blockCommentEnd, &language_.verbatimPrefix })
        if (mark->size() > longest) return -1;
    return lex(text, from, to, out);
}

int DefinedHighlighter::lex(const String& text, int from, int to, HighlightResult& result) const
{
    int i = from;
    const int n = static_cast<int>(text.size());
    auto matches = [&](const String& token)
    {
        return !token.empty() && token.size() <= text.size() - static_cast<size_t>(i) &&
               text.compare(static_cast<size_t>(i), token.size(), token.c_str()) == 0;
    };
    while (i < to)
    {
        const int start = i;
        TokenType type = TokenType::Default;
        if (result.state == 3 ||
                (!language_.verbatimPrefix.empty() && matches(language_.verbatimPrefix)))
        {
            // @"..." (C#/zenx style): "" inside is a literal quote, not the
            // close - only a lone trailing " ends the string. Spans multiple
            // lines exactly like rawQuote, via the carried state.
            if (result.state != 3) i += static_cast<int>(language_.verbatimPrefix.size());
            result.state = 3;
            while (i < n)
            {
                if (text[i] == '"')
                {
                    if (i + 1 < n && text[i + 1] == '"')
                    {
                        i += 2;
                        continue;
                    }
                    ++i;
                    result.state = 0;
                    break;
                }
                ++i;
            }
            type = TokenType::String;
        }
        else if (result.state == 2 || (language_.rawQuote && text[i] == language_.rawQuote))
        {
            if (result.state != 2) ++i;
            result.state = 2;
            while (i < n && text[i] != language_.rawQuote) ++i;
            if (i < n)
            {
                ++i;
                result.state = 0;
            }
            type = TokenType::String;
        }
        else if (result.state == 1 ||
                 (!language_.blockCommentEnd.empty() && matches(language_.blockCommentStart)))
        {
            if (result.state != 1) i += static_cast<int>(language_.blockCommentStart.size());
            result.state = 1;
            while (i < n && !matches(language_.blockCommentEnd)) ++i;
            if (i < n)
            {
                i += static_cast<int>(language_.blockCommentEnd.size());
                result.state = 0;
            }
            type = TokenType::Comment;
        }
        else if (matches(language_.lineComment))
        {
            i = n;
            type = TokenType::Comment;
        }
        else if (language_.quotes.find(text[i]) != String::npos)
        {
            const char quote = text[i++];
            type = TokenType::String;
            while (i < n)
            {
                if (text[i] == '\\' && i + 1 < n)
                {
                    i += 2;
                    continue;
                }
                if (text[i++] == quote) break;
            }
        }
        else if (isIdStart(text[i]))
        {
            ++i;
            while (i < n && isIdChar(text[i])) ++i;
            const String word = syntaxWord(text.substr(start, i - start), language_.caseSensitive);
            type = wordType(word.c_str(), word.size());
            if (type == TokenType::Default)
            {
                int next = i;
                while (next < n && asciiIsSpace(text[next])) ++next;
                if (next < n && text[next] == '(') type = TokenType::Function;
            }
        }
        else if (asciiIsDigit(text[i]))
        {
            ++i;
            while (i < n && (isIdChar(text[i]) || text[i] == '.')) ++i;
            type = TokenType::Number;
        }
        else
        {
            const char c = text[i++];
            if (isOneOf(c, "{}[]()")) type = TokenType::Bracket;
            else if (isOneOf(c, "+-*/%=!<>|&^~?:"))
                type = TokenType::Operator;
        }
        result.spans.push_back({ start, i, type });
    }
    return i;
}

int DefinedHighlighter::foldDelta(int line, const String& text) const
{
    int delta = 0;
    foldDeltaOf(text, highlightLine(line, text, 0).spans, delta);
    return delta;
}

bool DefinedHighlighter::foldDeltaOf(const String& text, const ct::Vector<Span>& spans, int& delta) const
{
    delta = 0;
    for (const Span& span: spans)
        if (span.type == TokenType::Bracket)
        {
            const char c = text[span.startCol];
            if (c == '{' || c == '[') ++delta;
            if (c == '}' || c == ']') --delta;
        }
    return true;
}

// ═════════════════════════════════════════════════════════════════════════════
//  Registry / factory
// ═════════════════════════════════════════════════════════════════════════════

void registerLanguage(const SyntaxLanguage& language)
{
    for (auto& existing: syntaxLanguages())
        if (existing.name == language.name)
        {
            existing = language;
            return;
        }
    syntaxLanguages().push_back(language);
}

SyntaxHighlighter* makeHighlighterForFile(const String& filename)
{
    auto dot = filename.rfind('.');
    if (dot == String::npos) return nullptr;
    String ext = filename.substr(dot + 1);
    for (auto& c: ext) c = lower(c);

    for (auto it = syntaxLanguages().rbegin(); it != syntaxLanguages().rend(); ++it)
    {
        const auto& language = *it;
        for (const auto& suffix: language.extensions)
            if (syntaxWord(suffix, false) == ext) return new DefinedHighlighter(language);
    }

    struct Factory
    {
        ct::Vector<String> exts;
        SyntaxHighlighter* (*create)();
    };
    Factory factories[] = {
        { { "c", "cpp", "cc", "cxx", "h", "hpp", "hxx", "inl" },
            []() -> SyntaxHighlighter* { return new CppHighlighter(); } },
        { { "py", "pyw", "pyi" }, []() -> SyntaxHighlighter* { return new PythonHighlighter(); } },
        { { "js", "jsx", "ts", "tsx", "mjs" },
            []() -> SyntaxHighlighter* { return new JsHighlighter(); } },
        { { "lua" }, []() -> SyntaxHighlighter* { return new LuaHighlighter(); } },
        { { "glsl", "vert", "frag", "geom", "comp", "tesc", "tese" },
            []() -> SyntaxHighlighter* { return new GlslHighlighter(); } },
        { { "java" }, []() -> SyntaxHighlighter* { return new JavaHighlighter(); } },
        { { "cs", "csx" }, []() -> SyntaxHighlighter* { return new CSharpHighlighter(); } },
        { { "blitz", "bb", "bmx", "decls" },
            []() -> SyntaxHighlighter* { return new BlitzHighlighter(); } },
    };
    for (auto& f: factories)
        for (auto& e: f.exts)
            if (e == ext) return f.create();

    return nullptr;
}

// ═════════════════════════════════════════════════════════════════════════════
//  LineHighlightCache
// ═════════════════════════════════════════════════════════════════════════════

void LineHighlightCache::setHighlighter(SyntaxHighlighter* hl)
{
    if (highlighter_ == hl) return;
    delete highlighter_;
    highlighter_ = hl;
    lineStates_.clear();
    dirty_ = true;
}

SyntaxHighlighter* LineHighlightCache::setHighlighterForFile(const String& filename)
{
    SyntaxHighlighter* hl = makeHighlighterForFile(filename);
    setHighlighter(hl);
    return hl;
}

} // namespace syntax
} // namespace ig
