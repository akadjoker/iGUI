#include "igui/FontInspector.hpp"

#include <stdio.h>

namespace ig
{

namespace
{
const int kColumns = 16;
const float kCell = 26.0f;
const int kMaxFaces = 32;

// FontId 0 is no face.
FontId faceId(int index)
{
    return FontId(static_cast<uint32_t>(index) + 1u);
}

Color withAlpha(Color color, uint8_t alpha)
{
    color.a = alpha;
    return color;
}

void glyphImage(Context& ui, const FontAtlas& atlas, const FontGlyph& glyph, const Rect& rect)
{
    ui.image(atlas.texture(), rect, Vec2(glyph.u0, glyph.v0), Vec2(glyph.u1, glyph.v1),
            ui.theme().labelText);
}
} // namespace

void FontInspector::draw(Context& ui, const FontAtlas& atlas)
{
    int faces = static_cast<int>(atlas.faceCount());
    if (faces > kMaxFaces) faces = kMaxFaces;
    if (!atlas.valid() || faces <= 0)
    {
        ui.textDisabled("The atlas is empty.");
        return;
    }
    if (face < 0 || face >= faces) face = 0;
    if (!(zoom >= 0.25f)) zoom = 0.25f;
    if (zoom > 8.0f) zoom = 8.0f;

    char names[kMaxFaces][32];
    StringView items[kMaxFaces];
    for (int i = 0; i < faces; ++i)
    {
        snprintf(names[i], sizeof(names[i]), "%d: %.0f px", i,
                static_cast<double>(atlas.bakedSize(faceId(i))));
        items[i] = names[i];
    }
    ui.pushId("font inspector");
    ui.comboBox("Face", face, Span<const StringView>(items, static_cast<size_t>(faces)));

    const FontId font = faceId(face);
    const Span<const FontGlyph> glyphs = atlas.glyphs(font);
    char line[128];
    snprintf(line, sizeof(line), "%d glyphs, line height %.1f, ascent %.1f",
            static_cast<int>(glyphs.size()), static_cast<double>(atlas.lineHeight(font)),
            static_cast<double>(atlas.ascent(font)));
    ui.label(line);

    const float width = static_cast<float>(atlas.width());
    const float height = static_cast<float>(atlas.height());
    float used = 0.0f;
    for (int i = 0; i < static_cast<int>(atlas.faceCount()); ++i)
        for (const FontGlyph& glyph : atlas.glyphs(faceId(i)))
            used += static_cast<float>(glyph.width) * static_cast<float>(glyph.height);
    snprintf(line, sizeof(line), "Atlas %ux%u, %d faces, %.1f%% under glyphs", atlas.width(),
            atlas.height(), static_cast<int>(atlas.faceCount()),
            static_cast<double>(100.0f * used / (width * height)));
    ui.label(line);

    const bool textured = atlas.texture().value != 0u;
    if (textured)
    {
        ui.sliderFloat("Zoom", zoom, 0.25f, 8.0f);
        ui.checkbox("Glyph boxes", outlines);
        Context::ChildOptions options;
        options.height = 220.0f;
        options.scrollX = true;
        if (ui.beginChild("atlas", options))
        {
            const Vec2 at = ui.cursor();
            const Rect area(at.x, at.y, width * zoom, height * zoom);
            ui.image(atlas.texture(), area, Vec2(0.0f, 0.0f), Vec2(1.0f, 1.0f),
                    ui.theme().labelText);
            const bool clicked = ui.invisibleButton("texture", area);
            const Rect shown = ui.itemRect();
            const Rect clip = ui.windowDrawClip();
            // The pointer and the clip, in pixels of the texture.
            const float px = (ui.pointerPosition().x - shown.x) / zoom;
            const float py = (ui.pointerPosition().y - shown.y) / zoom;
            const float left = (clip.x - shown.x) / zoom;
            const float top = (clip.y - shown.y) / zoom;
            const float right = left + clip.width / zoom;
            const float bottom = top + clip.height / zoom;
            for (int i = 0; i < faces; ++i)
            {
                if (!outlines && !clicked && i != face) continue;
                for (const FontGlyph& glyph : atlas.glyphs(faceId(i)))
                {
                    const float x = static_cast<float>(glyph.x);
                    const float y = static_cast<float>(glyph.y);
                    const float w = static_cast<float>(glyph.width);
                    const float h = static_cast<float>(glyph.height);
                    if (x > right || y > bottom || x + w < left || y + h < top) continue;
                    if (clicked && px >= x && px < x + w && py >= y && py < y + h)
                    {
                        face = i;
                        codepoint = glyph.codepoint;
                    }
                    const bool chosen = i == face && glyph.codepoint == codepoint;
                    if (!outlines && !chosen) continue;
                    ui.drawRect(Rect(area.x + x * zoom, area.y + y * zoom, w * zoom, h * zoom),
                            chosen ? ui.theme().focusColor
                                   : withAlpha(ui.theme().focusColor, 90u),
                            chosen ? 2.0f : 1.0f);
                }
            }
            ui.setCursor(at);
            ui.dummy(area.width, area.height);
        }
        ui.endChild();
    }

    const FontGlyph* chosen = nullptr;
    for (const FontGlyph& glyph : atlas.glyphs(faceId(face)))
        if (glyph.codepoint == codepoint) chosen = &glyph;
    if (chosen)
    {
        const FontId now = faceId(face);
        snprintf(line, sizeof(line), "U+%04X  %ux%u at %u,%u  offset %.1f,%.1f  advance %.2f",
                chosen->codepoint, static_cast<unsigned>(chosen->width),
                static_cast<unsigned>(chosen->height), static_cast<unsigned>(chosen->x),
                static_cast<unsigned>(chosen->y), static_cast<double>(chosen->offsetX),
                static_cast<double>(chosen->offsetY), static_cast<double>(chosen->advance));
        ui.label(line);
        if (textured)
        {
            // The line box and the advance, with the glyph in its place.
            const float tall = atlas.lineHeight(now) > 0.0f ? atlas.lineHeight(now) : 1.0f;
            const float scale = 96.0f / tall;
            const Vec2 at = ui.cursor();
            const float wide = chosen->advance * scale;
            const float baseline = at.y + atlas.ascent(now) * scale;
            ui.drawRect(Rect(at.x, at.y, wide, 96.0f), withAlpha(ui.theme().focusColor, 120u));
            ui.drawLine(Vec2(at.x, baseline), Vec2(at.x + wide, baseline),
                    withAlpha(ui.theme().focusColor, 120u));
            glyphImage(ui, atlas, *chosen,
                    Rect(at.x + chosen->offsetX * scale, baseline + chosen->offsetY * scale,
                            chosen->boxWidth * scale,
                            chosen->boxHeight * scale));
            ui.setCursor(at);
            ui.dummy(wide > 1.0f ? wide : 1.0f, 100.0f);
        }
    }
    else
        ui.textDisabled("Click a glyph.");

    if (textured)
    {
        const int count = static_cast<int>(glyphs.size());
        int first = 0;
        int last = 0;
        if (ui.beginVirtualList("glyphs", (count + kColumns - 1) / kColumns, kCell, 200.0f, first,
                    last))
        {
            const float tall = atlas.lineHeight(font) > 0.0f ? atlas.lineHeight(font) : 1.0f;
            const float scale = (kCell - 6.0f) / tall;
            for (int row = first; row < last; ++row)
            {
                const Rect bounds = ui.virtualListItemRect(row);
                for (int column = 0; column < kColumns; ++column)
                {
                    const int index = row * kColumns + column;
                    if (index >= count) break;
                    const FontGlyph& glyph = glyphs[static_cast<size_t>(index)];
                    const Rect cell(bounds.x + static_cast<float>(column) * kCell, bounds.y,
                            kCell - 2.0f, kCell - 2.0f);
                    ui.pushId(static_cast<uint64_t>(glyph.codepoint));
                    if (ui.invisibleButton("glyph", cell)) codepoint = glyph.codepoint;
                    const bool hovered = ui.isItemHovered();
                    if (glyph.codepoint == codepoint || hovered)
                        ui.drawRectFilled(cell, hovered ? ui.theme().selectableHovered
                                                        : ui.theme().selectableSelected);
                    if (hovered)
                    {
                        snprintf(line, sizeof(line), "U+%04X", glyph.codepoint);
                        ui.tooltip(line);
                    }
                    glyphImage(ui, atlas, glyph,
                            Rect(cell.x + 3.0f + glyph.offsetX * scale,
                                    cell.y + 2.0f + (atlas.ascent(font) + glyph.offsetY) * scale,
                                    glyph.boxWidth * scale,
                                    glyph.boxHeight * scale));
                    ui.popId();
                }
            }
            ui.endVirtualList();
        }
    }
    ui.popId();
}

void FontInspector::drawEditable(Context& ui, FontAtlas& atlas)
{
    ui.pushId("font atlas");
    ui.label("Loader: stb_truetype");
    bool dynamic = atlas.dynamic();
    if (ui.checkbox("Glyphs on demand", dynamic)) atlas.requestDynamic(dynamic);
    ui.sameLine();
    if (ui.button("Grow")) atlas.requestGrow();
    ui.sameLine();
    if (ui.button("Compact")) atlas.requestCompact();
    float density = atlas.rasterDensity();
    // Applied when the slider is let go: each value bakes every glyph again.
    if (density_ > 0.0f) density = density_;
    if (ui.sliderFloat("Raster density", density, 0.25f, 4.0f)) density_ = density;
    if (density_ > 0.0f && !ui.isItemActive())
    {
        atlas.requestRasterDensity(density_);
        density_ = 0.0f;
    }
    if (atlas.droppedGlyphs() != 0u)
    {
        char line[64];
        snprintf(line, sizeof(line), "%u glyphs did not fit", atlas.droppedGlyphs());
        ui.textDisabled(line);
    }
    ui.popId();
    draw(ui, atlas);
}

} // namespace ig
