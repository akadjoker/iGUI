// The CodeEditor's language features: the service it asks (completion,
// signatures, hover, definitions, references, rename), the completion popup,
// snippets, diagnostics, auto pairs, column selection and sticky scroll.

#include "CodeEditor.hpp"
#include "DiagnosticsList.hpp"
#include "TextClip.hpp"
#include "Utf8.hpp"
#include "WidgetApp.hpp"
#include "pch.hpp"
#include "ct/sort.hpp"

namespace ig
{
namespace retained
{

namespace
{

constexpr int kRows = 10;
constexpr int kShownMax = 500;

bool identChar(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

int imin(int a, int b) { return a < b ? a : b; }
int imax(int a, int b) { return a > b ? a : b; }

int newlines(const String& s)
{
    int n = 0;
    for (size_t i = 0; i < s.size(); ++i)
        if (s[i] == '\n') ++n;
    return n;
}

TextEdit::TextPos posOf(int line, int col)
{
    TextEdit::TextPos p;
    p.line = line;
    p.col = col;
    return p;
}

int severityRank(syntax::Severity s)
{
    return static_cast<int>(s);
}

const char* severityName(syntax::Severity s)
{
    switch (s)
    {
        case syntax::Severity::Error: return "error";
        case syntax::Severity::Warning: return "warning";
        case syntax::Severity::Info: return "info";
        case syntax::Severity::Hint: return "hint";
    }
    return "";
}

Color severityColor(syntax::Severity s)
{
    const EditorColors& c = Theme::instance().editor;
    switch (s)
    {
        case syntax::Severity::Error: return c.diagError;
        case syntax::Severity::Warning: return c.diagWarning;
        case syntax::Severity::Info: return c.diagInfo;
        case syntax::Severity::Hint: return c.diagHint;
    }
    return c.diagError;
}

} // namespace

// ═════════════════════════════════════════════════════════════════════════════
//  The client and the built-in service
// ═════════════════════════════════════════════════════════════════════════════

class CodeEditor::Client : public syntax::LanguageClient
{
public:
    explicit Client(CodeEditor& e)
            : ed(e)
    {
    }
    CodeEditor& ed;
    int lineCount() const override { return ed.lineCount(); }
    const String& lineAt(int line) const override { return ed.lineAt(line); }
    unsigned version() const override { return ed.docVersion_; }
    const syntax::SyntaxHighlighter* highlighter() const override { return ed.highlighter_; }
    const ct::Vector<syntax::Symbol>& outline() const override { return ed.symbols(); }
    const char* fileName() const override { return ed.fileName_.c_str(); }
    void deliver(syntax::Reply& reply) override { ed.deliver(reply); }
    using syntax::LanguageClient::linesChanged;
};

// The providers of the old setters first, then the words.
struct CodeEditor::BuiltinService : syntax::WordsLanguageService
{
    CodeEditor& ed;
    explicit BuiltinService(CodeEditor& e)
            : ed(e)
    {
    }

    bool completion(syntax::LanguageClient& client, const syntax::CompletionRequest& request) override
    {
        syntax::Reply reply;
        reply.kind = syntax::ReplyKind::Completion;
        reply.id = request.id;
        reply.version = request.version;
        if (ed.completionProvider_)
        {
            ct::Vector<CompletionItem> offered;
            ed.completionProvider_(request, offered);
            int n = 0;
            for (CompletionItem& item: offered)
            {
                // The host's items first among equals, in its order.
                if (item.sortText.empty())
                {
                    char buffer[16];
                    snprintf(buffer, sizeof buffer, "\x01%06d", n);
                    item.sortText = buffer;
                }
                ++n;
                reply.completion.items.push_back(static_cast<CompletionItem&&>(item));
            }
        }
        if (ed.builtinCompletions_) completionItems(client, request, reply.completion.items);
        client.deliver(reply);
        return true;
    }

    bool signatureHelp(syntax::LanguageClient& client, const syntax::SignatureRequest& request) override
    {
        if (ed.signatureProvider_)
        {
            String signature, doc;
            if (ed.signatureProvider_(request.callee, signature, doc))
            {
                syntax::Reply reply;
                reply.kind = syntax::ReplyKind::Signature;
                reply.id = request.id;
                reply.version = request.version;
                syntax::SignatureInfo info;
                info.label = signature;
                info.doc = doc;
                syntax::signatureParameters(info);
                reply.signature.signatures.push_back(info);
                client.deliver(reply);
                return true;
            }
        }
        return syntax::WordsLanguageService::signatureHelp(client, request);
    }

    bool hover(syntax::LanguageClient& client, const syntax::HoverRequest& request) override
    {
        if (!ed.hoverProvider_) return syntax::WordsLanguageService::hover(client, request);
        HoverContext ctx;
        ctx.receiver = request.receiver;
        ctx.word = request.word;
        ctx.line = request.line;
        ctx.wordStart = request.wordStart;
        ctx.wordEnd = request.wordEnd;
        syntax::Reply reply;
        reply.kind = syntax::ReplyKind::Hover;
        reply.id = request.id;
        reply.version = request.version;
        if (!ed.hoverProvider_(ctx, reply.hover.title, reply.hover.doc) || (reply.hover.title.empty() && reply.hover.doc.empty()))
            return false;
        client.deliver(reply);
        return true;
    }

    // As Ctrl+B always did: the symbol by its whole name, then by the last part.
    bool definition(syntax::LanguageClient& client, const syntax::PositionRequest& request) override
    {
        const ct::Vector<syntax::Symbol>& list = client.outline();
        const String& word = request.word;
        int index = syntax::findSymbol(list, StringView(word.data(), word.size()));
        if (index < 0)
        {
            size_t cut = word.size();
            while (cut > 0 && identChar(word[cut - 1])) --cut;
            if (cut == 0 || cut == word.size()) return false;
            index = syntax::findSymbol(list, StringView(word.data() + cut, word.size() - cut));
            if (index < 0) return false;
        }
        const syntax::Symbol& s = list[static_cast<size_t>(index)];
        syntax::Reply reply;
        reply.kind = syntax::ReplyKind::Definition;
        reply.id = request.id;
        reply.version = request.version;
        syntax::Location loc;
        loc.range.startLine = loc.range.endLine = s.line;
        loc.range.startCol = loc.range.endCol = s.indent;
        reply.locations.push_back(loc);
        client.deliver(reply);
        return true;
    }
};

void CodeEditor::tellIndexes(int line, int removed, int inserted)
{
    symbolIndex_.linesChanged(line, removed, inserted);
    if (client_) client_->linesChanged(line, removed, inserted);
}

void CodeEditor::initLanguage()
{
    client_ = new Client(*this);
    builtin_ = new BuiltinService(*this);
}

void CodeEditor::finishLanguage()
{
    if (service_) service_->documentClosed(*client_);
    for (DiagnosticsList* view: diagViews_) view->editorGone(this);
    diagViews_.clear();
    delete builtin_;
    builtin_ = nullptr;
    delete client_;
    client_ = nullptr;
}

syntax::LanguageService& CodeEditor::service()
{
    if (service_) return *service_;
    return *builtin_;
}

void CodeEditor::setLanguageService(syntax::LanguageService* service)
{
    if (service_ == service) return;
    closeCompletion();
    if (service_) service_->documentClosed(*client_);
    service_ = service;
    notifiedVersion_ = 0;
    pendingSignature_ = pendingHover_ = pendingDefinition_ = pendingReferences_ = pendingRename_ = 0;
    sigKey_ = SigKey();
    markDirty();
}

syntax::LanguageService* CodeEditor::languageService()
{
    return &service();
}

syntax::WordsLanguageService& CodeEditor::wordsService()
{
    return *builtin_;
}

syntax::LanguageClient& CodeEditor::languageClient()
{
    return *client_;
}

bool CodeEditor::hoverActive() const
{
    return hoverProvider_ || service_ || !diagnostics_.empty();
}

void CodeEditor::deliver(syntax::Reply& r)
{
    using syntax::ReplyKind;
    auto stale = [&](unsigned& pending) -> bool
    {
        if (r.id == 0 || r.id != pending || r.version != docVersion_)
        {
            ++droppedReplies_;
            return true;
        }
        pending = 0;
        return false;
    };
    switch (r.kind)
    {
        case ReplyKind::Completion:
            if (stale(pendingCompletion_)) return;
            completionArrived(r);
            return;
        case ReplyKind::Resolve:
        {
            if (stale(pendingResolve_)) return;
            ct::Vector<CompletionItem>& items = completionModel_.items();
            if (r.index < 0 || r.index >= static_cast<int>(items.size())) return;
            CompletionItem& item = items[static_cast<size_t>(r.index)];
            item.doc = r.item.doc;
            if (!r.item.detail.empty()) item.detail = r.item.detail;
            item.resolve = false;
            for (int i = 0; i < static_cast<int>(completionItems_.size()) && i < completionModel_.size(); ++i)
                if (completionModel_.indexAt(i) == r.index)
                {
                    completionItems_[static_cast<size_t>(i)].doc = item.doc;
                    completionItems_[static_cast<size_t>(i)].detail = item.detail;
                    completionItems_[static_cast<size_t>(i)].resolve = false;
                }
            completionDocFor_ = -1;
            markDirty();
            return;
        }
        case ReplyKind::Signature:
            if (stale(pendingSignature_)) return;
            sigHelp_ = static_cast<syntax::SignatureHelp&&>(r.signature);
            if (sigHelp_.active < 0 || sigHelp_.active >= signatureCount()) sigHelp_.active = 0;
            applySignature();
            return;
        case ReplyKind::Hover:
        {
            if (stale(pendingHover_)) return;
            if (r.hover.title.empty() && r.hover.doc.empty()) return;
            if (hoverVisible_)
            {
                // After the diagnostics at the point.
                if (!hoverDoc_.empty()) hoverDoc_.push_back('\n');
                hoverDoc_.append(r.hover.title.c_str(), r.hover.title.size());
                if (!r.hover.doc.empty())
                {
                    hoverDoc_.push_back('\n');
                    hoverDoc_.append(r.hover.doc.c_str(), r.hover.doc.size());
                }
            }
            else
            {
                hoverTitle_ = r.hover.title;
                hoverDoc_ = r.hover.doc;
                hoverVisible_ = true;
                hoverScrollX_ = scrollX_;
                hoverScrollY_ = scrollY_;
            }
            markDirty();
            return;
        }
        case ReplyKind::Definition:
            if (stale(pendingDefinition_)) return;
            if (r.locations.empty()) return;
            if (definitionPeek_ && r.locations[0].file.empty())
            {
                peekLine_ = r.locations[0].range.startLine;
                peekAnchorLine_ = cursor_.line;
                peekVisible_ = true;
                markDirty();
            }
            else
                showLocation(r.locations[0]);
            return;
        case ReplyKind::References:
            if (stale(pendingReferences_)) return;
            references_ = static_cast<ct::Vector<syntax::Location>&&>(r.locations);
            referencesVisible_ = !references_.empty();
            referenceSelected_ = 0;
            referenceFirst_ = 0;
            markDirty();
            return;
        case ReplyKind::Rename:
            if (stale(pendingRename_)) return;
            applyEdits(r.edits);
            return;
        case ReplyKind::Formatting:
            if (r.version != docVersion_)
            {
                ++droppedReplies_;
                return;
            }
            applyEdits(r.edits);
            return;
        case ReplyKind::Diagnostics:
            if (r.version != docVersion_)
            {
                ++droppedReplies_;
                return;
            }
            setDiagnostics(r.diagnostics);
            return;
        case ReplyKind::Symbols:
            return;
    }
}

// ═════════════════════════════════════════════════════════════════════════════
//  Completion
// ═════════════════════════════════════════════════════════════════════════════

void CodeEditor::setAutocompleteEnabled(bool on)
{
    autocomplete_ = on;
    if (!on) closeCompletion();
}

void CodeEditor::setCompletionProvider(CompletionProvider provider)
{
    completionProvider_ = static_cast<CompletionProvider&&>(provider);
}

bool CodeEditor::completionContextAtCursor(CompletionContext& out) const
{
    if (cursor_.line < 0 || cursor_.line >= lineCount()) return false;
    const String& text = lineAt(cursor_.line);
    // The word ends at the cursor; what follows it is replaced on accept.
    const size_t end = utf8ByteOffset(text, cursor_.col);
    size_t start = end;
    while (start > 0 && identChar(text[start - 1])) --start;
    size_t after = end;
    while (after < text.size() && identChar(text[after])) ++after;
    out.line = cursor_.line;
    out.prefix = String(text.c_str() + start, end - start);
    // The identifier is ASCII: its column differs from its byte only by what
    // precedes it on the line.
    out.wordStart = ig::detail::countLetters(text.c_str(), start);
    out.wordEnd = cursor_.col;
    out.wordAfter = cursor_.col + static_cast<int>(after - end);
    out.receiver.clear();
    if (start > 0 && text[start - 1] == '.')
    {
        // The dotted name before the dot: "self.display" in "self.display.te".
        size_t r = start - 1;
        while (r > 0 && (identChar(text[r - 1]) || text[r - 1] == '.')) --r;
        out.receiver = String(text.c_str() + r, start - 1 - r);
        // After a call, an index or a text ("f().", "a[0].", "\"x\".") there is no name: the receiver is that character,
        // and a service that can type the expression reads it from the line.
        if (out.receiver.empty() && r > 0 && strchr(")]\"!?", text[r - 1])) out.receiver.push_back(text[r - 1]);
        if (out.receiver.empty()) return false;
    }
    return true;
}

void CodeEditor::updateCompletion(bool requested)
{
    startCompletion(requested, "");
}

void CodeEditor::requestCompletion()
{
    startCompletion(true, "");
}

// Not in a string or a comment, where words are only words. The file names of #include "..." are the exception.
bool CodeEditor::completesAt(int line, int col) const
{
    if (!inStringOrComment(line, col)) return true;
    const String& text = lineAt(line);
    const size_t first = text.find_first_not_of(" \t");
    return first != String::npos && text[first] == '#';
}

void CodeEditor::startCompletion(bool requested, const char* trigger)
{
    completionDueAt_ = -1.0;
    CompletionContext ctx;
    if (!autocomplete_ || readOnly_ || !client_ || !completionContextAtCursor(ctx) || !completesAt(ctx.line, ctx.wordStart))
    {
        closeCompletion();
        return;
    }
    const bool keepRequested = (completionVisible_ || pendingCompletion_) && completionContext_.requested;
    ctx.requested = requested || keepRequested || trigger[0] != '\0';
    strncpy(ctx.trigger, trigger, sizeof ctx.trigger - 1);
    ctx.trigger[sizeof ctx.trigger - 1] = '\0';
    // Unasked, a popup needs a couple of letters, or a dot before them.
    if (!ctx.requested && static_cast<int>(ctx.prefix.size()) < completionMinLetters_ && ctx.receiver.empty())
    {
        closeCompletion();
        return;
    }
    syntax::LanguageService& svc = service();
    if (pendingCompletion_) svc.cancel(pendingCompletion_);
    ctx.id = nextRequest_++;
    ctx.version = docVersion_;
    pendingCompletion_ = ctx.id;
    const bool wasShown = completionVisible_;
    completionContext_ = ctx;
    completionRequestPrefix_ = ctx.prefix;
    if (!svc.completion(*client_, ctx))
    {
        if (pendingCompletion_ == ctx.id) pendingCompletion_ = 0;
        closeCompletion();
        return;
    }
    // A late answer: what is shown keeps filtering meanwhile.
    if (pendingCompletion_ == ctx.id && wasShown) refilterCompletion();
}

void CodeEditor::completionArrived(syntax::Reply& reply)
{
    completionModel_.setItems(reply.completion.items, reply.completion.isIncomplete);
    refilterCompletion();
}

void CodeEditor::refilterCompletion()
{
    CompletionContext ctx;
    if (!completionContextAtCursor(ctx) || ctx.line != completionContext_.line || ctx.wordStart != completionContext_.wordStart)
    {
        closeCompletion();
        return;
    }
    completionContext_.prefix = ctx.prefix;
    completionContext_.wordEnd = ctx.wordEnd;
    completionContext_.wordAfter = ctx.wordAfter;
    const bool wasVisible = completionVisible_;
    String keepLabel;
    if (wasVisible && completionSelected_ >= 0 && completionSelected_ < static_cast<int>(completionItems_.size()))
        keepLabel = completionItems_[static_cast<size_t>(completionSelected_)].text;
    completionModel_.filter(StringView(ctx.prefix.c_str(), ctx.prefix.size()));
    completionItems_.clear();
    completionMasks_.clear();
    ct::Vector<int> shownIndex;
    for (int i = 0; i < completionModel_.size() && static_cast<int>(completionItems_.size()) < kShownMax; ++i)
    {
        const CompletionItem& item = completionModel_.at(i);
        // A word typed out in full needs no popup; a snippet still expands.
        if (item.text == ctx.prefix && item.kind != CompletionKind::Snippet && !item.hasRange) continue;
        completionItems_.push_back(item);
        completionMasks_.push_back(completionModel_.matchedAt(i));
    }
    if (completionItems_.empty())
    {
        if (pendingCompletion_)
        {
            completionVisible_ = false;
            markDirty();
        }
        else
            closeCompletion();
        return;
    }
    int keep = 0;
    if (!keepLabel.empty())
        for (size_t i = 0; i < completionItems_.size(); ++i)
            if (completionItems_[i].text == keepLabel)
            {
                keep = static_cast<int>(i);
                break;
            }
    completionSelected_ = keep;
    if (!wasVisible) completionNavigated_ = false;
    completionVisible_ = true;
    completionDocFor_ = -1;
    scrollCompletionToSelected();
    resolveSelected();
    markDirty();
}

void CodeEditor::closeCompletion()
{
    completionDueAt_ = -1.0;
    if (pendingCompletion_)
    {
        service().cancel(pendingCompletion_);
        pendingCompletion_ = 0;
    }
    if (pendingResolve_)
    {
        service().cancel(pendingResolve_);
        pendingResolve_ = 0;
    }
    completionModel_.clear();
    if (!completionVisible_) return;
    completionVisible_ = false;
    completionNavigated_ = false;
    completionItems_.clear();
    completionMasks_.clear();
    completionSelected_ = 0;
    completionFirstShown_ = 0;
    completionDocFor_ = -1;
    markDirty();
}

void CodeEditor::selectCompletion(int index)
{
    if (!completionVisible_ || completionItems_.empty()) return;
    const int count = static_cast<int>(completionItems_.size());
    completionSelected_ = imax(0, imin(count - 1, index));
    completionNavigated_ = true;
    scrollCompletionToSelected();
    resolveSelected();
    markDirty();
}

unsigned long long CodeEditor::completionMatched(int index) const
{
    return index >= 0 && index < static_cast<int>(completionMasks_.size()) ? completionMasks_[static_cast<size_t>(index)] : 0;
}

void CodeEditor::scrollCompletionToSelected()
{
    if (completionSelected_ < completionFirstShown_) completionFirstShown_ = completionSelected_;
    if (completionSelected_ >= completionFirstShown_ + kRows) completionFirstShown_ = completionSelected_ - kRows + 1;
    const int count = static_cast<int>(completionItems_.size());
    if (completionFirstShown_ > count - kRows) completionFirstShown_ = imax(0, count - kRows);
}

// The documentation of the selected item, asked when it is selected.
void CodeEditor::resolveSelected()
{
    if (!completionVisible_ || completionSelected_ < 0 || completionSelected_ >= static_cast<int>(completionItems_.size())) return;
    const CompletionItem& item = completionItems_[static_cast<size_t>(completionSelected_)];
    if (!item.resolve) return;
    if (pendingResolve_) service().cancel(pendingResolve_);
    // The index in the list as the service gave it.
    int index = -1;
    for (int i = 0; i < completionModel_.size(); ++i)
        if (completionModel_.at(i).text == item.text)
        {
            index = completionModel_.indexAt(i);
            break;
        }
    if (index < 0) return;
    pendingResolve_ = nextRequest_++;
    if (!service().resolve(*client_, pendingResolve_, item, index)) pendingResolve_ = 0;
}

void CodeEditor::typeText(const char* text)
{
    // A KeyEvent carries at most 31 bytes: a longer insertion goes in pieces,
    // each through the editor's own input path (undo, extra cursors).
    const size_t n = strlen(text);
    size_t at = 0;
    while (at < n)
    {
        KeyEvent e;
        const size_t chunk = n - at < sizeof(e.text) - 1 ? n - at : sizeof(e.text) - 1;
        memcpy(e.text, text + at, chunk);
        e.text[chunk] = '\0';
        handleTextInput(e);
        at += chunk;
    }
}

bool CodeEditor::acceptCompletion()
{
    if (!completionVisible_ || completionSelected_ < 0 || completionSelected_ >= static_cast<int>(completionItems_.size()))
        return false;
    const CompletionItem item = completionItems_[static_cast<size_t>(completionSelected_)];
    const CompletionContext ctx = completionContext_;
    closeCompletion();
    completionModel_.noteAccepted(StringView(item.text.c_str(), item.text.size()));
    const String& insert = item.insertText.empty() ? item.text : item.insertText;
    // With extra cursors a plain item replaces the word before every cursor.
    if (!extraCursors_.empty() && !item.snippet && !item.hasRange && item.additionalEdits.empty())
    {
        auto wordStart = [&](TextPos p) -> TextPos
        {
            const String& text = lineAt(p.line);
            size_t at = utf8ByteOffset(text, p.col);
            while (at > 0 && identChar(text[at - 1])) --at;
            return posOf(p.line, utf8Length(String(text.c_str(), at)));
        };
        selAnchor_ = wordStart(cursor_);
        for (CursorState& c: extraCursors_) c.anchor = wordStart(c.pos);
        typeText(insert.c_str());
        markDirty();
        return true;
    }
    TextPos start = posOf(ctx.line, ctx.wordStart);
    TextPos end = posOf(ctx.line, ctx.wordAfter);
    if (item.hasRange)
    {
        start = posOf(item.range.startLine, item.range.startCol);
        end = posOf(item.range.endLine, item.range.endCol);
    }
    const bool own = undoGroup_ == 0;
    if (own) beginUndoGroup();
    // The additional edits from the bottom up; the ones above move the main range.
    if (!item.additionalEdits.empty())
    {
        ct::Vector<syntax::TextEditOp> edits = item.additionalEdits;
        ct::sort(edits.begin(), edits.end(), [](const syntax::TextEditOp& a, const syntax::TextEditOp& b)
                {
                    if (a.range.startLine != b.range.startLine) return a.range.startLine > b.range.startLine;
                    return a.range.startCol > b.range.startCol;
                });
        int shift = 0;
        for (const syntax::TextEditOp& op: edits)
        {
            const TextPos s = posOf(op.range.startLine, op.range.startCol);
            const TextPos e = posOf(op.range.endLine, op.range.endCol);
            replaceRange(s, e, op.text);
            if (e <= start) shift += newlines(op.text) - (e.line - s.line);
        }
        start.line += shift;
        end.line += shift;
    }
    // A choice of a snippet field: the fields follow the replacement.
    const bool inField = snippetActive() && !item.snippet && item.additionalEdits.empty() && start.line == end.line &&
                         !strchr(insert.c_str(), '\n');
    if (item.snippet)
        insertSnippetAt(start, end, insert);
    else
        replaceRange(start, end, insert);
    if (inField)
    {
        snippetEdited(start, end, utf8Length(insert));
        mirrorSnippetField();
    }
    if (own) endUndoGroup();
    markDirty();
    return true;
}

bool CodeEditor::completionMouse(MouseEvent& e)
{
    if (completionDocRect_.w > 0.0f && completionDocRect_.contains(e.x, e.y))
    {
        e.consumed = true;
        return true;
    }
    if (!completionRect_.contains(e.x, e.y) || completionRowHeight_ <= 0.0f) return false;
    const int row = static_cast<int>((e.y - completionRect_.y - 4.0f) / completionRowHeight_);
    const int index = completionFirstShown_ + row;
    if (index >= 0 && index < static_cast<int>(completionItems_.size()))
    {
        completionSelected_ = index;
        acceptCompletion();
    }
    e.consumed = true;
    return true;
}

void CodeEditor::onMouseScroll(MouseEvent& e)
{
    if (completionVisible_ && completionRect_.contains(e.x, e.y))
    {
        const int count = static_cast<int>(completionItems_.size());
        const int step = e.scrollY > 0.0f ? -3 : 3;
        completionFirstShown_ = imax(0, imin(imax(0, count - kRows), completionFirstShown_ + step));
        e.consumed = true;
        markDirty();
        return;
    }
    if (referencesVisible_ && referencesRect_.contains(e.x, e.y))
    {
        const int count = static_cast<int>(references_.size());
        referenceFirst_ = imax(0, imin(imax(0, count - kRows), referenceFirst_ + (e.scrollY > 0.0f ? -3 : 3)));
        e.consumed = true;
        markDirty();
        return;
    }
    dismissHover();
    TextEdit::onMouseScroll(e);
}

// ── The popup ────────────────────────────────────────────────────────────────

void CodeEditor::paintKindIcon(PaintContext& ctx, CompletionKind kind, float x, float y, float size, bool selected)
{
    const EditorColors& c = Theme::instance().editor;
    Color color = c.kindKeyword;
    char letter = 'w';
    switch (kind)
    {
        case CompletionKind::Function: color = c.kindFunction; letter = 'f'; break;
        case CompletionKind::Method: color = c.kindFunction; letter = 'm'; break;
        case CompletionKind::Constructor: color = c.kindFunction; letter = 'c'; break;
        case CompletionKind::Class: color = c.kindType; letter = 'C'; break;
        case CompletionKind::Struct: color = c.kindType; letter = 'S'; break;
        case CompletionKind::Interface: color = c.kindType; letter = 'I'; break;
        case CompletionKind::Enum: color = c.kindType; letter = 'E'; break;
        case CompletionKind::Type: color = c.kindType; letter = 'T'; break;
        case CompletionKind::EnumMember: color = c.kindVariable; letter = 'e'; break;
        case CompletionKind::Field: color = c.kindVariable; letter = 'f'; break;
        case CompletionKind::Property: color = c.kindVariable; letter = 'p'; break;
        case CompletionKind::Variable: color = c.kindVariable; letter = 'v'; break;
        case CompletionKind::Parameter: color = c.kindVariable; letter = 'a'; break;
        case CompletionKind::Constant: color = c.kindVariable; letter = 'K'; break;
        case CompletionKind::Keyword: color = c.kindKeyword; letter = 'k'; break;
        case CompletionKind::Namespace: color = c.kindKeyword; letter = 'N'; break;
        case CompletionKind::Module: color = c.kindKeyword; letter = 'M'; break;
        case CompletionKind::Snippet: color = c.kindSnippet; letter = 's'; break;
        case CompletionKind::File: color = c.kindSnippet; letter = 'F'; break;
        case CompletionKind::Folder: color = c.kindSnippet; letter = 'D'; break;
        default: break;
    }
    // A rounded square for the types, a circle for the callables, a square otherwise.
    // No fill under a letter on the selection: the letter is read on the selection's colour.
    ctx.fill.SetColor(Color(color.r, color.g, color.b, selected ? 0 : 60));
    ctx.line.SetColor(color);
    const bool type = color.r == c.kindType.r && color.g == c.kindType.g && color.b == c.kindType.b;
    if (kind == CompletionKind::Function || kind == CompletionKind::Method || kind == CompletionKind::Constructor)
    {
        ctx.fill.Circle(x + size * 0.5f, y + size * 0.5f, size * 0.5f, true);
        ctx.line.Circle(x + size * 0.5f, y + size * 0.5f, size * 0.5f, false);
    }
    else if (type)
    {
        ctx.fill.RoundedRectangle(x, y, size, size, 3, 4, true);
        ctx.line.RoundedRectangle(x, y, size, size, 3, 4, false);
    }
    else
    {
        ctx.fill.Rectangle(x, y, size, size, true);
        ctx.line.Rectangle(x, y, size, size, false);
    }
    // The letter in the row's text colour: it must read on the shape.
    char text[2] = { letter, 0 };
    ctx.font.SetColor(selected ? Theme::instance().selectionText : Theme::instance().textColor);
    const float w = ctx.font.GetTextWidth(text);
    ctx.font.Print(text, x + (size - w) * 0.5f, y + (size - ctx.font.GetFontSize()) * 0.5f + ctx.font.GetAscender());
}

void CodeEditor::paintCompletion(PaintContext& ctx, const Rect& abs)
{
    const float lh = lineHeight();
    if (completionItems_.empty() || lh <= 0.0f || completionContext_.line >= lineCount()) return;
    const Theme& t = Theme::instance();
    WidgetApp& app = WidgetApp::instance();
    // The room: the editor inside the window.
    Rect room = abs;
    if (app.width() > 0 && app.height() > 0)
    {
        const float rx = fmaxf(abs.x, 0.0f), ry = fmaxf(abs.y, 0.0f);
        const float rr = fminf(abs.x + abs.w, static_cast<float>(app.width()));
        const float rb = fminf(abs.y + abs.h, static_cast<float>(app.height()));
        room = { rx, ry, fmaxf(0.0f, rr - rx), fmaxf(0.0f, rb - ry) };
    }
    const int count = static_cast<int>(completionItems_.size());
    const int shown = imin(kRows, count - completionFirstShown_);
    const float icon = fminf(lh - 4.0f, 16.0f);
    // Width fitted to the items in sight, up to the theme's maximum.
    float width = 0.0f;
    for (int i = 0; i < shown; ++i)
    {
        const CompletionItem& item = completionItems_[static_cast<size_t>(completionFirstShown_ + i)];
        const float detail = item.detail.empty() ? 0.0f : ctx.font.GetTextWidth(item.detail.c_str()) + 24.0f;
        width = fmaxf(width, ctx.font.GetTextWidth(item.text.c_str()) + detail);
    }
    const float bar = count > kRows ? 6.0f : 0.0f;
    width = fminf(fminf(room.w - 8.0f, t.editor.completionMaxWidth * fontScale_), fmaxf(160.0f, width + icon + 28.0f + bar));
    const float height = shown * lh + 8.0f;
    const String& text = lineAt(completionContext_.line);
    const float lineY = abs.y + t.textEditPadding + logicalToVisualRow(completionContext_.line) * lh - scrollY_;
    float x = abs.x + gutterW_ + t.textEditPadding + colToPixelX(completionContext_.line, completionContext_.wordStart) - scrollX_ - icon - 12.0f;
    (void)text;
    x = fmaxf(room.x, fminf(x, room.x + room.w - width));
    float y = lineY + lh + 2.0f;
    // Above the line when there is no room below.
    if (y + height > room.y + room.h && lineY - height - 2.0f >= room.y) y = lineY - height - 2.0f;
    completionRect_ = { x, y, width, height };
    completionRowHeight_ = lh;

    ctx.pushClip(room);
    ctx.fill.SetColor(t.menuBg);
    ctx.fill.RoundedRectangle(x, y, width, height, 4, 6, true);
    ctx.line.SetColor(t.borderColor);
    ctx.line.RoundedRectangle(x, y, width, height, 4, 6, false);
    const float textOffset = (lh - ctx.font.GetFontSize()) * 0.5f + ctx.font.GetAscender();
    for (int i = 0; i < shown; ++i)
    {
        const int index = completionFirstShown_ + i;
        const CompletionItem& item = completionItems_[static_cast<size_t>(index)];
        const float rowY = y + 4.0f + i * lh;
        const bool selected = index == completionSelected_;
        if (selected)
        {
            ctx.fill.SetColor(t.selectionColor);
            ctx.fill.Rectangle(x + 2.0f, rowY, width - 4.0f - bar, lh, true);
        }
        paintKindIcon(ctx, item.kind, x + 6.0f, rowY + (lh - icon) * 0.5f, icon, selected);
        const float tx = x + icon + 12.0f;
        const Color textColor = selected ? t.selectionText : t.textColor;
        ctx.font.SetColor(textColor);
        ctx.font.Print(item.text.c_str(), tx, rowY + textOffset);
        // The matched letters bold: drawn again a little to the right.
        const unsigned long long mask = completionMatched(index);
        if (mask)
        {
            ctx.font.SetColor(textColor);
            for (size_t b = 0; b < item.text.size() && b < 64; ++b)
            {
                if (!(mask & (1ull << b))) continue;
                paintScratch_.assign(item.text.c_str(), b);
                const float bx = tx + ctx.font.GetTextWidth(paintScratch_.c_str());
                paintScratch_.assign(item.text.c_str() + b, 1);
                ctx.font.Print(paintScratch_.c_str(), bx + 0.6f, rowY + textOffset);
                ctx.font.Print(paintScratch_.c_str(), bx, rowY + textOffset);
            }
        }
        if (!item.detail.empty())
        {
            ctx.font.SetColor(selected ? t.selectionText : t.textDisabled);
            const float dw = ctx.font.GetTextWidth(item.detail.c_str());
            const float left = tx + ctx.font.GetTextWidth(item.text.c_str()) + 16.0f;
            const float right = x + width - 8.0f - bar;
            if (right - dw >= left) ctx.font.Print(item.detail.c_str(), right - dw, rowY + textOffset);
            else if (right > left)
                ctx.printElided({ left, rowY, right - left, lh }, item.detail, rowY + textOffset, ctx.font.GetAscender());
        }
    }
    if (bar > 0.0f)
    {
        const float trackH = height - 8.0f;
        const float thumbH = fmaxf(12.0f, trackH * kRows / count);
        const float thumbY = y + 4.0f + (trackH - thumbH) * completionFirstShown_ / imax(1, count - kRows);
        ctx.fill.SetColor(t.scrollbarThumb);
        ctx.fill.RoundedRectangle(x + width - bar - 2.0f, thumbY, bar, thumbH, 3, 4, true);
    }
    ctx.popClip();

    // The documentation of the selected item, at the side.
    const CompletionItem& sel = completionItems_[static_cast<size_t>(completionSelected_)];
    completionDocRect_ = {};
    if (sel.doc.empty()) return;
    const float maxW = t.editor.docMaxWidth * fontScale_;
    const float rightRoom = room.x + room.w - (x + width + 4.0f);
    const float leftRoom = x - 4.0f - room.x;
    if (rightRoom >= 160.0f || rightRoom >= leftRoom)
        paintDocPanel(ctx, room, x + width + 4.0f, y, fminf(maxW, rightRoom), false);
    else
        paintDocPanel(ctx, room, x - 4.0f, y, fminf(maxW, leftRoom), true);
}

void CodeEditor::paintDocPanel(PaintContext& ctx, const Rect& room, float x, float y, float maxW, bool leftSide)
{
    if (maxW < 60.0f) return;
    const Theme& t = Theme::instance();
    const float lh = lineHeight();
    const CompletionItem& sel = completionItems_[static_cast<size_t>(completionSelected_)];
    // Wrapped once per selection (and width): an idle frame allocates nothing.
    if (completionDocFor_ != completionSelected_ || completionDocWidth_ != maxW)
    {
        completionDocFor_ = completionSelected_;
        completionDocWidth_ = maxW;
        ct::Vector<syntax::DocLine> raw;
        syntax::splitDoc(StringView(sel.doc.c_str(), sel.doc.size()), raw);
        completionDoc_.clear();
        const float room = maxW - 16.0f;
        for (const syntax::DocLine& d: raw)
        {
            if (d.code || d.text.empty())
            {
                completionDoc_.push_back(d);
                continue;
            }
            // Greedy wrap at spaces.
            String row;
            size_t pos = 0;
            const String& s = d.text;
            while (pos < s.size())
            {
                while (pos < s.size() && s[pos] == ' ') ++pos;
                size_t end = pos;
                while (end < s.size() && s[end] != ' ') ++end;
                if (end == pos) break;
                String joined = row;
                if (!joined.empty()) joined.push_back(' ');
                joined.append(s.c_str() + pos, end - pos);
                if (!row.empty() && ctx.font.GetTextWidth(joined.c_str()) > room)
                {
                    syntax::DocLine line;
                    line.text = row;
                    completionDoc_.push_back(line);
                    row.assign(s.c_str() + pos, end - pos);
                }
                else
                    row = joined;
                pos = end;
            }
            syntax::DocLine line;
            line.text = row;
            completionDoc_.push_back(line);
        }
        if (completionDoc_.size() > 24) completionDoc_.resize(24);
    }
    float width = 0.0f;
    for (const syntax::DocLine& d: completionDoc_) width = fmaxf(width, ctx.font.GetTextWidth(d.text.c_str()));
    width = fminf(maxW, width + 16.0f);
    const float height = completionDoc_.size() * lh + 8.0f;
    if (leftSide) x -= width;
    if (y + height > room.y + room.h) y = fmaxf(room.y, room.y + room.h - height);
    completionDocRect_ = { x, y, width, height };
    ctx.pushClip(room);
    ctx.fill.SetColor(t.menuBg);
    ctx.fill.RoundedRectangle(x, y, width, height, 4, 6, true);
    ctx.line.SetColor(t.borderColor);
    ctx.line.RoundedRectangle(x, y, width, height, 4, 6, false);
    const float textOffset = (lh - ctx.font.GetFontSize()) * 0.5f + ctx.font.GetAscender();
    for (size_t i = 0; i < completionDoc_.size(); ++i)
    {
        const syntax::DocLine& d = completionDoc_[i];
        const float rowY = y + 4.0f + i * lh;
        if (d.code)
        {
            ctx.fill.SetColor(Color(t.textColor.r, t.textColor.g, t.textColor.b, 18));
            ctx.fill.Rectangle(x + 2.0f, rowY, width - 4.0f, lh, true);
            ctx.font.SetColor(t.textColor);
            ctx.font.Print(d.text.c_str(), x + 8.0f, rowY + textOffset);
            continue;
        }
        // **bold** runs: the markers dropped, the run drawn twice.
        const char* s = d.text.c_str();
        float px = x + 8.0f;
        bool bold = false;
        size_t at = 0;
        const size_t n = d.text.size();
        while (at <= n)
        {
            size_t next = at;
            while (next < n && !(s[next] == '*' && next + 1 < n && s[next + 1] == '*')) ++next;
            if (next > at)
            {
                paintScratch_.assign(s + at, next - at);
                ctx.font.SetColor(bold ? t.textColor : t.textDisabled);
                ctx.font.Print(paintScratch_.c_str(), px, rowY + textOffset);
                if (bold) ctx.font.Print(paintScratch_.c_str(), px + 0.6f, rowY + textOffset);
                px += ctx.font.GetTextWidth(paintScratch_.c_str());
            }
            if (next >= n) break;
            bold = !bold;
            at = next + 2;
        }
    }
    ctx.popClip();
}

// ═════════════════════════════════════════════════════════════════════════════
//  Snippets
// ═════════════════════════════════════════════════════════════════════════════

bool CodeEditor::insertSnippet(const String& body)
{
    const TextPos start = hasSelection() ? selectionStart() : cursor_;
    const TextPos end = hasSelection() ? selectionEnd() : cursor_;
    return insertSnippetAt(start, end, body);
}

bool CodeEditor::insertSnippetAt(TextPos start, TextPos end, const String& body)
{
    if (readOnly_) return false;
    endSnippet();
    syntax::Snippet sn;
    syntax::parseSnippet(StringView(body.c_str(), body.size()), sn);
    clampPos(start);
    clampPos(end);
    if (end < start)
    {
        const TextPos s = start;
        start = end;
        end = s;
    }
    // Every new line starts with the indentation of the first one.
    const String indent = getLineIndent(start.line);
    String text;
    ct::Vector<int> mapped; // the byte in text of each byte of sn.text, and of its end
    mapped.reserve(sn.text.size() + 1);
    for (size_t i = 0; i < sn.text.size(); ++i)
    {
        mapped.push_back(static_cast<int>(text.size()));
        text.push_back(sn.text[i]);
        if (sn.text[i] == '\n') text.append(indent.c_str(), indent.size());
    }
    mapped.push_back(static_cast<int>(text.size()));
    const bool own = undoGroup_ == 0;
    if (own) beginUndoGroup();
    replaceRange(start, end, text);
    if (own) endUndoGroup();
    const TextPos after = cursor_;
    auto at = [&](int byte) -> TextPos
    {
        // mapped already puts a stop right after a newline after the indentation.
        const int b = mapped[static_cast<size_t>(byte)];
        return advance(start, String(text.c_str(), static_cast<size_t>(b)));
    };
    ct::Vector<SnippetField> fields;
    bool hasEnd = false;
    for (const syntax::SnippetStop& stop: sn.stops)
    {
        SnippetField f;
        f.number = stop.number;
        f.start = at(stop.start);
        f.end = at(stop.end);
        f.choices = stop.choices;
        if (stop.number == 0) hasEnd = true;
        fields.push_back(f);
    }
    if (fields.empty() || (fields.size() == 1 && hasEnd))
    {
        if (hasEnd) setCursorPos(fields[0].start);
        else setCursorPos(after);
        markDirty();
        return true;
    }
    if (!hasEnd)
    {
        SnippetField f;
        f.start = f.end = after;
        fields.push_back(f);
    }
    // In order of their numbers, $0 last; the order of appearance among equals.
    ct::Vector<int> idx;
    for (size_t i = 0; i < fields.size(); ++i) idx.push_back(static_cast<int>(i));
    ct::sort(idx.begin(), idx.end(), [&](int a, int b)
            {
                const int na = fields[static_cast<size_t>(a)].number == 0 ? 1 << 30 : fields[static_cast<size_t>(a)].number;
                const int nb = fields[static_cast<size_t>(b)].number == 0 ? 1 << 30 : fields[static_cast<size_t>(b)].number;
                if (na != nb) return na < nb;
                return a < b;
            });
    snippetFields_.clear();
    for (int i: idx) snippetFields_.push_back(fields[static_cast<size_t>(i)]);
    snippetVersion_ = docVersion_;
    selectSnippetField(0);
    return true;
}

void CodeEditor::dropStaleSnippet()
{
    if (snippetActive() && snippetVersion_ != docVersion_) endSnippet();
}

void CodeEditor::endSnippet()
{
    if (snippetFields_.empty()) return;
    snippetFields_.clear();
    snippetActive_ = -1;
    markDirty();
}

int CodeEditor::snippetFieldNumber() const
{
    return snippetActive_ >= 0 && snippetActive_ < snippetFieldCount() ? snippetFields_[static_cast<size_t>(snippetActive_)].number : -1;
}

bool CodeEditor::snippetFieldRange(int index, TextPos& start, TextPos& end) const
{
    if (index < 0 || index >= snippetFieldCount()) return false;
    start = snippetFields_[static_cast<size_t>(index)].start;
    end = snippetFields_[static_cast<size_t>(index)].end;
    return true;
}

void CodeEditor::selectSnippetField(int index)
{
    if (index < 0 || index >= snippetFieldCount()) return;
    // A number seen before is the same field: the first one is where it is edited.
    const SnippetField f = snippetFields_[static_cast<size_t>(index)];
    if (f.number == 0)
    {
        setCursorPos(f.start);
        endSnippet();
        return;
    }
    snippetActive_ = index;
    snippetEditing_ = false;
    setSelection(f.start, f.end);
    ensureCursorVisible();
    if (!f.choices.empty())
    {
        // The choices in the popup; accepting one replaces the field.
        ct::Vector<CompletionItem> items;
        for (const String& choice: f.choices)
        {
            CompletionItem item;
            item.text = choice;
            item.kind = CompletionKind::EnumMember;
            item.hasRange = true;
            item.range.startLine = f.start.line;
            item.range.startCol = f.start.col;
            item.range.endLine = f.end.line;
            item.range.endCol = f.end.col;
            item.sortText = String(1, static_cast<char>('A' + static_cast<int>(items.size())));
            items.push_back(item);
        }
        closeCompletion();
        completionModel_.setItems(items, false);
        completionModel_.filter(StringView());
        completionItems_.clear();
        completionMasks_.clear();
        for (int i = 0; i < completionModel_.size(); ++i)
        {
            completionItems_.push_back(completionModel_.at(i));
            completionMasks_.push_back(0);
        }
        completionContext_ = CompletionContext();
        completionContext_.line = f.start.line;
        completionContext_.wordStart = f.start.col;
        completionContext_.wordEnd = completionContext_.wordAfter = f.end.col;
        completionContext_.requested = true;
        completionSelected_ = 0;
        completionFirstShown_ = 0;
        completionVisible_ = true;
    }
    markDirty();
}

bool CodeEditor::nextSnippetField()
{
    dropStaleSnippet();
    if (!snippetActive()) return false;
    const int number = snippetFieldNumber();
    // The next field with another number.
    for (int i = snippetActive_ + 1; i < snippetFieldCount(); ++i)
        if (snippetFields_[static_cast<size_t>(i)].number != number)
        {
            bool seen = false;
            for (int j = 0; j < i; ++j)
                if (snippetFields_[static_cast<size_t>(j)].number == snippetFields_[static_cast<size_t>(i)].number) seen = true;
            if (seen) continue;
            selectSnippetField(i);
            return true;
        }
    endSnippet();
    return true;
}

bool CodeEditor::previousSnippetField()
{
    dropStaleSnippet();
    if (!snippetActive()) return false;
    const int number = snippetFieldNumber();
    for (int i = snippetActive_ - 1; i >= 0; --i)
        if (snippetFields_[static_cast<size_t>(i)].number != number)
        {
            // The first field of that number.
            int first = i;
            for (int j = 0; j < i; ++j)
                if (snippetFields_[static_cast<size_t>(j)].number == snippetFields_[static_cast<size_t>(i)].number)
                {
                    first = j;
                    break;
                }
            selectSnippetField(first);
            return true;
        }
    return true;
}

bool CodeEditor::snippetContains(TextPos p) const
{
    if (snippetFields_.empty()) return false;
    TextPos lo = snippetFields_[0].start, hi = snippetFields_[0].end;
    for (const SnippetField& f: snippetFields_)
    {
        if (f.start < lo) lo = f.start;
        if (f.end > hi) hi = f.end;
    }
    return p >= lo && p <= hi;
}

void CodeEditor::snippetEdited(TextPos a, TextPos b, int inserted)
{
    if (snippetActive_ < 0) return;
    // A placeholder inside the one being typed over goes with its text.
    if (!snippetEditing_)
    {
        snippetEditing_ = true;
        const SnippetField active = snippetFields_[static_cast<size_t>(snippetActive_)];
        if (active.start < active.end)
            for (int i = snippetFieldCount() - 1; i >= 0; --i)
            {
                const SnippetField& f = snippetFields_[static_cast<size_t>(i)];
                if (i == snippetActive_ || f.number == active.number || f.number == 0) continue;
                if (f.start >= active.start && f.end <= active.end && (f.start > active.start || f.end < active.end || f.start == f.end))
                {
                    snippetFields_.erase(snippetFields_.begin() + i);
                    if (i < snippetActive_) --snippetActive_;
                }
            }
    }
    const int line = a.line;
    const int delta = inserted - (b.col - a.col);
    for (int i = 0; i < snippetFieldCount(); ++i)
    {
        SnippetField& f = snippetFields_[static_cast<size_t>(i)];
        const bool active = i == snippetActive_;
        TextPos& s = f.start;
        if (s.line == line && s.col >= a.col && !(active && s.col <= a.col))
        {
            if (s.col >= b.col && !(active && s.col == a.col)) s.col += delta;
            else s.col = a.col;
        }
        TextPos& e = f.end;
        if (e.line == line && e.col >= a.col && !(e.col == a.col && !active && a.col != b.col) && !(e.col == a.col && !active && f.start.col < a.col))
        {
            if (e.col >= b.col) e.col += delta;
            else e.col = active ? a.col + inserted : a.col;
        }
    }
    snippetVersion_ = docVersion_;
}

void CodeEditor::mirrorSnippetField()
{
    if (snippetActive_ < 0) return;
    const SnippetField active = snippetFields_[static_cast<size_t>(snippetActive_)];
    if (active.start.line != active.end.line) return;
    const String value = utf8Substr(lineAt(active.start.line), active.start.col, active.end.col);
    TextPos cur = cursor_, anchor = selAnchor_;
    const int keep = snippetActive_;
    for (int i = 0; i < snippetFieldCount(); ++i)
    {
        if (i == keep || snippetFields_[static_cast<size_t>(i)].number != active.number) continue;
        const SnippetField f = snippetFields_[static_cast<size_t>(i)];
        if (f.start.line != f.end.line) continue;
        if (utf8Substr(lineAt(f.start.line), f.start.col, f.end.col) == value) continue;
        replaceRange(f.start, f.end, value);
        // The fields and the cursor move as for an edit of field i.
        snippetActive_ = i;
        const int delta = utf8Length(value) - (f.end.col - f.start.col);
        snippetEdited(f.start, f.end, utf8Length(value));
        if (cur.line == f.start.line && cur.col >= f.end.col) cur.col += delta;
        if (anchor.line == f.start.line && anchor.col >= f.end.col) anchor.col += delta;
        snippetActive_ = keep;
    }
    cursor_ = cur;
    selAnchor_ = anchor;
    clampPos(cursor_);
    clampPos(selAnchor_);
}

String CodeEditor::expandSnippetText(const String& text, int line) const
{
    const String indent = getLineIndent(line);
    String out;
    for (size_t i = 0; i < text.size(); ++i)
    {
        out.push_back(text[i]);
        if (text[i] == '\n') out.append(indent.c_str(), indent.size());
    }
    return out;
}

// ═════════════════════════════════════════════════════════════════════════════
//  Signature help
// ═════════════════════════════════════════════════════════════════════════════

void CodeEditor::setSignatureActive(int index)
{
    const int n = signatureCount();
    if (n == 0) return;
    sigHelp_.active = ((index % n) + n) % n;
    applySignature();
}

// What is shown from the overload in force: the text, its doc, the parameter.
void CodeEditor::applySignature()
{
    const bool wasVisible = sigVisible_;
    if (sigHelp_.signatures.empty())
    {
        sigVisible_ = false;
        if (wasVisible) markDirty();
        return;
    }
    const syntax::SignatureInfo& sig = sigHelp_.signatures[static_cast<size_t>(sigHelp_.active)];
    sigText_ = sig.label;
    sigDoc_ = sig.doc;
    if (sigHelp_.activeParameter >= 0) sigParam_ = sigHelp_.activeParameter;
    // A named argument picks its parameter by name.
    if (!sigNamed_.empty())
        for (size_t i = 0; i < sig.parameters.size(); ++i)
            if (sig.parameters[i].name == sigNamed_) sigParam_ = static_cast<int>(i);
    sigVisible_ = true;
    markDirty();
}

void CodeEditor::updateSignature()
{
    String callee;
    int openCol = 0, parameter = 0;
    const bool wasVisible = sigVisible_;
    if (!callAtCursor(callee, openCol, parameter))
    {
        sigVisible_ = false;
        sigHelp_ = syntax::SignatureHelp();
        if (pendingSignature_) service().cancel(pendingSignature_);
        pendingSignature_ = 0;
        if (wasVisible) markDirty();
        return;
    }
    if (sigDismissed_ && sigDismissedLine_ == cursor_.line && sigDismissedCol_ == openCol)
    {
        sigVisible_ = false; // dismissed for this very call: it stays away
        if (wasVisible) markDirty();
        return;
    }
    sigDismissed_ = false;
    // The argument being typed: "name:" in C# names its parameter.
    sigNamed_.clear();
    {
        const String& line = lineAt(cursor_.line);
        const size_t end = utf8ByteOffset(line, cursor_.col);
        size_t s = end;
        int depth = 0;
        while (s > static_cast<size_t>(openCol) + 1)
        {
            const char c = line[s - 1];
            if (c == ')' || c == ']') ++depth;
            else if ((c == '(' || c == '[') && depth > 0) --depth;
            else if (c == ',' && depth == 0) break;
            --s;
        }
        while (s < end && (line[s] == ' ' || line[s] == '\t')) ++s;
        size_t e = s;
        while (e < end && identChar(line[e])) ++e;
        size_t k = e;
        while (k < end && line[k] == ' ') ++k;
        if (e > s && k < end && line[k] == ':' && (k + 1 >= line.size() || line[k + 1] != ':'))
            sigNamed_.assign(line.c_str() + s, e - s);
    }
    const bool sameCall = sigLine_ == cursor_.line && sigOpenCol_ == openCol && sigCallee_ == callee && !sigHelp_.signatures.empty();
    sigCallee_ = callee;
    sigParam_ = parameter;
    sigOpenCol_ = openCol;
    sigLine_ = cursor_.line;
    if (sameCall)
    {
        // The same call: the parameter moved, the overloads are what they were.
        sigHelp_.activeParameter = -1;
        applySignature();
        return;
    }
    sigVisible_ = false;
    sigHelp_ = syntax::SignatureHelp();
    if (pendingSignature_) service().cancel(pendingSignature_);
    syntax::SignatureRequest request;
    request.id = pendingSignature_ = nextRequest_++;
    request.version = docVersion_;
    request.line = cursor_.line;
    request.col = cursor_.col;
    request.callee = callee;
    request.parameter = parameter;
    request.namedArgument = sigNamed_;
    if (!service().signatureHelp(*client_, request) && pendingSignature_ == request.id) pendingSignature_ = 0;
    if (wasVisible != sigVisible_) markDirty();
}

// ═════════════════════════════════════════════════════════════════════════════
//  Diagnostics
// ═════════════════════════════════════════════════════════════════════════════

void CodeEditor::setDiagnostics(const ct::Vector<Diagnostic>& list)
{
    diagnostics_ = list;
    sortDiagnostics();
    diagMarksStale_ = true;
    for (DiagnosticsList* view: diagViews_) view->markDirty();
    diagnosticsChanged.emit();
    markDirty();
}

void CodeEditor::clearDiagnostics()
{
    setDiagnostics(ct::Vector<Diagnostic>());
}

void CodeEditor::sortDiagnostics()
{
    ct::sort(diagnostics_.begin(), diagnostics_.end(), [](const Diagnostic& a, const Diagnostic& b)
            {
                if (a.range.startLine != b.range.startLine) return a.range.startLine < b.range.startLine;
                if (a.range.startCol != b.range.startCol) return a.range.startCol < b.range.startCol;
                return severityRank(a.severity) < severityRank(b.severity);
            });
    diagMaxSpan_ = 0;
    for (const Diagnostic& d: diagnostics_) diagMaxSpan_ = imax(diagMaxSpan_, d.range.endLine - d.range.startLine);
}

int CodeEditor::firstDiagnosticFrom(int line) const
{
    const int target = line - diagMaxSpan_;
    int lo = 0, hi = static_cast<int>(diagnostics_.size());
    while (lo < hi)
    {
        const int mid = (lo + hi) / 2;
        if (diagnostics_[static_cast<size_t>(mid)].range.startLine < target) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

void CodeEditor::moveDiagnostics(int line, int removed, int inserted)
{
    if (diagnostics_.empty()) return;
    const int delta = inserted - removed;
    auto move = [&](int& l, int& c, bool isEnd)
    {
        if (l < line) return;
        if (l >= line + removed)
        {
            l += delta;
            return;
        }
        if (l - line < inserted) return;
        // Its line went: to the last line that stands in for it.
        if (inserted > 0) l = line + inserted - 1;
        else
        {
            l = line;
            c = 0;
            (void)isEnd;
        }
    };
    const int last = lineCount() - 1;
    for (Diagnostic& d: diagnostics_)
    {
        move(d.range.startLine, d.range.startCol, false);
        move(d.range.endLine, d.range.endCol, true);
        // Never past the end of the text.
        auto clamp = [&](int& l, int& c)
        {
            if (l > last)
            {
                l = last;
                c = lineColCount(last);
            }
            if (l < 0) l = 0;
            c = imax(0, imin(c, lineColCount(l)));
        };
        clamp(d.range.startLine, d.range.startCol);
        clamp(d.range.endLine, d.range.endCol);
        if (d.range.endLine < d.range.startLine || (d.range.endLine == d.range.startLine && d.range.endCol < d.range.startCol))
        {
            d.range.endLine = d.range.startLine;
            d.range.endCol = d.range.startCol;
        }
    }
    diagMaxSpan_ = 0;
    for (const Diagnostic& d: diagnostics_) diagMaxSpan_ = imax(diagMaxSpan_, d.range.endLine - d.range.startLine);
    diagMarksStale_ = true;
    for (DiagnosticsList* view: diagViews_) view->markDirty();
}

void CodeEditor::diagnosticsAt(int line, int col, ct::Vector<int>& out) const
{
    out.clear();
    for (int i = firstDiagnosticFrom(line); i < static_cast<int>(diagnostics_.size()); ++i)
    {
        const Diagnostic& d = diagnostics_[static_cast<size_t>(i)];
        if (d.range.startLine > line) break;
        const TextPos p = posOf(line, col);
        const TextPos s = posOf(d.range.startLine, d.range.startCol);
        TextPos e = posOf(d.range.endLine, d.range.endCol);
        if (e == s) e.col += 1;
        if (p >= s && p <= e) out.push_back(i);
    }
    const ct::Vector<Diagnostic>& list = diagnostics_;
    ct::sort(out.begin(), out.end(), [&](int a, int b)
            {
                return severityRank(list[static_cast<size_t>(a)].severity) < severityRank(list[static_cast<size_t>(b)].severity);
            });
}

// The box under the diagnostic: its messages, then what the service says.
bool CodeEditor::diagnosticHover(int line, int col)
{
    ct::Vector<int> at;
    diagnosticsAt(line, col, at);
    if (at.empty()) return false;
    hoverTitle_.clear();
    hoverDoc_.clear();
    for (int i: at)
    {
        const Diagnostic& d = diagnostics_[static_cast<size_t>(i)];
        String row = severityName(d.severity);
        if (!d.code.empty())
        {
            row.push_back(' ');
            row.append(d.code.c_str(), d.code.size());
        }
        row.append(": ");
        row.append(d.message.c_str(), d.message.size());
        if (!d.source.empty())
        {
            row.append(" (");
            row.append(d.source.c_str(), d.source.size());
            row.push_back(')');
        }
        if (hoverTitle_.empty()) hoverTitle_ = row;
        else
        {
            if (!hoverDoc_.empty()) hoverDoc_.push_back('\n');
            hoverDoc_.append(row.c_str(), row.size());
        }
    }
    hoverVisible_ = true;
    hoverScrollX_ = scrollX_;
    hoverScrollY_ = scrollY_;
    markDirty();
    return true;
}

bool CodeEditor::nextDiagnostic()
{
    if (diagnostics_.empty()) return false;
    int pick = 0;
    for (size_t i = 0; i < diagnostics_.size(); ++i)
    {
        const TextPos s = posOf(diagnostics_[i].range.startLine, diagnostics_[i].range.startCol);
        if (s > cursor_)
        {
            pick = static_cast<int>(i);
            break;
        }
    }
    const Diagnostic& d = diagnostics_[static_cast<size_t>(pick)];
    reveal(d.range.startLine, d.range.startCol);
    hoverContext_ = HoverContext();
    hoverContext_.line = d.range.startLine;
    hoverContext_.wordStart = d.range.startCol;
    diagnosticHover(d.range.startLine, d.range.startCol);
    return true;
}

bool CodeEditor::previousDiagnostic()
{
    if (diagnostics_.empty()) return false;
    int pick = static_cast<int>(diagnostics_.size()) - 1;
    for (int i = pick; i >= 0; --i)
    {
        const TextPos s = posOf(diagnostics_[static_cast<size_t>(i)].range.startLine, diagnostics_[static_cast<size_t>(i)].range.startCol);
        if (s < cursor_)
        {
            pick = i;
            break;
        }
    }
    const Diagnostic& d = diagnostics_[static_cast<size_t>(pick)];
    reveal(d.range.startLine, d.range.startCol);
    hoverContext_ = HoverContext();
    hoverContext_.line = d.range.startLine;
    hoverContext_.wordStart = d.range.startCol;
    diagnosticHover(d.range.startLine, d.range.startCol);
    return true;
}

void CodeEditor::paintDiagnostics(PaintContext& ctx, const Rect& abs)
{
    if (diagnostics_.empty()) return;
    const Theme& t = Theme::instance();
    const float lh = lineHeight();
    if (lh <= 0.0f) return;
    const int first = lineAtVisualRow(imax(0, static_cast<int>(scrollY_ / lh) - 1));
    int last = lineAtVisualRow(static_cast<int>((scrollY_ + abs.h) / lh) + 1);
    const int lc = lineCount();
    if (last < 0) last = lc - 1; // the text ends before the bottom of the view
    const float textX = abs.x + gutterW_ + t.textEditPadding - scrollX_;
    // The gutter icons, the most severe of each line, drawn after the text clip.
    struct Icon
    {
        int line;
        Severity severity;
    };
    Icon icons[256];
    int iconCount = 0;
    const Rect textRect = { abs.x + gutterW_, abs.y, fmaxf(0.0f, abs.w - gutterW_), abs.h };
    ctx.pushClip(textRect);
    for (int i = firstDiagnosticFrom(first); i < static_cast<int>(diagnostics_.size()); ++i)
    {
        const Diagnostic& d = diagnostics_[static_cast<size_t>(i)];
        if (d.range.startLine > last) break;
        if (d.range.endLine < first) continue;
        const Color color = severityColor(d.severity);
        for (int l = imax(d.range.startLine, first); l <= imin(d.range.endLine, last) && l < lc; ++l)
        {
            if (isLineHidden(l)) continue;
            int c0 = l == d.range.startLine ? d.range.startCol : 0;
            int c1 = l == d.range.endLine ? d.range.endCol : lineColCount(l);
            c1 = imin(c1, lineColCount(l));
            c0 = imin(c0, c1);
            // An empty range marks the character there, or a little room at the end.
            if (c0 == c1 && c1 < lineColCount(l)) ++c1;
            const float y = abs.y + t.textEditPadding + logicalToVisualRow(l) * lh - scrollY_;
            const float x0 = textX + colToPixelX(l, c0);
            float x1 = textX + colToPixelX(l, c1);
            if (x1 - x0 < 6.0f) x1 = x0 + 6.0f;
            if (d.severity == Severity::Hint)
            {
                // Faded: the background over the text, half seen through.
                Color bg = t.inputBg;
                bg.a = 140;
                ctx.fill.SetColor(bg);
                ctx.fill.Rectangle(x0, y, x1 - x0, lh, true);
                ctx.line.SetColor(color);
                for (float x = x0; x < x1; x += 4.0f) ctx.line.Line2D(x, y + lh - 1.0f, fminf(x + 1.5f, x1), y + lh - 1.0f);
                continue;
            }
            // The wavy line.
            ctx.line.SetColor(color);
            const float base = y + lh - 2.0f;
            bool up = true;
            for (float x = x0; x < x1; x += 2.0f)
            {
                const float nx = fminf(x + 2.0f, x1);
                ctx.line.Line2D(x, up ? base : base - 2.0f, nx, up ? base - 2.0f : base);
                up = !up;
            }
        }
        if (d.range.startLine >= first && d.severity != Severity::Hint)
        {
            if (iconCount > 0 && icons[iconCount - 1].line == d.range.startLine)
            {
                if (severityRank(d.severity) < severityRank(icons[iconCount - 1].severity)) icons[iconCount - 1].severity = d.severity;
            }
            else if (iconCount < 256)
                icons[iconCount++] = { d.range.startLine, d.severity };
        }
    }
    ctx.popClip();
    ctx.pushClip(abs);
    for (int i = 0; i < iconCount; ++i)
    {
        if (isLineHidden(icons[i].line)) continue;
        const float y = abs.y + t.textEditPadding + logicalToVisualRow(icons[i].line) * lh - scrollY_;
        const float s = fminf(lh * 0.5f, 8.0f);
        const float cx = abs.x + 2.0f + s * 0.5f;
        const float cy = y + lh * 0.5f;
        ctx.fill.SetColor(severityColor(icons[i].severity));
        if (icons[i].severity == Severity::Error) ctx.fill.Circle(cx, cy, s * 0.5f, true);
        else if (icons[i].severity == Severity::Warning) ctx.fill.Triangle(cx, cy - s * 0.5f, cx + s * 0.55f, cy + s * 0.45f, cx - s * 0.55f, cy + s * 0.45f, true);
        else ctx.fill.Rectangle(cx - s * 0.35f, cy - s * 0.35f, s * 0.7f, s * 0.7f, true);
    }
    ctx.popClip();
}

// Marks on the scroll bar (and the minimap's edge): one per pixel row, the most severe.
void CodeEditor::paintDiagnosticMarks(PaintContext& ctx, const Rect& abs)
{
    if (diagnostics_.empty())
    {
        diagMarks_.clear(); // the minimap paints them too
        return;
    }
    const float h = abs.h;
    if (diagMarksStale_ || diagMarksHeight_ != h || diagMarksCount_ != lineCount())
    {
        diagMarksStale_ = false;
        diagMarksHeight_ = h;
        diagMarksCount_ = lineCount();
        diagMarks_.clear();
        const int rows = imax(1, logicalToVisualRow(imax(0, lineCount() - 1)) + 1);
        int lastY = -1;
        for (const Diagnostic& d: diagnostics_)
        {
            if (d.severity == Severity::Hint) continue;
            const int line = imin(d.range.startLine, lineCount() - 1);
            const int y = static_cast<int>(h * logicalToVisualRow(imax(0, line)) / rows);
            if (y == lastY && !diagMarks_.empty())
            {
                DiagMark& m = diagMarks_[diagMarks_.size() - 1];
                if (severityRank(d.severity) < severityRank(m.severity)) m.severity = d.severity;
                continue;
            }
            lastY = y;
            DiagMark m;
            m.y = static_cast<float>(y);
            m.severity = d.severity;
            diagMarks_.push_back(m);
        }
    }
    const float x = abs.x + abs.w - barW_;
    for (const DiagMark& m: diagMarks_)
    {
        ctx.fill.SetColor(severityColor(m.severity));
        ctx.fill.Rectangle(x, abs.y + m.y, barW_, 3.0f, true);
    }
}

// ═════════════════════════════════════════════════════════════════════════════
//  Navigation and refactor
// ═════════════════════════════════════════════════════════════════════════════

bool CodeEditor::gotoDefinition()
{
    return requestDefinition(false, -1, -1);
}

bool CodeEditor::peekDefinition()
{
    return requestDefinition(true, -1, -1);
}

// At the cursor (line < 0) the word or one-line selection, as Ctrl+B always took it.
bool CodeEditor::requestDefinition(bool peek, int line, int col)
{
    syntax::PositionRequest request;
    if (line < 0)
    {
        TextPos start, end;
        request.word = wordAtCursor(start, end);
        request.line = start.line;
        request.col = cursor_.col;
        request.wordStart = start.col;
        request.wordEnd = end.col;
    }
    else
    {
        HoverContext h;
        if (!hoverContextAt(line, col, h)) return false;
        request.word = h.word;
        request.line = line;
        request.col = col;
        request.wordStart = h.wordStart;
        request.wordEnd = h.wordEnd;
    }
    if (request.word.empty()) return false;
    if (pendingDefinition_) service().cancel(pendingDefinition_);
    request.id = pendingDefinition_ = nextRequest_++;
    request.version = docVersion_;
    definitionPeek_ = peek;
    const bool answered = service().definition(*client_, request);
    if (!answered && pendingDefinition_ == request.id) pendingDefinition_ = 0;
    return answered;
}

void CodeEditor::showLocation(const syntax::Location& loc)
{
    if (!loc.file.empty())
    {
        openLocation.emit(loc);
        return;
    }
    reveal(loc.range.startLine, loc.range.startCol);
}

void CodeEditor::closePeek()
{
    if (!peekVisible_) return;
    peekVisible_ = false;
    markDirty();
}

bool CodeEditor::findReferences()
{
    TextPos start, end;
    syntax::PositionRequest request;
    request.word = wordAtCursor(start, end);
    if (request.word.empty()) return false;
    request.line = start.line;
    request.col = cursor_.col;
    request.wordStart = start.col;
    request.wordEnd = end.col;
    if (pendingReferences_) service().cancel(pendingReferences_);
    request.id = pendingReferences_ = nextRequest_++;
    request.version = docVersion_;
    const bool answered = service().references(*client_, request);
    if (!answered && pendingReferences_ == request.id) pendingReferences_ = 0;
    return answered;
}

void CodeEditor::closeReferences()
{
    if (!referencesVisible_) return;
    referencesVisible_ = false;
    markDirty();
}

bool CodeEditor::startRename()
{
    if (readOnly_) return false;
    TextPos start, end;
    const String word = wordAtCursor(start, end);
    if (word.empty()) return false;
    closeCompletion();
    renameActive_ = true;
    renameWord_ = word;
    renameText_ = word;
    renameAt_ = start;
    renameAnchor_ = 0;
    renameCursor_ = word.size();
    renameRect_ = {};
    markDirty();
    return true;
}

String CodeEditor::renameSelection() const
{
    const size_t from = renameCursor_ < renameAnchor_ ? renameCursor_ : renameAnchor_;
    const size_t to = renameCursor_ < renameAnchor_ ? renameAnchor_ : renameCursor_;
    return renameText_.substr(from, to - from);
}

void CodeEditor::renameInsert(const char* text)
{
    const size_t from = renameCursor_ < renameAnchor_ ? renameCursor_ : renameAnchor_;
    const size_t to = renameCursor_ < renameAnchor_ ? renameAnchor_ : renameCursor_;
    String now = renameText_.substr(0, from);
    now.append(text);
    renameCursor_ = renameAnchor_ = now.size();
    now.append(renameText_.c_str() + to);
    renameText_ = now;
    markDirty();
}

// The field is a line of its own: a cursor, a selection and the clipboard. A name is one word, so with Ctrl a step goes to its start or its end.
void CodeEditor::renameKey(KeyEvent& e)
{
    namespace Key = ig::retained::Key;
    e.consumed = true;
    const bool selected = renameCursor_ != renameAnchor_;
    const size_t size = renameText_.size();
    switch (textclip::keyAction(e))
    {
        case textclip::Action::SelectAll:
            renameAnchor_ = 0;
            renameCursor_ = size;
            markDirty();
            return;
        case textclip::Action::Paste: renameInsert(textclip::clipboardLine().c_str()); return;
        case textclip::Action::Copy:
        case textclip::Action::Cut:
            if (!selected) return;
            WidgetApp::instance().setClipboardText(renameSelection().c_str());
            if (textclip::keyAction(e) == textclip::Action::Cut) renameInsert("");
            return;
        case textclip::Action::None: break;
    }
    const size_t back = e.ctrl ? 0 : utf8PrevOffset(renameText_, renameCursor_);
    const size_t on = e.ctrl ? size : utf8NextOffset(renameText_, renameCursor_);
    size_t to = renameCursor_;
    switch (e.key)
    {
        case Key::Escape: cancelRename(); return;
        case Key::Return:
        case Key::KPEnter:
        {
            const String name = renameText_;
            commitRename(name);
            return;
        }
        case Key::Backspace:
        case Key::Delete:
            if (!selected) renameAnchor_ = e.key == Key::Backspace ? back : on;
            renameInsert("");
            return;
        case Key::Left: to = selected && !e.shift && !e.ctrl ? (renameCursor_ < renameAnchor_ ? renameCursor_ : renameAnchor_) : back; break;
        case Key::Right: to = selected && !e.shift && !e.ctrl ? (renameCursor_ < renameAnchor_ ? renameAnchor_ : renameCursor_) : on; break;
        case Key::Home: to = 0; break;
        case Key::End: to = size; break;
        default:
            // Tab stays; undo is the editor's, not the application's.
            if (textclip::commitsFirst(e))
            {
                const String name = renameText_;
                commitRename(name);
                e.consumed = false;
                return;
            }
            e.consumed = e.key == Key::Tab || (e.ctrl && !e.alt && (e.key == Key::Z || e.key == Key::Y));
            return;
    }
    renameCursor_ = to;
    if (!e.shift) renameAnchor_ = to;
    markDirty();
}

// A click puts the cursor, with Shift it selects up to there, two clicks select the name.
void CodeEditor::renameMouse(const MouseEvent& e)
{
    if (e.button != 0) return;
    if (e.clickCount >= 2)
    {
        renameAnchor_ = 0;
        renameCursor_ = renameText_.size();
        markDirty();
        return;
    }
    if (!lastPaintFont_) return;
    const float at = e.x - renameRect_.x - 3.0f;
    float pen = 0.0f;
    size_t byte = 0;
    while (byte < renameText_.size())
    {
        int length = 1;
        const uint32_t cp = utf8Decode(renameText_.c_str() + byte, length);
        const ig::retained::FontGlyph* glyph = lastPaintFont_->findGlyph(cp);
        const float advance = glyph ? glyph->advanceX * fontScale_ : 0.0f;
        if (at < pen + advance * 0.5f) break;
        pen += advance;
        byte = utf8NextOffset(renameText_, byte);
    }
    renameCursor_ = byte;
    if (!e.shift) renameAnchor_ = byte;
    markDirty();
}

void CodeEditor::cancelRename()
{
    if (!renameActive_) return;
    renameActive_ = false;
    markDirty();
}

bool CodeEditor::commitRename(const String& newName)
{
    renameActive_ = false;
    markDirty();
    if (newName.empty() || newName == renameWord_) return false;
    syntax::RenameRequest request;
    request.word = renameWord_;
    request.newName = newName;
    request.line = renameAt_.line;
    request.col = renameAt_.col;
    if (pendingRename_) service().cancel(pendingRename_);
    request.id = pendingRename_ = nextRequest_++;
    request.version = docVersion_;
    const unsigned before = docVersion_;
    if (service().rename(*client_, request)) return docVersion_ != before || pendingRename_ != 0;
    pendingRename_ = 0;
    // No service answered: the word's occurrences in the text.
    syntax::WordsLanguageService words;
    syntax::Reply reply;
    struct Collect : syntax::LanguageClient
    {
        Client& c;
        syntax::Reply& out;
        Collect(Client& client, syntax::Reply& r)
                : c(client), out(r)
        {
        }
        int lineCount() const override { return c.lineCount(); }
        const String& lineAt(int l) const override { return c.lineAt(l); }
        unsigned version() const override { return c.version(); }
        const syntax::SyntaxHighlighter* highlighter() const override { return c.highlighter(); }
        const ct::Vector<syntax::Symbol>& outline() const override { return c.outline(); }
        void deliver(syntax::Reply& r) override { out = static_cast<syntax::Reply&&>(r); }
    } collect(*client_, reply);
    if (!words.rename(collect, request) || reply.edits.empty()) return false;
    applyEdits(reply.edits);
    return true;
}

// The edits of a rename or a format: bottom up, one undo step.
void CodeEditor::applyEdits(const ct::Vector<syntax::TextEditOp>& edits)
{
    if (edits.empty() || readOnly_) return;
    ct::Vector<syntax::TextEditOp> sorted = edits;
    ct::sort(sorted.begin(), sorted.end(), [](const syntax::TextEditOp& a, const syntax::TextEditOp& b)
            {
                if (a.range.startLine != b.range.startLine) return a.range.startLine > b.range.startLine;
                return a.range.startCol > b.range.startCol;
            });
    const TextPos keep = cursor_;
    const bool own = undoGroup_ == 0;
    if (own) beginUndoGroup();
    for (const syntax::TextEditOp& op: sorted)
        replaceRange(posOf(op.range.startLine, op.range.startCol), posOf(op.range.endLine, op.range.endCol), op.text);
    if (own) endUndoGroup();
    TextPos back = keep;
    clampPos(back);
    setCursorPos(back);
    markDirty();
}

// The keys of the peek box, the references list and the rename field.
bool CodeEditor::navigationKey(KeyEvent& e)
{
    namespace Key = ig::retained::Key;
    if (renameActive_)
    {
        renameKey(e);
        return true;
    }
    if (referencesVisible_)
    {
        const int count = static_cast<int>(references_.size());
        switch (e.key)
        {
            case Key::Escape: closeReferences(); break;
            case Key::Up: referenceSelected_ = referenceSelected_ > 0 ? referenceSelected_ - 1 : count - 1; break;
            case Key::Down: referenceSelected_ = (referenceSelected_ + 1) % imax(1, count); break;
            case Key::Return:
            case Key::KPEnter:
                if (referenceSelected_ >= 0 && referenceSelected_ < count)
                {
                    const syntax::Location loc = references_[static_cast<size_t>(referenceSelected_)];
                    closeReferences();
                    showLocation(loc);
                }
                break;
            default: return false;
        }
        if (referenceSelected_ < referenceFirst_) referenceFirst_ = referenceSelected_;
        if (referenceSelected_ >= referenceFirst_ + kRows) referenceFirst_ = referenceSelected_ - kRows + 1;
        e.consumed = true;
        markDirty();
        return true;
    }
    if (peekVisible_)
    {
        if (e.key == Key::Escape)
        {
            closePeek();
            e.consumed = true;
            return true;
        }
        if (e.key == Key::Return || e.key == Key::KPEnter)
        {
            const int line = peekLine_;
            closePeek();
            reveal(line, 0);
            e.consumed = true;
            return true;
        }
        closePeek();
    }
    return false;
}

void CodeEditor::paintPeek(PaintContext& ctx, const Rect& abs)
{
    const float lh = lineHeight();
    if (lh <= 0.0f || peekLine_ < 0 || peekLine_ >= lineCount() || peekAnchorLine_ < 0 || peekAnchorLine_ >= lineCount()) return;
    const Theme& t = Theme::instance();
    const int first = imax(0, peekLine_ - 2);
    const int last = imin(lineCount() - 1, first + 7);
    const float height = (last - first + 1) * lh + 8.0f;
    const float x = abs.x + gutterW_;
    const float width = abs.w - gutterW_ - barW_ - 4.0f;
    const float lineY = abs.y + t.textEditPadding + logicalToVisualRow(peekAnchorLine_) * lh - scrollY_;
    float y = lineY + lh + 2.0f;
    if (y + height > abs.y + abs.h) y = fmaxf(abs.y, lineY - height - 2.0f);
    ctx.pushClip(abs);
    ctx.fill.SetColor(t.menuBg);
    ctx.fill.Rectangle(x, y, width, height, true);
    ctx.line.SetColor(t.editor.smAccent);
    ctx.line.Rectangle(x, y, width, height, false);
    const float textOffset = (lh - ctx.font.GetFontSize()) * 0.5f + ctx.font.GetAscender();
    for (int l = first; l <= last; ++l)
    {
        const float rowY = y + 4.0f + (l - first) * lh;
        if (l == peekLine_)
        {
            ctx.fill.SetColor(t.selectionColor);
            ctx.fill.Rectangle(x + 1.0f, rowY, width - 2.0f, lh, true);
        }
        char number[16];
        snprintf(number, sizeof number, "%d", l + 1);
        ctx.font.SetColor(t.textDisabled);
        ctx.font.Print(number, x + 6.0f, rowY + textOffset);
        expandTabsInto(lineAt(l).c_str(), lineAt(l).size(), 0, paintScratch_);
        ctx.font.SetColor(l == peekLine_ ? t.selectionText : t.textColor);
        ctx.font.Print(paintScratch_.c_str(), x + 48.0f, rowY + textOffset);
    }
    ctx.popClip();
}

void CodeEditor::paintReferences(PaintContext& ctx, const Rect& abs)
{
    const float lh = lineHeight();
    if (lh <= 0.0f || references_.empty()) return;
    const Theme& t = Theme::instance();
    const int count = static_cast<int>(references_.size());
    const int shown = imin(kRows, count - referenceFirst_);
    const float width = fminf(abs.w - 8.0f, t.editor.completionMaxWidth * fontScale_);
    const float height = shown * lh + 8.0f + lh;
    const float lineY = abs.y + t.textEditPadding + logicalToVisualRow(cursor_.line) * lh - scrollY_;
    float y = lineY + lh + 2.0f;
    if (y + height > abs.y + abs.h) y = fmaxf(abs.y, lineY - height - 2.0f);
    const float x = abs.x + gutterW_ + 4.0f;
    referencesRect_ = { x, y, width, height };
    ctx.pushClip(abs);
    ctx.fill.SetColor(t.menuBg);
    ctx.fill.RoundedRectangle(x, y, width, height, 4, 6, true);
    ctx.line.SetColor(t.borderColor);
    ctx.line.RoundedRectangle(x, y, width, height, 4, 6, false);
    const float textOffset = (lh - ctx.font.GetFontSize()) * 0.5f + ctx.font.GetAscender();
    char head[64];
    snprintf(head, sizeof head, "%d references", count);
    ctx.font.SetColor(t.textDisabled);
    ctx.font.Print(head, x + 8.0f, y + 4.0f + textOffset);
    for (int i = 0; i < shown; ++i)
    {
        const int index = referenceFirst_ + i;
        const syntax::Location& loc = references_[static_cast<size_t>(index)];
        const float rowY = y + 4.0f + (i + 1) * lh;
        const bool selected = index == referenceSelected_;
        if (selected)
        {
            ctx.fill.SetColor(t.selectionColor);
            ctx.fill.Rectangle(x + 2.0f, rowY, width - 4.0f, lh, true);
        }
        char number[24];
        snprintf(number, sizeof number, "%d:", loc.range.startLine + 1);
        ctx.font.SetColor(selected ? t.selectionText : t.textDisabled);
        ctx.font.Print(number, x + 8.0f, rowY + textOffset);
        if (loc.file.empty() && loc.range.startLine < lineCount())
        {
            const String& text = lineAt(loc.range.startLine);
            size_t k = 0;
            while (k < text.size() && (text[k] == ' ' || text[k] == '\t')) ++k;
            paintScratch_.assign(text.c_str() + k, text.size() - k);
        }
        else
            paintScratch_ = loc.file;
        ctx.font.SetColor(selected ? t.selectionText : t.textColor);
        ctx.font.Print(paintScratch_.c_str(), x + 56.0f, rowY + textOffset);
    }
    ctx.popClip();
}

void CodeEditor::paintRename(PaintContext& ctx, const Rect& abs)
{
    const float lh = lineHeight();
    if (lh <= 0.0f || renameAt_.line >= lineCount()) return;
    const Theme& t = Theme::instance();
    const float y = abs.y + t.textEditPadding + logicalToVisualRow(renameAt_.line) * lh - scrollY_;
    const float x = abs.x + gutterW_ + t.textEditPadding + colToPixelX(renameAt_.line, renameAt_.col) - scrollX_ - 3.0f;
    const float width = fmaxf(120.0f, ctx.font.GetTextWidth(renameText_.c_str()) + 24.0f);
    ctx.pushClip(abs);
    ctx.fill.SetColor(t.inputBg);
    ctx.fill.Rectangle(x, y - 1.0f, width, lh + 2.0f, true);
    renameRect_ = { x, y - 1.0f, width, lh + 2.0f };
    const size_t from = renameCursor_ < renameAnchor_ ? renameCursor_ : renameAnchor_;
    const float before = from ? ctx.font.GetTextWidth(renameText_.substr(0, from).c_str()) : 0.0f;
    if (renameCursor_ != renameAnchor_)
    {
        ctx.fill.SetColor(t.selectionColor);
        ctx.fill.Rectangle(x + 3.0f + before, y, ctx.font.GetTextWidth(renameSelection().c_str()), lh, true);
    }
    ctx.line.SetColor(t.editor.smAccent);
    ctx.line.Rectangle(x, y - 1.0f, width, lh + 2.0f, false);
    const float baseline = y + (lh - ctx.font.GetFontSize()) * 0.5f + ctx.font.GetAscender();
    ctx.font.SetColor(t.textColor);
    ctx.font.Print(renameText_.c_str(), x + 3.0f, baseline);
    const float cx = x + 3.0f + (renameCursor_ ? ctx.font.GetTextWidth(renameText_.substr(0, renameCursor_).c_str()) : 0.0f) + 1.0f;
    ctx.line.SetColor(t.textColor);
    ctx.line.Line2D(cx, y + 1.0f, cx, y + lh - 1.0f);
    caretRect_ = { cx, y, 1.0f, lh }; // where an input method opens
    ctx.popClip();
}

void CodeEditor::paintCtrlUnderline(PaintContext& ctx, const Rect& abs)
{
    if (!ctrlHover_ || ctrlLine_ < 0 || ctrlLine_ >= lineCount() || isLineHidden(ctrlLine_)) return;
    const Theme& t = Theme::instance();
    const float lh = lineHeight();
    const float y = abs.y + t.textEditPadding + logicalToVisualRow(ctrlLine_) * lh - scrollY_ + lh - 1.0f;
    const float x0 = abs.x + gutterW_ + t.textEditPadding + colToPixelX(ctrlLine_, ctrlStart_) - scrollX_;
    const float x1 = abs.x + gutterW_ + t.textEditPadding + colToPixelX(ctrlLine_, ctrlEnd_) - scrollX_;
    ctx.line.SetColor(t.editor.smAccent);
    ctx.line.Line2D(x0, y, x1, y);
}

// ═════════════════════════════════════════════════════════════════════════════
//  Editing: auto pairs, column selection, paste on every cursor
// ═════════════════════════════════════════════════════════════════════════════

bool CodeEditor::inStringOrComment(int line, int col) const
{
    if (!highlighter_ || line < 0 || line >= lineCount()) return false;
    const String& text = lineAt(line);
    const LineSpans& spans = lineSpans(line, text);
    const int byte = static_cast<int>(utf8ByteOffset(text, col));
    for (const SyntaxHighlighter::Span& sp: spans.spans)
    {
        if (sp.endCol < byte) continue;
        const bool str = sp.type == SyntaxHighlighter::TokenType::String;
        const bool comment = sp.type == SyntaxHighlighter::TokenType::Comment || sp.type == SyntaxHighlighter::TokenType::CommentTag;
        if (!str && !comment) continue;
        if (sp.startCol < byte && byte < sp.endCol) return true;
        // At the end of the line: a comment runs on, a string that is not closed too.
        if (byte == sp.endCol && byte == static_cast<int>(text.size()) && sp.startCol < byte)
        {
            if (comment) return true;
            const char q = text[static_cast<size_t>(sp.startCol)];
            if (sp.endCol - sp.startCol < 2 || text[static_cast<size_t>(sp.endCol - 1)] != q) return true;
        }
    }
    return false;
}

bool CodeEditor::autoPairInput(KeyEvent& e)
{
    if (!autoPairs_ || readOnly_ || !highlighter_ || !extraCursors_.empty() || !e.text[0] || e.text[1]) return false;
    const char c = e.text[0];
    const bool quoteLang = strcmp(highlighter_->languageName(), "Blitz") != 0;
    char close = 0;
    switch (c)
    {
        case '(': close = ')'; break;
        case '[': close = ']'; break;
        case '{': close = '}'; break;
        case '"': close = '"'; break;
        case '\'': close = quoteLang ? '\'' : 0; break;
        default: break;
    }
    const String& line = lineAt(cursor_.line);
    const size_t at = utf8ByteOffset(line, cursor_.col);
    const char next = at < line.size() ? line[at] : '\0';
    const char prev = at > 0 ? line[at - 1] : '\0';
    // Typing the closer an auto pair put there steps over it.
    if ((c == ')' || c == ']' || c == '}' || c == '"' || c == '\'') && !hasSelection() && next == c)
        for (size_t i = 0; i < autoClosed_.size(); ++i)
            if (autoClosed_[i] == cursor_)
            {
                autoClosed_.erase(autoClosed_.begin() + i);
                setCursorPos(cursor_.line, cursor_.col + 1);
                e.consumed = true;
                return true;
            }
    if (!close) return false;
    if (hasSelection())
    {
        // Surrounded.
        const TextPos s = selectionStart(), en = selectionEnd();
        String wrapped(1, c);
        const String inner = selectedText();
        wrapped.append(inner.c_str(), inner.size());
        wrapped.push_back(close);
        replaceRange(s, en, wrapped);
        setSelection(posOf(s.line, s.col + 1), posOf(en.line, en.line == s.line ? en.col + 1 : en.col));
        e.consumed = true;
        return true;
    }
    const bool quote = c == '"' || c == '\'';
    if (inStringOrComment(cursor_.line, cursor_.col)) return false;
    if (quote)
    {
        if (identChar(prev) || identChar(next) || prev == c) return false;
    }
    else if (next && next != ' ' && next != '\t' && next != ')' && next != ']' && next != '}' && next != ';' && next != ',')
        return false;
    KeyEvent pair;
    pair.text[0] = c;
    pair.text[1] = close;
    pair.text[2] = '\0';
    handleTextInput(pair);
    setCursorPos(cursor_.line, cursor_.col - 1);
    // A pair inside another: the closers after it moved by both characters.
    for (TextPos& p: autoClosed_)
        if (p.line == cursor_.line && p.col >= cursor_.col - 1) p.col += 2;
    autoClosed_.push_back(cursor_);
    if (autoClosed_.size() > 16) autoClosed_.erase(autoClosed_.begin());
    e.consumed = true;
    return true;
}

bool CodeEditor::autoPairBackspace()
{
    if (!autoPairs_ || readOnly_ || !highlighter_ || hasSelection() || !extraCursors_.empty() || cursor_.col == 0) return false;
    const String& line = lineAt(cursor_.line);
    const size_t at = utf8ByteOffset(line, cursor_.col);
    if (at == 0 || at >= line.size()) return false;
    const char p = line[at - 1], n = line[at];
    const bool pair = (p == '(' && n == ')') || (p == '[' && n == ']') || (p == '{' && n == '}') || (p == '"' && n == '"') ||
                      (p == '\'' && n == '\'' && strcmp(highlighter_->languageName(), "Blitz") != 0);
    if (!pair) return false;
    replaceRange(posOf(cursor_.line, cursor_.col - 1), posOf(cursor_.line, cursor_.col + 1), String());
    return true;
}

void CodeEditor::setColumnSelection(TextPos anchor, TextPos head)
{
    clampPos(anchor);
    clampPos(head);
    clearExtraCursors();
    const int step = head.line >= anchor.line ? 1 : -1;
    // The head's line holds the main cursor; the others are extra.
    for (int l = anchor.line; l != head.line; l += step)
    {
        const int len = lineColCount(l);
        CursorState c;
        c.anchor = posOf(l, imin(anchor.col, len));
        c.pos = posOf(l, imin(head.col, len));
        extraCursors_.push_back(c);
    }
    const int len = lineColCount(head.line);
    selAnchor_ = posOf(head.line, imin(anchor.col, len));
    cursor_ = posOf(head.line, imin(head.col, len));
    columnAnchor_ = anchor;
    columnHead_ = head;
    ensureCursorVisible();
    markDirty();
}

// One piece per cursor when the lines match the cursors, else the same text at each.
bool CodeEditor::pasteOnCursors(const String& text)
{
    if (extraCursors_.empty() || readOnly_ || text.empty()) return false;
    ct::Vector<String> pieces;
    size_t from = 0;
    while (true)
    {
        size_t to = text.find('\n', from);
        String piece = text.substr(from, to == String::npos ? String::npos : to - from);
        if (!piece.empty() && piece[piece.size() - 1] == '\r') piece.resize(piece.size() - 1);
        pieces.push_back(piece);
        if (to == String::npos) break;
        from = to + 1;
    }
    if (pieces.size() > 1 && pieces[pieces.size() - 1].empty()) pieces.pop_back();
    const int n = cursorCount();
    if (static_cast<int>(pieces.size()) != n && pieces.size() != 1) return false;
    editAtCursors([&pieces](int index, CursorEdit& edit) { edit.text = pieces.size() == 1 ? pieces[0] : pieces[static_cast<size_t>(index)]; });
    return true;
}

// ═════════════════════════════════════════════════════════════════════════════
//  Sticky scroll and bracket depth
// ═════════════════════════════════════════════════════════════════════════════

void CodeEditor::updateSticky()
{
    stickyLines_.clear();
    stickyHeight_ = 0.0f;
    // The band can hold up to 4 lines: the cursor keeps clear of it.
    topInset_ = stickyScroll_ ? 4.0f * lineHeight() : 0.0f;
    if (!stickyScroll_ || lineHeight() <= 0.0f || scrollY_ <= 0.0f) return;
    const ct::Vector<syntax::Symbol>& list = symbols();
    if (list.empty()) return;
    const float lh = lineHeight();
    const int topRow = static_cast<int>(scrollY_ / lh);
    // The lines that stay cover the top rows: what they hold is asked again below them.
    int count = 0;
    for (int pass = 0; pass < 4; ++pass)
    {
        const int line = lineAtVisualRow(topRow + count);
        int chain[8];
        int n = 0;
        int at = syntax::enclosingSymbol(list, line);
        while (at >= 0 && n < 8)
        {
            const syntax::Symbol& s = list[static_cast<size_t>(at)];
            if (s.line < line && s.endLine > line - 1 && s.kind != syntax::SymbolKind::Import) chain[n++] = at;
            at = s.parent;
        }
        if (n > 4) n = 4;
        if (n == count)
        {
            stickyLines_.clear();
            for (int i = n - 1; i >= 0; --i) stickyLines_.push_back(list[static_cast<size_t>(chain[i])].line);
            break;
        }
        count = n;
        stickyLines_.clear();
        for (int i = n - 1; i >= 0; --i) stickyLines_.push_back(list[static_cast<size_t>(chain[i])].line);
    }
    stickyHeight_ = stickyLines_.size() * lh;
}

void CodeEditor::paintSticky(PaintContext& ctx, const Rect& abs)
{
    if (stickyLines_.empty()) return;
    const Theme& t = Theme::instance();
    const float lh = lineHeight();
    const float textX = abs.x + gutterW_ + t.textEditPadding - scrollX_;
    const float width = abs.w - barW_;
    ctx.pushClip(abs);
    ctx.fill.SetColor(t.editor.stickyBg);
    ctx.fill.Rectangle(abs.x, abs.y, width, stickyHeight_, true);
    const float textOffset = (lh - ctx.font.GetFontSize()) * 0.5f + ctx.font.GetAscender();
    for (size_t i = 0; i < stickyLines_.size(); ++i)
    {
        const int line = stickyLines_[i];
        if (line < 0 || line >= lineCount()) continue;
        const float y = abs.y + i * lh;
        char number[16];
        snprintf(number, sizeof number, "%d", line + 1);
        ctx.font.SetColor(t.lineNumberColor);
        ctx.font.Print(number, abs.x + gutterW_ - ctx.font.GetTextWidth(number) - 6.0f - static_cast<float>(foldGutterWidth() + breakpointGutterWidth()), y + textOffset);
        const String& text = lineAt(line);
        const Rect textClip = { abs.x + gutterW_, y, fmaxf(0.0f, width - gutterW_), lh };
        ctx.pushClip(textClip);
        // The highlighter's colours, run by run.
        const ct::Vector<TextEdit::ColorSpan>* spans = syntaxSpanCb_ ? syntaxSpanCb_(line, text) : nullptr;
        int col = 0;
        const int cols = lineColCount(line);
        auto run = [&](int from, int to, const Color& color)
        {
            if (to <= from) return;
            expandRange(line, from, to, visColAt(line, from), paintScratch_);
            ctx.font.SetColor(color);
            ctx.font.Print(paintScratch_.c_str(), textX + colToPixelX(line, from), y + textOffset);
        };
        if (spans)
            for (const TextEdit::ColorSpan& sp: *spans)
            {
                run(col, imin(sp.startCol, cols), t.textColor);
                run(imax(col, sp.startCol), imin(sp.endCol, cols), sp.color);
                col = imax(col, sp.endCol);
            }
        run(col, cols, t.textColor);
        ctx.popClip();
    }
    ctx.line.SetColor(t.editor.stickyEdge);
    ctx.line.Line2D(abs.x, abs.y + stickyHeight_, abs.x + width, abs.y + stickyHeight_);
    ctx.popClip();
}

int CodeEditor::bracketDepthAt(int line) const
{
    if (line <= 0 || !highlighter_) return 0;
    if (static_cast<int>(depthAt_.size()) != lineCount()) depthAt_.resize(static_cast<size_t>(lineCount()), 0);
    if (depthValid_ < 1)
    {
        depthAt_[0] = 0;
        depthValid_ = 1;
    }
    while (depthValid_ <= line)
    {
        const int l = depthValid_ - 1;
        int depth = depthAt_[static_cast<size_t>(l)];
        const String& text = lineAt(l);
        const LineSpans& spans = lineSpans(l, text);
        for (const SyntaxHighlighter::Span& sp: spans.spans)
        {
            if (sp.type != SyntaxHighlighter::TokenType::Bracket && sp.type != SyntaxHighlighter::TokenType::MatchedBracket) continue;
            for (int b = sp.startCol; b < sp.endCol && b < static_cast<int>(text.size()); ++b)
            {
                const char c = text[static_cast<size_t>(b)];
                if (c == '(' || c == '[' || c == '{') ++depth;
                else if ((c == ')' || c == ']' || c == '}') && depth > 0) --depth;
            }
        }
        depthAt_[static_cast<size_t>(depthValid_)] = depth;
        ++depthValid_;
    }
    return depthAt_[static_cast<size_t>(line)];
}

// ═════════════════════════════════════════════════════════════════════════════
//  The keyboard and typed text
// ═════════════════════════════════════════════════════════════════════════════

void CodeEditor::onTextInput(KeyEvent& e)
{
    WidgetApp::DeletionHold hold;
    dismissHover();
    dropStaleSnippet();
    if (bar_ != Bar::None && !e.ctrl && !e.alt)
    {
        clearPreEdit();
        barInput(e.text);
        e.consumed = true;
        return;
    }
    if (renameActive_)
    {
        renameInsert(e.text);
        e.consumed = true;
        return;
    }
    closePeek();
    closeReferences();
    // A commit character of the selected item accepts it, then is typed.
    if (completionVisible_ && e.text[0] && !e.text[1] && completionSelected_ >= 0 && completionSelected_ < static_cast<int>(completionItems_.size()))
    {
        const String& commit = completionItems_[static_cast<size_t>(completionSelected_)].commitCharacters;
        if (!commit.empty() && strchr(commit.c_str(), e.text[0])) acceptCompletion();
    }
    const TextPos before = cursor_;
    const TextPos a = hasSelection() ? selectionStart() : cursor_;
    const TextPos b = hasSelection() ? selectionEnd() : cursor_;
    const bool snippet = snippetActive();
    if (snippet) beginUndoGroup();
    const bool paired = autoPairInput(e);
    if (!paired) handleTextInput(e);
    if (snippet)
    {
        if (snippetActive() && a.line == b.line && cursor_.line == a.line && extraCursors_.empty() && cursor_.col >= a.col)
        {
            snippetEdited(a, b, cursor_.col - a.col);
            mirrorSnippetField();
        }
        else
            endSnippet();
        endUndoGroup();
    }
    // The closers auto pairs typed move with what is typed before them.
    if (!paired && !autoClosed_.empty() && cursor_.line == before.line && cursor_.col > before.col)
        for (TextPos& p: autoClosed_)
            if (p.line == before.line && p.col >= before.col) p.col += cursor_.col - before.col;
    if (!autocomplete_ || readOnly_ || !e.text[0]) return;
    char trigger[4] = {};
    if (service().isTrigger(*client_, cursor_.line, cursor_.col, trigger))
    {
        startCompletion(true, trigger);
        return;
    }
    // Letters typed in one batch (a fast typist, a remote session) count like one by one.
    bool word = true;
    for (const char* p = e.text; *p; ++p) word = word && identChar(*p);
    if (word)
    {
        if (completionVisible_ || pendingCompletion_)
        {
            if (pendingCompletion_ || completionModel_.incomplete()) startCompletion(false, "");
            else refilterCompletion();
        }
        else if (completionAutoOpen_ || snippetActive())
        {
            if (!completionAutoOpen_) return;
            if (completionDelay_ > 0.0f)
            {
                WidgetApp& app = WidgetApp::instance();
                completionDueAt_ = app.clockSeconds() + completionDelay_;
                app.requestFrameIn(completionDelay_ + 0.001f);
            }
            else
                startCompletion(false, "");
        }
    }
    else
        closeCompletion();
}

void CodeEditor::onKeyPress(KeyEvent& e)
{
    WidgetApp::DeletionHold hold;
    namespace Key = ig::retained::Key;
    dismissHover();
    dropStaleSnippet();
    if (bar_ != Bar::None && barKey(e)) return;
    if ((renameActive_ || peekVisible_ || referencesVisible_) && navigationKey(e)) return;
    if (e.key == Key::Escape && sigVisible_ && !completionVisible_ && extraCursors_.empty() && !snippetActive())
    {
        dismissSignature();
        e.consumed = true;
        return;
    }
    if (e.key == Key::Escape && !completionVisible_ && (pendingCompletion_ || completionDueAt_ >= 0.0))
    {
        // A request still waiting: cancelled, its answer dropped.
        closeCompletion();
        e.consumed = true;
        return;
    }
    if (e.key == Key::Escape && snippetActive() && !completionVisible_)
    {
        endSnippet();
        e.consumed = true;
        return;
    }
    if (autocomplete_ && e.ctrl && !e.alt && e.key == Key::Space)
    {
        requestCompletion();
        e.consumed = true;
        return;
    }
    // Up / Down go through the overloads while the signature shows them.
    if (sigVisible_ && !completionVisible_ && signatureCount() > 1 && !e.ctrl && !e.alt && !e.shift && (e.key == Key::Up || e.key == Key::Down))
    {
        setSignatureActive(sigHelp_.active + (e.key == Key::Down ? 1 : -1));
        e.consumed = true;
        return;
    }
    // ── The editor's own keys, before the inherited handling ─────────────
    if (e.ctrl && !e.alt)
    {
        bool handled = true;
        switch (e.key)
        {
            case Key::Z: if (e.shift) redo(); else undo(); break;
            case Key::Y: redo(); break;
            case Key::F: if (e.shift) formatDocument(); else showBar(Bar::Find); break;
            case Key::H: showBar(Bar::Replace); break;
            case Key::G: showBar(Bar::GotoLine); break;
            case Key::O: if (e.shift) showBar(Bar::GotoSymbol); else handled = false; break;
            case Key::L: if (e.shift) handled = false; else selectLine(); break;
            case Key::J: joinLines(); break;
            case Key::M: jumpToMatchingBracket(e.shift); break;
            case Key::B: gotoDefinition(); break;
            case Key::U: transformSelection(e.shift); break;
            case Key::F2: if (e.shift) handled = false; else toggleBookmark(); break;
            case Key::V:
                if (!extraCursors_.empty() && !e.shift && pasteOnCursors(WidgetApp::instance().getClipboardText())) break;
                handled = false;
                break;
            default: handled = false; break;
        }
        if (handled)
        {
            e.consumed = true;
            return;
        }
    }
    if (e.ctrl && e.alt && e.key == Key::F2)
    {
        if (e.shift) previousBookmark(); else nextBookmark();
        e.consumed = true;
        return;
    }
    if (e.ctrl && e.alt && !e.shift && (e.key == Key::Up || e.key == Key::Down))
    {
        if (e.key == Key::Up) addCursorAbove(); else addCursorBelow();
        e.consumed = true;
        return;
    }
    // Alt+Shift+arrows: the column selection grows from where it started.
    if (e.alt && e.shift && !e.ctrl && (e.key == Key::Up || e.key == Key::Down || e.key == Key::Left || e.key == Key::Right))
    {
        // The stored column is only used while the cursors still are what it made.
        bool live = columnHead_.line >= 0 && columnHead_.line < lineCount() && columnAnchor_.line >= 0 &&
                    columnAnchor_.line < lineCount() &&
                    static_cast<int>(extraCursors_.size()) == imax(columnHead_.line - columnAnchor_.line, columnAnchor_.line - columnHead_.line);
        if (live)
        {
            const int len = lineColCount(columnHead_.line);
            live = cursor_ == posOf(columnHead_.line, imin(columnHead_.col, len)) &&
                   selAnchor_ == posOf(columnHead_.line, imin(columnAnchor_.col, len));
        }
        if (!live)
        {
            columnAnchor_ = hasSelection() ? selAnchor_ : cursor_;
            columnHead_ = cursor_;
        }
        TextPos head = columnHead_;
        if (e.key == Key::Up && head.line > 0) --head.line;
        else if (e.key == Key::Down && head.line < lineCount() - 1) ++head.line;
        else if (e.key == Key::Left && head.col > 0) --head.col;
        else if (e.key == Key::Right) ++head.col;
        // The head goes no further right than the longest line of the column.
        int widest = 0;
        const int lo = imin(columnAnchor_.line, head.line), hi = imax(columnAnchor_.line, head.line);
        for (int l = lo; l <= hi; ++l) widest = imax(widest, lineColCount(l));
        head.col = imin(head.col, widest);
        const TextPos anchor = columnAnchor_;
        setColumnSelection(anchor, head);
        columnHead_ = head;
        e.consumed = true;
        return;
    }
    if (e.alt && !e.ctrl && !e.shift && (e.key == Key::Left || e.key == Key::Right))
    {
        if (e.key == Key::Left) jumpBack(); else jumpForward();
        e.consumed = true;
        return;
    }
    if (e.key == Key::F2 && !e.ctrl && !e.alt && !e.shift)
    {
        startRename();
        e.consumed = true;
        return;
    }
    if (e.key == Key::F12 && !e.ctrl)
    {
        if (e.alt) peekDefinition();
        else if (e.shift) findReferences();
        else gotoDefinition();
        e.consumed = true;
        return;
    }
    if (e.key == Key::F8 && !e.ctrl && !e.alt)
    {
        if (e.shift) previousDiagnostic(); else nextDiagnostic();
        e.consumed = true;
        return;
    }
    if (e.key == Key::F3 && !e.ctrl && !e.alt && !searchTerm_.empty())
    {
        if (e.shift) findPrev(searchTerm_, searchCaseSensitive_, searchWholeWord_, searchIsRegex_);
        else findNext(searchTerm_, searchCaseSensitive_, searchWholeWord_, searchIsRegex_);
        e.consumed = true;
        return;
    }
    if (e.key == Key::Tab && !e.ctrl && !e.alt && !readOnly_)
    {
        if (snippetActive() && !completionVisible_)
        {
            if (e.shift) previousSnippetField(); else nextSnippetField();
            e.consumed = true;
            return;
        }
        if (e.shift)
        {
            unindent();
            e.consumed = true;
            return;
        }
        if (hasSelection() && selectionStart().line != selectionEnd().line)
        {
            indentSelection();
            e.consumed = true;
            return;
        }
    }
    if (completionVisible_)
    {
        const int count = static_cast<int>(completionItems_.size());
        switch (e.key)
        {
            case Key::Up:
                completionSelected_ = completionSelected_ > 0 ? completionSelected_ - 1 : count - 1;
                completionNavigated_ = true;
                e.consumed = true;
                break;
            case Key::Down:
                completionSelected_ = (completionSelected_ + 1) % count;
                completionNavigated_ = true;
                e.consumed = true;
                break;
            case Key::PageUp:
                completionSelected_ = imax(0, completionSelected_ - kRows);
                completionNavigated_ = true;
                e.consumed = true;
                break;
            case Key::PageDown:
                completionSelected_ = imin(count - 1, completionSelected_ + kRows);
                completionNavigated_ = true;
                e.consumed = true;
                break;
            case Key::Escape:
                closeCompletion();
                e.consumed = true;
                return;
            case Key::Tab:
                acceptCompletion();
                e.consumed = true;
                return;
            case Key::Return:
            case Key::KPEnter:
                // A popup nobody asked for must not take the Return meant as a
                // newline until it was browsed.
                if (completionNavigated_ || completionContext_.requested)
                {
                    acceptCompletion();
                    e.consumed = true;
                    return;
                }
                closeCompletion();
                break;
            case Key::Backspace:
            {
                handleKeyPress(e);
                CompletionContext now;
                // Shorter than what the list was asked with: asked again.
                if (completionContextAtCursor(now) && now.prefix.size() < completionRequestPrefix_.size()) startCompletion(false, "");
                else refilterCompletion();
                return;
            }
            case Key::Left:
            case Key::Right:
            case Key::Home:
            case Key::End:
                closeCompletion();
                break;
            default:
                break;
        }
        if (e.consumed)
        {
            scrollCompletionToSelected();
            resolveSelected();
            markDirty();
            return;
        }
    }
    if (e.key == Key::Backspace && !e.ctrl && !e.alt && !snippetActive() && autoPairBackspace())
    {
        e.consumed = true;
        return;
    }
    if (e.key == Key::Return || e.key == Key::KPEnter) endSnippet();
    // A Backspace or Delete inside a snippet field: the fields follow it.
    if (snippetActive() && !e.ctrl && (e.key == Key::Backspace || e.key == Key::Delete))
    {
        TextPos a = cursor_, b = cursor_;
        if (hasSelection())
        {
            a = selectionStart();
            b = selectionEnd();
        }
        else if (e.key == Key::Backspace && cursor_.col > 0) a.col -= 1;
        else if (e.key == Key::Delete && cursor_.col < lineColCount(cursor_.line)) b.col += 1;
        if (a.line != b.line || a == b)
        {
            endSnippet();
            handleKeyPress(e);
            return;
        }
        beginUndoGroup();
        handleKeyPress(e);
        snippetEdited(a, b, 0);
        mirrorSnippetField();
        endUndoGroup();
        return;
    }
    const int lineBefore = cursor_.line;
    handleKeyPress(e);
    if (snippetActive() && !snippetContains(cursor_)) endSnippet();
    if (cursor_.line != lineBefore) autoClosed_.clear();
}

} // namespace retained
} // namespace ig
