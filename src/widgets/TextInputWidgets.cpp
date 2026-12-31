#include "TextInputWidgets.hpp"
#include "ScrollWidgets.hpp"
#include "Utf8.hpp"
#include "WidgetApp.hpp"
#include "pch.hpp"
#include "FitClip.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

static int compositionCursor(const String& text, int cursor)
{
    const int size = static_cast<int>(text.size());
    int byte = max2(0, min2(cursor, size));
    while (byte > 0 && byte < size && (static_cast<unsigned char>(text[byte]) & 0xC0) == 0x80)
        --byte;
    return byte;
}

// ─────────────────────────────────────────────────────────────────────────────
//  TextInput - single-line text input
// ─────────────────────────────────────────────────────────────────────────────

TextInput::TextInput(const String& text, Mode mode)
        : text_(text),
          mode_(mode)
{
    acceptsFocus_ = true;
    setCursor(CursorType::IBeam);
    cursor_ = utf8Length(text_);
    selStart_ = selEnd_ = cursor_;
}

void TextInput::setText(const String& t)
{
    if (text_ == t) return;
    text_ = t;
    int len = utf8Length(text_);
    if (cursor_ > len) cursor_ = len;
    selStart_ = selEnd_ = cursor_;
    scrollX_ = 0;
    history_.clear();
    markDirty();
    textChanged.emit(text_);
}

ig::detail::TextHistory::State TextInput::snapshot() const
{
    return { text_, cursor_, selStart_ };
}

void TextInput::restore(const ig::detail::TextHistory::State& state)
{
    text_ = state.text;
    const int len = utf8Length(text_);
    cursor_ = max2(0, min2(static_cast<int>(state.cursor), len));
    selStart_ = max2(0, min2(static_cast<int>(state.anchor), len));
    selEnd_ = cursor_;
    clearPreEdit();
    blinkTimer_ = 0;
    markDirty();
    textChanged.emit(text_);
}

void TextInput::recordEdit(ig::detail::TextHistory::Kind kind)
{
    if (!history_.merges(kind, cursor_, hasSelection())) history_.push(snapshot());
}

bool TextInput::undo()
{
    if (mode_ == Mode::ReadOnly) return false;
    auto state = snapshot();
    if (!history_.undo(state)) return false;
    restore(state);
    return true;
}

bool TextInput::redo()
{
    if (mode_ == Mode::ReadOnly) return false;
    auto state = snapshot();
    if (!history_.redo(state)) return false;
    restore(state);
    return true;
}

void TextInput::clearPreEdit()
{
    if (preEdit_.empty()) return;
    preEdit_.clear();
    preEditCursor_ = 0;
    markDirty();
}

void TextInput::onPreEdit(const String& text, int cursor)
{
    if (!text.empty() && (mode_ == Mode::ReadOnly || !isEnabledInTree())) return;
    cursor = compositionCursor(text, cursor);
    if (preEdit_ == text && preEditCursor_ == cursor) return;
    preEdit_ = text;
    preEditCursor_ = cursor;
    blinkTimer_ = 0;
    markDirty();
}

void TextInput::onFocusLost()
{
    clearPreEdit();
}

void TextInput::selectAll()
{
    selStart_ = 0;
    selEnd_ = utf8Length(text_);
    cursor_ = selEnd_;
    markDirty();
}

void TextInput::clearSelection()
{
    selStart_ = selEnd_ = cursor_;
    markDirty();
}

String TextInput::selectedText() const
{
    if (selStart_ == selEnd_) return {};
    int lo = std::min(selStart_, selEnd_);
    int hi = std::max(selStart_, selEnd_);
    return utf8Substr(text_, lo, hi);
}

void TextInput::setCursorPos(int pos)
{
    int len = utf8Length(text_);
    cursor_ = std::max(0, std::min(pos, len));
    selStart_ = selEnd_ = cursor_;
    markDirty();
}

Widget::Vec2f TextInput::sizeHint() const
{
    const auto& t = Theme::instance();
    return { 120.0f, t.inputHeight };
}

String TextInput::displayText() const
{
    if (mode_ == Mode::Password)
    {
        int len = utf8Length(text_);
        String result;
        result.reserve(static_cast<size_t>(len) * 3);
        for (int i = 0; i < len; ++i) result += "\xe2\x80\xa2"; // UTF-8 bullet •
        return result;
    }
    return text_;
}

// What the field shows: its text itself (no copy), or the bullets of a password in `scratch`.
const String& TextInput::shownText(String& scratch) const
{
    if (mode_ != Mode::Password) return text_;
    scratch = displayText();
    return scratch;
}

namespace
{
constexpr float kInputIcon = 16.0f;
constexpr float kInputIconGap = 8.0f;
} // namespace

float TextInput::leftPad() const
{
    const float pad = Theme::instance().padding;
    return icon_ == IconId::None ? pad : pad + kInputIcon + kInputIconGap;
}

int TextInput::hitTestChar(const ig::retained::Font* font, float localX) const
{
    auto& wa = WidgetApp::instance();
    String maskScratch;
    const String& disp = shownText(maskScratch);
    const bool masked = mode_ == Mode::Password;
    float x = leftPad() - scrollX_;

    size_t byte = 0;
    int index = 0;
    while (byte < disp.size())
    {
        const size_t next = masked ? byte + static_cast<size_t>(utf8CharLen(disp.c_str() + byte)) : utf8NextOffset(disp, byte);
        const String ch = disp.substr(byte, next - byte);
        const float cw = wa.textWidth(ch.c_str(), font);
        if (localX < x + cw * 0.5f) return index;
        x += cw;
        index += masked ? 1 : utf8Length(ch);
        byte = next;
    }
    return index;
}

float TextInput::preEditCaretWidth(const ig::retained::Font* font) const
{
    if (preEdit_.empty() || !isFocused()) return 0.0f;
    measureScratch_.assign(preEdit_.data(), static_cast<size_t>(preEditCursor_));
    return WidgetApp::instance().textWidth(measureScratch_.c_str(), font);
}

float TextInput::cursorXOffset(const ig::retained::Font* font, int pos) const
{
    String maskScratch;
    const String& disp = shownText(maskScratch);
    // the text before the cursor, in a string the field keeps (the copy of every frame of a focused field)
    measureScratch_.assign(disp.c_str(), utf8ByteOffset(disp, pos));
    return WidgetApp::instance().textWidth(measureScratch_.c_str(), font);
}

void TextInput::deleteSelection()
{
    if (selStart_ == selEnd_) return;
    int lo = std::min(selStart_, selEnd_);
    int hi = std::max(selStart_, selEnd_);
    size_t byteStart = utf8ByteOffset(text_, lo);
    size_t byteEnd = utf8ByteOffset(text_, hi);
    text_.erase(byteStart, byteEnd - byteStart);
    cursor_ = lo;
    selStart_ = selEnd_ = cursor_;
}

void TextInput::insertText(const String& t, ig::detail::TextHistory::Kind kind)
{
    if (mode_ == Mode::ReadOnly) return;
    if (mode_ == Mode::NumberOnly)
        for (char c: t)
            if (!isNumberChar(c)) return;

    recordEdit(kind);
    clearPreEdit();
    deleteSelection();
    size_t bytePos = utf8ByteOffset(text_, cursor_);
    text_.insert(bytePos, t);
    cursor_ += utf8Length(t);
    selStart_ = selEnd_ = cursor_;
    history_.committed(kind, cursor_);
    markDirty();
    textChanged.emit(text_);
}

void TextInput::ensureCursorVisible(float cx)
{
    float fieldW = Math::max2(0.0f, rect_.w - Theme::instance().padding - leftPad());
    if (cx - scrollX_ < 0) scrollX_ = cx;
    else if (cx - scrollX_ > fieldW)
        scrollX_ = cx - fieldW;
}

void TextInput::clampCursor()
{
    int len = utf8Length(text_);
    if (cursor_ < 0) cursor_ = 0;
    if (cursor_ > len) cursor_ = len;
}

bool TextInput::isNumberChar(char c) const
{
    return (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '+';
}

void TextInput::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const auto& t = Theme::instance();
    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;
    Rect clipped;
    float pad = t.padding;

    {
        WidgetApp& app = WidgetApp::instance();
        blinkTimer_ = app.blinkTime(blinkTimer_, blinkClock_);
        if (isFocused() && mode_ != Mode::ReadOnly) app.requestFrameIn((blinkTimer_ < 0.5f ? 0.5f - blinkTimer_ : 1.0f - blinkTimer_) + 0.001f);
    }

    const bool enabled = isEnabledInTree();

    // Background
    Color bg =
            !enabled ? t.panelColor : ((isFocused() || isHovered()) ? t.inputBgHover : t.inputBg);
    if (ctx.clipRectIntersect(abs, clipped))
    {
        ctx.fill.SetColor(bg.r, bg.g, bg.b, bg.a);
        ctx.fill.RoundedRectangle(static_cast<int>(clipped.x), static_cast<int>(clipped.y),
                static_cast<int>(clipped.w), static_cast<int>(clipped.h), t.borderRadius, 6, true);
    }

    // Border
    Color bc = isFocused() ? t.focusColor
                           : ((enabled && isHovered()) ? t.inputBorderHover : t.inputBorder);
    if (ctx.clipRectIntersect(abs, clipped))
    {
        ctx.line.SetColor(bc.r, bc.g, bc.b, bc.a);
        ctx.line.RoundedRectangle(static_cast<int>(clipped.x), static_cast<int>(clipped.y),
                static_cast<int>(clipped.w), static_cast<int>(clipped.h), t.borderRadius, 6, false);
    }

    ctx.font.SetFontSize(t.fontSize);
    ctx.font.SetBatch(&ctx.text);

    if (overrideFont_) ctx.pushFont(overrideFont_);

    const ig::retained::Font* font = ctx.buFont;
    const float cursorWidth = font ? cursorXOffset(font, cursor_) : 0.0f;
    const float compositionWidth = font ? preEditCaretWidth(font) : 0.0f;
    if (font) ensureCursorVisible(cursorWidth + compositionWidth);

    const float left = leftPad();
    if (icon_ != IconId::None)
    {
        Color tint = t.iconColor;
        if (!enabled) tint.a = static_cast<unsigned char>(tint.a * 0.35f);
        ctx.drawIcon(icon_, abs.x + pad, abs.y + (abs.h - kInputIcon) * 0.5f, kInputIcon, tint);
    }
    Rect textArea = { abs.x + left, abs.y, abs.w - pad - left, abs.h };
    float textX = textArea.x - scrollX_;
    float asc = ctx.font.GetAscender();
    float textY = abs.y + (abs.h + asc) * 0.5f;

    ctx.pushClip(textArea);
    if (placeholderStays_ && text_.empty() && isFocused() && preEdit_.empty())
    {
        Color pc = t.textDisabled;
        pc.a = 128;
        ctx.font.SetColor(pc);
        ctx.font.Print(placeholder_.c_str(), textX, textY);
    }
    if (text_.empty() && !isFocused() && !placeholder_.empty())
    {
        Color pc = t.textDisabled;
        pc.a = 128;
        ctx.font.SetColor(pc);
        ctx.font.Print(placeholder_.c_str(), textX, textY);
    }
    else
    {
        // Selection highlight
        const bool composing = !preEdit_.empty() && isFocused() && font;
        if (hasSelection() && isFocused() && font && !composing)
        {
            int lo = std::min(selStart_, selEnd_);
            int hi = std::max(selStart_, selEnd_);
            float sx1 = textArea.x + cursorXOffset(font, lo) - scrollX_;
            float sx2 = textArea.x + cursorXOffset(font, hi) - scrollX_;
            float cx1 = std::max(sx1, textArea.x);
            float cx2 = std::min(sx2, textArea.x + textArea.w);
            if (cx1 < cx2)
            {
                ctx.fill.SetColor(t.selectionColor.r, t.selectionColor.g, t.selectionColor.b,
                        t.selectionColor.a);
                ctx.fill.Rectangle(static_cast<int>(cx1), static_cast<int>(abs.y + 2),
                        static_cast<int>(cx2 - cx1), static_cast<int>(abs.h - 4), true);
            }
        }

        // Text
        ctx.font.SetColor(enabled ? t.textColor : t.textDisabled);
        String maskScratch;
        const String& shown = shownText(maskScratch);
        String composed;
        if (composing)
        {
            const size_t at = utf8ByteOffset(shown, cursor_);
            composed = shown.substr(0, at) + preEdit_ + shown.substr(at);
        }
        ctx.font.Print((composing ? composed : shown).c_str(), textX, textY);

        if (composing)
        {
            const float from = textX + cursorWidth;
            const float to = from + WidgetApp::instance().textWidth(preEdit_.c_str(), font);
            const int underline = static_cast<int>(textY + 2.0f);
            ctx.line.SetColor(t.textColor.r, t.textColor.g, t.textColor.b, t.textColor.a);
            ctx.line.Line2D(static_cast<int>(from), underline, static_cast<int>(to), underline);
        }

        // Cursor
        if (isFocused() && mode_ != Mode::ReadOnly && font)
        {
            float cx = textX + cursorWidth + compositionWidth;
            caretRect_ = { max2(textArea.x, min2(cx, textArea.x + textArea.w)), abs.y + 3.0f,
                1.0f, max2(1.0f, abs.h - 6.0f) };
            if ((blinkTimer_ < 0.5f || composing) && cx >= textArea.x && cx <= textArea.x + textArea.w)
            {
                ctx.line.SetColor(t.textColor.r, t.textColor.g, t.textColor.b, t.textColor.a);
                ctx.line.Line2D(static_cast<int>(cx), static_cast<int>(abs.y + 3),
                        static_cast<int>(cx), static_cast<int>(abs.y + abs.h - 3));
            }
        }
    }
    ctx.popClip();
    if (overrideFont_) ctx.popFont();
}

void TextInput::onMousePress(MouseEvent& e)
{
    if (!isEnabledInTree()) return;
    if (textclip::onMouse(*this, e)) return; // the right button: the menu; the middle one: paste at the click
    const ig::retained::Font* font = overrideFont_ ? overrideFont_ : WidgetApp::instance().font();
    cursor_ = hitTestChar(font, e.localX);
    selStart_ = selEnd_ = cursor_;
    dragging_ = true;
    blinkTimer_ = 0;
    markDirty();
    e.consumed = true;
}

void TextInput::onMouseRelease(MouseEvent& e)
{
    if (dragging_)
    {
        dragging_ = false;
        e.consumed = true;
        textclip::publishSelection(*this); // (last) a selection made with the mouse is the PRIMARY selection
    }
}

void TextInput::clipReplaceSelection(const String& text)
{
    if (mode_ == Mode::ReadOnly) return;
    if (!text.empty())
    {
        insertText(text);
        return;
    }
    if (selStart_ == selEnd_) return;
    recordEdit(ig::detail::TextHistory::Kind::Other);
    deleteSelection();
    history_.committed(ig::detail::TextHistory::Kind::Other, cursor_);
    markDirty();
    textChanged.emit(text_);
}

void TextInput::clipPlaceCursor(const MouseEvent& e)
{
    const ig::retained::Font* font = overrideFont_ ? overrideFont_ : WidgetApp::instance().font();
    cursor_ = hitTestChar(font, e.localX);
    selStart_ = selEnd_ = cursor_;
    blinkTimer_ = 0;
    markDirty();
}

bool TextInput::clipPointInSelection(const MouseEvent& e) const
{
    if (selStart_ == selEnd_) return false;
    const ig::retained::Font* font = overrideFont_ ? overrideFont_ : WidgetApp::instance().font();
    const int at = hitTestChar(font, e.localX);
    return at >= min2(selStart_, selEnd_) && at <= max2(selStart_, selEnd_);
}

void TextInput::onMouseMove(MouseEvent& e)
{
    if (!isEnabledInTree()) return;
    if (dragging_)
    {
        const ig::retained::Font* font =
                overrideFont_ ? overrideFont_ : WidgetApp::instance().font();
        cursor_ = hitTestChar(font, e.localX);
        selEnd_ = cursor_;
        blinkTimer_ = 0;
        markDirty();
        e.consumed = true;
    }
}

void TextInput::onKeyPress(KeyEvent& e)
{
    if (!isEnabledInTree()) return;
    if (textclip::onKey(*this, e)) return; // the clipboard keys, and Ctrl+A (before the read only check: a read only field copies)
    if (mode_ == Mode::ReadOnly) return;

    if (e.ctrl && !e.alt && !e.super && (e.key == ig::retained::Key::Z || e.key == ig::retained::Key::Y))
    {
        const bool again = e.key == ig::retained::Key::Y || e.shift;
        e.consumed = true; // (the field has its own history, also when there is nothing left in it)
        if (again ? !history_.canRedo() : !history_.canUndo()) return;
        if (again) redo();
        else undo();
        return;
    }

    int len = utf8Length(text_);
    blinkTimer_ = 0;

    switch (e.key)
    {
        case ig::retained::Key::Left:
            if (cursor_ > 0)
            {
                if (e.shift)
                {
                    cursor_ = utf8GraphemeStep(text_, cursor_, false);
                    selEnd_ = cursor_;
                }
                else
                {
                    cursor_ = hasSelection() ? std::min(selStart_, selEnd_) : utf8GraphemeStep(text_, cursor_, false);
                    selStart_ = selEnd_ = cursor_;
                }
            }
            else if (!e.shift)
                selStart_ = selEnd_ = cursor_;
            markDirty();
            e.consumed = true;
            break;

        case ig::retained::Key::Right:
            if (cursor_ < len)
            {
                if (e.shift)
                {
                    cursor_ = utf8GraphemeStep(text_, cursor_, true);
                    selEnd_ = cursor_;
                }
                else
                {
                    cursor_ = hasSelection() ? std::max(selStart_, selEnd_) : utf8GraphemeStep(text_, cursor_, true);
                    selStart_ = selEnd_ = cursor_;
                }
            }
            else if (!e.shift)
                selStart_ = selEnd_ = cursor_;
            markDirty();
            e.consumed = true;
            break;

        case ig::retained::Key::Home:
            cursor_ = 0;
            if (e.shift) selEnd_ = cursor_;
            else
                selStart_ = selEnd_ = cursor_;
            markDirty();
            e.consumed = true;
            break;

        case ig::retained::Key::End:
            cursor_ = len;
            if (e.shift) selEnd_ = cursor_;
            else
                selStart_ = selEnd_ = cursor_;
            markDirty();
            e.consumed = true;
            break;

        case ig::retained::Key::Backspace:
            if (mode_ == Mode::ReadOnly)
            {
                e.consumed = true;
                break;
            }
            if (hasSelection())
            {
                recordEdit(ig::detail::TextHistory::Kind::Other);
                deleteSelection();
                history_.committed(ig::detail::TextHistory::Kind::Other, cursor_);
            }
            else if (cursor_ > 0)
            {
                recordEdit(ig::detail::TextHistory::Kind::Backspace);
                size_t byteEnd = utf8ByteOffset(text_, cursor_);
                size_t byteStart = utf8PrevOffset(text_, byteEnd);
                cursor_ = utf8Length(text_.substr(0, byteStart));
                text_.erase(byteStart, byteEnd - byteStart);
                selStart_ = selEnd_ = cursor_;
                history_.committed(ig::detail::TextHistory::Kind::Backspace, cursor_);
            }
            markDirty();
            textChanged.emit(text_);
            e.consumed = true;
            break;

        case ig::retained::Key::Delete:
            if (mode_ == Mode::ReadOnly)
            {
                e.consumed = true;
                break;
            }
            if (hasSelection())
            {
                recordEdit(ig::detail::TextHistory::Kind::Other);
                deleteSelection();
                history_.committed(ig::detail::TextHistory::Kind::Other, cursor_);
            }
            else if (cursor_ < len)
            {
                recordEdit(ig::detail::TextHistory::Kind::Delete);
                size_t byteStart = utf8ByteOffset(text_, cursor_);
                size_t byteEnd = utf8NextOffset(text_, byteStart);
                text_.erase(byteStart, byteEnd - byteStart);
                selStart_ = selEnd_ = cursor_;
                history_.committed(ig::detail::TextHistory::Kind::Delete, cursor_);
            }
            markDirty();
            textChanged.emit(text_);
            e.consumed = true;
            break;

        case ig::retained::Key::Return:
        case ig::retained::Key::KPEnter:
            submitted.emit(text_);
            e.consumed = true;
            break;

        case ig::retained::Key::Escape:
            if (!preEdit_.empty())
            {
                clearPreEdit();
                e.consumed = true;
                break;
            }
            clearSelection();
            break;

        default:
            break;
    }
}

void TextInput::onTextInput(KeyEvent& e)
{
    if (!isEnabledInTree()) return;
    if (mode_ == Mode::ReadOnly)
    {
        e.consumed = true;
        return;
    }
    String t(e.text);
    if (t.empty()) return;
    blinkTimer_ = 0;
    e.consumed = true;
    insertText(t, ig::detail::TextHistory::Kind::Type); // (last: a handler of textChanged may take the input out of the tree, see WidgetApp::hasGone)
}

// ─────────────────────────────────────────────────────────────────────────────
//  TextEdit - multi-line text editor
// ─────────────────────────────────────────────────────────────────────────────

const String TextEdit::emptyLine_;

TextEdit::TextEdit(const String& text)
{
    acceptsFocus_ = true;
    setCursor(CursorType::IBeam);
    setText(text);
}

// ── Gutter markers ───────────────────────────────────────────────────────────

void TextEdit::setMarker(int line, MarkerType type)
{
    markers_[line].insert(static_cast<int>(type));
    markDirty();
}

void TextEdit::clearMarker(int line)
{
    markers_.erase(line);
    markDirty();
}

void TextEdit::clearMarker(int line, MarkerType type)
{
    ct::HashSet<int>* lineMarkers = markers_.find(line);
    if (lineMarkers)
    {
        lineMarkers->erase(static_cast<int>(type));
        if (lineMarkers->empty()) markers_.erase(line);
    }
    markDirty();
}

void TextEdit::clearAllMarkers()
{
    markers_.clear();
    markDirty();
}

bool TextEdit::hasMarker(int line) const
{
    return markers_.contains(line);
}

bool TextEdit::hasMarker(int line, MarkerType type) const
{
    const ct::HashSet<int>* lineMarkers = markers_.find(line);
    return lineMarkers && lineMarkers->contains(static_cast<int>(type));
}

void TextEdit::setText(const String& text)
{
    clearPreEdit();
    const int oldCount = static_cast<int>(lines_.size());
    if (!restoring_) history_.clear();
    lines_.clear();
    String line;
    for (char c: text)
    {
        if (c == '\n')
        {
            lines_.push_back(std::move(line));
            line.clear();
        }
        else if (c != '\r')
            line += c;
    }
    lines_.push_back(std::move(line));
    cursor_ = { 0, 0 };
    selAnchor_ = cursor_;
    scrollX_ = scrollY_ = 0;
    wrapRows_.clear();
    wrapRows_.resize(lines_.size());
    for (int i = 0; i < static_cast<int>(lines_.size()); ++i)
        wrapRows_[i].push_back({ 0, lineColCount(i) });
    rowStartsDirty_ = true;
    wrapDirty_ = true;
    // A new text keeps the markers on the lines the caller put them.
    ct::HashMap<int, ct::HashSet<int>> markers = std::move(markers_);
    linesChanged(0, oldCount, static_cast<int>(lines_.size()));
    markers_ = std::move(markers);
    markDirty();
}

ig::detail::TextHistory::State TextEdit::snapshot() const
{
    return { text(), flatPos(cursor_), flatPos(selAnchor_) };
}

void TextEdit::restore(const ig::detail::TextHistory::State& state)
{
    const float x = scrollX_;
    const float y = scrollY_;
    restoring_ = true;
    setText(state.text);
    restoring_ = false;
    scrollX_ = x;
    scrollY_ = y;
    cursor_ = { static_cast<int>(state.cursor >> 32), static_cast<int>(state.cursor & 0xFFFFFFFF) };
    selAnchor_ = { static_cast<int>(state.anchor >> 32), static_cast<int>(state.anchor & 0xFFFFFFFF) };
    clampPos(cursor_);
    clampPos(selAnchor_);
    blinkTimer_ = 0;
    ensureCursorVisible();
    markDirty();
    notifyEdited();
}

void TextEdit::recordEdit(ig::detail::TextHistory::Kind kind)
{
    if (!recordsHistory_) return;
    if (!history_.merges(kind, flatPos(cursor_), hasSelection())) history_.push(snapshot());
}

void TextEdit::committedEdit(ig::detail::TextHistory::Kind kind)
{
    if (recordsHistory_) history_.committed(kind, flatPos(cursor_));
}

bool TextEdit::undo()
{
    if (readOnly_ || !recordsHistory_) return false;
    auto state = snapshot();
    if (!history_.undo(state)) return false;
    restore(state);
    return true;
}

bool TextEdit::redo()
{
    if (readOnly_ || !recordsHistory_) return false;
    auto state = snapshot();
    if (!history_.redo(state)) return false;
    restore(state);
    return true;
}

String TextEdit::text() const
{
    String result;
    for (size_t i = 0; i < lines_.size(); ++i)
    {
        if (i > 0) result += '\n';
        result += lines_[i];
    }
    return result;
}

const String& TextEdit::lineAt(int n) const
{
    if (n < 0 || n >= static_cast<int>(lines_.size())) return emptyLine_;
    return lines_[n];
}

void TextEdit::setCursorPos(TextPos pos)
{
    clampPos(pos);
    cursor_ = pos;
    selAnchor_ = cursor_;
    markDirty();
    cursorMoved.emit(cursor_);
}
void TextEdit::setCursorPos(int line, int col)
{
    setCursorPos({ line, col });
}

void TextEdit::selectAll()
{
    selAnchor_ = { 0, 0 };
    int last = static_cast<int>(lines_.size()) - 1;
    cursor_ = { last, lineColCount(last) };
    markDirty();
}

void TextEdit::selectLine(int n)
{
    if (n < 0 || n >= static_cast<int>(lines_.size())) return;
    selAnchor_ = { n, 0 };
    cursor_ = { n, lineColCount(n) };
    markDirty();
}

void TextEdit::setSelection(TextPos start, TextPos end)
{
    clampPos(start);
    clampPos(end);
    selAnchor_ = start;
    cursor_ = end;
    markDirty();
}

void TextEdit::copy()
{
    textclip::run(*this, textclip::Action::Copy);
}

void TextEdit::cut()
{
    textclip::run(*this, textclip::Action::Cut);
}

void TextEdit::paste()
{
    textclip::run(*this, textclip::Action::Paste);
}

void TextEdit::clipReplaceSelection(const String& text)
{
    if (readOnly_) return;
    if (!text.empty())
    {
        insertTextAtCursor(text);
        return;
    }
    if (!hasSelection()) return;
    recordEdit(ig::detail::TextHistory::Kind::Other);
    deleteSelection();
    committedEdit(ig::detail::TextHistory::Kind::Other);
    markDirty();
    notifyEdited(); // (last)
}

void TextEdit::clipPlaceCursor(const MouseEvent& e)
{
    cursor_ = hitTestMouse(e.localX, e.localY);
    clampPos(cursor_);
    selAnchor_ = cursor_;
    blinkTimer_ = 0;
    markDirty();
}

bool TextEdit::clipPointInSelection(const MouseEvent& e) const
{
    if (!hasSelection()) return false;
    TextPos at = hitTestMouse(e.localX, e.localY);
    clampPos(at);
    return at >= selectionStart() && at <= selectionEnd();
}

void TextEdit::insertTextAt(TextPos pos, const String& text)
{
    if (readOnly_) return;
    clampPos(pos);
    // Save cursor, move to pos, insert, restore cursor
    TextPos savedCursor = cursor_;
    TextPos savedAnchor = selAnchor_;
    cursor_ = pos;
    selAnchor_ = pos;
    insertTextAtCursor(text);
    // Adjust saved cursor if it was after the insertion point
    TextPos newCur = cursor_;
    cursor_ = savedCursor;
    selAnchor_ = savedAnchor;
    // If original cursor was on or after insertion, shift it
    if (savedCursor > pos || savedCursor == pos)
    {
        // Simple case: if insert was single line and same line
        // For now, just leave cursor where it was — callers can adjust
    }
    markDirty();
}

String TextEdit::selectedText() const
{
    if (!hasSelection()) return {};
    TextPos s = selectionStart(), e = selectionEnd();
    if (s.line == e.line) return utf8Substr(lines_[s.line], s.col, e.col);
    String result = utf8Substr(lines_[s.line], s.col, lineColCount(s.line));
    result += '\n';
    for (int i = s.line + 1; i < e.line; ++i)
    {
        result += lines_[i];
        result += '\n';
    }
    result += utf8Substr(lines_[e.line], 0, e.col);
    return result;
}

float TextEdit::lineHeight() const
{
    const auto& t = Theme::instance();
    return (t.fontSize + t.lineSpacing) * fontScale_;
}

int TextEdit::firstVisibleLine() const
{
    if (lineHeight() <= 0) return 0;
    return static_cast<int>(scrollY_ / lineHeight());
}

int TextEdit::visibleLineCount() const
{
    if (lineHeight() <= 0) return 0;
    return static_cast<int>(rect_.h / lineHeight()) + 2;
}

void TextEdit::scrollToLine(int n)
{
    if (lineHeight() <= 0) return;
    // by the row the line is at: the lines above it may be hidden (a fold) and have none, or wrap and have several
    scrollToRow(n <= 0 ? 0 : logicalToVisualRow(n));
}

void TextEdit::scrollToRow(int row)
{
    if (lineHeight() <= 0) return;
    revealCursor_ = false;
    scrollY_ = static_cast<float>(row) * lineHeight();
    float maxY = static_cast<float>(totalVisualRows()) * lineHeight() - rect_.h;
    if (maxY < 0.0f) maxY = 0.0f;
    if (scrollY_ > maxY) scrollY_ = maxY;
    if (scrollY_ < 0.0f) scrollY_ = 0.0f;
    markDirty();
}

// ── Helpers ──────────────────────────────────────────────────────────────────

String TextEdit::expandTabs(const String& text) const
{
    return expandTabs(text, 0);
}

// The tabs expanded of the columns [from, to) of a line, in `out`.
const String& TextEdit::expandRange(int line, int from, int to, int startVisCol, String& out) const
{
    const size_t b0 = utf8ByteOffset(lines_[line], from);
    const size_t b1 = utf8ByteOffset(lines_[line], to);
    expandTabsInto(lines_[line].c_str() + b0, b1 > b0 ? b1 - b0 : 0, startVisCol, out);
    return out;
}

// expandTabs of the `size` bytes at `text`, into `out` (which keeps its room from one call to the next); a text
// with no tab, the usual one, is copied as it is.
void TextEdit::expandTabsInto(const char* text, size_t size, int startVisCol, String& out) const
{
    if (!size || !memchr(text, '\t', size))
    {
        out.assign(text, size);
        return;
    }
    out.clear();
    int visCol = startVisCol;
    for (size_t i = 0; i < size;)
    {
        if (text[i] == '\t')
        {
            int spaces = tabSize_ - (visCol % tabSize_);
            out.append(static_cast<size_t>(spaces), ' ');
            visCol += spaces;
            i++;
        }
        else
        {
            int seqLen = utf8CharLen(text + i);
            for (int k = 0; k < seqLen && i + static_cast<size_t>(k) < size; k++) out += text[i + static_cast<size_t>(k)];
            visCol++;
            i += static_cast<size_t>(seqLen);
        }
    }
}

String TextEdit::expandTabs(const String& text, int startVisCol) const
{
    String out;
    expandTabsInto(text.data(), text.size(), startVisCol, out);
    return out;
}

String TextEdit::expandTabsVisible(const String& text, int startVisCol) const
{
    // Like expandTabs but replaces spaces with · and tab first pos with ·
    String out;
    out.reserve(text.size() * 2);
    int visCol = startVisCol;
    for (size_t i = 0; i < text.size();)
    {
        if (text[i] == '\t')
        {
            int spaces = tabSize_ - (visCol % tabSize_);
            // First position: ·, rest: normal spaces
            out += "\xC2\xB7"; // · U+00B7
            if (spaces > 1) out.append(spaces - 1, ' ');
            visCol += spaces;
            i++;
        }
        else if (text[i] == ' ')
        {
            out += "\xC2\xB7"; // · U+00B7
            visCol++;
            i++;
        }
        else
        {
            int seqLen = utf8CharLen(text.c_str() + i);
            for (int k = 0; k < seqLen && i + k < text.size(); k++) out += text[i + k];
            visCol++;
            i += seqLen;
        }
    }
    return out;
}

int TextEdit::lineColCount(int line) const
{
    if (line < 0 || line >= static_cast<int>(lines_.size())) return 0;
    return utf8Length(lines_[line]);
}

int TextEdit::visColAt(int line, int col) const
{
    if (col <= 0 || line < 0 || line >= static_cast<int>(lines_.size())) return 0;
    const String& text = lines_[line];
    int visCol = 0;
    if (tabSize_ <= 1 || text.find('\t') == String::npos)
        return min2(col, utf8Length(text));
    const char* byte = text.data();
    const char* end = byte + text.size();
    for (int i = 0; i < col && byte < end; ++i)
    {
        if (*byte == '\t') visCol += tabSize_ - (visCol % tabSize_);
        else ++visCol;
        byte += utf8CharLen(byte);
    }
    return visCol;
}

void TextEdit::clampPos(TextPos& p) const
{
    int lc = static_cast<int>(lines_.size());
    p.line = std::max(0, std::min(p.line, lc - 1));
    p.col = std::max(0, std::min(p.col, lineColCount(p.line)));
}

float TextEdit::colToX(PaintContext& ctx, int line, int col) const
{
    if (line < 0 || line >= static_cast<int>(lines_.size())) return 0;
    String sub;
    return ctx.font.GetTextWidth(expandRange(line, 0, col, 0, sub).c_str());
}

namespace
{

// The column under x in the columns [startCol, endCol) of a line: one walk along its bytes, with width(glyph) the advance of each.
template<typename Width>
int columnAt(const String& text, int startCol, int endCol, int tabSize, float x, Width width)
{
    const char* p = text.c_str();
    const char* const end = p + text.size();
    int visCol = 0;
    for (int k = 0; k < startCol && p < end; ++k)
    {
        if (*p == '\t') visCol += tabSize - (visCol % tabSize);
        else
            visCol++;
        p += utf8CharLen(p);
    }
    float cx = 0;
    for (int col = startCol; col < endCol; ++col)
    {
        float cw;
        if (p < end && *p == '\t')
        {
            const int spaces = tabSize - (visCol % tabSize);
            cw = spaces * width(" ");
            visCol += spaces;
            ++p;
        }
        else
        {
            char glyph[8];
            const int n = p < end ? utf8CharLen(p) : 0;
            for (int k = 0; k < n; ++k) glyph[k] = p[k];
            glyph[n] = '\0';
            cw = width(glyph);
            visCol++;
            p += n;
        }
        if (x < cx + cw * 0.5f) return col;
        cx += cw;
    }
    return endCol;
}

} // namespace

int TextEdit::xToCol(PaintContext& ctx, int line, float x) const
{
    if (line < 0 || line >= static_cast<int>(lines_.size())) return 0;
    return columnAt(lines_[line], 0, lineColCount(line), tabSize_, x, [&](const char* glyph) { return ctx.font.GetTextWidth(glyph); });
}

TextEdit::TextPos TextEdit::hitTestMouse(float localX, float localY) const
{
    auto& wa = WidgetApp::instance();
    if (lineHeight() <= 0) return { 0, 0 };
    int vRow = static_cast<int>((localY + scrollY_) / lineHeight());
    int tvr = totalVisualRows();
    vRow = std::max(0, std::min(vRow, tvr - 1));
    if (vRow < 0) return { 0, 0 };

    auto vp = visualToLogical(vRow);
    int line = vp.line;
    int rowIdx = vp.row;
    if (line < 0 || line >= static_cast<int>(lines_.size())) return { 0, 0 };
    auto& rows = wrapRows_[line];
    if (rowIdx < 0 || rowIdx >= static_cast<int>(rows.size())) return { line, 0 };

    int startCol = rows[rowIdx].startCol;
    int endCol = rows[rowIdx].endCol;
    float textX = localX - gutterW_ + scrollX_ - Theme::instance().textEditPadding;
    return { line, columnAt(lines_[line], startCol, endCol, tabSize_, textX, [&](const char* glyph) { return wa.textWidth(glyph, overrideFont_, fontScale_); }) };
}

TextEdit::TextPos TextEdit::hitTest(PaintContext& ctx, float localX, float localY) const
{
    int vRow = static_cast<int>((localY + scrollY_) / lineHeight());
    int tvr = totalVisualRows();
    vRow = std::max(0, std::min(vRow, tvr - 1));
    if (vRow < 0) return { 0, 0 };

    auto vp = visualToLogical(vRow);
    int line = vp.line;
    int rowIdx = vp.row;
    if (line < 0 || line >= static_cast<int>(lines_.size())) return { 0, 0 };
    auto& rows = wrapRows_[line];
    if (rowIdx < 0 || rowIdx >= static_cast<int>(rows.size())) return { line, 0 };

    int startCol = rows[rowIdx].startCol;
    int endCol = rows[rowIdx].endCol;
    float textX = localX - gutterW_ + scrollX_ - Theme::instance().textEditPadding;
    return { line, columnAt(lines_[line], startCol, endCol, tabSize_, textX, [&](const char* glyph) { return ctx.font.GetTextWidth(glyph); }) };
}

void TextEdit::deleteSelection()
{
    if (!hasSelection()) return;
    TextPos s = selectionStart(), e = selectionEnd();
    const bool wholeLines = s.col == 0 && e.col == 0;
    const bool afterLastCol = s.col == lineColCount(s.line) && e.col == lineColCount(e.line);
    if (s.line == e.line)
    {
        size_t bs = utf8ByteOffset(lines_[s.line], s.col);
        size_t be = utf8ByteOffset(lines_[s.line], e.col);
        lines_[s.line].erase(bs, be - bs);
    }
    else
    {
        String head = utf8Substr(lines_[s.line], 0, s.col);
        String tail = utf8Substr(lines_[e.line], e.col, lineColCount(e.line));
        lines_[s.line] = head + tail;
        lines_.erase(lines_.begin() + s.line + 1, lines_.begin() + e.line + 1);
    }
    cursor_ = s;
    selAnchor_ = cursor_;
    if (s.line != e.line && wholeLines) linesChanged(s.line, e.line - s.line, 0);
    else if (s.line != e.line && afterLastCol)
        linesChanged(s.line + 1, e.line - s.line, 0);
    else
        linesChanged(s.line, e.line - s.line + 1, 1);
}

void TextEdit::insertTextAtCursor(const String& t, ig::detail::TextHistory::Kind kind)
{
    if (readOnly_) return;
    recordEdit(kind);
    deleteSelection();
    ct::Vector<String> insertLines;
    String line;
    for (char c: t)
    {
        if (c == '\n')
        {
            insertLines.push_back(std::move(line));
            line.clear();
        }
        else if (c != '\r')
            line += c;
    }
    insertLines.push_back(std::move(line));
    const int firstLine = cursor_.line;
    const int added = static_cast<int>(insertLines.size()) - 1;
    const bool beforeLine = cursor_.col == 0 && insertLines.back().empty();
    const bool afterLine = cursor_.col == lineColCount(cursor_.line) && insertLines[0].empty();
    if (insertLines.size() == 1)
    {
        size_t bytePos = utf8ByteOffset(lines_[cursor_.line], cursor_.col);
        lines_[cursor_.line].insert(bytePos, insertLines[0]);
        cursor_.col += utf8Length(insertLines[0]);
    }
    else
    {
        String tail = utf8Substr(lines_[cursor_.line], cursor_.col, lineColCount(cursor_.line));
        lines_[cursor_.line] = utf8Substr(lines_[cursor_.line], 0, cursor_.col) + insertLines[0];
        // The new lines go in at once: what follows the cursor's line moves once, not once for each new line
        // (a paste of thousands of lines moved the rest of the document for each of them)
        const size_t first = static_cast<size_t>(cursor_.line);
        const size_t newLines = insertLines.size() - 1;
        const size_t before = lines_.size();
        lines_.resize(before + newLines);
        for (size_t i = before; i-- > first + 1;) lines_[i + newLines] = static_cast<String&&>(lines_[i]);
        for (size_t i = 1; i + 1 < insertLines.size(); ++i) lines_[first + i] = static_cast<String&&>(insertLines[i]);
        int lastIdx = cursor_.line + static_cast<int>(insertLines.size()) - 1;
        lines_[static_cast<size_t>(lastIdx)] = insertLines.back() + tail;
        cursor_.line = lastIdx;
        cursor_.col = utf8Length(insertLines.back());
    }
    selAnchor_ = cursor_;
    if (added > 0 && beforeLine) linesChanged(firstLine, 0, added);
    else if (added > 0 && afterLine)
        linesChanged(firstLine + 1, 0, added);
    else
        linesChanged(firstLine, 1, added + 1);
    committedEdit(kind);
    markDirty();
    notifyEdited();
}

bool TextEdit::notifyEdited()
{
    if (holdNotify_) return false;
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    textChanged.emit();
    if (app.hasGone(this, seen)) return true;
    cursorMoved.emit(cursor_);
    return false;
}

void TextEdit::splitLine()
{
    if (readOnly_) return;
    recordEdit(ig::detail::TextHistory::Kind::Other);
    deleteSelection();
    const int line = cursor_.line;
    const int length = lineColCount(line);
    const int col = cursor_.col;
    String tail = utf8Substr(lines_[line], col, length);
    lines_[line] = utf8Substr(lines_[line], 0, col);
    lines_.insert(lines_.begin() + line + 1, tail);
    cursor_.line++;
    cursor_.col = 0;
    selAnchor_ = cursor_;
    if (col == 0) linesChanged(line, 0, 1);
    else if (col == length)
        linesChanged(line + 1, 0, 1);
    else
        linesChanged(line, 1, 2);
    committedEdit(ig::detail::TextHistory::Kind::Other);
    markDirty();
    notifyEdited();
}

void TextEdit::mergeWithPrevLine()
{
    if (cursor_.line <= 0) return;
    const int line = cursor_.line;
    const bool lineEmpty = lines_[line].empty();
    const bool prevEmpty = lines_[line - 1].empty();
    int prevCol = lineColCount(line - 1);
    lines_[line - 1] += lines_[line];
    lines_.erase(lines_.begin() + line);
    cursor_.line--;
    cursor_.col = prevCol;
    selAnchor_ = cursor_;
    if (lineEmpty) linesChanged(line, 1, 0);
    else if (prevEmpty)
        linesChanged(line - 1, 1, 0);
    else
        linesChanged(line - 1, 2, 1);
}

void TextEdit::mergeWithNextLine()
{
    if (cursor_.line >= static_cast<int>(lines_.size()) - 1) return;
    const int line = cursor_.line;
    const bool lineEmpty = lines_[line].empty();
    const bool nextEmpty = lines_[line + 1].empty();
    lines_[line] += lines_[line + 1];
    lines_.erase(lines_.begin() + line + 1);
    if (nextEmpty) linesChanged(line + 1, 1, 0);
    else if (lineEmpty)
        linesChanged(line, 1, 0);
    else
        linesChanged(line, 2, 1);
}

float TextEdit::computeGutterWidth(const ig::retained::Font& font) const
{
    if (!showLineNumbers_) return 0;
    char buf[16];
    snprintf(buf, sizeof(buf), "%d", std::max(static_cast<int>(lines_.size()), 99));
    return WidgetApp::instance().textWidth(buf, &font) + Theme::instance().gutterPadding * 2;
}

float TextEdit::computeLineHeight(const ig::retained::Font& font) const
{
    (void) font;
    return Theme::instance().fontSize + Theme::instance().lineSpacing;
}

// ── Word-wrap ─────────────────────────────────────────────────────────────────

TextEdit::WrapLine TextEdit::measureLine(PaintContext& ctx, const String& line, float textW) const
{
    WrapLine out;
    out.width = line.find('\t') == String::npos ? ctx.font.GetTextWidth(line.c_str()) : ctx.font.GetTextWidth(expandTabs(line).c_str());
    if (!wordWrap_ || textW <= 0)
    {
        out.rows.push_back({ 0, static_cast<int>(utf8Length(line)) });
        return out;
    }

    ct::Vector<float> widths;
    ct::Vector<bool> spaces;
    char glyph[8];
    for (size_t b = 0; b < line.size();)
    {
        const int n = utf8CharLen(line.c_str() + b);
        for (int k = 0; k < n; ++k) glyph[k] = line[b + k];
        glyph[n] = '\0';
        widths.push_back(ctx.font.GetTextWidth(glyph));
        spaces.push_back(line[b] == ' ');
        b += static_cast<size_t>(n);
    }
    const int len = static_cast<int>(widths.size());
    if (len == 0)
    {
        out.rows.push_back({ 0, len });
        return out;
    }

    int start = 0;
    while (start < len)
    {
        int end = start, lastSpace = -1;
        float w = 0;
        while (end < len)
        {
            if (w + widths[end] > textW && end > start) break;
            if (spaces[end]) lastSpace = end;
            w += widths[end];
            end++;
        }
        if (end < len && lastSpace > start) end = lastSpace + 1;
        out.rows.push_back({ start, end });
        start = end;
    }
    return out;
}

void TextEdit::rebuildWrap(PaintContext& ctx)
{
    float textW = rect_.w - gutterW_ - Theme::instance().textEditPadding * 2;
    WrapKey key;
    key.width = wordWrap_ ? textW : 0.0f;
    key.font = ctx.buFont;
    key.scale = ctx.font.scale;
    key.tabSize = tabSize_;
    key.wrap = wordWrap_;
    if (!(key == wrapKey_))
    {
        wrapCache_.clear();
        wrapKey_ = key;
    }

    // Without wrapping a line is one row and its width: measuring it again, on the rare full rebuild (a new text, a new font or scale,
    // a width of wrapping), costs less than keeping a second copy of every line to find it by (the cache was a string, a hash entry and a
    // list of rows for each distinct line: half of what a line of 55 characters held). With wrapping the lines that did not change
    // are not measured again, as before.
    const bool keepCache = wordWrap_;
    ct::HashMap<String, WrapLine> cache;
    if (keepCache) cache.reserve(lines_.size());
    else
        wrapCache_.clear();
    wrapRows_.clear();
    wrapRows_.resize(lines_.size());
    lineWidths_.clear();
    lineWidths_.resize(lines_.size());
    staleWrapLines_.clear();
    widestLineGone_ = false;
    wrapWidth_ = textW;
    maxContentW_ = 0;

    for (int i = 0; i < static_cast<int>(lines_.size()); ++i)
    {
        const String& line = lines_[i];
        WrapLine reused;
        WrapLine* entry = nullptr;
        if (!keepCache)
        {
            reused = measureLine(ctx, line, textW);
            entry = &reused;
        }
        else if (wrapCache_.erase(line, reused)) entry = &cache.put(line, static_cast<WrapLine&&>(reused));
        else if (!(entry = cache.find(line)))
            entry = &cache.put(line, measureLine(ctx, line, textW));
        lineWidths_[i] = entry->width;
        if (entry->width > maxContentW_) maxContentW_ = entry->width;

        // If a line filter hides this line, give it 0 visual rows
        if (lineFilterCb_ && !lineFilterCb_(i)) continue;
        wrapRows_[i] = entry->rows;
    }
    if (keepCache) wrapCache_ = static_cast<ct::HashMap<String, WrapLine>&&>(cache);
    wrapDirty_ = false;
    rowStartsDirty_ = true;
}

bool TextEdit::wrapNeedsRebuild(const PaintContext& ctx, float textW) const
{
    if (wrapDirty_ || wrapRows_.size() != lines_.size()) return true;
    if (wrapKey_.font != ctx.buFont || wrapKey_.scale != ctx.font.scale ||
            wrapKey_.tabSize != tabSize_ || wrapKey_.wrap != wordWrap_)
        return true;
    return wordWrap_ && std::abs(textW - wrapWidth_) > 1.0f;
}

void TextEdit::shiftMarkers(int line, int removed, int inserted)
{
    if (markers_.empty()) return;
    const int delta = inserted - removed;
    ct::HashMap<int, ct::HashSet<int>> moved;
    for (auto& entry: markers_)
    {
        int at = entry.key;
        if (at >= line + removed) at += delta;
        else if (at >= line)
        {
            // A marker on a line that is gone goes with it; one on a changed
            // line stays there, on the last line the change left if it shrank.
            if (inserted == 0) continue;
            at = std::min(at, line + inserted - 1);
        }
        ct::HashSet<int>& types = moved[at];
        for (int type: entry.value) types.insert(type);
    }
    markers_ = std::move(moved);
}

void TextEdit::swapLineMarkers(int a, int b)
{
    ct::HashSet<int> atA, atB;
    const bool hadA = markers_.erase(a, atA);
    const bool hadB = markers_.erase(b, atB);
    if (hadA) markers_[b] = std::move(atA);
    if (hadB) markers_[a] = std::move(atB);
}

void TextEdit::linesChanged(int line, int removed, int inserted)
{
    shiftMarkers(line, removed, inserted);
    onLinesChanged(line, removed, inserted);
    if (wrapDirty_) return;
    const int count = static_cast<int>(wrapRows_.size());
    if (line < 0 || removed < 0 || inserted < 0 || line + removed > count ||
            count - removed + inserted != static_cast<int>(lines_.size()))
    {
        wrapDirty_ = true;
        return;
    }

    int kept = 0;
    for (int stale: staleWrapLines_)
    {
        if (stale >= line + removed) staleWrapLines_[kept++] = stale + inserted - removed;
        else if (stale < line)
            staleWrapLines_[kept++] = stale;
    }
    staleWrapLines_.resize(kept);
    for (int i = line; i < line + removed; ++i)
        if (lineWidths_[i] >= maxContentW_) widestLineGone_ = true;

    const int delta = inserted - removed;
    if (delta > 0)
    {
        wrapRows_.resize(count + delta);
        lineWidths_.resize(count + delta);
        for (int i = count - 1; i >= line + removed; --i)
        {
            wrapRows_[i + delta] = std::move(wrapRows_[i]);
            lineWidths_[i + delta] = lineWidths_[i];
        }
    }
    else if (delta < 0)
    {
        for (int i = line + removed; i < count; ++i)
        {
            wrapRows_[i + delta] = std::move(wrapRows_[i]);
            lineWidths_[i + delta] = lineWidths_[i];
        }
        wrapRows_.resize(count + delta);
        lineWidths_.resize(count + delta);
    }
    for (int i = line; i < line + inserted; ++i)
    {
        wrapRows_[i].clear();
        wrapRows_[i].push_back({ 0, lineColCount(i) });
        lineWidths_[i] = 0.0f;
        staleWrapLines_.push_back(i);
    }
    rowStartsDirty_ = true;
}

void TextEdit::measureStaleLines(PaintContext& ctx)
{
    for (int line: staleWrapLines_)
    {
        WrapLine measured = measureLine(ctx, lines_[line], wrapWidth_);
        lineWidths_[line] = measured.width;
        if (measured.width > maxContentW_) maxContentW_ = measured.width;
        if (lineFilterCb_ && !lineFilterCb_(line)) wrapRows_[line].clear();
        else
            wrapRows_[line] = std::move(measured.rows);
    }
    staleWrapLines_.clear();
    rowStartsDirty_ = true;
    if (widestLineGone_)
    {
        maxContentW_ = 0;
        for (float width: lineWidths_)
            if (width > maxContentW_) maxContentW_ = width;
        widestLineGone_ = false;
    }
}

const ct::Vector<int>& TextEdit::rowStarts() const
{
    const int lines = static_cast<int>(wrapRows_.size());
    if (rowStartsDirty_ || static_cast<int>(rowStarts_.size()) != lines + 1)
    {
        rowStarts_.resize(lines + 1);
        int row = 0;
        for (int i = 0; i < lines; ++i)
        {
            rowStarts_[i] = row;
            row += static_cast<int>(wrapRows_[i].size());
        }
        rowStarts_[lines] = row;
        rowStartsDirty_ = false;
    }
    return rowStarts_;
}

void TextEdit::updateWrap(PaintContext& ctx)
{
    const float textW = rect_.w - gutterW_ - Theme::instance().textEditPadding * 2;
    if (wrapNeedsRebuild(ctx, textW)) rebuildWrap(ctx);
    else if (!staleWrapLines_.empty() || widestLineGone_)
        measureStaleLines(ctx);
    if (revealCursor_)
    {
        ensureCursorVisible();
        revealCursor_ = false;
    }
}

int TextEdit::totalVisualRows() const
{
    const ct::Vector<int>& starts = rowStarts();
    return starts[starts.size() - 1];
}

TextEdit::VisualPos TextEdit::visualToLogical(int visualRow) const
{
    const ct::Vector<int>& starts = rowStarts();
    const int lines = static_cast<int>(wrapRows_.size());
    if (lines == 0) return { 0, 0 };
    if (visualRow < 0) return { 0, visualRow };
    if (visualRow >= starts[lines])
        return { lines - 1, static_cast<int>(wrapRows_[lines - 1].size()) - 1 };
    int low = 0, high = lines - 1;
    while (low < high)
    {
        const int mid = (low + high + 1) / 2;
        if (starts[mid] <= visualRow) low = mid;
        else
            high = mid - 1;
    }
    return { low, visualRow - starts[low] };
}

int TextEdit::lineAtVisualRow(int visualRow) const
{
    return visualToLogical(visualRow).line;
}

int TextEdit::logicalToVisualRow(int line, int row) const
{
    const ct::Vector<int>& starts = rowStarts();
    const int lines = static_cast<int>(wrapRows_.size());
    return starts[std::max(0, std::min(line, lines))] + row;
}

void TextEdit::ensureCursorVisible()
{
    if (lineHeight() <= 0 || rect_.h <= 0) return;
    revealCursor_ = true;

    int cursorRowInLine = 0;
    if (!wrapRows_.empty() && cursor_.line < static_cast<int>(wrapRows_.size()))
    {
        auto& rows = wrapRows_[cursor_.line];
        for (int r = 0; r < static_cast<int>(rows.size()); ++r)
        {
            if (cursor_.col >= rows[r].startCol &&
                    (cursor_.col <= rows[r].endCol || r == static_cast<int>(rows.size()) - 1))
            {
                cursorRowInLine = r;
                break;
            }
        }
    }
    int cursorVRow = logicalToVisualRow(cursor_.line, cursorRowInLine);
    float cy = cursorVRow * lineHeight();

    const float inset = fminf(topInset_, rect_.h * 0.5f);
    if (cy < scrollY_ + inset) scrollY_ = cy - inset;
    else if (cy + lineHeight() > scrollY_ + rect_.h)
        scrollY_ = cy + lineHeight() - rect_.h;

    float maxY = std::max(0.0f, totalVisualRows() * lineHeight() - rect_.h);
    scrollY_ = std::max(0.0f, std::min(scrollY_, maxY));

    if (wordWrap_ || cursor_.line < 0 || cursor_.line >= static_cast<int>(lines_.size())) return;
    String before;
    const float cx = WidgetApp::instance().textWidth(expandRange(cursor_.line, 0, cursor_.col, 0, before).c_str(), overrideFont_, fontScale_);
    const float view = textViewWidth();
    const float margin = std::min(view * 0.25f, 20.0f);
    if (cx < scrollX_) scrollX_ = cx - margin;
    else if (cx > scrollX_ + view)
        scrollX_ = cx - view + margin;
    scrollX_ = std::max(0.0f, scrollX_);
}

void TextEdit::updateGutterWidth(PaintContext& ctx)
{
    if (ctx.buFont) gutterW_ = computeGutterWidth(*ctx.buFont) * fontScale_ + extraGutterW_;
    else
        gutterW_ = (showLineNumbers_ ? 36.0f * fontScale_ : 0.0f) + extraGutterW_;
}

float TextEdit::textViewWidth() const
{
    return rect_.w - gutterW_ - Theme::instance().textEditPadding * 2;
}

float TextEdit::maxScrollX() const
{
    return wordWrap_ ? 0.0f : std::max(0.0f, maxContentW_ - textViewWidth());
}

// ── Paint ─────────────────────────────────────────────────────────────────────

void TextEdit::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const auto& t = Theme::instance();
    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;
    Rect clipped;

    {
        // the caret blinks by the application's clock, not by the number of frames painted: frames are skipped when nothing
        // changes, and the paint asks for the next one when the caret is due to flip
        WidgetApp& app = WidgetApp::instance();
        blinkTimer_ = app.blinkTime(blinkTimer_, blinkClock_);
        if (isFocused() && !readOnly_) app.requestFrameIn((blinkTimer_ < 0.5f ? 0.5f - blinkTimer_ : 1.0f - blinkTimer_) + 0.001f);
    }

    ctx.font.SetFontSize(t.fontSize);
    ctx.font.scale = fontScale_;

    if (overrideFont_) ctx.pushFont(overrideFont_);

    updateGutterWidth(ctx);
    FitClip fit(ctx, abs, gutterW_ + 1.0f, 0.0f);

    updateWrap(ctx);
    scrollX_ = std::max(0.0f, std::min(scrollX_, maxScrollX()));

    float pad = t.textEditPadding;
    Rect textArea = { abs.x + gutterW_, abs.y, abs.w - gutterW_, abs.h };
    Rect fullArea = { abs.x, abs.y, abs.w, abs.h };

    int totalVRows = totalVisualRows();
    const bool enabled = isEnabledInTree();
    const Color textColor = enabled ? t.textColor : t.textDisabled;

    // Background
    const Color bg = enabled ? t.inputBg : t.panelColor;
    if (ctx.clipRectIntersect(abs, clipped))
    {
        ctx.fill.SetColor(bg.r, bg.g, bg.b, bg.a);
        ctx.fill.RoundedRectangle(static_cast<int>(clipped.x), static_cast<int>(clipped.y),
                static_cast<int>(clipped.w), static_cast<int>(clipped.h), t.borderRadius, 6, true);
    }

    // Gutter
    if (showLineNumbers_ && gutterW_ > 0)
    {
        Rect gutterRect = { abs.x, abs.y, gutterW_, abs.h };
        if (ctx.clipRectIntersect(gutterRect, clipped))
        {
            ctx.fill.SetColor(t.gutterBg.r, t.gutterBg.g, t.gutterBg.b, t.gutterBg.a);
            ctx.fill.Rectangle(static_cast<int>(clipped.x), static_cast<int>(clipped.y),
                    static_cast<int>(clipped.w), static_cast<int>(clipped.h), true);
        }
    }

    ctx.font.SetBatch(&ctx.text);

    int firstVRow = std::max(0, static_cast<int>(scrollY_ / lineHeight()));
    int lastVRow = std::min(firstVRow + static_cast<int>(abs.h / lineHeight()) + 2, totalVRows - 1);

    // Cursor visual row
    int cursorVRow = 0, cursorRowInLine = 0;
    if (!wrapRows_.empty() && cursor_.line < static_cast<int>(wrapRows_.size()))
    {
        auto& rows = wrapRows_[cursor_.line];
        for (int r = 0; r < static_cast<int>(rows.size()); ++r)
        {
            if (cursor_.col >= rows[r].startCol &&
                    (cursor_.col <= rows[r].endCol || r == static_cast<int>(rows.size()) - 1))
            {
                cursorRowInLine = r;
                break;
            }
        }
        cursorVRow = logicalToVisualRow(cursor_.line, cursorRowInLine);
    }

    ctx.pushClip(abs);
    for (int vr = firstVRow; showLineNumbers_ && vr <= lastVRow; ++vr)
    {
        auto vp = visualToLogical(vr);
        int i = vp.line;
        int rowIdx = vp.row;
        if (i < 0 || i >= static_cast<int>(lines_.size())) continue;
        float ly = abs.y + vr * lineHeight() - scrollY_;
        float lty = ly + lineHeight() - t.lineSpacing;
        if (ly + lineHeight() < abs.y || ly > abs.y + abs.h) continue;
        if (rowIdx == 0)
        {
            char numBuf[16];
            snprintf(numBuf, sizeof(numBuf), "%d", i + 1);
            float numW = ctx.font.GetTextWidth(numBuf);
            Color numColor =
                    (i == cursor_.line && isFocused()) ? t.lineNumberActive : t.lineNumberColor;
            ctx.font.SetColor(numColor);
            float numGutterW = gutterW_ - extraGutterW_;
            ctx.font.Print(numBuf, abs.x + numGutterW - numW - t.gutterPadding, lty);

            // Gutter markers (left of line numbers)
            ct::HashSet<int>* lineMarkers = markers_.find(i);
            if (lineMarkers)
            {
                float markerR = lineHeight() * 0.3f;
                float mx = abs.x + markerR + 3.0f;
                float my = ly + lineHeight() * 0.5f;
                // Pick highest-priority marker color
                Color mc = { 100, 100, 100, 255 }; // default grey
                if (lineMarkers->contains(static_cast<int>(MarkerType::Error)))
                    mc = { 220, 50, 50, 255 };
                else if (lineMarkers->contains(static_cast<int>(MarkerType::Breakpoint)))
                    mc = { 200, 60, 60, 255 };
                else if (lineMarkers->contains(static_cast<int>(MarkerType::Warning)))
                    mc = { 220, 180, 40, 255 };
                else if (lineMarkers->contains(static_cast<int>(MarkerType::Bookmark)))
                    mc = { 60, 120, 220, 255 };
                else if (lineMarkers->contains(static_cast<int>(MarkerType::Info)))
                    mc = { 80, 180, 80, 255 };
                ctx.fill.SetColor(mc.r, mc.g, mc.b, mc.a);
                ctx.fillCircle(mx, my, markerR);
            }
        }
    }
    ctx.popClip();

    ctx.pushClip(textArea);
    const bool composing = isFocused() && enabled && !readOnly_ && !preEdit_.empty() && paintsDocumentPreEdit();
    float compositionAdvance = 0.0f;

    for (int vr = firstVRow; vr <= lastVRow; ++vr)
    {
        auto vp = visualToLogical(vr);
        int i = vp.line;
        int rowIdx = vp.row;
        if (i < 0 || i >= static_cast<int>(lines_.size())) continue;
        auto& rows = wrapRows_[i];
        if (rowIdx < 0 || rowIdx >= static_cast<int>(rows.size())) continue;

        int startCol = rows[rowIdx].startCol;
        int endCol = rows[rowIdx].endCol;
        int startVisCol = visColAt(i, startCol);
        // The text of the row, tabs expanded, in a string the widget keeps between frames (a copy of the line
        // and another with the tabs expanded were made for every visible row, in every frame)
        expandTabsInto(lines_[i].c_str() + utf8ByteOffset(lines_[i], startCol), utf8ByteOffset(lines_[i], endCol) - utf8ByteOffset(lines_[i], startCol),
                startVisCol, rowScratch_);
        const String& rowText = rowScratch_;

        float ly = abs.y + vr * lineHeight() - scrollY_;
        float lty = ly + lineHeight() - t.lineSpacing; // baseline

        if (ly + lineHeight() < abs.y || ly > abs.y + abs.h) continue;

        // Selection highlight, fainter when another widget has the focus: a
        // find that leaves the focus in its own box still shows its match.
        if (hasSelection())
        {
            TextPos s = selectionStart(), e = selectionEnd();
            if ((i > s.line || (i == s.line && endCol > s.col)) &&
                    (i < e.line || (i == e.line && startCol < e.col)))
            {
                int selS = (i == s.line) ? std::max(startCol, s.col) : startCol;
                int selE = (i == e.line) ? std::min(endCol, e.col) : endCol;
                if (i > s.line && i < e.line)
                {
                    selS = startCol;
                    selE = endCol;
                }
                if (selS < selE)
                {
                    const String& pre = expandRange(i, startCol, selS, startVisCol, rangeScratch_[0]);
                    const String& sel = expandRange(i, startCol, selE, startVisCol, rangeScratch_[1]);
                    float sx1 = textArea.x + pad + ctx.font.GetTextWidth(pre.c_str()) - scrollX_;
                    float sx2 = textArea.x + pad + ctx.font.GetTextWidth(sel.c_str()) - scrollX_;
                    if (i < e.line && selE == endCol) sx2 += 6;
                    float cx1 = std::max(sx1, textArea.x);
                    float cx2 = std::min(sx2, textArea.x + textArea.w);
                    if (cx1 < cx2)
                    {
                        const float dim = isFocused() ? 1.0f : 0.7f;
                        ctx.fill.SetColor(t.selectionColor.r, t.selectionColor.g,
                                t.selectionColor.b, static_cast<unsigned char>(t.selectionColor.a * dim));
                        ctx.fill.Rectangle(static_cast<int>(cx1), static_cast<int>(ly),
                                static_cast<int>(cx2 - cx1), static_cast<int>(lineHeight()), true);
                    }
                }
            }
        }

        // Current-line highlight
        if (isFocused() && !hasSelection() && i == cursor_.line)
        {
            Rect lineRect = { textArea.x, ly, textArea.w, lineHeight() };
            Rect lc2;
            if (ctx.clipRectIntersect(lineRect, lc2))
            {
                ctx.fill.SetColor(t.currentLineHighlight.r, t.currentLineHighlight.g,
                        t.currentLineHighlight.b, t.currentLineHighlight.a);
                ctx.fill.Rectangle(static_cast<int>(lc2.x), static_cast<int>(lc2.y),
                        static_cast<int>(lc2.w), static_cast<int>(lc2.h), true);
            }
        }

        // Row text (with optional syntax highlighting)
        float tx = textArea.x + pad - scrollX_;
        if (composing && vr == cursorVRow)
        {
            const String& before = expandRange(i, startCol, cursor_.col, startVisCol, rangeScratch_[0]);
            const String& after = expandRange(i, cursor_.col, endCol, visColAt(i, cursor_.col), rangeScratch_[1]);
            ctx.font.SetColor(textColor);
            ctx.font.Print(before.c_str(), tx, lty);
            const float from = tx + ctx.font.GetTextWidth(before.c_str());
            const float to = from + ctx.font.GetTextWidth(preEdit_.c_str());
            ctx.font.Print(preEdit_.c_str(), from, lty);
            ctx.font.Print(after.c_str(), to, lty);
            rangeScratch_[1].assign(preEdit_.data(), static_cast<size_t>(preEditCursor_));
            compositionAdvance = ctx.font.GetTextWidth(rangeScratch_[1].c_str());
            const int underline = static_cast<int>(lty + 2.0f);
            ctx.line.SetColor(textColor.r, textColor.g, textColor.b, textColor.a);
            ctx.line.Line2D(static_cast<int>(from), underline, static_cast<int>(to), underline);
        }
        else if ((syntaxSpanCb_ || syntaxCb_) && rowIdx == 0 && !lines_[i].empty())
        {
            ct::Vector<ColorSpan> ownedSpans;
            const ct::Vector<ColorSpan>* spanList = syntaxSpanCb_ ? syntaxSpanCb_(i, lines_[i]) : nullptr;
            if (!spanList)
            {
                if (syntaxCb_) ownedSpans = syntaxCb_(i, lines_[i]);
                spanList = &ownedSpans;
            }
            const ct::Vector<ColorSpan>& spans = *spanList;
            if (spans.empty())
            {
                ctx.font.SetColor(textColor);
                ctx.font.Print(rowText.c_str(), tx, lty);
            }
            else
            {
                // Render text span by span, tracking visual column for correct tab expansion
                float cx = tx;
                int prevCol = startCol;
                int curVisCol = 0;
                const String& text = lines_[i];
                const float reach = 4.0f * lineHeight();
                size_t first = 0;
                // The bytes of the columns, found going on from the last one asked for
                int knownCol = startCol;
                size_t knownByte = utf8ByteOffset(text, startCol);
                auto byteOf = [&](int col)
                {
                    if (col < knownCol)
                    {
                        knownCol = 0;
                        knownByte = 0;
                    }
                    while (col - knownCol >= 32 && text.size() - knownByte >= 32 && utf8AsciiRun(text.c_str() + knownByte))
                    {
                        knownCol += 32;
                        knownByte += 32;
                    }
                    for (; knownCol < col && knownByte < text.size(); ++knownCol) knownByte += static_cast<size_t>(utf8CharLen(text.c_str() + knownByte));
                    return knownByte;
                };
                auto part = [&](int from, int to, String& out) -> const String&
                {
                    const size_t b0 = byteOf(from), b1 = byteOf(to);
                    expandTabsInto(text.c_str() + b0, b1 > b0 ? b1 - b0 : 0, curVisCol, out);
                    return out;
                };
                // A long line scrolled to the right starts at the last span that ends before the view (with no tab, a byte of the row's
                // text is a byte of the line)
                size_t startByte = 0;
                float startX = 0.0f;
                if (rowText.size() == text.size() && ctx.font.TextStart(rowText.c_str(), textArea.x - reach - tx, startByte, startX) && startByte > 0)
                {
                    bool inOrder = true;
                    for (size_t k = 1; k < spans.size() && inOrder; ++k)
                        inOrder = spans[k].startCol >= spans[k - 1].endCol && spans[k].endCol >= spans[k].startCol;
                    const int seenFrom = utf8Length(text) - utf8Length(text.c_str() + startByte, text.size() - startByte);
                    size_t low = 0, high = inOrder ? spans.size() : 0;
                    while (low < high)
                    {
                        const size_t middle = (low + high) / 2;
                        if (spans[middle].endCol <= seenFrom) low = middle + 1;
                        else high = middle;
                    }
                    if (low > 0 && spans[low - 1].endCol > startCol)
                    {
                        first = low;
                        const int col = spans[low - 1].endCol;
                        cx = tx + ctx.font.GetTextWidth(part(startCol, col, rangeScratch_[0]).c_str());
                        prevCol = curVisCol = col;
                    }
                }
                for (size_t k = first; k < spans.size() && cx <= textArea.x + textArea.w + reach; ++k)
                {
                    const ColorSpan& sp = spans[k];
                    int s0 = std::max(sp.startCol, startCol);
                    int s1 = std::min(sp.endCol, endCol);
                    if (s0 >= s1) continue;
                    // Gap before span (default color)
                    if (s0 > prevCol)
                    {
                        const String& gap = part(prevCol, s0, rangeScratch_[0]);
                        ctx.font.SetColor(textColor);
                        ctx.font.Print(gap.c_str(), cx, lty);
                        cx += ctx.font.GetTextWidth(gap.c_str());
                        curVisCol += utf8Length(gap);
                    }
                    // Colored span
                    const String& seg = part(s0, s1, rangeScratch_[1]);
                    ctx.font.SetColor(enabled ? sp.color : textColor);
                    ctx.font.Print(seg.c_str(), cx, lty);
                    cx += ctx.font.GetTextWidth(seg.c_str());
                    curVisCol += utf8Length(seg);
                    prevCol = s1;
                }
                // Trailing text after last span
                if (prevCol < endCol && cx <= textArea.x + textArea.w + reach)
                {
                    const String& tail = part(prevCol, endCol, rangeScratch_[0]);
                    ctx.font.SetColor(textColor);
                    ctx.font.Print(tail.c_str(), cx, lty);
                }
            }
        }
        else
        {
            ctx.font.SetColor(textColor);
            ctx.font.Print(rowText.c_str(), tx, lty);
        }
    }

    // Cursor line
    if (isFocused() && enabled && !readOnly_)
    {
        float cy = abs.y + cursorVRow * lineHeight() - scrollY_;
        int rowStart = 0;
        if (cursor_.line < static_cast<int>(wrapRows_.size()) &&
                cursorRowInLine < static_cast<int>(wrapRows_[cursor_.line].size()))
            rowStart = wrapRows_[cursor_.line][cursorRowInLine].startCol;

        int rowStartVisCol = visColAt(cursor_.line, rowStart);
        const String& pre = expandRange(cursor_.line, rowStart, cursor_.col, rowStartVisCol, rangeScratch_[0]);
        float cx = textArea.x + pad + ctx.font.GetTextWidth(pre.c_str()) - scrollX_ + compositionAdvance;
        caretRect_ = {max2(textArea.x, min2(cx, textArea.x + textArea.w)),
            max2(abs.y, min2(cy, abs.y + abs.h - lineHeight())), 1.0f, lineHeight()};

        if ((blinkTimer_ < 0.5f || composing) && cx >= textArea.x && cx <= textArea.x + textArea.w && cy >= abs.y &&
                cy + lineHeight() <= abs.y + abs.h)
        {
            ctx.line.SetColor(t.textColor.r, t.textColor.g, t.textColor.b, t.textColor.a);
            ctx.line.Line2D(static_cast<int>(cx), static_cast<int>(cy + 1), static_cast<int>(cx),
                    static_cast<int>(cy + lineHeight() - 1));
        }
    }

    // Scrollbar — inside same clip so it merges
    const float barW = barW_; // (the theme's, taken at layout: painting does not ask the theme)
    float totalH = totalVRows * lineHeight();
    bool needVBar = totalH > abs.h;
    if (needVBar)
    {
        float trackH = abs.h;
        float thumbH = std::max(t.scrollbarMinThumb, trackH * (trackH / totalH));
        float maxSc = totalH - trackH;
        float thumbY = (maxSc > 0) ? abs.y + (scrollY_ / maxSc) * (trackH - thumbH) : abs.y;
        ctx.fill.SetColor(t.scrollbarThumb.r, t.scrollbarThumb.g, t.scrollbarThumb.b,
                t.scrollbarThumb.a);
        // (a widget of an enormous or not-a-number size: the positions come out of its rectangle, and a float that does not fit an int is
        // not a cast to write)
        ctx.fill.Rectangle(Math::toInt(abs.x + abs.w - barW), Math::toInt(thumbY), Math::toInt(barW), Math::toInt(thumbH), true);
    }
    const float maxSx = maxScrollX();
    if (maxSx > 0.0f)
    {
        float trackW = textArea.w - (needVBar ? barW : 0.0f);
        float thumbW = std::max(t.scrollbarMinThumb, trackW * (trackW / (trackW + maxSx)));
        float thumbX = textArea.x + (scrollX_ / maxSx) * (trackW - thumbW);
        ctx.fill.SetColor(t.scrollbarThumb.r, t.scrollbarThumb.g, t.scrollbarThumb.b,
                t.scrollbarThumb.a);
        ctx.fill.Rectangle(Math::toInt(thumbX), Math::toInt(abs.y + abs.h - barW), Math::toInt(thumbW), Math::toInt(barW), true);
    }

    ctx.popClip();

    // Border — outside clip so it draws over the content edge cleanly
    Color bc = isFocused() ? t.focusColor : t.inputBorder;
    if (ctx.clipRectIntersect(abs, clipped))
    {
        ctx.line.SetColor(bc.r, bc.g, bc.b, bc.a);
        ctx.line.RoundedRectangle(static_cast<int>(clipped.x), static_cast<int>(clipped.y),
                static_cast<int>(clipped.w), static_cast<int>(clipped.h), t.borderRadius, 6, false);
    }

    if (overrideFont_) ctx.popFont();
    ctx.font.scale = 1.0f; // restore default scale
}

// ── Mouse events ──────────────────────────────────────────────────────────────

void TextEdit::onMousePress(MouseEvent& e)
{
    if (!isEnabledInTree()) return;
    if (e.button != 0 && textclip::onMouse(*this, e)) return; // the right button: the menu; the middle one: paste at the click
    // Gutter click → toggle breakpoint / emit markerClicked
    if (showLineNumbers_ && e.localX < gutterW_)
    {
        int clickedLine = static_cast<int>((e.localY + scrollY_) / lineHeight());
        if (clickedLine >= 0 && clickedLine < static_cast<int>(lines_.size()))
        {
            // Find the highest-priority marker on this line
            ct::HashSet<int>* lineMarkers = markers_.find(clickedLine);
            if (lineMarkers && !lineMarkers->empty())
            {
                MarkerType mt = static_cast<MarkerType>(*lineMarkers->begin());
                markerClicked.emit(clickedLine, mt);
            }
            else
            {
                // No marker yet → emit as Breakpoint toggle
                markerClicked.emit(clickedLine, MarkerType::Breakpoint);
            }
        }
        e.consumed = true;
        return;
    }

    cursor_ = hitTestMouse(e.localX, e.localY);
    clampPos(cursor_);
    selAnchor_ = cursor_;

    // Double-click → select word, triple-click → select line
    if (e.button == 0 && e.clickCount >= 2)
    {
        int line = cursor_.line;
        if (line >= 0 && line < static_cast<int>(lines_.size()))
        {
            if (e.clickCount == 2)
            {
                const auto& text = lines_[line];
                ct::Vector<size_t> starts;
                for (size_t b = 0; b < text.size(); b += utf8CharLen(text.c_str() + b))
                    starts.push_back(b);
                int len = static_cast<int>(starts.size());
                int col = cursor_.col;
                if (col > len) col = len;
                // Letters outside ASCII count as word characters.
                auto isWord = [&text, &starts](int c)
                {
                    const unsigned char ch = static_cast<unsigned char>(text[starts[c]]);
                    return ch >= 0x80 || std::isalnum(ch) || ch == '_';
                };
                int start = col, end = col;
                if (col < len && isWord(col))
                {
                    while (start > 0 && isWord(start - 1)) --start;
                    while (end < len && isWord(end)) ++end;
                }
                else if (col > 0 && isWord(col - 1))
                {
                    start = col - 1;
                    end = col;
                    while (start > 0 && isWord(start - 1)) --start;
                    while (end < len && isWord(end)) ++end;
                }
                selAnchor_ = { line, start };
                cursor_ = { line, end };
            }
            else
            {
                // Triple-click → select entire line
                selAnchor_ = { line, 0 };
                cursor_ = { line, lineColCount(line) };
            }
        }
    }

    dragging_ = true;
    blinkTimer_ = 0;
    ensureCursorVisible();
    markDirty();
    e.consumed = true;
}

void TextEdit::onMouseRelease(MouseEvent& e)
{
    if (dragging_)
    {
        dragging_ = false;
        e.consumed = true;
        textclip::publishSelection(*this); // (last) a selection made with the mouse is the PRIMARY selection
    }
}

void TextEdit::onMouseMove(MouseEvent& e)
{
    if (!isEnabledInTree()) return;
    if (!dragging_) return;
    cursor_ = hitTestMouse(e.localX, e.localY);
    clampPos(cursor_);
    blinkTimer_ = 0;
    markDirty();
    e.consumed = true;
}

void TextEdit::onMouseScroll(MouseEvent& e)
{
    if (!isEnabledInTree()) return;
    revealCursor_ = false;
    const float horizontal = (e.scrollX != 0.0f) ? e.scrollX : (e.shift ? e.scrollY : 0.0f);
    if (horizontal != 0.0f)
    {
        scrollX_ -= horizontal * lineHeight() * 3;
        scrollX_ = std::max(0.0f, std::min(scrollX_, maxScrollX()));
    }
    if (!e.shift)
    {
        scrollY_ -= e.scrollY * lineHeight() * 3;
        float maxY = std::max(0.0f, static_cast<float>(totalVisualRows()) * lineHeight() - rect_.h);
        scrollY_ = std::max(0.0f, std::min(scrollY_, maxY));
    }
    markDirty();
    e.consumed = true;
}

void TextEdit::onKeyPress(KeyEvent& e)
{
    if (!isEnabledInTree()) return;
    if (textclip::onKey(*this, e)) return; // the clipboard keys and Ctrl+A (before the read only check: Shift+Insert is refused there, Ctrl+Insert copies)
    if (readOnly_ && !e.ctrl) return;
    blinkTimer_ = 0;
    int lc = static_cast<int>(lines_.size());

    if (e.ctrl && !e.alt && !e.super && (e.key == ig::retained::Key::Z || e.key == ig::retained::Key::Y))
    {
        const bool again = e.key == ig::retained::Key::Y || e.shift;
        const bool can = recordsHistory_ && (again ? history_.canRedo() : history_.canUndo());
        if (!recordsHistory_ || (readOnly_ && !can)) return;
        e.consumed = true;
        if (!can) return;
        if (again) redo();
        else undo();
        return;
    }

    if (e.ctrl)
    {
        switch (e.key)
        {
            case ig::retained::Key::Home:
                cursor_ = { 0, 0 };
                if (!e.shift) selAnchor_ = cursor_;
                ensureCursorVisible();
                markDirty();
                e.consumed = true;
                return;
            case ig::retained::Key::End:
                cursor_ = { lc - 1, lineColCount(lc - 1) };
                if (!e.shift) selAnchor_ = cursor_;
                ensureCursorVisible();
                markDirty();
                e.consumed = true;
                return;
            default:
                break;
        }
    }

    switch (e.key)
    {
        case ig::retained::Key::Left:
            if (cursor_.col > 0) cursor_.col = utf8GraphemeStep(lines_[cursor_.line], cursor_.col, false);
            else if (cursor_.line > 0)
            {
                cursor_.line--;
                cursor_.col = lineColCount(cursor_.line);
            }
            if (!e.shift) selAnchor_ = cursor_;
            ensureCursorVisible();
            markDirty();
            cursorMoved.emit(cursor_);
            e.consumed = true;
            break;

        case ig::retained::Key::Right:
            if (cursor_.col < lineColCount(cursor_.line)) cursor_.col = utf8GraphemeStep(lines_[cursor_.line], cursor_.col, true);
            else if (cursor_.line < lc - 1)
            {
                cursor_.line++;
                cursor_.col = 0;
            }
            if (!e.shift) selAnchor_ = cursor_;
            ensureCursorVisible();
            markDirty();
            cursorMoved.emit(cursor_);
            e.consumed = true;
            break;

        case ig::retained::Key::Up:
            if (cursor_.line > 0)
            {
                cursor_.line--;
                cursor_.col = std::min(cursor_.col, lineColCount(cursor_.line));
            }
            if (!e.shift) selAnchor_ = cursor_;
            ensureCursorVisible();
            markDirty();
            cursorMoved.emit(cursor_);
            e.consumed = true;
            break;

        case ig::retained::Key::Down:
            if (cursor_.line < lc - 1)
            {
                cursor_.line++;
                cursor_.col = std::min(cursor_.col, lineColCount(cursor_.line));
            }
            if (!e.shift) selAnchor_ = cursor_;
            ensureCursorVisible();
            markDirty();
            cursorMoved.emit(cursor_);
            e.consumed = true;
            break;

        case ig::retained::Key::Home:
            cursor_.col = 0;
            if (!e.shift) selAnchor_ = cursor_;
            ensureCursorVisible();
            markDirty();
            cursorMoved.emit(cursor_);
            e.consumed = true;
            break;

        case ig::retained::Key::End:
            cursor_.col = lineColCount(cursor_.line);
            if (!e.shift) selAnchor_ = cursor_;
            ensureCursorVisible();
            markDirty();
            cursorMoved.emit(cursor_);
            e.consumed = true;
            break;

        case ig::retained::Key::PageUp:
        {
            int jump = std::max(1, visibleLineCount() - 1);
            cursor_.line = std::max(0, cursor_.line - jump);
            cursor_.col = std::min(cursor_.col, lineColCount(cursor_.line));
            if (!e.shift) selAnchor_ = cursor_;
            ensureCursorVisible();
            markDirty();
            e.consumed = true;
            break;
        }
        case ig::retained::Key::PageDown:
        {
            int jump = std::max(1, visibleLineCount() - 1);
            cursor_.line = std::min(lc - 1, cursor_.line + jump);
            cursor_.col = std::min(cursor_.col, lineColCount(cursor_.line));
            if (!e.shift) selAnchor_ = cursor_;
            ensureCursorVisible();
            markDirty();
            e.consumed = true;
            break;
        }

        case ig::retained::Key::Return:
        case ig::retained::Key::KPEnter:
        {
            const uint32_t seen = WidgetApp::instance().deletions();
            splitLine();
            e.consumed = true;
            if (WidgetApp::instance().hasGone(this, seen)) return; // (a handler took the editor out of the tree)
            ensureCursorVisible();
            break;
        }

        case ig::retained::Key::Tab:
        {
            e.consumed = true;
            if (!readOnly_)
            {
                const uint32_t seen = WidgetApp::instance().deletions();
                insertTextAtCursor("\t");
                if (WidgetApp::instance().hasGone(this, seen)) return;
                ensureCursorVisible();
            }
            break;
        }

        case ig::retained::Key::Backspace:
            if (!readOnly_)
            {
                if (hasSelection())
                {
                    recordEdit(ig::detail::TextHistory::Kind::Other);
                    deleteSelection();
                    committedEdit(ig::detail::TextHistory::Kind::Other);
                }
                else if (cursor_.col > 0)
                {
                    recordEdit(ig::detail::TextHistory::Kind::Backspace);
                    size_t byteEnd = utf8ByteOffset(lines_[cursor_.line], cursor_.col);
                    size_t byteStart = utf8PrevOffset(lines_[cursor_.line], byteEnd);
                    cursor_.col = utf8Length(lines_[cursor_.line].substr(0, byteStart));
                    lines_[cursor_.line].erase(byteStart, byteEnd - byteStart);
                    selAnchor_ = cursor_;
                    linesChanged(cursor_.line, 1, 1);
                    committedEdit(ig::detail::TextHistory::Kind::Backspace);
                }
                else if (cursor_.line > 0)
                {
                    recordEdit(ig::detail::TextHistory::Kind::Backspace);
                    mergeWithPrevLine();
                    committedEdit(ig::detail::TextHistory::Kind::Backspace);
                }
                ensureCursorVisible();
                markDirty();
                e.consumed = true;
                if (notifyEdited()) return;
            }
            e.consumed = true;
            break;

        case ig::retained::Key::Delete:
            if (!readOnly_)
            {
                if (hasSelection())
                {
                    recordEdit(ig::detail::TextHistory::Kind::Other);
                    deleteSelection();
                    committedEdit(ig::detail::TextHistory::Kind::Other);
                }
                else if (cursor_.col < lineColCount(cursor_.line))
                {
                    recordEdit(ig::detail::TextHistory::Kind::Delete);
                    size_t bs = utf8ByteOffset(lines_[cursor_.line], cursor_.col);
                    size_t be = utf8NextOffset(lines_[cursor_.line], bs);
                    lines_[cursor_.line].erase(bs, be - bs);
                    selAnchor_ = cursor_;
                    linesChanged(cursor_.line, 1, 1);
                    committedEdit(ig::detail::TextHistory::Kind::Delete);
                }
                else if (cursor_.line < lc - 1)
                {
                    recordEdit(ig::detail::TextHistory::Kind::Delete);
                    mergeWithNextLine();
                    committedEdit(ig::detail::TextHistory::Kind::Delete);
                }
                markDirty();
                e.consumed = true;
                if (notifyEdited()) return;
            }
            e.consumed = true;
            break;

        case ig::retained::Key::Escape:
            clearPreEdit();
            clearSelection();
            e.consumed = true;
            break;

        default:
            break;
    }
}

void TextEdit::onTextInput(KeyEvent& e)
{
    if (!isEnabledInTree()) return;
    if (readOnly_)
    {
        e.consumed = true;
        return;
    }
    String t(e.text);
    if (t.empty()) return;
    clearPreEdit();
    blinkTimer_ = 0;
    e.consumed = true;
    const uint32_t seen = WidgetApp::instance().deletions();
    insertTextAtCursor(t, ig::detail::TextHistory::Kind::Type);
    if (WidgetApp::instance().hasGone(this, seen)) return; // (a handler of textChanged took the editor out of the tree)
    ensureCursorVisible();
}

void TextEdit::onPreEdit(const String& text, int cursor)
{
    if (!text.empty() && (readOnly_ || !isEnabledInTree())) return;
    setPreEdit(text, cursor);
}

void TextEdit::setPreEdit(const String& text, int cursor)
{
    cursor = compositionCursor(text, cursor);
    if (preEdit_ == text && preEditCursor_ == cursor) return;
    preEdit_ = text;
    preEditCursor_ = cursor;
    blinkTimer_ = 0.0f;
    markDirty();
}

void TextEdit::onFocusLost()
{
    clearPreEdit();
}

void TextEdit::clearPreEdit()
{
    if (preEdit_.empty()) return;
    preEdit_.clear();
    preEditCursor_ = 0;
    markDirty();
}

void TextEdit::layout()
{
    Widget::layout();
    barW_ = ScrollBar::thickness(); // (paint draws the bars with this one: the theme is asked at layout)
}

Widget::Vec2f TextEdit::sizeHint() const
{
    return { 300.0f, 200.0f };
}
