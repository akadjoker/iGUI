#include "CodeEditor.hpp"
#include "Utf8.hpp"
#include "WidgetApp.hpp"
#include "pch.hpp"
#include "FitClip.hpp"
#include <algorithm>
#include <cctype>
#include <climits>
#include <cmath>
#include <cstring>
#include <ct/regex.hpp>
#include <ct/sort.hpp>

// The lexical highlighter classes (SyntaxHighlighter, SyntaxLanguage,
// DefinedHighlighter, CppHighlighter, PythonHighlighter, JsHighlighter,
// LuaHighlighter, GlslHighlighter, JavaHighlighter, BlitzHighlighter) now
// live in src/Syntax.cpp (ig::syntax) so they are shared with the
// immediate-mode Context::codeEditor(). Only the CodeEditor widget itself
// (folding, undo/redo, painting, ...) remains here, along with a couple of
// small presentation-only helpers (indent width, word-boundary check) that
// never belonged to the lexer interface.

namespace
{

inline bool isIdChar(char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

int columnOfByte(const String& line, size_t byte)
{
    int col = 0;
    for (size_t i = 0; i < byte && i < line.size(); ++i)
        if ((static_cast<unsigned char>(line[i]) & 0xC0) != 0x80) ++col;
    return col;
}

// Count leading whitespace, expanding tabs to the next multiple of tabSize.
int leadingIndent(const String& text, int tabSize = 4)
{
    int visCol = 0;
    int n = static_cast<int>(text.size());
    for (int i = 0; i < n; i++)
    {
        if (text[i] == ' ') visCol++;
        else if (text[i] == '\t')
            visCol += tabSize - (visCol % tabSize);
        else
            break;
    }
    return visCol;
}

// A line an edit inserted: its lexer state and fold delta are not known yet.
constexpr int unknownLine = INT_MIN;

void spliceLines(ct::Vector<int>& values, int line, int removed, int inserted)
{
    const int count = static_cast<int>(values.size());
    const int delta = inserted - removed;
    if (delta > 0)
    {
        values.resize(count + delta);
        for (int i = count - 1; i >= line + removed; --i) values[i + delta] = values[i];
    }
    else if (delta < 0)
    {
        for (int i = line + removed; i < count; ++i) values[i + delta] = values[i];
        values.resize(count + delta);
    }
    for (int i = line; i < line + inserted; ++i) values[i] = unknownLine;
}

} // anonymous namespace

CodeEditor::CodeEditor()
{
    // Every edit through the keyboard, the clipboard or undo reports here;
    // setText is wrapped below.
    setShowLineNumbers(true);
    acceptsFocus_ = true;
    recordsHistory_ = false;

    // Install line filter so TextEdit skips folded (hidden) lines
    lineFilterCb_ = [this](int line) -> bool { return !isLineHidden(line); };
    initLanguage();
}

void CodeEditor::registerLanguage(const SyntaxLanguage& language)
{
    ig::syntax::registerLanguage(language);
}

CodeEditor::~CodeEditor()
{
    finishLanguage();
    delete highlighter_;
}

// ── Highlighter ──────────────────────────────────────────────────────────────

void CodeEditor::setHighlighterRaw(SyntaxHighlighter* hl)
{
    if (highlighter_ == hl) return;
    delete highlighter_;
    highlighter_ = hl;
    lineStates_.clear();
    spanCache_.clear();
    hlDirty_ = true;
    installSyntaxCallback();
    markDirty();
}

SyntaxHighlighter* CodeEditor::setHighlighterForFile(const String& filename)
{
    SyntaxHighlighter* hl = ig::syntax::makeHighlighterForFile(filename);
    setHighlighterRaw(hl);
    return hl;
}

CodeEditor::LineSpans& CodeEditor::lineSpans(int line, const String& text) const
{
    // A slot for each line modulo kSpanSlots (more than a screen and its minimap show): what the cache holds follows the view, not the file
    const size_t slot = static_cast<size_t>(line) % kSpanSlots;
    if (slot >= spanCache_.size()) spanCache_.resize(slot + 1);
    LineSpans& e = spanCache_[slot];
    const int prevState = (line > 0 && line - 1 < static_cast<int>(lineStates_.size())) ? lineStates_[line - 1] : 0;
    if (!e.valid || e.prevState != prevState || e.text != text)
    {
        if (!e.valid || e.prevState != prevState || e.text.size() < kLongLine || text.size() < kLongLine ||
                !highlighter_->highlightEdited(e.text, text, prevState, e.spans, e.state, e.marks))
        {
            e.marks.clear();
            auto result = highlighter_->highlightLine(line, text, prevState);
            e.state = result.state;
            e.spans.swap(result.spans);
        }
        e.text = text;
        e.prevState = prevState;
        e.valid = true;
        e.converted = false;
    }
    return e;
}

void CodeEditor::installSyntaxCallback()
{
    setSyntaxCallback(nullptr);
    if (!highlighter_)
    {
        setSyntaxSpanCallback(nullptr);
        return;
    }

    // Bridge: SyntaxHighlighter → TextEdit::SyntaxSpanCallback
    setSyntaxSpanCallback(
            [this](int lineIndex, const String& lineText) -> const ct::Vector<TextEdit::ColorSpan>*
            {
                const int depth = bracketColors_ ? bracketDepthAt(lineIndex) : -1; // (first: it asks for the spans of other lines, which may take this one's slot)
                LineSpans& e = lineSpans(lineIndex, lineText);
                const bool light = Theme::instance().isLight(); // (read at every paint: nothing here is kept)

                // Cache state
                if (lineIndex >= static_cast<int>(lineStates_.size()))
                    lineStates_.resize(lineIndex + 1, 0);
                lineStates_[lineIndex] = e.state;

                if (!e.converted || e.light != light || e.colorVersion != highlighter_->colorVersion() || e.bracketDepth != depth)
                {
                    // Convert Span → ColorSpan. The highlighter counts bytes (see
                    // syntax::Span) while TextEdit slices lines by code point, so a line with
                    // any multi-byte character would otherwise have its spans shifted.
                    e.colorSpans.clear();
                    e.colorSpans.reserve(e.spans.size());
                    const bool ascii = ig::detail::allAscii(lineText.c_str(), lineText.size());
                    // (counting goes on from the span before: from the start each time, a line of thousands of letters took seconds)
                    size_t knownByte = 0;
                    int knownCol = 0;
                    auto columnAt = [&](int at)
                    {
                        const size_t asked = static_cast<size_t>(at > 0 ? at : 0);
                        const size_t byte = asked < lineText.size() ? asked : lineText.size();
                        if (ascii) return static_cast<int>(byte);
                        if (byte < knownByte)
                        {
                            knownByte = 0;
                            knownCol = 0;
                        }
                        while (knownByte < byte)
                        {
                            const size_t next = knownByte + static_cast<size_t>(utf8CharLen(lineText.c_str() + knownByte));
                            if (next > byte) break;
                            knownByte = next;
                            ++knownCol;
                        }
                        return knownCol + static_cast<int>(byte - knownByte); // (a letter cut in two counts a column for each byte)
                    };
                    Color colors[SyntaxHighlighter::TokenTypeCount];
                    for (int k = 0; k < SyntaxHighlighter::TokenTypeCount; ++k)
                        colors[k] = highlighter_->colorFor(static_cast<SyntaxHighlighter::TokenType>(k), light);
                    if (ascii && depth < 0)
                    {
                        const int size = static_cast<int>(lineText.size());
                        e.colorSpans.resize(e.spans.size());
                        TextEdit::ColorSpan* out = e.colorSpans.data();
                        for (const auto& sp: e.spans) *out++ = { sp.startCol < size ? sp.startCol : size, sp.endCol < size ? sp.endCol : size, colors[static_cast<int>(sp.type)] };
                    }
                    else for (auto& sp: e.spans)
                    {
                        const int start = columnAt(sp.startCol);
                        const int end = columnAt(sp.endCol);
                        if (depth >= 0 && (sp.type == SyntaxHighlighter::TokenType::Bracket || sp.type == SyntaxHighlighter::TokenType::MatchedBracket))
                        {
                            // A colour per depth, one span per bracket.
                            const EditorColors& ec = Theme::instance().editor;
                            const Color byDepth[3] = { ec.bracket1, ec.bracket2, ec.bracket3 };
                            int d = depth;
                            for (int b = sp.startCol; b < sp.endCol && b < static_cast<int>(lineText.size()); ++b)
                            {
                                const char c = lineText[static_cast<size_t>(b)];
                                const bool open = c == '(' || c == '[' || c == '{';
                                const bool close = c == ')' || c == ']' || c == '}';
                                if (close && d > 0) --d;
                                const int col = columnAt(b);
                                e.colorSpans.push_back({ col, col + 1, (open || close) ? byDepth[d % 3] : highlighter_->colorFor(sp.type, light) });
                                if (open) ++d;
                            }
                            continue;
                        }
                        e.colorSpans.push_back({ start, end, colors[static_cast<int>(sp.type)] });
                    }
                    e.converted = true;
                    e.light = light;
                    e.colorVersion = highlighter_->colorVersion();
                    e.bracketDepth = depth;
                }
                return &e.colorSpans;
            });
}

// The state a line ends in: from its spans when they were already made for this text (typing asks for them before the paint).
int CodeEditor::lineEndState(int line, int prevState) const
{
    const String& text = lineAt(line);
    const size_t slot = static_cast<size_t>(line) % kSpanSlots;
    if (slot < spanCache_.size())
    {
        const LineSpans& e = spanCache_[slot];
        if (e.valid && e.prevState == prevState && e.text == text) return e.state;
        // A long line that was edited: its spans are read from the edit on
        if (e.valid && e.prevState == prevState && text.size() >= kLongLine && e.text.size() >= kLongLine &&
                prevState == (line > 0 ? lineStates_[line - 1] : 0))
            return lineSpans(line, text).state;
    }
    return highlighter_->endState(line, text, prevState);
}

void CodeEditor::reHighlight() const
{
    if (!highlighter_) return;
    int lc = lineCount();
    lineStates_.resize(lc, 0);
    int state = 0;
    for (int i = 0; i < lc; i++)
    {
        state = lineEndState(i, state);
        lineStates_[i] = state;
    }
    hlStarts_.clear();
    hlDirty_ = false;
}

// From each line an edit changed, until a line that was already there ends in
// the state it ended in before: the lines after it start as they did.
void CodeEditor::reHighlightStale() const
{
    std::sort(hlStarts_.begin(), hlStarts_.end());
    const int lc = lineCount();
    int done = -1;
    // What a line folds depends on the state it starts in
    const auto measureAgain = [this](int line)
    {
        if (line < static_cast<int>(foldDeltas_.size())) foldDeltas_[line] = unknownLine;
    };
    for (int start: hlStarts_)
    {
        if (start <= done || start >= lc) continue;
        int state = start > 0 ? lineStates_[start - 1] : 0;
        int i = start;
        measureAgain(start);
        for (; i < lc; ++i)
        {
            const int oldState = lineStates_[i];
            state = lineEndState(i, state);
            lineStates_[i] = state;
            if (oldState == state) break;
            measureAgain(i + 1);
        }
        done = i;
    }
    hlStarts_.clear();
}

// ── Folding ──────────────────────────────────────────────────────────────────

int CodeEditor::lineFoldDelta(int line)
{
    if (foldDeltas_[line] == unknownLine)
    {
        const String& text = lineAt(line);
        const int above = line > 0 && line - 1 < static_cast<int>(lineStates_.size()) ? lineStates_[line - 1] : 0;
        const size_t slot = static_cast<size_t>(line) % kSpanSlots;
        const LineSpans* e = text.size() >= kLongLine && slot < spanCache_.size() ? &spanCache_[slot] : nullptr;
        int delta = 0;
        const bool spans = e && e->valid && above == 0 && e->prevState == 0 && !highlighter_->foldsByIndent() && e->text == text;
        if (spans && e->marks.folds) delta = e->marks.braces;
        else if (!(spans && highlighter_->foldDeltaOf(text, e->spans, delta))) delta = highlighter_->foldValue(line, text, above);
        foldDeltas_[line] = delta;
    }
    return foldDeltas_[line];
}

void CodeEditor::rebuildFoldRanges()
{
    foldsStale_ = false;
    hiddenDirty_ = true;
    ct::Vector<FoldRange> collapsedBefore;
    for (const FoldRange& fr: foldRanges_)
        if (fr.collapsed) collapsedBefore.push_back(fr);
    foldRanges_.clear();

    if (highlighter_)
    {
        int lc = lineCount();
        if (static_cast<int>(foldDeltas_.size()) != lc)
        {
            foldDeltas_.clear();
            foldDeltas_.resize(lc, unknownLine);
        }
        ct::Vector<int> foldStack; // stack of line indices that opened a fold
        const bool byIndent = highlighter_->foldsByIndent();
        if (byIndent)
        {
            ig::syntax::IndentFolds folds;
            const auto add = [this](int first, int last) { foldRanges_.push_back({ first, last, false }); };
            for (int i = 0; i < lc; ++i) folds.line(i, lineFoldDelta(i), add);
            folds.end(add);
        }

        for (int i = byIndent ? lc : 0; i < lc; i++)
        {
            int delta = lineFoldDelta(i);
            for (int d = 0; d < delta; d++) foldStack.push_back(i);
            for (int d = 0; d > delta; d--)
            {
                if (!foldStack.empty())
                {
                    int startLine = foldStack.back();
                    foldStack.pop_back();
                    foldRanges_.push_back({ startLine, i, false });
                }
            }
        }
        // Close any unclosed ranges at EOF
        while (!foldStack.empty())
        {
            int startLine = foldStack.back();
            foldStack.pop_back();
            foldRanges_.push_back({ startLine, lc - 1, false });
        }
    }

    // A fold stays collapsed while it starts on the same line; edits move that
    // line with them (onLinesChanged).
    if (!collapsedBefore.empty())
    {
        ct::Vector<unsigned char> wasCollapsed;
        wasCollapsed.resize(static_cast<size_t>(lineCount()), 0);
        for (const FoldRange& old: collapsedBefore)
            if (old.startLine >= 0 && old.startLine < lineCount()) wasCollapsed[old.startLine] = 1;
        for (FoldRange& fr: foldRanges_) fr.collapsed = wasCollapsed[fr.startLine] != 0;
    }

    // The wrap gives hidden lines no rows: it follows any change in what is hidden.
    ct::Vector<FoldRange>::size_type collapsedAfter = 0;
    bool sameHidden = true;
    for (const FoldRange& fr: foldRanges_)
    {
        if (!fr.collapsed) continue;
        const bool matches = collapsedAfter < collapsedBefore.size() &&
                             collapsedBefore[collapsedAfter].startLine == fr.startLine &&
                             collapsedBefore[collapsedAfter].endLine == fr.endLine;
        sameHidden = sameHidden && matches;
        ++collapsedAfter;
    }
    if (!sameHidden || collapsedAfter != collapsedBefore.size()) invalidateWrap();
}

void CodeEditor::onLinesChanged(int line, int removed, int inserted)
{
    hiddenDirty_ = true;
    ++docVersion_;
    tellIndexes(line, removed, inserted);
    if (!searchMatches_.empty()) searchStale_ = true;
    moveDiagnostics(line, removed, inserted);
    // The marks after the change move with it; the host says what the changed lines are.
    for (LineMark& m: lineMarks_)
        if (m.line >= line + removed) m.line += inserted - removed;
    if (line < depthValid_) depthValid_ = line;
    if (removed != inserted) autoClosed_.clear();
    // Breakpoints after the change move with it; one inside stays on its line,
    // or goes with the lines when they all went.
    for (std::size_t i = 0; i < breakpoints_.size();)
    {
        int& at = breakpoints_[i];
        if (at >= line + removed) at += inserted - removed;
        else if (at >= line && at - line >= inserted)
        {
            if (inserted == 0)
            {
                breakpoints_.erase(breakpoints_.begin() + i);
                breakpointOff_.erase(breakpointOff_.begin() + i);
                continue;
            }
            at = line + inserted - 1;
        }
        ++i;
    }
    if (lineCount() == inserted)
    {
        if (!foldRanges_.empty()) invalidateWrap();
        foldRanges_.clear();
        hlDirty_ = true;
        return;
    }
    const int delta = inserted - removed;
    bool unfolded = false;
    for (FoldRange& fr: foldRanges_)
    {
        if (fr.startLine >= line + removed) fr.startLine += delta;
        else if (fr.startLine > line || (fr.startLine == line && inserted == 0))
        {
            unfolded = unfolded || fr.collapsed;
            fr.collapsed = false;
        }
        if (fr.endLine >= line + removed) fr.endLine += delta;
        else if (fr.endLine >= line)
            fr.endLine = std::max(fr.startLine, line + inserted - 1);
    }
    if (unfolded) invalidateWrap();

    if (hlDirty_ || !highlighter_) return;
    const int before = lineCount() - delta;
    if (static_cast<int>(lineStates_.size()) != before ||
            static_cast<int>(foldDeltas_.size()) != before)
    {
        hlDirty_ = true;
        return;
    }
    spliceLines(lineStates_, line, removed, inserted);
    spliceLines(foldDeltas_, line, removed, inserted);
    int kept = 0;
    for (int start: hlStarts_)
    {
        if (start >= line + removed) hlStarts_[kept++] = start + delta;
        else if (start < line)
            hlStarts_[kept++] = start;
    }
    hlStarts_.resize(kept);
    hlStarts_.push_back(line);
    foldsStale_ = true;
}

void CodeEditor::foldAt(int line)
{
    hiddenDirty_ = true;
    for (auto& fr: foldRanges_)
    {
        if (fr.startLine == line && !fr.collapsed)
        {
            fr.collapsed = true;
            foldToggled.emit(line, true);
            invalidateWrap();
            markDirty();
            return;
        }
    }
}

void CodeEditor::unfoldAt(int line)
{
    hiddenDirty_ = true;
    for (auto& fr: foldRanges_)
    {
        if (fr.startLine == line && fr.collapsed)
        {
            fr.collapsed = false;
            foldToggled.emit(line, false);
            invalidateWrap();
            markDirty();
            return;
        }
    }
}

void CodeEditor::toggleFoldAt(int line)
{
    hiddenDirty_ = true;
    for (auto& fr: foldRanges_)
    {
        if (fr.startLine == line)
        {
            fr.collapsed = !fr.collapsed;
            foldToggled.emit(line, fr.collapsed);
            invalidateWrap();
            markDirty();
            return;
        }
    }
}

bool CodeEditor::isFolded(int line) const
{
    for (auto& fr: foldRanges_)
        if (fr.startLine == line) return fr.collapsed;
    return false;
}

void CodeEditor::foldAll()
{
    hiddenDirty_ = true;
    for (auto& fr: foldRanges_) fr.collapsed = true;
    invalidateWrap();
    markDirty();
}

void CodeEditor::unfoldAll()
{
    hiddenDirty_ = true;
    for (auto& fr: foldRanges_) fr.collapsed = false;
    invalidateWrap();
    markDirty();
}

void CodeEditor::ensureHiddenLines() const
{
    const int lc = lineCount();
    if (!hiddenDirty_ && static_cast<int>(hiddenLines_.size()) == lc) return;
    hiddenLines_.clear();
    hiddenLines_.resize(lc, 0);
    shownLines_.clear();
    bool any = false;
    for (const FoldRange& fr: foldRanges_)
        if (fr.collapsed)
            for (int i = Math::max2(fr.startLine + 1, 0); i <= fr.endLine && i < lc; ++i)
            {
                hiddenLines_[i] = 1;
                any = true;
            }
    allShown_ = !any;
    if (any)
        for (int i = 0; i < lc; ++i)
            if (!hiddenLines_[i]) shownLines_.push_back(i);
    hiddenDirty_ = false;
}

bool CodeEditor::isLineHidden(int line) const
{
    ensureHiddenLines();
    return line >= 0 && line < static_cast<int>(hiddenLines_.size()) && hiddenLines_[line] != 0;
}

void CodeEditor::setBreakpoint(int line, bool on)
{
    for (std::size_t i = 0; i < breakpoints_.size(); ++i)
        if (breakpoints_[i] == line)
        {
            if (!on)
            {
                breakpoints_.erase(breakpoints_.begin() + i);
                breakpointOff_.erase(breakpointOff_.begin() + i);
                markDirty();
            }
            return;
        }
    if (on && line >= 0)
    {
        breakpoints_.push_back(line);
        breakpointOff_.push_back(0);
        markDirty();
    }
}

bool CodeEditor::hasBreakpoint(int line) const
{
    for (int at: breakpoints_)
        if (at == line) return true;
    return false;
}

void CodeEditor::setBreakpointEnabled(int line, bool enabled)
{
    for (size_t i = 0; i < breakpoints_.size(); ++i)
        if (breakpoints_[i] == line && (breakpointOff_[i] != 0) == enabled)
        {
            breakpointOff_[i] = enabled ? 0 : 1;
            markDirty();
        }
}

bool CodeEditor::isBreakpointEnabled(int line) const
{
    for (size_t i = 0; i < breakpoints_.size(); ++i)
        if (breakpoints_[i] == line) return breakpointOff_[i] == 0;
    return false;
}

int CodeEditor::shownLineCount() const
{
    ensureHiddenLines();
    return allShown_ ? lineCount() : static_cast<int>(shownLines_.size());
}

int CodeEditor::lineAtVisualRow(int vRow) const
{
    if (vRow < 0 || vRow >= shownLineCount()) return -1;
    return allShown_ ? vRow : shownLines_[vRow];
}

void CodeEditor::paintBreakpoints(PaintContext& ctx, const Rect& abs)
{
    if (!showBreakpoints_ && executionLine_ < 0) return;
    const float lh = lineHeight();
    if (lh <= 0) return;
    const float bpW = static_cast<float>(breakpointGutterWidth());
    const float columnX = abs.x + gutterW_ - static_cast<float>(foldGutterWidth()) - bpW;
    ctx.pushClip(abs);
    if (executionLine_ >= 0 && executionLine_ < lineCount() && !isLineHidden(executionLine_))
    {
        const float y = abs.y + logicalToVisualRow(executionLine_) * lh - scrollY_;
        ctx.fill.SetColor(255, 205, 65, 45);
        ctx.fill.Rectangle(abs.x + gutterW_, y, abs.w - gutterW_, lh, true);
    }
    for (size_t i = 0; i < breakpoints_.size(); ++i)
    {
        const int line = breakpoints_[i];
        if (line < 0 || line >= lineCount() || isLineHidden(line)) continue;
        const float y = abs.y + logicalToVisualRow(line) * lh - scrollY_;
        if (y + lh < abs.y || y > abs.y + abs.h) continue;
        if (breakpointOff_[i]) ctx.fill.SetColor(130, 130, 138, 255);
        else
            ctx.fill.SetColor(220, 60, 60, 255);
        ctx.fillCircle(columnX + bpW * 0.5f, y + lh * 0.5f, std::min(bpW, lh) * 0.3f);
    }
    if (executionLine_ >= 0 && executionLine_ < lineCount() && !isLineHidden(executionLine_))
    {
        const float y = abs.y + logicalToVisualRow(executionLine_) * lh - scrollY_;
        const float cx = columnX + bpW * 0.5f, cy = y + lh * 0.5f, r = std::min(bpW, lh) * 0.32f;
        ctx.fill.SetColor(255, 205, 65, 255);
        ctx.fillTriangle(cx - r, cy - r, cx - r, cy + r, cx + r, cy);
    }
    ctx.popClip();
}

void CodeEditor::setLineMarks(const ct::Vector<LineMark>& marks)
{
    lineMarks_ = marks;
    markDirty();
}

void CodeEditor::paintLineMarks(PaintContext& ctx, const Rect& abs)
{
    if (lineMarks_.empty()) return;
    const float lh = lineHeight();
    if (lh <= 0) return;
    const Rect gutter = { abs.x, abs.y, gutterW_, abs.h };
    const float x = abs.x + gutterW_ - 4.0f;
    const float top = scrollY_ / lh - 1.0f, bottom = (scrollY_ + abs.h) / lh + 1.0f;
    ctx.pushClip(gutter);
    for (const LineMark& m: lineMarks_)
    {
        if (m.line < 0 || m.line >= lineCount() || isLineHidden(m.line)) continue;
        const float row = static_cast<float>(logicalToVisualRow(m.line));
        if (row < top || row > bottom) continue;
        const float y = abs.y + row * lh - scrollY_;
        if (m.kind == LineMark::Added) ctx.fill.SetColor(95, 199, 122, 255);
        else if (m.kind == LineMark::Changed) ctx.fill.SetColor(106, 168, 240, 255);
        else ctx.fill.SetColor(238, 106, 100, 255);
        // What was removed was above the line: a mark on its edge, not along it.
        if (m.kind == LineMark::Removed) ctx.fill.Triangle(x - 2.0f, y - 4.0f, x + 4.0f, y, x - 2.0f, y + 4.0f, true);
        else ctx.fill.Rectangle(x, y, 3.0f, lh, true);
    }
    ctx.popClip();
}

int CodeEditor::foldGutterWidth() const
{
    return showFolding_ ? 20 : 0;
}

void CodeEditor::paintFoldGutter(PaintContext& ctx, const Rect& abs)
{
    if (!showFolding_ || !highlighter_) return;

    float lh = lineHeight();
    if (lh <= 0) return;
    // Fold icons sit between line numbers and code text
    float fgW = static_cast<float>(foldGutterWidth());
    float gutterX = abs.x + gutterW_ - fgW;

    ctx.pushClip(abs);

    const int firstLine = TextEdit::lineAtVisualRow(static_cast<int>(scrollY_ / lh) - 2);
    const int lastLine = TextEdit::lineAtVisualRow(static_cast<int>((scrollY_ + abs.h) / lh) + 2);
    for (auto& fr: foldRanges_)
    {
        int line = fr.startLine;
        if (line < firstLine || line > lastLine) continue;
        if (isLineHidden(line)) continue; // fold header itself hidden by parent fold

        int vRow = logicalToVisualRow(line);
        float y = abs.y + vRow * lh - scrollY_;

        // Skip if offscreen
        if (y + lh < abs.y || y > abs.y + abs.h) continue;

        float cx = gutterX + fgW * 0.5f;
        float cy = y + lh * 0.5f;
        float sz = 3.5f * fontScale_;

        if (fr.collapsed)
        {
            // Right-pointing chevron ›  (two lines forming >)
            ctx.line.SetColor(180, 180, 190, 220);
            ctx.line.Line2D(cx - sz * 0.5f, cy - sz, cx + sz * 0.5f, cy);
            ctx.line.Line2D(cx + sz * 0.5f, cy, cx - sz * 0.5f, cy + sz);
        }
        else
        {
            // Down-pointing chevron ˅  (two lines forming v)
            ctx.line.SetColor(150, 150, 160, 200);
            ctx.line.Line2D(cx - sz, cy - sz * 0.5f, cx, cy + sz * 0.5f);
            ctx.line.Line2D(cx, cy + sz * 0.5f, cx + sz, cy - sz * 0.5f);
        }
    }

    ctx.popClip();
}

// ── Undo / Redo ──────────────────────────────────────────────────────────────

void CodeEditor::recordInsert(TextPos pos, const String& text, TextPos oldCursor, TextPos newCursor)
{
    if (recording_) return;
    clearRedoStack();
    pushUndo({EditAction::Insert, pos, "", text, oldCursor, newCursor, undoGroup_});
    undoRedoChanged.emit(canUndo(), canRedo());
}

// The letters of a word, and the spaces after it, undo together.
void CodeEditor::recordTyped(TextPos pos, const String& text, TextPos oldCursor, TextPos newCursor)
{
    if (recording_) return;
    clearRedoStack();
    const auto kind = [this](char c) { return c == ' ' ? 1 : isWordChar(c) ? 2 : 0; };
    if (!undoStack_.empty() && undoGroup_ == 0 && !text.empty())
    {
        EditAction& last = undoStack_.back();
        const int typing = kind(text[0]);
        if (last.typed && last.group == 0 && last.newCursor == pos && typing != 0 && typing == kind(last.newText[last.newText.size() - 1]))
        {
            last.newText += text;
            undoBytes_ += text.size();
            last.newCursor = newCursor;
            return;
        }
    }
    pushUndo({ EditAction::Insert, pos, "", text, oldCursor, newCursor, undoGroup_, true });
    undoRedoChanged.emit(canUndo(), canRedo());
}

void CodeEditor::recordDelete(TextPos pos, const String& text, TextPos oldCursor, TextPos newCursor)
{
    if (recording_) return;
    clearRedoStack();
    pushUndo({EditAction::Delete, pos, text, "", oldCursor, newCursor, undoGroup_});
    undoRedoChanged.emit(canUndo(), canRedo());
}

size_t CodeEditor::bytesOf(const EditAction& action)
{
    return sizeof(EditAction) + action.oldText.size() + action.newText.size();
}

// Past the limit the oldest quarter goes, whole groups at a time; the last edit always stays.
void CodeEditor::pushUndo(EditAction&& action)
{
    undoBytes_ += bytesOf(action);
    undoStack_.push_back(static_cast<EditAction&&>(action));
    if (undoLimit_ == 0 || undoBytes_ <= undoLimit_) return;
    const size_t last = undoStack_.size() - 1;
    size_t gone = 0;
    while (gone < last && undoBytes_ > undoLimit_ / 4 * 3)
    {
        size_t end = gone + 1;
        while (undoStack_[gone].group != 0 && end <= last && undoStack_[end].group == undoStack_[gone].group) ++end;
        if (end > last) break;
        for (; gone < end; ++gone) undoBytes_ -= bytesOf(undoStack_[gone]);
    }
    if (gone > 0) undoStack_.erase(undoStack_.begin(), undoStack_.begin() + gone);
}

void CodeEditor::setUndoLimit(size_t bytes)
{
    undoLimit_ = bytes;
}

void CodeEditor::clearRedoStack()
{
    if (!redoStack_.empty())
    {
        redoStack_.clear();
        undoRedoChanged.emit(canUndo(), canRedo());
    }
}

bool CodeEditor::canUndo() const
{
    return !undoStack_.empty();
}
bool CodeEditor::canRedo() const
{
    return !redoStack_.empty();
}

void CodeEditor::clearUndoHistory()
{
    undoStack_.clear();
    undoBytes_ = 0;
    redoStack_.clear();
    undoRedoChanged.emit(false, false);
}

void CodeEditor::undo()
{
    WidgetApp::DeletionHold hold; // (a handler of what the undo emits may take the editor out of the tree)
    if (undoStack_.empty()) return;
    clearExtraCursors();
    // The actions of a group (a replace-all, an indent of several lines) go
    // back together.
    const int group = undoStack_.back().group;
    do
    {
        auto action = undoStack_.back();
        undoStack_.pop_back();
        undoBytes_ -= bytesOf(action);
        recording_ = true;
        applyAction(action, true);
        recording_ = false;
        redoStack_.push_back(action);
    } while (group != 0 && !undoStack_.empty() && undoStack_.back().group == group);
    markDirty();
    undoRedoChanged.emit(canUndo(), canRedo());
}

void CodeEditor::redo()
{
    WidgetApp::DeletionHold hold; // (a handler of what the redo emits may take the editor out of the tree)
    if (redoStack_.empty()) return;
    clearExtraCursors();
    const int group = redoStack_.back().group;
    do
    {
        auto action = redoStack_.back();
        redoStack_.pop_back();
        recording_ = true;
        applyAction(action, false);
        recording_ = false;
        undoBytes_ += bytesOf(action);
        undoStack_.push_back(action);
    } while (group != 0 && !redoStack_.empty() && redoStack_.back().group == group);
    markDirty();
    undoRedoChanged.emit(canUndo(), canRedo());
}

void CodeEditor::applyAction(const EditAction& action, bool isUndo)
{
    // A position an edit recorded can point past what the buffer holds now: the
    // line it was on may have been removed, or the whole buffer replaced. What
    // the action replays is clamped to the current text first, so the edit paths
    // below (deleteSelection, insertTextAtCursor) always index lines_ within it.
    TextPos pos = action.pos;
    TextPos oldCursor = action.oldCursor;
    TextPos newCursor = action.newCursor;
    clampPos(pos);
    clampPos(oldCursor);
    clampPos(newCursor);

    if (isUndo)
    {
        if (action.type == EditAction::Insert)
        {
            // Undo insert = delete the text that was inserted
            cursor_ = pos;
            selAnchor_ = newCursor;
            // Select the inserted text, then delete
            if (cursor_ != selAnchor_) deleteSelection();
            cursor_ = oldCursor;
            selAnchor_ = cursor_;
        }
        else if (action.type == EditAction::Delete)
        {
            // Undo delete = re-insert the deleted text
            cursor_ = pos;
            selAnchor_ = cursor_;
            insertTextAtCursor(action.oldText);
            cursor_ = oldCursor;
            selAnchor_ = cursor_;
        } else {
            // Undo replace = the new text out, the old one back in
            selAnchor_ = pos;
            cursor_ = advance(pos, action.newText);
            clampPos(cursor_);
            if (cursor_ != selAnchor_) deleteSelection();
            cursor_ = pos;
            selAnchor_ = cursor_;
            insertTextAtCursor(action.oldText);
            cursor_ = oldCursor;
            selAnchor_ = cursor_;
        }
    }
    else
    {
        if (action.type == EditAction::Insert)
        {
            cursor_ = pos;
            selAnchor_ = cursor_;
            insertTextAtCursor(action.newText);
            cursor_ = newCursor;
            selAnchor_ = cursor_;
        }
        else if (action.type == EditAction::Delete)
        {
            cursor_ = pos;
            selAnchor_ = pos;
            // Set selection to the text range and delete
            TextPos end = advance(pos, action.oldText);
            clampPos(end);
            selAnchor_ = pos;
            cursor_ = end;
            deleteSelection();
            cursor_ = newCursor;
            selAnchor_ = cursor_;
        } else {
            selAnchor_ = pos;
            cursor_ = advance(pos, action.oldText);
            clampPos(cursor_);
            if (cursor_ != selAnchor_) deleteSelection();
            cursor_ = pos;
            selAnchor_ = cursor_;
            insertTextAtCursor(action.newText);
            cursor_ = newCursor;
            selAnchor_ = cursor_;
        }
    }
    ensureCursorVisible();
    textChanged.emit();
    cursorMoved.emit(cursor_);
}

void CodeEditor::dropStaleExtraCursors()
{
    // Extra cursors whose line the buffer no longer has would be indexed straight
    // into lines_ by the next multi-cursor edit.
    for (ct::Vector<CursorState>::size_type i = extraCursors_.size(); i > 0u; --i)
    {
        const CursorState& state = extraCursors_[i - 1u];
        if (state.pos.line >= lineCount() || state.anchor.line >= lineCount())
            extraCursors_.erase(extraCursors_.begin() + static_cast<int>(i - 1u));
    }
}

// ── Auto-indent ──────────────────────────────────────────────────────────────

String CodeEditor::getLineIndent(int line) const
{
    if (line < 0 || line >= lineCount()) return "";
    const auto& ln = lineAt(line);
    int i = 0;
    while (i < static_cast<int>(ln.size()) && (ln[i] == ' ' || ln[i] == '\t')) i++;
    return ln.substr(0, i);
}

// ── Bracket matching ─────────────────────────────────────────────────────────

CodeEditor::BracketPair CodeEditor::findMatchingBracket(TextPos pos) const
{
    BracketPair result = { { -1, -1 }, { -1, -1 } };

    if (pos.line < 0 || pos.line >= lineCount()) return result;
    const auto& line = lineAt(pos.line);
    if (pos.col < 0 || pos.col >= lineColCount(pos.line)) return result;
    const int byte = static_cast<int>(utf8ByteOffset(line, pos.col));

    char ch = line[byte];
    char match = 0;
    int dir = 0;
    switch (ch)
    {
        case '(':
            match = ')';
            dir = +1;
            break;
        case ')':
            match = '(';
            dir = -1;
            break;
        case '{':
            match = '}';
            dir = +1;
            break;
        case '}':
            match = '{';
            dir = -1;
            break;
        case '[':
            match = ']';
            dir = +1;
            break;
        case ']':
            match = '[';
            dir = -1;
            break;
        default:
            return result;
    }

    result.open = pos;
    int depth = 1;
    int curLine = pos.line;
    int curByte = byte + dir;
    int lc = lineCount();

    while (curLine >= 0 && curLine < lc && depth > 0)
    {
        const auto& ln = lineAt(curLine);
        int len = static_cast<int>(ln.size());

        while (curByte >= 0 && curByte < len && depth > 0)
        {
            char c = ln[curByte];
            if (c == ch) depth++;
            else if (c == match)
                depth--;
            if (depth == 0)
            {
                result.close = { curLine, utf8Length(ln.substr(0, static_cast<size_t>(curByte))) };
                return result;
            }
            curByte += dir;
        }

        curLine += dir;
        if (curLine >= 0 && curLine < lc)
        {
            curByte = (dir > 0) ? 0 : static_cast<int>(lineAt(curLine).size()) - 1;
        }
    }

    result.open = { -1, -1 };
    return result;
}

// Compute pixel X offset for column `col` in `line` using glyph advances.
// This matches addText's rendering exactly — no monospace assumption.
float CodeEditor::colToPixelX(int line, int col) const
{
    if (line < 0 || line >= lineCount()) return 0.0f;
    const auto* font = lastPaintFont_;
    if (!font) return 0.0f;

    float scale = fontScale_;
    const ig::retained::FontGlyph* spaceG = font->findGlyph(' ');
    float spaceAdv = spaceG ? spaceG->advanceX * scale : 8.0f;
    int ts = tabSize();
    if (ts <= 0) ts = 4;

    const String& text = lineAt(line);
    float penX = 0.0f;
    int visCol = 0;
    int curCol = 0;

    for (size_t i = 0; i < text.size() && curCol < col;)
    {
        if (text[i] == '\t')
        {
            int tabW = ts - (visCol % ts);
            penX += tabW * spaceAdv;
            visCol += tabW;
            curCol++;
            i++;
        }
        else if (text[i] == ' ')
        {
            penX += spaceAdv;
            visCol++;
            curCol++;
            i++;
        }
        else
        {
            int seqLen = 1;
            const uint32_t cp = utf8Decode(text.c_str() + i, seqLen);
            const ig::retained::FontGlyph* g = font->findGlyph(cp);
            penX += g ? g->advanceX * scale : spaceAdv;
            visCol++;
            curCol++;
            i += seqLen;
        }
    }
    return penX;
}

// Width of one character at position col in line (for highlight rectangles)
float CodeEditor::colCharWidth(int line, int col) const
{
    if (line < 0 || line >= lineCount()) return 8.0f;
    const auto* font = lastPaintFont_;
    if (!font) return 8.0f;

    float scale = fontScale_;
    const ig::retained::FontGlyph* spaceG = font->findGlyph(' ');
    float spaceAdv = spaceG ? spaceG->advanceX * scale : 8.0f;

    const String& text = lineAt(line);
    int curCol = 0;
    for (size_t i = 0; i < text.size();)
    {
        if (curCol == col)
        {
            if (text[i] == '\t')
            {
                int ts = tabSize();
                if (ts <= 0) ts = 4;
                int visC = visColAt(line, col);
                return (ts - (visC % ts)) * spaceAdv;
            }
            else if (text[i] == ' ')
            {
                return spaceAdv;
            }
            else
            {
                int seqLen = 1;
                const uint32_t cp = utf8Decode(text.c_str() + i, seqLen);
                const ig::retained::FontGlyph* g = font->findGlyph(cp);
                return g ? g->advanceX * scale : spaceAdv;
            }
        }
        i += utf8CharLen(text.c_str() + i);
        curCol++;
    }
    return spaceAdv;
}

void CodeEditor::paintBracketMatch(PaintContext& ctx, const Rect& abs)
{
    if (!showBracketMatch_) return;

    auto bp = findMatchingBracket(cursor_);
    if (bp.open.line < 0)
    {
        if (cursor_.col > 0)
        {
            bp = findMatchingBracket({ cursor_.line, cursor_.col - 1 });
        }
    }
    if (bp.open.line < 0 || bp.close.line < 0) return;

    float lh = lineHeight();
    if (lh <= 0) return;
    float textX = abs.x + gutterW_;
    float pad = Theme::instance().textEditPadding;

    auto drawBracketHighlight = [&](TextPos p)
    {
        if (isLineHidden(p.line)) return;
        int vRow = logicalToVisualRow(p.line);
        float bx = textX + pad + colToPixelX(p.line, p.col) - scrollX_;
        float bw = colCharWidth(p.line, p.col);
        float by = abs.y + vRow * lh - scrollY_;
        if (by + lh < abs.y || by > abs.y + abs.h) return;
        ctx.fill.SetColor(255, 210, 80, 60);
        ctx.fill.Rectangle(bx, by, bw, lh, true);
        ctx.line.SetColor(255, 210, 80, 180);
        ctx.line.Rectangle(bx, by, bw, lh, false);
    };

    drawBracketHighlight(bp.open);
    drawBracketHighlight(bp.close);
}

// ── Visual: current line highlight ───────────────────────────────────────────

void CodeEditor::paintCurrentLineHighlight(PaintContext& ctx, const Rect& abs)
{
    if (!highlightCurrentLine_ || !isFocused()) return;
    if (isLineHidden(cursor_.line)) return;

    float lh = lineHeight();
    if (lh <= 0) return;
    int vRow = logicalToVisualRow(cursor_.line);
    float y = abs.y + vRow * lh - scrollY_;

    if (y + lh < abs.y || y > abs.y + abs.h) return;

    ctx.fill.SetColor(Theme::instance().editor.codeCurrentLine);
    ctx.fill.Rectangle(abs.x + gutterW_, y, abs.w - gutterW_, lh, true);
}

// ── Visual: indent guides ────────────────────────────────────────────────────

void CodeEditor::paintIndentGuides(PaintContext& ctx, const Rect& abs)
{
    if (!showIndentGuides_) return;

    float charW = ctx.font.GetTextWidth(" ");
    float lh = lineHeight();
    if (lh <= 0) return;
    float textX = abs.x + gutterW_;
    int ts = tabSize();
    if (ts <= 0) ts = 4;

    ctx.line.SetColor(55, 60, 70, 120);

    int lc = lineCount();
    for (int line = lineAtVisualRow(std::max(0, static_cast<int>(scrollY_ / lh) - 1)); line < lc;
            line++)
    {
        if (isLineHidden(line)) continue;

        int indent = leadingIndent(lineAt(line));
        int vRow = logicalToVisualRow(line);
        float y = abs.y + vRow * lh - scrollY_;

        if (y + lh < abs.y) continue;
        if (y > abs.y + abs.h) break;

        for (int col = ts; col < indent; col += ts)
        {
            float x = textX + col * charW - scrollX_;
            float dashLen = 2.0f * fontScale_;
            float dashGap = 4.0f * fontScale_;
            for (float dy = dashLen; dy < lh - dashLen; dy += dashGap)
            {
                ctx.line.Line2D(static_cast<int>(x), static_cast<int>(y + dy), static_cast<int>(x),
                        static_cast<int>(y + dy + dashLen));
            }
        }
    }
}

// ── Visual: whitespace indicators ────────────────────────────────────────────

void CodeEditor::paintWhitespace(PaintContext& ctx, const Rect& abs)
{
    if (!showWhitespace_) return;

    const ig::retained::Font* font = ctx.buFont;
    if (!font) return;

    float lh = lineHeight();
    if (lh <= 0) return;
    float scale = fontScale_;
    float textX = abs.x + gutterW_;
    float pad = Theme::instance().textEditPadding;
    int ts = tabSize();
    if (ts <= 0) ts = 4;

    // Space advance — same value addText uses for ' '
    const ig::retained::FontGlyph* spaceGlyph = font->findGlyph(' ');
    float spaceAdv = spaceGlyph ? spaceGlyph->advanceX * scale : 8.0f;

    ctx.fill.SetColor(100, 110, 130, 100);
    ctx.pushClip(abs);

    int lc = lineCount();
    for (int line = lineAtVisualRow(std::max(0, static_cast<int>(scrollY_ / lh) - 1)); line < lc;
            line++)
    {
        if (isLineHidden(line)) continue;

        int vRow = logicalToVisualRow(line);
        float y = abs.y + vRow * lh - scrollY_;

        if (y + lh < abs.y) continue;
        if (y > abs.y + abs.h) break;

        const String& text = lineAt(line);
        if (text.empty()) continue;

        String expanded = expandTabs(text);
        float midY = y + lh * 0.5f;

        // Walk original text, tracking visCol (same as expandTabs),
        // and penX via glyph advances on expanded string (same as addText).
        float penX = textX + pad - scrollX_;
        int visCol = 0;
        size_t ei = 0;

        for (size_t oi = 0; oi < text.size();)
        {
            float charX = penX;

            if (text[oi] == '\t')
            {
                // Compute tab width the SAME way expandTabs does
                int tabSpaces = ts - (visCol % ts);

                float tabEndX = penX + tabSpaces * spaceAdv;

                // Arrow: horizontal line + arrowhead
                float x1 = charX + spaceAdv * 0.3f;
                float x2 = tabEndX - spaceAdv * 0.3f;
                if (x2 > x1)
                {
                    float as = std::min(spaceAdv * 0.25f, 3.0f * scale);
                    ctx.fill.Line2D(x1, midY, x2, midY);
                    ctx.fill.Line2D(x2, midY, x2 - as, midY - as);
                    ctx.fill.Line2D(x2, midY, x2 - as, midY + as);
                }

                penX = tabEndX;
                ei += tabSpaces;
                visCol += tabSpaces;
                oi++;
            }
            else if (text[oi] == ' ')
            {
                penX += spaceAdv;
                ei++;

                float dotR = std::max(1.0f, 1.5f * scale);
                ctx.fillCircle(charX + spaceAdv * 0.5f, midY, dotR);

                visCol++;
                oi++;
            }
            else
            {
                // Regular char: decode from expanded to get exact glyph advance
                if (ei < expanded.size())
                {
                    int seqLen = 1;
                    const uint32_t cp = utf8Decode(expanded.c_str() + ei, seqLen);
                    const ig::retained::FontGlyph* g = font->findGlyph(cp);
                    penX += g ? g->advanceX * scale : spaceAdv;
                    ei += seqLen;
                }

                // Advance original text
                oi += utf8CharLen(text.c_str() + oi);
                visCol++;
            }
        }
    }

    ctx.popClip();
}

// ── Visual: fold scope lines ─────────────────────────────────────────────────

void CodeEditor::paintScopeLines(PaintContext& ctx, const Rect& abs)
{
    if (!showScopeLines_ || foldRanges_.empty()) return;

    float charW = ctx.font.GetTextWidth(" ");
    float lh = lineHeight();
    if (lh <= 0 || charW <= 0) return;
    float textX = abs.x + gutterW_;
    float pad = 4.0f;

    // Colors: cycle through a palette for nested scopes (VS Code style)
    static const Color scopeColors[] = {
        { 90, 105, 180, 70 },  // blue
        { 90, 170, 100, 70 },  // green
        { 190, 160, 70, 70 },  // gold
        { 180, 90, 90, 70 },   // red
        { 90, 160, 180, 70 },  // teal
        { 160, 100, 180, 70 }, // purple
    };
    constexpr int numColors = 6;

    ctx.pushClip(abs);

    // Only the blocks that reach the lines on screen draw anything
    const int firstLine = lineAtVisualRow(std::max(0, static_cast<int>(scrollY_ / lh) - 1));
    int lastLine = lineAtVisualRow(static_cast<int>((scrollY_ + abs.h) / lh) + 1);
    if (lastLine < 0) lastLine = lineCount() - 1; // the text ends before the bottom of the view

    // The innermost block the cursor is in draws its line stronger.
    int active = -1;
    for (int ri = 0; ri < static_cast<int>(foldRanges_.size()); ri++)
    {
        const FoldRange& fr = foldRanges_[ri];
        if (!fr.collapsed && fr.startLine < cursor_.line && fr.endLine >= cursor_.line &&
                (active < 0 || fr.startLine > foldRanges_[active].startLine))
            active = ri;
    }
    // (a block that contains one in sight is in sight too: only these are looked at to find how deep a block is)
    ct::Vector<int>& inSight = scopesInSight_;
    inSight.clear();
    for (int ri = 0; ri < static_cast<int>(foldRanges_.size()); ri++)
        if (foldRanges_[ri].endLine >= firstLine && foldRanges_[ri].startLine <= lastLine) inSight.push_back(ri);
    for (const int ri: inSight)
    {
        auto& fr = foldRanges_[ri];
        if (fr.collapsed) continue;

        // Visual rows of the first and of the last line inside it that are shown
        const int startVis = logicalToVisualRow(fr.startLine + 1);
        const int afterVis = logicalToVisualRow(fr.endLine + 1);
        if (afterVis == startVis) continue;
        const int endVis = logicalToVisualRow(lineAtVisualRow(afterVis - 1));

        float y1 = abs.y + startVis * lh - scrollY_;
        float y2 = abs.y + endVis * lh + lh - scrollY_;

        // Clip to visible area
        float cy1 = std::max(y1, abs.y);
        float cy2 = std::min(y2, abs.y + abs.h);
        if (cy1 >= cy2) continue;

        // Calculate indent of the opening line to position the vertical line
        const String& openLine = lineAt(fr.startLine);
        int indent = leadingIndent(openLine);

        // Determine nesting depth by counting how many ranges contain this one
        int nestDepth = 0;
        for (const int rj: inSight)
        {
            if (rj == ri) continue;
            auto& other = foldRanges_[rj];
            if (other.startLine < fr.startLine && other.endLine > fr.endLine) nestDepth++;
        }

        const Color& sc = scopeColors[nestDepth % numColors];
        ctx.line.SetColor(sc.r, sc.g, sc.b, sc.a);

        float x = textX + pad + indent * charW - scrollX_ + charW * 0.5f;

        // Vertical scope line
        if (ri == active)
        {
            ctx.line.SetColor(Theme::instance().editor.scopeActive);
            ctx.line.Line2D(x + 1.0f, cy1, x + 1.0f, cy2);
        }
        ctx.line.Line2D(x, cy1, x, cy2);
    }

    ctx.popClip();
}

// ── Search ───────────────────────────────────────────────────────────────────

void CodeEditor::showSearchBar()
{
    showBar(Bar::Find);
}

void CodeEditor::showReplaceBar()
{
    showBar(Bar::Replace);
}

void CodeEditor::hideSearchBar()
{
    if (bar_ == Bar::Find || bar_ == Bar::Replace) hideBar();
    searchMatches_.clear();
    searchMatchIdx_ = -1;
    markDirty();
}

// The bytes [start, end) of a line, as the columns every position of the editor is in.
void CodeEditor::addSearchMatch(int line, size_t start, size_t end)
{
    const String& text = lineAt(line);
    int column = 0, length = 0;
    for (size_t i = 0; i < end; ++i)
    {
        if ((static_cast<unsigned char>(text[i]) & 0xC0) == 0x80) continue;
        if (i < start) ++column;
        else ++length;
    }
    searchMatches_.push_back({ line, column });
    searchMatchLengths_.push_back(length);
}

void CodeEditor::rebuildSearchMatches()
{
    searchStale_ = false;
    searchMatches_.clear();
    searchMatchLengths_.clear();
    searchMatchIdx_ = -1;
    if (searchTerm_.empty()) return;

    int lc = lineCount();

    if (searchIsRegex_)
    {
        // ct::Regex operates on a StringView per line - whole-line rather
        // than whole-document, so ^/$ anchor per line and matches never
        // span a line break (matching how the literal search already works).
        unsigned flags = searchCaseSensitive_ ? 0u : ct::Regex::IgnoreCase;
        ct::Regex::Error err;
        ct::Regex re = ct::Regex::compile(searchTerm_, flags, &err);
        if (!re.valid()) return;

        for (int line = 0; line < lc; line++)
        {
            const auto& ln = lineAt(line);
            ct::StringView view(ln.data(), ln.size());
            std::size_t pos = 0;
            bool mustAdvance = false;
            ct::Match m;
            while (pos <= view.size() && re.search(view, &m, pos))
            {
                std::size_t start = m.start();
                std::size_t end = m.end();
                addSearchMatch(line, start, end);
                pos = end;
                if (start == end) ++pos; // avoid looping on a zero-width match
                (void) mustAdvance;
            }
        }
        return;
    }

    for (int line = 0; line < lc; line++)
    {
        const auto& ln = lineAt(line);
        size_t pos = 0;
        while (true)
        {
            size_t found;
            if (searchCaseSensitive_)
            {
                found = ln.find(searchTerm_, pos);
            }
            else
            {
                // Case-insensitive find
                auto it = std::search(ln.begin() + pos, ln.end(), searchTerm_.begin(),
                        searchTerm_.end(),
                        [](char a, char b)
                        {
                            return std::tolower(static_cast<unsigned char>(a)) ==
                                   std::tolower(static_cast<unsigned char>(b));
                        });
                found = (it != ln.end()) ? static_cast<size_t>(it - ln.begin()) : String::npos;
            }
            if (found == String::npos) break;

            if (searchWholeWord_)
            {
                int s = static_cast<int>(found);
                int e = s + static_cast<int>(searchTerm_.size());
                bool wordStart = (s == 0 || !isIdChar(ln[s - 1]));
                bool wordEnd = (e >= static_cast<int>(ln.size()) || !isIdChar(ln[e]));
                if (!wordStart || !wordEnd)
                {
                    pos = found + 1;
                    continue;
                }
            }

            addSearchMatch(line, found, found + searchTerm_.size());
            pos = found + searchTerm_.size(); // matches do not overlap: replacing one would change the other
        }
    }
}

bool CodeEditor::findNext(const String& text, bool caseSensitive, bool wholeWord, bool useRegex)
{
    searchTerm_ = text;
    searchCaseSensitive_ = caseSensitive;
    searchWholeWord_ = wholeWord;
    searchIsRegex_ = useRegex;
    rebuildSearchMatches();
    if (searchMatches_.empty()) return false;

    // Find first match after cursor
    for (int i = 0; i < static_cast<int>(searchMatches_.size()); i++)
    {
        if (searchMatches_[i] >= cursor_)
        {
            searchMatchIdx_ = i;
            cursor_ = searchMatches_[i];
            selAnchor_ = cursor_;
            selAnchor_.col += searchMatchLengths_[i];
            // Swap so cursor is at end
            std::swap(cursor_, selAnchor_);
            ensureCursorVisible();
            markDirty();
            return true;
        }
    }
    // Wrap around
    searchMatchIdx_ = 0;
    cursor_ = searchMatches_[0];
    selAnchor_ = cursor_;
    cursor_.col += searchMatchLengths_[0];
    ensureCursorVisible();
    markDirty();
    return true;
}

bool CodeEditor::findPrev(const String& text, bool caseSensitive, bool wholeWord, bool useRegex)
{
    searchTerm_ = text;
    searchCaseSensitive_ = caseSensitive;
    searchWholeWord_ = wholeWord;
    searchIsRegex_ = useRegex;
    rebuildSearchMatches();
    if (searchMatches_.empty()) return false;

    // The last match before the current one (the selection is the current
    // match, its end is where the cursor sits).
    const TextPos before = hasSelection() ? selectionStart() : cursor_;
    for (int i = static_cast<int>(searchMatches_.size()) - 1; i >= 0; i--) {
        if (searchMatches_[i] < before) {
            searchMatchIdx_ = i;
            selAnchor_ = searchMatches_[i];
            cursor_ = selAnchor_;
            cursor_.col += searchMatchLengths_[i];
            ensureCursorVisible();
            markDirty();
            return true;
        }
    }
    // Wrap around
    int last = static_cast<int>(searchMatches_.size()) - 1;
    searchMatchIdx_ = last;
    selAnchor_ = searchMatches_[last];
    cursor_ = selAnchor_;
    cursor_.col += searchMatchLengths_[last];
    ensureCursorVisible();
    markDirty();
    return true;
}

bool CodeEditor::replaceNext(const String& find, const String& replace, bool caseSensitive,
        bool useRegex, bool wholeWord)
{
    if (hasSelection() && !readOnly_) {
        const String selected = selectedText();
        String replacement;
        bool matches = false;
        if (useRegex) {
            ct::Regex::Error err;
            ct::Regex re = ct::Regex::compile(find, caseSensitive ? 0u : ct::Regex::IgnoreCase, &err);
            matches = re.valid() && re.fullmatch(ct::StringView(selected.data(), selected.size()));
            if (matches) replacement = re.sub(ct::StringView(selected.data(), selected.size()), ct::StringView(replace.data(), replace.size()), 1);
        } else {
            matches = selected.size() == find.size();
            for (size_t i = 0; matches && i < selected.size(); ++i)
                matches = caseSensitive ? selected[i] == find[i]
                                        : std::tolower(static_cast<unsigned char>(selected[i])) == std::tolower(static_cast<unsigned char>(find[i]));
            if (matches) replacement = replace;
        }
        if (matches) replaceRange(selectionStart(), selectionEnd(), replacement);
    }
    return findNext(find, caseSensitive, wholeWord, useRegex);
}

int CodeEditor::replaceAll(const String& find, const String& replace, bool caseSensitive,
        bool useRegex, bool wholeWord)
{
    if (readOnly_) return 0;
    searchTerm_ = find;
    searchCaseSensitive_ = caseSensitive;
    searchWholeWord_ = wholeWord;
    searchIsRegex_ = useRegex;
    rebuildSearchMatches();

    ct::Regex re;
    if (useRegex)
    {
        ct::Regex::Error err;
        re = ct::Regex::compile(find, caseSensitive ? 0u : ct::Regex::IgnoreCase, &err);
        if (!re.valid()) return 0;
    }

    // Bottom to top, so the positions above stay; one undo step for all.
    const TextPos keep = cursor_;
    int count = 0;
    beginUndoGroup();
    for (int i = static_cast<int>(searchMatches_.size()) - 1; i >= 0; i--) {
        TextPos from = searchMatches_[i];
        TextPos to = from;
        to.col += searchMatchLengths_[i];
        String replacement = replace;
        if (useRegex) {
            setSelection(from, to);
            const String matched = selectedText();
            replacement = re.sub(ct::StringView(matched.data(), matched.size()), ct::StringView(replace.data(), replace.size()), 1);
        }
        replaceRange(from, to, replacement);
        count++;
    }
    endUndoGroup();
    searchMatches_.clear();
    searchMatchIdx_ = -1;
    cursor_ = keep;
    clampPos(cursor_);
    selAnchor_ = cursor_;
    markDirty();
    return count;
}

void CodeEditor::paintSearchHighlights(PaintContext& ctx, const Rect& abs)
{
    if (searchStale_ && !searchTerm_.empty()) rebuildSearchMatches();
    if (searchMatches_.empty()) return;

    float lh = lineHeight();
    if (lh <= 0) return;
    float textX = abs.x + gutterW_;
    float pad = Theme::instance().textEditPadding;

    // (the rows of TextEdit, which count the wrapped ones; a row more at each side than what can be seen)
    const int firstLine = TextEdit::lineAtVisualRow(static_cast<int>(scrollY_ / lh) - 2);
    const int lastLine = TextEdit::lineAtVisualRow(static_cast<int>((scrollY_ + abs.h) / lh) + 2);
    for (int idx = 0; idx < static_cast<int>(searchMatches_.size()); idx++)
    {
        auto& m = searchMatches_[idx];
        if (m.line < firstLine || m.line > lastLine || isLineHidden(m.line)) continue;

        const float y = abs.y + logicalToVisualRow(m.line) * lh - scrollY_;
        if (y + lh < abs.y) continue;
        if (y > abs.y + abs.h) break;
        const float from = colToPixelX(m.line, m.col);
        const float x = textX + pad + from - scrollX_;
        const float w = colToPixelX(m.line, m.col + searchMatchLengths_[idx]) - from;

        if (idx == searchMatchIdx_)
        {
            ctx.fill.SetColor(200, 140, 40, 100);
        }
        else
        {
            ctx.fill.SetColor(120, 100, 40, 60);
        }
        ctx.fill.Rectangle(x, y, w, lh, true);
    }
}

// ── Minimap ──────────────────────────────────────────────────────────────────

float CodeEditor::minimapEffectiveWidth() const
{
    return showMinimap_ ? minimapWidth_ : 0.0f;
}

void CodeEditor::paintMinimap(PaintContext& ctx, const Rect& abs)
{
    if (!showMinimap_) return;

    // ── Layout constants ─────────────────────────────────────────────────
    const float mmW = minimapWidth_;
    const float mmX = abs.x + abs.w - mmW;
    const float mmY = abs.y;
    const float mmH = abs.h;
    const float charW = 1.4f;    // px per visual column
    const float lineH = 3.0f;    // px per line (2px content + 1px gap)
    const float contentH = 2.0f; // px of actual colored content per line
    const float leftPad = 4.0f;  // left margin inside minimap
    const float rightPad = 2.0f; // right margin
    const int maxVisCols = static_cast<int>((mmW - leftPad - rightPad) / charW);

    ctx.pushClip({ mmX, mmY, mmW, mmH });

    // ── Background ───────────────────────────────────────────────────────
    const EditorColors& ec = Theme::instance().editor;
    ctx.fill.SetColor(ec.minimapBg);
    ctx.fill.Rectangle(mmX, mmY, mmW, mmH, true);

    // ── Count visible lines (fold-aware) ─────────────────────────────────
    int lc = lineCount();
    if (lc == 0)
    {
        ctx.popClip();
        return;
    }

    const int visLines = shownLineCount();
    if (visLines == 0)
    {
        ctx.popClip();
        return;
    }

    float totalMmContentH = visLines * lineH;

    // ── Scroll offset for minimap ────────────────────────────────────────
    // If total content fits, no scroll. Otherwise, track editor scroll.
    float mmScrollY = 0.0f;
    float totalEditorH = visLines * lineHeight();
    if (totalMmContentH > mmH && totalEditorH > mmH)
    {
        float editorMaxScroll = totalEditorH - mmH;
        float mmMaxScroll = totalMmContentH - mmH;
        float scrollRatio = (editorMaxScroll > 0) ? scrollY_ / editorMaxScroll : 0.0f;
        scrollRatio = std::max(0.0f, std::min(1.0f, scrollRatio));
        mmScrollY = scrollRatio * mmMaxScroll;
    }

    // ── Viewport slider (behind content for layering) ────────────────────
    {
        float viewTopRatio = scrollY_ / (totalEditorH > 0 ? totalEditorH : 1.0f);
        float viewBotRatio = (scrollY_ + abs.h) / (totalEditorH > 0 ? totalEditorH : 1.0f);
        viewTopRatio = std::max(0.0f, std::min(1.0f, viewTopRatio));
        viewBotRatio = std::max(0.0f, std::min(1.0f, viewBotRatio));

        float sliderY = mmY + viewTopRatio * totalMmContentH - mmScrollY;
        float sliderH = (viewBotRatio - viewTopRatio) * totalMmContentH;
        sliderH = std::max(sliderH, 12.0f);

        // Clamp to minimap area
        if (sliderY < mmY)
        {
            sliderH -= (mmY - sliderY);
            sliderY = mmY;
        }
        if (sliderY + sliderH > mmY + mmH) sliderH = mmY + mmH - sliderY;

        if (sliderH > 0)
        {
            ctx.fill.SetColor(ec.minimapSlider);
            ctx.fill.Rectangle(mmX, sliderY, mmW, sliderH, true);
            // Top/bottom border lines
            ctx.line.SetColor(ec.minimapSliderEdge);
            ctx.drawLine(mmX + 2, sliderY, mmX + mmW - 2, sliderY);
            ctx.drawLine(mmX + 2, sliderY + sliderH, mmX + mmW - 2, sliderY + sliderH);
        }
    }

    // ── Ensure highlight state is up-to-date ─────────────────────────────
    if (hlDirty_ && highlighter_)
    {
        reHighlight();
    }

    // ── Render lines ─────────────────────────────────────────────────────
    // Only draw lines visible in the minimap viewport
    int firstMmLine = static_cast<int>(mmScrollY / lineH);
    int lastMmLine = static_cast<int>((mmScrollY + mmH) / lineH) + 1;
    firstMmLine = std::max(0, firstMmLine);
    lastMmLine = std::min(visLines - 1, lastMmLine);

    for (int vi = firstMmLine; vi <= lastMmLine; vi++)
    {
        int logLine = lineAtVisualRow(vi);
        float ly = mmY + vi * lineH - mmScrollY;

        // Skip if off-screen
        if (ly + contentH < mmY || ly > mmY + mmH) continue;

        // Current-line highlight in minimap
        if (logLine == cursor_.line)
        {
            ctx.fill.SetColor(ec.minimapLine);
            ctx.fill.Rectangle(mmX, ly, mmW, lineH, true);
        }

        const String& text = lineAt(logLine);
        if (text.empty()) continue;

        // Get syntax spans
        static const ct::Vector<SyntaxHighlighter::Span> noSpans;
        const ct::Vector<SyntaxHighlighter::Span>& spans =
                (highlighter_ && logLine < static_cast<int>(lineStates_.size())) ? lineSpans(logLine, text).spans : noSpans;

        // Walk characters, compute visual columns, draw colored blocks
        int byteIdx = 0;
        int visCol = 0;
        int textLen = static_cast<int>(text.size());

        // Batch contiguous runs of same color
        Color runColor(0, 0, 0, 0);
        float runStartX = 0;
        int runCols = 0;

        auto flushRun = [&]()
        {
            if (runCols > 0)
            {
                float rx = mmX + leftPad + runStartX * charW;
                float rw = runCols * charW;
                // Clamp to minimap bounds
                if (rx < mmX + mmW - rightPad && rx + rw > mmX + leftPad)
                {
                    if (rx < mmX + leftPad)
                    {
                        rw -= (mmX + leftPad - rx);
                        rx = mmX + leftPad;
                    }
                    if (rx + rw > mmX + mmW - rightPad) rw = mmX + mmW - rightPad - rx;
                    ctx.fill.SetColor(runColor.r, runColor.g, runColor.b, runColor.a);
                    ctx.fill.Rectangle(rx, ly, rw, contentH, true);
                }
                runCols = 0;
            }
        };

        while (byteIdx < textLen && visCol < maxVisCols)
        {
            unsigned char ch = static_cast<unsigned char>(text[byteIdx]);

            if (ch == '\t')
            {
                // Flush current run before gap
                flushRun();
                int tabW = tabSize_ - (visCol % tabSize_);
                visCol += tabW;
                byteIdx++;
                continue;
            }

            if (ch == ' ')
            {
                // Spaces: flush run, skip
                flushRun();
                visCol++;
                byteIdx++;
                continue;
            }

            // Determine color from syntax spans
            Color c(170, 175, 185, 200); // default
            if (highlighter_)
            {
                for (const auto& sp: spans)
                {
                    if (byteIdx >= sp.startCol && byteIdx < sp.endCol)
                    {
                        c = highlighter_->colorFor(sp.type, Theme::instance().isLight());
                        c.a = 200;
                        break;
                    }
                }
            }

            // Extend or start a new run
            if (runCols > 0 && c.r == runColor.r && c.g == runColor.g && c.b == runColor.b &&
                    c.a == runColor.a)
            {
                runCols++;
            }
            else
            {
                flushRun();
                runColor = c;
                runStartX = static_cast<float>(visCol);
                runCols = 1;
            }

            byteIdx += utf8CharLen(text.c_str() + byteIdx);
            visCol++;
        }
        flushRun();
    }

    // ── Separator line ───────────────────────────────────────────────────
    ctx.line.SetColor(ec.minimapEdge);
    ctx.drawLine(mmX, mmY, mmX, mmY + mmH);

    ctx.popClip();
}


// ── Paint ────────────────────────────────────────────────────────────────────

void CodeEditor::paint(PaintContext& ctx)
{
    if (!visible_) return;

    // Highlight again what the edits changed (everything after setText)
    if (highlighter_ && hlDirty_)
    {
        reHighlight();
        foldDeltas_.clear();
        rebuildFoldRanges();
    }
    else if (highlighter_)
    {
        if (!hlStarts_.empty()) reHighlightStale();
        if (foldsStale_) rebuildFoldRanges();
    }

    // Reserve gutter space for fold icons (between line numbers and code)
    extraGutterW_ = static_cast<float>(foldGutterWidth() + breakpointGutterWidth());

    // Shrink editor width to leave room for minimap
    float mmW = minimapEffectiveWidth();
    if (mmW > 0) rect_.w -= mmW;

    Rect abs = absoluteRect();

    // Cache font pointer for helper functions and set scale
    if (overrideFont_) ctx.pushFont(overrideFont_);
    lastPaintFont_ = ctx.buFont;
    ctx.font.scale = fontScale_;

    // What follows the horizontal scroll stays right of the gutter.
    updateGutterWidth(ctx);
    FitClip fit(ctx, abs, gutterW_ + 1.0f, 0.0f);
    updateWrap(ctx);
    const Rect textRect = { abs.x + gutterW_, abs.y, std::max(0.0f, abs.w - gutterW_), abs.h };

    // The service hears of the edits once a frame; a delayed popup opens when due.
    if (client_ && notifiedVersion_ != docVersion_)
    {
        notifiedVersion_ = docVersion_;
        service().documentChanged(languageClient());
    }
    if (completionDueAt_ >= 0.0)
    {
        WidgetApp& app = WidgetApp::instance();
        if (app.clockSeconds() >= completionDueAt_) startCompletion(false, "");
        else app.requestFrameIn(static_cast<float>(completionDueAt_ - app.clockSeconds()) + 0.001f);
    }
    dropStaleSnippet();
    if (snippetActive() && !snippetContains(cursor_)) endSnippet();
    updateSticky();

    paintCurrentLineHighlight(ctx, abs);
    ctx.pushClip(textRect);
    paintIndentGuides(ctx, abs);
    paintScopeLines(ctx, abs);
    paintOccurrences(ctx, abs);
    paintSearchHighlights(ctx, abs);
    ctx.popClip();

    TextEdit::paint(ctx);

    // Restore font scale for overlays (TextEdit::paint resets it)
    ctx.font.scale = fontScale_;

    ctx.pushClip(textRect);
    paintExtraSelections(ctx, abs);
    paintExtraCursors(ctx, abs);
    paintWhitespace(ctx, abs);
    paintBracketMatch(ctx, abs);
    if (snippetActive())
    {
        // The fields still to visit, outlined.
        const Theme& th = Theme::instance();
        const float lh = lineHeight();
        ctx.line.SetColor(th.borderColor);
        for (const SnippetField& f: snippetFields_)
        {
            if (f.number == 0 || f.start.line != f.end.line || isLineHidden(f.start.line)) continue;
            const float y = abs.y + th.textEditPadding + logicalToVisualRow(f.start.line) * lh - scrollY_;
            const float x0 = abs.x + gutterW_ + th.textEditPadding + colToPixelX(f.start.line, f.start.col) - scrollX_;
            const float x1 = abs.x + gutterW_ + th.textEditPadding + colToPixelX(f.end.line, f.end.col) - scrollX_;
            ctx.line.Rectangle(x0 - 1.0f, y, x1 - x0 + 2.0f, lh, false);
        }
    }
    paintCtrlUnderline(ctx, abs);
    ctx.popClip();
    paintDiagnostics(ctx, abs);
    paintFoldGutter(ctx, abs);
    paintBreakpoints(ctx, abs);
    paintLineMarks(ctx, abs);
    paintSticky(ctx, abs);
    paintDiagnosticMarks(ctx, abs);

    // Restore default scale for other widgets
    ctx.font.scale = 1.0f;

    // Restore full width and paint minimap
    if (mmW > 0)
    {
        rect_.w += mmW;
        Rect fullAbs = absoluteRect();
        paintMinimap(ctx, fullAbs);
        // The diagnostics at the minimap's edge too.
        for (const DiagMark& m: diagMarks_)
        {
            ctx.fill.SetColor(m.severity == Severity::Error ? Theme::instance().editor.diagError
                              : m.severity == Severity::Warning ? Theme::instance().editor.diagWarning : Theme::instance().editor.diagInfo);
            ctx.fill.Rectangle(fullAbs.x + fullAbs.w - 3.0f, fullAbs.y + m.y, 3.0f, 2.0f, true);
        }
    }
    if (pendingRevealLine_ >= 0 && lineHeight() > 0.0f)
    {
        // The line a third of the way down, so what follows it is in view.
        const int rows = std::max(1, static_cast<int>(rect_.h / lineHeight()));
        // Below the sticky lines (up to 4) when they are on.
        const int top = logicalToVisualRow(pendingRevealLine_) - (stickyScroll_ && rows / 3 < 4 ? 4 : rows / 3);
        scrollToRow(top > 0 ? top : 0);
        pendingRevealLine_ = -1;
        markDirty();
    }
    {
        // The call the cursor is in: checked once a frame, worked out only when
        // the cursor or its line changed.
        const SigKey key = { cursor_.line, cursor_.col, cursor_.line < lineCount() ? lineAt(cursor_.line).size() : 0u };
        if (key.line != sigKey_.line || key.col != sigKey_.col || key.bytes != sigKey_.bytes)
        {
            sigKey_ = key;
            updateSignature();
        }
    }
    ctx.font.scale = fontScale_;
    if (sigVisible_) paintSignature(ctx, abs);
    if (completionVisible_) paintCompletion(ctx, abs);
    updateHover();
    if (hoverVisible_) paintHover(ctx, abs);
    if (peekVisible_) paintPeek(ctx, abs);
    if (referencesVisible_) paintReferences(ctx, abs);
    if (renameActive_) paintRename(ctx, abs);
    ctx.font.scale = 1.0f;
    if (bar_ != Bar::None) paintBar(ctx, abs);
    if (overrideFont_) ctx.popFont();
}

// ── Key handling ─────────────────────────────────────────────────────────────

void CodeEditor::handleKeyPress(KeyEvent& e)
{
    if (!isEnabledInTree()) return;
    // Multi-cursor: Ctrl+D = add cursor for next occurrence
    if (e.ctrl && e.key == ig::retained::Key::D)
    {
        addCursorForNextOccurrence();
        e.consumed = true;
        return;
    }

    // Escape clears extra cursors
    if (e.key == ig::retained::Key::Escape && !extraCursors_.empty())
    {
        clearExtraCursors();
        e.consumed = true;
        return;
    }

    // Ctrl+Shift+L = select all occurrences
    if (e.ctrl && e.shift && e.key == ig::retained::Key::L)
    {
        selectAllOccurrences();
        e.consumed = true;
        return;
    }

    // Alt+Up/Down = move line up/down
    if (e.alt && !e.ctrl && !e.shift)
    {
        if (e.key == ig::retained::Key::Up)
        {
            moveLineUp();
            e.consumed = true;
            return;
        }
        if (e.key == ig::retained::Key::Down)
        {
            moveLineDown();
            e.consumed = true;
            return;
        }
    }

    // Ctrl+Shift+K = remove line
    if (e.ctrl && e.shift && e.key == ig::retained::Key::K)
    {
        removeLine();
        e.consumed = true;
        return;
    }

    // Ctrl+Shift+D = duplicate line
    if (e.ctrl && e.shift && e.key == ig::retained::Key::D)
    {
        // Ctrl+D without shift is addCursorForNextOccurrence (handled above)
        duplicateLine();
        e.consumed = true;
        return;
    }

    // Ctrl+/ = toggle comment
    if (e.ctrl && e.key == ig::retained::Key::Slash)
    {
        toggleComment();
        e.consumed = true;
        return;
    }

    // ── Multi-cursor: intercept ALL movement/editing keys ────────────────
    // When extra cursors exist, we handle everything here instead of
    // falling through to TextEdit::onKeyPress (which only knows cursor_).
    if (!extraCursors_.empty())
    {
        bool handled = true;
        switch (e.key)
        {
            case ig::retained::Key::Left:
                moveLeft(e.shift, e.ctrl);
                break;
            case ig::retained::Key::Right:
                moveRight(e.shift, e.ctrl);
                break;
            case ig::retained::Key::Up:
                moveUp(1, e.shift);
                break;
            case ig::retained::Key::Down:
                moveDown(1, e.shift);
                break;
            case ig::retained::Key::Home:
                if (e.ctrl) moveTop(e.shift);
                else
                    moveHome(e.shift);
                break;
            case ig::retained::Key::End:
                if (e.ctrl) moveBottom(e.shift);
                else
                    moveEnd(e.shift);
                break;
            case ig::retained::Key::Tab:
                if (!readOnly_)
                {
                    // Insert tab at all cursors (reuse onTextInput path)
                    editAtCursors(
                            [this](int, CursorEdit& edit)
                            {
                                const String unit = typedIndent();
                                if (unit[0] == '\t') edit.text = unit;
                                else edit.text.resize(unit.size() - static_cast<size_t>(visColAt(edit.from.line, edit.from.col)) % unit.size(), ' ');
                            });
                }
                break;
            case ig::retained::Key::Return:
            case ig::retained::Key::KPEnter:
                clearExtraCursors();
                handled = false; // fall through to normal Enter handler
                break;
            case ig::retained::Key::Backspace:
            case ig::retained::Key::Delete:
                handled = false; // fall through to multi-cursor backspace handler below
                break;
            case ig::retained::Key::PageUp:
                moveUp(std::max(1, visibleLineCount() - 1), e.shift);
                break;
            case ig::retained::Key::PageDown:
                moveDown(std::max(1, visibleLineCount() - 1), e.shift);
                break;
            default:
                // Ctrl+A = select all, clears extra cursors
                if (e.ctrl && e.key == ig::retained::Key::A)
                {
                    clearExtraCursors();
                    handled = false;
                    break;
                }
                // Ctrl+C/V/X — fall through to TextEdit
                if (e.ctrl)
                {
                    handled = false;
                    break;
                }
                handled = false;
                break;
        }
        if (handled)
        {
            e.consumed = true;
            return;
        }
    }

    // Enter with auto-indent
    if (autoIndent_ && !readOnly_ &&
            (e.key == ig::retained::Key::Return || e.key == ig::retained::Key::KPEnter))
    {
        // Multi-cursor: clear extras for Enter (too complex to handle per-cursor)
        if (!extraCursors_.empty()) clearExtraCursors();

        insertNewline();
        e.consumed = true;
        return;
    }

    if (extraCursors_.empty() && !readOnly_ && !e.alt && e.key == ig::retained::Key::Tab && !e.ctrl && !e.shift)
    {
        const String unit = typedIndent();
        KeyEvent tab;
        const TextPos at = selectionStart();
        const size_t count = unit[0] == '\t' ? 1 : unit.size() - static_cast<size_t>(visColAt(at.line, at.col)) % unit.size();
        for (size_t i = 0; i < count && i + 1 < sizeof tab.text; ++i) tab.text[i] = unit[0];
        handleTextInput(tab);
        e.consumed = true;
        return;
    }

    if (extraCursors_.empty() && e.ctrl && !e.alt && !e.super)
    {
        if (e.key == ig::retained::Key::Left || e.key == ig::retained::Key::Right)
        {
            if (e.key == ig::retained::Key::Left) moveLeft(e.shift, true);
            else moveRight(e.shift, true);
            e.consumed = true;
            return;
        }
        if (!readOnly_ && !e.shift && (e.key == ig::retained::Key::Backspace || e.key == ig::retained::Key::Delete))
        {
            deleteWord(e.key == ig::retained::Key::Backspace);
            e.consumed = true;
            return;
        }
    }

    if (extraCursors_.empty() && !readOnly_ && !e.ctrl && !e.alt && e.key == ig::retained::Key::Backspace && backspaceIndent())
    {
        e.consumed = true;
        return;
    }

    // Multi-cursor backspace / delete
    if (!extraCursors_.empty() && !readOnly_ && !e.ctrl &&
            (e.key == ig::retained::Key::Backspace || e.key == ig::retained::Key::Delete))
    {
        const bool backward = e.key == ig::retained::Key::Backspace;
        editAtCursors(
                [this, backward](int, CursorEdit& edit)
                {
                    if (edit.from != edit.to) return;
                    TextPos& end = backward ? edit.from : edit.to;
                    if (backward && end.col > 0) end.col = utf8GraphemeStep(lines_[end.line], end.col, false);
                    else if (backward && end.line > 0) end = { end.line - 1, lineColCount(end.line - 1) };
                    else if (!backward && end.col < lineColCount(end.line)) end.col = utf8GraphemeStep(lines_[end.line], end.col, true);
                    else if (!backward && end.line < lineCount() - 1) end = { end.line + 1, 0 };
                });
        e.consumed = true;
        return;
    }

    // The clipboard keys (Ctrl+C / X / V / A, Ctrl+Insert, Shift+Insert, Shift+Delete) are TextClip.hpp's, and one undo step (clipReplaceSelection); they do
    // not go through the recording of Backspace and Delete below (with extra cursors they are TextEdit's, as before, and act on the main cursor)
    if (extraCursors_.empty() && textclip::onKey(*this, e)) return;

    // Record edits for undo
    if (!readOnly_ && !e.ctrl)
    {
        TextPos before = cursor_;

        if (e.key == ig::retained::Key::Backspace || e.key == ig::retained::Key::Delete)
        {
            String deletedText;
            const String& line = lineAt(cursor_.line);
            const size_t byte = utf8ByteOffset(line, cursor_.col);
            if (hasSelection()) deletedText = selectedText();
            else if (e.key == ig::retained::Key::Backspace)
            {
                const size_t from = utf8PrevOffset(line, byte);
                if (cursor_.col > 0) deletedText = line.substr(from, byte - from);
                else if (cursor_.line > 0) deletedText = "\n";
            }
            else if (byte < line.size()) deletedText = line.substr(byte, utf8NextOffset(line, byte) - byte);
            else if (cursor_.line < lineCount() - 1) deletedText = "\n";

            TextEdit::onKeyPress(e);

            if (!deletedText.empty())
            {
                recordDelete(cursor_, deletedText, before, cursor_);
            }
            return;
        }
    }

    TextEdit::onKeyPress(e);
}

void CodeEditor::handleTextInput(KeyEvent& e)
{
    if (!isEnabledInTree()) return;
    if (readOnly_)
    {
        e.consumed = true;
        return;
    }

    const String inputText = e.text;
    if (!extraCursors_.empty() && !inputText.empty())
    {
        editAtCursors([&inputText](int, CursorEdit& edit) { edit.text = inputText; });
        e.consumed = true;
        return;
    }

    const TextPos before = cursor_;
    const TextPos start = selectionStart();
    const String replaced = selectedText();
    TextEdit::onTextInput(e);
    if (inputText.empty()) return;
    if (!replaced.empty()) recordReplace(start, replaced, inputText, before, cursor_);
    else recordTyped(start, inputText, before, cursor_);
    if (inputText == "}") alignClosingBrace(start);
}

// ── Typed edits ──────────────────────────────────────────────────────────────

String CodeEditor::typedIndent() const
{
    if (!typesIndentUnit_ || indentUnit_ <= 0) return "\t";
    String unit;
    unit.resize(static_cast<size_t>(indentUnit_), ' ');
    return unit;
}

bool CodeEditor::isIndentation(int line, int col) const
{
    const String& text = lineAt(line);
    const size_t end = utf8ByteOffset(text, col);
    for (size_t i = 0; i < end; ++i)
        if (text[i] != ' ' && text[i] != '\t') return false;
    return true;
}

// Return keeps the indentation, one level more after an opening brace or a colon. Between two braces the closing one gets a line of its own.
bool CodeEditor::insertNewline()
{
    const TextPos before = cursor_;
    const TextPos start = selectionStart();
    TextPos end = selectionEnd();
    const String indent = utf8Substr(getLineIndent(start.line), 0, start.col);
    const String& line = lineAt(start.line);
    size_t last = utf8ByteOffset(line, start.col);
    while (last > 0 && (line[last - 1] == ' ' || line[last - 1] == '\t')) --last;
    const char opener = last > 0 ? line[last - 1] : '\0';

    String text = "\n" + indent;
    TextPos cursor = { start.line + 1, utf8Length(indent) };
    if (opener == '{' || opener == ':')
    {
        const String unit = typedIndent();
        text += unit;
        cursor.col += static_cast<int>(unit.size());
    }
    if (opener == '{')
    {
        const String& tail = lineAt(end.line);
        size_t next = utf8ByteOffset(tail, end.col);
        const size_t from = next;
        while (next < tail.size() && (tail[next] == ' ' || tail[next] == '\t')) ++next;
        if (next < tail.size() && tail[next] == '}')
        {
            end.col += static_cast<int>(next - from);
            text += "\n" + indent;
        }
    }
    replaceRange(start, end, text);
    cursor_ = cursor;
    clampPos(cursor_);
    selAnchor_ = cursor_;
    if (!undoStack_.empty())
    {
        undoStack_.back().oldCursor = before;
        undoStack_.back().newCursor = cursor_;
    }
    ensureCursorVisible();
    cursorMoved.emit(cursor_);
    return true;
}

// A closing brace that starts its line goes to the indentation of the line that opened it.
bool CodeEditor::alignClosingBrace(TextPos brace)
{
    if (!autoIndent_ || !highlighter_ || brace.col == 0 || !isIndentation(brace.line, brace.col) || inStringOrComment(brace.line, brace.col))
        return false;
    int depth = 0;
    for (int line = brace.line - 1; line >= 0; --line)
    {
        // Lines with no brace are most of them: only the others are looked at with the lexer.
        const String& text = lineAt(line);
        for (size_t i = text.size(); i > 0; --i)
        {
            const char c = text[i - 1];
            if ((c != '{' && c != '}') || inStringOrComment(line, columnOfByte(text, i - 1))) continue;
            if (c == '}') ++depth;
            else if (depth-- == 0)
            {
                const String indent = getLineIndent(line);
                if (indent == utf8Substr(lineAt(brace.line), 0, brace.col)) return false;
                const int group = undoStack_.empty() ? 0 : undoStack_.back().group;
                if (group == 0 && !undoStack_.empty()) undoStack_.back().group = nextGroup_++;
                const int keep = undoGroup_;
                undoGroup_ = undoStack_.empty() ? 0 : undoStack_.back().group;
                replaceRange({ brace.line, 0 }, brace, indent);
                undoGroup_ = keep;
                setCursorPos(brace.line, utf8Length(indent) + 1);
                return true;
            }
        }
    }
    return false;
}

// In an indentation of spaces Backspace goes back one level.
bool CodeEditor::backspaceIndent()
{
    const int unit = typesIndentUnit_ ? indentUnit_ : 0;
    if (unit < 2 || hasSelection() || cursor_.col < 2 || !isIndentation(cursor_.line, cursor_.col)) return false;
    const String& line = lineAt(cursor_.line);
    int count = 0;
    while (count < (cursor_.col - 1) % unit + 1 && line[static_cast<size_t>(cursor_.col - count - 1)] == ' ') ++count;
    if (count < 2) return false;
    replaceRange({ cursor_.line, cursor_.col - count }, cursor_, String());
    ensureCursorVisible();
    return true;
}

void CodeEditor::deleteWord(bool backward)
{
    const TextPos before = cursor_;
    TextPos from = selectionStart(), to = selectionEnd();
    if (from == to)
    {
        if (backward)
        {
            if (from.col == 0 && from.line > 0) from = { from.line - 1, lineColCount(from.line - 1) };
            else
            {
                const String& line = lineAt(from.line);
                while (from.col > 0 && line[utf8ByteOffset(line, from.col) - 1] == ' ') --from.col;
                const TextPos word = findWordStart(from);
                if (word != from) from = word;
                else if (from == to && from.col > 0) --from.col;
            }
        }
        else if (to.col >= lineColCount(to.line) && to.line < lineCount() - 1) to = { to.line + 1, 0 };
        else
        {
            const String& line = lineAt(to.line);
            const int count = lineColCount(to.line);
            const TextPos word = findWordEnd(to);
            if (word != to) to = word;
            else if (to.col < count) ++to.col;
            while (to.col < count && line[utf8ByteOffset(line, to.col)] == ' ') ++to.col;
        }
    }
    if (from == to) return;
    replaceRange(from, to, String());
    if (!undoStack_.empty()) undoStack_.back().oldCursor = before;
    ensureCursorVisible();
}

void CodeEditor::editAtCursors(const ct::Function<void(int index, CursorEdit& edit)>& edit)
{
    dropStaleExtraCursors();
    struct Item
    {
        CursorState cursor;
        int extra;
    };
    ct::Vector<Item> all;
    all.push_back({ { cursor_, selAnchor_ }, -1 });
    for (int i = 0; i < static_cast<int>(extraCursors_.size()); ++i) all.push_back({ extraCursors_[static_cast<size_t>(i)], i });
    ct::sort(all.begin(), all.end(),
            [](const Item& a, const Item& b)
            { return (a.cursor.pos < a.cursor.anchor ? a.cursor.pos : a.cursor.anchor) < (b.cursor.pos < b.cursor.anchor ? b.cursor.pos : b.cursor.anchor); });

    const bool grouped = undoGroup_ != 0;
    if (!grouped) beginUndoGroup();
    // From the last cursor to the first: an edit moves only the ones that are done.
    for (size_t k = all.size(); k-- > 0;)
    {
        const TextPos before = all[k].cursor.pos;
        CursorEdit change;
        change.from = all[k].cursor.pos < all[k].cursor.anchor ? all[k].cursor.pos : all[k].cursor.anchor;
        change.to = all[k].cursor.pos < all[k].cursor.anchor ? all[k].cursor.anchor : all[k].cursor.pos;
        edit(static_cast<int>(k), change);
        selAnchor_ = change.from;
        cursor_ = change.to;
        const String old = selectedText();
        if (old.empty() && change.text.empty())
        {
            all[k].cursor = { change.from, change.from };
            continue;
        }
        if (hasSelection()) deleteSelection();
        cursor_ = change.from;
        if (!change.text.empty())
        {
            lines_[static_cast<size_t>(cursor_.line)].insert(utf8ByteOffset(lines_[static_cast<size_t>(cursor_.line)], cursor_.col), change.text);
            linesChanged(cursor_.line, 1, 1);
            cursor_.col += utf8Length(change.text);
        }
        selAnchor_ = cursor_;
        recordReplace(change.from, old, change.text, before, cursor_);
        all[k].cursor = { cursor_, cursor_ };
        for (size_t done = k + 1; done < all.size(); ++done)
        {
            TextPos& pos = all[done].cursor.pos;
            if (pos.line == change.to.line) pos = { cursor_.line, cursor_.col + pos.col - change.to.col };
            else pos.line -= change.to.line - change.from.line;
            all[done].cursor.anchor = pos;
        }
    }
    if (!grouped) endUndoGroup();

    for (const Item& item: all)
    {
        if (item.extra >= 0)
        {
            extraCursors_[static_cast<size_t>(item.extra)] = item.cursor;
            continue;
        }
        cursor_ = item.cursor.pos;
        selAnchor_ = item.cursor.anchor;
    }
    mergeCursorsIfNeeded();
    ensureCursorVisible();
    markDirty();
    textChanged.emit();
    cursorMoved.emit(cursor_);
}

void CodeEditor::clipReplaceSelection(const String& text)
{
    if (readOnly_) return;
    WidgetApp::DeletionHold hold; // (a handler of what the edit emits may take the editor out of the tree)
    if (hasSelection()) replaceRange(selectionStart(), selectionEnd(), text);
    else if (!text.empty())
        replaceRange(cursor_, cursor_, text);
}

void CodeEditor::onMousePress(MouseEvent& e)
{
    WidgetApp::DeletionHold hold; // (see WidgetApp::DeletionHold)
    if (!isEnabledInTree()) return;
    dismissHover();
    if (renameActive_ && renameRect_.contains(e.x, e.y))
    {
        renameMouse(e);
        e.consumed = true;
        return;
    }
    cancelRename();
    closePeek();
    if (referencesVisible_)
    {
        if (referencesRect_.contains(e.x, e.y))
        {
            const float lh = lineHeight();
            const int row = lh > 0.0f ? static_cast<int>((e.y - referencesRect_.y - 4.0f) / lh) - 1 : -1;
            const int index = referenceFirst_ + row;
            if (row >= 0 && index < static_cast<int>(references_.size()))
            {
                const syntax::Location loc = references_[static_cast<size_t>(index)];
                closeReferences();
                showLocation(loc);
            }
            e.consumed = true;
            return;
        }
        closeReferences();
    }
    if (completionVisible_)
    {
        if (completionMouse(e)) return;
        closeCompletion();
    }
    // The open bar covers the text under it; a click picks its field.
    if (bar_ != Bar::None && barRect_.contains(e.x, e.y))
    {
        const int field = bar_ == Bar::Replace && e.y > barRect_.y + barRect_.h * 0.5f ? 1 : 0;
        if (e.button == 0 && field != barField_)
        {
            clearPreEdit();
            barField_ = field;
            markDirty();
        }
        e.consumed = true;
        return;
    }
    // A click on a sticky line goes to it.
    if (e.button == 0 && !stickyLines_.empty() && e.localY < stickyHeight_ && e.localX >= gutterW_ &&
            e.localX < rect_.w - minimapEffectiveWidth() - barW_)
    {
        const int row = static_cast<int>(e.localY / lineHeight());
        if (row >= 0 && row < static_cast<int>(stickyLines_.size()))
        {
            reveal(stickyLines_[static_cast<size_t>(row)], 0);
            e.consumed = true;
            return;
        }
    }
    // Ctrl+click: the definition of the word under the pointer.
    if (e.button == 0 && e.ctrl && !e.alt && !e.shift && e.localX >= gutterW_)
    {
        const TextPos at = hitTestMouse(e.localX, e.localY);
        if (requestDefinition(false, at.line, at.col))
        {
            ctrlHover_ = false;
            e.consumed = true;
            return;
        }
    }
    if (e.button != 0 && textclip::onMouse(*this, e)) return; // the right button: the menu; the middle one: paste at the click
    // Check minimap click — use full rect (before width shrink)
    if (showMinimap_)
    {
        Rect abs = absoluteRect();
        float mmW = minimapWidth_;
        float mmX = abs.x + abs.w - mmW;
        if (e.x >= mmX && e.x <= abs.x + abs.w)
        {
            minimapDrag_ = true;

            // Count visible lines and compute scroll
            int lc = lineCount();
            int visLines = 0;
            for (int i = 0; i < lc; i++)
            {
                if (!isLineHidden(i)) visLines++;
            }
            float totalEditorH = visLines * lineHeight();
            float totalMmH = visLines * 3.0f; // lineH = 3.0f
            float maxScroll = std::max(0.0f, totalEditorH - abs.h);

            // Map click Y → minimap content position → editor scroll
            float mmScrollY = 0.0f;
            if (totalMmH > abs.h && totalEditorH > abs.h)
            {
                float editorMaxScroll = totalEditorH - abs.h;
                float mmMaxScroll = totalMmH - abs.h;
                float scrollRatio = (editorMaxScroll > 0) ? scrollY_ / editorMaxScroll : 0.0f;
                scrollRatio = std::max(0.0f, std::min(1.0f, scrollRatio));
                mmScrollY = scrollRatio * mmMaxScroll;
            }

            // Click position in minimap content space
            float mmContentY = (e.y - abs.y) + mmScrollY;
            // Convert to line index
            int clickedVisLine = static_cast<int>(mmContentY / 3.0f);
            clickedVisLine = std::max(0, std::min(visLines - 1, clickedVisLine));

            // Scroll editor to center clicked line
            float targetScrollY = clickedVisLine * lineHeight() - abs.h * 0.5f;
            scrollY_ = std::max(0.0f, std::min(maxScroll, targetScrollY));

            markDirty();
            e.consumed = true;
            return;
        }
    }

    // A click in the breakpoint column toggles the line's breakpoint.
    if (showBreakpoints_ && e.button == 0)
    {
        Rect abs = absoluteRect();
        const float bpW = static_cast<float>(breakpointGutterWidth());
        const float bpX = abs.x + gutterW_ - static_cast<float>(foldGutterWidth()) - bpW;
        const float lh = lineHeight();
        if (e.x >= bpX && e.x < bpX + bpW && lh > 0)
        {
            const int clicked = lineAtVisualRow(static_cast<int>((e.y - abs.y + scrollY_) / lh));
            if (clicked >= 0)
            {
                const bool on = !hasBreakpoint(clicked);
                setBreakpoint(clicked, on);
                breakpointToggled.emit(clicked, on);
                e.consumed = true;
                return;
            }
        }
    }

    // Check fold gutter click (fold icons sit between line numbers and code)
    if (showFolding_ && highlighter_)
    {
        Rect abs = absoluteRect();
        float fgW = static_cast<float>(foldGutterWidth());
        float fgX = abs.x + gutterW_ - fgW;
        if (e.x >= fgX && e.x < fgX + fgW)
        {
            float lh = lineHeight();
            if (lh > 0)
            {
                int vRow = static_cast<int>((e.y - abs.y + scrollY_) / lh);
                int lc = lineCount();
                int curVRow = 0;
                int clickedLine = -1;
                for (int i = 0; i < lc; i++)
                {
                    if (isLineHidden(i)) continue;
                    if (curVRow == vRow)
                    {
                        clickedLine = i;
                        break;
                    }
                    curVRow++;
                }
                if (clickedLine >= 0 && clickedLine < lc)
                {
                    toggleFoldAt(clickedLine);
                    e.consumed = true;
                    return;
                }
            }
        }
    }

    // Alt+Click = add extra cursor; Alt+drag a column selection
    if (e.alt)
    {
        columnDrag_ = e.button == 0;
        columnAnchor_ = hitTestMouse(e.localX, e.localY);
        // Use hitTest logic: compute line/col from click position
        Rect abs = absoluteRect();
        float localX = e.x - abs.x;
        float localY = e.y - abs.y;
        int vRow = static_cast<int>((localY + scrollY_) / lineHeight());
        vRow = std::max(0, vRow);
        // Convert vRow to logical line
        int lc = lineCount();
        int curVRow = 0;
        int clickedLine = 0;
        for (int i = 0; i < lc; i++)
        {
            if (isLineHidden(i)) continue;
            if (curVRow == vRow)
            {
                clickedLine = i;
                break;
            }
            curVRow++;
            clickedLine = i;
        }
        // Approximate col from X using colToPixelX
        float textX = gutterW_ + Theme::instance().textEditPadding - scrollX_;
        int maxCol = lineColCount(clickedLine);
        int bestCol = maxCol;
        for (int c = 0; c <= maxCol; c++)
        {
            float px = textX + colToPixelX(clickedLine, c);
            if (px > localX)
            {
                bestCol = std::max(0, c - 1);
                break;
            }
        }
        addCursor(clickedLine, bestCol);
        e.consumed = true;
        return;
    }

    // Normal click clears extra cursors
    if (!extraCursors_.empty()) clearExtraCursors();

    TextEdit::onMousePress(e);
}

void CodeEditor::onMouseRelease(MouseEvent& e)
{
    columnDrag_ = false;
    if (minimapDrag_)
    {
        minimapDrag_ = false;
        e.consumed = true;
        return;
    }
    TextEdit::onMouseRelease(e);
}

void CodeEditor::onMouseMove(MouseEvent& e)
{
    if (!isEnabledInTree()) return;
    if (minimapDrag_ && showMinimap_)
    {
        Rect abs = absoluteRect();

        int lc = lineCount();
        int visLines = 0;
        for (int i = 0; i < lc; i++)
        {
            if (!isLineHidden(i)) visLines++;
        }
        float totalEditorH = visLines * lineHeight();
        float totalMmH = visLines * 3.0f;
        float maxScroll = std::max(0.0f, totalEditorH - abs.h);

        float mmScrollY = 0.0f;
        if (totalMmH > abs.h && totalEditorH > abs.h)
        {
            float editorMaxScroll = totalEditorH - abs.h;
            float mmMaxScroll = totalMmH - abs.h;
            float scrollRatio = (editorMaxScroll > 0) ? scrollY_ / editorMaxScroll : 0.0f;
            scrollRatio = std::max(0.0f, std::min(1.0f, scrollRatio));
            mmScrollY = scrollRatio * mmMaxScroll;
        }

        float mmContentY = (e.y - abs.y) + mmScrollY;
        int clickedVisLine = static_cast<int>(mmContentY / 3.0f);
        clickedVisLine = std::max(0, std::min(visLines - 1, clickedVisLine));

        float targetScrollY = clickedVisLine * lineHeight() - abs.h * 0.5f;
        scrollY_ = std::max(0.0f, std::min(maxScroll, targetScrollY));

        markDirty();
        e.consumed = true;
        return;
    }
    if (columnDrag_)
    {
        const TextPos head = hitTestMouse(e.localX, e.localY);
        if (head != columnAnchor_) setColumnSelection(columnAnchor_, head);
        e.consumed = true;
        return;
    }
    // Ctrl held: the word under the pointer is underlined, a link to its definition.
    {
        bool over = false;
        if (e.ctrl && e.localX >= gutterW_)
        {
            const TextPos at = hitTestMouse(e.localX, e.localY);
            HoverContext h;
            if (hoverContextAt(at.line, at.col, h))
            {
                over = true;
                if (!ctrlHover_ || ctrlLine_ != h.line || ctrlStart_ != h.wordStart)
                {
                    ctrlLine_ = h.line;
                    ctrlStart_ = h.wordStart;
                    ctrlEnd_ = h.wordEnd;
                    markDirty();
                }
            }
        }
        if (ctrlHover_ != over) markDirty();
        ctrlHover_ = over;
    }
    TextEdit::onMouseMove(e);
    trackHover(e);
}

void CodeEditor::onMouseLeave()
{
    if (ctrlHover_) markDirty();
    ctrlHover_ = false;
    dismissHover();
    TextEdit::onMouseLeave();
}

// ═════════════════════════════════════════════════════════════════════════════
//  Movement API
// ═════════════════════════════════════════════════════════════════════════════

void CodeEditor::moveLeft(bool select, bool wordMode)
{
    auto move = [&](TextPos& pos, TextPos& anchor)
    {
        bool hadSel = (pos != anchor);
        if (!select && hadSel)
        {
            // Collapse to selection start (VSCode behavior)
            TextPos s = pos < anchor ? pos : anchor;
            pos = s;
            anchor = pos;
            return;
        }
        if (wordMode)
        {
            TextPos ws = findWordStart(pos);
            if (ws == pos && pos.col > 0)
            {
                pos.col--;
                ws = findWordStart(pos);
            }
            pos = ws;
        }
        else
        {
            if (pos.col > 0) pos.col--;
            else if (pos.line > 0)
            {
                pos.line--;
                pos.col = lineColCount(pos.line);
            }
        }
        if (!select) anchor = pos;
    };
    move(cursor_, selAnchor_);
    for (auto& ec: extraCursors_) move(ec.pos, ec.anchor);
    mergeCursorsIfNeeded();
    ensureCursorVisible();
    markDirty();
    cursorMoved.emit(cursor_);
}

void CodeEditor::moveRight(bool select, bool wordMode)
{
    int lc = lineCount();
    auto move = [&](TextPos& pos, TextPos& anchor)
    {
        bool hadSel = (pos != anchor);
        if (!select && hadSel)
        {
            // Collapse to selection end (VSCode behavior)
            TextPos e = pos > anchor ? pos : anchor;
            pos = e;
            anchor = pos;
            return;
        }
        if (wordMode)
        {
            TextPos we = findWordEnd(pos);
            if (we == pos && pos.col < lineColCount(pos.line))
            {
                pos.col++;
                we = findWordEnd(pos);
            }
            pos = we;
        }
        else
        {
            if (pos.col < lineColCount(pos.line)) pos.col++;
            else if (pos.line < lc - 1)
            {
                pos.line++;
                pos.col = 0;
            }
        }
        if (!select) anchor = pos;
    };
    move(cursor_, selAnchor_);
    for (auto& ec: extraCursors_) move(ec.pos, ec.anchor);
    mergeCursorsIfNeeded();
    ensureCursorVisible();
    markDirty();
    cursorMoved.emit(cursor_);
}

void CodeEditor::moveUp(int amount, bool select)
{
    auto move = [&](TextPos& pos, TextPos& anchor)
    {
        bool hadSel = (pos != anchor);
        if (!select && hadSel)
        {
            TextPos s = pos < anchor ? pos : anchor;
            pos = s;
            anchor = pos;
            return;
        }
        pos.line = std::max(0, pos.line - amount);
        pos.col = std::min(pos.col, lineColCount(pos.line));
        if (!select) anchor = pos;
    };
    move(cursor_, selAnchor_);
    for (auto& ec: extraCursors_) move(ec.pos, ec.anchor);
    mergeCursorsIfNeeded();
    ensureCursorVisible();
    markDirty();
    cursorMoved.emit(cursor_);
}

void CodeEditor::moveDown(int amount, bool select)
{
    int lc = lineCount();
    auto move = [&](TextPos& pos, TextPos& anchor)
    {
        bool hadSel = (pos != anchor);
        if (!select && hadSel)
        {
            TextPos e = pos > anchor ? pos : anchor;
            pos = e;
            anchor = pos;
            return;
        }
        pos.line = std::min(lc - 1, pos.line + amount);
        pos.col = std::min(pos.col, lineColCount(pos.line));
        if (!select) anchor = pos;
    };
    move(cursor_, selAnchor_);
    for (auto& ec: extraCursors_) move(ec.pos, ec.anchor);
    mergeCursorsIfNeeded();
    ensureCursorVisible();
    markDirty();
    cursorMoved.emit(cursor_);
}

void CodeEditor::moveHome(bool select)
{
    auto move = [&](TextPos& pos, TextPos& anchor)
    {
        pos.col = 0;
        if (!select) anchor = pos;
    };
    move(cursor_, selAnchor_);
    for (auto& ec: extraCursors_) move(ec.pos, ec.anchor);
    mergeCursorsIfNeeded();
    markDirty();
    cursorMoved.emit(cursor_);
}

void CodeEditor::moveEnd(bool select)
{
    auto move = [&](TextPos& pos, TextPos& anchor)
    {
        pos.col = lineColCount(pos.line);
        if (!select) anchor = pos;
    };
    move(cursor_, selAnchor_);
    for (auto& ec: extraCursors_) move(ec.pos, ec.anchor);
    mergeCursorsIfNeeded();
    markDirty();
    cursorMoved.emit(cursor_);
}

void CodeEditor::moveTop(bool select)
{
    cursor_ = { 0, 0 };
    if (!select) selAnchor_ = cursor_;
    extraCursors_.clear();
    ensureCursorVisible();
    markDirty();
    cursorMoved.emit(cursor_);
}

void CodeEditor::moveBottom(bool select)
{
    int lc = lineCount();
    cursor_ = { lc - 1, lineColCount(lc - 1) };
    if (!select) selAnchor_ = cursor_;
    extraCursors_.clear();
    ensureCursorVisible();
    markDirty();
    cursorMoved.emit(cursor_);
}

// ═════════════════════════════════════════════════════════════════════════════
//  Line operations
// ═════════════════════════════════════════════════════════════════════════════

void CodeEditor::moveLineUp()
{
    if (readOnly_ || cursor_.line <= 0) return;
    int ln = cursor_.line;
    const TextPos before = cursor_;
    const String old = lines_[ln - 1] + "\n" + lines_[ln];
    std::swap(lines_[ln], lines_[ln - 1]);
    linesChanged(ln - 1, 2, 2);
    swapLineMarkers(ln - 1, ln);
    cursor_.line--;
    selAnchor_ = cursor_;
    recordReplace({ ln - 1, 0 }, old, lines_[ln - 1] + "\n" + lines_[ln], before, cursor_);
    ensureCursorVisible();
    markDirty();
    textChanged.emit();
}

void CodeEditor::moveLineDown()
{
    if (readOnly_ || cursor_.line >= lineCount() - 1) return;
    int ln = cursor_.line;
    const TextPos before = cursor_;
    const String old = lines_[ln] + "\n" + lines_[ln + 1];
    std::swap(lines_[ln], lines_[ln + 1]);
    linesChanged(ln, 2, 2);
    swapLineMarkers(ln, ln + 1);
    cursor_.line++;
    selAnchor_ = cursor_;
    recordReplace({ ln, 0 }, old, lines_[ln] + "\n" + lines_[ln + 1], before, cursor_);
    ensureCursorVisible();
    markDirty();
    textChanged.emit();
}

void CodeEditor::removeLine()
{
    if (readOnly_) return;
    const int ln = cursor_.line;
    const int lc = lineCount();
    const TextPos oldCursor = cursor_;

    // What the removal takes away, described so that undo can put it back by
    // inserting text at a position the buffer has after the erase: the line plus
    // the break that followed it, or - for the last line, which has no break to
    // take with it - a break plus the line, appended to the line before it. No
    // action is ever recorded with a line index the buffer no longer holds.
    TextPos removedAt = { ln, 0 };
    String removed;
    const bool recorded = ln >= 0 && ln < lc;
    if (recorded)
    {
        removed = lines_[ln];
        if (lc <= 1)
        {
            removedAt = { 0, 0 }; // the only line: it is only cleared
        }
        else if (ln + 1 < lc)
        {
            removed.push_back('\n');
        }
        else
        {
            removedAt = { ln - 1, lineColCount(ln - 1) };
            String withBreak = "\n";
            withBreak.append(removed);
            removed = withBreak;
        }
    }

    if (lc <= 1)
    {
        lines_[0].clear();
        cursor_ = { 0, 0 };
        linesChanged(0, 1, 1);
    }
    else
    {
        lines_.erase(lines_.begin() + ln);
        linesChanged(ln, 1, 0);
        if (cursor_.line >= lineCount()) cursor_.line = lineCount() - 1;
        cursor_.col = std::min(cursor_.col, lineColCount(cursor_.line));
    }
    selAnchor_ = cursor_;
    if (recorded) recordDelete(removedAt, removed, oldCursor, cursor_);

    markDirty();
    textChanged.emit();
}

void CodeEditor::duplicateLine()
{
    if (readOnly_) return;
    int ln = cursor_.line;
    const TextPos before = cursor_;
    const String copy = lines_[ln];
    lines_.insert(lines_.begin() + ln + 1, copy);
    linesChanged(ln + 1, 0, 1);
    cursor_.line++;
    selAnchor_ = cursor_;
    recordInsert({ ln, lineColCount(ln) }, "\n" + copy, before, cursor_);
    markDirty();
    textChanged.emit();
}

void CodeEditor::indent()
{
    if (readOnly_) return;
    if (hasSelection() && selectionStart().line != selectionEnd().line) {
        indentSelection();
        return;
    }
    const TextPos keep = cursor_;
    const String unit = typedIndent();
    replaceRange({cursor_.line, 0}, {cursor_.line, 0}, unit);
    cursor_ = {keep.line, keep.col + static_cast<int>(unit.size())};
    selAnchor_ = cursor_;
}

void CodeEditor::unindent()
{
    if (readOnly_) return;
    if (hasSelection() && selectionStart().line != selectionEnd().line) {
        unindentSelection();
        return;
    }
    const TextPos keep = cursor_;
    const int ln = cursor_.line;
    int removed = 0;
    if (!lines_[ln].empty() && lines_[ln][0] == '\t') removed = 1;
    else
        while (removed < tabSize_ && removed < static_cast<int>(lines_[ln].size()) && lines_[ln][removed] == ' ') removed++;
    if (removed == 0) return;
    replaceRange({ln, 0}, {ln, removed}, "");
    cursor_ = {keep.line, std::max(0, keep.col - removed)};
    selAnchor_ = cursor_;
}

String CodeEditor::commentPrefix() const
{
    if (highlighter_)
    {
        String name = highlighter_->languageName();
        if (name == "Python") return "# ";
        if (name == "Lua") return "-- ";
        if (name == "Blitz") return "; ";
    }
    return "// ";
}

void CodeEditor::toggleComment()
{
    if (readOnly_) return;
    const TextPos start = selectionStart(), end = selectionEnd();
    // A selection ending at the start of a line does not include that line.
    const int last = end.col == 0 && end.line > start.line ? end.line - 1 : end.line;
    const String prefix = commentPrefix();
    const String mark = prefix.substr(0, prefix.size() - 1);
    size_t column = String::npos;
    bool commented = true;
    for (int ln = start.line; ln <= last; ++ln)
    {
        const size_t text = lines_[ln].find_first_not_of(" \t");
        if (text == String::npos) continue;
        if (text < column) column = text;
        commented = commented && lines_[ln].compare(text, mark.size(), mark) == 0;
    }
    if (column == String::npos) return;

    TextPos cursor = cursor_, anchor = selAnchor_;
    const bool selected = hasSelection();
    beginUndoGroup();
    for (int ln = start.line; ln <= last; ++ln)
    {
        const size_t text = lines_[ln].find_first_not_of(" \t");
        if (text == String::npos) continue;
        // Uncommented lines get the mark in one column, the least indented one's.
        const int at = static_cast<int>(commented ? text : column);
        const int length = static_cast<int>(!commented ? prefix.size() : lines_[ln].compare(text, prefix.size(), prefix) == 0 ? prefix.size() : mark.size());
        if (commented) replaceRange({ ln, at }, { ln, at + length }, String());
        else replaceRange({ ln, at }, { ln, at }, prefix);
        for (TextPos* pos: { &cursor, &anchor })
        {
            if (pos->line != ln || pos->col < at || (pos->col == 0 && selected)) continue;
            pos->col = commented ? Math::max2(at, pos->col - length) : pos->col + length;
        }
    }
    endUndoGroup();
    cursor_ = cursor;
    selAnchor_ = anchor;
    clampPos(cursor_);
    clampPos(selAnchor_);
    markDirty();
    cursorMoved.emit(cursor_);
}

// ═════════════════════════════════════════════════════════════════════════════
//  Word utilities
// ═════════════════════════════════════════════════════════════════════════════

bool CodeEditor::isWordChar(char c) const
{
    const unsigned char byte = static_cast<unsigned char>(c);
    return byte >= 0x80 || std::isalnum(byte) || c == '_';
}

TextEdit::TextPos CodeEditor::findWordStart(TextPos pos) const
{
    clampPos(pos);
    if (pos.col <= 0) return pos;
    const String& line = lineAt(pos.line);
    size_t byte = utf8ByteOffset(line, pos.col);
    if (byte == 0) return pos;
    // Move back over word chars
    while (byte > 0 && isWordChar(line[byte - 1])) byte--;
    // Convert byte offset to codepoint offset
    return { pos.line, utf8Length(line.c_str(), byte) };
}

TextEdit::TextPos CodeEditor::findWordEnd(TextPos pos) const
{
    clampPos(pos);
    const String& line = lineAt(pos.line);
    int maxCol = lineColCount(pos.line);
    if (pos.col >= maxCol) return pos;
    size_t byte = utf8ByteOffset(line, pos.col);
    size_t len = line.size();
    // Move forward over word chars
    while (byte < len && isWordChar(line[byte])) byte++;
    return { pos.line, utf8Length(line.c_str(), byte) };
}

// ═════════════════════════════════════════════════════════════════════════════
//  Multi-cursor
// ═════════════════════════════════════════════════════════════════════════════

void CodeEditor::addCursor(int line, int col)
{
    TextPos p{ line, col };
    clampPos(p);
    extraCursors_.push_back({ p, p });
    mergeCursorsIfNeeded();
    markDirty();
}

void CodeEditor::addCursorForNextOccurrence()
{
    String sel = selectedText();
    if (sel.empty())
    {
        // Select the word under cursor
        TextPos ws = findWordStart(cursor_);
        TextPos we = findWordEnd(cursor_);
        if (ws == we) return;
        selAnchor_ = ws;
        cursor_ = we;
        markDirty();
        return;
    }

    // Search for next occurrence after the last cursor's selection
    TextPos searchFrom = cursor_;
    if (!extraCursors_.empty())
    {
        // Use the last extra cursor's end as search start
        auto& last = extraCursors_.back();
        TextPos lastEnd = last.pos > last.anchor ? last.pos : last.anchor;
        if (lastEnd > searchFrom) searchFrom = lastEnd;
    }

    // Search through text
    int lc = lineCount();
    for (int pass = 0; pass < 2; pass++)
    {
        int startLine = (pass == 0) ? searchFrom.line : 0;
        int endLine = (pass == 0) ? lc : searchFrom.line + 1;
        for (int i = startLine; i < endLine; i++)
        {
            const String& line = lineAt(i);
            int startCol = (i == searchFrom.line && pass == 0) ? searchFrom.col : 0;
            size_t startByte = utf8ByteOffset(line, startCol);
            size_t selLen = sel.size();
            size_t found = line.find(sel, startByte);
            if (found != String::npos)
            {
                // Convert byte pos to col
                int foundCol = 0;
                size_t b = 0;
                while (b < found)
                {
                    b += utf8CharLen(line.c_str() + b);
                    foundCol++;
                }
                int foundEndCol = foundCol + utf8Length(sel);
                // Check it's not already a cursor
                TextPos ns{ i, foundCol }, ne{ i, foundEndCol };
                bool duplicate = (selectionStart() == ns && selectionEnd() == ne);
                for (auto& ec: extraCursors_)
                {
                    TextPos es = ec.pos < ec.anchor ? ec.pos : ec.anchor;
                    TextPos ee = ec.pos > ec.anchor ? ec.pos : ec.anchor;
                    if (es == ns && ee == ne)
                    {
                        duplicate = true;
                        break;
                    }
                }
                if (!duplicate)
                {
                    extraCursors_.push_back({ ne, ns });
                    markDirty();
                    return;
                }
            }
        }
    }
}

void CodeEditor::selectAllOccurrences()
{
    String sel = selectedText();
    if (sel.empty()) return;

    extraCursors_.clear();
    int lc = lineCount();
    bool first = true;
    for (int i = 0; i < lc; i++)
    {
        const String& line = lineAt(i);
        size_t pos = 0;
        while ((pos = line.find(sel, pos)) != String::npos)
        {
            int col = 0;
            size_t b = 0;
            while (b < pos)
            {
                b += utf8CharLen(line.c_str() + b);
                col++;
            }
            int endCol = col + utf8Length(sel);
            TextPos s{ i, col }, e{ i, endCol };
            if (first)
            {
                selAnchor_ = s;
                cursor_ = e;
                first = false;
            }
            else
            {
                extraCursors_.push_back({ e, s });
            }
            pos += sel.size();
        }
    }
    markDirty();
}

void CodeEditor::clearExtraCursors()
{
    extraCursors_.clear();
    markDirty();
}

TextEdit::TextPos CodeEditor::cursorPosAt(int idx) const
{
    if (idx == 0) return cursor_;
    int ei = idx - 1;
    if (ei >= 0 && ei < static_cast<int>(extraCursors_.size())) return extraCursors_[ei].pos;
    return cursor_;
}

bool CodeEditor::anyCursorHasSelection() const
{
    if (hasSelection()) return true;
    for (auto& ec: extraCursors_)
        if (ec.pos != ec.anchor) return true;
    return false;
}

bool CodeEditor::allCursorsHaveSelection() const
{
    if (!hasSelection()) return false;
    for (auto& ec: extraCursors_)
        if (ec.pos == ec.anchor) return false;
    return true;
}

void CodeEditor::mergeCursorsIfNeeded()
{
    // Sort extra cursors by position
    std::sort(extraCursors_.begin(), extraCursors_.end(),
            [](const CursorState& a, const CursorState& b) { return a.pos < b.pos; });

    // Remove duplicates that overlap with primary cursor
    auto it = std::remove_if(extraCursors_.begin(), extraCursors_.end(),
            [this](const CursorState& ec) { return ec.pos == cursor_; });
    extraCursors_.erase(it, extraCursors_.end());

    // Remove mutual duplicates
    for (size_t i = 1; i < extraCursors_.size();)
    {
        if (extraCursors_[i].pos == extraCursors_[i - 1].pos)
        {
            extraCursors_.erase(extraCursors_.begin() + static_cast<ptrdiff_t>(i));
        }
        else
        {
            i++;
        }
    }
}

void CodeEditor::applyToCursors(ct::Function<void(TextPos& pos, TextPos& anchor)> fn)
{
    fn(cursor_, selAnchor_);
    for (auto& ec: extraCursors_) fn(ec.pos, ec.anchor);
    mergeCursorsIfNeeded();
}

// ── Multi-cursor paint ───────────────────────────────────────────────────────

void CodeEditor::paintExtraCursors(PaintContext& ctx, const Rect& abs)
{
    if (extraCursors_.empty()) return;
    if (!isFocused() || readOnly_) return;
    if (blinkTimer_ >= 0.5f) return;

    const auto& t = Theme::instance();
    float pad = t.textEditPadding;
    float textX = abs.x + gutterW_;

    for (auto& ec: extraCursors_)
    {
        int vRow = logicalToVisualRow(ec.pos.line);
        float cy = abs.y + vRow * lineHeight() - scrollY_;
        if (cy + lineHeight() < abs.y || cy > abs.y + abs.h) continue;

        float cx = textX + pad + colToPixelX(ec.pos.line, ec.pos.col) - scrollX_;
        if (cx >= textX && cx <= abs.x + abs.w)
        {
            ctx.line.SetColor(t.textColor.r, t.textColor.g, t.textColor.b, t.textColor.a);
            ctx.line.Line2D(static_cast<int>(cx), static_cast<int>(cy + 1), static_cast<int>(cx),
                    static_cast<int>(cy + lineHeight() - 1));
        }
    }
}

void CodeEditor::paintExtraSelections(PaintContext& ctx, const Rect& abs)
{
    if (extraCursors_.empty()) return;
    if (!isFocused()) return;

    const auto& t = Theme::instance();
    float pad = t.textEditPadding;
    float textX = abs.x + gutterW_;

    for (auto& ec: extraCursors_)
    {
        if (ec.pos == ec.anchor) continue;
        TextPos s = ec.pos < ec.anchor ? ec.pos : ec.anchor;
        TextPos e = ec.pos > ec.anchor ? ec.pos : ec.anchor;

        for (int i = s.line; i <= e.line; i++)
        {
            int vRow = logicalToVisualRow(i);
            float ly = abs.y + vRow * lineHeight() - scrollY_;
            if (ly + lineHeight() < abs.y || ly > abs.y + abs.h) continue;

            int selS = (i == s.line) ? s.col : 0;
            int selE = (i == e.line) ? e.col : lineColCount(i);
            if (selS >= selE) continue;

            float sx1 = textX + pad + colToPixelX(i, selS) - scrollX_;
            float sx2 = textX + pad + colToPixelX(i, selE) - scrollX_;
            if (i < e.line) sx2 += 6; // trailing newline visual
            float cx1 = std::max(sx1, textX);
            float cx2 = std::min(sx2, abs.x + abs.w);
            if (cx1 < cx2)
            {
                ctx.fill.SetColor(t.selectionColor.r, t.selectionColor.g, t.selectionColor.b,
                        t.selectionColor.a);
                ctx.fill.Rectangle(static_cast<int>(cx1), static_cast<int>(ly),
                        static_cast<int>(cx2 - cx1), static_cast<int>(lineHeight()), true);
            }
        }
    }
}

// ═════════════════════════════════════════════════════════════════════════════
//  Symbols and reveal
// ═════════════════════════════════════════════════════════════════════════════

const ct::Vector<ig::syntax::Symbol>& CodeEditor::symbols() const
{
    return symbolIndex_.update(lines_, highlighter_ ? highlighter_->symbolSyntax() : ig::syntax::SymbolSyntax::None);
}

bool CodeEditor::gotoSymbol(ig::StringView name)
{
    const int index = ig::syntax::findSymbol(symbols(), name);
    if (index < 0) return false;
    const ig::syntax::Symbol& s = symbolIndex_.symbols()[static_cast<size_t>(index)];
    reveal(s.line, s.indent);
    return true;
}

void CodeEditor::setText(const String& text)
{
    endSnippet();
    closePeek();
    closeReferences();
    cancelRename();
    TextEdit::setText(text);
    depthValid_ = 0;
    closeCompletion();
    if (!diagnostics_.empty()) clearDiagnostics();
}

void CodeEditor::reveal(int line, int col)
{
    closeCompletion();
    clearExtraCursors();
    pushJump();
    setCursorPos(line, col);
    pendingRevealLine_ = cursor_.line;
    if (lineHeight() > 0.0f)
    {
        const int rows = std::max(1, static_cast<int>(rect_.h / lineHeight()));
        // Below the sticky lines (up to 4) when they are on.
        const int top = logicalToVisualRow(pendingRevealLine_) - (stickyScroll_ && rows / 3 < 4 ? 4 : rows / 3);
        scrollToRow(top > 0 ? top : 0);
        pendingRevealLine_ = -1;
    }
    markDirty();
}

void CodeEditor::onPreEdit(const String& text, int cursor)
{
    if (bar_ != Bar::None)
    {
        if (isEnabledInTree() || text.empty()) setPreEdit(text, cursor);
    }
    else TextEdit::onPreEdit(text, cursor);
}


