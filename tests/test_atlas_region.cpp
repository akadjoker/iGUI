// The dynamic page of the font atlas sent by rectangles: what the region hook
// receives, laid over the first upload, has to be the page. Headless: the
// "textures" are byte buffers.

#include <igui/widgets/Retained.hpp>
#include <igui/widgets/WidgetApp.hpp>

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

struct Texture
{
    ct::Vector<unsigned char> bytes;
    int width = 0, height = 0;
};

Texture textures[4];
int created = 0, fulls = 0, regions = 0, rgbas = 0;
size_t regionBytes = 0;
bool regionRefuses = false, fullRefuses = false;
int lastX = 0, lastY = 0, lastW = 0, lastH = 0;

TextureHandle makeTexture(const unsigned char* alpha, int w, int h)
{
    Texture& t = textures[created];
    t.width = w;
    t.height = h;
    t.bytes.resize(static_cast<size_t>(w) * static_cast<size_t>(h));
    memcpy(t.bytes.data(), alpha, t.bytes.size());
    TextureHandle handle;
    handle.value = static_cast<uintptr_t>(++created);
    return handle;
}

Texture& textureOf(TextureHandle h)
{
    return textures[h.value - 1];
}

bool samePage(const FontAtlas& atlas)
{
    const Texture& t = textureOf(atlas.dynamicTexture());
    if (t.width != atlas.dynamicWidth() || t.height != atlas.dynamicHeight()) return false;
    return atlas.dynamicAlpha() && memcmp(t.bytes.data(), atlas.dynamicAlpha(), t.bytes.size()) == 0;
}

void hooks(WidgetApp& app)
{
    app.setTextureUpload([](const unsigned char*, int, int) { return TextureHandle(); });
    app.setTextureUpdate(
            [](TextureHandle, const unsigned char*, int, int)
            {
                ++rgbas;
                return false;
            });
    app.setTextureUploadA8(makeTexture);
    app.setTextureUpdateA8(
            [](TextureHandle h, const unsigned char* a, int w, int ht)
            {
                ++fulls;
                if (fullRefuses) return false;
                Texture& t = textureOf(h);
                t.width = w;
                t.height = ht;
                t.bytes.resize(static_cast<size_t>(w) * static_cast<size_t>(ht));
                memcpy(t.bytes.data(), a, t.bytes.size());
                return true;
            });
}

void regionHook(WidgetApp& app)
{
    app.setTextureUpdateA8Region(
            [](TextureHandle h, const unsigned char* a, int x, int y, int w, int ht, int stride)
            {
                ++regions;
                lastX = x;
                lastY = y;
                lastW = w;
                lastH = ht;
                if (regionRefuses) return false;
                Texture& t = textureOf(h);
                const bool inside = x >= 0 && y >= 0 && w > 0 && ht > 0 && x + w <= t.width &&
                                    y + ht <= t.height && stride == t.width;
                check(inside, "the rectangle is inside the texture");
                if (!inside) return false;
                for (int row = 0; row < ht; ++row)
                    memcpy(t.bytes.data() + static_cast<size_t>(y + row) * static_cast<size_t>(t.width) + x,
                            a + static_cast<size_t>(row) * static_cast<size_t>(stride),
                            static_cast<size_t>(w));
                regionBytes += static_cast<size_t>(w) * static_cast<size_t>(ht);
                return true;
            });
}

void frame(WidgetApp& app)
{
    IO io;
    io.displayWidth = 200.0f;
    io.displayHeight = 100.0f;
    io.deltaTime = 1.0f / 60.0f;
    DrawData data;
    app.update(io);
    app.paint(data);
}

void bake(const FontAtlas& atlas, float size, const char* letters)
{
    const Font* f = atlas.defaultFont().atHeight(size);
    for (const char* c = letters; *c; ++c) f->findGlyph(static_cast<uint32_t>(*c));
}

} // namespace

int main()
{
    WidgetApp& app = WidgetApp::instance();
    hooks(app);

    // Without the region hook the whole page goes up, as before.
    {
        FontAtlas a;
        a.buildDefault();
        check(app.addDynamicAtlas(a) && created == 1, "the page gets a texture");
        bake(a, 18.0f, "abc");
        frame(app);
        check(fulls == 1 && regions == 0 && samePage(a), "no region hook: one full upload");
        int x, y, w, h;
        check(!a.dynamicDirtyRect(x, y, w, h), "an upload that succeeded leaves no rectangle");
        app.removeDynamicAtlas(a);
    }

    created = 0;

    // The same atlas taken out and added again: its fonts move to the new texture and are baked again.
    {
        FontAtlas a;
        a.buildDefault();
        check(app.addDynamicAtlas(a) && created == 1, "first page");
        const Font* f = a.defaultFont().atHeight(18.0f);
        bake(a, 18.0f, "abc");
        frame(app);
        app.removeDynamicAtlas(a);
        check(app.addDynamicAtlas(a) && created == 2, "second page");
        check(a.defaultFont().atHeight(18.0f) == f && f->texture().value == a.dynamicTexture().value,
                "the font has the new texture");
        fulls = 0;
        bake(a, 18.0f, "abc");
        frame(app);
        size_t ink = 0;
        for (unsigned char v: textureOf(a.dynamicTexture()).bytes) ink += v != 0;
        check(fulls == 1 && ink > 30 && samePage(a), "the glyphs are on the new page");
        app.removeDynamicAtlas(a);
    }

    regionHook(app);
    created = 0;

    // Glyphs over several frames, rows wrapping, then the page growing and starting again.
    {
        FontAtlas a, b;
        a.buildDefault();
        b.buildDefault();
        a.setDynamicPage(128, 64, 256);
        b.setDynamicPage(256, 128, 128);
        check(app.addDynamicAtlas(a) && app.addDynamicAtlas(b) && created == 2, "two atlases, two textures");
        fulls = regions = 0;
        frame(app);
        check(fulls == 0 && regions == 0, "nothing baked, nothing sent");

        bake(a, 14.0f, "i");
        frame(app);
        int x, y, w, h;
        check(regions == 1 && fulls == 0 && samePage(a), "the first glyph goes as a rectangle");
        check(lastX == 1 && lastY == 1 && lastW < 16 && lastH < 16, "... no larger than the glyph");
        check(samePage(b), "the other atlas is not touched");
        check(!a.dynamicDirtyRect(x, y, w, h), "and the rectangle is forgotten");

        const char* text = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
        bool same = true;
        int grown = 0, height = a.dynamicHeight();
        for (float size = 14.0f; size <= 30.0f; size += 4.0f)
            for (const char* c = text; *c; c += 1)
            {
                const char one[2] = { *c, 0 };
                bake(a, size, one);
                bake(b, size + 1.0f, one);
                if ((c - text) % 3 != 0) continue; // several glyphs in one rectangle
                frame(app);
                if (a.dynamicHeight() != height) ++grown;
                height = a.dynamicHeight();
                same = same && samePage(a) && samePage(b);
            }
        frame(app);
        check(same && samePage(a) && samePage(b), "the textures follow both pages in every frame");
        check(grown >= 1 && a.dynamicHeight() == 256, "the first page grew");
        check(fulls >= 2, "growing and starting again send the whole page");
        check(regions > fulls, "most frames send only a rectangle");

        // Refused rectangle: the whole page in the same frame.
        a.setPixelScale(1.5f);
        frame(app);
        check(samePage(a), "scaled anew: whole page");
        a.setPixelScale(1.0f);
        frame(app);
        regionRefuses = true;
        fulls = regions = 0;
        bake(a, 15.0f, "Q");
        frame(app);
        check(regions == 1 && fulls == 1 && samePage(a), "a refused rectangle falls back to the full upload");
        check(rgbas == 0, "... which the one-byte hook took");

        // Nothing gets through: the rectangle stays and goes with the next glyph.
        fullRefuses = true;
        bake(a, 15.0f, "W");
        frame(app);
        check(!a.dynamicDirty() && a.dynamicDirtyRect(x, y, w, h) && !samePage(a), "a failed upload keeps the rectangle");
        check(rgbas == 1, "... after the RGBA update was tried too");
        const int keptX = x, keptY = y;
        regions = fulls = 0;
        frame(app);
        check(regions == 0 && fulls == 0, "... without retrying until something changes, as before");
        regionRefuses = fullRefuses = false;
        bake(a, 15.0f, "j");
        frame(app);
        check(regions == 1 && lastX <= keptX && lastY <= keptY && samePage(a), "the next rectangle covers it");

        // The full upload failing after the page started again must not turn into a rectangle.
        fullRefuses = true;
        a.setPixelScale(2.0f);
        frame(app);
        fullRefuses = false;
        regions = fulls = 0;
        bake(a, 15.0f, "k");
        frame(app);
        check(regions == 0 && fulls == 1 && samePage(a), "the whole page is still owed");

        app.removeDynamicAtlas(a);
        app.removeDynamicAtlas(b);
    }

    app.setTextureUpload(nullptr);
    app.setTextureUpdate(nullptr);
    app.setTextureUploadA8(nullptr);
    app.setTextureUpdateA8(nullptr);
    app.setTextureUpdateA8Region(nullptr);

    printf("atlas bytes by rectangle: %zu\n", regionBytes);
    if (failures)
    {
        printf("%d atlas region checks failed\n", failures);
        return 1;
    }
    printf("atlas region tests passed\n");
    return 0;
}
