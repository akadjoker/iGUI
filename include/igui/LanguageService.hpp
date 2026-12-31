#pragma once

// ═════════════════════════════════════════════════════════════════════════════
//  ig::syntax language service — what a code editor asks about its document
//
//  A LanguageService answers an editor's requests: completion (and the
//  documentation of an item when it is selected), signature help, hover,
//  definition, references, rename, the document's symbols and formatting;
//  diagnostics it sends when it has them. Every call is optional: the base
//  class answers nothing.
//
//  The editor is a LanguageClient: the document (lines, version, highlighter,
//  outline) and the place answers go to. A request carries an id and the
//  document version; the service answers with client.deliver(), at once or
//  later. A later answer from another thread goes to the UI thread first
//  (the retained WidgetApp::post) and is handed over with deliverReply(),
//  which finds the client by its handle, so an editor that was closed
//  meanwhile is never touched. An answer for an older version, or for a
//  request the editor cancelled or replaced, is dropped by the editor.
//
//  Columns are code points on the line, as the editors' cursors count them.
// ═════════════════════════════════════════════════════════════════════════════

#include "ct/function.hpp"
#include "ct/vector.hpp"
#include "igui/Symbols.hpp"
#include "igui/Syntax.hpp"
#include "igui/detail/TextScan.hpp"
#include "igui/Types.hpp"

namespace ig
{
namespace syntax
{

enum class CompletionKind : unsigned char
{
    Text,
    Keyword,
    Type,
    Class,
    Struct,
    Interface,
    Enum,
    EnumMember,
    Function,
    Method,
    Constructor,
    Field,
    Property,
    Variable,
    Parameter,
    Constant,
    Namespace,
    Module,
    Snippet,
    File,
    Folder,
    Count
};

const char* completionKindName(CompletionKind kind);
CompletionKind completionKindFor(SymbolKind kind);

struct TextRange
{
    int startLine = 0;
    int startCol = 0;
    int endLine = 0;
    int endCol = 0;
};

struct TextEditOp
{
    TextRange range;
    String text;
};

struct CompletionItem
{
    String text;   // the label, and what is inserted unless insertText is set
    String detail; // dimmed at the right: a type, a signature
    String doc;    // the side panel: several lines, ``` code blocks and **bold** kept
    CompletionKind kind = CompletionKind::Text;
    String filterText;      // matched against what is typed; text when empty
    String sortText;        // order among equal scores; text when empty
    String insertText;      // inserted; text when empty
    bool snippet = false;   // insertText is a snippet: ${1:name}, $0, ${1|a,b|}
    bool hasRange = false;  // range is what is replaced; otherwise the word around the cursor
    TextRange range;
    ct::Vector<TextEditOp> additionalEdits; // applied with the item, one undo step (an import at the top)
    String commitCharacters; // each byte: typed while the item is selected, it accepts and is typed
    bool resolve = false;    // doc is asked of the service when the item is selected
    int data = 0;            // the service's own
};

struct CompletionList
{
    ct::Vector<CompletionItem> items;
    bool isIncomplete = false; // asked again as the user types
};

struct CompletionRequest
{
    String receiver; // the dotted name before a ".": "self.display"; empty for a bare word
    String prefix;   // the word typed so far
    int line = 0;
    int wordStart = 0;
    int wordEnd = 0;          // the cursor
    bool requested = false;   // by a trigger character or Ctrl+Space, not by typing letters
    unsigned id = 0;
    unsigned version = 0;
    int wordAfter = 0;        // the end of the word, the part after the cursor too
    char trigger[4] = {};     // the trigger characters typed ("", ".", "::", "#include \"" gives "\"")
};

struct ParameterInfo
{
    String name;
    int start = 0; // bytes of the label
    int end = 0;
    String doc;
};

struct SignatureInfo
{
    String label; // "Draw(int x, int y)"
    String doc;
    ct::Vector<ParameterInfo> parameters;
};

// The parameters of a label from its first "(": "Draw(int x, int y = 0)".
void signatureParameters(SignatureInfo& sig);

struct SignatureHelp
{
    ct::Vector<SignatureInfo> signatures;
    int active = 0;
    int activeParameter = -1; // -1: the editor counts it (commas, named arguments)
};

struct SignatureRequest
{
    unsigned id = 0;
    unsigned version = 0;
    int line = 0;
    int col = 0;
    String callee;        // "self.display.print"
    int parameter = 0;    // by the commas
    String namedArgument; // "count" in f(1, count: 2)
};

struct HoverRequest
{
    unsigned id = 0;
    unsigned version = 0;
    String receiver;
    String word;
    int line = 0;
    int wordStart = 0;
    int wordEnd = 0;
};

struct HoverInfo
{
    String title;
    String doc;
};

enum class Severity : unsigned char
{
    Error,
    Warning,
    Info,
    Hint
};

struct Diagnostic
{
    TextRange range;
    Severity severity = Severity::Error;
    String message;
    String code;
    String source;
};

struct Location
{
    String file; // empty: the document asked about
    TextRange range;
};

struct PositionRequest
{
    unsigned id = 0;
    unsigned version = 0;
    int line = 0;
    int col = 0;
    String word;
    int wordStart = 0;
    int wordEnd = 0;
};

struct RenameRequest
{
    unsigned id = 0;
    unsigned version = 0;
    int line = 0;
    int col = 0;
    String word;
    String newName;
};

enum class ReplyKind : unsigned char
{
    Completion,
    Resolve,
    Signature,
    Hover,
    Definition,
    References,
    Rename,
    Symbols,
    Formatting,
    Diagnostics
};

struct Reply
{
    ReplyKind kind = ReplyKind::Completion;
    unsigned id = 0;
    unsigned version = 0;
    int index = -1; // Resolve: the item's index in the list it came with
    CompletionList completion;
    CompletionItem item;
    SignatureHelp signature;
    HoverInfo hover;
    ct::Vector<Location> locations;
    ct::Vector<TextEditOp> edits;
    ct::Vector<Symbol> symbols;
    ct::Vector<Diagnostic> diagnostics;
};

class LanguageClient
{
public:
    LanguageClient();
    virtual ~LanguageClient();
    LanguageClient(const LanguageClient&) = delete;
    LanguageClient& operator=(const LanguageClient&) = delete;

    // Never reused while the program runs: what a thread keeps instead of a pointer.
    unsigned handle() const { return handle_; }
    static LanguageClient* find(unsigned handle);
    // The documents open now (a shared word index), on the UI thread.
    static int openCount();
    static LanguageClient* openAt(int index);

    virtual int lineCount() const = 0;
    virtual const String& lineAt(int line) const = 0;
    virtual unsigned version() const = 0;
    virtual const SyntaxHighlighter* highlighter() const = 0;
    virtual const ct::Vector<Symbol>& outline() const = 0;
    virtual const char* fileName() const { return ""; }
    // An answer, on the UI thread. The reply may be moved from.
    virtual void deliver(Reply& reply) = 0;

    // The words of the text (identifiers of 3+ letters), cached by version.
    const ct::Vector<String>& words() const;
    // The same by stretches of lines: a word is once in each stretch that has it. After an edit only its stretch is read again.
    struct WordBlock
    {
        int lines = 0;
        bool dirty = true;
        ct::Vector<String> words;
    };
    const ct::Vector<WordBlock>& wordBlocks() const;

protected:
    // For a client that knows what an edit changed (one call for each new version): lines [line, line + removed) went and
    // `inserted` are in their place. Without it a new version is read whole.
    void linesChanged(int line, int removed, int inserted);

private:
    unsigned handle_ = 0;
    mutable ct::Vector<WordBlock> blocks_;
    mutable ct::Vector<String> words_;
    mutable unsigned wordsVersion_ = 0;  // of blocks_
    mutable unsigned wordsChanges_ = 0;  // told since then
    mutable unsigned listVersion_ = 0;   // of words_
    mutable bool blocksValid_ = false;
    mutable bool wordsValid_ = false;
};

// On the UI thread: hands the reply to the client with that handle; false when it is gone.
bool deliverReply(unsigned handle, Reply& reply);

class LanguageService
{
public:
    virtual ~LanguageService() {}
    // Each returns true when it answers (now, or later through deliver).
    virtual bool completion(LanguageClient&, const CompletionRequest&) { return false; }
    virtual bool resolve(LanguageClient&, unsigned /*id*/, const CompletionItem&, int /*index*/) { return false; }
    virtual bool signatureHelp(LanguageClient&, const SignatureRequest&) { return false; }
    virtual bool hover(LanguageClient&, const HoverRequest&) { return false; }
    virtual bool definition(LanguageClient&, const PositionRequest&) { return false; }
    virtual bool references(LanguageClient&, const PositionRequest&) { return false; }
    virtual bool rename(LanguageClient&, const RenameRequest&) { return false; }
    virtual bool documentSymbols(LanguageClient&, const PositionRequest&) { return false; }
    virtual bool formatting(LanguageClient&, const PositionRequest&) { return false; }
    // The editor no longer wants the answer to that request.
    virtual void cancel(unsigned /*id*/) {}
    // After an edit (the version moved): where diagnostics are worked out.
    virtual void documentChanged(LanguageClient&) {}
    virtual void documentClosed(LanguageClient&) {}
    // Whether the text just typed before the cursor opens completion at once.
    virtual bool isTrigger(LanguageClient& client, int line, int col, char* trigger) const;
};

// '.' for all; "::" and "->" for C++, '@' for Java, '#' at the start of a
// line, '<' after a type name in C#, '"' in #include / using static.
// col is the cursor, after what was typed; trigger gets the characters.
bool defaultTrigger(const SyntaxHighlighter* highlighter, const String& line, int col, char* trigger);

// ── Snippets ─────────────────────────────────────────────────────────────────

struct SnippetStop
{
    int number = 0; // $0 is the end
    int start = 0;  // bytes of Snippet::text
    int end = 0;
    ct::Vector<String> choices;
};

struct Snippet
{
    String text;
    ct::Vector<SnippetStop> stops; // in the order they appear
};

// ${1:name}, $1, $0, ${1|a,b|}, nested placeholders, \$ \} \\ escapes.
bool parseSnippet(StringView source, Snippet& out);
// The text a snippet inserts, without its stops.
String snippetPlainText(StringView source);

// ── Matching ─────────────────────────────────────────────────────────────────

// Fuzzy score of what is typed against a word, -1 when the letters are not
// in it in order or the first one does not start a word. Word starts (camelCase, snake_case, dots), runs and the
// exact case score higher. matched gets the word's matched bytes (the first 64).
int fuzzyScore(StringView pattern, StringView word, unsigned long long* matched = nullptr);

// The labels accepted lately, the last 32: they rank higher in the list.
class RecentList
{
public:
    void note(StringView label);
    int rank(StringView label) const; // 0 for none, higher for later
    void clear() { list_.clear(); }

private:
    ct::Vector<String> list_;
};

// The filtered view of a completion list, best first: both editors' popups.
class CompletionModel
{
public:
    void setItems(ct::Vector<CompletionItem>& items, bool incomplete);
    void clear();
    // An empty prefix keeps every item, by sortText.
    void filter(StringView prefix);
    int size() const { return static_cast<int>(order_.size()); }
    const CompletionItem& at(int i) const { return items_[static_cast<size_t>(order_[static_cast<size_t>(i)])]; }
    CompletionItem& at(int i) { return items_[static_cast<size_t>(order_[static_cast<size_t>(i)])]; }
    int indexAt(int i) const { return order_[static_cast<size_t>(i)]; } // in the list as given
    unsigned long long matchedAt(int i) const { return masks_[static_cast<size_t>(i)]; }
    bool incomplete() const { return incomplete_; }
    // Recency is per model (per editor): clear() keeps it.
    void noteAccepted(StringView label) { recent_.note(label); }
    RecentList& recent() { return recent_; }
    const ct::Vector<CompletionItem>& items() const { return items_; }
    ct::Vector<CompletionItem>& items() { return items_; }

private:
    ct::Vector<CompletionItem> items_;
    ct::Vector<int> order_;
    ct::Vector<int> scores_;
    ct::Vector<unsigned long long> masks_;
    bool incomplete_ = false;
    RecentList recent_;
};

// ── The built-in service ─────────────────────────────────────────────────────

// No compiler: the language's words, the outline's names with their kinds,
// the members of the enclosing class after "this.", the words of every open
// document, snippets, file names in #include "...", signatures and hover
// from the outline. Derive from it to add to it.
class WordsLanguageService : public LanguageService
{
public:
    WordsLanguageService();
    bool completion(LanguageClient& client, const CompletionRequest& request) override;
    bool signatureHelp(LanguageClient& client, const SignatureRequest& request) override;
    bool hover(LanguageClient& client, const HoverRequest& request) override;
    bool definition(LanguageClient& client, const PositionRequest& request) override;
    bool references(LanguageClient& client, const PositionRequest& request) override;
    bool rename(LanguageClient& client, const RenameRequest& request) override;
    bool documentSymbols(LanguageClient& client, const PositionRequest& request) override;

    // The items alone, for a host that merges them with its own.
    void completionItems(LanguageClient& client, const CompletionRequest& request, ct::Vector<CompletionItem>& out) const;

    void setBuiltinSnippets(bool on) { builtinSnippets_ = on; }
    void setOtherDocuments(bool on) { otherDocuments_ = on; }
    // The words of the text itself: off when the host knows every name it can offer.
    void setTextWords(bool on) { textWords_ = on; }
    // A snippet of the host for a language ("C#", "Java", "C++"; empty for all).
    void addSnippet(const char* language, const char* trigger, const char* body, const char* detail = "");
    // Lists a folder for #include "...": names, with a trailing '/' for folders.
    using DirectoryLister = ct::Function<void(const String& folder, ct::Vector<String>& names)>;
    void setDirectoryLister(DirectoryLister lister) { lister_ = static_cast<DirectoryLister&&>(lister); }
    void setIncludeFolder(const String& folder) { includeFolder_ = folder; }

private:
    struct UserSnippet
    {
        String language;
        String trigger;
        String body;
        String detail;
    };
    ct::Vector<UserSnippet> snippets_;
    DirectoryLister lister_;
    String includeFolder_;
    bool builtinSnippets_ = true;
    bool otherDocuments_ = true;
    bool textWords_ = true;
};

// The built-in snippets of a language: { trigger, body } pairs ending with {nullptr, nullptr}.
struct SnippetDef
{
    const char* trigger;
    const char* body;
};
const SnippetDef* builtinSnippets(const char* languageName);

// ── Small helpers both editors share ─────────────────────────────────────────

// The pieces of a doc string for the side panel: text lines, code lines and bold runs.
struct DocLine
{
    String text;
    bool code = false;
};
void splitDoc(StringView doc, ct::Vector<DocLine>& out);

} // namespace syntax
} // namespace ig
