// The atlas that changes: merged fonts, raster density, glyphs baked on demand, growing and
// compacting, and the images a backend keeps up to date.

#include <igui/DynamicTexture.hpp>
#include <igui/FontAtlas.hpp>

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace ig
{
namespace detail
{
extern const uint8_t DefaultFontData[];
extern const uint32_t DefaultFontDataSize;
} // namespace detail
} // namespace ig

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

bool near(float a, float b)
{
    return fabsf(a - b) < 0.01f;
}

ig::Span<const uint8_t> fontBytes()
{
    return ig::Span<const uint8_t>(ig::detail::DefaultFontData, ig::detail::DefaultFontDataSize);
}

const ig::FontRange kAscii[] = { ig::FontRange(0x20u, 0x7Eu) };
const ig::FontRange kLatin[] = { ig::FontRange(0x20u, 0xFFu) };

ig::Span<const ig::FontRange> ascii()
{
    return ig::Span<const ig::FontRange>(kAscii, 1u);
}

// The same picture, wherever each atlas has it.
bool samePicture(const ig::FontAtlas& a, const ig::FontGlyph& ga, const ig::FontAtlas& b,
        const ig::FontGlyph& gb)
{
    if (ga.width != gb.width || ga.height != gb.height) return false;
    for (uint32_t row = 0u; row < ga.height; ++row)
        if (memcmp(a.pixels().data() + (ga.y + row) * a.width() + ga.x,
                    b.pixels().data() + (gb.y + row) * b.width() + gb.x, ga.width) != 0)
            return false;
    return true;
}

bool hasInk(const ig::FontAtlas& atlas, const ig::FontGlyph& glyph)
{
    for (uint32_t row = 0u; row < glyph.height; ++row)
        for (uint32_t column = 0u; column < glyph.width; ++column)
            if (atlas.pixels()[(glyph.y + row) * atlas.width() + glyph.x + column]) return true;
    return false;
}

// No glyph over another, none outside, and the white texel is still white.
bool sound(const ig::FontAtlas& atlas)
{
    ct::Vector<uint8_t> taken;
    taken.assign(static_cast<size_t>(atlas.width()) * atlas.height(), 0u);
    for (uint32_t face = 1u; face <= atlas.faceCount(); ++face)
        for (const ig::FontGlyph& glyph: atlas.glyphs(ig::FontId(face)))
        {
            if (glyph.width == 0u) continue;
            if (glyph.y == 0u || glyph.x + glyph.width > atlas.width() ||
                    glyph.y + glyph.height > atlas.height())
                return false;
            if (!near(glyph.v0 * static_cast<float>(atlas.height()), glyph.y)) return false;
            for (uint32_t row = 0u; row < glyph.height; ++row)
                for (uint32_t column = 0u; column < glyph.width; ++column)
                {
                    uint8_t& cell = taken[(glyph.y + row) * atlas.width() + glyph.x + column];
                    if (cell) return false;
                    cell = 1u;
                }
        }
    return atlas.pixels()[0] == 255u &&
           atlas.pixels().size() == static_cast<size_t>(atlas.width()) * atlas.height();
}

void testMerge()
{
    ig::FontAtlas atlas(ascii(), 512u, 256u, 16.0f);
    const ig::FontId font = atlas.defaultFont();
    const float wide = atlas.measureText(font, "abc", 16.0f).width;
    check(atlas.glyph(font, 0xE9u) == atlas.glyph(font, '?'), "not there at first");
    const ig::FontRange more[] = { ig::FontRange('a', 'c'), ig::FontRange(0xE8u, 0xE9u) };
    ig::FontMerge options;
    options.size = 24.0f;
    options.offset = ig::Vec2(1.0f, 3.0f);
    options.minimumAdvance = 40.0f;
    check(atlas.mergeFont(font, fontBytes(), ig::Span<const ig::FontRange>(more, 2u), options),
            "a second font joins the face");
    check(atlas.faceCount() == 1u && near(atlas.lineHeight(), atlas.lineHeight(font)),
            "still one face");
    const ig::FontGlyph* added = atlas.glyph(font, 0xE9u);
    check(added && added->codepoint == 0xE9u && near(added->advance, 40.0f), "its glyph is there");
    check(near(atlas.measureText(font, "abc", 16.0f).width, wide), "what the face had stays");

    ig::FontAtlas alone(fontBytes(), ig::Span<const ig::FontRange>(more, 2u), 512u, 256u, 24.0f);
    const ig::FontGlyph* plain = alone.glyph(alone.defaultFont(), 0xE9u);
    check(added && plain && samePicture(atlas, *added, alone, *plain), "drawn at its own size");
    check(added && plain && near(added->offsetY, plain->offsetY + 3.0f) &&
                    near(added->offsetX, plain->offsetX + 1.0f + (40.0f - plain->advance) * 0.5f),
            "moved and centred");
    check(sound(atlas), "each glyph has its place");

    const size_t count = atlas.glyphs(font).size();
    check(!atlas.mergeFont(font, fontBytes(), ascii()), "nothing new, nothing done");
    const uint8_t broken[40] = { 0u };
    check(!atlas.mergeFont(font, ig::Span<const uint8_t>(broken, 40u), ascii()), "not a font");
    check(!atlas.mergeFont(ig::FontId(9u), fontBytes(), ascii()), "no such face");
    check(!atlas.mergeFont(font, fontBytes(), ig::Span<const ig::FontRange>()), "no ranges");
    options.size = NAN;
    options.offset = ig::Vec2(NAN, INFINITY);
    options.minimumAdvance = NAN;
    const ig::FontRange last[] = { ig::FontRange(0xEAu, 0xFFFFFFFFu), ig::FontRange(9u, 3u) };
    check(atlas.mergeFont(font, fontBytes(), ig::Span<const ig::FontRange>(last, 2u), options),
            "a range with no end");
    const ig::FontGlyph* late = atlas.glyph(font, 0xEAu);
    check(late && late->codepoint == 0xEAu && late->offsetX == late->offsetX &&
                    late->advance > 0.0f && atlas.glyphs(font).size() > count,
            "bad numbers count as none");
    check(sound(atlas), "and the atlas is sound");
}

void testDensity()
{
    ig::FontAtlas one(ig::Span<const ig::FontRange>(kLatin, 1u), 256u, 128u, 16.0f);
    ig::FontAtlas two(ig::Span<const ig::FontRange>(kLatin, 1u), 256u, 128u, 16.0f);
    const ig::FontId font = one.defaultFont();
    check(one.droppedGlyphs() == 0u, "they fit at first");
    two.setRasterDensity(3.0f);
    check(two.rasterDensity() == 3.0f && two.bakedSize() == 16.0f, "the size is the same");
    check(two.height() > 128u && two.droppedGlyphs() == 0u && sound(two), "it grew to hold them");
    const ig::TextMetrics a = one.measureText(font, "Density of g", 16.0f);
    const ig::TextMetrics b = two.measureText(font, "Density of g", 16.0f);
    check(near(a.width, b.width) && near(a.height, b.height) && near(a.ascent, b.ascent),
            "the measures are the same");
    const ig::FontGlyph* small = one.glyph(font, 'g');
    const ig::FontGlyph* large = two.glyph(font, 'g');
    check(large->width > small->width * 2u && fabsf(large->boxWidth - small->boxWidth) < 1.1f &&
                    fabsf(large->offsetY - small->offsetY) < 1.1f,
            "more texels in the same box");
    ig::DrawList list;
    two.setTexture(ig::TextureId(7u));
    two.appendText(list, font, "g", ig::Vec2(10.0f, 10.0f), 16.0f, ig::Color(9u, 9u, 9u, 255u),
            ig::Rect(0.0f, 0.0f, 100.0f, 100.0f));
    const ig::DrawData data = list.data(ig::Vec2(100.0f, 100.0f), 1.0f);
    check(data.vertices.size() == 4u &&
                    near(data.vertices[2].position.x - data.vertices[0].position.x,
                            large->boxWidth),
            "the quad has the size of the box");
    two.setRasterDensity(NAN);
    check(two.rasterDensity() == 1.0f && two.height() == 128u &&
                    samePicture(one, *small, two, *two.glyph(font, 'g')),
            "back as it was");
    two.setRasterDensity(1e9f);
    check(two.rasterDensity() == 8.0f && two.height() <= 4096u && sound(two), "a limit");
}

void testOnDemand()
{
    ig::FontAtlas whole(ig::defaultFontRanges(), 1024u, 512u, 16.0f);
    ig::FontAtlas atlas(ascii(), 256u, 128u, 16.0f);
    const ig::FontId font = atlas.defaultFont();
    check(atlas.pendingUpdate().whole, "all of it is new");
    atlas.setDynamic(true);
    atlas.setUploaded();
    check(atlas.pendingUpdate().empty(), "nothing to send");
    const size_t before = atlas.glyphs(font).size();
    atlas.measureText(font, "plain text, nothing new?", 16.0f);
    check(atlas.pendingUpdate().empty() && atlas.glyphs(font).size() == before, "nothing baked");

    const char* text = "\xC3\xA9\xE2\x80\xA6\xC3\xA9"; // e acute, ellipsis, e acute
    check(near(atlas.measureText(font, text, 16.0f).width,
                  whole.measureText(whole.defaultFont(), text, 16.0f).width),
            "measured as in an atlas that has them");
    check(atlas.glyphs(font).size() == before + 2u, "each is baked once");
    const ig::FontGlyph* dots = atlas.glyph(font, 0x2026u);
    const ig::FontGlyph* same = whole.glyph(whole.defaultFont(), 0x2026u);
    check(dots && same && dots->codepoint == 0x2026u && samePicture(atlas, *dots, whole, *same) &&
                    near(dots->offsetX, same->offsetX) && near(dots->offsetY, same->offsetY),
            "and the picture is the same");
    const ig::TextureUpdate& update = atlas.pendingUpdate();
    check(!update.empty() && !update.whole && dots && update.x <= dots->x &&
                    update.y <= dots->y && update.x + update.width >= dots->x + dots->width &&
                    update.y + update.height >= dots->y + dots->height &&
                    update.height < 40u,
            "only the new part is sent");
    atlas.setUploaded();
    check(atlas.glyph(font, 0x4E2Du) == atlas.glyph(font, '?') &&
                    atlas.glyph(font, 0x10FFFDu) == atlas.glyph(font, '?') &&
                    atlas.glyph(font, 0xFFFFFFFFu) == atlas.glyph(font, '?') &&
                    atlas.pendingUpdate().empty(),
            "what no font has is the '?'");

    ig::FontAtlas none(ig::Span<const ig::FontRange>(kAscii, 1u), 256u, 128u, 16.0f);
    const ig::FontRange letters[] = { ig::FontRange('a', 'z') };
    ig::FontAtlas few(ig::Span<const ig::FontRange>(letters, 1u), 256u, 128u, 16.0f);
    few.setDynamic(true);
    check(few.glyph(font, 0x4E2Du) && few.glyph(font, 0x4E2Du)->codepoint == '?' &&
                    few.glyph(font, 'A')->codepoint == 'A',
            "the '?' too is baked when it is needed");
    check(sound(few) && sound(atlas), "each in its place");
}

void testGrowing()
{
    ig::FontAtlas atlas(ascii(), 128u, 64u, 13.0f);
    const ig::FontId font = atlas.defaultFont();
    atlas.setDynamic(true, 512u);
    atlas.newFrame();
    atlas.setUploaded();
    const uint32_t start = atlas.height();
    const auto ask = [&](uint32_t first, uint32_t last)
    {
        for (uint32_t code = first; code <= last; ++code) atlas.glyph(font, code);
    };
    ask(0xA1u, 0x17Fu);
    check(atlas.height() == start, "not in the middle of a frame");
    const ig::FontGlyph* late = atlas.glyph(font, 0x17Eu);
    check(late && late->codepoint == 0x17Eu && late->advance > 0.0f && late->width == 0u,
            "measured before it is drawn");
    for (int i = 0; i < 4; ++i) atlas.newFrame();
    late = atlas.glyph(font, 0x17Eu);
    check(atlas.height() > start && atlas.pendingUpdate().whole, "the next frame has room");
    check(late && late->width != 0u && hasInk(atlas, *late) && sound(atlas), "and the glyph");
    const uint32_t settled = atlas.height();
    atlas.setUploaded();
    for (int i = 0; i < 10; ++i) atlas.newFrame();
    check(atlas.height() == settled && atlas.pendingUpdate().empty(), "then it is quiet");

    // More than fits: it stops at the maximum and goes on working.
    atlas.setRasterDensity(4.0f);
    int sent = 0;
    for (int i = 0; i < 100; ++i)
    {
        atlas.newFrame();
        ask(0xA1u, 0x24Fu);
        if (atlas.pendingUpdate().whole) ++sent;
        atlas.setUploaded();
    }
    check(atlas.height() == 512u && sound(atlas), "no taller than the maximum");
    check(sent <= 5, "and not made again in every frame");

    atlas.setRasterDensity(1.0f);
    ask(0xA1u, 0x17Fu);
    for (int i = 0; i < 4; ++i) atlas.newFrame();
    const float width = atlas.measureText(font, "\xC5\xBE", 13.0f).width;
    atlas.requestCompact();
    atlas.newFrame();
    check(atlas.height() <= 128u && atlas.glyphs(font).size() < 110u && sound(atlas),
            "compact keeps the ranges");
    check(near(atlas.measureText(font, "\xC5\xBE", 13.0f).width, width), "the others come back");
    const uint32_t compacted = atlas.height();
    atlas.requestGrow();
    atlas.newFrame();
    check(atlas.height() == compacted * 2u && sound(atlas), "and it can be made taller");

    ig::FontAtlas still(ascii(), 512u, 512u, 13.0f);
    still.requestCompact();
    still.newFrame();
    check(still.height() < 512u && sound(still), "a fixed atlas is trimmed too");
    check(still.loadFont(fontBytes(), 40.0f).value == 2u && still.droppedGlyphs() == 0u &&
                    sound(still),
            "and a new face finds the room that was asked for");
}

void testImage()
{
    ig::DynamicTexture image(8, 4);
    check(image.pixels().size() == 128u && image.pendingUpdate().whole, "a new image");
    image.setUploaded(ig::TextureId(3u));
    check(image.texture().value == 3u && image.pendingUpdate().empty(), "sent");
    image.setPixel(2, 1, ig::Color(1u, 2u, 3u, 4u));
    image.fill(5, 2, 100, 100, ig::Color(9u, 9u, 9u, 9u));
    const ig::TextureUpdate& update = image.pendingUpdate();
    check(update.x == 2u && update.y == 1u && update.width == 6u && update.height == 3u &&
                    !update.whole,
            "the box of the changes");
    check(image.pixels()[(8u + 2u) * 4u + 2u] == 3u && image.pixels()[127] == 9u, "written");
    image.setUploaded(ig::TextureId(3u));
    image.fill(-5, -5, 3, 3, ig::Color());
    image.setPixel(8, 0, ig::Color());
    image.fill(2147483647, 0, 2147483647, 1, ig::Color());
    image.write(0, 0, 2, 2, nullptr);
    check(image.pendingUpdate().empty(), "outside is nothing");
    uint8_t source[4 * 9];
    for (size_t i = 0u; i < sizeof(source); ++i) source[i] = static_cast<uint8_t>(i + 100u);
    image.write(-1, -1, 3, 3, source);
    check(image.pixels()[0] == source[16] && image.pixels()[4] == source[20] &&
                    image.pixels()[32] == source[28],
            "cut at the corner, the rows stay right");
    image.setUploaded(ig::TextureId());
    check(image.pendingUpdate().whole, "without a texture all is to be sent");
    image.resize(0, 9);
    check(image.width() == 0 && image.pixels().empty() && image.pendingUpdate().empty(), "empty");
}

} // namespace

int main()
{
    testMerge();
    testDensity();
    testOnDemand();
    testGrowing();
    testImage();
    if (gFailures == 0) printf("font dynamic: ok\n");
    return gFailures == 0 ? 0 : 1;
}
