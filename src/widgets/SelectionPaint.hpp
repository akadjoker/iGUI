#pragma once
// How what is selected and the box that selects it are painted: one accent (the theme's editor.selectedAccent) for every editor.

#include "Theme.hpp"
#include "Widget.hpp"

namespace ig
{
namespace retained
{

// The accent at this strength; an accent that is itself translucent fades it further.
inline Color selectedAccent(int alpha = 255)
{
    const Color c = Theme::instance().editor.selectedAccent;
    return Color(c.r, c.g, c.b, static_cast<unsigned char>(alpha * c.a / 255));
}

inline void paintSelectionRect(PaintContext& ctx, float x0, float y0, float x1, float y1)
{
    ctx.fill.SetColor(selectedAccent(36));
    ctx.fillRect(x0, y0, x1 - x0, y1 - y0);
    ctx.fill.SetColor(selectedAccent(200));
    ctx.fillRect(x0, y0, x1 - x0, 1);
    ctx.fillRect(x0, y1 - 1, x1 - x0, 1);
    ctx.fillRect(x0, y0, 1, y1 - y0);
    ctx.fillRect(x1 - 1, y0, 1, y1 - y0);
}

} // namespace retained
} // namespace ig
