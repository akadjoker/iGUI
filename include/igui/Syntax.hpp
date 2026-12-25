#pragma once

// Shared lexical syntax-highlighting layer, usable from both the retained
// widget toolkit (ig::retained::CodeEditor) and the immediate-mode Context
// (ig::Context::codeEditor). It depends only on ct:: containers and ig::Color
// - nothing from ig::retained - so either mode can link it standalone.

#include <ct/function.hpp>
#include <ct/hashset.hpp>
#include <ct/string.hpp>
#include <ct/vector.hpp>

#include "Color.hpp"
#include "Symbols.hpp"

namespace ig
{
namespace syntax
{

using String = ct::String;

// ═════════════════════════════════════════════════════════════════════════════
//  SyntaxHighlighter — abstract base for language-specific highlighting
//
//  Subclass this to create a highlighter for any language.
//  It scans text char-by-char using a state machine to produce Spans.
//
//  Multi-line state (e.g. block comments, triple-quoted strings) is tracked
//  via an opaque int passed between lines.
//
//  Fold regions are also defined here — each language decides what opens/closes
//  a fold (braces for C++, indentation for Python, tags for HTML, etc.).
//
//  Usage:
//      class MyLangHighlighter : public SyntaxHighlighter {
//          HighlightResult highlightLine(int line, const String& text,
//                                        int prevState) override;
//          int foldDelta(int line, const String& text) override;
//      };
// ═════════════════════════════════════════════════════════════════════════════

class SyntaxHighlighter
{
public:
    SyntaxHighlighter();
    virtual ~SyntaxHighlighter() = default;

    // ── Token types ───────────────────────────────────────────────────────
    /// @brief Semantic token categories used by the lexer.
    enum class TokenType
    {
        Default,        ///< Plain text / identifiers.
        Keyword,        ///< Language keywords (if, for, class, ...).
        Type,           ///< Built-in types (int, float, string, ...).
        String,         ///< String literals ("..." or '...').
        Number,         ///< Numeric literals (42, 3.14, 0xFF).
        Comment,        ///< Single-line and multi-line comments.
        Preprocessor,   ///< Preprocessor directives (#include, #define).
        Operator,       ///< Operators (+, -, *, ==, ...).
        Function,       ///< Function/method names at call sites.
        Constant,       ///< Named constants (true, false, nullptr, None).
        Attribute,      ///< Decorators/attributes (@decorator, [[attr]]).
        Bracket,        ///< Brackets and braces ({, }, (, ), [, ]).
        MatchedBracket, ///< Highlighted matching bracket pair.
        Error,          ///< Lexer error (unclosed string, etc.).
        CommentTag,     ///< Markup in a doc comment (<summary>, @param).
    };

    static constexpr int TokenTypeCount = 15;

    /// @brief A colored span within a single line of text.
    struct Span
    {
        int startCol;   ///< Start column (byte offset in line).
        int endCol;     ///< End column (exclusive).
        TokenType type; ///< Token category.
    };

    /// @brief Result of highlighting a single line.
    struct HighlightResult
    {
        ct::Vector<Span> spans; ///< Colored spans for this line.
        int state;              ///< Lexer state to pass to the next line.
    };

    /// @brief Places of a long line where a lexer that looks back (C#, Java) can go on from: what highlightEdited() keeps.
    struct LineMarks
    {
        struct Mark
        {
            int at;       // the byte
            int state;    // the lexer's there
            int braces;   // the line's code braces up to it, opened less closed
            size_t spans; // how many there are before it
        };
        ct::Vector<Mark> list;
        int braces = 0;      // of the whole line: its foldDelta()
        bool folds = false;  // it is known
        void clear()
        {
            list.clear();
            folds = false;
        }
    };

    // ── Core interface (override in subclasses) ───────────────────────────

    /// @brief Highlight a single line of text.
    /// @param lineIndex  Zero-based line number.
    /// @param text       The line text (no trailing newline).
    /// @param prevState  Lexer state from the previous line (0 = start of file).
    /// @return Colored spans and the new lexer state for the next line.
    virtual HighlightResult highlightLine(int lineIndex, const String& text,
            int prevState) const = 0;

    /// @brief The state at the end of a line, without its spans: what the line caches need.
    /// A lexer that can run without storing spans overrides it so that it does not allocate.
    virtual int endState(int lineIndex, const String& text, int prevState) const
    {
        return highlightLine(lineIndex, text, prevState).state;
    }

    /// @brief The spans and the end state of a line after an edit in it, from those of the line as it was (`before`, highlighted with
    /// the same state of the line above): what highlightLine() gives, at the cost of the edit. False, with nothing changed: ask that.
    /// `above`: that state. `marks`: kept by the caller with the spans, cleared when they come from highlightLine().
    virtual bool highlightEdited(const String& before, const String& text, int above, ct::Vector<Span>& spans, int& state, LineMarks& marks) const;

    /// @brief Compute the fold level delta for a line.
    ///
    /// Return +1 for lines that open a fold region (e.g. `{` in C++),
    /// -1 for lines that close one (e.g. `}`), 0 otherwise.
    /// For Python, this would be based on indentation changes.
    /// @param lineIndex  Zero-based line number.
    /// @param text       The line text.
    /// @return Fold level change: +N opens N regions, -N closes N.
    virtual int foldDelta(int lineIndex, const String& text) const = 0;

    /// @brief foldDelta() from the spans of the line, for a language that counts them. False: ask foldDelta().
    virtual bool foldDeltaOf(const String& text, const ct::Vector<Span>& spans, int& delta) const
    {
        (void) text;
        (void) spans;
        (void) delta;
        return false;
    }

    /// @brief True for a language whose blocks end where the indentation does (Python): a line with a foldDelta() above 0 opens a
    /// fold, and nothing closes it but a line that is not indented more. See IndentFolds.
    virtual bool foldsByIndent() const { return false; }

    /// @brief What a line folds given the state of the line above: foldDelta() of what comes after a comment or a string that goes on
    /// from there, or, for a language that folds by indentation, IndentFolds::measure() (-1 for a line that starts inside a string).
    int foldValue(int lineIndex, const String& text, int prevState) const;

    // ── Theme colors ──────────────────────────────────────────────────────

    /// @brief Get the color for a token type.
    Color colorFor(TokenType type) const;

    /// @brief The colour for a token type on a light or on a dark background: colorFor() on a dark one; on a light one the
    ///        light palette (the dark one is made for dark backgrounds: pale text on white cannot be read), except for a
    ///        token whose colour was set with setColor(), which is the application's choice for both.
    Color colorFor(TokenType type, bool lightBackground) const;

    /// @brief The colour of a token type in the default palettes, without a highlighter: the dark one (what colorFor() gives
    ///        before setColor()) or the light one. What a widget that colours values the way the editor colours code uses
    ///        (TreeGrid::ValueKind).
    static Color paletteColor(TokenType type, bool lightBackground);

    /// @brief Override the color for a specific token type.
    void setColor(TokenType type, const Color& c);
    /// @brief Changes every time a colour is set: what is cached from colorFor() is stale when it differs.
    unsigned colorVersion() const
    {
        return colorVersion_;
    }

    /// @brief Get the language display name (e.g. "C++", "Python").
    virtual const char* languageName() const = 0;

    /// @brief Get file extensions this highlighter handles (e.g. {"cpp","hpp","h"}).
    virtual ct::Vector<String> extensions() const = 0;

    /// @brief How the language nests its declarations: picks the symbol scan
    /// (see Symbols.hpp) an outline or go-to-symbol runs over the text.
    virtual SymbolSyntax symbolSyntax() const { return SymbolSyntax::Braces; }

    /// @brief Keywords known to this highlighter (used for autocomplete).
    const ct::HashSet<String>& keywordSet() const
    {
        return keywords_;
    }
    /// @brief Built-in types known to this highlighter (used for autocomplete).
    const ct::HashSet<String>& typeSet() const
    {
        return types_;
    }
    /// @brief Named constants known to this highlighter (used for autocomplete).
    const ct::HashSet<String>& constantSet() const
    {
        return constants_;
    }

protected:
    /// @brief For a lexer whose tokens, past the first of a line, do not depend on what is before them: adds the spans of the tokens
    /// that start in [from, to), `from` being the start of one, and sets the state after them. Returns where it stopped; -1: no such lexer.
    virtual int lexFrom(const String& /*text*/, int /*from*/, int /*to*/, HighlightResult& /*out*/) const { return -1; }

    // ── Helpers for subclass lexers ───────────────────────────────────────

    /// @brief Check if a word is in the keyword set.
    bool isKeyword(const String& word) const;

    /// @brief Check if a word is in the type set.
    bool isType(const String& word) const;

    /// @brief Check if a word is a known constant.
    bool isConstant(const String& word) const;

    /// @brief Which of the three sets a word is in (Keyword, Type, Constant, in that order), Default when in none.
    TokenType wordType(const char* word, size_t size) const;

    /// @brief Set the keyword list for this language.
    void setKeywords(const ct::Vector<const char*>& words);

    /// @brief Set the built-in type list for this language.
    void setTypes(const ct::Vector<const char*>& words);

    /// @brief Set the constant list for this language.
    void setConstants(const ct::Vector<const char*>& words);

    unsigned customColors_ = 0; ///< bit n: setColor() was called for token n
    unsigned colorVersion_ = 0;

    ct::HashSet<String> keywords_;
    ct::HashSet<String> types_;
    ct::HashSet<String> constants_;

    /// @brief For whoever fills the sets by hand, afterwards: wordType() is then faster.
    void indexWords();
    // The lengths of the words that start with each letter (bit n: n letters, the last one also for longer words): most names of a
    // text are told from a keyword without a hash. Read only while the sets have the `indexed_` words they had.
    uint32_t wordLengths_[128] = {};
    size_t indexed_ = 0;

    /// spans[0, keep) + fresh + spans[old, end) moved by `delta` bytes.
    static void spliceSpans(ct::Vector<Span>& spans, size_t keep, const ct::Vector<Span>& fresh, size_t freshCount, size_t old, int delta);

    /// @brief Colors per token type: paletteColor(type, false) until setColor().
    Color colors_[TokenTypeCount];
};

// Receives the tokens of a line from a lexer that reports them (C#, Java): the colours, the
// fold delta and the outline run the same pass. `nested` is above 0 inside an interpolated
// string (its holes included).
class TokenSink
{
public:
    virtual void token(int start, int end, SyntaxHighlighter::TokenType type, int nested) = 0;
    // `;` `,` `.` and other single characters that get no span.
    virtual void punct(int at, int nested)
    {
        (void) at;
        (void) nested;
    }
    // After a `;` `{` or `}` where `state` (what lex() takes) is all the lexer knows: it can start again there. True: stop.
    virtual bool rest(int at, int state)
    {
        (void) at;
        (void) state;
        return false;
    }

protected:
    ~TokenSink() = default;
};

// ═════════════════════════════════════════════════════════════════════════════
//  Declarative language definition (no subclassing needed)
// ═════════════════════════════════════════════════════════════════════════════

// Declarative lexer for languages with identifiers, quoted strings and comments.
// Definitions are copied; callers may release or modify the original afterwards.
struct SyntaxLanguage
{
    String name;
    ct::Vector<String> extensions, keywords, types, constants;
    String lineComment = "//";
    String blockCommentStart = "/*", blockCommentEnd = "*/";
    String quotes = "\"'";
    // Optional single-byte delimiter for raw, multiline strings (e.g. Go `).
    char rawQuote = '\0';
    // Optional prefix for raw, multiline strings that double their closing
    // quote to escape it instead of using a distinct delimiter (e.g. C#/zenx
    // @"..."). Empty disables it. Mutually independent from rawQuote - a
    // language can use either, both, or neither.
    String verbatimPrefix;
    bool caseSensitive = true;
    // Which symbol scan the outline uses for this language (Symbols.hpp).
    SymbolSyntax symbols = SymbolSyntax::Braces;
};

class DefinedHighlighter : public SyntaxHighlighter
{
public:
    explicit DefinedHighlighter(const SyntaxLanguage& language);
    HighlightResult highlightLine(int, const String&, int prevState) const override;
    int foldDelta(int, const String&) const override;
    bool foldDeltaOf(const String& text, const ct::Vector<Span>& spans, int& delta) const override;
    const char* languageName() const override
    {
        return language_.name.c_str();
    }
    ct::Vector<String> extensions() const override
    {
        return language_.extensions;
    }
    SymbolSyntax symbolSyntax() const override { return language_.symbols; }

protected:
    int lexFrom(const String& text, int from, int to, HighlightResult& out) const override;

private:
    int lex(const String& text, int from, int to, HighlightResult& result) const;
    SyntaxLanguage language_;
};

// ═════════════════════════════════════════════════════════════════════════════
//  Built-in highlighters
// ═════════════════════════════════════════════════════════════════════════════

/// @brief C/C++ syntax highlighter.
///
/// Handles: keywords, types, preprocessor directives, single/multi-line
/// comments, string/char literals, numbers (hex/oct/bin/float), operators.
/// Fold regions: `{` opens, `}` closes.
class CppHighlighter : public SyntaxHighlighter
{
public:
    CppHighlighter();
    HighlightResult highlightLine(int lineIndex, const String& text, int prevState) const override;
    int foldDelta(int lineIndex, const String& text) const override;
    const char* languageName() const override
    {
        return "C++";
    }
    ct::Vector<String> extensions() const override
    {
        return { "c", "cpp", "cc", "cxx", "h", "hpp", "hxx", "inl" };
    }

protected:
    int lexFrom(const String& text, int from, int to, HighlightResult& out) const override { return lex(text, from, to, out); }

private:
    int lex(const String& text, int from, int to, HighlightResult& result) const;
};

/// @brief The folds of a language that folds by indentation, from its lines in order.
struct IndentFolds
{
    struct Open
    {
        int line, indent;
    };
    ct::Vector<Open> open;
    int last = -1; // the last line with something in it

    /// @brief What line() needs of a line: -1 when it is blank or a comment, else twice its indentation, plus 1 when it opens a fold.
    static int measure(const String& text, bool opens);
    /// @brief The next line; `add(first, last)` gets each fold that ends before it.
    template <typename Add>
    void line(int index, int measured, Add add)
    {
        if (measured < 0) return;
        close(measured / 2, add);
        if (measured & 1) open.push_back({ index, measured / 2 });
        last = index;
    }
    /// @brief After the last line: the folds still open.
    template <typename Add>
    void end(Add add)
    {
        close(-1, add);
    }

private:
    template <typename Add>
    void close(int indent, Add add)
    {
        while (!open.empty() && open.back().indent >= indent)
        {
            if (last > open.back().line) add(open.back().line, last);
            open.pop_back();
        }
    }
};

/// @brief Python syntax highlighter.
///
/// Handles: keywords, built-in types/functions, decorators, single/multi-line
/// strings (triple quotes), comments (#), f-strings, numbers.
/// Fold regions: from a line that ends in `:` to the last line indented more than it.
class PythonHighlighter : public SyntaxHighlighter
{
public:
    PythonHighlighter();
    HighlightResult highlightLine(int lineIndex, const String& text, int prevState) const override;
    int foldDelta(int lineIndex, const String& text) const override;
    const char* languageName() const override
    {
        return "Python";
    }
    bool foldsByIndent() const override { return true; }
    ct::Vector<String> extensions() const override
    {
        return { "py", "pyw", "pyi" };
    }
    SymbolSyntax symbolSyntax() const override { return SymbolSyntax::Indent; }

protected:
    int lexFrom(const String& text, int from, int to, HighlightResult& out) const override { return lex(text, from, to, out); }

private:
    int lex(const String& text, int from, int to, HighlightResult& result) const;
};

/// @brief JavaScript/TypeScript syntax highlighter.
///
/// Handles: keywords, template literals (`${}`), single/multi-line comments,
/// string literals, regex literals, numbers, arrow functions.
/// Fold regions: `{` opens, `}` closes.
class JsHighlighter : public SyntaxHighlighter
{
public:
    JsHighlighter();
    HighlightResult highlightLine(int lineIndex, const String& text, int prevState) const override;
    int foldDelta(int lineIndex, const String& text) const override;
    const char* languageName() const override
    {
        return "JavaScript";
    }
    ct::Vector<String> extensions() const override
    {
        return { "js", "jsx", "ts", "tsx", "mjs" };
    }

protected:
    int lexFrom(const String& text, int from, int to, HighlightResult& out) const override { return lex(text, from, to, out); }

private:
    int lex(const String& text, int from, int to, HighlightResult& result) const;
};

/// @brief Lua syntax highlighter.
///
/// Handles: keywords, multi-line strings/comments ([[...]]), numbers.
/// Fold regions: function/do/if/repeat open, end/until close.
class LuaHighlighter : public SyntaxHighlighter
{
public:
    LuaHighlighter();
    HighlightResult highlightLine(int lineIndex, const String& text, int prevState) const override;
    int foldDelta(int lineIndex, const String& text) const override;
    const char* languageName() const override
    {
        return "Lua";
    }
    ct::Vector<String> extensions() const override
    {
        return { "lua" };
    }
    SymbolSyntax symbolSyntax() const override { return SymbolSyntax::Lua; }

protected:
    int lexFrom(const String& text, int from, int to, HighlightResult& out) const override { return lex(text, from, to, out); }

private:
    int lex(const String& text, int from, int to, HighlightResult& result) const;
};

/// @brief GLSL shader syntax highlighter.
///
/// Handles: GLSL keywords, types (vec2/mat4/sampler2D), preprocessor,
/// single/multi-line comments, numbers, swizzle operators.
/// Fold regions: `{` opens, `}` closes.
class GlslHighlighter : public SyntaxHighlighter
{
public:
    GlslHighlighter();
    HighlightResult highlightLine(int lineIndex, const String& text, int prevState) const override;
    int foldDelta(int lineIndex, const String& text) const override;
    const char* languageName() const override
    {
        return "GLSL";
    }
    ct::Vector<String> extensions() const override
    {
        return { "glsl", "vert", "frag", "geom", "comp", "tesc", "tese" };
    }

protected:
    int lexFrom(const String& text, int from, int to, HighlightResult& out) const override { return lex(text, from, to, out); }

private:
    int lex(const String& text, int from, int to, HighlightResult& result) const;
};

/// @brief Java syntax highlighter.
///
/// Handles: keywords (contextual ones such as var, record, sealed, permits, yield only where
/// they are keywords), annotations, text blocks over several lines, Javadoc with its tags,
/// generics, numbers with `_` and suffixes. Fold regions: `{` opens, `}` closes.
class JavaHighlighter : public SyntaxHighlighter
{
public:
    JavaHighlighter();
    HighlightResult highlightLine(int lineIndex, const String& text, int prevState) const override;
    int endState(int lineIndex, const String& text, int prevState) const override;
    int foldDelta(int lineIndex, const String& text) const override;
    const char* languageName() const override
    {
        return "Java";
    }
    ct::Vector<String> extensions() const override
    {
        return { "java" };
    }
    SymbolSyntax symbolSyntax() const override { return SymbolSyntax::Java; }
    /// @brief Lexes one line into `sink` (may be null) and returns the state for the next one.
    /// `from`: a place rest() told of, with its state.
    int lex(const String& text, int prevState, TokenSink* sink, int from = 0) const;
    bool highlightEdited(const String& before, const String& text, int above, ct::Vector<Span>& spans, int& state, LineMarks& marks) const override;
};

/// @brief C# syntax highlighter.
///
/// Handles: keywords, contextual keywords only where they are keywords (var, value, get, set,
/// record, when, where, and/or/not, nameof, async/await...), verbatim, interpolated and raw
/// strings over several lines with the code of their holes coloured as code, numbers with
/// `_` and suffixes, `///` doc comments with their tags, preprocessor lines, attributes,
/// generics. Fold regions: braces and `#region`...`#endregion`.
class CSharpHighlighter : public SyntaxHighlighter
{
public:
    CSharpHighlighter();
    HighlightResult highlightLine(int lineIndex, const String& text, int prevState) const override;
    int endState(int lineIndex, const String& text, int prevState) const override;
    int foldDelta(int lineIndex, const String& text) const override;
    const char* languageName() const override
    {
        return "C#";
    }
    ct::Vector<String> extensions() const override
    {
        return { "cs", "csx" };
    }
    SymbolSyntax symbolSyntax() const override { return SymbolSyntax::CSharp; }
    /// @brief Lexes one line into `sink` (may be null) and returns the state for the next one.
    /// `from`: a place rest() told of, with its state.
    int lex(const String& text, int prevState, TokenSink* sink, int from = 0) const;
    bool highlightEdited(const String& before, const String& text, int above, ct::Vector<Span>& spans, int& state, LineMarks& marks) const override;

private:
    ct::HashSet<String> contextual_;
};

/// @brief Blitz(Max/3D) BASIC-dialect syntax highlighter.
///
/// Handles: keywords, built-in types (suffix-based: i%, f#, s$ sigils are
/// scanned as part of the identifier), REM/' line comments, single/double
/// quoted strings (no escapes, BASIC strings double the quote to escape),
/// numbers (hex with $, binary with %). Case-insensitive, like the language.
/// Fold regions: block openers (Function/Type/If/For/While/Repeat/Select)
/// open, matching End*/Next/Wend/Until/Forever close.
class BlitzHighlighter : public SyntaxHighlighter
{
public:
    BlitzHighlighter();
    HighlightResult highlightLine(int lineIndex, const String& text, int prevState) const override;
    int foldDelta(int lineIndex, const String& text) const override;
    const char* languageName() const override
    {
        return "Blitz";
    }
    ct::Vector<String> extensions() const override
    {
        return { "blitz", "bb", "bmx", "decls" };
    }
    SymbolSyntax symbolSyntax() const override { return SymbolSyntax::Blitz; }

protected:
    int lexFrom(const String& text, int from, int to, HighlightResult& out) const override { return lex(text, from, to, out); }

private:
    int lex(const String& text, int from, int to, HighlightResult& result) const;
};

// ═════════════════════════════════════════════════════════════════════════════
//  LineHighlightCache — per-line incremental highlight cache
//
//  Shared bookkeeping used by any line-oriented editor (retained CodeEditor
//  and the immediate-mode codeEditor()). Wraps a SyntaxHighlighter and caches
//  the opaque lexer state after each line, so re-highlighting after an edit
//  only walks forward from the changed line and stops as soon as the lexer
//  state converges with what was already cached (see reHighlightFrom).
// ═════════════════════════════════════════════════════════════════════════════

class LineHighlightCache
{
public:
    // Takes ownership of a highlighter created for a given language/file
    // (see makeHighlighterForExtension). Pass nullptr to disable highlighting.
    void setHighlighter(SyntaxHighlighter* hl);
    SyntaxHighlighter* highlighter() const
    {
        return highlighter_;
    }

    // Auto-detect and install a highlighter from a file name's extension.
    // Returns the created highlighter, or nullptr if no match (and disables
    // highlighting). Ownership stays with the cache.
    SyntaxHighlighter* setHighlighterForFile(const String& filename);

    // Recompute every line from scratch (call after loading a new document).
    template<typename LineAccessor>
    void rehighlightAll(int lineCount, LineAccessor&& lineAt)
    {
        lineStates_.clear();
        if (!highlighter_)
        {
            dirty_ = false;
            return;
        }
        lineStates_.resize(lineCount, 0);
        int state = 0;
        for (int i = 0; i < lineCount; ++i)
        {
            state = highlighter_->endState(i, lineAt(i), state);
            lineStates_[i] = state;
        }
        dirty_ = false;
    }

    // Recompute starting at `line`, reusing the cached state for lines before
    // it, and stopping early once the lexer state stops changing relative to
    // what was cached (multi-line constructs like block comments propagate
    // correctly; a plain edit on one line only re-highlights that line).
    template<typename LineAccessor>
    void rehighlightFrom(int line, int lineCount, LineAccessor&& lineAt)
    {
        if (!highlighter_) return;
        if (line < 0) line = 0;
        lineStates_.resize(lineCount, 0);
        int state = (line > 0 && line - 1 < static_cast<int>(lineStates_.size()))
                            ? lineStates_[line - 1]
                            : 0;
        for (int i = line; i < lineCount; ++i)
        {
            const int oldState = lineStates_[i];
            state = highlighter_->endState(i, lineAt(i), state);
            lineStates_[i] = state;
            if (i > line && oldState == state) break;
        }
    }

    // Spans for a single line, using the cached previous-line state. Does not
    // update the cache - call rehighlightFrom/rehighlightAll after edits.
    SyntaxHighlighter::HighlightResult highlightLine(int line, const String& text) const
    {
        if (!highlighter_) return SyntaxHighlighter::HighlightResult();
        int prevState = (line > 0 && line - 1 < static_cast<int>(lineStates_.size()))
                                ? lineStates_[line - 1]
                                : 0;
        return highlighter_->highlightLine(line, text, prevState);
    }

    /// @brief The state a line starts in.
    int stateBefore(int line) const
    {
        return line > 0 && line - 1 < static_cast<int>(lineStates_.size()) ? lineStates_[line - 1] : 0;
    }

    void markDirty()
    {
        dirty_ = true;
    }
    bool dirty() const
    {
        return dirty_;
    }
    void clear()
    {
        lineStates_.clear();
        dirty_ = true;
    }

private:
    SyntaxHighlighter* highlighter_ = nullptr; // owned
    ct::Vector<int> lineStates_;
    bool dirty_ = true;

public:
    ~LineHighlightCache()
    {
        delete highlighter_;
    }
};

// Registry of declarative languages (JSON, SQL, Go, plus anything the app
// registers via registerLanguage) used by setHighlighterForFile/makeHighlighter.
// Custom definitions take precedence over built-ins with the same extension.
void registerLanguage(const SyntaxLanguage& language);

// Create the best highlighter for a file name's extension: first checks the
// declarative registry (registerLanguage), then the built-in dedicated
// lexers (C++, Python, JS/TS, Lua, GLSL, Java, C#, Blitz). Returns nullptr (and
// no allocation) when the extension is not recognized. Caller owns the result.
SyntaxHighlighter* makeHighlighterForFile(const String& filename);

} // namespace syntax
} // namespace ig
