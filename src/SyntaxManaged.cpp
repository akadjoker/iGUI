// C# and Java: lexers that report their tokens to a TokenSink, so the colours, the fold delta
// and the outline (Symbols.cpp) come from one pass over a line.

#include "igui/Syntax.hpp"
#include "igui/detail/TextScan.hpp"

namespace ig
{
namespace syntax
{

namespace
{

using TT = SyntaxHighlighter::TokenType;

bool isLetter(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}
bool idStart(char c)
{
    return isLetter(c) || c == '_' || static_cast<unsigned char>(c) >= 0x80;
}
bool isDec(char c)
{
    return c >= '0' && c <= '9';
}
bool idChar(char c)
{
    return idStart(c) || isDec(c);
}
bool isHex(char c)
{
    return isDec(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
bool isBin(char c)
{
    return c == '0' || c == '1';
}
bool isBlank(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v';
}
bool oneOf(char c, const char* set)
{
    if (!c) return false;
    for (; *set; ++set)
        if (*set == c) return true;
    return false;
}
bool isOp(char c)
{
    return oneOf(c, "+-*/%=!<>&|^~?:");
}
int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}
int skipBlanks(const char* s, int i, int n)
{
    while (i < n && isBlank(s[i])) ++i;
    return i;
}
int runOf(const char* s, int i, int n, char c)
{
    int j = i;
    while (j < n && s[j] == c) ++j;
    return j - i;
}
// The word that starts at i after blanks, or an empty view.
StringView wordAt(const char* s, int i, int n)
{
    i = skipBlanks(s, i, n);
    if (i >= n || !idStart(s[i])) return StringView();
    int j = i;
    while (j < n && idChar(s[j])) ++j;
    return StringView(s + i, static_cast<size_t>(j - i));
}
int wordEnd(const char* s, int i, int n)
{
    i = skipBlanks(s, i, n);
    while (i < n && idChar(s[i])) ++i;
    return i;
}

int scanNumber(const char* s, int i, int n, bool java)
{
    auto run = [&](bool (*ok)(char))
    {
        while (i < n && (ok(s[i]) || s[i] == '_')) ++i;
    };
    if (s[i] == '0' && i + 1 < n && (s[i + 1] == 'x' || s[i + 1] == 'X'))
    {
        i += 2;
        run(isHex);
        if (java && i < n && s[i] == '.')
        {
            ++i;
            run(isHex);
        }
        if (java && i < n && (s[i] == 'p' || s[i] == 'P'))
        {
            ++i;
            if (i < n && (s[i] == '+' || s[i] == '-')) ++i;
            run(isDec);
        }
    }
    else if (s[i] == '0' && i + 1 < n && (s[i + 1] == 'b' || s[i + 1] == 'B'))
    {
        i += 2;
        run(isBin);
    }
    else
    {
        if (s[i] != '.') run(isDec);
        if (i + 1 < n && s[i] == '.' && isDec(s[i + 1]))
        {
            ++i;
            run(isDec);
        }
        if (i < n && (s[i] == 'e' || s[i] == 'E'))
        {
            int j = i + 1;
            if (j < n && (s[j] == '+' || s[j] == '-')) ++j;
            if (j < n && isDec(s[j]))
            {
                i = j;
                run(isDec);
            }
        }
    }
    const char* suffixes = java ? "lLfFdD" : "uUlLfFdDmM";
    const int most = java ? 1 : 2;
    for (int k = 0; k < most && i < n && oneOf(s[i], suffixes); ++k) ++i;
    return i;
}

// The end of a type argument list `<...>` that opens at i and closes on this line, followed by
// something a type can be followed by; -1 when it is a comparison. Bounded, so it stays linear.
int genericEnd(const char* s, int i, int n, bool java)
{
    int depth = 0, parens = 0;
    const int limit = n < i + 512 ? n : i + 512;
    for (int j = i; j < limit; ++j)
    {
        const char c = s[j];
        if (c == '<')
            ++depth;
        else if (c == '>')
        {
            if (--depth > 0) continue;
            const int k = skipBlanks(s, j + 1, n);
            if (k >= n || idStart(s[k]) || oneOf(s[k], "()[]{}>,;.?:*")) return j + 1;
            if ((s[k] == '=' || s[k] == '!') && k + 1 < n && (s[k + 1] == '=' || s[k + 1] == '>')) return j + 1; // => == !=
            return -1;
        }
        else if (c == '(')
            ++parens;
        else if (c == ')')
        {
            if (--parens < 0) return -1;
        }
        else if (isDec(c))
        {
            if (j == i || !idChar(s[j - 1])) return -1;
        }
        else if (idChar(c) || isBlank(c) || oneOf(c, ".,?[]*"))
        {
        }
        else if (c == ':' && j + 1 < n && s[j + 1] == ':')
            ++j;
        else if (java && (c == '@' || (c == '&' && !(j + 1 < n && s[j + 1] == '&'))))
        {
        }
        else
            return -1;
    }
    return -1;
}

// The `]` that closes the `[` at i on this line (strings and nested brackets skipped), or -1.
int bracketEnd(const char* s, int i, int n)
{
    int depth = 0;
    const int limit = n < i + 512 ? n : i + 512;
    for (int j = i; j < limit; ++j)
    {
        const char c = s[j];
        if (c == '"' || c == '\'')
        {
            ++j;
            while (j < limit && s[j] != c) j += s[j] == '\\' ? 2 : 1;
            if (j >= limit) return -1;
        }
        else if (c == '[' || c == '(')
            ++depth;
        else if (c == ']' || c == ')')
        {
            if (--depth == 0) return c == ']' ? j : -1;
            if (depth < 0) return -1;
        }
    }
    return -1;
}

// What came before the current token on this line.
enum class Prev
{
    None,    // nothing: the start of the line (or of a hole)
    Word,    // an identifier or a built-in type
    Keyword, // a keyword
    Literal, // a string, a number, a constant
    Close,   // ) or ]
    Punct,   // an operator, { } ; , . and the rest
};

struct PrevToken
{
    Prev kind = Prev::None;
    char ch = 0;       // Close and Punct: the character (an operator's last)
    StringView text;   // Word and Keyword: the word; Punct: the operator
    bool attrClose = false; // a `]` that closed an attribute section

    void word(StringView w, bool keyword)
    {
        kind = keyword ? Prev::Keyword : Prev::Word;
        text = w;
        attrClose = false;
    }
    void punct(char c)
    {
        kind = Prev::Punct;
        ch = c;
        text = StringView();
        attrClose = false;
    }
    void close(char c)
    {
        kind = Prev::Close;
        ch = c;
        attrClose = false;
    }
    void literal()
    {
        kind = Prev::Literal;
        attrClose = false;
    }
    bool dot() const
    {
        return kind == Prev::Punct && ch == '.';
    }
};

// Just after a `;` `{` or `}` of the code.
bool atRest(const PrevToken& prev, const char* s, int i, int n)
{
    return i > 0 && i < n && prev.kind == Prev::Punct && (prev.ch == ';' || prev.ch == '{' || prev.ch == '}') && s[i - 1] == prev.ch;
}

// ── C# ──────────────────────────────────────────────────────────────────

enum CsLeaf
{
    LeafNone = 0,
    LeafComment = 1,
    LeafVerbatim = 2, // @"..."
    LeafRaw = 3,      // """..."""
};
enum CsKind
{
    KindRegular = 0,  // $"..."
    KindVerbatim = 1, // $@"..."
    KindRaw = 2,      // $"""...""", $$"""..."""
};
enum CsAccessor
{
    AccNone = 0,
    AccPending = 1, // set/init/add/remove seen, its body not yet
    AccBlock = 2,
    AccArrow = 3,
};

struct CsLevel
{
    int kind = KindRegular;
    int quotes = 3;
    int dollars = 1;
    bool inHole = false;
    int braces = 0; // the hole's own braces
    int parens = 0; // ( [ in the hole, this line only
};

const int kMaxLevels = 8;    // interpolated strings nested on one line
const int kPackedLevels = 2; // carried to the next line

// The lexer state of a line, packed in an int:
//   0-1 leaf, 2-3 leaf quotes - 3, 4-5 levels carried, 6-15 and 16-25 the two innermost levels
//   (6 bits kind/quotes/dollars, 1 bit in a hole, 3 bits hole braces), 26-27 accessor,
//   28-29 accessor depth, 30 inside a query expression.
struct CsState
{
    int leaf = LeafNone;
    int leafQuotes = 3;
    int levels = 0;
    CsLevel level[kMaxLevels];
    int accessor = AccNone;
    int accessorDepth = 0;
    bool query = false;
};

CsState unpackCs(int packed)
{
    const unsigned v = static_cast<unsigned>(packed);
    CsState st;
    st.leaf = static_cast<int>(v & 3u);
    st.leafQuotes = 3 + static_cast<int>((v >> 2) & 3u);
    st.levels = clampi(static_cast<int>((v >> 4) & 3u), 0, kPackedLevels);
    for (int k = 0; k < st.levels; ++k)
    {
        const unsigned bits = (v >> (6 + 10 * k)) & 1023u;
        CsLevel& l = st.level[k];
        const int code = static_cast<int>(bits & 63u);
        if (code == 0)
            l.kind = KindRegular;
        else if (code == 1)
            l.kind = KindVerbatim;
        else
        {
            l.kind = KindRaw;
            l.dollars = clampi((code - 2) / 8 + 1, 1, 4);
            l.quotes = 3 + (code - 2) % 8;
        }
        l.inHole = ((bits >> 6) & 1u) != 0 || k + 1 < st.levels;
        l.braces = static_cast<int>((bits >> 7) & 7u);
    }
    if (st.leaf != LeafNone && st.levels > 0) st.level[st.levels - 1].inHole = true;
    st.accessor = static_cast<int>((v >> 26) & 3u);
    st.accessorDepth = static_cast<int>((v >> 28) & 3u);
    st.query = ((v >> 30) & 1u) != 0;
    return st;
}

int packCs(const CsState& st)
{
    unsigned v = static_cast<unsigned>(st.leaf) & 3u;
    v |= static_cast<unsigned>(clampi(st.leafQuotes, 3, 6) - 3) << 2;
    const int kept = st.levels < kPackedLevels ? st.levels : kPackedLevels;
    const int first = st.levels - kept;
    v |= static_cast<unsigned>(kept) << 4;
    for (int k = 0; k < kept; ++k)
    {
        const CsLevel& l = st.level[first + k];
        const unsigned code = l.kind == KindRegular  ? 0u
                              : l.kind == KindVerbatim ? 1u
                                                       : static_cast<unsigned>(2 + (clampi(l.dollars, 1, 4) - 1) * 8 + clampi(l.quotes, 3, 10) - 3);
        const unsigned bits = code | (l.inHole ? 64u : 0u) | (static_cast<unsigned>(clampi(l.braces, 0, 7)) << 7);
        v |= bits << (6 + 10 * k);
    }
    v |= static_cast<unsigned>(st.accessor & 3) << 26;
    v |= static_cast<unsigned>(clampi(st.accessorDepth, 0, 3)) << 28;
    if (st.query) v |= 1u << 30;
    return static_cast<int>(v);
}

bool isAccessModifier(StringView w)
{
    return w == "public" || w == "private" || w == "protected" || w == "internal" || w == "readonly";
}

bool isAttrTarget(StringView w)
{
    return w == "assembly" || w == "module" || w == "return" || w == "field" || w == "method" || w == "param" ||
           w == "property" || w == "type" || w == "event" || w == "typevar";
}

bool isLinqWord(StringView w)
{
    return w == "select" || w == "group" || w == "by" || w == "orderby" || w == "ascending" || w == "descending" ||
           w == "let" || w == "join" || w == "on" || w == "equals" || w == "into";
}

class CsLexer
{
public:
    CsLexer(const ct::HashSet<String>& keywords, const ct::HashSet<String>& types, const ct::HashSet<String>& constants,
            const ct::HashSet<String>& contextual, const String& text, int state, TokenSink* sink)
            : keywords_(keywords), types_(types), constants_(constants), contextual_(contextual), s_(text.c_str()),
              n_(static_cast<int>(text.size())), sink_(sink), st_(unpackCs(state))
    {
    }

    int run(int from)
    {
        int i = from;
        if (from > 0)
            prev_.punct(s_[from - 1]);
        else if (st_.leaf != LeafNone)
        {
            i = continueLeaf(0, 0);
            if (st_.leaf != LeafNone) return packCs(st_);
        }
        else if (st_.levels == 0)
        {
            const int first = skipBlanks(s_, 0, n_);
            if (first < n_ && s_[first] == '#')
            {
                directive(first);
                return packCs(st_);
            }
        }
        while (i < n_)
        {
            if (st_.levels > 0 && !top().inHole)
                i = stringText(i, i);
            else
                i = code(i);
            if (sink_ && st_.levels == 0 && !attr_ && st_.leaf == LeafNone && genericEnd_ <= i && atRest(prev_, s_, i, n_) && sink_->rest(i, packCs(st_)))
                return packCs(st_);
        }
        // a regular interpolated string ends with its line
        while (st_.levels > 0 && !top().inHole && top().kind == KindRegular) --st_.levels;
        return packCs(st_);
    }

private:
    const ct::HashSet<String>& keywords_;
    const ct::HashSet<String>& types_;
    const ct::HashSet<String>& constants_;
    const ct::HashSet<String>& contextual_;
    const char* s_;
    int n_;
    TokenSink* sink_;
    CsState st_;
    PrevToken prev_;
    int genericEnd_ = -1;
    bool attr_ = false;     // inside an attribute section [...]
    int attrDepth_ = 0;     // ( [ inside it
    bool attrName_ = false; // the next word names an attribute

    CsLevel& top()
    {
        return st_.level[st_.levels - 1];
    }
    CsLevel* hole()
    {
        return st_.levels > 0 ? &top() : nullptr;
    }

    void emit(int a, int b, TT t)
    {
        if (sink_ && a < b) sink_->token(a, b, t, st_.levels);
    }

    int continueLeaf(int i, int start)
    {
        if (st_.leaf == LeafComment)
        {
            while (i < n_ && !(s_[i] == '*' && i + 1 < n_ && s_[i + 1] == '/')) ++i;
            if (i < n_)
            {
                i += 2;
                st_.leaf = LeafNone;
            }
            emit(start, i, TT::Comment);
            return i;
        }
        if (st_.leaf == LeafVerbatim)
        {
            while (i < n_)
            {
                if (s_[i] == '"')
                {
                    if (i + 1 < n_ && s_[i + 1] == '"')
                    {
                        i += 2;
                        continue;
                    }
                    ++i;
                    st_.leaf = LeafNone;
                    break;
                }
                ++i;
            }
        }
        else
        {
            while (i < n_)
            {
                if (s_[i] == '"')
                {
                    const int r = runOf(s_, i, n_, '"');
                    i += r;
                    if (r >= st_.leafQuotes)
                    {
                        st_.leaf = LeafNone;
                        break;
                    }
                    continue;
                }
                ++i;
            }
        }
        emit(start, i, TT::String);
        if (st_.leaf == LeafNone) prev_.literal();
        return i;
    }

    // The text of the innermost interpolated string, from i; its span starts at `start`.
    int stringText(int i, int start)
    {
        CsLevel& l = top();
        while (i < n_)
        {
            const char c = s_[i];
            if (c == '\\' && l.kind == KindRegular)
            {
                i += 2;
                continue;
            }
            if (c == '"')
            {
                if (l.kind == KindRegular) return closeString(start, i + 1);
                if (l.kind == KindVerbatim)
                {
                    if (i + 1 < n_ && s_[i + 1] == '"')
                    {
                        i += 2;
                        continue;
                    }
                    return closeString(start, i + 1);
                }
                const int r = runOf(s_, i, n_, '"');
                i += r;
                if (r >= l.quotes) return closeString(start, i);
                continue;
            }
            if (c == '{')
            {
                const int r = runOf(s_, i, n_, '{');
                const int need = l.kind == KindRaw ? l.dollars : 1;
                if (l.kind != KindRaw && r >= 2)
                {
                    i += 2;
                    continue;
                }
                if (r < need)
                {
                    i += r;
                    continue;
                }
                i += r - need;
                emit(start, i, TT::String);
                emit(i, i + need, TT::Bracket);
                l.inHole = true;
                l.braces = 0;
                l.parens = 0;
                prev_ = PrevToken();
                return i + need;
            }
            if (c == '}' && l.kind != KindRaw && i + 1 < n_ && s_[i + 1] == '}')
            {
                i += 2;
                continue;
            }
            ++i;
        }
        if (i > n_) i = n_;
        emit(start, i, TT::String);
        return i;
    }

    int closeString(int start, int i)
    {
        if (i > n_) i = n_;
        emit(start, i, TT::String);
        --st_.levels;
        prev_.literal();
        return i;
    }

    void push(int kind, int quotes, int dollars)
    {
        CsLevel& l = st_.level[st_.levels++];
        l = CsLevel();
        l.kind = kind;
        l.quotes = quotes;
        l.dollars = dollars;
    }

    // A string or char literal starting at i (with its $ and @ prefixes), or -1.
    int stringStart(int i)
    {
        int j = i, dollars = 0;
        bool at = false;
        while (j < n_ && s_[j] == '$')
        {
            ++dollars;
            ++j;
        }
        if (j < n_ && s_[j] == '@')
        {
            at = true;
            ++j;
            while (j < n_ && s_[j] == '$')
            {
                ++dollars;
                ++j;
            }
        }
        if (j >= n_) return -1;
        if (s_[j] == '\'' && j == i) return charLiteral(i);
        if (s_[j] != '"') return -1;
        const bool room = st_.levels < kMaxLevels;
        const int q = runOf(s_, j, n_, '"');
        if (!at && q >= 3)
        {
            if (dollars > 0 && room)
            {
                push(KindRaw, q, dollars);
                return stringText(j + q, i);
            }
            st_.leaf = LeafRaw;
            st_.leafQuotes = q;
            return continueLeaf(j + q, i);
        }
        if (at)
        {
            if (dollars > 0 && room)
            {
                push(KindVerbatim, 3, 1);
                return stringText(j + 1, i);
            }
            st_.leaf = LeafVerbatim;
            return continueLeaf(j + 1, i);
        }
        if (dollars > 0 && room)
        {
            push(KindRegular, 3, 1);
            return stringText(j + 1, i);
        }
        int k = j + 1;
        while (k < n_)
        {
            if (s_[k] == '\\')
            {
                k += 2;
                continue;
            }
            if (s_[k++] == '"') break;
        }
        if (k > n_) k = n_;
        emit(i, k, TT::String);
        prev_.literal();
        return k;
    }

    int charLiteral(int i)
    {
        int k = i + 1;
        while (k < n_)
        {
            if (s_[k] == '\\')
            {
                k += 2;
                continue;
            }
            if (s_[k++] == '\'') break;
        }
        if (k > n_) k = n_;
        emit(i, k, TT::String);
        prev_.literal();
        return k;
    }

    void directive(int i)
    {
        const StringView w = wordAt(s_, i + 1, n_);
        if (w == "region" || w == "endregion")
        {
            emit(i, n_, TT::Preprocessor);
            return;
        }
        int k = i;
        while (k + 1 < n_ && !(s_[k] == '/' && s_[k + 1] == '/')) ++k;
        if (k + 1 >= n_) k = n_;
        emit(i, k, TT::Preprocessor);
        emit(k, n_, TT::Comment);
    }

    void docComment(int i)
    {
        int a = i, j = i + 3;
        while (j < n_)
        {
            if (s_[j] != '<')
            {
                ++j;
                continue;
            }
            emit(a, j, TT::Comment);
            int k = j + 1;
            while (k < n_ && s_[k] != '>') ++k;
            if (k < n_) ++k;
            emit(j, k, TT::CommentTag);
            a = j = k;
        }
        emit(a, n_, TT::Comment);
    }

    int code(int i)
    {
        const char c = s_[i];
        if (isBlank(c)) return skipBlanks(s_, i, n_);
        if (CsLevel* h = hole())
        {
            if (c == '}' && h->braces == 0)
            {
                const int need = h->kind == KindRaw ? h->dollars : 1;
                if (runOf(s_, i, n_, '}') >= need)
                {
                    emit(i, i + need, TT::Bracket);
                    h->inHole = false;
                    return i + need;
                }
            }
            if (c == ':' && h->braces == 0 && h->parens == 0 && !(i + 1 < n_ && s_[i + 1] == ':'))
            {
                // the format: text up to the hole's end
                int j = i + 1;
                while (j < n_ && s_[j] != '}' && s_[j] != '"') ++j;
                emit(i, j, TT::String);
                prev_.literal();
                return j;
            }
        }
        if (c == '/' && i + 1 < n_ && s_[i + 1] == '/')
        {
            if (st_.levels == 0 && i + 2 < n_ && s_[i + 2] == '/' && !(i + 3 < n_ && s_[i + 3] == '/'))
                docComment(i);
            else
                emit(i, n_, TT::Comment);
            return n_;
        }
        if (c == '/' && i + 1 < n_ && s_[i + 1] == '*')
        {
            st_.leaf = LeafComment;
            return continueLeaf(i + 2, i);
        }
        if (c == '"' || c == '\'' || c == '$' || c == '@')
        {
            const int j = stringStart(i);
            if (j >= 0) return j;
            if (c == '@' && i + 1 < n_ && idStart(s_[i + 1]))
            {
                // @if: a verbatim identifier, a name
                int k = i + 1;
                while (k < n_ && idChar(s_[k])) ++k;
                emit(i, k, TT::Default);
                prev_.word(StringView(s_ + i + 1, static_cast<size_t>(k - i - 1)), false);
                return k;
            }
        }
        if (isDec(c) || (c == '.' && i + 1 < n_ && isDec(s_[i + 1]) && prev_.kind != Prev::Word && prev_.kind != Prev::Close))
        {
            const int j = scanNumber(s_, i, n_, false);
            emit(i, j, TT::Number);
            prev_.literal();
            return j;
        }
        if (idStart(c)) return word(i);
        if (i < genericEnd_ && (c == '<' || c == '>'))
        {
            emit(i, i + 1, TT::Bracket);
            prev_.punct(c);
            return i + 1;
        }
        if (oneOf(c, "()[]{}")) return bracket(i);
        if (isOp(c)) return op(i);
        if (sink_) sink_->punct(i, st_.levels);
        if (c == ';' && st_.levels == 0)
        {
            if (st_.accessor == AccPending || st_.accessor == AccArrow) st_.accessor = AccNone;
            st_.query = false;
        }
        // [A, B], [System.Serializable]: the next word names an attribute too
        if (attr_ && attrDepth_ == 0) attrName_ = c == ',' || (c == '.' && prev_.kind == Prev::Word);
        prev_.punct(c);
        return i + 1;
    }

    int word(int i)
    {
        int j = i;
        while (j < n_ && idChar(s_[j])) ++j;
        const StringView w(s_ + i, static_cast<size_t>(j - i));
        if (attr_ && attrName_ && attrDepth_ == 0)
        {
            const int k = skipBlanks(s_, j, n_);
            if (k < n_ && s_[k] == ':' && !(k + 1 < n_ && s_[k + 1] == ':') && isAttrTarget(w))
            {
                emit(i, j, TT::Keyword);
                prev_.word(w, true);
                return j;
            }
            emit(i, j, TT::Attribute);
            attrName_ = false;
            prev_.word(w, false);
            return j;
        }
        TT t = TT::Default;
        if (contextual_.contains(w))
            t = contextual(w, j);
        else if (keywords_.contains(w))
            t = TT::Keyword;
        else if (types_.contains(w))
            t = TT::Type;
        else if (constants_.contains(w))
            t = TT::Constant;
        if (t == TT::Default || t == TT::Type)
        {
            int k = skipBlanks(s_, j, n_);
            if (k < n_ && s_[k] == '<' && k >= genericEnd_)
            {
                const int e = genericEnd(s_, k, n_, false);
                if (e > 0)
                {
                    genericEnd_ = e;
                    k = skipBlanks(s_, e, n_);
                }
            }
            if (t == TT::Default && k < n_ && s_[k] == '(') t = TT::Function;
        }
        emit(i, j, t);
        if (t == TT::Constant)
            prev_.literal();
        else
            prev_.word(w, t == TT::Keyword);
        return j;
    }

    TT contextual(StringView w, int end)
    {
        if (prev_.dot()) return TT::Default;
        const int k = skipBlanks(s_, end, n_);
        const char next = k < n_ ? s_[k] : '\0';
        const char next2 = k + 1 < n_ ? s_[k + 1] : '\0';
        const bool nextId = idStart(next) || next == '@';
        const bool assigned = next == '=' && next2 != '=' && next2 != '>';
        const bool nameUse = assigned || oneOf(next, ";,)].}");
        const Prev p = prev_.kind;
        const bool afterValue = p == Prev::Word || p == Prev::Literal || p == Prev::Close;
        if (w == "var") return nextId || next == '(' ? TT::Keyword : TT::Default;
        if (w == "dynamic" || w == "nint" || w == "nuint") return assigned || next == ';' ? TT::Default : TT::Type;
        if (w == "value") return st_.accessor == AccBlock || st_.accessor == AccArrow ? TT::Keyword : TT::Default;
        if (w == "get" || w == "set" || w == "init" || w == "add" || w == "remove")
        {
            const bool before = p == Prev::None || (p == Prev::Punct && oneOf(prev_.ch, "{};")) ||
                                (p == Prev::Close && prev_.ch == ']') || (p == Prev::Keyword && isAccessModifier(prev_.text));
            const bool after = next == '\0' || next == ';' || next == '{' || (next == '=' && next2 == '>') ||
                               (next == '/' && (next2 == '/' || next2 == '*'));
            if (!before || !after || st_.levels > 0) return TT::Default;
            st_.accessor = w == "get" ? AccNone : AccPending;
            st_.accessorDepth = 0;
            return TT::Keyword;
        }
        if (w == "with") return next == '{' && afterValue ? TT::Keyword : TT::Default;
        if (w == "nameof") return next == '(' ? TT::Keyword : TT::Default;
        if (w == "when") return afterValue && !nameUse && next != '\0' ? TT::Keyword : TT::Default;
        if (w == "where")
            return nextId && (st_.query || p == Prev::None || p == Prev::Word || p == Prev::Close || (p == Prev::Punct && prev_.ch == '>'))
                           ? TT::Keyword
                           : TT::Default;
        const bool patternNext = nextId || isDec(next) || oneOf(next, "(<>'\"-[{!");
        if (w == "and" || w == "or") return (afterValue || p == Prev::Keyword) && patternNext ? TT::Keyword : TT::Default;
        if (w == "not")
            return (p == Prev::Keyword || p == Prev::None || (p == Prev::Punct && oneOf(prev_.ch, "(,["))) && patternNext
                           ? TT::Keyword
                           : TT::Default;
        if (w == "async") return nextId || next == '(' ? TT::Keyword : TT::Default;
        if (w == "await") return (nextId || oneOf(next, "(\"$")) ? TT::Keyword : TT::Default;
        if (w == "yield")
        {
            const StringView nw = wordAt(s_, k, n_);
            return nw == "return" || nw == "break" ? TT::Keyword : TT::Default;
        }
        if (w == "partial" || w == "record" || w == "required" || w == "scoped") return nextId ? TT::Keyword : TT::Default;
        if (w == "global") return (next == ':' && next2 == ':') || wordAt(s_, k, n_) == "using" ? TT::Keyword : TT::Default;
        if (w == "file")
        {
            const StringView nw = wordAt(s_, k, n_);
            return nw == "class" || nw == "struct" || nw == "record" || nw == "interface" || nw == "enum" || nw == "sealed" ||
                                   nw == "static" || nw == "abstract" || nw == "readonly" || nw == "unsafe" || nw == "partial" ||
                                   nw == "ref"
                           ? TT::Keyword
                           : TT::Default;
        }
        if (w == "unmanaged" || w == "notnull") return p == Prev::Punct && oneOf(prev_.ch, ":,") ? TT::Keyword : TT::Default;
        if (w == "from")
        {
            // from x in xs, from int x in xs
            if (!nextId) return TT::Default;
            int e = wordEnd(s_, k, n_);
            if (wordAt(s_, e, n_) != "in")
            {
                e = wordEnd(s_, e, n_);
                if (wordAt(s_, e, n_) != "in") return TT::Default;
            }
            st_.query = true;
            return TT::Keyword;
        }
        if (isLinqWord(w)) return st_.query && !assigned ? TT::Keyword : TT::Default;
        return TT::Default;
    }

    bool attributeStart(int i)
    {
        if (st_.levels > 0) return false;
        const Prev p = prev_.kind;
        const bool atStart = p == Prev::None || (p == Prev::Punct && oneOf(prev_.ch, "{};")) ||
                             (p == Prev::Close && prev_.ch == ']' && prev_.attrClose);
        const bool inParams = p == Prev::Punct && (prev_.ch == '(' || prev_.ch == ',');
        if (!atStart && !inParams) return false;
        const int k = skipBlanks(s_, i + 1, n_);
        if (k >= n_ || !idStart(s_[k])) return false;
        const int e = bracketEnd(s_, i, n_);
        if (e < 0) return false;
        const int f = skipBlanks(s_, e + 1, n_);
        if (f >= n_) return atStart;
        if (idStart(s_[f]) || s_[f] == '[') return true;
        return atStart && s_[f] == '/' && f + 1 < n_ && (s_[f + 1] == '/' || s_[f + 1] == '*');
    }

    int bracket(int i)
    {
        const char c = s_[i];
        emit(i, i + 1, TT::Bracket);
        if (attr_)
        {
            if (c == ']' && attrDepth_ == 0)
            {
                attr_ = false;
                prev_.close(c);
                prev_.attrClose = true;
                return i + 1;
            }
            if (c == '(' || c == '[')
                ++attrDepth_;
            else if ((c == ')' || c == ']') && attrDepth_ > 0)
                --attrDepth_;
        }
        else if (c == '[' && attributeStart(i))
        {
            attr_ = true;
            attrDepth_ = 0;
            attrName_ = true;
            prev_.punct(c);
            return i + 1;
        }
        if (CsLevel* h = hole())
        {
            if (c == '{')
                ++h->braces;
            else if (c == '}')
            {
                if (h->braces > 0) --h->braces;
            }
            else if (c == '(' || c == '[')
                ++h->parens;
            else if (h->parens > 0)
                --h->parens;
        }
        else if (c == '{')
        {
            if (st_.accessor == AccPending)
            {
                st_.accessor = AccBlock;
                st_.accessorDepth = 1;
            }
            else if (st_.accessor == AccBlock && st_.accessorDepth < 3)
                ++st_.accessorDepth;
        }
        else if (c == '}')
        {
            if (st_.accessor == AccBlock && --st_.accessorDepth <= 0)
            {
                st_.accessor = AccNone;
                st_.accessorDepth = 0;
            }
            else if (st_.accessor == AccPending)
                st_.accessor = AccNone;
        }
        if (c == ')' || c == ']')
            prev_.close(c);
        else
            prev_.punct(c);
        return i + 1;
    }

    int op(int i)
    {
        CsLevel* h = hole();
        int j = i;
        while (j < n_ && isOp(s_[j]))
        {
            if (j < genericEnd_ && (s_[j] == '<' || s_[j] == '>')) break;
            if (h && s_[j] == ':' && !(j + 1 < n_ && s_[j + 1] == ':') && !(j > i && s_[j - 1] == ':')) break;
            ++j;
        }
        if (j == i) j = i + 1;
        emit(i, j, TT::Operator);
        const StringView o(s_ + i, static_cast<size_t>(j - i));
        if (!h && o == "=>" && st_.accessor == AccPending) st_.accessor = AccArrow;
        prev_.punct(s_[j - 1]);
        prev_.text = o;
        return j;
    }
};

// ── Java ────────────────────────────────────────────────────────────────

enum JavaState
{
    JavaNormal = 0,
    JavaComment = 1,
    JavaDoc = 2,
    JavaTextBlock = 3,
};

class JavaLexer
{
public:
    JavaLexer(const ct::HashSet<String>& keywords, const ct::HashSet<String>& types, const ct::HashSet<String>& constants,
              const String& text, int state, TokenSink* sink)
            : keywords_(keywords), types_(types), constants_(constants), s_(text.c_str()), n_(static_cast<int>(text.size())),
              sink_(sink), state_(state >= JavaNormal && state <= JavaTextBlock ? state : JavaNormal)
    {
    }

    int run(int from)
    {
        int i = from;
        if (from > 0)
            prev_.punct(s_[from - 1]);
        else if (state_ != JavaNormal)
            i = resume(0, 0);
        while (i < n_)
        {
            i = code(i);
            if (sink_ && state_ == JavaNormal && genericEnd_ <= i && atRest(prev_, s_, i, n_) && sink_->rest(i, state_)) break;
        }
        return state_;
    }

private:
    const ct::HashSet<String>& keywords_;
    const ct::HashSet<String>& types_;
    const ct::HashSet<String>& constants_;
    const char* s_;
    int n_;
    TokenSink* sink_;
    int state_;
    PrevToken prev_;
    int genericEnd_ = -1;

    void emit(int a, int b, TT t)
    {
        if (sink_ && a < b) sink_->token(a, b, t, 0);
    }

    int resume(int i, int start)
    {
        if (state_ == JavaComment)
        {
            while (i < n_ && !(s_[i] == '*' && i + 1 < n_ && s_[i + 1] == '/')) ++i;
            if (i < n_)
            {
                i += 2;
                state_ = JavaNormal;
            }
            emit(start, i, TT::Comment);
            return i;
        }
        if (state_ == JavaDoc) return javadoc(i, start);
        while (i < n_)
        {
            if (s_[i] == '\\')
            {
                i += 2;
                continue;
            }
            if (s_[i] == '"' && runOf(s_, i, n_, '"') >= 3)
            {
                i += 3;
                state_ = JavaNormal;
                break;
            }
            ++i;
        }
        if (i > n_) i = n_;
        emit(start, i, TT::String);
        if (state_ == JavaNormal) prev_.literal();
        return i;
    }

    bool endsComment(int k) const
    {
        return s_[k] == '*' && k + 1 < n_ && s_[k + 1] == '/';
    }

    // Javadoc from i: @tags, {@inline tags} and <html> in the tag colour.
    int javadoc(int i, int start)
    {
        int a = start, j = i;
        while (j < n_)
        {
            const char c = s_[j];
            if (endsComment(j))
            {
                j += 2;
                emit(a, j, TT::Comment);
                state_ = JavaNormal;
                return j;
            }
            int k = -1;
            if (c == '{' && j + 1 < n_ && s_[j + 1] == '@')
            {
                k = j + 1;
                while (k < n_ && s_[k] != '}' && !endsComment(k)) ++k;
                if (k < n_ && s_[k] == '}') ++k;
            }
            else if (c == '@' && j + 1 < n_ && idStart(s_[j + 1]) && (j == 0 || isBlank(s_[j - 1]) || s_[j - 1] == '*'))
            {
                k = j + 1;
                while (k < n_ && idChar(s_[k])) ++k;
            }
            else if (c == '<' && j + 1 < n_ && (isLetter(s_[j + 1]) || s_[j + 1] == '/'))
            {
                k = j + 1;
                while (k < n_ && s_[k] != '>' && !endsComment(k)) ++k;
                if (k < n_ && s_[k] == '>') ++k;
            }
            if (k < 0)
            {
                ++j;
                continue;
            }
            emit(a, j, TT::Comment);
            emit(j, k, TT::CommentTag);
            a = j = k;
        }
        emit(a, n_, TT::Comment);
        return n_;
    }

    int code(int i)
    {
        const char c = s_[i];
        if (isBlank(c)) return skipBlanks(s_, i, n_);
        if (c == '/' && i + 1 < n_ && s_[i + 1] == '/')
        {
            emit(i, n_, TT::Comment);
            return n_;
        }
        if (c == '/' && i + 1 < n_ && s_[i + 1] == '*')
        {
            if (i + 2 < n_ && s_[i + 2] == '*' && !(i + 3 < n_ && s_[i + 3] == '/'))
            {
                state_ = JavaDoc;
                return javadoc(i + 3, i);
            }
            state_ = JavaComment;
            return resume(i + 2, i);
        }
        if (c == '"')
        {
            if (runOf(s_, i, n_, '"') >= 3)
            {
                state_ = JavaTextBlock;
                return resume(i + 3, i);
            }
            return quoted(i, '"');
        }
        if (c == '\'') return quoted(i, '\'');
        if (c == '@' && i + 1 < n_ && idStart(s_[i + 1]))
        {
            int k = i + 1;
            while (k < n_ && idChar(s_[k])) ++k;
            const StringView w(s_ + i + 1, static_cast<size_t>(k - i - 1));
            if (w == "interface")
            {
                emit(i, k, TT::Keyword);
                prev_.word(StringView(s_ + i, static_cast<size_t>(k - i)), true);
                return k;
            }
            while (k + 1 < n_ && s_[k] == '.' && idStart(s_[k + 1]))
            {
                ++k;
                while (k < n_ && idChar(s_[k])) ++k;
            }
            emit(i, k, TT::Attribute);
            prev_.punct('@'); // an annotation: what follows starts afresh
            return k;
        }
        if (isDec(c) || (c == '.' && i + 1 < n_ && isDec(s_[i + 1]) && prev_.kind != Prev::Word && prev_.kind != Prev::Close))
        {
            const int j = scanNumber(s_, i, n_, true);
            emit(i, j, TT::Number);
            prev_.literal();
            return j;
        }
        if (idStart(c)) return word(i);
        if (c == '<' && i >= genericEnd_ && (prev_.kind == Prev::Keyword || prev_.kind == Prev::None || prev_.dot() || (prev_.kind == Prev::Punct && prev_.ch == '@')))
        {
            const int e = genericEnd(s_, i, n_, true);
            if (e > 0) genericEnd_ = e;
        }
        if (i < genericEnd_ && (c == '<' || c == '>'))
        {
            emit(i, i + 1, TT::Bracket);
            prev_.punct(c);
            return i + 1;
        }
        if (oneOf(c, "()[]{}"))
        {
            emit(i, i + 1, TT::Bracket);
            if (c == ')' || c == ']')
                prev_.close(c);
            else
                prev_.punct(c);
            return i + 1;
        }
        if (isOp(c))
        {
            int j = i;
            while (j < n_ && isOp(s_[j]) && !(j < genericEnd_ && (s_[j] == '<' || s_[j] == '>'))) ++j;
            if (j == i) j = i + 1;
            emit(i, j, TT::Operator);
            prev_.punct(s_[j - 1]);
            prev_.text = StringView(s_ + i, static_cast<size_t>(j - i));
            return j;
        }
        if (sink_) sink_->punct(i, 0);
        prev_.punct(c);
        return i + 1;
    }

    int quoted(int i, char quote)
    {
        int k = i + 1;
        while (k < n_)
        {
            if (s_[k] == '\\')
            {
                k += 2;
                continue;
            }
            if (s_[k++] == quote) break;
        }
        if (k > n_) k = n_;
        emit(i, k, TT::String);
        prev_.literal();
        return k;
    }

    int word(int i)
    {
        int j = i;
        while (j < n_ && idChar(s_[j])) ++j;
        StringView w(s_ + i, static_cast<size_t>(j - i));
        TT t = TT::Default;
        const bool afterDot = prev_.dot();
        const int k = skipBlanks(s_, j, n_);
        const char next = k < n_ ? s_[k] : '\0';
        const bool nextId = idStart(next);
        const Prev p = prev_.kind;
        if (w == "non" && j + 7 <= n_ && s_[j] == '-' && StringView(s_ + j + 1, 6) == "sealed" && (j + 7 == n_ || !idChar(s_[j + 7])) &&
                !afterDot && !wordAt(s_, j + 7, n_).empty())
        {
            j += 7;
            w = StringView(s_ + i, static_cast<size_t>(j - i));
            t = TT::Keyword;
        }
        else if (w == "var" || w == "record" || w == "sealed")
            t = !afterDot && nextId ? TT::Keyword : TT::Default;
        else if (w == "permits")
            t = nextId && (p == Prev::Word || p == Prev::Close || (p == Prev::Punct && prev_.ch == '>')) ? TT::Keyword : TT::Default;
        else if (w == "yield")
        {
            const bool statement = p == Prev::None || (p == Prev::Punct && (oneOf(prev_.ch, "{};:") || prev_.text == "->"));
            t = !afterDot && statement && !oneOf(next, "=.;,)[") ? TT::Keyword : TT::Default;
        }
        else if (w == "when")
        {
            const bool assigned = next == '=' && !(k + 1 < n_ && s_[k + 1] == '=');
            t = (p == Prev::Word || p == Prev::Close) && !assigned && !oneOf(next, ";,).") && next != '\0' ? TT::Keyword : TT::Default;
        }
        else if (keywords_.contains(w))
            t = TT::Keyword;
        else if (types_.contains(w))
            t = TT::Type;
        else if (constants_.contains(w))
            t = TT::Constant;
        if (t == TT::Default || t == TT::Type)
        {
            int f = k;
            if (f < n_ && s_[f] == '<' && f >= genericEnd_)
            {
                const int e = genericEnd(s_, f, n_, true);
                if (e > 0)
                {
                    genericEnd_ = e;
                    f = skipBlanks(s_, e, n_);
                }
            }
            if (t == TT::Default && f < n_ && s_[f] == '(') t = TT::Function;
        }
        emit(i, j, t);
        if (t == TT::Constant)
            prev_.literal();
        else
            prev_.word(w, t == TT::Keyword);
        return j;
    }
};

// Collects spans for highlightLine.
class SpanSink : public TokenSink
{
public:
    explicit SpanSink(ct::Vector<SyntaxHighlighter::Span>& spans)
            : spans_(spans)
    {
    }
    void token(int start, int end, TT type, int) override
    {
        spans_.push_back({ start, end, type });
    }

private:
    ct::Vector<SyntaxHighlighter::Span>& spans_;
};

// Counts the code braces of a line for foldDelta.
class BraceSink : public TokenSink
{
public:
    explicit BraceSink(const String& text)
            : text_(text)
    {
    }
    void token(int start, int end, TT type, int nested) override
    {
        if (nested != 0 || type != TT::Bracket || end != start + 1) return;
        if (text_[static_cast<size_t>(start)] == '{') ++delta;
        if (text_[static_cast<size_t>(start)] == '}') --delta;
    }
    int delta = 0;

private:
    const String& text_;
};

// The spans of a line after an edit: those of the tokens from a mark on, until a mark of the old line that finds the lexer as it was.
class EditSink : public TokenSink
{
public:
    using Marks = SyntaxHighlighter::LineMarks;
    static constexpr int step = 512;

    EditSink(const String& text, Marks& marks)
            : text_(text), marks_(marks)
    {
    }
    void token(int start, int end, TT type, int nested) override
    {
        spans.push_back({ start, end, type });
        if (nested != 0 || type != TT::Bracket || end != start + 1) return;
        const char c = text_[static_cast<size_t>(start)];
        if (c == '{') ++braces;
        if (c == '}') --braces;
    }
    bool rest(int at, int state) override
    {
        while (next < old.size() && old[next].at + delta < at) ++next;
        if (at > editEnd && next < old.size() && old[next].at + delta == at && old[next].state == state)
        {
            joined = true;
            return true;
        }
        if (at >= (marks_.list.empty() ? 0 : marks_.list.back().at) + step) marks_.list.push_back({ at, state, braces, keep + spans.size() });
        return false;
    }

    ct::Vector<SyntaxHighlighter::Span> spans;
    ct::Vector<Marks::Mark> old;
    size_t next = 0;
    size_t keep = 0;
    int editEnd = 0;
    int delta = 0;
    int braces = 0;
    bool joined = false;

private:
    const String& text_;
    Marks& marks_;
};

// How far into the line the edit must be for the lexer not to have seen it from `at` back: it looks 512 letters ahead, and past blanks.
bool settled(const String& text, int at, int head)
{
    const int n = static_cast<int>(text.size());
    const int seen = at + 520;
    return seen < head && skipBlanks(text.c_str(), seen, n) + 4 <= head;
}

// `lex(state, sink, from)`. Returns the state at the end; false in `joined` when all the rest was read.
template<typename Lex>
int readEdit(Lex lex, const String& before, const String& text, int above, const ct::Vector<SyntaxHighlighter::Span>& spans, int endState,
        SyntaxHighlighter::LineMarks& marks, EditSink& sink, size_t& oldSpan)
{
    size_t head = 0, tail = 0;
    detail::commonEnds(before.c_str(), before.size(), text.c_str(), text.size(), head, tail);
    const int n = static_cast<int>(text.size());
    sink.delta = n - static_cast<int>(before.size());
    sink.editEnd = n - static_cast<int>(tail);
    size_t good = 0;
    while (good < marks.list.size() && marks.list[good].at + 520 < static_cast<int>(head)) ++good;
    while (good > 0 && !settled(text, marks.list[good - 1].at, static_cast<int>(head))) --good;
    for (size_t k = good; k < marks.list.size(); ++k) sink.old.push_back(marks.list[k]);
    marks.list.resize(good);
    int from = 0, state = above;
    if (good > 0)
    {
        const EditSink::Marks::Mark& mark = marks.list.back();
        from = mark.at;
        state = mark.state;
        sink.braces = mark.braces;
        sink.keep = mark.spans;
    }
    state = lex(state, &sink, from);
    oldSpan = spans.size();
    if (sink.joined)
    {
        const EditSink::Marks::Mark mark = sink.old[sink.next];
        oldSpan = mark.spans;
        const int braces = sink.braces - mark.braces;
        const size_t now = sink.keep + sink.spans.size();
        for (size_t k = sink.next; k < sink.old.size(); ++k)
        {
            const EditSink::Marks::Mark& m = sink.old[k];
            marks.list.push_back({ m.at + sink.delta, m.state, m.braces + braces, m.spans + now - mark.spans });
        }
        marks.braces += braces;
        state = endState;
    }
    else
        marks.braces = sink.braces;
    const int first = skipBlanks(text.c_str(), 0, n);
    marks.folds = above == 0 && !(first < n && text[static_cast<size_t>(first)] == '#');
    return state;
}

} // anonymous namespace

// ═════════════════════════════════════════════════════════════════════════════
//  CSharpHighlighter
// ═════════════════════════════════════════════════════════════════════════════

CSharpHighlighter::CSharpHighlighter()
{
    setKeywords({ "abstract", "as", "base", "break", "case", "catch", "checked", "class", "const", "continue", "default",
            "delegate", "do", "else", "enum", "event", "explicit", "extern", "finally", "fixed", "for", "foreach", "goto",
            "if", "implicit", "in", "interface", "internal", "is", "lock", "namespace", "new", "operator", "out",
            "override", "params", "private", "protected", "public", "readonly", "ref", "return", "sealed", "sizeof",
            "stackalloc", "static", "struct", "switch", "this", "throw", "try", "typeof", "unchecked", "unsafe", "using",
            "virtual", "volatile", "while",
            // contextual: in the set for completion, coloured by the rules of CsLexer::contextual
            "var", "value", "get", "set", "init", "add", "remove", "record", "when", "where", "and", "or", "not", "with",
            "nameof", "async", "await", "yield", "partial", "global", "file", "required", "scoped", "unmanaged", "notnull",
            "from", "select", "group", "by", "orderby", "ascending", "descending", "let", "join", "on", "equals", "into" });
    setTypes({ "bool", "byte", "sbyte", "char", "decimal", "double", "float", "int", "uint", "nint", "nuint", "long",
            "ulong", "short", "ushort", "object", "string", "void", "dynamic" });
    setConstants({ "true", "false", "null" });
    static const char* const contextual[] = { "var", "value", "get", "set", "init", "add", "remove", "record", "when",
        "where", "and", "or", "not", "with", "nameof", "async", "await", "yield", "partial", "global", "file", "required",
        "scoped", "unmanaged", "notnull", "from", "select", "group", "by", "orderby", "ascending", "descending", "let",
        "join", "on", "equals", "into", "dynamic", "nint", "nuint" };
    for (const char* w: contextual) contextual_.insert(String(w));
}

int CSharpHighlighter::lex(const String& text, int prevState, TokenSink* sink, int from) const
{
    return CsLexer(keywords_, types_, constants_, contextual_, text, prevState, sink).run(from);
}

bool CSharpHighlighter::highlightEdited(const String& before, const String& text, int above, ct::Vector<Span>& spans, int& state, LineMarks& marks) const
{
    EditSink sink(text, marks);
    size_t old = 0;
    state = readEdit([&](int from, TokenSink* to, int at) { return lex(text, from, to, at); }, before, text, above, spans, state, marks, sink, old);
    spliceSpans(spans, sink.keep, sink.spans, sink.spans.size(), old, sink.delta);
    return true;
}

SyntaxHighlighter::HighlightResult CSharpHighlighter::highlightLine(int, const String& text, int prevState) const
{
    HighlightResult result;
    SpanSink sink(result.spans);
    result.state = lex(text, prevState, &sink);
    return result;
}

int CSharpHighlighter::endState(int, const String& text, int prevState) const
{
    return lex(text, prevState, nullptr);
}

int CSharpHighlighter::foldDelta(int, const String& text) const
{
    const int n = static_cast<int>(text.size());
    const int first = skipBlanks(text.c_str(), 0, n);
    if (first < n && text[static_cast<size_t>(first)] == '#')
    {
        const StringView w = wordAt(text.c_str(), first + 1, n);
        return w == "region" ? 1 : w == "endregion" ? -1 : 0;
    }
    BraceSink sink(text);
    lex(text, 0, &sink);
    return sink.delta;
}

// ═════════════════════════════════════════════════════════════════════════════
//  JavaHighlighter
// ═════════════════════════════════════════════════════════════════════════════

JavaHighlighter::JavaHighlighter()
{
    setKeywords({ "abstract", "assert", "break", "case", "catch", "class", "const", "continue", "default", "do", "else",
            "enum", "extends", "final", "finally", "for", "goto", "if", "implements", "import", "instanceof", "interface",
            "native", "new", "package", "private", "protected", "public", "return", "static", "strictfp", "super",
            "switch", "synchronized", "this", "throw", "throws", "transient", "try", "volatile", "while",
            // contextual: coloured by the rules of JavaLexer::word
            "var", "yield", "record", "sealed", "permits", "non-sealed", "when" });
    setTypes({ "boolean", "byte", "char", "double", "float", "int", "long", "short", "void", "String", "Integer", "Long",
            "Short", "Byte", "Double", "Float", "Boolean", "Character", "Object", "List", "ArrayList", "Map", "HashMap",
            "Set", "HashSet", "Optional", "Exception", "RuntimeException", "Thread", "Number" });
    setConstants({ "true", "false", "null" });
}

int JavaHighlighter::lex(const String& text, int prevState, TokenSink* sink, int from) const
{
    return JavaLexer(keywords_, types_, constants_, text, prevState, sink).run(from);
}

bool JavaHighlighter::highlightEdited(const String& before, const String& text, int above, ct::Vector<Span>& spans, int& state, LineMarks& marks) const
{
    EditSink sink(text, marks);
    size_t old = 0;
    state = readEdit([&](int from, TokenSink* to, int at) { return lex(text, from, to, at); }, before, text, above, spans, state, marks, sink, old);
    spliceSpans(spans, sink.keep, sink.spans, sink.spans.size(), old, sink.delta);
    return true;
}

SyntaxHighlighter::HighlightResult JavaHighlighter::highlightLine(int, const String& text, int prevState) const
{
    HighlightResult result;
    SpanSink sink(result.spans);
    result.state = lex(text, prevState, &sink);
    return result;
}

int JavaHighlighter::endState(int, const String& text, int prevState) const
{
    return lex(text, prevState, nullptr);
}

int JavaHighlighter::foldDelta(int, const String& text) const
{
    BraceSink sink(text);
    lex(text, 0, &sink);
    return sink.delta;
}

} // namespace syntax
} // namespace ig
