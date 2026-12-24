#pragma once

#include "TextClip.hpp"
#include "Theme.hpp"
#include "Utf8.hpp"
#include "Widget.hpp"
#include <igui/detail/TextHistory.hpp>
#include <ct/function.hpp>
#include <ct/vector.hpp>
#include <igui/widgets/String.hpp>


namespace ig
{
namespace retained
{
// ═════════════════════════════════════════════════════════════════════════════
//  TextInput - single-line text input field
//  Modes: Normal, Password (•), NumberOnly (digits/-.+), ReadOnly
// ═════════════════════════════════════════════════════════════════════════════

class TextInput : public Widget, public TextClipTarget
{
public:
    IG_WIDGET_CLASS(TextInput, Widget);

    enum class Mode
    {
        Normal,
        Password,
        NumberOnly,
        ReadOnly
    };

    explicit TextInput(const String& text = "", Mode mode = Mode::Normal);

    /// @brief Set the text content.
    void setText(const String& t);
    /// @brief Get the text content.
    const String& text() const
    {
        return text_;
    }

    /// @brief Set placeholder text shown when empty.
    void setPlaceholder(const String& p)
    {
        placeholder_ = p;
        markDirty();
    }
    /// @brief Get the placeholder text.
    const String& placeholder() const
    {
        return placeholder_;
    }

    /// @brief Keep the placeholder until something is typed, also with the focus (default false: it
    ///        goes when the focus comes).
    void setPlaceholderStays(bool stays)
    {
        placeholderStays_ = stays;
        markDirty();
    }
    /// @brief An icon before the text, as the lens of a search field.
    void setIcon(IconId icon)
    {
        icon_ = icon;
        markDirty();
    }
    IconId icon() const
    {
        return icon_;
    }

    /// @brief Set the input mode (Normal, Password, NumberOnly, ReadOnly).
    void setMode(Mode m)
    {
        mode_ = m;
        markDirty();
    }
    /// @brief Get the input mode.
    Mode mode() const
    {
        return mode_;
    }

    /// @brief Select all text.
    void selectAll();
    /// @brief Clear the text selection.
    void clearSelection();
    /// @brief Check if any text is selected.
    bool hasSelection() const
    {
        return selStart_ != selEnd_;
    }
    /// @brief Get the selected text.
    String selectedText() const;

    /// @brief Get the cursor position (character index).
    int cursorPos() const
    {
        return cursor_;
    }
    /// @brief Set the cursor position.
    void setCursorPos(int pos);

    /// @brief Undo the last typing step (Ctrl+Z).
    bool undo();
    /// @brief Redo what was undone (Ctrl+Shift+Z, Ctrl+Y).
    bool redo();
    bool canUndo() const
    {
        return history_.canUndo();
    }
    bool canRedo() const
    {
        return history_.canRedo();
    }
    void clearHistory()
    {
        history_.clear();
    }

    /// @brief The text an input method is composing, shown underlined at the cursor. cursor is a byte offset in text.
    void onPreEdit(const String& text, int cursor) override;

    /// @brief Emitted when the text content changes.
    Signal<const String&> textChanged;
    /// @brief Emitted when Enter is pressed.
    Signal<const String&> submitted;

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onKeyPress(KeyEvent& e) override;
    void onTextInput(KeyEvent& e) override;
    void onFocusLost() override;
    bool wantsTextInput() const override { return mode_ != Mode::ReadOnly; }
    Rect textInputRect() const override { return caretRect_; }

    // The clipboard and the right click menu are TextClip.hpp's: Ctrl+C / Ctrl+Insert, Ctrl+X / Shift+Delete, Ctrl+V / Shift+Insert, the menu (Cut, Copy,
    // Paste, Delete, Select All), the paste of the middle button and the PRIMARY selection. A password is not copied or cut; a read only field only copies.
    bool ownsContextMenu() const override
    {
        return true;
    }
    Widget* clipWidget() override
    {
        return this;
    }
    bool clipHasSelection() const override
    {
        return selStart_ != selEnd_;
    }
    bool clipHasText() const override
    {
        return !text_.empty();
    }
    bool clipEditable() const override
    {
        return mode_ != Mode::ReadOnly;
    }
    bool clipCanCopy() const override
    {
        return mode_ != Mode::Password;
    }
    String clipSelection() const override
    {
        return selectedText();
    }
    void clipReplaceSelection(const String& text) override;
    void clipSelectAll() override
    {
        selectAll();
    }
    void clipPlaceCursor(const MouseEvent& e) override;
    bool clipPointInSelection(const MouseEvent& e) const override;

private:
    String text_;
    String placeholder_;
    bool placeholderStays_ = false;
    IconId icon_ = IconId::None;
    float leftPad() const; // to the text: the padding, and the icon when there is one
    Mode mode_ = Mode::Normal;

    int cursor_ = 0;
    int selStart_ = 0;
    int selEnd_ = 0;
    float scrollX_ = 0;
    float blinkTimer_ = 0;
    double blinkClock_ = -1.0; // the application clock at the last paint (WidgetApp::clockSince), so that a caret blinks on time however far apart the paints are
    bool dragging_ = false;
    ig::detail::TextHistory history_;
    Rect caretRect_;
    String preEdit_;
    int preEditCursor_ = 0;

    ig::detail::TextHistory::State snapshot() const;
    void restore(const ig::detail::TextHistory::State& state);
    void recordEdit(ig::detail::TextHistory::Kind kind);
    void clearPreEdit();
    String displayText() const;
    const String& shownText(String& scratch) const;
    mutable String measureScratch_; // cursorXOffset's text before the cursor, kept between frames
    int hitTestChar(const ig::retained::Font* font, float localX) const;
    float cursorXOffset(const ig::retained::Font* font, int pos) const;
    float preEditCaretWidth(const ig::retained::Font* font) const;
    void deleteSelection();
    void insertText(const String& t, ig::detail::TextHistory::Kind kind = ig::detail::TextHistory::Kind::Other);
    void ensureCursorVisible(float advance);
    void clampCursor();
    bool isNumberChar(char c) const;
};

// ═════════════════════════════════════════════════════════════════════════════
//  TextEdit - multi-line text editor
//  Features: line numbers, cursor 2D, selection, scroll, word wrap,
//            tab-to-spaces, clipboard, syntax highlight callback
// ═════════════════════════════════════════════════════════════════════════════

class TextEdit : public Widget, public TextClipTarget
{
public:
    IG_WIDGET_CLASS(TextEdit, Widget);

    struct TextPos
    {
        int line = 0;
        int col = 0;

        bool operator==(const TextPos& o) const
        {
            return line == o.line && col == o.col;
        }
        bool operator!=(const TextPos& o) const
        {
            return !(*this == o);
        }
        bool operator<(const TextPos& o) const
        {
            return line < o.line || (line == o.line && col < o.col);
        }
        bool operator>(const TextPos& o) const
        {
            return o < *this;
        }
        bool operator<=(const TextPos& o) const
        {
            return !(o < *this);
        }
        bool operator>=(const TextPos& o) const
        {
            return !(*this < o);
        }
    };

    struct ColorSpan
    {
        int startCol, endCol;
        Color color;
    };

    using SyntaxCallback =
            ct::Function<ct::Vector<ColorSpan>(int lineIndex, const String& lineText)>;
    /// The same without a copy: the spans of the line, kept by the caller, valid until the next call (a paint asks for every visible line).
    using SyntaxSpanCallback =
            ct::Function<const ct::Vector<ColorSpan>*(int lineIndex, const String& lineText)>;

    explicit TextEdit(const String& text = "");

    /// @brief Set the entire text content.
    void setText(const String& text);
    /// @brief Get all text as a single string.
    String text() const;
    /// @brief Get the number of lines.
    int lineCount() const
    {
        return static_cast<int>(lines_.size());
    }
    /// @brief Get the text of line n.
    const String& lineAt(int n) const;

    /// @brief Get the cursor position (line, col).
    TextPos cursorPos() const
    {
        return cursor_;
    }
    /// @brief Set the cursor position.
    void setCursorPos(TextPos pos);
    /// @brief Set the cursor by line and column.
    void setCursorPos(int line, int col);

    /// @brief Select all text.
    void selectAll();
    /// @brief Select an entire line.
    void selectLine(int n);
    /// @brief Set selection by start and end positions.
    void setSelection(TextPos start, TextPos end);
    /// @brief Clear the selection.
    void clearSelection()
    {
        selAnchor_ = cursor_;
        markDirty();
    }
    /// @brief Check if there is a selection.
    bool hasSelection() const
    {
        return selAnchor_ != cursor_;
    }
    /// @brief Get the selected text.
    String selectedText() const;
    /// @brief Undo the last typing step (Ctrl+Z).
    bool undo();
    /// @brief Redo what was undone (Ctrl+Shift+Z, Ctrl+Y).
    bool redo();
    bool canUndo() const
    {
        return history_.canUndo();
    }
    bool canRedo() const
    {
        return history_.canRedo();
    }
    /// @brief Get the start of the selection.
    TextPos selectionStart() const
    {
        return cursor_ < selAnchor_ ? cursor_ : selAnchor_;
    }
    /// @brief Get the end of the selection.
    TextPos selectionEnd() const
    {
        return cursor_ > selAnchor_ ? cursor_ : selAnchor_;
    }

    /// @brief Set read-only mode.
    void setReadOnly(bool r)
    {
        readOnly_ = r;
    }
    /// @brief Check if in read-only mode.
    bool readOnly() const
    {
        return readOnly_;
    }

    /// @brief Show or hide line numbers in the gutter.
    void setShowLineNumbers(bool s)
    {
        showLineNumbers_ = s;
        markDirty();
    }
    /// @brief Check if line numbers are shown.
    bool showLineNumbers() const
    {
        return showLineNumbers_;
    }

    /// @brief Enable or disable word wrap.
    void setWordWrap(bool w)
    {
        wordWrap_ = w;
        wrapDirty_ = true;
        if (w) scrollX_ = 0;
        markDirty();
    }
    /// @brief Check if word wrap is enabled.
    bool wordWrap() const
    {
        return wordWrap_;
    }

    /// @brief Set the tab stop width in spaces.
    void setTabSize(int n)
    {
        tabSize_ = n;
    }
    /// @brief Get the tab stop width.
    int tabSize() const
    {
        return tabSize_;
    }

    /// @brief Set font zoom scale (1.0 = 100%).
    void setFontScale(float s)
    {
        fontScale_ = max2(0.5f, min2(3.0f, s));
        markDirty();
    }
    /// @brief Get font zoom scale.
    float fontScale() const
    {
        return fontScale_;
    }

    /// @brief Set a callback for syntax highlighting.
    void setSyntaxCallback(SyntaxCallback cb)
    {
        syntaxCb_ = std::move(cb);
    }
    /// @brief The callback that hands over the spans without a copy; it is used before the other one.
    void setSyntaxSpanCallback(SyntaxSpanCallback cb)
    {
        syntaxSpanCb_ = std::move(cb);
    }

    // ── Clipboard ─────────────────────────────────────────────────────────

    /// @brief Copy selected text to clipboard.
    void copy();
    /// @brief Cut selected text to clipboard.
    void cut();
    /// @brief Paste text from clipboard at cursor.
    void paste();

    /// @brief Insert text at a specific position (does not move cursor).
    void insertTextAt(TextPos pos, const String& text);

    // ── Gutter markers ────────────────────────────────────────────────────
    enum class MarkerType
    {
        Breakpoint,
        Error,
        Warning,
        Bookmark,
        Info
    };

    /// @brief Set a gutter marker on a line.
    void setMarker(int line, MarkerType type);
    /// @brief Clear all markers on a line.
    void clearMarker(int line);
    /// @brief Clear a specific marker type on a line.
    void clearMarker(int line, MarkerType type);
    /// @brief Clear all markers.
    void clearAllMarkers();
    /// @brief Check if a line has any marker.
    bool hasMarker(int line) const;
    /// @brief Check if a line has a specific marker type.
    bool hasMarker(int line, MarkerType type) const;

    /// @brief Emitted when a gutter marker is clicked.
    Signal<int, MarkerType> markerClicked;

    /// @brief Get the first visible line index.
    int firstVisibleLine() const;
    /// @brief Get the number of visible lines.
    int visibleLineCount() const;
    /// @brief Scroll the view so that line @p n (a line of the text, from 0) is the first one shown. A line that is hidden (inside a collapsed
    ///        fold) or that wraps counts for the rows it really has: the view goes to the row where that line is, and never past the last row.
    void scrollToLine(int n);
    /// @brief Scroll the view to a visual row (the lines that are hidden by a fold have none, a wrapped line has several): what firstVisibleLine()
    ///        counts in.
    void scrollToRow(int row);

    /// @brief Emitted when text content changes.
    Signal<> textChanged;
    /// @brief Emitted when the cursor moves.
    Signal<TextPos> cursorMoved;

    Vec2f sizeHint() const override;
    void layout() override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseScroll(MouseEvent& e) override;
    void onKeyPress(KeyEvent& e) override;
    void onTextInput(KeyEvent& e) override;
    void onPreEdit(const String& text, int cursor) override;
    void onFocusLost() override;
    bool wantsTextInput() const override { return !readOnly_; }
    Rect textInputRect() const override { return caretRect_; }

    // The clipboard and the right click menu are TextClip.hpp's (see TextInput). Cut and paste are one step of undo in a CodeEditor.
    bool ownsContextMenu() const override
    {
        return true;
    }
    Widget* clipWidget() override
    {
        return this;
    }
    bool clipHasSelection() const override
    {
        return hasSelection();
    }
    bool clipHasText() const override
    {
        return lines_.size() > 1 || (!lines_.empty() && !lines_[0].empty());
    }
    bool clipEditable() const override
    {
        return !readOnly_;
    }
    bool clipOneLine() const override
    {
        return false;
    }
    String clipSelection() const override
    {
        return selectedText();
    }
    void clipReplaceSelection(const String& text) override;
    void clipSelectAll() override
    {
        selectAll();
    }
    void clipPlaceCursor(const MouseEvent& e) override;
    bool clipPointInSelection(const MouseEvent& e) const override;

protected:
    static const String emptyLine_;
    void clearPreEdit();
    void setPreEdit(const String& text, int cursor);
    virtual bool paintsDocumentPreEdit() const { return true; }

    /// @brief The position nearest a point in widget coordinates: past a line's end, its end.
    TextPos hitTestMouse(float localX, float localY) const;

    ct::Vector<String> lines_;
    Rect caretRect_;
    String preEdit_;
    int preEditCursor_ = 0;
    String rowScratch_; // paint's text of the row being drawn, tabs expanded, kept between frames
    mutable String rangeScratch_[2]; // and of the parts of it (the selection, the colour spans, the cursor)
    TextPos cursor_;
    TextPos selAnchor_;

    bool readOnly_ = false;
    bool showLineNumbers_ = true;
    bool wordWrap_ = false;
    int tabSize_ = 4;
    float fontScale_ = 1.0f; // zoom: 1.0 = 100%

    float scrollX_ = 0, scrollY_ = 0;
    float topInset_ = 0; // the top of the view covered by something (CodeEditor's sticky lines): the cursor stays below it
    float blinkTimer_ = 0;
    double blinkClock_ = -1.0; // the application clock at the last paint (WidgetApp::clockSince), so that a caret blinks on time however far apart the paints are
    bool dragging_ = false;
    float extraGutterW_ = 0; // extra gutter space (e.g. fold icons)
    float barW_ = 8.0f;      // the thickness of the bars it draws: the theme's (ScrollBar::thickness()) at the last layout, 8 before

    SyntaxCallback syntaxCb_;
    SyntaxSpanCallback syntaxSpanCb_;

    /// @brief Optional filter: return false to hide a line (used by CodeEditor folding).
    ct::Function<bool(int)> lineFilterCb_;

    // Gutter markers: line → set of marker types
    ct::HashMap<int, ct::HashSet<int>> markers_; // int = MarkerType
    void shiftMarkers(int line, int removed, int inserted);

    // Computed each paint
    mutable float gutterW_ = 0;

    // Helpers accessible to subclasses
    float lineHeight() const;
    int lineColCount(int line) const;
    void clampPos(TextPos& p) const;
    void deleteSelection();
    void insertTextAtCursor(const String& t, ig::detail::TextHistory::Kind kind = ig::detail::TextHistory::Kind::Other);
    // History of the typing (Ctrl+Z, Ctrl+Shift+Z, Ctrl+Y). A subclass that keeps its own turns it off.
    bool recordsHistory_ = true;
    bool restoring_ = false;
    ig::detail::TextHistory history_;
    int64_t flatPos(TextPos pos) const
    {
        return (static_cast<int64_t>(pos.line) << 32) | static_cast<uint32_t>(pos.col);
    }
    ig::detail::TextHistory::State snapshot() const;
    void restore(const ig::detail::TextHistory::State& state);
    void recordEdit(ig::detail::TextHistory::Kind kind);
    void committedEdit(ig::detail::TextHistory::Kind kind);
    // textChanged, then cursorMoved; true (and no cursorMoved) when a handler of the first took the editor out of the tree
    // (WidgetApp::hasGone): the caller touches nothing of the editor after it
    bool notifyEdited();
    bool holdNotify_ = false; // an edit made of several steps tells of itself once, at its end
    void splitLine();
    void mergeWithPrevLine();
    void mergeWithNextLine();
    void ensureCursorVisible();
    float textViewWidth() const;
    void updateGutterWidth(PaintContext& ctx);
    float maxScrollX() const;
    float computeGutterWidth(const ig::retained::Font& font) const;
    float computeLineHeight(const ig::retained::Font& font) const;
    void invalidateWrap()
    {
        wrapDirty_ = true;
    }
    void linesChanged(int line, int removed, int inserted);
    // The markers of lines a and b change places, as the lines just did.
    void swapLineMarkers(int a, int b);
    // Told about every change to lines_: `removed` lines at `line` became `inserted`.
    virtual void onLinesChanged(int, int, int)
    {
    }
    void updateWrap(PaintContext& ctx);
    int logicalToVisualRow(int line, int row = 0) const;
    int lineAtVisualRow(int visualRow) const;
    String expandTabs(const String& text) const;
    String expandTabs(const String& text, int startVisCol) const;
    void expandTabsInto(const char* text, size_t size, int startVisCol, String& out) const;
    const String& expandRange(int line, int from, int to, int startVisCol, String& out) const;
    String expandTabsVisible(const String& text, int startVisCol) const;
    int visColAt(int line, int col) const;

private:
    // Word-wrap cache
    struct WrapRow
    {
        int startCol, endCol;
    };
    // The visual rows of one line: the first is kept in place, because without wrapping (and in most lines with it) there is
    // no other; only a line of several rows has a block of its own.
    class WrapRows
    {
    public:
        WrapRows() = default;
        ~WrapRows()
        {
            clear();
        }
        WrapRows(const WrapRows& o)
        {
            for (uint32_t i = 0; i < o.count_; ++i) push_back(o[i]);
        }
        WrapRows(WrapRows&& o) noexcept
        {
            swap(o);
        }
        WrapRows& operator=(WrapRows o) noexcept
        {
            swap(o);
            return *this;
        }

        size_t size() const
        {
            return count_;
        }
        const WrapRow& operator[](size_t i) const
        {
            return room_ ? many_[i] : one_;
        }
        void push_back(WrapRow row)
        {
            if (count_ == (room_ ? room_ : 1u)) grow();
            (room_ ? many_[count_] : one_) = row;
            ++count_;
        }
        void clear()
        {
            if (room_) delete[] many_;
            room_ = count_ = 0;
        }

    private:
        void grow()
        {
            const uint32_t room = count_ * 2;
            WrapRow* rows = new WrapRow[room];
            for (uint32_t i = 0; i < count_; ++i) rows[i] = (*this)[i];
            if (room_) delete[] many_;
            many_ = rows;
            room_ = room;
        }
        void swap(WrapRows& o) noexcept
        {
            unsigned char bytes[sizeof(WrapRow)];
            memcpy(bytes, &one_, sizeof bytes);
            memcpy(static_cast<void*>(&one_), &o.one_, sizeof bytes);
            memcpy(static_cast<void*>(&o.one_), bytes, sizeof bytes);
            const uint32_t count = count_, room = room_;
            count_ = o.count_;
            room_ = o.room_;
            o.count_ = count;
            o.room_ = room;
        }

        union
        {
            WrapRow one_;             // room_ == 0
            WrapRow* many_ = nullptr; // room_ rows, count_ of them in use
        };
        uint32_t count_ = 0;
        uint32_t room_ = 0;
    };
    ct::Vector<WrapRows> wrapRows_;
    bool wrapDirty_ = true;
    float wrapWidth_ = 0;
    float maxContentW_ = 0;

    // Width of each line, and the lines an edit changed since the last paint:
    // only those are measured again.
    ct::Vector<float> lineWidths_;
    ct::Vector<int> staleWrapLines_;
    bool widestLineGone_ = false;
    void measureStaleLines(PaintContext& ctx);

    // The cursor was brought into view before its line was measured again; the
    // next paint does it once more with the measured rows.
    bool revealCursor_ = false;

    // First visual row of each line (and the total at the end), rebuilt when
    // the wrap changes.
    mutable ct::Vector<int> rowStarts_;
    mutable bool rowStartsDirty_ = true;
    const ct::Vector<int>& rowStarts() const;

    // Rows and width of each distinct line, kept between full rebuilds so a
    // rebuild only measures the lines it has not seen.
    struct WrapLine
    {
        WrapRows rows;
        float width = 0;
    };
    struct WrapKey
    {
        float width = -1.0f;
        const ig::retained::Font* font = nullptr;
        float scale = 0.0f;
        int tabSize = 0;
        bool wrap = false;
        bool operator==(const WrapKey& o) const
        {
            return width == o.width && font == o.font && scale == o.scale && tabSize == o.tabSize &&
                   wrap == o.wrap;
        }
    };
    ct::HashMap<String, WrapLine> wrapCache_;
    WrapKey wrapKey_;
    WrapLine measureLine(PaintContext& ctx, const String& line, float textW) const;

    // Internal helpers
    float colToX(PaintContext& ctx, int line, int col) const;
    int xToCol(PaintContext& ctx, int line, float x) const;
    TextPos hitTest(PaintContext& ctx, float localX, float localY) const;
    void rebuildWrap(PaintContext& ctx);
    bool wrapNeedsRebuild(const PaintContext& ctx, float textW) const;

    // Visual row helpers (for word-wrap)
    struct VisualPos
    {
        int line, row;
    };
    int totalVisualRows() const;
    VisualPos visualToLogical(int visualRow) const;
};

} // namespace retained
} // namespace ig
