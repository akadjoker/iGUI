// FontAtlas::glyphs() and the window onto the atlas.

#include "InteractionHarness.hpp"

#include <igui/FontInspector.hpp>

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace
{

int gFailures = 0;

void check(bool condition, const char* what)
{
    if (!condition)
    {
        ++gFailures;
        printf("FAIL %s\n", what);
    }
}

void testGlyphs(const ig::FontAtlas& atlas)
{
    const ig::Span<const ig::FontGlyph> glyphs = atlas.glyphs(atlas.defaultFont());
    check(glyphs.size() > 90u, "the glyphs of the face");
    bool same = true;
    for (const ig::FontGlyph& glyph : glyphs)
        if (glyph.codepoint == 'g')
            same = atlas.glyph(atlas.defaultFont(), 'g') == &glyph;
    check(same, "the same objects glyph() finds");
    check(atlas.glyphs(ig::FontId()).empty(), "no face, no glyphs");
    check(atlas.glyphs(ig::FontId(99u)).empty(), "unknown face, no glyphs");
}

void testInspector(ig::FontAtlas& atlas)
{
    ig::TestBackend backend;
    ig::Context context(backend, &atlas);
    ig::Harness harness(context);
    ig::FontInspector inspector;
    ig::Rect last;
    const auto page = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", ig::Rect(0.0f, 0.0f, 700.0f, 780.0f))) return;
        inspector.draw(c, atlas);
        last = c.itemRect();
        c.endWindow();
    };
    harness.frame(page);
    const size_t numbers = harness.frame(page).vertices.size();
    check(numbers > 0u, "the numbers show without a texture");

    atlas.setTexture(ig::TextureId(5u));
    harness.frame(page);
    const size_t shown = harness.frame(page).vertices.size();
    check(shown > numbers + 400u, "the texture and the grid show");
    inspector.outlines = true;
    harness.frame(page);
    check(harness.frame(page).vertices.size() > shown + 400u, "a box for each glyph");
    inspector.outlines = false;

    // Somewhere in the texture there is a glyph that is not the chosen one.
    const uint32_t before = inspector.codepoint;
    inspector.zoom = 4.0f;
    harness.frame(page);
    for (float y = 160.0f; y < 330.0f && inspector.codepoint == before; y += 15.0f)
        for (float x = 60.0f; x < 400.0f && inspector.codepoint == before; x += 30.0f)
        {
            context.pushEvent(ig::Event::pointerMove(x, y));
            harness.frame(page);
            harness.click(x, y, page);
        }
    check(inspector.codepoint != before, "a click in the texture chooses");

    inspector.face = 99;
    inspector.zoom = NAN;
    inspector.codepoint = 0x10FFFFu;
    harness.frame(page);
    check(inspector.face == 0 && inspector.zoom == 0.25f, "bad values are brought back");
    atlas.setTexture(ig::TextureId());

    const uint8_t garbage[64] = {};
    const ig::FontRange ranges[] = {ig::FontRange(0x20u, 0x7Eu)};
    const ig::FontAtlas empty(ig::Span<const uint8_t>(garbage, sizeof(garbage)),
            ig::Span<const ig::FontRange>(ranges, 1u), 64u, 64u, 16.0f);
    const auto nothing = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", ig::Rect(0.0f, 0.0f, 700.0f, 780.0f))) return;
        inspector.draw(c, empty);
        c.endWindow();
    };
    harness.frame(nothing);
    check(inspector.face == 0, "an empty atlas is harmless");
}

void testEditable()
{
    ig::FontAtlas atlas;
    atlas.setTexture(ig::TextureId(5u));
    ig::TestBackend backend;
    ig::Context context(backend, &atlas);
    ig::Harness harness(context);
    ig::FontInspector inspector;
    const auto page = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", ig::Rect(0.0f, 0.0f, 700.0f, 780.0f))) return;
        inspector.drawEditable(c, atlas);
        c.endWindow();
    };
    harness.frame(page);
    harness.frame(page);
    const uint32_t height = atlas.height();
    // A click on everything in the first rows: the switch, the buttons, the slider.
    bool changed[3] = { false, false, false };
    for (float y = 40.0f; y < 130.0f; y += 8.0f)
        for (float x = 20.0f; x < 420.0f; x += 40.0f)
        {
            harness.click(x, y, page);
            harness.frame(page);
            changed[0] = changed[0] || atlas.dynamic();
            changed[1] = changed[1] || atlas.height() > height;
            changed[2] = changed[2] || atlas.rasterDensity() != 1.0f;
        }
    check(changed[0], "glyphs on demand from the window");
    check(changed[1], "a taller atlas from the window");
    check(changed[2], "the density from the window");
    atlas.requestRasterDensity(NAN);
    atlas.requestDynamic(false);
    harness.frame(page);
    check(atlas.rasterDensity() == 1.0f && !atlas.dynamic(), "and back when asked");
}

} // namespace

int main()
{
    ig::FontAtlas atlas;
    if (!atlas.valid()) return 1;
    testGlyphs(atlas);
    testInspector(atlas);
    testEditable();
    if (gFailures == 0) printf("all font inspector checks passed\n");
    return gFailures == 0 ? 0 : 1;
}
