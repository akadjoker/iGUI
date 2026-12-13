// The retained text engine: glyphs rasterised at the exact size asked for,
// kerning, and a dynamic page that can run out. Headless: the "texture" is a
// handle, nothing is drawn.

#include <igui/widgets/Retained.hpp>
#include <igui/widgets/Theme.hpp>
#include <igui/widgets/WidgetApp.hpp>

#include <math.h>
#include <stdio.h>
#include <string.h>

using namespace ig::retained;

namespace
{

int failures = 0;

void check(bool ok, const char* what)
{
    if (!ok)
    {
        printf("  FAIL %s\n", what);
        ++failures;
    }
}

// How many pixels of the glyph's rectangle in the dynamic page have ink.
int ink(const FontAtlas& atlas, const FontGlyph* g)
{
    if (!g || g->size.x <= 0.0f) return 0;
    const int w = atlas.dynamicWidth(), h = atlas.dynamicHeight();
    const int x0 = static_cast<int>(g->uv.x * static_cast<float>(w) + 0.5f), y0 = static_cast<int>(g->uv.y * static_cast<float>(h) + 0.5f);
    const int gw = static_cast<int>(g->size.x), gh = static_cast<int>(g->size.y);
    int n = 0;
    for (int y = y0; y < y0 + gh && y < h; ++y)
        for (int x = x0; x < x0 + gw && x < w; ++x)
            if (atlas.dynamicPixels()[(static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4 + 3] > 0) ++n;
    return n;
}

TextureHandle handle(uintptr_t v)
{
    TextureHandle h;
    h.value = v;
    return h;
}

// A font collection with `count` faces that all share the tables of `font`: the collection header, then one table
// directory per face (each with its table offsets moved to where the data sits in the new file).
ct::Vector<unsigned char> makeCollection(const unsigned char* font, int size, int count)
{
    const int numTables = (font[4] << 8) | font[5];
    const int directory = 12 + 16 * numTables;
    const int header = 12 + 4 * count;
    ct::Vector<unsigned char> out;
    out.resize(static_cast<size_t>(header + count * directory + size - directory));
    unsigned char* o = out.data();
    memcpy(o, "ttcf", 4);
    o[4] = 0; o[5] = 1; o[6] = 0; o[7] = 0; // version 1.0
    o[8] = 0; o[9] = 0; o[10] = 0; o[11] = static_cast<unsigned char>(count);
    const int shift = header + count * directory - directory;
    for (int i = 0; i < count; ++i)
    {
        const int at = header + i * directory;
        o[12 + 4 * i + 0] = static_cast<unsigned char>(at >> 24);
        o[12 + 4 * i + 1] = static_cast<unsigned char>(at >> 16);
        o[12 + 4 * i + 2] = static_cast<unsigned char>(at >> 8);
        o[12 + 4 * i + 3] = static_cast<unsigned char>(at);
        memcpy(o + at, font, static_cast<size_t>(directory));
        for (int t = 0; t < numTables; ++t)
        {
            unsigned char* rec = o + at + 12 + 16 * t + 8; // the offset of the table
            const unsigned value = (static_cast<unsigned>(rec[0]) << 24) | (static_cast<unsigned>(rec[1]) << 16) |
                                   (static_cast<unsigned>(rec[2]) << 8) | rec[3];
            const unsigned moved = value + static_cast<unsigned>(shift);
            rec[0] = static_cast<unsigned char>(moved >> 24);
            rec[1] = static_cast<unsigned char>(moved >> 16);
            rec[2] = static_cast<unsigned char>(moved >> 8);
            rec[3] = static_cast<unsigned char>(moved);
        }
    }
    memcpy(o + header + count * directory, font + directory, static_cast<size_t>(size - directory));
    return out;
}

} // namespace

int main()
{
    FontAtlas atlas;
    check(atlas.buildDefault(), "the default atlas builds");
    const Font& base = atlas.defaultFont();
    atlas.setTexture(handle(1));

    // Without a dynamic page nothing changes: the baked font, no kerning.
    check(base.atHeight(24.0f) == &base, "without a dynamic page atHeight gives the baked font back");
    check(base.kerning('A', 'V') == 0.0f, "and the baked font has no kerning, as before");

    check(atlas.prepareDynamic() && !atlas.dynamicEnabled(), "preparing the page does not enable it");
    check(atlas.dynamicPixels() != nullptr && atlas.dynamicWidth() > 0, "it has pixels to make a texture from");
    check(atlas.enableDynamic(handle(2)) && atlas.dynamicEnabled(), "the adapter's texture enables it");

    // Sizes: a font per height, cached, an eighth of a pixel apart is one.
    const Font* f16 = base.atHeight(16.0f);
    const Font* f24 = base.atHeight(24.0f);
    check(f16 != &base && f24 != nullptr && f16 != f24, "each height is a font of its own, and 16 is no longer the baked one");
    check(base.atHeight(24.0f) == f24 && f24->atHeight(24.0f) == f24, "asking again gives the same font");
    check(base.atHeight(14.4f) == base.atHeight(14.4001f), "14.4 and 14.4001 are one font");
    check(f24->pixelHeight() == 24.0f && f24->texture().value == 2, "a sized font knows its height and uses the dynamic page");
    check(f24->lineHeight() > f16->lineHeight() * 1.4f && f24->ascender() > f16->ascender() * 1.4f, "its metrics scale with the height");

    // The glyphs are made for that size, not stretched.
    atlas.clearDynamicDirty();
    const FontGlyph* h12 = base.atHeight(12.0f)->findGlyph('H');
    check(atlas.dynamicDirty(), "the first use of a glyph rasterises it and marks the page for upload");
    atlas.clearDynamicDirty();
    const FontGlyph* h24 = f24->findGlyph('H');
    check(ink(atlas, h24) > 20, "and its pixels are in the page, at the place the glyph says");
    check(h12 && h24 && h24->size.y > h12->size.y * 1.8f && h24->size.y < h12->size.y * 2.2f, "an H at 24 is about twice as tall as at 12");
    atlas.clearDynamicDirty();
    f24->findGlyph('H');
    check(!atlas.dynamicDirty(), "a glyph already made does not touch the page again");
    const float a12 = base.atHeight(12.0f)->findGlyph('M')->advanceX, a24 = f24->findGlyph('M')->advanceX;
    check(a24 > a12 * 1.9f && a24 < a12 * 2.1f, "an advance scales with the size, as a float");

    // Kerning.
    check(f24->kerning('A', 'V') < 0.0f, "A and V pull together");
    check(f24->kerning('A', 'V') == f24->kerning('A', 'V'), "and the same answer comes from the cache");
    DrawList list;
    const float wa = list.calcTextSize(*f24, "A").x, wv = list.calcTextSize(*f24, "V").x, wav = list.calcTextSize(*f24, "AV").x;
    check(wav < wa + wv - 0.5f, "AV is narrower than A plus V");
    const float wi = list.calcTextSize(*f24, "i").x;
    check(fabsf(list.calcTextSize(*f24, "ii").x - 2 * wi) < 0.01f, "a pair with no kerning is just the two advances");

    // DrawList::setKerning: which fonts addText / calcTextSize kern. The default is what it always was.
    {
        check(list.kerning() == DrawList::Kerning::Dynamic, "the default kerning mode is Dynamic");
        check(base.kerning('A', 'V') == 0.0f && base.pairKerning('A', 'V') < 0.0f,
            "a baked font's kerning() stays 0 for the code that adds advances by hand; pairKerning() answers");
        check(fabsf(base.pairKerning('A', 'V') * 24.0f / base.pixelHeight() - f24->kerning('A', 'V')) < 0.05f,
            "and it is the dynamic font's kerning scaled to the height");
        const float baked = list.calcTextSize(base, "AV").x, plain = list.calcTextSize(base, "A").x + list.calcTextSize(base, "V").x;
        check(fabsf(baked - plain) < 0.001f, "a baked font draws AV unkerned by default");
        list.setKerning(DrawList::Kerning::All);
        const float all = list.calcTextSize(base, "AV").x;
        check(fabsf(all - (plain + base.pairKerning('A', 'V'))) < 0.001f, "Kerning::All kerns the baked font: AV closes by the pair");
        check(fabsf(list.calcTextSize(base, "AV", 2.0f).x - 2.0f * all) < 0.001f, "and the scale applies to the kerning");
        const size_t before = list.vertices().size();
        list.addText(base, Vec2{0.0f, 20.0f}, Color{0, 0, 0, 255}, "AV");
        const float vSkew = list.vertices()[before + 4].x - list.vertices()[before].x; // second quad's left edge against the first's
        list.setKerning(DrawList::Kerning::None);
        const size_t middle = list.vertices().size();
        list.addText(base, Vec2{0.0f, 20.0f}, Color{0, 0, 0, 255}, "AV");
        const float vFlat = list.vertices()[middle + 4].x - list.vertices()[middle].x;
        check(vSkew < vFlat - 0.1f, "addText places the V closer after the A with Kerning::All than with None");
        check(fabsf(list.calcTextSize(*f24, "AV").x - (wa + wv)) < 0.001f, "Kerning::None switches the dynamic fonts' kerning off");
        list.setKerning(DrawList::Kerning::Dynamic);
        check(fabsf(list.calcTextSize(*f24, "AV").x - wav) < 0.001f, "and Dynamic gives it back");
    }

    // Coverage beyond what build() packs, and what the face lacks.
    const FontGlyph* cyr = f24->findGlyph(0x0416); // Ж
    const FontGlyph* lstroke = f24->findGlyph(0x0142); // ł
    const FontGlyph* q = f24->findGlyph('?');
    check(cyr && cyr->size.x > 0 && cyr->advanceX != q->advanceX, "a Cyrillic letter has its own glyph");
    check(lstroke && lstroke->size.x > 0, "so does a Latin Extended one");
    const FontGlyph* missing = f24->findGlyph(0x4E2D); // a CJK character: not in DejaVu Sans
    check(missing && missing->advanceX == q->advanceX, "one the face lacks is drawn as a question mark");
    const FontGlyph* sp = f24->findGlyph(' ');
    check(sp && sp->size.x == 0 && sp->advanceX > 0, "a space advances and has no bitmap");

    // A page that runs out starts again, and lookups keep working.
    bool allFound = true;
    for (int i = 0; i < 400; ++i)
    {
        const Font* f = base.atHeight(8.0f + 0.25f * static_cast<float>(i));
        for (const char* s = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"; *s; ++s)
        {
            const FontGlyph* g = f->findGlyph(static_cast<unsigned char>(*s));
            if (!g || g->advanceX <= 0.0f) allFound = false;
        }
    }
    const FontGlyph* again = f24->findGlyph('H');
    check(again && ink(atlas, again) > 20, "after a reset the glyph that is made again has its pixels where it says");
    check(allFound, "four hundred sizes of 62 glyphs fill the page more than once and every glyph still comes back");
    check(f24->findGlyph('H') != nullptr && f24->findGlyph('H')->size.y > 0, "and an old font bakes again after a reset");

    // ── Glyphs outside the baked ranges, and faces that bake nothing ─────────
    {
        FontAtlas a;
        check(a.buildDefault(), "a second default atlas builds");
        a.setTexture(handle(1));
        const Font& b = a.defaultFont();
        check(b.hasGlyph('A') && b.hasBakedGlyph('A'), "a baked glyph is the face's and baked");
        check(b.hasGlyph(0x0416) && !b.hasBakedGlyph(0x0416), "Cyrillic is in the face but not baked");
        check(!b.hasGlyph(0x4E2D) && !b.hasBakedGlyph(0x4E2D), "CJK is not in the face at all");
        check(a.prepareDynamic() && a.enableDynamic(handle(2)), "its page is enabled");
        const Font* sized = b.atHeight(b.pixelHeight());
        check(sized != &b && !sized->hasBakedGlyph(0x0416), "the sized font has not made it yet");
        const FontGlyph* zhe = sized->findGlyph(0x0416);
        check(ink(a, zhe) > 20 && sized->hasBakedGlyph(0x0416) && zhe->codepoint == 0x0416,
                "a glyph outside the old ranges comes out of the page with a bitmap of its own");
        const FontGlyph* euro = sized->findGlyph(0x20AC);
        check(euro && ink(a, euro) > 20, "so does the euro sign");

        FontAtlas only; // a face of which nothing is baked
        const unsigned char* data = nullptr;
        int dataSize = 0;
        GetDefaultFont(&data, &dataSize);
        FontAtlas::FontConfig cfg;
        cfg.ttfData = data;
        cfg.ttfSize = dataSize;
        cfg.pixelHeight = 16.0f;
        cfg.baked = false;
        only.addFont(cfg);
        check(only.build() && only.width() <= 8 && only.height() <= 8, "an atlas of unbaked faces is tiny");
        const Font* unbaked = only.font(0);
        check(unbaked && !unbaked->hasBakedGlyph('A') && unbaked->hasGlyph('A'), "the face has glyphs, none baked");
        check(unbaked->lineHeight() > 0.0f && unbaked->ascender() > 0.0f, "and its metrics are there");
        only.setTexture(handle(3));
        check(unbaked->atHeight(20.0f) == unbaked, "without a page it draws nothing of its own");
        check(only.prepareDynamic() && only.enableDynamic(handle(4)), "the page is enabled");
        const FontGlyph* g = unbaked->atHeight(20.0f)->findGlyph('A');
        check(ink(only, g) > 20, "the glyphs come from the page");
        only.disableDynamic();
        check(!only.dynamicEnabled() && unbaked->atHeight(30.0f) == unbaked, "and disableDynamic stops it");
    }

    // ── A face of a font collection ────────────────────────────────────────
    {
        const unsigned char* data = nullptr;
        int dataSize = 0;
        GetDefaultFont(&data, &dataSize);
        ct::Vector<unsigned char> collection = makeCollection(data, dataSize, 3);
        auto build = [&](int index, FontAtlas& a) {
            FontAtlas::FontConfig cfg;
            cfg.ttfData = collection.data();
            cfg.ttfSize = static_cast<int>(collection.size());
            cfg.pixelHeight = 16.0f;
            cfg.faceIndex = index;
            a.addFont(cfg);
            return a.build();
        };
        FontAtlas plain;
        plain.buildDefault();
        FontAtlas f0, f2, f9;
        check(build(0, f0) && f0.font(0)->findGlyph('A')->advanceX == plain.font(0)->findGlyph('A')->advanceX,
                "face 0 of a collection is the font");
        check(build(2, f2) && f2.font(0)->findGlyph('A')->advanceX == plain.font(0)->findGlyph('A')->advanceX &&
                        f2.font(0)->hasGlyph('A'),
                "so is face 2, found through the collection header");
        build(9, f9);
        check(!f9.font(0) || (!f9.font(0)->hasGlyph('A') && f9.font(0)->lineHeight() == 0.0f),
                "a face the collection does not have gives no glyphs");
    }

    // ── The app uploads the page after a paint that baked a glyph ──────────
    {
        WidgetApp& app = WidgetApp::instance();
        int uploads = 0, updates = 0;
        TextureHandle lastUpdated;
        app.setTextureUpload([&](const unsigned char*, int, int) {
            ++uploads;
            return handle(100 + static_cast<uintptr_t>(uploads));
        });
        app.setTextureUpdate([&](TextureHandle t, const unsigned char* px, int w, int h) {
            ++updates;
            lastUpdated = t;
            return px != nullptr && w > 0 && h > 0;
        });
        FontAtlas a;
        a.buildDefault();
        a.setTexture(handle(1));
        check(app.addDynamicAtlas(a) && a.dynamicEnabled() && uploads == 1, "the app makes a texture of the page and enables it");
        check(app.addDynamicAtlas(a) && uploads == 1, "adding the atlas again does nothing");
        IO io;
        io.displayWidth = 200.0f;
        io.displayHeight = 100.0f;
        io.deltaTime = 1.0f / 60.0f;
        DrawData data;
        app.update(io);
        app.paint(data);
        check(updates == 0, "a paint that baked nothing uploads nothing");
        a.defaultFont().atHeight(18.0f)->findGlyph('Q');
        check(a.dynamicDirty(), "a glyph was made");
        app.update(io);
        app.paint(data);
        check(updates == 1 && lastUpdated.value == a.dynamicTexture().value && !a.dynamicDirty(),
                "the paint after it uploads the page once and clears the mark");
        app.update(io);
        app.paint(data);
        check(updates == 1, "and not again");
        app.removeDynamicAtlas(a);
        check(!a.dynamicEnabled(), "removing the atlas stops it");
        a.defaultFont().atHeight(18.0f);
        app.setTextureUpload(nullptr);
        app.setTextureUpdate(nullptr);
        FontAtlas b;
        b.buildDefault();
        check(!app.addDynamicAtlas(b) && !b.dynamicEnabled(), "without an upload function the atlas keeps working as before");
    }

    // With the one-byte hooks the page goes up as coverage and the RGBA form is never asked for.
    {
        WidgetApp& app = WidgetApp::instance();
        int uploads = 0, updates = 0, uploadsA8 = 0, updatesA8 = 0;
        bool alphaGiven = false, a8Refuses = false;
        app.setTextureUpload(
                [&](const unsigned char*, int, int)
                {
                    ++uploads;
                    return handle(200 + static_cast<uintptr_t>(uploads));
                });
        app.setTextureUpdate(
                [&](TextureHandle, const unsigned char* px, int w, int h)
                {
                    ++updates;
                    return px != nullptr && w > 0 && h > 0;
                });
        app.setTextureUploadA8(
                [&](const unsigned char* a, int, int)
                {
                    if (a8Refuses) return TextureHandle();
                    ++uploadsA8;
                    alphaGiven = a != nullptr && a[0] == 255;
                    return handle(300 + static_cast<uintptr_t>(uploadsA8));
                });
        app.setTextureUpdateA8(
                [&](TextureHandle, const unsigned char* a, int w, int h)
                {
                    ++updatesA8;
                    return a != nullptr && w > 0 && h > 0;
                });
        FontAtlas a;
        a.buildDefault();
        a.setTexture(handle(1));
        check(app.addDynamicAtlas(a) && a.dynamicEnabled(),
                "the one-byte hooks: the atlas is added");
        check(uploadsA8 == 1 && uploads == 0 && alphaGiven,
                "its page goes up through the one-byte hook, as coverage, and not as RGBA");
        check(a.dynamicTexture().value == 301 && a.dynamicAlpha() != nullptr,
                "the texture is the one-byte one");
        IO io;
        io.displayWidth = 200.0f;
        io.displayHeight = 100.0f;
        io.deltaTime = 1.0f / 60.0f;
        DrawData data;
        app.update(io);
        app.paint(data);
        check(updatesA8 == 0 && updates == 0, "a paint that baked nothing uploads nothing");
        a.defaultFont().atHeight(18.0f)->findGlyph('Q');
        app.update(io);
        app.paint(data);
        check(updatesA8 == 1 && updates == 0 && !a.dynamicDirty(),
                "a glyph drawn later updates through the one-byte hook only");
        app.removeDynamicAtlas(a);

        a8Refuses = true;
        FontAtlas b;
        b.buildDefault();
        b.setTexture(handle(1));
        check(app.addDynamicAtlas(b) && uploads == 1 && uploadsA8 == 1,
                "a one-byte hook that gives no texture falls back to the RGBA upload");
        check(b.dynamicTexture().value == 201, "the texture is the RGBA one");
        b.defaultFont().atHeight(18.0f)->findGlyph('Q');
        app.update(io);
        app.paint(data);
        check(updates == 1 && updatesA8 == 1 && !b.dynamicDirty(), "and its updates are RGBA");
        const unsigned char* first = b.dynamicPixels();
        check(first && first[0] == 255 && first[3] == 255,
                "dynamicPixels still gives the page after the copy was let go");
        b.releaseDynamicPixels();
        const unsigned char* again = b.dynamicPixels();
        check(again && again[0] == 255 && again[3] == 255 && again[7] == 0,
                "... and makes it again after releaseDynamicPixels");
        app.removeDynamicAtlas(b);

        app.setTextureUploadA8(nullptr);
        app.setTextureUpdateA8(nullptr);
        FontAtlas c;
        c.buildDefault();
        c.setTexture(handle(1));
        check(app.addDynamicAtlas(c) && uploads == 2 && uploadsA8 == 1,
                "without the one-byte hooks it is the RGBA upload as before");
        c.defaultFont().atHeight(18.0f)->findGlyph('Q');
        app.update(io);
        app.paint(data);
        check(updates == 2 && updatesA8 == 1, "... and the RGBA update");
        app.removeDynamicAtlas(c);
        app.setTextureUpload(nullptr);
        app.setTextureUpdate(nullptr);
    }

    // A page of one face is cropped to the rows it uses, and its RAM copy can be released after the upload.
    {
        FontAtlas small;
        small.buildDefault();
        check(small.width() == 2048 && small.height() < 1024 && small.height() >= 64 && (small.height() & (small.height() - 1)) == 0,
                "a baked page is cropped to a power of two of rows the packer used");
        check(small.pixelSize() == static_cast<size_t>(small.width()) * small.height() * 4, "its pixels are the cropped page");
        const FontGlyph* h = small.defaultFont().findGlyph('H');
        check(h != nullptr && h->uv.y >= 0.0f && h->uv.y + h->uv.h <= 1.0f && h->advanceX > 0, "every glyph's UVs are inside the cropped page");
        float lowest = 0;
        for (uint32_t code = 0x20; code < 0x2800; ++code)
            if (const FontGlyph* g = small.defaultFont().findGlyph(code))
                if (g->uv.y + g->uv.h > lowest)
                    lowest = g->uv.y + g->uv.h;
        check(lowest > 0.5f && lowest <= 1.0f, "the lowest glyph reaches over half of the cropped page (it is no emptier than a power of two allows)");
#ifdef IGUI_FONTATLAS_RELEASE_PIXELS
        small.releasePixels();
        check(small.pixels() == nullptr && small.pixelSize() == 0, "releasePixels frees the RAM copy");
        check(small.defaultFont().findGlyph('H') != nullptr && small.defaultFont().hasBakedGlyph('H') && small.width() == 2048,
                "and leaves the glyph table, the UVs and the size alone");
#endif
    }

    // Glyphs first used after the release: the dynamic page makes them from the face (the TTF data), never from the baked
    // page's pixels, so releasing those changes nothing for it: a size not baked, a codepoint outside the baked ranges (Cyrillic
    // Zhe), the page filling up and starting again, and a new pixel scale (HiDPI) that bakes every size again.
#ifdef IGUI_FONTATLAS_RELEASE_PIXELS
    {
        FontAtlas rel;
        check(rel.buildDefault(), "an atlas to release builds");
        rel.setTexture(handle(3));
        check(rel.prepareDynamic() && rel.enableDynamic(handle(4)), "with a dynamic page");
        rel.releasePixels();
        check(rel.pixels() == nullptr, "its baked pixels are released before any glyph of the page is made");
        const Font* big = rel.defaultFont().atHeight(24.0f);
        check(big != nullptr && big != &rel.defaultFont(), "a size that is not the baked one gives a font of the dynamic page");
        const FontGlyph* q = big ? big->findGlyph('Q') : nullptr;
        check(q && ink(rel, q) > 20 && rel.dynamicDirty(), "a Latin glyph first used after the release is rasterised into the dynamic page");
        const FontGlyph* zhe = big ? big->findGlyph(0x0416) : nullptr;
        check(zhe && zhe->codepoint == 0x0416 && ink(rel, zhe) > 20, "so is a codepoint the baked page never had");
        check(rel.defaultFont().findGlyph('Q') != nullptr && rel.defaultFont().hasBakedGlyph('Q') && rel.defaultFont().findGlyph(0x0416) != nullptr &&
                        !rel.defaultFont().hasBakedGlyph(0x0416),
                "the baked font keeps its table (a glyph the baked page lacks is still the question mark: no dynamic size, no new glyphs)");
        // fill the page: many sizes of many glyphs make it start again, after the release
        int made = 0;
        for (int size = 20; size < 60; ++size)
            for (uint32_t code = 0x41; code < 0x7f; ++code)
                if (const Font* f = rel.defaultFont().atHeight(static_cast<float>(size)))
                    if (f->findGlyph(code)) ++made;
        check(made == 40 * 0x3e, "many sizes of many glyphs are made after the release (the page fills and starts again)");
        const FontGlyph* again = big ? big->findGlyph('Q') : nullptr;
        check(again && ink(rel, again) > 20, "and a glyph made before the page started again is made again");
        rel.setPixelScale(2.0f);
        const FontGlyph* hidpi = rel.defaultFont().atHeight(16.0f)->findGlyph(0x0416);
        check(hidpi && ink(rel, hidpi) > 20 && rel.pixels() == nullptr, "a new pixel scale bakes the sizes again from the face, with the baked pixels still gone");
    }
#endif

    if (failures)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("text sizes: ok\n");
    return 0;
}
