#include "DiagnosticsList.hpp"
#include "WidgetApp.hpp"
#include "pch.hpp"

namespace ig
{
namespace retained
{

DiagnosticsList::~DiagnosticsList()
{
    for (CodeEditor* editor: editors_)
        for (size_t i = 0; i < editor->diagViews_.size(); ++i)
            if (editor->diagViews_[i] == this)
            {
                editor->diagViews_.erase(editor->diagViews_.begin() + i);
                break;
            }
}

void DiagnosticsList::addEditor(CodeEditor* editor)
{
    if (!editor) return;
    for (CodeEditor* e: editors_)
        if (e == editor) return;
    editors_.push_back(editor);
    editor->diagViews_.push_back(this);
    markDirty();
}

void DiagnosticsList::removeEditor(CodeEditor* editor)
{
    for (size_t i = 0; i < editors_.size(); ++i)
        if (editors_[i] == editor)
        {
            editors_.erase(editors_.begin() + i);
            for (size_t j = 0; j < editor->diagViews_.size(); ++j)
                if (editor->diagViews_[j] == this)
                {
                    editor->diagViews_.erase(editor->diagViews_.begin() + j);
                    break;
                }
            selected_ = -1;
            markDirty();
            return;
        }
}

void DiagnosticsList::editorGone(CodeEditor* editor)
{
    for (size_t i = 0; i < editors_.size(); ++i)
        if (editors_[i] == editor)
        {
            editors_.erase(editors_.begin() + i);
            selected_ = -1;
            markDirty();
            return;
        }
}

int DiagnosticsList::rowCount() const
{
    int n = 0;
    for (CodeEditor* e: editors_) n += static_cast<int>(e->diagnostics().size());
    return n;
}

bool DiagnosticsList::rowAt(int row, CodeEditor*& editor, int& index) const
{
    if (row < 0) return false;
    for (CodeEditor* e: editors_)
    {
        const int n = static_cast<int>(e->diagnostics().size());
        if (row < n)
        {
            editor = e;
            index = row;
            return true;
        }
        row -= n;
    }
    return false;
}

bool DiagnosticsList::activateRow(int row)
{
    CodeEditor* editor = nullptr;
    int index = 0;
    if (!rowAt(row, editor, index)) return false;
    selected_ = row;
    const CodeEditor::Diagnostic& d = editor->diagnostics()[static_cast<size_t>(index)];
    editor->reveal(d.range.startLine, d.range.startCol);
    WidgetApp::instance().setFocused(editor);
    markDirty();
    activated.emit(editor, index);
    return true;
}

void DiagnosticsList::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const Theme& t = Theme::instance();
    const Rect abs = absoluteRect();
    ctx.fill.SetColor(t.inputBg);
    ctx.fill.Rectangle(abs.x, abs.y, abs.w, abs.h, true);
    ctx.line.SetColor(t.borderColor);
    ctx.line.Rectangle(abs.x, abs.y, abs.w, abs.h, false);
    const float lh = ctx.font.GetFontSize() + 6.0f;
    rowHeight_ = lh;
    const int rows = rowCount();
    const int fit = static_cast<int>(abs.h / lh);
    if (first_ > rows - fit) first_ = rows - fit;
    if (first_ < 0) first_ = 0;
    ctx.pushClip(abs);
    const float textOffset = (lh - ctx.font.GetFontSize()) * 0.5f + ctx.font.GetAscender();
    for (int i = 0; i <= fit && first_ + i < rows; ++i)
    {
        CodeEditor* editor = nullptr;
        int index = 0;
        if (!rowAt(first_ + i, editor, index)) break;
        const CodeEditor::Diagnostic& d = editor->diagnostics()[static_cast<size_t>(index)];
        const float y = abs.y + i * lh;
        const bool selected = first_ + i == selected_;
        if (selected)
        {
            ctx.fill.SetColor(t.selectionColor);
            ctx.fill.Rectangle(abs.x + 1.0f, y, abs.w - 2.0f, lh, true);
        }
        const EditorColors& c = t.editor;
        const Color color = d.severity == syntax::Severity::Error ? c.diagError
                            : d.severity == syntax::Severity::Warning ? c.diagWarning
                            : d.severity == syntax::Severity::Info ? c.diagInfo : c.diagHint;
        ctx.fill.SetColor(color);
        ctx.fill.Circle(abs.x + 10.0f, y + lh * 0.5f, 4.0f, true);
        char where[64];
        snprintf(where, sizeof where, "%d:%d", d.range.startLine + 1, d.range.startCol + 1);
        scratch_ = editor->fileName().empty() ? String("") : editor->fileName();
        if (!scratch_.empty()) scratch_.push_back(':');
        scratch_.append(where);
        ctx.font.SetColor(selected ? t.selectionText : t.textDisabled);
        ctx.font.Print(scratch_.c_str(), abs.x + 20.0f, y + textOffset);
        const float mx = abs.x + 28.0f + ctx.font.GetTextWidth(scratch_.c_str());
        scratch_ = d.message;
        if (!d.code.empty())
        {
            scratch_.append("  [");
            scratch_.append(d.code.c_str(), d.code.size());
            scratch_.push_back(']');
        }
        ctx.font.SetColor(selected ? t.selectionText : t.textColor);
        ctx.font.Print(scratch_.c_str(), mx, y + textOffset);
    }
    ctx.popClip();
}

void DiagnosticsList::onMousePress(MouseEvent& e)
{
    if (rowHeight_ <= 0.0f || e.button != 0) return;
    const int row = first_ + static_cast<int>(e.localY / rowHeight_);
    if (activateRow(row)) e.consumed = true;
}

void DiagnosticsList::onMouseScroll(MouseEvent& e)
{
    first_ += e.scrollY > 0.0f ? -3 : 3;
    if (first_ < 0) first_ = 0;
    markDirty();
    e.consumed = true;
}

} // namespace retained
} // namespace ig
