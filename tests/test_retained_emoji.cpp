// Colour glyphs and fallback faces of the retained FontAtlas: a code point the font's face lacks comes from a fallback face,
// an emoji keeps its colours on the dynamic page (which becomes RGBA), and the colour tables (CBLC/CBDT, COLR/CPAL) are read
// without trusting their offsets. The system emoji font is used when the machine has one (the test says so when it skips).

#include "RetainedHarness.hpp"

#include <igui_zen/SoftRaster.hpp>

#include "FontColor.hpp"
#include "stb_truetype.h"

#include <stdio.h>
#include <string.h>

using namespace rh;

namespace
{

const uint32_t kCompass = 0x1F9ED;

void put16(ct::Vector<unsigned char>& v, size_t at, uint32_t x)
{
    v[at] = static_cast<unsigned char>(x >> 8);
    v[at + 1] = static_cast<unsigned char>(x);
}
void put32(ct::Vector<unsigned char>& v, size_t at, uint32_t x)
{
    v[at] = static_cast<unsigned char>(x >> 24);
    v[at + 1] = static_cast<unsigned char>(x >> 16);
    v[at + 2] = static_cast<unsigned char>(x >> 8);
    v[at + 3] = static_cast<unsigned char>(x);
}
uint32_t get16(const unsigned char* p)
{
    return static_cast<uint32_t>(p[0]) << 8 | p[1];
}
uint32_t get32(const unsigned char* p)
{
    return static_cast<uint32_t>(p[0]) << 24 | static_cast<uint32_t>(p[1]) << 16 | static_cast<uint32_t>(p[2]) << 8 | p[3];
}

// DejaVu Sans with a COLR version 0 and a CPAL table added: 'A' is drawn as two layers, the outline of 'O' in red under the
// outline of 'I' in blue.
ct::Vector<unsigned char> colrFont(int& glyphA)
{
    const unsigned char* base = nullptr;
    int baseSize = 0;
    GetDefaultFont(&base, &baseSize);
    stbtt_fontinfo info;
    stbtt_InitFont(&info, base, 0);
    glyphA = stbtt_FindGlyphIndex(&info, 'A');
    const uint32_t glyphO = static_cast<uint32_t>(stbtt_FindGlyphIndex(&info, 'O'));
    const uint32_t glyphI = static_cast<uint32_t>(stbtt_FindGlyphIndex(&info, 'I'));

    const uint32_t tables = get16(base + 4);
    const size_t oldDirectory = 12u + 16u * tables, newDirectory = oldDirectory + 32u;
    const size_t body = static_cast<size_t>(baseSize) - oldDirectory;
    const size_t colrAt = (newDirectory + body + 3u) & ~static_cast<size_t>(3u);
    const size_t colrSize = 14u + 6u + 8u;
    const size_t cpalAt = (colrAt + colrSize + 3u) & ~static_cast<size_t>(3u);
    const size_t cpalSize = 14u + 8u;
    ct::Vector<unsigned char> font(cpalAt + cpalSize, 0);
    memcpy(font.data(), base, 12);
    put16(font, 4, tables + 2u);
    for (uint32_t i = 0; i < tables; ++i)
    {
        const unsigned char* record = base + 12u + 16u * i;
        memcpy(&font[12u + 16u * i], record, 16);
        put32(font, 12u + 16u * i + 8u, get32(record + 8) + 32u);
    }
    const size_t colrRecord = 12u + 16u * tables, cpalRecord = colrRecord + 16u;
    memcpy(&font[colrRecord], "COLR", 4);
    put32(font, colrRecord + 8u, static_cast<uint32_t>(colrAt));
    put32(font, colrRecord + 12u, static_cast<uint32_t>(colrSize));
    memcpy(&font[cpalRecord], "CPAL", 4);
    put32(font, cpalRecord + 8u, static_cast<uint32_t>(cpalAt));
    put32(font, cpalRecord + 12u, static_cast<uint32_t>(cpalSize));
    memcpy(&font[newDirectory], base + oldDirectory, body);

    put16(font, colrAt + 2u, 1);   // one base glyph
    put32(font, colrAt + 4u, 14);  // base records
    put32(font, colrAt + 8u, 20);  // layer records
    put16(font, colrAt + 12u, 2);  // two layers
    put16(font, colrAt + 14u, static_cast<uint32_t>(glyphA));
    put16(font, colrAt + 16u, 0);
    put16(font, colrAt + 18u, 2);
    put16(font, colrAt + 20u, glyphO);
    put16(font, colrAt + 22u, 0);
    put16(font, colrAt + 24u, glyphI);
    put16(font, colrAt + 26u, 1);

    put16(font, cpalAt + 2u, 2);   // entries in a palette
    put16(font, cpalAt + 4u, 1);   // palettes
    put16(font, cpalAt + 6u, 2);   // colour records
    put32(font, cpalAt + 8u, 14);
    put16(font, cpalAt + 12u, 0);
    const unsigned char red[4] = { 0, 0, 255, 255 }, blue[4] = { 255, 0, 0, 255 }; // (BGRA)
    memcpy(&font[cpalAt + 14u], red, 4);
    memcpy(&font[cpalAt + 18u], blue, 4);
    return font;
}

void testColrLayers()
{
    printf("-- COLR version 0 layers\n");
    int glyphA = 0;
    ct::Vector<unsigned char> font = colrFont(glyphA);
    stbtt_fontinfo info;
    fontcolor::Tables tables;
    check(fontcolor::openFace(font.data(), font.size(), 0, info, tables), "a font with COLR and CPAL opens");
    check(tables.hasColor() && !tables.bitmapOnly, "... with colour glyphs and outlines");
    fontcolor::Bitmap bitmap;
    const float scale = stbtt_ScaleForPixelHeight(&info, 48.0f);
    check(fontcolor::render(info, tables, glyphA, scale, bitmap), "the base glyph renders in colour");
    bool red = false, blue = false;
    for (size_t i = 0; i + 3u < bitmap.rgba.size(); i += 4u)
    {
        const unsigned char* p = &bitmap.rgba[i];
        if (p[3] > 200 && p[0] > 200 && p[2] < 40) red = true;
        if (p[3] > 200 && p[2] > 200 && p[0] < 40) blue = true;
    }
    check(red && blue, "the 'O' layer is red and the 'I' layer over it is blue");
    check(bitmap.advance > 10.0f && bitmap.width > 10 && bitmap.height > 10, "it has the size and advance of a 48 pixel glyph");
    fontcolor::Bitmap none;
    check(!fontcolor::render(info, tables, stbtt_FindGlyphIndex(&info, 'B'), scale, none), "a glyph without layers has no colour form");

    // offsets that point anywhere: nothing is read outside the file (ASAN), the glyph only fails or renders
    ct::Vector<unsigned char> broken;
    uint32_t seed = 7;
    for (int round = 0; round < 2000; ++round)
    {
        broken = font;
        for (int k = 0; k < 6; ++k)
        {
            seed = seed * 1103515245u + 12345u;
            const size_t at = broken.size() - 1u - (seed >> 8) % 52u;
            seed = seed * 1103515245u + 12345u;
            broken[at] = static_cast<unsigned char>(seed >> 16);
        }
        stbtt_fontinfo bi;
        fontcolor::Tables bt;
        if (!fontcolor::openFace(broken.data(), broken.size(), 0, bi, bt)) continue;
        fontcolor::Bitmap b;
        fontcolor::render(bi, bt, glyphA, scale, b);
    }
    check(true, "2000 COLR / CPAL tables with random bytes render or fail cleanly");
}

ct::Vector<unsigned char> readFile(const char* path)
{
    ct::Vector<unsigned char> out;
    FILE* f = path ? fopen(path, "rb") : nullptr;
    if (!f) return out;
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size > 0)
    {
        out.resize(static_cast<size_t>(size));
        if (fread(out.data(), 1, out.size(), f) != out.size()) out.clear();
    }
    fclose(f);
    return out;
}

struct Pages
{
    FontAtlas atlas;
    ig::zen::SoftRaster raster;
    TextureHandle page1, page2;
    bool ok = false;
    Pages()
    {
        raster.setSamples(1);
        if (!atlas.buildDefault()) return;
        page1 = raster.createTexture(atlas.width(), atlas.height(), atlas.pixels());
        atlas.setTexture(page1);
        if (!atlas.prepareDynamic()) return;
        page2 = raster.createTextureA8(atlas.dynamicWidth(), atlas.dynamicHeight(), atlas.dynamicAlpha());
        atlas.enableDynamic(page2);
        ok = true;
    }
    ~Pages()
    {
        raster.destroyTexture(page1);
        raster.destroyTexture(page2);
    }
    void upload()
    {
        if (!atlas.dynamicDirty()) return;
        if (atlas.dynamicColor())
            raster.updateTexture(page2, atlas.dynamicPixels(), atlas.dynamicWidth(), atlas.dynamicHeight());
        else
            raster.updateTextureA8(page2, atlas.dynamicAlpha(), atlas.dynamicWidth(), atlas.dynamicHeight());
        atlas.clearDynamicDirty();
    }
};

void render(Pages& pages, DrawList& list, ct::Vector<uint32_t>& pixels)
{
    DrawData data;
    data.passes.push_back({ &list, Camera2D{} });
    data.displayWidth = 200.0f;
    data.displayHeight = 60.0f;
    pixels.resize(200u * 60u);
    pages.raster.render(data, pixels.data(), 200, 60, 200, 0xff000000u);
}

void testSystemEmoji()
{
    printf("-- the system emoji font as the last fallback\n");
    Pages pages;
    check(pages.ok, "an atlas with a dynamic page");
    if (!pages.ok) return;
    const Font* font = pages.atlas.defaultFont().atHeight(28.0f);
    check(font && font->isDynamic(), "a font at 28 pixels");
    if (!font) return;
    check(!font->hasGlyph(kCompass), "without a fallback the face has no compass");
    const FontGlyph* q = font->findGlyph('?');
    const FontGlyph* before = font->findGlyph(0x1F9EE);
    check(before && q && before->uv.x == q->uv.x && !before->color, "... and an emoji is the question mark");

    pages.atlas.setSystemEmoji(true);
    check(pages.atlas.systemEmoji(), "the system emoji font is wanted");
    if (!font->hasGlyph(kCompass))
    {
        printf("SKIP: no colour emoji font on this machine (IGUI_EMOJI_FONT names one)\n");
        return;
    }
    check(!pages.atlas.dynamicColor() && pages.atlas.dynamicAlpha(), "the page is still one byte a pixel before an emoji is drawn");
    const FontGlyph* compass = font->findGlyph(kCompass);
    check(compass && compass->color, "the compass is a colour glyph");
    check(compass && compass->size.x > 14.0f && compass->size.x < 40.0f && compass->size.y > 14.0f && compass->size.y < 40.0f,
            "... about the size of the text");
    check(compass && compass->advanceX > 14.0f && compass->advanceX < 44.0f, "... and advances like a wide letter");
    check(pages.atlas.dynamicColor() && !pages.atlas.dynamicAlpha(), "the page became RGBA");
    const unsigned char* px = pages.atlas.dynamicPixels();
    check(px[0] == 255 && px[1] == 255 && px[2] == 255 && px[3] == 255, "the white texel survived the change");
    const FontGlyph* letter = font->findGlyph('W');
    check(letter && !letter->color, "a letter rasterised after it is white coverage on the RGBA page");

    pages.upload();
    DrawList list;
    const char text[] = "W\xF0\x9F\xA7\xADW";
    list.addText(*font, { 4.0f, 40.0f }, Color(40, 220, 40, 255), text, 1.0f);
    ct::Vector<uint32_t> pixels;
    render(pages, list, pixels);
    int green = 0, colourful = 0;
    for (uint32_t p: pixels)
    {
        const int r = static_cast<int>(p & 0xffu), g = static_cast<int>((p >> 8) & 0xffu), b = static_cast<int>((p >> 16) & 0xffu);
        if (g > 150 && r < 80 && b < 80) ++green;
        if ((r > 150 && g < 120) || (b > 150 && r < 150)) ++colourful;
    }
    check(green > 20, "the letters are drawn in the text's green");
    check(colourful > 20, "the emoji keeps its own colours (red or blue pixels the green text has none of)");

    pages.atlas.setPixelScale(2.0f);
    check(pages.atlas.dynamicColor(), "a page cleared for a new pixel scale stays RGBA");
    px = pages.atlas.dynamicPixels();
    check(px[0] == 255 && px[3] == 255 && px[7] == 0, "... white at (0, 0) and empty elsewhere");
    compass = font->findGlyph(kCompass);
    check(compass && compass->color, "the compass is rasterised again at the new scale");

    const FontGlyph* unknown = font->findGlyph(0x10FFFD);
    q = font->findGlyph('?');
    check(unknown && q && unknown->uv.x == q->uv.x, "a code point no face has is still the question mark");

    pages.atlas.setSystemEmoji(false);
    check(!pages.atlas.systemEmoji() && !font->hasGlyph(0x1F9EE), "turned off, the emoji font is gone");
}

void testAppPageBecomesColor()
{
    printf("-- a one-byte page of the app becomes RGBA with the first emoji\n");
    WidgetApp& app = WidgetApp::instance();
    ig::zen::SoftRaster raster;
    raster.setSamples(1);
    int updates = 0, updatesA8 = 0;
    app.setTextureUpload(
            [&](const unsigned char* p, int w, int h) { return raster.createTexture(w, h, p); });
    app.setTextureUpdate(
            [&](TextureHandle t, const unsigned char* p, int w, int h)
            {
                ++updates;
                return raster.updateTexture(t, p, w, h);
            });
    app.setTextureUploadA8(
            [&](const unsigned char* p, int w, int h) { return raster.createTextureA8(w, h, p); });
    app.setTextureUpdateA8(
            [&](TextureHandle t, const unsigned char* p, int w, int h)
            {
                ++updatesA8;
                return raster.updateTextureA8(t, p, w, h);
            });
    app.setTextureDestroy([&](TextureHandle t) { raster.destroyTexture(t); });
    FontAtlas atlas;
    atlas.buildDefault();
    TextureHandle page1 = raster.createTexture(atlas.width(), atlas.height(), atlas.pixels());
    atlas.setTexture(page1);
    check(app.addDynamicAtlas(atlas) && atlas.dynamicAlpha() != nullptr,
            "the app makes a one-byte page");
    IO io;
    io.displayWidth = 200.0f;
    io.displayHeight = 100.0f;
    io.deltaTime = 1.0f / 60.0f;
    DrawData data;
    const Font* font = atlas.defaultFont().atHeight(28.0f);
    atlas.setSystemEmoji(true);
    if (font && font->hasGlyph(kCompass))
    {
        font->findGlyph('W');
        app.update(io);
        app.paint(data);
        check(updatesA8 == 1 && updates == 0, "a letter updates it as coverage");
        const FontGlyph* compass = font->findGlyph(kCompass);
        check(compass && compass->color && atlas.dynamicColor(), "the compass makes the page RGBA");
        app.update(io);
        app.paint(data);
        check(updatesA8 == 1 && updates == 1 && !atlas.dynamicDirty(),
                "from then on the same texture is updated with the RGBA bytes");
        const unsigned char* px = atlas.dynamicPixels();
        check(px && px[0] == 255 && px[3] == 255,
                "and the page is still there (a colour page is not let go)");
    }
    else
        printf("SKIP: no colour emoji font on this machine (IGUI_EMOJI_FONT names one)\n");
    app.removeDynamicAtlas(atlas);
    app.setTextureUpload(nullptr);
    app.setTextureUpdate(nullptr);
    app.setTextureUploadA8(nullptr);
    app.setTextureUpdateA8(nullptr);
    app.setTextureDestroy(nullptr);
    raster.destroyTexture(page1);
}

void testBrokenBitmapTables()
{
    printf("-- CBLC / CBDT with random bytes\n");
    const char* path = getenv("IGUI_EMOJI_FONT");
    ct::Vector<unsigned char> font = readFile(path ? path : "/usr/share/fonts/truetype/noto/NotoColorEmoji.ttf");
    stbtt_fontinfo info;
    fontcolor::Tables tables;
    if (font.empty() || !fontcolor::openFace(font.data(), font.size(), 0, info, tables) || !tables.cblc)
    {
        printf("SKIP: no CBDT emoji font\n");
        return;
    }
    const int glyph = stbtt_FindGlyphIndex(&info, static_cast<int>(kCompass));
    const float scale = stbtt_ScaleForPixelHeight(&info, 20.0f);
    fontcolor::Bitmap good;
    check(fontcolor::render(info, tables, glyph, scale, good) && good.width > 0, "the compass renders from CBDT");
    const size_t cblcSize = 4096u;
    uint32_t seed = 11;
    int rendered = 0;
    for (int round = 0; round < 300; ++round)
    {
        ct::Vector<unsigned char> saved(cblcSize);
        const size_t start = tables.cblc;
        const size_t span = start + cblcSize < font.size() ? cblcSize : font.size() - start;
        memcpy(saved.data(), &font[start], span);
        for (int k = 0; k < 8; ++k)
        {
            seed = seed * 1103515245u + 12345u;
            const size_t at = start + (seed >> 8) % (k < 4 ? 64u : span);
            seed = seed * 1103515245u + 12345u;
            font[at] = static_cast<unsigned char>(seed >> 16);
        }
        fontcolor::Bitmap b;
        if (fontcolor::render(info, tables, glyph, scale, b)) ++rendered;
        memcpy(&font[start], saved.data(), span);
    }
    char what[128];
    snprintf(what, sizeof what, "300 damaged CBLC tables render or fail cleanly (%d still rendered)", rendered);
    check(true, what);
    // a PNG that is not one
    ct::Vector<unsigned char> copy = font;
    for (size_t i = tables.cbdt + 8u; i < tables.cbdt + 4096u && i < copy.size(); ++i) copy[i] ^= 0x5a;
    stbtt_fontinfo ci;
    fontcolor::Tables ct2;
    fontcolor::Bitmap b;
    if (fontcolor::openFace(copy.data(), copy.size(), 0, ci, ct2))
        fontcolor::render(ci, ct2, stbtt_FindGlyphIndex(&ci, 0x1F600), scale, b);
    check(true, "PNG bytes that are garbage fail cleanly");
}

} // namespace

int main()
{
    testColrLayers();
    testSystemEmoji();
    testAppPageBecomesColor();
    testBrokenBitmapTables();
    if (failures() == 0) printf("PASS\n");
    return failures() == 0 ? 0 : 1;
}
