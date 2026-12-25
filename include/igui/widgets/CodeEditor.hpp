#pragma once

#include "TextInputWidgets.hpp"
#include <ct/function.hpp>
#include <ct/hashset.hpp>
#include <ct/vector.hpp>
#include "igui/LanguageService.hpp"
#include <igui/Syntax.hpp>
#include <igui/widgets/String.hpp>

namespace ig
{
namespace retained
{

// The lexical highlighting layer (SyntaxHighlighter, SyntaxLanguage, and the
// built-in per-language lexers) lives in ig::syntax so it can be shared with
// the immediate-mode Context::codeEditor() without depending on the retained
// widget toolkit. Pull the names in here so existing retained code and users
// of this header keep referring to them unqualified, as ig::retained::*.
using ig::syntax::BlitzHighlighter;
using ig::syntax::CppHighlighter;
using ig::syntax::DefinedHighlighter;
using ig::syntax::GlslHighlighter;
using ig::syntax::JavaHighlighter;
using ig::syntax::JsHighlighter;
using ig::syntax::LuaHighlighter;
using ig::syntax::PythonHighlighter;
using ig::syntax::SyntaxHighlighter;
using ig::syntax::SyntaxLanguage;

// ═════════════════════════════════════════════════════════════════════════════
//  CodeEditor — full-featured code editor widget
//
//  Extends TextEdit with features expected in a code editor:
//    - Syntax highlighting (via pluggable SyntaxHighlighter)
//    - Code folding (collapse/expand regions)
//    - Undo/Redo stack
//    - Auto-indent (Enter inherits previous line's indent)
//    - Bracket matching (highlights matching {}, (), [])
//    - Current line highlight
//    - Indent guides (vertical dotted lines at tab stops)
//    - Search/Replace bar (plain text and regex)
//
//  Usage:
//      auto* editor = parent->createChild<CodeEditor>();
//      editor->setHighlighter<CppHighlighter>();
//      editor->setText(sourceCode);
//      editor->setShowFolding(true);
//
//  The highlighter can be swapped at any time. Without a highlighter,
//  the editor behaves like a plain TextEdit.
// ═════════════════════════════════════════════════════════════════════════════

class DiagnosticsList;

class CodeEditor : public TextEdit
{
public:
    IG_WIDGET_CLASS(CodeEditor, TextEdit);

    CodeEditor();
    ~CodeEditor() override;

    // ── Highlighter ───────────────────────────────────────────────────────

    /// @brief Create and set a highlighter by type.
    /// @code editor->setHighlighter<CppHighlighter>(); @endcode
    template<typename T, typename... Args>
    T* setHighlighter(Args&&... args)
    {
        auto* hl = new T(std::forward<Args>(args)...);
        setHighlighterRaw(hl);
        return hl;
    }

    /// @brief Set a pre-created highlighter (CodeEditor takes ownership).
    void setHighlighterRaw(SyntaxHighlighter* hl);

    /// @brief Get the current syntax highlighter (nullptr if none).
    SyntaxHighlighter* highlighter() const
    {
        return highlighter_;
    }

    /// @brief Auto-detect and create highlighter from file extension.
    /// @param filename  File name or path (e.g. "main.cpp").
    /// @return The created highlighter, or nullptr if no match.
    SyntaxHighlighter* setHighlighterForFile(const String& filename);
    /// Install a copied declarative language definition on this editor.
    DefinedHighlighter* setLanguage(const SyntaxLanguage& language)
    {
        return setHighlighter<DefinedHighlighter>(language);
    }
    /// Register/replace a definition by name for automatic extension detection.
    /// Call on the UI thread; custom definitions take precedence over built-ins.
    static void registerLanguage(const SyntaxLanguage& language);

    // ── Line marks ────────────────────────────────────────────────────────

    /// @brief What a line is against another version of the text (the last commit, usually): a coloured bar at the right
    ///        edge of the gutter. Removed lines were above the line of the mark. They move with the text; the host gives
    ///        the new list when it has compared again.
    struct LineMark
    {
        enum Kind
        {
            Added,
            Changed,
            Removed
        };
        int line = 0;
        Kind kind = Added;
    };
    void setLineMarks(const ct::Vector<LineMark>& marks);
    const ct::Vector<LineMark>& lineMarks() const { return lineMarks_; }

    // ── Breakpoints ───────────────────────────────────────────────────────

    /// @brief A gutter column for breakpoints: a click there toggles the
    ///        line's, and breakpointToggled says which (lines from 0). They
    ///        move with the text as lines come and go.
    void setShowBreakpoints(bool show)
    {
        showBreakpoints_ = show;
        markDirty();
    }
    bool showBreakpoints() const
    {
        return showBreakpoints_;
    }
    void setBreakpoint(int line, bool on);
    bool hasBreakpoint(int line) const;
    /// @brief A breakpoint that is off keeps its place and is drawn grey. A new one is on.
    void setBreakpointEnabled(int line, bool enabled);
    bool isBreakpointEnabled(int line) const;
    void clearBreakpoints()
    {
        breakpoints_.clear();
        breakpointOff_.clear();
        markDirty();
    }
    const ct::Vector<int>& breakpoints() const
    {
        return breakpoints_;
    }
    /// @brief The line a debugger stopped at (-1 for none): an arrow in the
    ///        gutter and the line tinted.
    void setExecutionLine(int line)
    {
        executionLine_ = line;
        markDirty();
    }
    int executionLine() const
    {
        return executionLine_;
    }

    // ── Code folding ──────────────────────────────────────────────────────

    /// @brief Enable or disable fold gutter icons.
    void setShowFolding(bool show)
    {
        showFolding_ = show;
        markDirty();
    }
    /// @brief Check if fold gutter is visible.
    bool showFolding() const
    {
        return showFolding_;
    }

    /// @brief Collapse a fold region starting at the given line.
    void foldAt(int line);
    /// @brief Expand a previously folded region at the given line.
    void unfoldAt(int line);
    /// @brief Toggle fold state at the given line.
    void toggleFoldAt(int line);
    /// @brief Check if a line is the head of a collapsed fold.
    bool isFolded(int line) const;

    /// @brief Collapse all foldable regions.
    void foldAll();
    /// @brief Expand all folded regions.
    void unfoldAll();

    // ── Undo / Redo ───────────────────────────────────────────────────────

    /// @brief Undo the last edit operation.
    void undo();
    /// @brief Redo the last undone operation.
    void redo();
    /// @brief Check if undo is available.
    bool canUndo() const;
    /// @brief Check if redo is available.
    bool canRedo() const;
    /// @brief Clear the undo/redo history.
    void clearUndoHistory();
    /// @brief The memory the undo may keep (16 MB by default, 0 for no limit): past it the oldest edits go.
    void setUndoLimit(size_t bytes);

    // ── Auto-indent ───────────────────────────────────────────────────────

    /// @brief Enable or disable auto-indentation on Enter.
    void setAutoIndent(bool ai)
    {
        autoIndent_ = ai;
    }
    /// @brief Check if auto-indent is enabled.
    bool autoIndent() const
    {
        return autoIndent_;
    }

    // ── Bracket matching ──────────────────────────────────────────────────

    /// @brief Enable or disable bracket matching highlight.
    void setShowBracketMatch(bool s)
    {
        showBracketMatch_ = s;
        markDirty();
    }
    /// @brief Check if bracket matching is enabled.
    bool showBracketMatch() const
    {
        return showBracketMatch_;
    }

    // ── Visual ────────────────────────────────────────────────────────────

    /// @brief Enable or disable current-line highlight.
    void setHighlightCurrentLine(bool h)
    {
        highlightCurrentLine_ = h;
        markDirty();
    }
    /// @brief Check if current-line highlight is enabled.
    bool highlightCurrentLine() const
    {
        return highlightCurrentLine_;
    }

    /// @brief Enable or disable indent guide lines.
    void setShowIndentGuides(bool s)
    {
        showIndentGuides_ = s;
        markDirty();
    }
    /// @brief Check if indent guides are visible.
    bool showIndentGuides() const
    {
        return showIndentGuides_;
    }

    /// @brief Enable or disable whitespace rendering (dots for spaces, arrows for tabs).
    void setShowWhitespace(bool s)
    {
        showWhitespace_ = s;
        markDirty();
    }
    /// @brief Check if whitespace rendering is enabled.
    bool showWhitespace() const
    {
        return showWhitespace_;
    }

    /// @brief Enable or disable fold scope lines (vertical lines from { to }).
    void setShowScopeLines(bool s)
    {
        showScopeLines_ = s;
        markDirty();
    }
    /// @brief Check if fold scope lines are visible.
    bool showScopeLines() const
    {
        return showScopeLines_;
    }

    // ── Minimap ───────────────────────────────────────────────────────────

    /// @brief Enable or disable the code minimap on the right side.
    void setShowMinimap(bool s)
    {
        showMinimap_ = s;
        markDirty();
    }
    /// @brief Check if minimap is visible.
    bool showMinimap() const
    {
        return showMinimap_;
    }
    /// @brief Set minimap width in pixels (default 80).
    void setMinimapWidth(float w)
    {
        minimapWidth_ = w;
        markDirty();
    }
    /// @brief Get minimap width.
    float minimapWidth() const
    {
        return minimapWidth_;
    }

    // ── Zoom ──────────────────────────────────────────────────────────────

    /// @brief Zoom in by one step (10%).
    void zoomIn()
    {
        setFontScale(fontScale() + 0.1f);
    }
    /// @brief Zoom out by one step (10%).
    void zoomOut()
    {
        setFontScale(fontScale() - 0.1f);
    }
    /// @brief Reset zoom to 100%.
    void zoomReset()
    {
        setFontScale(1.0f);
    }

    // ── Search / Replace ──────────────────────────────────────────────────

    /// @brief Open the search bar (Ctrl+F).
    void showSearchBar();
    /// @brief Open the search & replace bar (Ctrl+H).
    void showReplaceBar();
    /// @brief Close the search/replace bar.
    void hideSearchBar();
    /// @brief Check if the search bar is visible.
    bool isSearchBarVisible() const { return bar_ == Bar::Find || bar_ == Bar::Replace; }

    /// @brief Find and select the next occurrence of the search term.
    /// @param text       The text to search for, or a pattern when useRegex is set.
    /// @param caseSensitive  Whether the search is case-sensitive.
    /// @param wholeWord  Only match whole words. Ignored when useRegex is set.
    /// @param useRegex   Treat text as a ct::Regex pattern (Python re syntax)
    ///                   instead of a literal substring. An invalid pattern
    ///                   matches nothing rather than falling back to literal.
    /// @return true if a match was found.
    bool findNext(const String& text, bool caseSensitive = false, bool wholeWord = false,
            bool useRegex = false);

    /// @brief Find the previous occurrence.
    bool findPrev(const String& text, bool caseSensitive = false, bool wholeWord = false,
            bool useRegex = false);

    /// @brief Replace the current selection (if it matches) and find next.
    bool replaceNext(const String& find, const String& replace, bool caseSensitive = false,
            bool useRegex = false, bool wholeWord = false);

    /// @brief Replace all occurrences. Returns the number of replacements.
    /// When useRegex is set, replace may reference capture groups as \1, \2, ...
    int replaceAll(const String& find, const String& replace, bool caseSensitive = false,
            bool useRegex = false, bool wholeWord = false);

    // ── Movement ──────────────────────────────────────────────────────────

    /// @brief Move cursor(s) up by the given amount of lines.
    void moveUp(int amount = 1, bool select = false);
    /// @brief Move cursor(s) down by the given amount of lines.
    void moveDown(int amount = 1, bool select = false);
    /// @brief Move cursor(s) left by one character (or one word if wordMode).
    void moveLeft(bool select = false, bool wordMode = false);
    /// @brief Move cursor(s) right by one character (or one word if wordMode).
    void moveRight(bool select = false, bool wordMode = false);
    /// @brief Move cursor(s) to the beginning of the line.
    void moveHome(bool select = false);
    /// @brief Move cursor(s) to the end of the line.
    void moveEnd(bool select = false);
    /// @brief Move cursor(s) to the beginning of the document.
    void moveTop(bool select = false);
    /// @brief Move cursor(s) to the end of the document.
    void moveBottom(bool select = false);

    // ── Line operations ───────────────────────────────────────────────────

    /// @brief Move the current line(s) up by one.
    void moveLineUp();
    /// @brief Move the current line(s) down by one.
    void moveLineDown();
    /// @brief Remove the current line(s).
    void removeLine();
    /// @brief Duplicate the current line(s) below.
    void duplicateLine();
    /// @brief Increase indentation of current line(s).
    void indent();
    /// @brief Decrease indentation of current line(s).
    void unindent();
    /// @brief Toggle line comment on current line(s).
    void toggleComment();

    // ── Multi-cursor ──────────────────────────────────────────────────────

    struct CursorState
    {
        TextPos pos;
        TextPos anchor;
    };

    /// @brief Add an extra cursor at the given position.
    void addCursor(int line, int col);
    /// @brief Add a cursor at the next occurrence of the current selection (Ctrl+D).
    void addCursorForNextOccurrence();
    /// @brief Select all occurrences of the current selection, each with its own cursor.
    void selectAllOccurrences();
    /// @brief Remove all extra cursors, keeping only the primary.
    void clearExtraCursors();
    /// @brief Get the total number of cursors (primary + extra).
    int cursorCount() const
    {
        return 1 + static_cast<int>(extraCursors_.size());
    }
    /// @brief Get the position of cursor at index (0 = primary).
    TextPos cursorPosAt(int idx) const;
    /// @brief Check if any cursor has a selection.
    bool anyCursorHasSelection() const;
    /// @brief Check if all cursors have a selection.
    bool allCursorsHaveSelection() const;

    // ── Word utilities ────────────────────────────────────────────────────

    /// @brief Find the start of the word at the given position.
    TextPos findWordStart(TextPos pos) const;
    /// @brief Find the end of the word at the given position.
    TextPos findWordEnd(TextPos pos) const;

    // ── Signature help ────────────────────────────────────────────────────
    //
    //  While the cursor is inside the parentheses of a call, a line above
    //  shows the callee's parameters with the active one marked. The host's
    //  provider answers for its API (given the dotted callee, "self.message");
    //  for anything else the text's own symbols answer, when the callee names
    //  a function or method they know. Escape dismisses it for that call.

    using SignatureProvider = ct::Function<bool(const String& callee, String& signature, String& doc)>;
    void setSignatureProvider(SignatureProvider provider);
    bool signatureVisible() const { return sigVisible_; }
    const String& signatureCallee() const { return sigCallee_; }
    /// @brief "message(title, text, kind)" as shown.
    const String& signatureText() const { return sigText_; }
    const String& signatureDoc() const { return sigDoc_; }
    /// @brief The parameter the cursor is on, from 0.
    int signatureParameter() const { return sigParam_; }
    void dismissSignature();

    // ── Hover documentation ───────────────────────────────────────────────
    //
    //  The pointer resting on a word for a moment asks the host's provider
    //  what the word is; an answer opens a box under the word with a title
    //  (a signature) and the documentation, wrapped. It closes when the
    //  pointer goes to another word or leaves, on a key, a click, a scroll,
    //  or while the completion popup or a bar is open. A button held down
    //  asks nothing, and neither does a word in a string or a comment.

    struct HoverContext
    {
        String receiver; // the dotted name before a ".": "self.node"; empty for a bare word
        String word;
        int line = 0;
        int wordStart = 0; // columns, as TextPos counts them
        int wordEnd = 0;
    };
    using HoverProvider = ct::Function<bool(const HoverContext&, String& title, String& doc)>;
    void setHoverProvider(HoverProvider provider);
    /// @brief Seconds the pointer rests on a word before the provider is asked (0.5 by default).
    void setHoverDelay(float seconds) { hoverDelay_ = seconds < 0.0f ? 0.0f : seconds; }
    float hoverDelay() const { return hoverDelay_; }
    bool hoverVisible() const { return hoverVisible_; }
    const String& hoverTitle() const { return hoverTitle_; }
    const String& hoverDoc() const { return hoverDoc_; }
    /// @brief Ask the provider for the word at (line, col) now and show the box, as if the pointer had rested there. False when it knows nothing of it.
    bool showHoverAt(int line, int col);
    void dismissHover();

    // ── Inline bars: find, replace, go to line, go to symbol ──────────────
    //
    //  One bar at a time, at the top right of the editor, with a field the
    //  keyboard types into while it is open (Escape closes it). Find (Ctrl+F)
    //  searches as you type from where the cursor was, Return and Shift+Return
    //  step through the matches, F3/Shift+F3 do the same with the bar closed,
    //  Alt+C/W/R toggle case, whole word and regex. Replace (Ctrl+H) adds a
    //  second field (Tab switches), Return replaces the match and finds the
    //  next, Ctrl+Return replaces every match as one undo step. Go to line
    //  (Ctrl+G) takes a number. Go to symbol (Ctrl+Shift+O) filters the
    //  symbols of the text as you type, Up/Down pick, Return reveals.

    enum class Bar
    {
        None,
        Find,
        Replace,
        GotoLine,
        GotoSymbol,
    };
    void showBar(Bar bar);
    void hideBar();
    Bar activeBar() const { return bar_; }
    /// @brief What is typed in the bar: the search term, the line, the filter.
    const String& barText() const { return barText_; }
    const String& barReplaceText() const { return barReplace_; }
    /// @brief The symbols the go-to-symbol bar matches, best first.
    const ct::Vector<int>& symbolMatches() const { return paletteMatches_; }
    int symbolMatchSelected() const { return paletteSelected_; }

    // ── Commands ──────────────────────────────────────────────────────────
    //  Each one undo step where it changes the text (see shortcuts()).

    /// @brief Replaces [start, end) with text as one recorded edit, the way
    /// the keyboard would: undoable, reported by textChanged, the cursor
    /// after the text. A host editing the buffer (a tool, an assistant) goes
    /// through here. Nothing happens when the text is already there.
    void replaceRange(TextPos start, TextPos end, const String& text);

    /// @brief Ctrl+L: the whole line; pressed again, the next line too.
    void selectLine();
    /// @brief Ctrl+J: the next line onto this one, one space between.
    void joinLines();
    /// @brief Ctrl+M: cursor to the bracket matching the one at the cursor
    /// (or just before it); with select, selects through it.
    bool jumpToMatchingBracket(bool select = false);
    /// @brief Ctrl+B: reveal the symbol the word at the cursor names. False if none.
    bool gotoDefinition();
    /// @brief Ctrl+Alt+Up / Ctrl+Alt+Down: another cursor on the line above / below.
    void addCursorAbove();
    void addCursorBelow();
    /// @brief Ctrl+F2 / F2 / Shift+F2: a bookmark marker on the line, the next one, the previous one.
    void toggleBookmark();
    bool nextBookmark();
    bool previousBookmark();
    /// @brief Ctrl+Shift+U / Ctrl+U: the selection in upper / lower case (ASCII).
    void transformSelection(bool upper);
    /// @brief Tab / Shift+Tab with a selection over several lines: every line one level.
    void indentSelection();
    void unindentSelection();
    /// @brief Alt+Left / Alt+Right: back to where the cursor was before a
    /// reveal, a go-to or a find; and forward again (vim's Ctrl+O / Ctrl+I).
    bool jumpBack();
    bool jumpForward();

    // ── Formatting ────────────────────────────────────────────────────────
    //  Ctrl+Shift+F: the whole text, as one undo step. Every language loses
    //  its trailing spaces, runs of blank lines shrink to one and the text
    //  ends with a newline. An indentation language (Python) is reindented by
    //  block levels: each level becomes the indent unit, however the levels
    //  were written. A brace language is reindented by the depth a line
    //  starts at, a closing brace one less; lines inside block comments and
    //  preprocessor lines are left where they are. Lua and Blitz keep their
    //  indentation.

    /// @brief Spaces per indent level the formatter writes; 0 means a tab. Default 4.
    /// Once set, what Tab, Return after an opening brace and the block indent type is that
    /// unit too; until then they type a tab.
    void setIndentUnit(int spaces)
    {
        indentUnit_ = spaces < 0 ? 0 : spaces;
        typesIndentUnit_ = true;
    }
    int indentUnit() const { return indentUnit_; }
    /// @brief The text as formatDocument would leave it.
    String formattedText() const;
    void formatDocument();

    /// @brief Other occurrences of the word at the cursor (or of a one-line
    /// selection) painted behind the text, like VS Code. On by default.
    void setHighlightOccurrences(bool on)
    {
        highlightOccurrences_ = on;
        markDirty();
    }
    bool highlightOccurrences() const { return highlightOccurrences_; }

    /// @brief The keyboard, for a host's help page: {"Ctrl+D", "..."}.
    struct Shortcut
    {
        const char* keys;
        const char* action;
    };
    static Span<const Shortcut> shortcuts();

    // ── Symbols: outline, go-to-symbol ────────────────────────────────────

    /// @brief The declarations of the text (classes, methods, functions,
    /// imports), found by the scan the highlighter names (see Symbols.hpp).
    /// Scanned again only after an edit, when next asked.
    const ct::Vector<syntax::Symbol>& symbols() const;
    /// @brief Cursor to the first symbol with that name, revealed. False if none.
    bool gotoSymbol(StringView name);
    /// @brief Cursor to (line, col), and the line scrolled into the upper
    /// third of the view: now, or on the first painted frame when the editor
    /// does not know its line height yet.
    void reveal(int line, int col = 0);
    /// @brief TextEdit::setText, and the symbols know the text changed.
    void setText(const String& text);

    // ── Completion ────────────────────────────────────────────────────────
    //
    //  A popup at the cursor with what the word being typed may be. It opens
    //  by itself after two letters, at once after a "." or Ctrl+Space, and
    //  closes on Escape or when the cursor leaves the word; in a string or a
    //  comment it does not open. Up/Down browse,
    //  Tab accepts; Return accepts a popup that was asked for or browsed, and
    //  stays a newline otherwise. The built-in items are the language's words
    //  (from the highlighter) and the words of the text; a host adds its own
    //  with a provider (an engine's API, a form's widgets).

    // The item and the context are the language service's (LanguageService.hpp):
    // the first fields are what they were, so {text, detail, doc} still builds one.
    using CompletionItem = syntax::CompletionItem;
    using CompletionContext = syntax::CompletionRequest;
    using CompletionKind = syntax::CompletionKind;
    using CompletionProvider = ct::Function<void(const CompletionContext&, ct::Vector<CompletionItem>&)>;

    void setAutocompleteEnabled(bool on);
    bool autocompleteEnabled() const { return autocomplete_; }
    /// @brief The host's items come first, in the order it gives them (what
    /// the prefix rules out is dropped here); the built-in ones follow unless
    /// setBuiltinCompletions(false).
    void setCompletionProvider(CompletionProvider provider);
    void setBuiltinCompletions(bool on) { builtinCompletions_ = on; }
    /// @brief Open the popup for the word at the cursor (Ctrl+Space).
    void requestCompletion();
    bool completionVisible() const { return completionVisible_; }
    const ct::Vector<CompletionItem>& completionItems() const { return completionItems_; }
    int completionSelected() const { return completionSelected_; }
    /// @brief Insert the selected item, as typed text: one undo step.
    bool acceptCompletion();
    void closeCompletion();
    void selectCompletion(int index);
    /// @brief The bytes of item i's label the typed letters matched (drawn bold).
    unsigned long long completionMatched(int index) const;
    /// @brief Seconds after typing before the popup opens by itself (0 by default).
    void setCompletionDelay(float seconds) { completionDelay_ = seconds < 0.0f ? 0.0f : seconds; }
    float completionDelay() const { return completionDelay_; }
    /// @brief Letters typed before it opens by itself (2 by default).
    void setCompletionMinLetters(int n) { completionMinLetters_ = n < 1 ? 1 : n; }
    int completionMinLetters() const { return completionMinLetters_; }
    /// @brief Off: only trigger characters and Ctrl+Space open it.
    void setCompletionAutoOpen(bool on) { completionAutoOpen_ = on; }
    bool completionAutoOpen() const { return completionAutoOpen_; }

    // ── Language service ──────────────────────────────────────────────────
    //
    //  Completion, signatures, hover, definitions, references and rename are
    //  asked of a LanguageService (LanguageService.hpp). Without one, a
    //  built-in service answers: the providers above, then the words of the
    //  language, the outline, the open documents and snippets. Answers may
    //  come later; one for an older version or a replaced request is dropped.

    /// @brief Not owned; nullptr goes back to the built-in one.
    void setLanguageService(syntax::LanguageService* service);
    syntax::LanguageService* languageService();
    /// @brief The built-in service: host snippets, the #include folder lister.
    syntax::WordsLanguageService& wordsService();
    syntax::LanguageClient& languageClient();
    /// @brief Moves with every edit.
    unsigned documentVersion() const { return docVersion_; }
    void setFileName(const String& name) { fileName_ = name; }
    const String& fileName() const { return fileName_; }
    /// @brief Answers dropped for being late (old version, cancelled, replaced).
    int droppedReplies() const { return droppedReplies_; }
    bool completionPending() const { return pendingCompletion_ != 0; }

    // ── Snippets ──────────────────────────────────────────────────────────
    //  ${1:name}, $1, $0, ${1|a,b|}, nested; the same number edited together.
    //  Tab / Shift+Tab move between the fields, Escape or leaving ends it.

    /// @brief Replaces the selection (or inserts at the cursor), one undo step.
    bool insertSnippet(const String& body);
    bool snippetActive() const { return !snippetFields_.empty(); }
    bool nextSnippetField();
    bool previousSnippetField();
    void endSnippet();
    /// @brief The field being edited: its number and range.
    int snippetFieldNumber() const;
    bool snippetFieldRange(int index, TextPos& start, TextPos& end) const;
    int snippetFieldCount() const { return static_cast<int>(snippetFields_.size()); }

    // ── Signature overloads ───────────────────────────────────────────────
    int signatureCount() const { return static_cast<int>(sigHelp_.signatures.size()); }
    int signatureActive() const { return sigHelp_.active; }
    void setSignatureActive(int index);

    // ── Diagnostics ───────────────────────────────────────────────────────
    //  Wavy lines under the ranges, an icon in the gutter, marks on the
    //  scroll bar and the minimap; a hint is faded text. The ranges move with
    //  the edits until the next list. F8 / Shift+F8 go to the next / previous.

    using Diagnostic = syntax::Diagnostic;
    using Severity = syntax::Severity;
    void setDiagnostics(const ct::Vector<Diagnostic>& list);
    const ct::Vector<Diagnostic>& diagnostics() const { return diagnostics_; }
    void clearDiagnostics();
    bool nextDiagnostic();
    bool previousDiagnostic();
    /// @brief The diagnostics at (line, col), most severe first.
    void diagnosticsAt(int line, int col, ct::Vector<int>& out) const;
    Signal<> diagnosticsChanged;

    // ── Navigation and refactor ───────────────────────────────────────────
    //  F12 / Ctrl+click: the definition; Alt+F12 peeks it in a box; Shift+F12
    //  lists the references; F2 renames in a field (the service's edits, or
    //  the word's occurrences in the text) as one undo step.

    bool peekDefinition();
    bool peekVisible() const { return peekVisible_; }
    int peekLine() const { return peekLine_; }
    void closePeek();
    bool findReferences();
    bool referencesVisible() const { return referencesVisible_; }
    const ct::Vector<syntax::Location>& references() const { return references_; }
    int referenceSelected() const { return referenceSelected_; }
    void closeReferences();
    /// @brief Opens the field over the word, all of it selected: what is typed takes its place.
    bool startRename();
    bool renameActive() const { return renameActive_; }
    const String& renameText() const { return renameText_; }
    /// @brief What is selected in the field; empty when nothing is.
    String renameSelection() const;
    /// @brief Renames the word the field was opened on; false if nothing changed.
    bool commitRename(const String& newName);
    void cancelRename();
    /// @brief A definition or a reference in another file (Location::file set).
    Signal<const syntax::Location&> openLocation;

    // ── Editing ───────────────────────────────────────────────────────────

    /// @brief () [] {} "" '' close themselves, typing over the closing one
    /// steps over it, Backspace between an empty pair takes both, and a
    /// selection is surrounded. On by default.
    void setAutoClosingPairs(bool on) { autoPairs_ = on; }
    bool autoClosingPairs() const { return autoPairs_; }
    /// @brief One cursor per line from anchor to head (Alt+drag, Alt+Shift+arrows).
    void setColumnSelection(TextPos anchor, TextPos head);
    /// @brief The declaration lines of the namespace, class and method the
    /// top of the view is in stay at the top. Off by default.
    void setStickyScroll(bool on)
    {
        stickyScroll_ = on;
        markDirty();
    }
    bool stickyScroll() const { return stickyScroll_; }
    /// @brief The lines sticky scroll shows now (at the last paint).
    const ct::Vector<int>& stickyLines() const { return stickyLines_; }
    /// @brief Brackets coloured by depth (the theme's colours). Off by default.
    void setBracketPairColors(bool on)
    {
        bracketColors_ = on;
        spanCache_.clear();
        markDirty();
    }
    bool bracketPairColors() const { return bracketColors_; }

    // ── Signals ───────────────────────────────────────────────────────────

    /// @brief Emitted when undo/redo availability changes.
    Signal<bool, bool> undoRedoChanged; // (canUndo, canRedo)

    /// @brief Emitted when a fold region is toggled (line, isFolded).
    Signal<int, bool> foldToggled;
    Signal<int, bool> breakpointToggled; // (line, on)

    // ── Overrides ─────────────────────────────────────────────────────────
    void paint(PaintContext& ctx) override;
    void onKeyPress(KeyEvent& e) override;
    void onTextInput(KeyEvent& e) override;
    void onPreEdit(const String& text, int cursor) override;
    bool wantsTextInput() const override { return !readOnly_ || bar_ != Bar::None; }
    void onMousePress(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseLeave() override;
    void onMouseScroll(MouseEvent& e) override;
    /// The clipboard's way of changing the text (TextClip.hpp): a cut, a paste or a Delete from the menu is one step of undo.
    void clipReplaceSelection(const String& text) override;

private:
    // ── Highlighter ──────────────────────────────────────────────────────
    SyntaxHighlighter* highlighter_ = nullptr; // owned, deleted in dtor

    // Cached highlight state per line (invalidated on edit)
    mutable ct::Vector<int> lineStates_; // lexer state after each line
    mutable bool hlDirty_ = true;        // full re-highlight needed
    mutable ct::Vector<int> hlStarts_;   // lines an edit changed: highlight again from there
    void reHighlight() const;
    int lineEndState(int line, int prevState) const;
    void reHighlightStale() const;

    // What the highlighter said about a line, kept while the line, the state it starts in and the colours are what they were: a paint
    // asks for every visible line (and the minimap for its own), and a lexer pass allocates.
    struct LineSpans
    {
        String text;
        int prevState = 0;
        int state = 0;
        bool valid = false;
        bool converted = false;
        bool light = false;
        unsigned colorVersion = 0;
        int bracketDepth = -1; // the depth the bracket colours were picked from; -1: none
        ct::Vector<SyntaxHighlighter::Span> spans;
        SyntaxHighlighter::LineMarks marks;
        ct::Vector<TextEdit::ColorSpan> colorSpans;
    };
    mutable ct::Vector<LineSpans> spanCache_;
    static constexpr size_t kSpanSlots = 1024;
    static constexpr size_t kLongLine = 2048; // from here on an edit reads the spans near it, not the line
    LineSpans& lineSpans(int line, const String& text) const;

    // Bridge to TextEdit's SyntaxCallback
    void installSyntaxCallback();

    // ── Folding ──────────────────────────────────────────────────────────
    bool showFolding_ = true;
    struct FoldRange
    {
        int startLine, endLine;
        bool collapsed;
    };
    ct::Vector<FoldRange> foldRanges_;
    mutable ct::Vector<int> foldDeltas_; // what each line opens or closes, measured once for the state it starts in
    bool foldsStale_ = false;
    int lineFoldDelta(int line);
    void rebuildFoldRanges();
    void onLinesChanged(int line, int removed, int inserted) override;
    bool isLineHidden(int line) const;
    mutable ct::Vector<unsigned char> hiddenLines_; // per line, rebuilt when the folds change
    mutable bool hiddenDirty_ = true;
    mutable ct::Vector<int> shownLines_; // the lines that are not hidden; empty when no line is (allShown_)
    mutable bool allShown_ = true;
    void ensureHiddenLines() const;
    ct::Vector<int> scopesInSight_; // paintScopeLines
    int foldGutterWidth() const;
    void paintFoldGutter(PaintContext& ctx, const Rect& abs);
    int breakpointGutterWidth() const
    {
        return showBreakpoints_ ? 16 : 0;
    }
    void paintBreakpoints(PaintContext& ctx, const Rect& abs);
    void paintLineMarks(PaintContext& ctx, const Rect& abs);
    ct::Vector<LineMark> lineMarks_;
    int lineAtVisualRow(int vRow) const; // -1: past the last line shown
    int shownLineCount() const;
    bool showBreakpoints_ = false;
    ct::Vector<int> breakpoints_;
    ct::Vector<unsigned char> breakpointOff_; // of the same place in breakpoints_
    int executionLine_ = -1;

    // ── Undo / Redo ──────────────────────────────────────────────────────
    struct EditAction
    {
        enum Type
        {
            Insert,
            Delete,
            Replace
        };
        Type type;
        TextPos pos;       // start position of the edit
        String oldText;    // text before (for undo)
        String newText;    // text after (for redo)
        TextPos oldCursor; // cursor before
        TextPos newCursor; // cursor after
        int group = 0;     // actions sharing a nonzero group undo together
        bool typed = false; // typed characters: the next one of the same word joins it
    };
    int undoGroup_ = 0;  // the group being recorded, 0 for none
    int nextGroup_ = 1;
    void beginUndoGroup();
    void endUndoGroup();
    void recordReplace(TextPos pos, const String& oldText, const String& newText, TextPos oldCursor, TextPos newCursor);
    static TextPos advance(TextPos pos, const String& text);
    ct::Vector<EditAction> undoStack_;
    ct::Vector<EditAction> redoStack_;
    bool recording_ = false; // prevents recursive recording
    void recordInsert(TextPos pos, const String& text, TextPos oldCursor, TextPos newCursor);
    void recordTyped(TextPos pos, const String& text, TextPos oldCursor, TextPos newCursor);
    void recordDelete(TextPos pos, const String& text, TextPos oldCursor, TextPos newCursor);
    void applyAction(const EditAction& action, bool isUndo);
    // Drop extra cursors whose line the buffer no longer has.
    void dropStaleExtraCursors();
    void clearRedoStack();
    size_t undoLimit_ = 16u * 1024u * 1024u;
    size_t undoBytes_ = 0; // of undoStack_
    static size_t bytesOf(const EditAction& action);
    void pushUndo(EditAction&& action);

    // ── Auto-indent ──────────────────────────────────────────────────────
    bool autoIndent_ = true;
    String getLineIndent(int line) const;

    // ── Bracket matching ─────────────────────────────────────────────────
    bool showBracketMatch_ = true;
    struct BracketPair
    {
        TextPos open, close;
    };
    BracketPair findMatchingBracket(TextPos pos) const;
    void paintBracketMatch(PaintContext& ctx, const Rect& abs);

    // ── Visual ───────────────────────────────────────────────────────────
    bool highlightCurrentLine_ = true;
    bool showIndentGuides_ = true;
    bool showWhitespace_ = false;
    bool showScopeLines_ = true;
    const ig::retained::Font* lastPaintFont_ = nullptr; // cached during paint
    float colToPixelX(int line, int col) const;
    float colCharWidth(int line, int col) const;
    void paintCurrentLineHighlight(PaintContext& ctx, const Rect& abs);
    void paintIndentGuides(PaintContext& ctx, const Rect& abs);
    void paintWhitespace(PaintContext& ctx, const Rect& abs);
    void paintScopeLines(PaintContext& ctx, const Rect& abs);

    // ── Minimap ──────────────────────────────────────────────────────────
    bool showMinimap_ = false;
    float minimapWidth_ = 80.0f;
    bool minimapDrag_ = false; // mouse dragging the minimap slider
    void paintMinimap(PaintContext& ctx, const Rect& abs);
    float minimapEffectiveWidth() const; // 0 when hidden

    // ── Search ───────────────────────────────────────────────────────────
    String searchTerm_;
    String replaceTerm_;
    bool searchCaseSensitive_ = false;
    bool searchWholeWord_ = false;
    bool searchIsRegex_ = false;
    ct::Vector<TextPos> searchMatches_;
    // Match length in columns at searchMatches_[i], parallel array. The same
    // for every match of a literal search; varies per match for regex
    // (e.g. "a+" matches "a", "aa", ...).
    ct::Vector<int> searchMatchLengths_;
    int searchMatchIdx_ = -1;
    void rebuildSearchMatches();
    void addSearchMatch(int line, size_t start, size_t end);
    bool searchStale_ = false; // the text changed since the matches were found
    void paintSearchHighlights(PaintContext& ctx, const Rect& abs);
    // ── Bars ─────────────────────────────────────────────────────────────
    Bar bar_ = Bar::None;
    String barText_;
    String barReplace_;
    int barField_ = 0;        // Replace: 0 the find field, 1 the replace field
    TextPos barOrigin_;       // where the cursor was when the bar opened: a live find starts there
    ct::Vector<int> paletteMatches_;
    int paletteSelected_ = 0;
    int paletteFirst_ = 0;
    Rect barRect_{};
    Rect paletteRect_{};
    float paletteRowHeight_ = 0.0f;
    bool barKey(KeyEvent& e);       // the keys the open bar takes; true if it took one
    void barInput(const char* text);
    void barBackspace();
    void barChanged();              // after the field changed: live find, refilter
    void liveFind();
    void refilterPalette();
    void paintBar(PaintContext& ctx, const Rect& abs);
    bool paintsDocumentPreEdit() const override { return bar_ == Bar::None; }
    // A list of rows (text, dimmed detail) at x, y; writes the rect it took
    // and its row height for hit tests.
    struct ListRow
    {
        String text;
        String detail;
    };
    void paintList(PaintContext& ctx, const Rect& abs, const ct::Vector<ListRow>& rows, int selected, int first, float x, float y, Rect& outRect, float& outRowHeight);
    // ── Hover documentation ──────────────────────────────────────────────
    HoverProvider hoverProvider_;
    float hoverDelay_ = 0.5f;
    bool hoverPending_ = false;  // the pointer is on a word the provider has not been asked about yet
    bool hoverVisible_ = false;
    HoverContext hoverContext_;
    double hoverSince_ = 0.0;
    float hoverMouseX_ = 0.0f;   // widget-local, where the pointer rested
    float hoverScrollX_ = 0.0f;
    float hoverScrollY_ = 0.0f;
    String hoverTitle_;
    String hoverDoc_;
    bool hoverContextAt(int line, int col, HoverContext& out) const;
    void trackHover(MouseEvent& e);
    void updateHover();
    void askHover();
    void paintHover(PaintContext& ctx, const Rect& abs);
    // ── Occurrences, jumps ───────────────────────────────────────────────
    bool highlightOccurrences_ = true;
    int indentUnit_ = 4;
    bool typesIndentUnit_ = false;
    // ── Signature help ───────────────────────────────────────────────────
    SignatureProvider signatureProvider_;
    bool sigVisible_ = false;
    String sigCallee_;
    String sigText_;
    String sigDoc_;
    int sigParam_ = 0;
    int sigOpenCol_ = -1;     // byte offset of the call's "(" on the cursor line
    int sigLine_ = -1;
    bool sigDismissed_ = false;
    int sigDismissedLine_ = -1;
    int sigDismissedCol_ = -1;
    struct SigKey
    {
        int line = -1, col = -1;
        size_t bytes = 0;
    } sigKey_;
    // The call the cursor is in on its line: the dotted name before the
    // unmatched "(", that "("'s byte offset and the parameter index.
    bool callAtCursor(String& callee, int& openCol, int& parameter) const;
    void updateSignature();
    void paintSignature(PaintContext& ctx, const Rect& abs);
    void paintOccurrences(PaintContext& ctx, const Rect& abs);
    // The word at the cursor, or the one-line selection: what to highlight / look up.
    String wordAtCursor(TextPos& start, TextPos& end) const;
    void wordAtCursorInto(String& out, TextPos& start, TextPos& end) const;
    mutable String occurrenceWord_;
    ct::Vector<TextPos> jumps_;
    int jumpIndex_ = 0;             // jumps_[jumpIndex_ - 1] is where Alt+Left goes
    void pushJump();
    void indentLines(int first, int last, bool indent);

    // ── Multi-cursor ─────────────────────────────────────────────────────
    ct::Vector<CursorState> extraCursors_;
    void mergeCursorsIfNeeded();
    void applyToCursors(ct::Function<void(TextPos& pos, TextPos& anchor)> fn);
    void paintExtraCursors(PaintContext& ctx, const Rect& abs);
    void paintExtraSelections(PaintContext& ctx, const Rect& abs);

    // ── Word utilities (internal) ─────────────────────────────────────────
    // ── Symbols ──────────────────────────────────────────────────────────
    mutable syntax::SymbolIndex symbolIndex_;
    void tellIndexes(int line, int removed, int inserted);
    int pendingRevealLine_ = -1;

    // ── Completion ───────────────────────────────────────────────────────
    bool autocomplete_ = true;
    bool builtinCompletions_ = true;
    CompletionProvider completionProvider_;
    ct::Vector<CompletionItem> completionItems_; // shown, best first
    ct::Vector<unsigned long long> completionMasks_;
    syntax::CompletionModel completionModel_;
    CompletionContext completionContext_;
    bool completionVisible_ = false;
    bool completionNavigated_ = false; // Up/Down pressed: Return now accepts
    int completionSelected_ = 0;
    int completionFirstShown_ = 0;
    Rect completionRect_{};
    Rect completionDocRect_{};
    float completionRowHeight_ = 0.0f;
    float completionDelay_ = 0.0f;
    int completionMinLetters_ = 2;
    bool completionAutoOpen_ = true;
    double completionDueAt_ = -1.0;    // a delayed open, on the app clock
    String completionRequestPrefix_;   // the prefix the list was asked with
    int completionDocFor_ = -1;        // the item the wrapped doc is for
    float completionDocWidth_ = 0.0f;
    ct::Vector<syntax::DocLine> completionDoc_;
    String paintScratch_;
    // The key and text handlers as they were; the overrides wrap them with
    // the popup's keys and its refresh after typing.
    void handleKeyPress(KeyEvent& e);
    void handleTextInput(KeyEvent& e);
    bool completionContextAtCursor(CompletionContext& out) const;
    void updateCompletion(bool requested);
    void startCompletion(bool requested, const char* trigger);
    bool completesAt(int line, int col) const;
    void refilterCompletion();
    void completionArrived(syntax::Reply& reply);
    void resolveSelected();
    void scrollCompletionToSelected();
    void typeText(const char* text);
    void paintCompletion(PaintContext& ctx, const Rect& abs);
    void paintKindIcon(PaintContext& ctx, CompletionKind kind, float x, float y, float size, bool selected);
    void paintDocPanel(PaintContext& ctx, const Rect& abs, float x, float y, float maxW, bool leftSide);
    bool completionMouse(MouseEvent& e);

    // ── Language service ─────────────────────────────────────────────────
    class Client;
    friend class Client;
    struct BuiltinService;
    Client* client_ = nullptr;
    BuiltinService* builtin_ = nullptr;
    syntax::LanguageService* service_ = nullptr;
    String fileName_;
    unsigned docVersion_ = 1;
    unsigned notifiedVersion_ = 0;
    unsigned nextRequest_ = 1;
    unsigned pendingCompletion_ = 0;
    unsigned pendingResolve_ = 0;
    unsigned pendingSignature_ = 0;
    unsigned pendingHover_ = 0;
    unsigned pendingDefinition_ = 0;
    unsigned pendingReferences_ = 0;
    unsigned pendingRename_ = 0;
    int droppedReplies_ = 0;
    bool definitionPeek_ = false; // the pending definition is for a peek
    void initLanguage();
    void finishLanguage();
    syntax::LanguageService& service();
    void deliver(syntax::Reply& reply);
    bool hoverActive() const;

    // ── Snippets ─────────────────────────────────────────────────────────
    struct SnippetField
    {
        int number = 0;
        TextPos start, end;
        ct::Vector<String> choices;
    };
    ct::Vector<SnippetField> snippetFields_;
    int snippetActive_ = -1;
    unsigned snippetVersion_ = 0; // the document version the fields were last mapped to
    void dropStaleSnippet();      // an edit the fields did not follow ends the snippet
    bool snippetEditing_ = false;
    void selectSnippetField(int index);
    // One edit on one line: [a, b) became `inserted` columns.
    void snippetEdited(TextPos a, TextPos b, int inserted);
    void mirrorSnippetField();
    bool snippetContains(TextPos p) const;
    String expandSnippetText(const String& text, int line) const;
    bool insertSnippetAt(TextPos start, TextPos end, const String& body);

    // ── Signature ────────────────────────────────────────────────────────
    syntax::SignatureHelp sigHelp_;
    String sigNamed_; // the named argument being typed (C#'s "name:")
    void applySignature();

    // ── Diagnostics ──────────────────────────────────────────────────────
    ct::Vector<Diagnostic> diagnostics_;
    friend class DiagnosticsList;
    ct::Vector<DiagnosticsList*> diagViews_;
    struct DiagMark
    {
        float y;
        Severity severity;
    };
    ct::Vector<DiagMark> diagMarks_; // per pixel row of the scroll bar, rebuilt when stale
    float diagMarksHeight_ = -1.0f;
    int diagMarksCount_ = -1;
    bool diagMarksStale_ = true;
    int diagMaxSpan_ = 0; // lines the longest range covers
    void sortDiagnostics();
    int firstDiagnosticFrom(int line) const;
    void moveDiagnostics(int line, int removed, int inserted);
    void paintDiagnostics(PaintContext& ctx, const Rect& abs);
    void paintDiagnosticMarks(PaintContext& ctx, const Rect& abs);
    bool diagnosticHover(int line, int col);

    // ── Navigation ───────────────────────────────────────────────────────
    bool peekVisible_ = false;
    int peekLine_ = -1;
    int peekAnchorLine_ = -1;
    bool referencesVisible_ = false;
    ct::Vector<syntax::Location> references_;
    int referenceSelected_ = 0;
    int referenceFirst_ = 0;
    Rect referencesRect_{};
    bool renameActive_ = false;
    String renameText_;
    String renameWord_;
    TextPos renameAt_;
    size_t renameCursor_ = 0, renameAnchor_ = 0; // bytes of renameText_; apart: what is between them is selected
    Rect renameRect_{};                          // as painted last
    bool ctrlHover_ = false;
    int ctrlLine_ = -1, ctrlStart_ = 0, ctrlEnd_ = 0;
    bool requestDefinition(bool peek, int line, int col);
    void showLocation(const syntax::Location& loc);
    void applyEdits(const ct::Vector<syntax::TextEditOp>& edits);
    bool navigationKey(KeyEvent& e);
    void renameKey(KeyEvent& e);
    void renameInsert(const char* text); // in place of what is selected
    void renameMouse(const MouseEvent& e);
    void paintPeek(PaintContext& ctx, const Rect& abs);
    void paintReferences(PaintContext& ctx, const Rect& abs);
    void paintRename(PaintContext& ctx, const Rect& abs);
    void paintCtrlUnderline(PaintContext& ctx, const Rect& abs);

    // ── Editing ──────────────────────────────────────────────────────────
    bool autoPairs_ = true;
    ct::Vector<TextPos> autoClosed_; // closers typed by auto pairs, stepped over when typed
    bool columnDrag_ = false;
    TextPos columnAnchor_;
    TextPos columnHead_;
    bool autoPairInput(KeyEvent& e);
    bool autoPairBackspace();
    bool inStringOrComment(int line, int col) const;
    bool pasteOnCursors(const String& text);
    // One edit without line breaks per cursor, as one undo step: `edit` narrows or widens the range and gives the text.
    struct CursorEdit
    {
        TextPos from, to;
        String text;
    };
    void editAtCursors(const ct::Function<void(int index, CursorEdit& edit)>& edit);
    bool insertNewline();
    bool alignClosingBrace(TextPos brace);
    bool backspaceIndent();
    String typedIndent() const;
    bool isIndentation(int line, int col) const;
    void deleteWord(bool backward);
    bool stickyScroll_ = false;
    ct::Vector<int> stickyLines_;
    float stickyHeight_ = 0.0f;
    void updateSticky();
    void paintSticky(PaintContext& ctx, const Rect& abs);
    bool bracketColors_ = false;
    mutable ct::Vector<int> depthAt_; // bracket depth at the start of each line
    mutable int depthValid_ = 0;      // depthAt_ holds up to this line
    int bracketDepthAt(int line) const;

    bool isWordChar(char c) const;
    String commentPrefix() const;
};

} // namespace retained
} // namespace ig
