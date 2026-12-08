#pragma once

#include "CodeEditor.hpp"

namespace ig
{
namespace retained
{

// The diagnostics of one or more CodeEditors, one row each (the file, the
// line, the message); a click on a row reveals it in its editor.
class DiagnosticsList : public Widget
{
public:
    IG_WIDGET_CLASS(DiagnosticsList, Widget);

    DiagnosticsList() = default;
    ~DiagnosticsList() override;

    void addEditor(CodeEditor* editor);
    void removeEditor(CodeEditor* editor);
    int editorCount() const { return static_cast<int>(editors_.size()); }

    /// @brief The rows, editor by editor, each editor's in order.
    int rowCount() const;
    bool rowAt(int row, CodeEditor*& editor, int& index) const;
    /// @brief Reveals the row's diagnostic in its editor and gives it the focus.
    bool activateRow(int row);
    int selectedRow() const { return selected_; }
    Signal<CodeEditor*, int> activated; // (editor, index in its diagnostics())

    Vec2f sizeHint() const override { return { 200.0f, 120.0f }; }
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseScroll(MouseEvent& e) override;

private:
    friend class CodeEditor;
    void editorGone(CodeEditor* editor);
    ct::Vector<CodeEditor*> editors_;
    int first_ = 0;
    int selected_ = -1;
    float rowHeight_ = 0.0f;
    String scratch_;
};

} // namespace retained
} // namespace ig
