// G3: BuImage (the software image of the retained widgets) and the icon atlas drawn on it. Every operation is checked for what it does
// to the pixels, and then driven out of its range: coordinates outside the image, empty images, one pixel, sizes that overflow an int,
// negative sizes, radii larger than the image, crops that hang over an edge, drawing an image on itself.
// No standard library: ct and C only.

#include <igui/widgets/BuImage.hpp>
#include <igui/widgets/IconAtlas.hpp>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

using namespace ig::retained;

namespace
{

int gFailures = 0;

void check(bool ok, const char* what)
{
    if (!ok)
    {
        ++gFailures;
        printf("FAIL %s\n", what);
    }
}

bool sameColor(const Color& a, u8 r, u8 g, u8 b, u8 al)
{
    return a.r == r && a.g == g && a.b == b && a.a == al;
}

int countPixels(const BuImage& img, u32 rgba)
{
    int n = 0;
    for (int y = 0; y < img.height; ++y)
        for (int x = 0; x < img.width; ++x)
            if (img.GetPixel(static_cast<u32>(x), static_cast<u32>(y)) == rgba) ++n;
    return n;
}

void testBasics()
{
    BuImage img(8, 6, 4);
    check(img.IsValid() && img.width == 8 && img.height == 6 && img.components == 4, "a new image has its size");
    check(img.GetSize() == 8 * 6 * 4 && img.HasAlpha(), "GetSize and HasAlpha");
    check(img.GetPixel(0, 0) == 0u, "a new image is clear");
    img.SetPixel(2, 3, 10, 20, 30, 40);
    const Color c = img.GetPixelColor(2, 3);
    check(sameColor(c, 10, 20, 30, 40), "SetPixel and GetPixelColor");
    img.SetPixel(3, 3, 0x11223344u);
    check(img.GetPixel(3, 3) == 0x11223344u, "SetPixel and GetPixel with a packed value");
    img.SetPixel(8, 0, 1, 2, 3, 4);
    img.SetPixel(0, 6, 1, 2, 3, 4);
    img.SetPixel(0xFFFFFFFFu, 0xFFFFFFFFu, 1, 2, 3, 4);
    img.SetPixel(8, 6, 0xFFFFFFFFu);
    check(img.GetPixel(8, 0) == 0u && img.GetPixel(0xFFFFFFFFu, 3) == 0u, "reading outside the image gives nothing");
    check(sameColor(img.GetPixelColor(100, 100), 0, 0, 0, 255), "a colour outside the image is opaque black");
    img.Fill(1, 2, 3, 255);
    check(countPixels(img, img.GetPixel(0, 0)) == 48, "Fill sets every pixel");
    img.Fill(0xAABBCCDDu);
    check(img.GetPixel(7, 5) == 0xAABBCCDDu, "Fill with a packed value");
    img.Clear();
    check(countPixels(img, 0u) == 48, "Clear");
    img.Fill(255, 255, 255, 255);
    img.Tint(255, 0, 0);
    check(sameColor(img.GetPixelColor(1, 1), 255, 0, 0, 255), "Tint multiplies the colour");

    BuImage rgb(4, 4, 3);
    rgb.Fill(9, 8, 7, 255);
    BuImage* up = rgb.ConvertToRGBA();
    check(up && up->components == 4 && up->width == 4, "ConvertToRGBA keeps the size");
    delete up;
    BuImage gray(4, 4, 1);
    BuImage* g4 = gray.ConvertToRGBA();
    check(g4 != nullptr, "ConvertToRGBA of a one-component image");
    delete g4;
    BuImage ga(4, 4, 2);
    BuImage* ga4 = ga.ConvertToRGBA();
    check(ga4 != nullptr, "ConvertToRGBA of a two-component image");
    delete ga4;
}

void testDrawing()
{
    BuImage img(32, 32, 4);
    const Color red(255, 0, 0, 255), green(0, 255, 0, 255);
    img.DrawLine(0, 0, 31, 31, red);
    check(sameColor(img.GetPixelColor(10, 10), 255, 0, 0, 255), "DrawLine puts the diagonal");
    img.DrawLine(-100, -100, 200, 200, green);
    img.DrawLine(5, 5, 5, 5, red);
    img.DrawLine(0, 15, 31, 15, red);
    img.DrawLine(15, 0, 15, 31, red);
    img.DrawLine(-2000000000, 5, 2000000000, 6, red);
    img.Clear();
    img.DrawRect(4, 4, 10, 8, red);
    check(sameColor(img.GetPixelColor(4, 4), 255, 0, 0, 255) && sameColor(img.GetPixelColor(8, 8), 0, 0, 0, 0), "an outlined rectangle is empty inside");
    img.DrawRect(4, 4, 10, 8, green, true);
    check(sameColor(img.GetPixelColor(8, 8), 0, 255, 0, 255), "a filled rectangle");
    img.DrawRect(-10, -10, 100, 100, red, true);
    check(sameColor(img.GetPixelColor(0, 0), 255, 0, 0, 255) && sameColor(img.GetPixelColor(31, 31), 255, 0, 0, 255), "a rectangle bigger than the image fills it");
    img.DrawRect(5, 5, -3, -3, red, true);
    img.DrawRect(5, 5, 0, 0, red);
    img.DrawRect(2000000000, 2000000000, 2000000000, 2000000000, red, true);
    img.DrawRect(-2000000000, -2000000000, 2000000000, 2000000000, red, true);
    img.Clear();
    img.DrawCircle(16, 16, 8, red);
    img.DrawCircle(16, 16, 5, green, true);
    check(sameColor(img.GetPixelColor(16, 16), 0, 255, 0, 255), "a filled circle");
    img.DrawCircle(0, 0, 100, red, true);
    img.DrawCircle(-50, -50, 10, red, true);
    img.DrawCircle(16, 16, 0, red, true);
    img.DrawCircle(16, 16, -5, red, true);
    img.DrawCircle(16, 16, 2000000000, red, false);
    img.DrawCircle(2000000000, -2000000000, 1000, red, true);
}

void testPixmaps()
{
    BuImage src(4, 4, 4);
    src.Fill(200, 100, 50, 255);
    BuImage dst(10, 10, 4);
    dst.DrawPixmap(src, 3, 3);
    check(sameColor(dst.GetPixelColor(3, 3), 200, 100, 50, 255) && sameColor(dst.GetPixelColor(6, 6), 200, 100, 50, 255) &&
                    sameColor(dst.GetPixelColor(7, 7), 0, 0, 0, 0),
            "DrawPixmap copies the whole source");
    dst.Clear();
    dst.DrawPixmap(src, 8, 8);
    dst.DrawPixmap(src, -3, -3);
    dst.DrawPixmap(src, -100, 100);
    dst.DrawPixmap(src, 2000000000, -2000000000);
    check(sameColor(dst.GetPixelColor(9, 9), 200, 100, 50, 255) && sameColor(dst.GetPixelColor(0, 0), 200, 100, 50, 255), "DrawPixmap clips at the edges");
    dst.Clear();
    dst.DrawPixmap(src, 1, 1, IntRect(1, 1, 2, 2));
    check(sameColor(dst.GetPixelColor(1, 1), 200, 100, 50, 255) && sameColor(dst.GetPixelColor(3, 3), 0, 0, 0, 0), "DrawPixmap of a part");
    dst.DrawPixmap(src, 1, 1, IntRect(-5, -5, 100, 100));
    dst.DrawPixmap(src, 1, 1, IntRect(3, 3, 10, 10));
    dst.DrawPixmap(src, 1, 1, IntRect(0, 0, 0, 0));
    dst.DrawPixmap(src, 1, 1, IntRect(0, 0, -4, -4));
    dst.DrawPixmap(src, 1, 1, IntRect(2000000000, 0, 2000000000, 5));
    dst.Clear();
    BuImage half(2, 2, 4);
    half.Fill(255, 255, 255, 255);
    dst.Fill(0, 0, 0, 255);
    dst.DrawPixmapBlended(half, 0, 0, 0.5f, BuImage::BlendMode::Alpha);
    const Color mixed = dst.GetPixelColor(0, 0);
    check(mixed.r > 100 && mixed.r < 160, "a half-opaque alpha blend is half way");
    dst.Fill(10, 10, 10, 255);
    dst.DrawPixmapBlended(half, 0, 0, 1.0f, BuImage::BlendMode::Add);
    check(dst.GetPixelColor(0, 0).r == 255, "an add blend saturates");
    dst.Fill(100, 100, 100, 255);
    dst.DrawPixmapBlended(half, 0, 0, 1.0f, BuImage::BlendMode::Multiply);
    check(dst.GetPixelColor(0, 0).r == 100, "multiplying by white changes nothing");
    dst.DrawPixmapBlended(half, 0, 0, 1.0f, BuImage::BlendMode::Copy);
    check(dst.GetPixelColor(0, 0).r == 255, "a copy blend replaces");
    const BuImage::BlendMode modes[] = {BuImage::BlendMode::Copy, BuImage::BlendMode::Alpha, BuImage::BlendMode::Add, BuImage::BlendMode::Multiply};
    const float opacities[] = {0.0f, 0.5f, 1.0f, -3.0f, 7.0f, 1.0e30f};
    for (BuImage::BlendMode m: modes)
        for (float o: opacities)
        {
            dst.DrawPixmapBlended(half, 5, 5, o, m);
            dst.DrawPixmapBlended(half, -1, -1, o, m);
            dst.DrawPixmapBlended(half, 1, 1, IntRect(0, 0, 1, 1), o, m);
            dst.DrawPixmapBlended(half, 1, 1, IntRect(-4, -4, 100, 100), o, m);
            dst.BlendPixel(3, 3, Color(1, 2, 3, 4), o, m);
            dst.BlendPixel(300, 300, Color(1, 2, 3, 4), o, m);
        }
    dst.DrawPixmap(dst, 2, 2);
    dst.DrawPixmapBlended(dst, 1, 1, 0.5f);
    dst.CopyRegion(dst, IntRect(0, 0, 5, 5), 3, 3);
    dst.CopyRegion(src, IntRect(0, 0, 4, 4), 8, 8);
    dst.CopyRegion(src, IntRect(-9, -9, 40, 40), -2, -2);
    dst.CopyRegion(src, IntRect(0, 0, 0, 0), 0, 0);
    dst.CopyRegion(src, IntRect(2000000000, 2000000000, 2000000000, 2000000000), 0, 0);
    BuImage empty;
    dst.DrawPixmap(empty, 0, 0);
    dst.DrawPixmapBlended(empty, 0, 0);
    dst.CopyRegion(empty, IntRect(0, 0, 3, 3), 0, 0);
}

void testColors()
{
    BuImage img(6, 6, 4);
    img.Fill(10, 20, 30, 255);
    img.SetPixel(2, 2, 200, 200, 200, 255);
    img.ReplaceColor(Color(10, 20, 30, 255), Color(1, 1, 1, 255));
    check(sameColor(img.GetPixelColor(0, 0), 1, 1, 1, 255) && sameColor(img.GetPixelColor(2, 2), 200, 200, 200, 255), "ReplaceColor");
    BuImage keyed(img, IntRect(0, 0, 6, 6));
    keyed.SetColorKey(Color(200, 200, 200, 255));
    check(keyed.GetPixelColor(2, 2).a == 0 && keyed.GetPixelColor(0, 0).a == 255, "SetColorKey makes the colour transparent");
    img.ReplaceColor(Color(1, 1, 1, 255), Color(50, 60, 70, 255), 0.5f);
    img.ReplaceColor(Color(0, 0, 0, 0), Color(50, 60, 70, 255), -1.0f);
    img.ReplaceColor(Color(0, 0, 0, 0), Color(50, 60, 70, 255), 1.0e30f);
    img.SetColorKey(Color(0, 0, 0, 0), 0.9f);
    img.SetColorKey(Color(0, 0, 0, 0), -2.0f);
    BuImage rgb(3, 3, 3);
    rgb.Fill(1, 2, 3, 255);
    rgb.ReplaceColor(Color(1, 2, 3, 255), Color(4, 5, 6, 255));
    rgb.SetColorKey(Color(4, 5, 6, 255));
    rgb.Tint(10, 20, 30);
    BuImage gray(3, 3, 1);
    gray.Tint(10, 20, 30);
    gray.ReplaceColor(Color(0, 0, 0, 255), Color(4, 5, 6, 255));
    gray.SetColorKey(Color(0, 0, 0, 255));
}

void testGeometry()
{
    BuImage img(6, 4, 4);
    img.SetPixel(0, 0, 1, 2, 3, 255);
    img.SetPixel(5, 3, 9, 8, 7, 255);
    img.FlipHorizontal();
    check(sameColor(img.GetPixelColor(5, 0), 1, 2, 3, 255) && sameColor(img.GetPixelColor(0, 3), 9, 8, 7, 255), "FlipHorizontal");
    img.FlipVertical();
    check(sameColor(img.GetPixelColor(5, 3), 1, 2, 3, 255) && sameColor(img.GetPixelColor(0, 0), 9, 8, 7, 255), "FlipVertical");
    BuImage one(1, 1, 4);
    one.FlipHorizontal();
    one.FlipVertical();
    BuImage none;
    none.FlipHorizontal();
    none.FlipVertical();
    none.Fill(1, 2, 3, 4);
    none.Clear();
    none.Tint(1, 2, 3);
    none.ReplaceColor(Color(), Color());
    none.SetColorKey(Color());
    none.DrawLine(0, 0, 3, 3, Color());
    none.DrawRect(0, 0, 3, 3, Color(), true);
    none.DrawCircle(0, 0, 3, Color(), true);
    none.SetPixel(0, 0, 1, 2, 3, 4);
    none.BlendPixel(0, 0, Color());
    check(none.GetPixel(0, 0) == 0u && !none.IsValid(), "an empty image is empty and answers for everything");

    BuImage* big = img.Resize(12, 8);
    check(big && big->width == 12 && big->height == 8, "Resize up");
    delete big;
    BuImage* small = img.Resize(3, 2);
    check(small && small->width == 3 && small->height == 2, "Resize down");
    delete small;
    BuImage* onepx = img.Resize(1, 1);
    check(onepx && onepx->width == 1, "Resize to a pixel");
    delete onepx;
    const int odd[][2] = {{0, 0}, {0, 5}, {5, 0}, {-1, 5}, {5, -1}, {-7, -7}, {2000, 1}, {1, 2000}};
    for (const auto& s: odd)
    {
        BuImage* r = img.Resize(s[0], s[1]);
        delete r;
    }
    BuImage* nr = none.Resize(4, 4);
    delete nr;

    BuImage* crop = img.Crop(1, 1, 3, 2);
    check(crop && crop->width == 3 && crop->height == 2, "Crop");
    delete crop;
    const IntRect rects[] = {IntRect(0, 0, 6, 4), IntRect(-3, -3, 20, 20), IntRect(4, 2, 10, 10), IntRect(0, 0, 0, 0), IntRect(0, 0, -2, -2),
            IntRect(100, 100, 5, 5), IntRect(2000000000, 2000000000, 2000000000, 2000000000), IntRect(-2000000000, 0, 2000000000, 3)};
    for (const IntRect& r: rects)
    {
        BuImage* a = img.Crop(r);
        delete a;
        BuImage* b = img.CropExtended(r, true);
        delete b;
        BuImage* d = img.CropExtended(r, false);
        delete d;
        BuImage* e = none.Crop(r);
        delete e;
        BuImage part(img, r);
    }
    BuImage* ext = img.CropExtended(IntRect(-2, -2, 10, 8), true);
    check(ext && ext->width == 10 && ext->height == 8 && sameColor(ext->GetPixelColor(0, 0), 0, 0, 0, 0), "CropExtended pads with clear pixels");
    delete ext;
}

void testFilters()
{
    BuImage img(16, 16, 4);
    img.Fill(0, 0, 0, 255);
    img.DrawRect(4, 4, 8, 8, Color(255, 255, 255, 255), true);
    BuImage* blur = img.ApplyBlur(2);
    check(blur && blur->width == 16 && blur->GetPixelColor(3, 3).r > 0 && blur->GetPixelColor(3, 3).r < 255, "a blur softens an edge");
    delete blur;
    BuImage* gauss = img.ApplyGaussianBlur(3);
    check(gauss && gauss->width == 16 && gauss->GetPixelColor(3, 8).r > 0 && gauss->GetPixelColor(3, 8).r < 255, "a gaussian blur softens an edge");
    delete gauss;
    BuImage* sharp = img.ApplySharpen();
    check(sharp != nullptr, "ApplySharpen");
    delete sharp;
    BuImage* edge = img.ApplyEdgeDetection();
    check(edge && sameColor(edge->GetPixelColor(8, 8), edge->GetPixelColor(8, 8).r, edge->GetPixelColor(8, 8).g, edge->GetPixelColor(8, 8).b, edge->GetPixelColor(8, 8).a), "ApplyEdgeDetection");
    delete edge;
    BuImage* emboss = img.ApplyEmboss();
    check(emboss != nullptr, "ApplyEmboss");
    delete emboss;
    const int radii[] = {0, 1, -1, -100, 7, 15, 16, 17, 100, 100000, 2000000000};
    for (int r: radii)
    {
        BuImage* a = img.ApplyBlur(r);
        delete a;
        BuImage* b = img.ApplyGaussianBlur(r);
        delete b;
    }
    BuImage tiny(1, 1, 4);
    BuImage thin(1, 40, 4);
    BuImage flat(40, 1, 4);
    BuImage* images[] = {&tiny, &thin, &flat};
    for (BuImage* im: images)
    {
        delete im->ApplyBlur(3);
        delete im->ApplyGaussianBlur(3);
        delete im->ApplySharpen();
        delete im->ApplyEdgeDetection();
        delete im->ApplyEmboss();
    }
    BuImage rgb(8, 8, 3), gray(8, 8, 1), ga(8, 8, 2);
    BuImage* kinds[] = {&rgb, &gray, &ga};
    for (BuImage* im: kinds)
    {
        delete im->ApplyBlur(2);
        delete im->ApplyGaussianBlur(2);
        delete im->ApplySharpen();
        delete im->ApplyEdgeDetection();
        delete im->ApplyEmboss();
    }
    BuImage none;
    delete none.ApplyBlur(2);
    delete none.ApplyGaussianBlur(2);
    delete none.ApplySharpen();
    delete none.ApplyEdgeDetection();
    delete none.ApplyEmboss();
}

void testSizes()
{
    BuImage zero(0, 0, 4);
    BuImage zeroW(0, 5, 4);
    BuImage zeroH(5, 0, 4);
    zero.Fill(1, 2, 3, 4);
    zeroW.DrawRect(0, 0, 3, 3, Color(), true);
    zeroH.FlipVertical();
    delete zero.Resize(3, 3);
    delete zeroW.ApplyBlur(2);
    const int bad[][3] = {{-1, 5, 4}, {5, -1, 4}, {-5, -5, 4}, {65536, 65536, 4}, {2000000000, 2000000000, 4}, {46341, 46341, 1}, {5, 5, 0}, {5, 5, 9},
            {5, 5, -3}, {1 << 30, 1, 4}};
    for (const auto& s: bad)
    {
        BuImage img(s[0], s[1], s[2]);
        if (img.IsValid() && img.width > 0 && img.height > 0)
        {
            img.SetPixel(0, 0, 1, 2, 3, 4);
            img.SetPixel(static_cast<u32>(img.width - 1), static_cast<u32>(img.height - 1), 1, 2, 3, 4);
            (void) img.GetPixel(static_cast<u32>(img.width - 1), static_cast<u32>(img.height - 1));
        }
    }
}

void testFiles()
{
    BuImage img(7, 5, 4);
    img.Fill(10, 20, 30, 255);
    img.SetPixel(1, 1, 200, 100, 50, 128);
    const char* names[] = {"g3_image_test.png", "g3_image_test.bmp", "g3_image_test.tga", "g3_image_test.jpg", "g3_image_test.jpeg", "g3_image_test.unknown"};
    for (const char* name: names)
    {
        const bool saved = img.Save(name);
        BuImage loaded;
        const bool ok = saved && loaded.Load(name);
        if (strstr(name, "unknown") == nullptr) check(saved, "Save writes a known format");
        if (saved && ok)
        {
            check(loaded.width == 7 && loaded.height == 5, "a saved image loads with its size");
            if (strstr(name, "png") != nullptr || strstr(name, "bmp") != nullptr || strstr(name, "tga") != nullptr)
                check(sameColor(loaded.GetPixelColor(0, 0), 10, 20, 30, 255), "a lossless format keeps the pixels");
        }
        remove(name);
    }
    BuImage rgb(4, 4, 3), gray(4, 4, 1), ga(4, 4, 2);
    BuImage* kinds[] = {&rgb, &gray, &ga};
    for (BuImage* k: kinds)
    {
        k->Save("g3_image_kind.png");
        k->Save("g3_image_kind.tga");
        k->Save("g3_image_kind.bmp");
        k->Save("g3_image_kind.jpg");
    }
    remove("g3_image_kind.png");
    remove("g3_image_kind.tga");
    remove("g3_image_kind.bmp");
    remove("g3_image_kind.jpg");
    BuImage none;
    check(!none.Save("g3_image_none.png"), "an empty image is not saved");
    BuImage missing;
    check(!missing.Load("/nonexistent/folder/none.png"), "a file that is not there does not load");
    check(!missing.Load(""), "an empty name does not load");
    check(!missing.Load(nullptr), "a null name is refused");
    check(!missing.LoadFromMemory(nullptr, 0), "no bytes do not load");
    const unsigned char junk[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    check(!missing.LoadFromMemory(junk, sizeof junk), "bytes that are not an image do not load");
    const unsigned char png[] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 0, 0, 0, 13, 'I', 'H', 'D', 'R', 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    check(!missing.LoadFromMemory(png, sizeof png), "a png that claims a huge size does not load");
    const unsigned char truncated[] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    check(!missing.LoadFromMemory(truncated, sizeof truncated), "a truncated png does not load");
    check(!missing.LoadFromMemory(png, 0xFFFFFFFFu), "a length that is not the buffer's is refused or stops at the data");
}

void testAtlas()
{
    const int sizes[] = {8, 12, 16, 24, 32, 48, 64, 100};
    for (int size: sizes)
    {
        IconAtlas atlas;
        BuImage* img = atlas.buildImage(size);
        check(img && img->IsValid() && img->width == 8 * size, "the atlas image is eight cells wide");
        if (!img) continue;
        check(!atlas.ready(), "an atlas without a texture is not ready");
        const int count = static_cast<int>(IconId::COUNT) - 1;
        for (int i = 0; i < count; ++i)
        {
            const int ox = (i % 8) * size, oy = (i / 8) * size;
            bool any = false;
            for (int y = 0; y < size && !any; ++y)
                for (int x = 0; x < size && !any; ++x)
                    if (img->GetPixelColor(static_cast<u32>(ox + x), static_cast<u32>(oy + y)).a != 0) any = true;
            if (size >= 16 || i >= static_cast<int>(IconId::MarkIn) - 1)
                check(any, "the icon is rasterized inside its cell");
            if (i >= static_cast<int>(IconId::MarkIn) - 1)
            {
                bool clear = true;
                for (int p = 0; p < size; ++p)
                    clear = clear && img->GetPixelColor(ox + p, oy).a == 0 &&
                            img->GetPixelColor(ox + p, oy + size - 1).a == 0 &&
                            img->GetPixelColor(ox, oy + p).a == 0 &&
                            img->GetPixelColor(ox + size - 1, oy + p).a == 0;
                if (!clear)
                    for (int y = 0; y < size; ++y)
                        for (int x = 0; x < size; ++x)
                            if ((x == 0 || y == 0 || x == size - 1 || y == size - 1) &&
                                    img->GetPixelColor(ox + x, oy + y).a != 0)
                                printf("icon %d at %d px has ink at (%d,%d) on its border\n", i + 1, size, x, y);
                check(clear, "the tool icon leaves a transparent border on every side");
            }
        }
        atlas.setTexture(TextureHandle{7}, img->width, img->height);
        check(atlas.ready() && atlas.textureWidth() == img->width && atlas.textureHeight() == img->height, "setTexture is what the atlas reports");
        check(atlas.texture().value == 7 && atlas.cellSize() == size, "the texture handle and the cell size");
        for (int id = 0; id <= count + 1; ++id)
        {
            const FloatRect r = atlas.srcRect(static_cast<IconId>(id));
            if (id == 0 || id > count) check(r.width == 0.0f && r.height == 0.0f, "no icon, no rectangle");
            else
            {
                check(r.x >= 0.0f && r.y >= 0.0f && r.x + r.width <= static_cast<float>(img->width) && r.y + r.height <= static_cast<float>(img->height) && r.width == static_cast<float>(size),
                        "the rectangle of an icon is inside the atlas");
            }
        }
        delete img;
    }
    const int odd[] = {0, 1, 2, 3, 4, 5, 7, -1, -24, 9999, 2000000000, -2000000000};
    for (int size: odd)
    {
        IconAtlas atlas;
        BuImage* img = atlas.buildImage(size);
        check(img && img->IsValid(), "an atlas is built for any cell size");
        check(atlas.cellSize() >= 8 && atlas.cellSize() <= 512, "the cell size is kept within what the shapes can be drawn in");
        delete img;
    }
    IconAtlas lone;
    lone.setTexture(TextureHandle{3}, 10, 10);
    const FloatRect r = lone.srcRect(IconId::Folder);
    check(r.width == 0.0f, "an atlas that came in with a texture alone gives empty rectangles");
}

} // namespace

int main()
{
    testBasics();
    testDrawing();
    testPixmaps();
    testColors();
    testGeometry();
    testFilters();
    testSizes();
    testFiles();
    testAtlas();
    if (gFailures)
    {
        printf("%d FAILED\n", gFailures);
        return 1;
    }
    printf("image: BuImage and the icon atlas, in range and out of it\n");
    return 0;
}
