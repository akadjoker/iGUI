#include "igui/LanguageService.hpp"

#include "ct/hashset.hpp"
#include "ct/sort.hpp"
#include "string.h"

namespace ig
{
namespace syntax
{

namespace
{

bool identChar(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
           (static_cast<unsigned char>(c) >= 0x80);
}

char lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool isUpper(char c)
{
    return c >= 'A' && c <= 'Z';
}

bool isDigit(char c)
{
    return c >= '0' && c <= '9';
}

size_t byteOf(const String& s, int col)
{
    const char* p = s.c_str();
    const size_t n = s.size();
    size_t i = 0;
    int c = 0;
    while (i < n && c < col)
    {
        const int step = col - c >= 8 && n - i >= 8 && ig::detail::ascii8(p + i) ? 8 : 1;
        i += static_cast<size_t>(step);
        c += step;
        while (i < n && ig::detail::continuationByte(p[i])) ++i;
    }
    return i;
}

int colOf(const String& s, size_t byte)
{
    return ig::detail::countLetters(s.c_str(), byte < s.size() ? byte : s.size());
}

bool sameLanguage(const SyntaxHighlighter* h, const char* name)
{
    return h && strcmp(h->languageName(), name) == 0;
}

// The line without its leading blanks starts with word.
bool lineStartsWith(const String& line, const char* word)
{
    size_t i = 0;
    while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
    const size_t n = strlen(word);
    return line.size() - i >= n && strncmp(line.c_str() + i, word, n) == 0;
}

// Never destroyed: editors owned by other statics unregister after exit began.
ct::Vector<LanguageClient*>& clients()
{
    static ct::Vector<LanguageClient*>* list = new ct::Vector<LanguageClient*>();
    return *list;
}

unsigned& nextHandle()
{
    static unsigned next = 1;
    return next;
}

} // namespace

// ═════════════════════════════════════════════════════════════════════════════
//  Kinds
// ═════════════════════════════════════════════════════════════════════════════

const char* completionKindName(CompletionKind kind)
{
    static const char* const names[] = { "text", "keyword", "type", "class", "struct", "interface", "enum",
        "enum member", "function", "method", "constructor", "field", "property", "variable", "parameter",
        "constant", "namespace", "module", "snippet", "file", "folder" };
    const int i = static_cast<int>(kind);
    return i >= 0 && i < static_cast<int>(CompletionKind::Count) ? names[i] : "";
}

CompletionKind completionKindFor(SymbolKind kind)
{
    switch (kind)
    {
        case SymbolKind::Namespace: return CompletionKind::Namespace;
        case SymbolKind::Class: return CompletionKind::Class;
        case SymbolKind::Struct: return CompletionKind::Struct;
        case SymbolKind::Enum: return CompletionKind::Enum;
        case SymbolKind::Interface: return CompletionKind::Interface;
        case SymbolKind::Function: return CompletionKind::Function;
        case SymbolKind::Method: return CompletionKind::Method;
        case SymbolKind::Property: return CompletionKind::Property;
        case SymbolKind::Variable: return CompletionKind::Variable;
        case SymbolKind::Constant: return CompletionKind::Constant;
        case SymbolKind::Label: return CompletionKind::Text;
        case SymbolKind::Import: return CompletionKind::Module;
    }
    return CompletionKind::Text;
}

// ═════════════════════════════════════════════════════════════════════════════
//  Clients
// ═════════════════════════════════════════════════════════════════════════════

LanguageClient::LanguageClient()
{
    handle_ = nextHandle()++;
    clients().push_back(this);
}

LanguageClient::~LanguageClient()
{
    ct::Vector<LanguageClient*>& list = clients();
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i] == this)
        {
            list.erase(list.begin() + i);
            break;
        }
}

LanguageClient* LanguageClient::find(unsigned handle)
{
    for (LanguageClient* c: clients())
        if (c->handle_ == handle) return c;
    return nullptr;
}

int LanguageClient::openCount()
{
    return static_cast<int>(clients().size());
}

LanguageClient* LanguageClient::openAt(int index)
{
    ct::Vector<LanguageClient*>& list = clients();
    return index >= 0 && index < static_cast<int>(list.size()) ? list[static_cast<size_t>(index)] : nullptr;
}

namespace
{
constexpr int kWordBlock = 256;

void readWords(const LanguageClient& client, int first, LanguageClient::WordBlock& block)
{
    block.words.clear();
    ct::HashSet<String> seen;
    String word;
    struct Letters
    {
        bool in[256], starts[256];
        Letters()
        {
            for (int k = 0; k < 256; ++k)
            {
                in[k] = identChar(static_cast<char>(k));
                starts[k] = in[k] && !isDigit(static_cast<char>(k));
            }
        }
    };
    static const Letters letters;
    for (int i = first; i < first + block.lines; ++i)
    {
        const char* text = client.lineAt(i).c_str();
        const size_t n = client.lineAt(i).size();
        size_t j = 0;
        while (j < n)
        {
            if (!letters.starts[static_cast<unsigned char>(text[j])])
            {
                ++j;
                continue;
            }
            const size_t start = j;
            while (j < n && letters.in[static_cast<unsigned char>(text[j])]) ++j;
            if (j - start < 3 || j - start > 64) continue;
            word.assign(text + start, j - start);
            if (seen.contains(word)) continue;
            seen.insert(word);
            block.words.push_back(word);
        }
    }
    block.dirty = false;
}
} // namespace

void LanguageClient::linesChanged(int line, int removed, int inserted)
{
    if (!blocksValid_) return;
    ++wordsChanges_;
    size_t b = 0;
    while (b + 1 < blocks_.size() && line >= blocks_[b].lines) line -= blocks_[b++].lines;
    if (blocks_.empty() || line > blocks_[b].lines)
    {
        blocksValid_ = false;
        return;
    }
    blocks_[b].dirty = true;
    int at = line;
    for (size_t k = b; removed > 0 && k < blocks_.size(); ++k)
    {
        const int room = blocks_[k].lines - at;
        const int gone = removed < room ? removed : room;
        blocks_[k].lines -= gone;
        if (gone > 0) blocks_[k].dirty = true;
        removed -= gone;
        at = 0;
    }
    blocks_[b].lines += inserted;
}

const ct::Vector<LanguageClient::WordBlock>& LanguageClient::wordBlocks() const
{
    if (blocksValid_ && wordsChanges_ == 0 && wordsVersion_ == version()) return blocks_;
    const int count = lineCount();
    int told = 0;
    for (const WordBlock& b: blocks_) told += b.lines;
    if (!blocksValid_ || wordsVersion_ + wordsChanges_ != version() || told != count)
    {
        blocks_.clear();
        blocks_.push_back(WordBlock());
        blocks_[0].lines = count;
    }
    ct::Vector<WordBlock> old = static_cast<ct::Vector<WordBlock>&&>(blocks_);
    blocks_.clear();
    int first = 0;
    for (WordBlock& b: old)
    {
        // A stretch that grew too long is cut; one that lost its lines goes.
        while (b.lines > 2 * kWordBlock)
        {
            WordBlock part;
            part.lines = kWordBlock;
            readWords(*this, first, part);
            first += kWordBlock;
            b.lines -= kWordBlock;
            b.dirty = true;
            blocks_.push_back(static_cast<WordBlock&&>(part));
        }
        if (b.lines == 0) continue;
        if (b.dirty) readWords(*this, first, b);
        first += b.lines;
        blocks_.push_back(static_cast<WordBlock&&>(b));
    }
    if (blocks_.empty()) blocks_.push_back(WordBlock());
    wordsVersion_ = version();
    wordsChanges_ = 0;
    blocksValid_ = true;
    return blocks_;
}

const ct::Vector<String>& LanguageClient::words() const
{
    if (wordsValid_ && listVersion_ == version()) return words_;
    words_.clear();
    ct::HashSet<String> seen;
    for (const WordBlock& b: wordBlocks())
        for (const String& w: b.words)
        {
            if (seen.contains(w)) continue;
            seen.insert(w);
            words_.push_back(w);
        }
    listVersion_ = version();
    wordsValid_ = true;
    return words_;
}

bool deliverReply(unsigned handle, Reply& reply)
{
    LanguageClient* c = LanguageClient::find(handle);
    if (!c) return false;
    c->deliver(reply);
    return true;
}

// ═════════════════════════════════════════════════════════════════════════════
//  Triggers
// ═════════════════════════════════════════════════════════════════════════════

bool LanguageService::isTrigger(LanguageClient& client, int line, int col, char* trigger) const
{
    if (line < 0 || line >= client.lineCount()) return false;
    return defaultTrigger(client.highlighter(), client.lineAt(line), col, trigger);
}

bool defaultTrigger(const SyntaxHighlighter* h, const String& line, int col, char* trigger)
{
    trigger[0] = '\0';
    const size_t b = byteOf(line, col);
    if (b == 0) return false;
    const char c = line[b - 1];
    const char before = b >= 2 ? line[b - 2] : '\0';
    if (c == '.')
    {
        if (isDigit(before) || before == '.') return false;
        strcpy(trigger, ".");
        return true;
    }
    const bool cpp = sameLanguage(h, "C++") || sameLanguage(h, "GLSL");
    const bool cs = sameLanguage(h, "C#");
    if (cpp && c == ':' && before == ':')
    {
        strcpy(trigger, "::");
        return true;
    }
    if (cpp && c == '>' && before == '-')
    {
        strcpy(trigger, "->");
        return true;
    }
    if (sameLanguage(h, "Java") && c == '@' && (b == 1 || !identChar(before)))
    {
        strcpy(trigger, "@");
        return true;
    }
    if (c == '#' && (cpp || cs))
    {
        for (size_t i = 0; i + 1 < b; ++i)
            if (line[i] != ' ' && line[i] != '\t') return false;
        strcpy(trigger, "#");
        return true;
    }
    if (cs && c == '<' && b >= 2 && identChar(before))
    {
        size_t s = b - 1;
        while (s > 0 && identChar(line[s - 1])) --s;
        const String name(line.c_str() + s, b - 1 - s);
        if (isUpper(name[0]) || h->typeSet().contains(name))
        {
            strcpy(trigger, "<");
            return true;
        }
        return false;
    }
    if (c == '"' && ((cpp && lineStartsWith(line, "#include")) || (cs && lineStartsWith(line, "using static"))))
    {
        int quotes = 0;
        for (size_t i = 0; i < b; ++i)
            if (line[i] == '"') ++quotes;
        if (quotes != 1) return false;
        strcpy(trigger, "\"");
        return true;
    }
    return false;
}

// ═════════════════════════════════════════════════════════════════════════════
//  Snippets
// ═════════════════════════════════════════════════════════════════════════════

namespace
{

struct SnippetParser
{
    const char* p;
    const char* end;
    Snippet& out;

    bool number(int& n)
    {
        if (p >= end || !isDigit(*p)) return false;
        n = 0;
        while (p < end && isDigit(*p)) n = n * 10 + (*p++ - '0');
        return true;
    }

    // Text up to an unescaped stop character (0 for none).
    void body(char stop)
    {
        while (p < end)
        {
            const char c = *p;
            if (stop && c == stop) return;
            if (c == '\\' && p + 1 < end && (p[1] == '$' || p[1] == '}' || p[1] == '\\' || p[1] == ',' || p[1] == '|'))
            {
                out.text.push_back(p[1]);
                p += 2;
                continue;
            }
            if (c == '$' && p + 1 < end)
            {
                const char* save = p;
                ++p;
                int n = 0;
                if (number(n))
                {
                    SnippetStop s;
                    s.number = n;
                    s.start = s.end = static_cast<int>(out.text.size());
                    out.stops.push_back(s);
                    continue;
                }
                if (*p == '{')
                {
                    ++p;
                    if (number(n) && p < end)
                    {
                        const size_t index = out.stops.size();
                        SnippetStop s;
                        s.number = n;
                        s.start = static_cast<int>(out.text.size());
                        out.stops.push_back(s);
                        if (*p == '}')
                        {
                            ++p;
                            out.stops[index].end = s.start;
                            continue;
                        }
                        if (*p == ':')
                        {
                            ++p;
                            body('}');
                            if (p < end) ++p;
                            out.stops[index].end = static_cast<int>(out.text.size());
                            continue;
                        }
                        if (*p == '|')
                        {
                            ++p;
                            ct::Vector<String> choices;
                            String choice;
                            while (p < end && *p != '|')
                            {
                                if (*p == '\\' && p + 1 < end)
                                {
                                    choice.push_back(p[1]);
                                    p += 2;
                                    continue;
                                }
                                if (*p == ',')
                                {
                                    choices.push_back(choice);
                                    choice.clear();
                                    ++p;
                                    continue;
                                }
                                choice.push_back(*p++);
                            }
                            choices.push_back(choice);
                            if (p < end) ++p;
                            if (p < end && *p == '}') ++p;
                            if (!choices.empty()) out.text.append(choices[0].c_str(), choices[0].size());
                            out.stops[index].end = static_cast<int>(out.text.size());
                            out.stops[index].choices = choices;
                            continue;
                        }
                    }
                }
                p = save;
            }
            out.text.push_back(c);
            ++p;
        }
    }
};

} // namespace

bool parseSnippet(StringView source, Snippet& out)
{
    out.text.clear();
    out.stops.clear();
    SnippetParser parser{ source.data(), source.data() + source.size(), out };
    parser.body(0);
    // A mirror ($1 after ${1:i}) starts with the placeholder's text.
    for (size_t k = 0; k < out.stops.size(); ++k)
    {
        SnippetStop& m = out.stops[k];
        if (m.number == 0 || m.start != m.end) continue;
        const SnippetStop* src = nullptr;
        for (const SnippetStop& s: out.stops)
            if (s.number == m.number && s.end > s.start)
            {
                src = &s;
                break;
            }
        if (!src) continue;
        const String value(out.text.c_str() + src->start, static_cast<size_t>(src->end - src->start));
        const int at = m.start, len = static_cast<int>(value.size());
        out.text.insert(static_cast<size_t>(at), value.c_str(), value.size());
        for (size_t j = 0; j < out.stops.size(); ++j)
        {
            SnippetStop& o = out.stops[j];
            if (j == k) continue;
            if (j > k && o.start >= at) o.start += len;
            if (o.end > at || (j > k && o.end >= at)) o.end += len;
        }
        out.stops[k].end = at + len;
    }
    return true;
}

String snippetPlainText(StringView source)
{
    Snippet s;
    parseSnippet(source, s);
    return s.text;
}

namespace
{

const SnippetDef kCSharpSnippets[] = {
    { "class", "class ${1:Name}\n{\n\t$0\n}" },
    { "prop", "public ${1:int} ${2:Name} { get; set; }$0" },
    { "ctor", "public ${1:Name}()\n{\n\t$0\n}" },
    { "for", "for (int ${1:i} = 0; $1 < ${2:count}; $1++)\n{\n\t$0\n}" },
    { "foreach", "foreach (var ${1:item} in ${2:items})\n{\n\t$0\n}" },
    { "if", "if (${1:condition})\n{\n\t$0\n}" },
    { "switch", "switch (${1:value})\n{\n\tcase ${2:0}:\n\t\t$0\n\t\tbreak;\n\tdefault:\n\t\tbreak;\n}" },
    { "try", "try\n{\n\t$0\n}\ncatch (${1:Exception} ${2:e})\n{\n}" },
    { nullptr, nullptr },
};

const SnippetDef kJavaSnippets[] = {
    { "class", "public class ${1:Name} {\n\t$0\n}" },
    { "prop", "private ${1:int} ${2:value};\n\npublic $1 get${3:Value}() {\n\treturn $2;\n}\n\npublic void set$3($1 $2) {\n\tthis.$2 = $2;\n}$0" },
    { "ctor", "public ${1:Name}() {\n\t$0\n}" },
    { "for", "for (int ${1:i} = 0; $1 < ${2:count}; $1++) {\n\t$0\n}" },
    { "foreach", "for (${1:var} ${2:item} : ${3:items}) {\n\t$0\n}" },
    { "if", "if (${1:condition}) {\n\t$0\n}" },
    { "switch", "switch (${1:value}) {\n\tcase ${2:0}:\n\t\t$0\n\t\tbreak;\n\tdefault:\n\t\tbreak;\n}" },
    { "try", "try {\n\t$0\n} catch (${1:Exception} ${2:e}) {\n}" },
    { nullptr, nullptr },
};

const SnippetDef kCppSnippets[] = {
    { "class", "class ${1:Name}\n{\npublic:\n\t$0\n};" },
    { "prop", "${1:int} ${2:value}() const { return ${2}_; }\nvoid set${3:Value}(${1} v) { ${2}_ = v; }$0" },
    { "ctor", "${1:Name}()\n{\n\t$0\n}" },
    { "for", "for (int ${1:i} = 0; $1 < ${2:count}; ++$1)\n{\n\t$0\n}" },
    { "foreach", "for (${1:auto}& ${2:item} : ${3:items})\n{\n\t$0\n}" },
    { "if", "if (${1:condition})\n{\n\t$0\n}" },
    { "switch", "switch (${1:value})\n{\ncase ${2:0}:\n\t$0\n\tbreak;\ndefault:\n\tbreak;\n}" },
    { "try", "try\n{\n\t$0\n}\ncatch (${1:const Error}& ${2:e})\n{\n}" },
    { nullptr, nullptr },
};

} // namespace

const SnippetDef* builtinSnippets(const char* languageName)
{
    if (!languageName) return nullptr;
    if (strcmp(languageName, "C#") == 0) return kCSharpSnippets;
    if (strcmp(languageName, "Java") == 0) return kJavaSnippets;
    if (strcmp(languageName, "C++") == 0) return kCppSnippets;
    return nullptr;
}

// ═════════════════════════════════════════════════════════════════════════════
//  Fuzzy match
// ═════════════════════════════════════════════════════════════════════════════

int fuzzyScore(StringView pattern, StringView word, unsigned long long* matched)
{
    if (matched) *matched = 0;
    const int n = static_cast<int>(pattern.size());
    if (n == 0) return 0;
    int m = static_cast<int>(word.size());
    if (n > m) return -1;
    // Quick reject: the letters in order, any case.
    {
        int i = 0;
        for (int j = 0; j < m && i < n; ++j)
            if (lower(word[static_cast<size_t>(j)]) == lower(pattern[static_cast<size_t>(i)])) ++i;
        if (i < n) return -1;
    }
    enum
    {
        MaxP = 32,
        MaxW = 96,
        Neg = -1000000
    };
    if (n > MaxP) return 1;
    if (m > MaxW) m = MaxW;
    int bonus[MaxW];
    for (int j = 0; j < m; ++j)
    {
        const char c = word[static_cast<size_t>(j)];
        const char prev = j > 0 ? word[static_cast<size_t>(j - 1)] : '\0';
        int b = 0;
        if (j == 0) b = 10;
        else if (prev == '_' || prev == '.' || prev == '-' || prev == ':' || prev == ' ' || prev == '/') b = 8;
        else if (isUpper(c) && !isUpper(prev)) b = 8;
        else if (isDigit(c) && !isDigit(prev)) b = 4;
        if (c == '_' || c == '.') b = 0;
        bonus[j] = b;
    }
    int score[MaxP][MaxW];
    signed char from[MaxP][MaxW];
    for (int i = 0; i < n; ++i)
    {
        const char pc = pattern[static_cast<size_t>(i)];
        int bestBefore = Neg; // best score[i-1][k] for k < j-1
        int bestBeforeAt = -1;
        for (int j = 0; j < m; ++j)
        {
            score[i][j] = Neg;
            from[i][j] = -1;
            if (i > 0 && j >= 2 && score[i - 1][j - 2] > bestBefore)
            {
                bestBefore = score[i - 1][j - 2];
                bestBeforeAt = j - 2;
            }
            const char wc = word[static_cast<size_t>(j)];
            if (lower(wc) != lower(pc)) continue;
            const int here = 1 + bonus[j] + (wc == pc ? 1 : 0);
            if (i == 0)
            {
                // The first letter starts a word: "al" is not in "False".
                if (bonus[j] > 0) score[i][j] = here - (j < 3 ? j : 3);
                continue;
            }
            int best = Neg;
            int at = -1;
            if (j >= 1 && score[i - 1][j - 1] > Neg)
            {
                best = score[i - 1][j - 1] + 6;
                at = j - 1;
            }
            if (bestBefore > Neg && bestBefore > best)
            {
                best = bestBefore;
                at = bestBeforeAt;
            }
            if (at < 0) continue;
            score[i][j] = best + here;
            from[i][j] = static_cast<signed char>(at);
        }
    }
    int best = Neg;
    int at = -1;
    for (int j = 0; j < m; ++j)
        if (score[n - 1][j] > best)
        {
            best = score[n - 1][j];
            at = j;
        }
    if (at < 0) return -1;
    if (matched)
    {
        unsigned long long mask = 0;
        for (int i = n - 1; i >= 0 && at >= 0; --i)
        {
            if (at < 64) mask |= 1ull << at;
            at = from[i][at];
        }
        *matched = mask;
    }
    if (n == static_cast<int>(word.size())) best += 4;
    return best < 1 ? 1 : best;
}

void RecentList::note(StringView label)
{
    ct::Vector<String>& list = list_;
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i].size() == label.size() && memcmp(list[i].c_str(), label.data(), label.size()) == 0)
        {
            list.erase(list.begin() + i);
            break;
        }
    if (list.size() >= 32) list.erase(list.begin());
    list.push_back(String(label.data(), label.size()));
}

int RecentList::rank(StringView label) const
{
    const ct::Vector<String>& list = list_;
    for (size_t i = list.size(); i-- > 0;)
        if (list[i].size() == label.size() && memcmp(list[i].c_str(), label.data(), label.size()) == 0)
            return static_cast<int>(i) + 1;
    return 0;
}

// ═════════════════════════════════════════════════════════════════════════════
//  The filtered list
// ═════════════════════════════════════════════════════════════════════════════

void CompletionModel::setItems(ct::Vector<CompletionItem>& items, bool incomplete)
{
    items_.swap(items);
    items.clear();
    incomplete_ = incomplete;
    order_.clear();
    scores_.clear();
    masks_.clear();
}

void CompletionModel::clear()
{
    items_.clear();
    order_.clear();
    scores_.clear();
    masks_.clear();
    incomplete_ = false;
}

void CompletionModel::filter(StringView prefix)
{
    order_.clear();
    scores_.clear();
    ct::Vector<unsigned long long> masks;
    for (size_t i = 0; i < items_.size(); ++i)
    {
        const CompletionItem& item = items_[i];
        const String& key = item.filterText.empty() ? item.text : item.filterText;
        unsigned long long mask = 0;
        int s = fuzzyScore(prefix, StringView(key.c_str(), key.size()), &mask);
        if (s < 0) continue;
        if (!prefix.empty())
        {
            const int r = recent_.rank(StringView(item.text.c_str(), item.text.size()));
            if (r > 0) s += 12 + r;
        }
        if (!item.filterText.empty() && !(item.filterText == item.text)) mask = 0;
        order_.push_back(static_cast<int>(i));
        scores_.push_back(s);
        masks.push_back(mask);
    }
    // Sorted as indexes into order_: score, then sortText, then the order given.
    ct::Vector<int> idx;
    idx.resize(order_.size());
    for (size_t i = 0; i < idx.size(); ++i) idx[i] = static_cast<int>(i);
    const ct::Vector<CompletionItem>& items = items_;
    const ct::Vector<int>& order = order_;
    const ct::Vector<int>& scores = scores_;
    ct::sort(idx.begin(), idx.end(),
            [&](int a, int b)
            {
                if (scores[static_cast<size_t>(a)] != scores[static_cast<size_t>(b)])
                    return scores[static_cast<size_t>(a)] > scores[static_cast<size_t>(b)];
                const CompletionItem& x = items[static_cast<size_t>(order[static_cast<size_t>(a)])];
                const CompletionItem& y = items[static_cast<size_t>(order[static_cast<size_t>(b)])];
                const String& sx = x.sortText.empty() ? x.text : x.sortText;
                const String& sy = y.sortText.empty() ? y.text : y.sortText;
                const int c = sx.compare(sy);
                if (c != 0) return c < 0;
                return order[static_cast<size_t>(a)] < order[static_cast<size_t>(b)];
            });
    ct::Vector<int> sortedOrder;
    ct::Vector<int> sortedScores;
    masks_.clear();
    sortedOrder.reserve(idx.size());
    sortedScores.reserve(idx.size());
    masks_.reserve(idx.size());
    for (int i: idx)
    {
        sortedOrder.push_back(order_[static_cast<size_t>(i)]);
        sortedScores.push_back(scores_[static_cast<size_t>(i)]);
        masks_.push_back(masks[static_cast<size_t>(i)]);
    }
    order_.swap(sortedOrder);
    scores_.swap(sortedScores);
}

// ═════════════════════════════════════════════════════════════════════════════
//  Documentation text
// ═════════════════════════════════════════════════════════════════════════════

void splitDoc(StringView doc, ct::Vector<DocLine>& out)
{
    out.clear();
    bool code = false;
    size_t i = 0;
    while (i <= doc.size())
    {
        size_t e = i;
        while (e < doc.size() && doc[e] != '\n') ++e;
        StringView line = doc.substr(i, e - i);
        size_t k = 0;
        while (k < line.size() && (line[k] == ' ' || line[k] == '\t')) ++k;
        if (line.size() - k >= 3 && line[k] == '`' && line[k + 1] == '`' && line[k + 2] == '`')
            code = !code;
        else
        {
            DocLine d;
            d.text.assign(line.data(), line.size());
            d.code = code;
            out.push_back(d);
        }
        if (e >= doc.size()) break;
        i = e + 1;
    }
    while (!out.empty() && out.back().text.empty() && !out.back().code) out.pop_back();
}

// ═════════════════════════════════════════════════════════════════════════════
//  WordsLanguageService
// ═════════════════════════════════════════════════════════════════════════════

namespace
{

bool prefixMatches(const CompletionRequest& r, const String& word)
{
    return r.prefix.empty() || fuzzyScore(StringView(r.prefix.c_str(), r.prefix.size()), StringView(word.c_str(), word.size())) >= 0;
}

// The comment lines right above a declaration: its documentation.
String commentAbove(LanguageClient& client, int line)
{
    String doc;
    int first = line;
    while (first > 0)
    {
        const String& t = client.lineAt(first - 1);
        size_t k = 0;
        while (k < t.size() && (t[k] == ' ' || t[k] == '\t')) ++k;
        if (t.size() - k >= 2 && t[k] == '/' && t[k + 1] == '/') --first;
        else if (t.size() - k >= 1 && t[k] == '#' && client.highlighter() && client.highlighter()->symbolSyntax() == SymbolSyntax::Indent) --first;
        else break;
    }
    for (int i = first; i < line; ++i)
    {
        const String& t = client.lineAt(i);
        size_t k = 0;
        while (k < t.size() && (t[k] == ' ' || t[k] == '\t' || t[k] == '/' || t[k] == '#')) ++k;
        String text(t.c_str() + k, t.size() - k);
        // XML doc tags out of the way.
        String clean;
        bool tag = false;
        for (size_t c = 0; c < text.size(); ++c)
        {
            if (text[c] == '<') tag = true;
            else if (text[c] == '>' && tag) tag = false;
            else if (!tag) clean.push_back(text[c]);
        }
        if (clean.empty()) continue;
        if (!doc.empty()) doc.push_back('\n');
        doc.append(clean.c_str(), clean.size());
    }
    return doc;
}

bool wholeWordAt(const String& text, size_t at, size_t len)
{
    if (at > 0 && identChar(text[at - 1])) return false;
    if (at + len < text.size() && identChar(text[at + len])) return false;
    return true;
}

void occurrences(LanguageClient& client, const String& word, ct::Vector<Location>& out)
{
    if (word.empty()) return;
    const int lc = client.lineCount();
    for (int i = 0; i < lc; ++i)
    {
        const String& t = client.lineAt(i);
        size_t at = 0;
        while ((at = t.find(word.c_str(), at)) != String::npos)
        {
            if (wholeWordAt(t, at, word.size()))
            {
                Location loc;
                loc.range.startLine = loc.range.endLine = i;
                loc.range.startCol = colOf(t, at);
                loc.range.endCol = loc.range.startCol + colOf(word, word.size());
                out.push_back(loc);
            }
            at += word.size();
        }
    }
}

// "(int a, string b = 1)" into parameters of label, which ends with it.
void parameters(SignatureInfo& sig, size_t openAt)
{
    const String& l = sig.label;
    size_t i = openAt + 1;
    int depth = 0;
    size_t start = i;
    for (; i < l.size(); ++i)
    {
        const char c = l[i];
        if (c == '(' || c == '<' || c == '[' || c == '{') ++depth;
        else if ((c == ')' || c == '>' || c == ']' || c == '}') && depth > 0) --depth;
        else if ((c == ',' && depth == 0) || (c == ')' && depth == 0))
        {
            size_t s = start;
            while (s < i && l[s] == ' ') ++s;
            size_t e = i;
            while (e > s && l[e - 1] == ' ') --e;
            if (e > s)
            {
                ParameterInfo p;
                p.start = static_cast<int>(s);
                p.end = static_cast<int>(e);
                // The name: the last identifier before '=' or ':' default.
                size_t ne = e;
                for (size_t k = s; k < e; ++k)
                    if (l[k] == '=')
                    {
                        ne = k;
                        break;
                    }
                while (ne > s && !identChar(l[ne - 1])) --ne;
                size_t ns = ne;
                while (ns > s && identChar(l[ns - 1])) --ns;
                p.name.assign(l.c_str() + ns, ne - ns);
                sig.parameters.push_back(p);
            }
            start = i + 1;
            if (c == ')') break;
        }
    }
}

} // namespace

void signatureParameters(SignatureInfo& sig)
{
    sig.parameters.clear();
    const size_t open = sig.label.find('(');
    if (open != String::npos) parameters(sig, open);
}

WordsLanguageService::WordsLanguageService() {}

void WordsLanguageService::addSnippet(const char* language, const char* trigger, const char* body, const char* detail)
{
    UserSnippet s;
    s.language = language ? language : "";
    s.trigger = trigger;
    s.body = body;
    s.detail = detail ? detail : "";
    snippets_.push_back(s);
}

void WordsLanguageService::completionItems(LanguageClient& client, const CompletionRequest& r, ct::Vector<CompletionItem>& out) const
{
    ct::HashSet<String> seen;
    for (const CompletionItem& item: out) seen.insert(item.text);
    const SyntaxHighlighter* h = client.highlighter();
    auto add = [&](const String& word, CompletionKind kind, const char* detail) -> CompletionItem*
    {
        if (!prefixMatches(r, word) || seen.contains(word)) return nullptr;
        seen.insert(word);
        CompletionItem item;
        item.text = word;
        item.kind = kind;
        item.detail = detail;
        out.push_back(item);
        return &out.back();
    };
    const String& line = r.line >= 0 && r.line < client.lineCount() ? client.lineAt(r.line) : String();

    // #include "...": the files of the folder.
    if (r.trigger[0] == '"' || (lineStartsWith(line, "#include") && line.find('"') != String::npos))
    {
        if (!lister_) return;
        const size_t q = line.find('"');
        const size_t cur = byteOf(line, r.wordEnd);
        if (q == String::npos || cur <= q) return;
        String typed(line.c_str() + q + 1, cur - q - 1);
        size_t slash = typed.size();
        while (slash > 0 && typed[slash - 1] != '/') --slash;
        String folder = includeFolder_;
        if (slash > 0)
        {
            if (!folder.empty() && folder[folder.size() - 1] != '/') folder.push_back('/');
            folder.append(typed.c_str(), slash);
        }
        ct::Vector<String> names;
        lister_(folder, names);
        for (const String& n: names)
        {
            const bool dir = !n.empty() && n[n.size() - 1] == '/';
            String name = dir ? String(n.c_str(), n.size() - 1) : n;
            CompletionItem* item = add(name, dir ? CompletionKind::Folder : CompletionKind::File, "");
            if (item && dir) item->insertText = n;
        }
        return;
    }

    const ct::Vector<Symbol>& symbols = client.outline();
    // this. / self.: the members of the enclosing class.
    if (r.receiver == "this" || r.receiver == "self")
    {
        int at = enclosingSymbol(symbols, r.line);
        while (at >= 0 && !isContainerKind(symbols[static_cast<size_t>(at)].kind)) at = symbols[static_cast<size_t>(at)].parent;
        for (size_t i = 0; at >= 0 && i < symbols.size(); ++i)
        {
            const Symbol& s = symbols[i];
            if (s.parent != at) continue;
            CompletionItem* item = add(s.name, completionKindFor(s.kind), s.signature.c_str());
            if (item)
            {
                item->doc = commentAbove(client, s.line);
                item->sortText = " "; // before the words that follow
                item->sortText.append(s.name.c_str(), s.name.size());
            }
        }
    }

    if (r.receiver.empty() && r.trigger[0] != '.')
    {
        if (h)
        {
            const size_t first = out.size();
            for (const String& w: h->keywordSet())
                if (!(w == r.prefix)) add(w, CompletionKind::Keyword, "keyword");
            for (const String& w: h->typeSet())
                if (!(w == r.prefix)) add(w, CompletionKind::Type, "type");
            for (const String& w: h->constantSet())
                if (!(w == r.prefix)) add(w, CompletionKind::Constant, "constant");
            for (size_t i = first; i < out.size(); ++i) out[i].sortText = out[i].text;
        }
        for (const Symbol& s: symbols)
        {
            if (s.kind == SymbolKind::Import || s.kind == SymbolKind::Label || s.name == r.prefix) continue;
            CompletionItem* item = add(s.name, completionKindFor(s.kind), s.signature.c_str());
            if (item) item->doc = commentAbove(client, s.line);
        }
        // Snippets come last among equals; their trigger may equal the prefix.
        const char* lang = h ? h->languageName() : "";
        if (builtinSnippets_)
            if (const SnippetDef* defs = builtinSnippets(lang))
                for (const SnippetDef* d = defs; d->trigger; ++d)
                {
                    String trig(d->trigger);
                    if (!prefixMatches(r, trig)) continue;
                    CompletionItem item;
                    item.text = trig;
                    item.kind = CompletionKind::Snippet;
                    item.detail = "snippet";
                    item.insertText = d->body;
                    item.snippet = true;
                    item.sortText = "~";
                    item.sortText.append(trig.c_str(), trig.size());
                    item.doc = "```\n";
                    const String plain = snippetPlainText(d->body);
                    item.doc.append(plain.c_str(), plain.size());
                    item.doc.append("\n```");
                    out.push_back(item);
                }
        for (const UserSnippet& us: snippets_)
        {
            if (!us.language.empty() && strcmp(us.language.c_str(), lang) != 0) continue;
            if (!prefixMatches(r, us.trigger)) continue;
            CompletionItem item;
            item.text = us.trigger;
            item.kind = CompletionKind::Snippet;
            item.detail = us.detail.empty() ? String("snippet") : us.detail;
            item.insertText = us.body;
            item.snippet = true;
            item.sortText = "~";
            item.sortText.append(us.trigger.c_str(), us.trigger.size());
            out.push_back(item);
        }
    }

    // The words of this text, then of the other open documents.
    const size_t cap = 2000;
    const auto addWords = [&](const LanguageClient& from, const char* detail)
    {
        for (const LanguageClient::WordBlock& block: from.wordBlocks())
            for (const String& w: block.words)
            {
                if (out.size() >= cap) return;
                if (!(w == r.prefix)) add(w, CompletionKind::Text, detail);
            }
    };
    if (textWords_) addWords(client, "");
    if (!otherDocuments_) return;
    for (int i = 0; i < LanguageClient::openCount() && out.size() < cap; ++i)
    {
        LanguageClient* other = LanguageClient::openAt(i);
        if (!other || other == &client) continue;
        addWords(*other, other->fileName());
    }
}

bool WordsLanguageService::completion(LanguageClient& client, const CompletionRequest& request)
{
    Reply reply;
    reply.kind = ReplyKind::Completion;
    reply.id = request.id;
    reply.version = request.version;
    completionItems(client, request, reply.completion.items);
    client.deliver(reply);
    return true;
}

bool WordsLanguageService::signatureHelp(LanguageClient& client, const SignatureRequest& request)
{
    // The last part of the callee: "self.display.print" asks for print.
    const String& callee = request.callee;
    size_t dot = callee.size();
    while (dot > 0 && callee[dot - 1] != '.' && callee[dot - 1] != ':' && callee[dot - 1] != '>') --dot;
    const String name(callee.c_str() + dot, callee.size() - dot);
    if (name.empty()) return false;
    Reply reply;
    reply.kind = ReplyKind::Signature;
    reply.id = request.id;
    reply.version = request.version;
    for (const Symbol& s: client.outline())
    {
        if (!(s.name == name) || s.signature.empty()) continue;
        if (s.kind != SymbolKind::Function && s.kind != SymbolKind::Method) continue;
        SignatureInfo sig;
        sig.label = s.name;
        const size_t open = sig.label.size();
        sig.label.append(s.signature.c_str(), s.signature.size());
        sig.doc = commentAbove(client, s.line);
        if (s.signature[0] == '(') parameters(sig, open);
        reply.signature.signatures.push_back(sig);
    }
    if (reply.signature.signatures.empty()) return false;
    client.deliver(reply);
    return true;
}

bool WordsLanguageService::hover(LanguageClient& client, const HoverRequest& request)
{
    const ct::Vector<Symbol>& symbols = client.outline();
    const int at = findSymbol(symbols, StringView(request.word.c_str(), request.word.size()));
    if (at < 0) return false;
    const Symbol& s = symbols[static_cast<size_t>(at)];
    Reply reply;
    reply.kind = ReplyKind::Hover;
    reply.id = request.id;
    reply.version = request.version;
    reply.hover.title = symbolKindName(s.kind);
    reply.hover.title.push_back(' ');
    reply.hover.title.append(s.name.c_str(), s.name.size());
    reply.hover.title.append(s.signature.c_str(), s.signature.size());
    reply.hover.doc = commentAbove(client, s.line);
    client.deliver(reply);
    return true;
}

bool WordsLanguageService::definition(LanguageClient& client, const PositionRequest& request)
{
    const ct::Vector<Symbol>& symbols = client.outline();
    const int at = findSymbol(symbols, StringView(request.word.c_str(), request.word.size()));
    if (at < 0) return false;
    const Symbol& s = symbols[static_cast<size_t>(at)];
    Reply reply;
    reply.kind = ReplyKind::Definition;
    reply.id = request.id;
    reply.version = request.version;
    Location loc;
    loc.range.startLine = loc.range.endLine = s.line;
    const String& t = client.lineAt(s.line);
    size_t pos = t.find(s.name.c_str());
    while (pos != String::npos && !wholeWordAt(t, pos, s.name.size())) pos = t.find(s.name.c_str(), pos + 1);
    loc.range.startCol = pos == String::npos ? s.indent : colOf(t, pos);
    loc.range.endCol = loc.range.startCol + colOf(s.name, s.name.size());
    reply.locations.push_back(loc);
    client.deliver(reply);
    return true;
}

bool WordsLanguageService::references(LanguageClient& client, const PositionRequest& request)
{
    Reply reply;
    reply.kind = ReplyKind::References;
    reply.id = request.id;
    reply.version = request.version;
    occurrences(client, request.word, reply.locations);
    if (reply.locations.empty()) return false;
    client.deliver(reply);
    return true;
}

bool WordsLanguageService::rename(LanguageClient& client, const RenameRequest& request)
{
    ct::Vector<Location> locs;
    occurrences(client, request.word, locs);
    if (locs.empty()) return false;
    Reply reply;
    reply.kind = ReplyKind::Rename;
    reply.id = request.id;
    reply.version = request.version;
    for (const Location& l: locs)
    {
        TextEditOp op;
        op.range = l.range;
        op.text = request.newName;
        reply.edits.push_back(op);
    }
    client.deliver(reply);
    return true;
}

bool WordsLanguageService::documentSymbols(LanguageClient& client, const PositionRequest& request)
{
    Reply reply;
    reply.kind = ReplyKind::Symbols;
    reply.id = request.id;
    reply.version = request.version;
    reply.symbols = client.outline();
    client.deliver(reply);
    return true;
}

} // namespace syntax
} // namespace ig
