#include "igui/Symbols.hpp"
#include "igui/Syntax.hpp"
#include "igui/detail/TextScan.hpp"

#include <string.h>

namespace ig
{
namespace syntax
{

namespace
{

bool isIdentStart(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool isIdentChar(char c)
{
    return isIdentStart(c) || (c >= '0' && c <= '9');
}

bool isBlank(char c)
{
    return c == ' ' || c == '\t';
}

char lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

size_t skipBlanks(const String& line, size_t i)
{
    while (i < line.size() && isBlank(line[i]))
        ++i;
    return i;
}

int indentOf(const String& line)
{
    int indent = 0;
    for (size_t i = 0; i < line.size(); ++i)
    {
        if (line[i] == ' ')
            ++indent;
        else if (line[i] == '\t')
            indent += 4;
        else
            break;
    }
    return indent;
}

// The word at i equals `word` and ends there (so "define" is not "def").
bool wordAt(const String& line, size_t i, const char* word, bool caseless = false)
{
    const size_t n = strlen(word);
    if (i + n > line.size())
        return false;
    for (size_t k = 0; k < n; ++k)
    {
        const char c = caseless ? lower(line[i + k]) : line[i + k];
        if (c != word[k])
            return false;
    }
    return i + n == line.size() || !isIdentChar(line[i + n]);
}

String identifierAt(const String& line, size_t& i)
{
    if (i >= line.size() || !isIdentStart(line[i]))
        return String();
    const size_t start = i;
    while (i < line.size() && isIdentChar(line[i]))
        ++i;
    return line.substr(start, i - start);
}

constexpr size_t wholeLine = static_cast<size_t>(-1);

// "(a, b)" from the "(" at i to its ")" on the same line; cut with "...)"
// when the list goes on to the next line.
// `read`: set to how far it looked, when that is further.
String parenText(const String& line, size_t i, size_t* read = nullptr)
{
    auto looked = [&](size_t to)
    {
        if (read && *read < to) *read = to;
    };
    looked(i + 1);
    if (i >= line.size() || line[i] != '(')
        return String();
    int depth = 0;
    for (size_t k = i; k < line.size(); ++k)
    {
        if (line[k] == '(')
            ++depth;
        else if (line[k] == ')' && --depth == 0)
        {
            looked(k + 1);
            return line.substr(i, k - i + 1);
        }
    }
    looked(wholeLine);
    String open = line.substr(i);
    while (!open.empty() && (open[open.size() - 1] == ' ' || open[open.size() - 1] == ','))
        open.resize(open.size() - 1);
    return open + " ...)";
}

Symbol make(SymbolKind kind, const String& name, int line, int indent, int parent)
{
    Symbol s;
    s.kind = kind;
    s.name = name;
    s.line = line;
    s.endLine = line;
    s.indent = indent;
    s.parent = parent;
    return s;
}

bool sameName(const String& a, StringView b)
{
    return a.size() == b.size() && (b.size() == 0 || memcmp(a.c_str(), b.data(), b.size()) == 0);
}

// The symbols a state names, in order.
struct SymbolRefs
{
    ct::Vector<int> list;
    void symbol(int& s) { list.push_back(s); }
    void line(int&) {}
};

// ── Very long lines ─────────────────────────────────────────────────────

// A very long line (minified code) as it was last read, with the scanner's state every so many bytes: after an edit inside it the
// scan goes on from the mark before the edit, and stops at the first mark after it that finds the scanner as it was.
template<typename S>
struct LongLine
{
    static constexpr size_t shortest = 8192;
    static constexpr size_t step = 4096;
    struct Mark
    {
        size_t at = 0;    // the state before this byte
        size_t read = 0;  // how far the scanner has looked by then
        size_t count = 0; // the symbols of the line up to here
        S state;
    };
    int line = -1;
    size_t firstSymbol = 0; // the symbols there were before the line
    String text;
    S before, after;
    ct::Vector<Mark> marks;
    ct::Vector<Symbol> symbols; // of the line

    void clear() { *this = LongLine(); }
};

// A scanner that can start inside a line: it has scanLong(text, line, from), which calls mark() between tokens and stops when it says so.
template<typename Scanner, typename S>
class LongLineScanner : public S
{
public:
    using State = S;
    using Long = LongLine<S>;
    ct::Vector<Symbol> out;
    Long* kept = nullptr;

protected:
    size_t read_ = 0; // how far what was found so far looked (wholeLine: to the end)

    // False: not a long line, or nobody keeps it.
    bool longLine(const String& text, int li)
    {
        marking_ = kept && text.size() >= Long::shortest;
        if (!marking_)
        {
            if (kept && kept->line == li) kept->clear();
            return false;
        }
        Long& k = *kept;
        const size_t n = text.size();
        firstSymbol_ = out.size();
        read_ = 0;
        joined_ = false;
        const bool again = k.line == li && k.firstSymbol == firstSymbol_ && k.before.same(*this) && indentOf(k.text) == indentOf(text);
        S before = state();
        size_t from = 0;
        if (again)
        {
            // What the edit left of the line on each side
            const size_t old = k.text.size();
            size_t head = 0, tail = 0;
            ig::detail::commonEnds(k.text.c_str(), old, text.c_str(), n, head, tail);

            oldMarks_.swap(k.marks);
            oldSymbols_.swap(k.symbols);
            oldSize_ = old;
            size_t good = 0;
            while (good < oldMarks_.size() && Scanner::settled(text, oldMarks_[good].at, head) && oldMarks_[good].read <= head) ++good;
            oldNext_ = good;
            while (oldNext_ < oldMarks_.size() && oldMarks_[oldNext_].at <= old - tail) ++oldNext_;
            for (size_t m = 0; m < good; ++m) k.marks.push_back(static_cast<typename Long::Mark&&>(oldMarks_[m]));
            if (good > 0)
            {
                typename Long::Mark& mark = k.marks.back();
                state() = mark.state;
                for (size_t c = 0; c < mark.count; ++c) out.push_back(oldSymbols_[c]);
                endClosed(before, mark.state, li);
                from = mark.at;
                read_ = mark.read;
            }
        }
        else
            k.marks.clear();
        static_cast<Scanner*>(this)->scanLong(text, li, from);
        marking_ = false;
        if (!joined_) k.after = state();
        k.line = li;
        k.firstSymbol = firstSymbol_;
        k.before = before;
        k.text.assign(text.c_str(), n);
        k.symbols.clear();
        for (size_t c = firstSymbol_; c < out.size(); ++c) k.symbols.push_back(out[c]);
        oldMarks_.clear();
        oldSymbols_.clear();
        return true;
    }

    // Between two tokens, at `at` of a line of `size` bytes. True: from here on the line is as it was, and what it had is taken.
    bool mark(size_t at, size_t size, int li)
    {
        if (!marking_) return false;
        Long& k = *kept;
        while (oldNext_ < oldMarks_.size() && oldMarks_[oldNext_].at + size < at + oldSize_) ++oldNext_;
        const size_t count = out.size() - firstSymbol_;
        if (oldNext_ < oldMarks_.size() && oldMarks_[oldNext_].at + size == at + oldSize_ && oldMarks_[oldNext_].count == count && read_ != wholeLine &&
                oldMarks_[oldNext_].state.same(*this))
        {
            for (size_t m = oldNext_; m < oldMarks_.size(); ++m)
            {
                typename Long::Mark& mark = oldMarks_[m];
                mark.at = mark.at + size - oldSize_;
                if (mark.read != wholeLine)
                {
                    mark.read = mark.read + size - oldSize_;
                    if (mark.read < read_ || mark.read > size) mark.read = read_;
                }
                k.marks.push_back(static_cast<typename Long::Mark&&>(mark));
            }
            for (size_t c = count; c < oldSymbols_.size(); ++c) out.push_back(oldSymbols_[c]);
            Scanner::moved(k.after, li, static_cast<int>(size) - static_cast<int>(oldSize_));
            endClosed(state(), k.after, li);
            state() = k.after;
            joined_ = true;
            return true;
        }
        const size_t last = k.marks.empty() ? 0 : k.marks.back().at;
        if (at >= last + Long::step)
        {
            typename Long::Mark mark;
            mark.at = at;
            mark.read = read_;
            mark.count = count;
            mark.state = state();
            k.marks.push_back(static_cast<typename Long::Mark&&>(mark));
        }
        return false;
    }

    // Whether an edit after `head` leaves what was read before `at` as it was (a token looks at most three letters past its end).
    static bool settled(const String&, size_t at, size_t head)
    {
        return at + 4 <= head;
    }
    // The text of a line after the last mark moved by so many bytes: for a state that keeps places in it.
    static void moved(S&, int, int) {}

private:
    friend Scanner;
    bool marking_ = false;
    bool joined_ = false;
    size_t firstSymbol_ = 0;
    ct::Vector<typename Long::Mark> oldMarks_; // while the line is read: its marks as they were
    ct::Vector<Symbol> oldSymbols_;
    size_t oldNext_ = 0; // the first of them that is after the edit
    size_t oldSize_ = 0;

    S& state() { return *this; }

    // The blocks that were open in `from` and are not in `to` end on this line.
    void endClosed(S& from, S& to, int line)
    {
        SymbolRefs was, is;
        from.refs(was);
        to.refs(is);
        for (int symbol: was.list)
        {
            bool open = symbol < 0;
            for (int other: is.list) open = open || other == symbol;
            if (!open) out[static_cast<size_t>(symbol)].endLine = line;
        }
    }
};

// ── Indent (Python) ─────────────────────────────────────────────────────

// Walks the quotes of one line and leaves in `open` the triple-quote
// delimiter still open at its end (0, '"' or '\''), so a "def" inside a
// docstring is not a declaration.
void trackTripleQuotes(const String& line, char& open)
{
    const char* text = line.c_str();
    const size_t n = line.size();
    static const ig::detail::CharSet stops("\\#\"'");
    size_t i = 0;
    while (i < n)
    {
        i = stops.next(text, i, n);
        if (i >= n) return;
        const char c = text[i];
        if (open)
        {
            if (c == '\\')
            {
                i += 2;
                continue;
            }
            if (c == open && i + 2 < n && line[i + 1] == open && line[i + 2] == open)
            {
                open = 0;
                i += 3;
                continue;
            }
            ++i;
            continue;
        }
        if (c == '#')
            return;
        if (c == '"' || c == '\'')
        {
            if (i + 2 < n && line[i + 1] == c && line[i + 2] == c)
            {
                open = c;
                i += 3;
                continue;
            }
            ++i;
            while (i < n && line[i] != c)
            {
                if (line[i] == '\\')
                    ++i;
                ++i;
            }
            ++i;
            continue;
        }
        ++i;
    }
}

// "self.name =" (also "+=" and friends, not "=="), or a statement "self.name: type": a field of the class the
// method belongs to, listed once.
void scanSelfAssignments(const String& line, int lineIndex, int classIndex, ct::Vector<Symbol>& out)
{
    const size_t n = line.size();
    size_t i = 0;
    while (i + 5 < n)
    {
        const void* found = memchr(line.c_str() + i, 's', n - i);
        if (!found) return;
        i = static_cast<size_t>(static_cast<const char*>(found) - line.c_str());
        if (strncmp(line.c_str() + i, "self.", 5) != 0 || (i > 0 && isIdentChar(line[i - 1])))
        {
            ++i;
            continue;
        }
        size_t j = i + 5;
        const bool statement = skipBlanks(line, 0) == i;
        const String name = identifierAt(line, j);
        i = j;
        if (name.empty())
            continue;
        size_t k = skipBlanks(line, j);
        const size_t typed = k < n && line[k] == ':' ? skipBlanks(line, k + 1) : n;
        const bool annotated = statement && typed < n && line[typed] != '#';
        if (k < n && (line[k] == '+' || line[k] == '-' || line[k] == '*' || line[k] == '/'))
            ++k;
        if (!annotated && (k >= n || line[k] != '=' || (k + 1 < n && line[k + 1] == '=')))
            continue;
        bool seen = false;
        for (size_t s = 0; s < out.size() && !seen; ++s)
            seen = out[s].parent == classIndex && out[s].kind == SymbolKind::Variable && out[s].name == name;
        if (!seen)
            out.push_back(make(SymbolKind::Variable, name, lineIndex, out[static_cast<size_t>(classIndex)].indent + 4, classIndex));
    }
}

// A word a colon can follow that is no name: "else:", "try:".
bool blockWord(const String& word)
{
    static const char* const words[] = { "else", "try", "finally", "except", "lambda", "match", "case" };
    for (const char* w: words)
        if (word == w)
            return true;
    return false;
}

struct IndentState
{
    // A name is listed once: what comes later depends on the names that came before.
    static constexpr bool dependsOnNames = true;
    ct::Vector<int> open; // the blocks the current line is inside
    int lastCodeLine = -1;
    char quote = 0;

    template<typename V>
    void refs(V& v)
    {
        for (int& symbol: open) v.symbol(symbol);
        v.line(lastCodeLine);
    }
    bool same(const IndentState& o) const
    {
        if (open.size() != o.open.size() || lastCodeLine != o.lastCodeLine || quote != o.quote) return false;
        for (size_t k = 0; k < open.size(); ++k)
            if (open[k] != o.open[k]) return false;
        return true;
    }
};

struct IndentScanner : IndentState
{
    using State = IndentState;
    ct::Vector<Symbol> out;

    void line(const ct::Vector<String>& lines, int li)
    {
        const String& line = lines[static_cast<size_t>(li)];
        const int current = li;
        const bool insideString = quote != 0;
        trackTripleQuotes(line, quote);
        if (insideString)
            return;
        const size_t first = skipBlanks(line, 0);
        if (first >= line.size() || line[first] == '#')
            return; // blank lines and comments neither open nor close a block
        const int indent = indentOf(line);
        while (!open.empty() && out[static_cast<size_t>(open.back())].indent >= indent)
        {
            out[static_cast<size_t>(open.back())].endLine = lastCodeLine;
            open.pop_back();
        }
        lastCodeLine = current;
        const int parent = open.empty() ? -1 : open.back();
        size_t i = first;
        if (wordAt(line, i, "class"))
        {
            i = skipBlanks(line, i + 5);
            const String name = identifierAt(line, i);
            if (name.empty())
                return;
            out.push_back(make(SymbolKind::Class, name, current, indent, parent));
            open.push_back(static_cast<int>(out.size()) - 1);
        }
        else if (wordAt(line, i, "def") || wordAt(line, i, "async"))
        {
            if (line[i] == 'a')
            {
                i = skipBlanks(line, i + 5);
                if (!wordAt(line, i, "def"))
                    return;
            }
            i = skipBlanks(line, i + 3);
            const String name = identifierAt(line, i);
            if (name.empty())
                return;
            const bool inClass = parent >= 0 && out[static_cast<size_t>(parent)].kind == SymbolKind::Class;
            out.push_back(make(inClass ? SymbolKind::Method : SymbolKind::Function, name, current, indent, parent));
            out.back().signature = parenText(line, skipBlanks(line, i));
            open.push_back(static_cast<int>(out.size()) - 1);
        }
        else if (wordAt(line, i, "import") || wordAt(line, i, "from"))
        {
            // "import a, b" names each module; "from m import x" names m.
            const bool from = line[i] == 'f';
            i = skipBlanks(line, i + (from ? 4 : 6));
            while (i < line.size())
            {
                String name = identifierAt(line, i);
                if (name.empty())
                    break;
                while (i < line.size() && line[i] == '.')
                {
                    ++i;
                    const String part = identifierAt(line, i);
                    if (part.empty())
                        break;
                    name += ".";
                    name += part;
                }
                out.push_back(make(SymbolKind::Import, name, current, indent, parent));
                if (from)
                    break;
                i = skipBlanks(line, i);
                if (wordAt(line, i, "as"))
                {
                    i = skipBlanks(line, i + 2);
                    identifierAt(line, i);
                    i = skipBlanks(line, i);
                }
                if (i < line.size() && line[i] == ',')
                    i = skipBlanks(line, i + 1);
                else
                    break;
            }
        }
        else if ((parent < 0 && indent == 0) || (parent >= 0 && out[static_cast<size_t>(parent)].kind == SymbolKind::Class))
        {
            // "name = value", "name: type = value": a field of the class, or a global of the file, listed once.
            const String name = identifierAt(line, i);
            const size_t k = skipBlanks(line, i);
            const bool given = k < line.size() && (line[k] == ':' || line[k] == '=') && !(k + 1 < line.size() && line[k] == '=' && line[k + 1] == '=');
            if (name.empty() || !given || blockWord(name))
                return;
            bool seen = false;
            for (size_t s = 0; s < out.size() && !seen; ++s)
                seen = out[s].parent == parent && out[s].kind == SymbolKind::Variable && out[s].name == name;
            if (!seen)
                out.push_back(make(SymbolKind::Variable, name, current, indent, parent));
        }
        else if (parent >= 0 && out[static_cast<size_t>(parent)].kind == SymbolKind::Method)
        {
            const int classIndex = out[static_cast<size_t>(parent)].parent;
            if (classIndex >= 0 && line.find("self.") != String::npos)
                scanSelfAssignments(line, current, classIndex, out);
        }
    }
    void finish(int)
    {
        while (!open.empty())
        {
            out[static_cast<size_t>(open.back())].endLine = lastCodeLine;
            open.pop_back();
        }
    }
};

// ── Blitz ───────────────────────────────────────────────────────────────

// A Blitz identifier may end in a type sigil: a$, b#, c%.
String blitzIdentifierAt(const String& line, size_t& i)
{
    String name = identifierAt(line, i);
    if (!name.empty() && i < line.size() && (line[i] == '$' || line[i] == '#' || line[i] == '%'))
        name += line[i++];
    return name;
}

// "Global a, b$ = 1, c# = f(2)": one symbol per name; an initializer is
// skipped to the next comma outside brackets.
void scanBlitzNames(const String& line, size_t i, int lineIndex, int indent, int parent, SymbolKind kind, ct::Vector<Symbol>& out)
{
    while (i < line.size())
    {
        i = skipBlanks(line, i);
        const String name = blitzIdentifierAt(line, i);
        if (name.empty())
            break;
        out.push_back(make(kind, name, lineIndex, indent, parent));
        int depth = 0;
        bool more = false;
        while (i < line.size())
        {
            const char c = line[i];
            if (c == '(' || c == '[')
                ++depth;
            else if (c == ')' || c == ']')
                --depth;
            else if (c == ',' && depth <= 0)
            {
                ++i;
                more = true;
                break;
            }
            else if (c == ';')
                return; // a comment: nothing more declared here
            else if (c == '"')
            {
                // A string in the initializer: a comma inside it separates nothing.
                ++i;
                while (i < line.size() && line[i] != '"')
                    ++i;
            }
            ++i;
        }
        if (!more)
            break;
    }
}

struct BlitzState
{
    static constexpr bool dependsOnNames = false;
    int open = -1; // the Function or Type block the line is inside

    template<typename V>
    void refs(V& v)
    {
        v.symbol(open);
    }
    bool same(const BlitzState& o) const
    {
        return open == o.open;
    }
};

struct BlitzScanner : BlitzState
{
    using State = BlitzState;
    ct::Vector<Symbol> out;

    void line(const ct::Vector<String>& lines, int li)
    {
        const String& line = lines[static_cast<size_t>(li)];
        const int current = li;
        size_t i = skipBlanks(line, 0);
        if (i >= line.size() || line[i] == ';')
            return;
        const int indent = indentOf(line);
        if (line[i] == '.')
        {
            ++i;
            const String name = identifierAt(line, i);
            if (!name.empty())
                out.push_back(make(SymbolKind::Label, name, current, indent, open));
        }
        else if (wordAt(line, i, "end", true) || wordAt(line, i, "endfunction", true) || wordAt(line, i, "endtype", true))
        {
            size_t j = skipBlanks(line, i + 3);
            const bool closes = wordAt(line, i, "end", true) ? (wordAt(line, j, "function", true) || wordAt(line, j, "type", true)) : true;
            if (closes && open >= 0)
            {
                out[static_cast<size_t>(open)].endLine = current;
                open = -1;
            }
        }
        else if (wordAt(line, i, "function", true))
        {
            i = skipBlanks(line, i + 8);
            const String name = blitzIdentifierAt(line, i);
            if (name.empty())
                return;
            out.push_back(make(SymbolKind::Function, name, current, indent, -1));
            out.back().signature = parenText(line, skipBlanks(line, i));
            open = static_cast<int>(out.size()) - 1;
        }
        else if (wordAt(line, i, "type", true))
        {
            i = skipBlanks(line, i + 4);
            const String name = identifierAt(line, i);
            if (name.empty())
                return;
            out.push_back(make(SymbolKind::Struct, name, current, indent, -1));
            open = static_cast<int>(out.size()) - 1;
        }
        else if (wordAt(line, i, "field", true))
        {
            if (open >= 0 && out[static_cast<size_t>(open)].kind == SymbolKind::Struct)
                scanBlitzNames(line, i + 5, current, indent, open, SymbolKind::Variable, out);
        }
        else if (wordAt(line, i, "global", true))
            scanBlitzNames(line, i + 6, current, indent, -1, SymbolKind::Variable, out);
        else if (wordAt(line, i, "const", true))
            scanBlitzNames(line, i + 5, current, indent, -1, SymbolKind::Constant, out);
    }
    void finish(int lineCount)
    {
        if (open >= 0) out[static_cast<size_t>(open)].endLine = lineCount - 1;
    }
};

// ── Lua ─────────────────────────────────────────────────────────────────

struct LuaState
{
    static constexpr bool dependsOnNames = false;
    struct Block
    {
        int symbol; // -1 for if/for/while/do blocks
    };
    ct::Vector<Block> blocks;
    bool longBracket = false; // inside --[[ ]] or [[ ]]
    // Inside a line only:
    String previous;          // the identifier or keyword before the current one
    String beforePrevious;
    bool lineStart = true;

    template<typename V>
    void refs(V& v)
    {
        for (Block& b: blocks) v.symbol(b.symbol);
    }
    bool same(const LuaState& o) const
    {
        if (blocks.size() != o.blocks.size() || longBracket != o.longBracket || lineStart != o.lineStart) return false;
        if (!(previous == o.previous) || !(beforePrevious == o.beforePrevious)) return false;
        for (size_t k = 0; k < blocks.size(); ++k)
            if (blocks[k].symbol != o.blocks[k].symbol) return false;
        return true;
    }
};

struct LuaScanner : LongLineScanner<LuaScanner, LuaState>
{
    void line(const ct::Vector<String>& lines, int li)
    {
        const String& text = lines[static_cast<size_t>(li)];
        if (!longLine(text, li)) scanLong(text, li, 0);
    }
    void scanLong(const String& line, int current, size_t from)
    {
        scan(line, current, from);
        previous.clear();
        beforePrevious.clear();
        lineStart = true;
    }
    void scan(const String& line, int current, size_t i)
    {
        const size_t n = line.size();
        const int indent = indentOf(line);
        while (i < n)
        {
            if (mark(i, n, current)) return;
            if (longBracket)
            {
                const size_t close = line.find("]]", i);
                if (close == String::npos)
                    break;
                longBracket = false;
                i = close + 2;
                continue;
            }
            const char c = line[i];
            if (c == '-' && i + 1 < n && line[i + 1] == '-')
            {
                if (i + 3 < n && line[i + 2] == '[' && line[i + 3] == '[')
                {
                    longBracket = true;
                    i += 4;
                    continue;
                }
                break; // a comment to the end of the line
            }
            if (c == '[' && i + 1 < n && line[i + 1] == '[')
            {
                longBracket = true;
                i += 2;
                continue;
            }
            if (c == '"' || c == '\'')
            {
                ++i;
                while (i < n && line[i] != c)
                {
                    if (line[i] == '\\')
                        ++i;
                    ++i;
                }
                ++i;
                previous.clear();
                continue;
            }
            if (!isIdentStart(c))
            {
                if (!isBlank(c))
                {
                    // "a.b", "a:b" keep the chain as one name.
                    if (c == '.' || c == ':')
                    {
                        if (!previous.empty() && i + 1 < n && isIdentStart(line[i + 1]))
                        {
                            ++i;
                            previous += c;
                            previous += identifierAt(line, i);
                            continue;
                        }
                    }
                    else if (c == '=' && !(i + 1 < n && line[i + 1] == '='))
                    {
                        beforePrevious = previous;
                        previous = "=";
                        ++i;
                        continue;
                    }
                    beforePrevious.clear();
                    previous.clear();
                    lineStart = false;
                }
                ++i;
                continue;
            }
            const String word = identifierAt(line, i);
            const bool atStart = lineStart;
            lineStart = false;
            if (word == "function")
            {
                // "function a.b:c(", "local function f(", "x = function(".
                size_t j = skipBlanks(line, i);
                if (read_ < j + 1) read_ = j + 1;
                String name;
                if (j < n && isIdentStart(line[j]))
                {
                    name = identifierAt(line, j);
                    while (j < n && (line[j] == '.' || line[j] == ':') && j + 1 < n && isIdentStart(line[j + 1]))
                    {
                        name += line[j++];
                        name += identifierAt(line, j);
                    }
                    i = j;
                }
                else if (previous == "=")
                    name = beforePrevious;
                int symbol = -1;
                if (!name.empty())
                {
                    int parent = -1;
                    for (size_t b = blocks.size(); b > 0 && parent < 0; --b)
                        parent = blocks[b - 1].symbol;
                    const bool method = name.find('.') != String::npos || name.find(':') != String::npos;
                    out.push_back(make(method ? SymbolKind::Method : SymbolKind::Function, name, current, indent, parent));
                    out.back().signature = parenText(line, skipBlanks(line, i), &read_);
                    symbol = static_cast<int>(out.size()) - 1;
                }
                blocks.push_back({symbol});
                beforePrevious.clear();
                previous.clear();
                continue;
            }
            if (word == "if" || word == "for" || word == "while" || word == "repeat" || (word == "do" && atStart))
                blocks.push_back({-1});
            else if (word == "end" || word == "until")
            {
                if (!blocks.empty())
                {
                    if (blocks.back().symbol >= 0)
                        out[static_cast<size_t>(blocks.back().symbol)].endLine = current;
                    blocks.pop_back();
                }
            }
            if (word == "local" || word == "then" || word == "do")
                continue; // transparent: "local x = function" keeps x
            beforePrevious.swap(previous);
            previous = word;
        }
    }
    void finish(int lineCount)
    {
        for (const Block& b: blocks)
            if (b.symbol >= 0) out[static_cast<size_t>(b.symbol)].endLine = lineCount - 1;
    }
};

// ── Braces (C, C++, Java, JavaScript, GLSL) ─────────────────────────────

enum class TokenType
{
    None,
    Ident,
    Number,
    String,
    Punct,
};

struct Token
{
    TokenType type = TokenType::None;
    String text;
    int line = 0;
    size_t col = 0; // byte offset in the line
};

// Words that are never a function's name, whatever precedes the "(".
bool isReservedName(const String& w)
{
    static const char* const words[] = {
        "if", "for", "while", "switch", "catch", "return", "sizeof", "alignof", "alignas", "typeid",
        "decltype", "static_assert", "new", "delete", "throw", "case", "else", "do", "using", "typedef",
        "template", "operator", "defined", "co_return", "co_await", "co_yield", "require", "synchronized",
        "assert", "super", "this", "function", "await", "yield", "typeof", "instanceof", "void", "int",
        "float", "double", "char", "bool", "auto", "unsigned", "signed", "long", "short", "const",
        "static", "virtual", "inline", "explicit", "public", "private", "protected", "class", "struct",
        "enum", "union", "namespace", "interface", "extends", "implements", "throws", "import", "export",
        "package", "var", "let", "elif", "in", "of", "goto", "break", "continue", "default", "try",
        "finally", "noexcept", "constexpr", "consteval", "constinit", "override", "final", "volatile",
        "mutable", "register", "extern", "friend", "typename", "requires", "concept", "layout", "uniform",
        "varying", "attribute", "precision", "__attribute__", "__declspec", "Q_OBJECT",
    };
    for (size_t k = 0; k < sizeof(words) / sizeof(words[0]); ++k)
        if (w == words[k])
            return true;
    return false;
}

// What may stand before a declared name: its type, a specifier, or the end
// of the previous declaration.
bool canPrecedeName(const Token& t)
{
    if (t.type == TokenType::None)
        return true; // start of file
    if (t.type == TokenType::Ident)
        return t.text != "return" && t.text != "new" && t.text != "throw" && t.text != "case" && t.text != "delete" && t.text != "goto" && t.text != "typeof" && t.text != "await" && t.text != "in" && t.text != "of";
    if (t.type != TokenType::Punct)
        return false;
    return t.text == ";" || t.text == "{" || t.text == "}" || t.text == ":" || t.text == ">" || t.text == "*" || t.text == "&" || t.text == "&&" || t.text == "]";
}

bool isContainerWord(const String& w, SymbolKind& kind)
{
    if (w.size() < 4 || !strchr("csuein@", w[0])) return false;
    if (w == "class") kind = SymbolKind::Class;
    else if (w == "struct" || w == "union") kind = SymbolKind::Struct;
    else if (w == "enum") kind = SymbolKind::Enum;
    else if (w == "interface" || w == "@interface") kind = SymbolKind::Interface;
    else if (w == "namespace") kind = SymbolKind::Namespace;
    else return false;
    return true;
}

bool isTwoCharPunct(char a, char b)
{
    switch (a)
    {
    case ':': return b == ':';
    case '-': return b == '>' || b == '-' || b == '=';
    case '=': return b == '>' || b == '=';
    case '&': return b == '&' || b == '=';
    case '|': return b == '|' || b == '=';
    case '<': return b == '=' || b == '<';
    case '>': return b == '=' || b == '>';
    case '+': return b == '+' || b == '=';
    case '!':
    case '*':
    case '/':
    case '%':
    case '^': return b == '=';
    default: return false;
    }
}

struct BraceState
{
    static constexpr bool dependsOnNames = false;
    enum class ScopeKind
    {
        Namespace, // the top level, a namespace, extern "C", a top-level if: declarations are scanned
        Container, // class, struct, enum, interface: members are scanned
        Opaque,    // a function body, an initializer, an unknown brace: nothing inside is scanned
    };
    struct Scope
    {
        ScopeKind kind;
        int symbol;
    };
    enum class Phase
    {
        None,
        InParens,    // between the "(" after a name and its ")"
        AfterParens, // waiting for "{" (a definition) or ";" (a declaration)
    };

    ct::Vector<Scope> scopes_;
    Token prev_;  // the token before the current one
    Token prev2_; // and the one before that
    String lastAssigned_; // the identifier before the last "=": JavaScript's "name = function"
    bool blockComment_ = false;
    bool templateString_ = false;
    bool lineContinues_ = false; // a "#" line ended in "\"
    // A "class X" seen, waiting for its "{" (a ";" makes it a forward declaration).
    bool pendingContainer_ = false;
    SymbolKind pendingKind_ = SymbolKind::Class;
    String pendingName_;
    int pendingLine_ = 0;
    int pendingIndent_ = 0;
    // A "name(" seen.
    Phase phase_ = Phase::None;
    String candidate_;
    int candidateLine_ = 0;
    int candidateIndent_ = 0;
    int parenDepth_ = 0;
    bool typed_ = false;     // a type stood before the name: "void f()", not "f()"
    bool arrow_ = false;     // JavaScript "name = (...) =>"
    bool initList_ = false;  // past the ":" of a constructor's initializer list
    int groupDepth_ = 0;     // nested ( ) [ ] after the parameter list
    bool assigned_ = false;  // "= ..." after the parameter list
    String assignedValue_;   // "0", "default" or "delete" keep the declaration
    String signatureHead_;   // the parameter list, from the "(" that started the candidate

    template<typename V>
    void refs(V& v)
    {
        for (Scope& scope: scopes_) v.symbol(scope.symbol);
        v.line(prev_.line);
        if (pendingContainer_) v.line(pendingLine_);
        if (phase_ != Phase::None) v.line(candidateLine_);
    }
    // (what is left over from a declaration that is done does not count)
    bool same(const BraceState& o) const
    {
        if (scopes_.size() != o.scopes_.size() || blockComment_ != o.blockComment_ || templateString_ != o.templateString_ || lineContinues_ != o.lineContinues_)
            return false;
        for (size_t k = 0; k < scopes_.size(); ++k)
            if (scopes_[k].kind != o.scopes_[k].kind || scopes_[k].symbol != o.scopes_[k].symbol) return false;
        if (prev_.type != o.prev_.type || prev_.line != o.prev_.line || !(prev_.text == o.prev_.text)) return false;
        if (prev2_.type != o.prev2_.type || !(prev2_.text == o.prev2_.text) || !(lastAssigned_ == o.lastAssigned_)) return false;
        if (pendingContainer_ != o.pendingContainer_ || phase_ != o.phase_) return false;
        if (pendingContainer_ && (pendingKind_ != o.pendingKind_ || pendingLine_ != o.pendingLine_ || pendingIndent_ != o.pendingIndent_ || !(pendingName_ == o.pendingName_)))
            return false;
        if (phase_ == Phase::None) return true;
        return candidateLine_ == o.candidateLine_ && candidateIndent_ == o.candidateIndent_ && parenDepth_ == o.parenDepth_ && typed_ == o.typed_ &&
               arrow_ == o.arrow_ && initList_ == o.initList_ && groupDepth_ == o.groupDepth_ && assigned_ == o.assigned_ && candidate_ == o.candidate_ &&
               assignedValue_ == o.assignedValue_ && signatureHead_ == o.signatureHead_;
    }
};

class BraceScanner : public LongLineScanner<BraceScanner, BraceState>
{
public:
    void line(const ct::Vector<String>& lines, int li)
    {
        const String& text = lines[static_cast<size_t>(li)];
        if (!longLine(text, li)) scanLine(text, li);
    }
    void finish(int lineCount)
    {
        for (const Scope& scope: scopes_)
            if (scope.symbol >= 0) out[static_cast<size_t>(scope.symbol)].endLine = lineCount - 1;
    }
    void scanLong(const String& text, int li, size_t from)
    {
        scanLine(text, li, from);
    }

private:
    ScopeKind scopeKind() const
    {
        return scopes_.empty() ? ScopeKind::Namespace : scopes_.back().kind;
    }

    int scopeSymbol() const
    {
        for (size_t s = scopes_.size(); s > 0; --s)
            if (scopes_[s - 1].symbol >= 0)
                return scopes_[s - 1].symbol;
        return -1;
    }

    bool scanning() const
    {
        return scopeKind() != ScopeKind::Opaque;
    }

    void dropCandidate()
    {
        phase_ = Phase::None;
        candidate_.clear();
    }

    void declare(bool definition, int line)
    {
        const int parent = scopeSymbol();
        const bool member = parent >= 0 && scopeKind() == ScopeKind::Container &&
                            out[static_cast<size_t>(parent)].kind != SymbolKind::Namespace;
        out.push_back(make(member ? SymbolKind::Method : SymbolKind::Function, candidate_, candidateLine_, candidateIndent_, parent));
        out.back().signature = signatureHead_;
        if (definition)
            scopes_.push_back({ScopeKind::Opaque, static_cast<int>(out.size()) - 1});
        else
            out.back().endLine = line;
        dropCandidate();
        pendingContainer_ = false;
    }

    void startCandidate(const String& name, int line, int indent, bool typed, bool arrow)
    {
        signatureHead_ = currentLine_ ? parenText(*currentLine_, currentCol_, &read_) : String();
        candidate_ = name;
        candidateLine_ = line;
        candidateIndent_ = indent;
        parenDepth_ = 1;
        typed_ = typed;
        arrow_ = arrow;
        initList_ = false;
        groupDepth_ = 0;
        assigned_ = false;
        assignedValue_.clear();
        phase_ = Phase::InParens;
    }

    void openBrace(const Token& t)
    {
        if (phase_ == Phase::AfterParens && (!arrow_ || prev_.text == "=>") && !assigned_)
            declare(true, t.line);
        else if (pendingContainer_ && !pendingName_.empty())
        {
            out.push_back(make(pendingKind_, pendingName_, pendingLine_, pendingIndent_, scopeSymbol()));
            const ScopeKind kind = pendingKind_ == SymbolKind::Namespace ? ScopeKind::Namespace : ScopeKind::Container;
            scopes_.push_back({kind, static_cast<int>(out.size()) - 1});
            pendingContainer_ = false;
        }
        else
        {
            // extern "C" {, namespace {, a top-level if (...) {: still declarations
            // inside. After "=", "," or "(" it is an initializer: opaque.
            const bool initializer = prev_.text == "=" || prev_.text == "," || prev_.text == "(" || prev_.text == "return" || prev_.text == "=>";
            const bool transparent = scopeKind() == ScopeKind::Namespace && !initializer;
            dropCandidate();
            pendingContainer_ = false;
            scopes_.push_back({transparent ? ScopeKind::Namespace : ScopeKind::Opaque, -1});
        }
    }

    void closeBrace(const Token& t)
    {
        dropCandidate();
        pendingContainer_ = false;
        if (scopes_.empty())
            return;
        if (scopes_.back().symbol >= 0)
            out[static_cast<size_t>(scopes_.back().symbol)].endLine = t.line;
        scopes_.pop_back();
    }

    // Between the ")" of the parameters and the "{" or ";" that decides.
    void afterParens(const Token& t)
    {
        if (groupDepth_ > 0)
        {
            if (t.type == TokenType::Punct)
            {
                if (t.text == "(" || t.text == "[")
                    ++groupDepth_;
                else if (t.text == ")" || t.text == "]")
                    --groupDepth_;
            }
            return;
        }
        if (assigned_)
        {
            if (t.text == ";")
            {
                const bool pure = assignedValue_ == "0" || assignedValue_ == "default" || assignedValue_ == "delete";
                if (pure && !arrow_)
                    declare(false, t.line);
                else
                    dropCandidate();
            }
            else if (assignedValue_.empty())
                assignedValue_ = t.text;
            else
                dropCandidate(); // more than one token: an initializer, not "= 0"
            return;
        }
        if (t.type != TokenType::Punct)
            return; // const, override, noexcept, throws X, a return type
        if (t.text == ";")
        {
            if (!arrow_ && (typed_ || scopeKind() == ScopeKind::Container))
                declare(false, t.line);
            else
                dropCandidate();
        }
        else if (t.text == "=")
            assigned_ = true;
        else if (t.text == ":")
            initList_ = !arrow_;
        else if (t.text == "[")
            ++groupDepth_;
        else if (t.text == "(")
        {
            const bool allowed = initList_ || prev_.text == "noexcept" || prev_.text == "requires" || prev_.text == "throw" ||
                                 prev_.text == "decltype" || prev_.text == "alignas" || prev_.text == "__attribute__" || prev_.text == "__declspec";
            if (allowed)
                ++groupDepth_;
            else
                dropCandidate();
        }
        else if (t.text == "=>")
        {
            if (!arrow_)
                dropCandidate();
        }
        else if (t.text == "," || t.text == ")" || t.text == "]" || t.text == "?")
        {
            if (!initList_)
                dropCandidate();
        }
        // "->", "&", "&&", "*", "<", ">", "::", ".", "|": a trailing return type,
        // a ref-qualifier, "throws a.b": they decide nothing.
    }

    // (takes the text of the token and leaves another one in its place)
    void feed(Token& t, int indent)
    {
        if (t.type == TokenType::Punct && t.text == "{")
            openBrace(t);
        else if (t.type == TokenType::Punct && t.text == "}")
            closeBrace(t);
        else if (phase_ == Phase::InParens)
        {
            if (t.type == TokenType::Punct)
            {
                if (t.text == "(")
                    ++parenDepth_;
                else if (t.text == ")" && --parenDepth_ == 0)
                {
                    phase_ = Phase::AfterParens;
                    // On one line parenText already has it whole; over several
                    // lines it ends in "...)".
                    (void)t;
                }
            }
        }
        else if (phase_ == Phase::AfterParens)
            afterParens(t);
        else if (!scanning())
        {
            // inside a body: nothing to find
        }
        else if (t.type == TokenType::Punct)
        {
            if (t.text == "(")
            {
                if (prev_.type == TokenType::Ident && !isReservedName(prev_.text) && prev_.text[0] != '@' && canPrecedeName(prev2_))
                {
                    const bool typed = prev2_.type == TokenType::Ident || prev2_.text == ">" || prev2_.text == "*" || prev2_.text == "&" || prev2_.text == "&&" || prev2_.text == "]";
                    startCandidate(prev_.text, prev_.line, indent, typed, false);
                }
                else if (prev_.text == "function" && prev2_.text == "=" && !lastAssigned_.empty())
                    startCandidate(lastAssigned_, prev_.line, indent, true, false); // foo.bar = function(
                else if ((prev_.text == "=" && prev2_.type == TokenType::Ident && !isReservedName(prev2_.text)) || (prev_.text == "async" && prev2_.text == "="))
                    startCandidate(prev_.text == "=" ? prev2_.text : lastAssigned_, prev_.line, indent, true, true); // name = (a) =>
                pendingContainer_ = false;
            }
            else if (t.text == ";" || t.text == "=" || t.text == ",")
                pendingContainer_ = false; // "class X;", "class T = Foo"
        }
        else if (t.type == TokenType::Ident)
        {
            SymbolKind kind;
            if (isContainerWord(t.text, kind) && !(prev_.text == "enum" && t.text == "class"))
            {
                pendingContainer_ = true;
                pendingKind_ = kind;
                pendingName_.clear();
                pendingLine_ = t.line;
                pendingIndent_ = indent;
            }
            else if (pendingContainer_ && pendingName_.empty() && !isReservedName(t.text) && t.text[0] != '@')
                pendingName_ = t.text;
        }
        if (t.type == TokenType::Punct && t.text == "=" && prev_.type == TokenType::Ident)
            lastAssigned_ = prev_.text;
        prev2_.text.swap(prev_.text);
        prev2_.type = prev_.type;
        prev2_.line = prev_.line;
        prev_.text.swap(t.text);
        prev_.type = t.type;
        prev_.line = t.line;
    }

    const String* currentLine_ = nullptr; // the line being tokenized, for signatures
    size_t currentCol_ = 0;               // where the token being fed starts

    void scanLine(const String& line, int lineIndex, size_t from = 0)
    {
        const size_t n = line.size();
        size_t i = from;
        const int indent = indentOf(line);
        currentLine_ = &line;
        if (from == 0 && !blockComment_ && !templateString_)
        {
            const size_t first = skipBlanks(line, 0);
            const bool directive = lineContinues_ || (first < n && line[first] == '#');
            if (directive)
            {
                lineContinues_ = n > 0 && line[n - 1] == '\\';
                return; // a preprocessor line, and the lines a "\" continues it on
            }
        }
        Token t;
        t.line = lineIndex;
        bool any = from > 0; // (before the first token a "#" may still come)
        while (i < n)
        {
            if (any && mark(i, n, lineIndex)) return;
            if (blockComment_)
            {
                const size_t close = line.find("*/", i);
                if (close == String::npos)
                    return;
                blockComment_ = false;
                i = close + 2;
                continue;
            }
            if (templateString_)
            {
                while (i < n && line[i] != '`')
                    i += line[i] == '\\' ? 2 : 1;
                if (i >= n)
                    return;
                templateString_ = false;
                ++i;
                t.type = TokenType::String;
                t.text.clear();
                feed(t, indent);
                continue;
            }
            const char c = line[i];
            if (isBlank(c))
            {
                ++i;
                continue;
            }
            any = true;
            if (c == '/' && i + 1 < n && line[i + 1] == '/')
                return;
            if (c == '/' && i + 1 < n && line[i + 1] == '*')
            {
                blockComment_ = true;
                i += 2;
                continue;
            }
            if (c == '"' || c == '\'' || c == '`')
            {
                ++i;
                while (i < n && line[i] != c)
                    i += line[i] == '\\' ? 2 : 1;
                if (i < n)
                    ++i;
                else if (c == '`')
                    templateString_ = true;
                t.type = TokenType::String;
                t.text.clear();
                feed(t, indent);
                continue;
            }
            if (isIdentStart(c) || c == '@' || c == '$' || (c == '~' && i + 1 < n && isIdentStart(line[i + 1])))
            {
                const size_t start = i;
                if (c == '@' || c == '$' || c == '~')
                    ++i;
                while (i < n && (isIdentChar(line[i]) || line[i] == '$'))
                    ++i;
                // "A::B::~C" is one name.
                while (i + 2 < n && line[i] == ':' && line[i + 1] == ':' && (isIdentStart(line[i + 2]) || line[i + 2] == '~'))
                {
                    i += 2;
                    if (line[i] == '~')
                        ++i;
                    while (i < n && isIdentChar(line[i]))
                        ++i;
                }
                t.type = TokenType::Ident;
                t.text.assign(line.c_str() + start, i - start);
                feed(t, indent);
                continue;
            }
            if (c >= '0' && c <= '9')
            {
                const size_t start = i;
                while (i < n && (isIdentChar(line[i]) || line[i] == '.'))
                    ++i;
                t.type = TokenType::Number;
                t.text.assign(line.c_str() + start, i - start);
                feed(t, indent);
                continue;
            }
            t.type = TokenType::Punct;
            t.col = i;
            currentCol_ = i;
            if (i + 1 < n && isTwoCharPunct(c, line[i + 1]))
            {
                t.text.assign(line.c_str() + i, 2);
                i += 2;
            }
            else
            {
                t.text.assign(&c, 1);
                ++i;
            }
            feed(t, indent);
        }
    }
};

// ── C# and Java ─────────────────────────────────────────────────────────
//
// The tokens come from the language's own lexer (strings, comments and the holes of
// interpolated strings already left out). The tokens of a declaration are gathered up to
// what decides it: `{`, `;`, `=>` or `=`. Brackets inside it are kept as one item each.

using LexType = SyntaxHighlighter::TokenType;

struct LexToken
{
    int col = 0;
    int len = 0;
    char kind = 'p'; // w word, k keyword, t built-in type, c constant, a annotation, n number, p punctuation, g < > of a type
};

class LexCollector : public TokenSink
{
public:
    ct::Vector<LexToken> tokens;
    const String* line = nullptr;

    void token(int start, int end, LexType type, int nested) override
    {
        if (nested > 0) return;
        switch (type)
        {
        case LexType::String:
        case LexType::Comment:
        case LexType::CommentTag:
        case LexType::Preprocessor: return;
        case LexType::Operator: splitOperator(start, end); return;
        case LexType::Bracket: add(start, 1, ((*line)[static_cast<size_t>(start)] == '<' || (*line)[static_cast<size_t>(start)] == '>') ? 'g' : 'p'); return;
        case LexType::Number: add(start, end - start, 'n'); return;
        case LexType::Keyword: add(start, end - start, 'k'); return;
        case LexType::Type: add(start, end - start, 't'); return;
        case LexType::Constant: add(start, end - start, 'c'); return;
        case LexType::Attribute: add(start, end - start, 'a'); return;
        default: add(start, end - start, 'w'); return;
        }
    }
    void punct(int at, int nested) override
    {
        if (nested == 0) add(at, 1, 'p');
    }

private:
    void add(int col, int len, char kind)
    {
        LexToken t;
        t.col = col;
        t.len = len;
        t.kind = kind;
        tokens.push_back(t);
    }
    void splitOperator(int start, int end)
    {
        static const char* const pairs[] = { "=>", "->", "::", "==", "!=", "<=", "&&", "||", "??", "++", "--", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=" };
        const char* s = line->c_str();
        int i = start;
        while (i < end)
        {
            int len = 1;
            if (i + 1 < end)
                for (size_t k = 0; k < sizeof(pairs) / sizeof(pairs[0]); ++k)
                    if (s[i] == pairs[k][0] && s[i + 1] == pairs[k][1])
                    {
                        len = 2;
                        break;
                    }
            add(i, len, 'p');
            i += len;
        }
    }
};

const CSharpHighlighter& csharpLexer()
{
    static const CSharpHighlighter lexer;
    return lexer;
}

const JavaHighlighter& javaLexer()
{
    static const JavaHighlighter lexer;
    return lexer;
}

struct ManagedState
{
    static constexpr bool dependsOnNames = false;
    enum class Scope
    {
        Namespace, // the file, a namespace: types (and C#'s top-level functions)
        Type,      // a class, struct, interface, record: members
        Enum,      // its constants (a Java enum has members after the first ';')
        Body,      // a method, an accessor, a block: local functions (C#) and local types
    };
    struct Frame
    {
        Scope kind;
        int symbol;
        bool fileScoped; // namespace X; package x;: open to the end of the file
        bool members;    // a Java enum past its constants
    };
    // A token of the declaration being gathered; a bracketed group is one item with
    // kind '(', '[' or '<' and the position of its opening bracket.
    struct Item
    {
        char kind = 'p';
        int line = 0;
        int col = 0;
        int len = 0;
    };

    int lexState_ = 0;
    ct::Vector<Frame> scopes_;
    ct::Vector<Item> head_;
    bool overflow_ = false;
    int groupDepth_ = 0;
    bool enumExpect_ = false; // C#: the next word in an enum body is a member
    int enumBracket_ = 0;     // inside the [attribute] of a member
    bool skipping_ = false; // an initializer or an expression body, up to its ';'
    int skipDepth_ = 0;
    int skipSymbol_ = -1;

    template<typename V>
    void refs(V& v)
    {
        for (Frame& frame: scopes_) v.symbol(frame.symbol);
        for (Item& item: head_) v.line(item.line);
        v.symbol(skipSymbol_);
    }
    bool same(const ManagedState& o) const
    {
        if (lexState_ != o.lexState_ || scopes_.size() != o.scopes_.size() || head_.size() != o.head_.size() || overflow_ != o.overflow_ ||
                groupDepth_ != o.groupDepth_ || skipping_ != o.skipping_ || skipSymbol_ != o.skipSymbol_ || (skipping_ && skipDepth_ != o.skipDepth_))
            return false;
        bool inEnum = false;
        for (size_t k = 0; k < scopes_.size(); ++k)
        {
            const Frame &a = scopes_[k], &b = o.scopes_[k];
            if (a.kind != b.kind || a.symbol != b.symbol || a.fileScoped != b.fileScoped || a.members != b.members) return false;
            inEnum = inEnum || a.kind == Scope::Enum;
        }
        for (size_t k = 0; k < head_.size(); ++k)
        {
            const Item &a = head_[k], &b = o.head_[k];
            if (a.kind != b.kind || a.line != b.line || a.col != b.col || a.len != b.len) return false;
        }
        return !inEnum || (enumExpect_ == o.enumExpect_ && enumBracket_ == o.enumBracket_);
    }
};

class ManagedScanner : public LongLineScanner<ManagedScanner, ManagedState>
{
public:
    explicit ManagedScanner(bool java)
            : java_(java)
    {
        scopes_.push_back({ Scope::Namespace, -1, false, false });
    }

    void line(const ct::Vector<String>& lines, int li)
    {
        lines_ = &lines;
        const String& text = lines[static_cast<size_t>(li)];
        if (!longLine(text, li)) scanLong(text, li, 0);
    }
    void scanLong(const String& text, int li, size_t from)
    {
        collector_.tokens.clear();
        collector_.line = &text;
        collector_.scanner = kept && text.size() >= Long::shortest ? this : nullptr;
        line_ = li;
        const int end = java_ ? javaLexer().lex(text, lexState_, &collector_, static_cast<int>(from)) : csharpLexer().lex(text, lexState_, &collector_, static_cast<int>(from));
        if (stopped_)
        {
            stopped_ = false;
            return;
        }
        feedAll();
        lexState_ = end;
    }
    // The lexer can start again here: the tokens so far are taken in, and the scan can too when no declaration is half read.
    bool atRest(int at, int lexState)
    {
        feedAll();
        if (!head_.empty()) return false;
        lexState_ = lexState;
        stopped_ = mark(static_cast<size_t>(at), collector_.line->size(), line_);
        return stopped_;
    }
    // (there is none before a mark: a mark has no declaration half read)
    static void moved(ManagedState& state, int line, int delta)
    {
        for (Item& item: state.head_)
            if (item.line == line) item.col += delta;
    }
    // (the lexer looks 512 letters ahead, and past blanks)
    static bool settled(const String& text, size_t at, size_t head)
    {
        return at + 520 < head && skipBlanks(text, at + 520) + 4 <= head;
    }
    void finish(int lineCount)
    {
        for (const Frame& frame: scopes_)
            if (frame.symbol >= 0) out[static_cast<size_t>(frame.symbol)].endLine = lineCount - 1;
        if (skipSymbol_ >= 0) out[static_cast<size_t>(skipSymbol_)].endLine = lineCount - 1;
    }

private:
    enum class Term
    {
        Brace,
        Semicolon,
        Arrow,
        Assign,
    };

    // Collects the tokens of a line, and of a long one tells where the lexer rests.
    struct Collector : LexCollector
    {
        ManagedScanner* scanner = nullptr;
        bool rest(int at, int state) override { return scanner && scanner->atRest(at, state); }
    };

    bool java_;
    bool stopped_ = false;
    int line_ = 0;
    const ct::Vector<String>* lines_ = nullptr;
    Collector collector_;
    ct::Vector<int> view_; // head_ without attributes and modifiers

    void feedAll()
    {
        for (const LexToken& t: collector_.tokens)
        {
            Item item;
            item.kind = t.kind;
            item.line = line_;
            item.col = t.col;
            item.len = t.len;
            feed(item);
        }
        collector_.tokens.clear();
    }

    StringView text(const Item& it) const
    {
        return StringView((*lines_)[static_cast<size_t>(it.line)].c_str() + it.col, static_cast<size_t>(it.len));
    }
    bool is(const Item& it, const char* s) const
    {
        return text(it) == s;
    }
    bool isPunct(const Item& it, char c) const
    {
        return it.kind == 'p' && it.len == 1 && text(it).data()[0] == c;
    }

    Frame& scope()
    {
        return scopes_.back();
    }
    int scopeSymbol() const
    {
        for (size_t s = scopes_.size(); s > 0; --s)
            if (scopes_[s - 1].symbol >= 0) return scopes_[s - 1].symbol;
        return -1;
    }

    void reset()
    {
        head_.clear();
        overflow_ = false;
        groupDepth_ = 0;
    }

    int declare(SymbolKind kind, const String& name, int line)
    {
        out.push_back(make(kind, name, line, indentOf((*lines_)[static_cast<size_t>(line)]), scopeSymbol()));
        return static_cast<int>(out.size()) - 1;
    }

    void open(Scope kind, int symbol, bool fileScoped = false)
    {
        scopes_.push_back({ kind, symbol, fileScoped, false });
    }

    void close(int line)
    {
        reset();
        if (scopes_.size() <= 1 || scope().fileScoped) return;
        if (scope().symbol >= 0) out[static_cast<size_t>(scope().symbol)].endLine = line;
        scopes_.pop_back();
    }

    void skip(int symbol)
    {
        reset();
        skipping_ = true;
        skipDepth_ = 0;
        skipSymbol_ = symbol;
    }

    void feed(const Item& t)
    {
        const bool punct = t.kind == 'p' || t.kind == 'g';
        const bool generic = t.kind == 'g';
        const char c = punct && t.len == 1 ? text(t).data()[0] : '\0';
        if (skipping_)
        {
            if (c == '(' || c == '[' || c == '{')
                ++skipDepth_;
            else if (c == ')' || c == ']' || (c == '}' && skipDepth_ > 0))
                --skipDepth_;
            else if (c == '}' || (c == ';' && skipDepth_ <= 0))
            {
                skipping_ = false;
                if (skipSymbol_ >= 0) out[static_cast<size_t>(skipSymbol_)].endLine = t.line;
                skipSymbol_ = -1;
                if (c == '}') close(t.line);
            }
            return;
        }
        if (scope().kind == Scope::Enum && !scope().members)
        {
            if (!java_)
            {
                if (c == '[')
                    ++enumBracket_;
                else if (c == ']')
                {
                    if (enumBracket_ > 0) --enumBracket_;
                }
                else if (enumBracket_ == 0)
                {
                    if (t.kind == 'w' && enumExpect_)
                    {
                        const StringView n = text(t);
                        declare(SymbolKind::Constant, String(n.data(), n.size()), t.line);
                        out.back().endLine = t.line;
                        enumExpect_ = false;
                    }
                    else if (c == ',')
                        enumExpect_ = true;
                }
            }
            if (c == '{')
                open(Scope::Body, -1);
            else if (c == '}')
                close(t.line);
            else if (c == ';' && java_)
                scope().members = true;
            return;
        }
        if (groupDepth_ > 0)
        {
            if (c == '(' || c == '[' || c == '{' || (c == '<' && generic))
                ++groupDepth_;
            else if (c == ')' || c == ']' || c == '}' || (c == '>' && generic))
                --groupDepth_;
            else if (c == ';' && scope().kind != Scope::Body)
            {
                groupDepth_ = 0;
                decide(Term::Semicolon, t);
            }
            return;
        }
        if (c == '{')
            decide(Term::Brace, t);
        else if (c == '}')
            close(t.line);
        else if (c == ';')
            decide(Term::Semicolon, t);
        else if (punct && text(t) == "=>")
            decide(Term::Arrow, t);
        else if (c == '=')
            decide(Term::Assign, t);
        else if (c == '(' || c == '[' || (c == '<' && generic))
        {
            Item g = t;
            g.kind = c;
            add(g);
            groupDepth_ = 1;
        }
        else
            add(t);
    }

    void add(const Item& t)
    {
        if (head_.size() >= 256)
        {
            overflow_ = true;
            return;
        }
        // operator +, operator ==: the symbol is one item
        if (t.kind == 'g') return; // a stray > of a type list that opened on another line
        if (t.kind == 'p' && !head_.empty() && head_.back().kind == 'k' && is(head_.back(), "operator"))
        {
            Item o = t;
            o.kind = 'o';
            head_.push_back(o);
            return;
        }
        if (t.kind == 'p' && !head_.empty() && head_.back().kind == 'o' && head_.back().line == t.line && head_.back().col + head_.back().len == t.col)
        {
            head_.back().len += t.len;
            return;
        }
        head_.push_back(t);
    }

    bool isModifier(const Item& it) const
    {
        if (it.kind != 'k' && it.kind != 'w') return false;
        const StringView w = text(it);
        static const char* const cs[] = { "public", "private", "protected", "internal", "static", "virtual", "override", "abstract",
            "sealed", "readonly", "extern", "unsafe", "new", "async", "partial", "required", "volatile", "const", "fixed", "ref",
            "file", "scoped" };
        static const char* const java[] = { "public", "private", "protected", "static", "final", "abstract", "synchronized",
            "native", "strictfp", "transient", "volatile", "default", "sealed", "non-sealed" };
        if (it.kind == 'w' && !(w == "file" || w == "async" || w == "partial" || w == "required" || w == "scoped")) return false;
        if (java_)
        {
            for (const char* m: java)
                if (w == m) return true;
            return false;
        }
        for (const char* m: cs)
            if (w == m) return true;
        return false;
    }

    // head_ without attributes ([...] at the start, Java's @Annotation(...)) and leading modifiers.
    void buildView()
    {
        view_.clear();
        bool leading = true;
        for (size_t k = 0; k < head_.size(); ++k)
        {
            const Item& it = head_[k];
            if (it.kind == 'a')
            {
                if (k + 1 < head_.size() && head_[k + 1].kind == '(') ++k;
                continue;
            }
            if (!java_ && it.kind == '[' && view_.empty()) continue;
            if (leading && isModifier(it)) continue;
            leading = false;
            view_.push_back(static_cast<int>(k));
        }
    }

    const Item& v(size_t k) const
    {
        return head_[static_cast<size_t>(view_[k])];
    }

    // a.b.C, a.b.* (a word, then dot and word or star)
    String joinName(size_t from, size_t to) const
    {
        String name;
        bool wantWord = true;
        for (size_t k = from; k < to; ++k)
        {
            const Item& it = v(k);
            const bool word = it.kind == 'w' || it.kind == 'k' || it.kind == 't' || isPunct(it, '*');
            if (word != wantWord || (!word && !isPunct(it, '.'))) break;
            const StringView t = text(it);
            name.append(t.data(), t.size());
            wantWord = !wantWord;
        }
        if (!name.empty() && name[name.size() - 1] == '.') name.resize(name.size() - 1);
        return name;
    }

    bool isTypeWord(const Item& it) const
    {
        return it.kind == 'w' || it.kind == 't';
    }

    // view_[from, to) is a type: Name, A.B, Name<...>, Name[], Name?, (tuple), int*; Java may open with <T>.
    bool isType(size_t from, size_t to) const
    {
        if (from >= to) return false;
        size_t k = from;
        if (java_ && v(k).kind == '<') ++k;
        if (k >= to) return false;
        if (v(k).kind == '(')
            ++k;
        else if (isTypeWord(v(k)))
            ++k;
        else
            return false;
        while (k < to)
        {
            const Item& it = v(k);
            if (isPunct(it, '.') && k + 1 < to && isTypeWord(v(k + 1)))
                k += 2;
            else if (it.kind == '<' || it.kind == '[' || isPunct(it, '?') || isPunct(it, '*'))
                ++k;
            else
                return false;
        }
        return true;
    }

    SymbolKind containerKind(size_t& k) const
    {
        const StringView w = text(v(k));
        if (w == "class") return SymbolKind::Class;
        if (w == "struct") return SymbolKind::Struct;
        if (w == "interface" || w == "@interface") return SymbolKind::Interface;
        if (w == "enum") return SymbolKind::Enum;
        // record, record class, record struct
        if (k + 1 < view_.size() && (text(v(k + 1)) == "struct" || text(v(k + 1)) == "class"))
            return text(v(++k)) == "struct" ? SymbolKind::Struct : SymbolKind::Class;
        return SymbolKind::Class;
    }

    bool isContainerKeyword(const Item& it) const
    {
        if (it.kind != 'k') return false;
        const StringView w = text(it);
        return w == "class" || w == "struct" || w == "interface" || w == "enum" || w == "record" || w == "@interface";
    }

    void decide(Term term, const Item& t)
    {
        const Scope where = scope().kind == Scope::Enum ? Scope::Type : scope().kind; // a Java enum past its constants
        if (overflow_)
        {
            reset();
            if (term == Term::Brace) open(Scope::Body, -1);
            else if (term != Term::Semicolon) skip(-1);
            return;
        }
        buildView();
        if (view_.empty())
        {
            reset();
            if (term == Term::Brace) open(Scope::Body, -1);
            else if (term != Term::Semicolon) skip(-1);
            return;
        }
        const Item& first = v(0);
        // imports: using X.Y; using static X.Y; using A = X.Y; import a.b.*; package a.b;
        if (where == Scope::Namespace && (term == Term::Semicolon || term == Term::Assign))
        {
            size_t k = 0;
            if (!java_ && is(first, "global")) ++k;
            if (k < view_.size() && v(k).kind == 'k' && (is(v(k), java_ ? "import" : "using") || (java_ && is(v(k), "package"))))
            {
                const bool package = java_ && is(v(k), "package");
                ++k;
                if (k < view_.size() && is(v(k), "static")) ++k;
                const String name = joinName(k, view_.size());
                const bool alias = term == Term::Assign && view_.size() == k + 1;
                if (!name.empty() && (term == Term::Semicolon || alias))
                {
                    if (package)
                    {
                        reset();
                        const int s = declare(SymbolKind::Namespace, name, first.line);
                        open(Scope::Namespace, s, true);
                    }
                    else
                        declare(SymbolKind::Import, name, first.line);
                }
                if (term == Term::Assign)
                    skip(-1);
                else
                    reset();
                return;
            }
        }
        if (!java_ && first.kind == 'k' && is(first, "namespace") && where == Scope::Namespace)
        {
            const String name = joinName(1, view_.size());
            reset();
            if (name.empty() || (term != Term::Brace && term != Term::Semicolon))
            {
                if (term == Term::Brace) open(Scope::Body, -1);
                return;
            }
            const int s = declare(SymbolKind::Namespace, name, first.line);
            open(Scope::Namespace, s, term == Term::Semicolon);
            return;
        }
        if (isContainerKeyword(first))
        {
            size_t k = 0;
            const SymbolKind kind = containerKind(k);
            ++k;
            if (k < view_.size() && (v(k).kind == 'w' || v(k).kind == 'k') && term != Term::Assign && term != Term::Arrow)
            {
                const StringView n = text(v(k));
                const int s = declare(kind, String(n.data(), n.size()), first.line);
                reset();
                if (term == Term::Brace)
                {
                    open(kind == SymbolKind::Enum ? Scope::Enum : Scope::Type, s);
                    enumExpect_ = kind == SymbolKind::Enum;
                    enumBracket_ = 0;
                }
                else
                    out[static_cast<size_t>(s)].endLine = t.line;
                return;
            }
        }
        if (declareFunction(term, t, where)) return;
        if (where == Scope::Type && declareField(term, t)) return;
        if (where == Scope::Type && declareProperty(term, t)) return;
        reset();
        if (term == Term::Brace)
            open(Scope::Body, -1);
        else if (term != Term::Semicolon)
            skip(-1);
    }

    // A method, a constructor, an operator, a local function.
    bool declareFunction(Term term, const Item& t, Scope where)
    {
        size_t p = 1;
        while (p < view_.size() && v(p).kind != '(') ++p;
        if (p >= view_.size()) return false;
        for (size_t k = 0; k < view_.size(); ++k)
            if (is(v(k), "delegate") || is(v(k), "event")) return false;
        size_t nameAt = p - 1;
        if (v(nameAt).kind == '<' && nameAt > 0) --nameAt;
        const Item& nameItem = v(nameAt);
        String name;
        bool needsType = true;
        if (nameAt > 0 && is(v(nameAt - 1), "operator"))
        {
            if (where != Scope::Type) return false;
            name = "operator ";
            const StringView op = text(nameItem);
            name.append(op.data(), op.size());
            if (nameAt > 1 && (is(v(nameAt - 2), "implicit") || is(v(nameAt - 2), "explicit")))
            {
                const StringView how = text(v(nameAt - 2));
                name = String(how.data(), how.size()) + " " + name;
            }
            needsType = false;
        }
        else if (nameItem.kind == 'o')
        {
            return false;
        }
        else
        {
            if (nameItem.kind != 'w') return false;
            const StringView n = text(nameItem);
            name = String(n.data(), n.size());
            if (nameAt == 1 && isPunct(v(0), '~'))
            {
                name = "~" + name;
                needsType = false;
                if (where != Scope::Type) return false;
            }
            else if (nameAt == 0 || (java_ && nameAt == 1 && v(0).kind == '<'))
            {
                if (where != Scope::Type) return false; // a call, not a declaration
                needsType = false;                      // a constructor
            }
        }
        if (needsType && !isType(0, nameAt)) return false;
        if (where != Scope::Type && java_) return false; // Java has no local functions
        if (term == Term::Assign) return false;
        if (term == Term::Semicolon && where != Scope::Type) return false;
        const SymbolKind kind = where == Scope::Type ? SymbolKind::Method : SymbolKind::Function;
        const Item paren = v(p);
        const int s = declare(kind, name, nameItem.line);
        out[static_cast<size_t>(s)].signature = parenText((*lines_)[static_cast<size_t>(paren.line)], static_cast<size_t>(paren.col), &read_);
        reset();
        if (term == Term::Brace)
            open(Scope::Body, s);
        else if (term == Term::Arrow)
            skip(s);
        else
            out[static_cast<size_t>(s)].endLine = t.line;
        return true;
    }

    // A field, a constant or an event: Type name; Type name = value; const Type name = value; event Type name;
    bool declareField(Term term, const Item& t)
    {
        if (term != Term::Semicolon && term != Term::Assign) return false;
        const size_t n = view_.size();
        size_t from = 0;
        if (!java_ && n > 0 && is(v(0), "event")) from = 1;
        size_t typeEnd = n - 1;
        for (size_t k = from; k < n; ++k)
            if (isPunct(v(k), ','))
            {
                if (k < from + 2) return false; // no type and name before it
                typeEnd = k - 1;
                break;
            }
        if (typeEnd < from + 1 || v(typeEnd).kind != 'w' || !isType(from, typeEnd)) return false;
        for (size_t k = typeEnd + 1; k < n; k += 2)
            if (!isPunct(v(k), ',') || k + 1 >= n || v(k + 1).kind != 'w') return false;
        bool constant = false;
        for (size_t k = 0; k < head_.size(); ++k)
            if (head_[k].kind == 'k' && is(head_[k], "const")) constant = true;
        const SymbolKind kind = constant ? SymbolKind::Constant : SymbolKind::Variable;
        int last = -1;
        for (size_t k = typeEnd; k < n; k += 2)
        {
            const StringView w = text(v(k));
            last = declare(kind, String(w.data(), w.size()), v(k).line);
            out[static_cast<size_t>(last)].endLine = t.line;
        }
        if (term == Term::Assign)
            skip(last);
        else
            reset();
        return true;
    }

    // A C# property or indexer (Type X { ... }, Type X => ...;); Java's compact record constructor.
    bool declareProperty(Term term, const Item& t)
    {
        if (term != Term::Brace && term != Term::Arrow) return false;
        const size_t n = view_.size();
        String name;
        int line = 0;
        SymbolKind kind = SymbolKind::Property;
        if (java_)
        {
            if (term != Term::Brace || n != 1 || v(0).kind != 'w') return false;
            kind = SymbolKind::Method;
            const StringView w = text(v(0));
            name = String(w.data(), w.size());
            line = v(0).line;
        }
        else if (n >= 3 && v(n - 1).kind == '[' && is(v(n - 2), "this") && isType(0, n - 2))
        {
            name = "this[]";
            line = v(n - 2).line;
        }
        else if (n >= 2 && v(n - 1).kind == 'w' && isType(0, n - 1))
        {
            const StringView w = text(v(n - 1));
            name = String(w.data(), w.size());
            line = v(n - 1).line;
        }
        else
            return false;
        const int s = declare(kind, name, line);
        reset();
        if (term == Term::Brace)
            open(Scope::Body, s);
        else
            skip(s);
        (void) t;
        return true;
    }
};

struct CSharpScanner : ManagedScanner
{
    CSharpScanner() : ManagedScanner(false) {}
};
struct JavaScanner : ManagedScanner
{
    JavaScanner() : ManagedScanner(true) {}
};

template<typename Scanner>
ct::Vector<Symbol> scanWhole(const ct::Vector<String>& lines)
{
    Scanner scanner;
    const int count = static_cast<int>(lines.size());
    for (int li = 0; li < count; ++li) scanner.line(lines, li);
    scanner.finish(count);
    return static_cast<ct::Vector<Symbol>&&>(scanner.out);
}

// ── A scan that is kept ─────────────────────────────────────────────────

// The lines [start, oldEnd) of the text that was read are [start, newEnd) now.
struct LineChange
{
    int start = 0;
    int oldEnd = 0;
    int newEnd = 0;
    int delta() const { return newEnd - oldEnd; }
};

// What a state of the old scan names, as the new scan counts it.
struct Mapper
{
    LineChange change;
    int first = 0; // the symbols before it are the same ones
    int oldCount = 0, newCount = 0; // from here on they are the same again
    ct::Vector<int> from, to;       // the ones in between that are still open
    bool ok = true;

    void line(int& l)
    {
        if (l < change.start) return;
        if (l < change.oldEnd) ok = false;
        else l += change.delta();
    }
    void symbol(int& s)
    {
        if (s < first) return;
        if (s >= oldCount)
        {
            s += newCount - oldCount;
            return;
        }
        for (size_t k = 0; k < from.size(); ++k)
            if (from[k] == s)
            {
                s = to[k];
                return;
            }
        ok = false;
    }
};

} // namespace

struct SymbolIndex::Tracker
{
    virtual ~Tracker() {}
    // Brings `out` to the text as it is; returns the lines it read.
    virtual int update(const ct::Vector<String>& lines, const SymbolRange& range, ct::Vector<Symbol>& out) = 0;
};

namespace
{

// The long line a scanner keeps from one update to the next, for those that can start inside one.
template<typename Scanner, typename = void>
struct LineMemory
{
    void lend(Scanner&) {}
};
template<typename Scanner>
struct LineMemory<Scanner, decltype(static_cast<void>(sizeof(typename Scanner::Long)))>
{
    typename Scanner::Long line;
    void lend(Scanner& scanner) { scanner.kept = &line; }
};

// The scanner's state is kept every so many lines: after an edit the scan goes on from the one before it, and stops at the first
// one after it that finds the scanner as it was.
template<typename Scanner>
struct ScanTracker : SymbolIndex::Tracker
{
    using State = typename Scanner::State;
    static constexpr int step = 128;
    struct Mark
    {
        int line = 0;  // the state before this line
        int count = 0; // the symbols there were
        State state;
    };
    ct::Vector<Mark> marks;
    LineMemory<Scanner> memory;

    int update(const ct::Vector<String>& lines, const SymbolRange& range, ct::Vector<Symbol>& out) override
    {
        const LineChange change = { range.start, range.oldEnd, range.newEnd };
        const int count = static_cast<int>(lines.size());
        ct::Vector<Mark> old = static_cast<ct::Vector<Mark>&&>(marks);
        ct::Vector<Symbol> before = static_cast<ct::Vector<Symbol>&&>(out);
        marks.clear();
        out.clear();
        size_t next = 0;
        while (next < old.size() && old[next].line <= change.start) marks.push_back(static_cast<Mark&&>(old[next++]));

        Scanner scanner;
        memory.lend(scanner);
        int from = 0;
        if (!marks.empty())
        {
            Mark& mark = marks.back();
            static_cast<State&>(scanner) = mark.state;
            from = mark.line;
            for (int k = 0; k < mark.count; ++k) scanner.out.push_back(before[static_cast<size_t>(k)]);
            SymbolRefs open;
            mark.state.refs(open);
            for (int s: open.list)
                if (s >= 0) scanner.out[static_cast<size_t>(s)].endLine = scanner.out[static_cast<size_t>(s)].line;
        }
        const int first = static_cast<int>(scanner.out.size());
        int lastMark = marks.empty() ? -step : from;
        for (int li = from; li < count; ++li)
        {
            while (next < old.size() && (old[next].line < change.oldEnd || old[next].line + change.delta() < li)) ++next;
            if (next < old.size() && old[next].line + change.delta() == li && li >= change.newEnd && join(scanner, change, first, old, next, before))
            {
                out = static_cast<ct::Vector<Symbol>&&>(scanner.out);
                return li - from;
            }
            if (li - lastMark >= step)
            {
                Mark mark;
                mark.line = li;
                mark.count = static_cast<int>(scanner.out.size());
                mark.state = static_cast<const State&>(scanner);
                marks.push_back(static_cast<Mark&&>(mark));
                lastMark = li;
            }
            scanner.line(lines, li);
        }
        scanner.finish(count);
        out = static_cast<ct::Vector<Symbol>&&>(scanner.out);
        return count - from;
    }

    // From old[at] on nothing changed: takes the rest of the old scan. False when the scanner is not as it was there.
    bool join(Scanner& scanner, const LineChange& change, int first, ct::Vector<Mark>& old, size_t at, ct::Vector<Symbol>& before)
    {
        const Mark& mark = old[at];
        Mapper map;
        map.change = change;
        map.first = first;
        map.oldCount = mark.count;
        map.newCount = static_cast<int>(scanner.out.size());
        State now = static_cast<const State&>(scanner), then = mark.state;
        SymbolRefs a, b;
        then.refs(a);
        now.refs(b);
        if (a.list.size() != b.list.size()) return false;
        for (size_t k = 0; k < a.list.size(); ++k)
        {
            const int s = a.list[k], t = b.list[k];
            if (s < first || t < first)
            {
                if (s != t) return false;
                continue;
            }
            const Symbol &x = before[static_cast<size_t>(s)], &y = scanner.out[static_cast<size_t>(t)];
            if (x.kind != y.kind || x.indent != y.indent) return false;
            map.from.push_back(s);
            map.to.push_back(t);
        }
        then.refs(map);
        if (!map.ok || !then.same(now)) return false;
        if (State::dependsOnNames)
        {
            if (map.oldCount != map.newCount) return false;
            for (int k = first; k < map.oldCount; ++k)
            {
                const Symbol &x = before[static_cast<size_t>(k)], &y = scanner.out[static_cast<size_t>(k)];
                if (x.kind != y.kind || x.parent != y.parent || !(x.name == y.name)) return false;
            }
        }
        // Where the blocks that are open here end.
        ct::Vector<int> ends;
        for (size_t k = 0; k < a.list.size(); ++k)
        {
            int end = -1;
            if (a.list[k] >= 0)
            {
                const Symbol& x = before[static_cast<size_t>(a.list[k])];
                end = x.endLine;
                if (end >= mark.line) end += change.delta();
                else if (end == x.line) end = scanner.out[static_cast<size_t>(b.list[k])].line;
                else map.line(end);
            }
            ends.push_back(end);
        }
        for (size_t k = static_cast<size_t>(mark.count); k < before.size(); ++k)
        {
            int parent = before[k].parent;
            map.symbol(parent);
        }
        if (!map.ok) return false;

        for (size_t k = 0; k < ends.size(); ++k)
            if (ends[k] >= 0) scanner.out[static_cast<size_t>(b.list[k])].endLine = ends[k];
        for (size_t k = static_cast<size_t>(mark.count); k < before.size(); ++k)
        {
            Symbol& s = before[k];
            s.line += change.delta();
            s.endLine += change.delta();
            map.symbol(s.parent);
            scanner.out.push_back(static_cast<Symbol&&>(s));
        }
        for (size_t k = at; k < old.size(); ++k)
        {
            Mark& m = old[k];
            m.line += change.delta();
            m.count += map.newCount - map.oldCount;
            map.ok = true;
            m.state.refs(map);
            if (map.ok) marks.push_back(static_cast<Mark&&>(m));
        }
        return true;
    }
};

} // namespace

SymbolIndex::SymbolIndex() {}

SymbolIndex::~SymbolIndex()
{
    delete tracker_;
}

void SymbolIndex::clear()
{
    delete tracker_;
    tracker_ = nullptr;
    symbols_.clear();
    changed_ = false;
}

void SymbolIndex::linesChanged(int line, int removed, int inserted)
{
    if (!tracker_) return;
    if (!changed_)
    {
        range_ = { line, line + removed, line + inserted };
        changed_ = true;
        return;
    }
    // The new change is in lines of the text as it is after the ones before it.
    const int delta = range_.newEnd - range_.oldEnd;
    const int end = line + removed;
    if (end > range_.newEnd)
    {
        range_.oldEnd = end - delta;
        range_.newEnd = end;
    }
    if (line < range_.start) range_.start = line;
    range_.newEnd += inserted - removed;
}

const ct::Vector<Symbol>& SymbolIndex::update(const ct::Vector<String>& lines, SymbolSyntax syntax)
{
    linesRead_ = 0;
    const int count = static_cast<int>(lines.size());
    // (a change nobody told of: start again)
    if (tracker_ && (syntax != syntax_ || lineCount_ + (changed_ ? range_.newEnd - range_.oldEnd : 0) != count)) clear();
    if (!tracker_)
    {
        syntax_ = syntax;
        switch (syntax)
        {
        case SymbolSyntax::Braces: tracker_ = new ScanTracker<BraceScanner>(); break;
        case SymbolSyntax::Indent: tracker_ = new ScanTracker<IndentScanner>(); break;
        case SymbolSyntax::Lua: tracker_ = new ScanTracker<LuaScanner>(); break;
        case SymbolSyntax::Blitz: tracker_ = new ScanTracker<BlitzScanner>(); break;
        case SymbolSyntax::CSharp: tracker_ = new ScanTracker<CSharpScanner>(); break;
        case SymbolSyntax::Java: tracker_ = new ScanTracker<JavaScanner>(); break;
        case SymbolSyntax::None: symbols_.clear(); return symbols_;
        }
        range_ = { 0, 0, count };
        changed_ = true;
    }
    if (changed_) linesRead_ = tracker_->update(lines, range_, symbols_);
    changed_ = false;
    lineCount_ = count;
    return symbols_;
}

// ── API ─────────────────────────────────────────────────────────────────

ct::Vector<Symbol> scanSymbols(const ct::Vector<String>& lines, SymbolSyntax syntax)
{
    switch (syntax)
    {
    case SymbolSyntax::Braces: return scanWhole<BraceScanner>(lines);
    case SymbolSyntax::Indent: return scanWhole<IndentScanner>(lines);
    case SymbolSyntax::Lua: return scanWhole<LuaScanner>(lines);
    case SymbolSyntax::Blitz: return scanWhole<BlitzScanner>(lines);
    case SymbolSyntax::CSharp: return scanWhole<CSharpScanner>(lines);
    case SymbolSyntax::Java: return scanWhole<JavaScanner>(lines);
    case SymbolSyntax::None: break;
    }
    return ct::Vector<Symbol>();
}

ct::Vector<Symbol> scanSymbols(const String& text, SymbolSyntax syntax)
{
    ct::Vector<String> lines;
    size_t start = 0;
    for (size_t i = 0; i <= text.size(); ++i)
    {
        if (i < text.size() && text[i] != '\n')
            continue;
        size_t n = i - start;
        if (n > 0 && text[start + n - 1] == '\r')
            --n;
        lines.push_back(text.substr(start, n));
        start = i + 1;
    }
    return scanSymbols(lines, syntax);
}

int enclosingSymbol(const ct::Vector<Symbol>& symbols, int line)
{
    int found = -1;
    for (size_t i = 0; i < symbols.size(); ++i)
    {
        const Symbol& s = symbols[i];
        if (s.kind == SymbolKind::Import || s.kind == SymbolKind::Variable || s.kind == SymbolKind::Constant || s.kind == SymbolKind::Label)
            continue;
        // Children follow their parent and lie inside it: the last block
        // holding the line is the innermost.
        if (s.line <= line && line <= s.endLine)
            found = static_cast<int>(i);
    }
    return found;
}

int findSymbol(const ct::Vector<Symbol>& symbols, StringView name)
{
    for (size_t i = 0; i < symbols.size(); ++i)
        if (sameName(symbols[i].name, name))
            return static_cast<int>(i);
    return -1;
}

bool isContainerKind(SymbolKind kind)
{
    return kind == SymbolKind::Namespace || kind == SymbolKind::Class || kind == SymbolKind::Struct || kind == SymbolKind::Enum || kind == SymbolKind::Interface;
}

const char* symbolKindName(SymbolKind kind)
{
    switch (kind)
    {
    case SymbolKind::Namespace: return "namespace";
    case SymbolKind::Class: return "class";
    case SymbolKind::Struct: return "struct";
    case SymbolKind::Enum: return "enum";
    case SymbolKind::Interface: return "interface";
    case SymbolKind::Function: return "function";
    case SymbolKind::Method: return "method";
    case SymbolKind::Property: return "property";
    case SymbolKind::Variable: return "variable";
    case SymbolKind::Constant: return "constant";
    case SymbolKind::Label: return "label";
    case SymbolKind::Import: return "import";
    }
    return "";
}

} // namespace syntax
} // namespace ig
