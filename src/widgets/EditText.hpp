// The text of a field being edited in a grid (a cell of a DataGrid or a TreeGrid, the value of a row of a
// PropertyGrid): cut at the field, moved to the left only as far as the cursor needs. Private to the
// widgets library.
#pragma once

#include "Widget.hpp"

namespace ig
{
namespace retained
{

// Space between the frame of a field being edited and its text, left and right.
inline constexpr float kEditPad = 3.0f;

// The text of a cell being edited, in the field that starts at fieldX and is fieldW wide (the frame
// is drawn already): all of it, never elided, and cut at the field. `scroll` is how far the text is
// moved to the left, kept between frames: it changes only as far as the cursor needs to stay in sight,
// and goes back as the text gets shorter. `cursor` is a byte offset into `text`.
inline void paintEditText(PaintContext& ctx, const String& text, int cursor, float& scroll, float fieldX, float fieldW,
        float rowY, float rowH, float textY, float ascender, int anchor = -1)
{
    const float left = fieldX + kEditPad;
    const float room = fieldW - 2.0f * kEditPad;
    if (room <= 0.0f) return;
    if (cursor < 0) cursor = 0;
    if (cursor > static_cast<int>(text.size())) cursor = static_cast<int>(text.size());
    const float textW = ctx.font.GetTextWidth(text.c_str());
    static String prefix; // the measured part of the text: kept, so that a frame of a long text asks the heap for nothing
    float cursorW = textW;
    if (cursor != static_cast<int>(text.size()))
    {
        prefix.assign(text.data(), static_cast<size_t>(cursor));
        cursorW = ctx.font.GetTextWidth(prefix.c_str());
    }
    // the cursor is a line a pixel wide: it stays inside [0, room - 1] from the left of the text area
    if (cursorW - scroll > room - 1.0f) scroll = cursorW - (room - 1.0f);
    if (cursorW - scroll < 0.0f) scroll = cursorW;
    const float most = textW + 1.0f - room; // no more than the end of the text needs
    if (scroll > most) scroll = most;
    if (scroll < 0.0f) scroll = 0.0f;
    if (anchor >= 0 && anchor != cursor && anchor <= static_cast<int>(text.size()))
    {
        prefix.assign(text.data(), static_cast<size_t>(anchor));
        const float anchorW = ctx.font.GetTextWidth(prefix.c_str());
        float from = left + (anchorW < cursorW ? anchorW : cursorW) - scroll;
        float to = left + (anchorW < cursorW ? cursorW : anchorW) - scroll;
        if (from < left) from = left;
        if (to > left + room) to = left + room;
        const Color& selection = Theme::instance().selectionColor;
        ctx.fill.SetColor(selection.r, selection.g, selection.b, selection.a);
        if (from < to) ctx.fillRect(from, rowY + 3, to - from, rowH - 6);
    }
    if (!text.empty()) ctx.printWithin({ left, rowY, room, rowH }, text, left - scroll, textW, textY, ascender);
    const float cursorX = left + cursorW - scroll;
    ctx.line.SetColor(255, 255, 255, 200);
    ctx.drawLine(cursorX, rowY + 3, cursorX, rowY + rowH - 3);
}

} // namespace retained
} // namespace ig
