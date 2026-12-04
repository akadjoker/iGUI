#include "FontColor.hpp"

#include <math.h>
#include <string.h>

#include "stb_image.h"

namespace ig
{
namespace retained
{
namespace fontcolor
{

namespace
{

// Bounds-checked big-endian reads: a font file is data from outside, a table offset that points past its end reads 0.
struct Reader
{
    const unsigned char* data;
    size_t size;

    bool has(size_t offset, size_t count) const
    {
        return offset <= size && count <= size - offset;
    }
    uint32_t u8(size_t o) const
    {
        return has(o, 1) ? data[o] : 0u;
    }
    int s8(size_t o) const
    {
        return has(o, 1) ? static_cast<int>(static_cast<signed char>(data[o])) : 0;
    }
    uint32_t u16(size_t o) const
    {
        return has(o, 2) ? (static_cast<uint32_t>(data[o]) << 8 | data[o + 1]) : 0u;
    }
    int s16(size_t o) const
    {
        return static_cast<int>(static_cast<int16_t>(u16(o)));
    }
    uint32_t u32(size_t o) const
    {
        return has(o, 4) ? (static_cast<uint32_t>(data[o]) << 24 | static_cast<uint32_t>(data[o + 1]) << 16 |
                                   static_cast<uint32_t>(data[o + 2]) << 8 | data[o + 3])
                         : 0u;
    }
};

uint32_t findTable(const Reader& r, uint32_t fontOffset, const char* tag)
{
    const uint32_t count = r.u16(fontOffset + 4);
    for (uint32_t i = 0; i < count; ++i)
    {
        const size_t record = fontOffset + 12u + 16u * i;
        if (!r.has(record, 16)) return 0;
        if (memcmp(r.data + record, tag, 4) == 0)
        {
            const uint32_t offset = r.u32(record + 8);
            const uint32_t length = r.u32(record + 12);
            return r.has(offset, length) ? offset : 0;
        }
    }
    return 0;
}

// The character map stb can read, best first: a full Unicode one (format 12), then the BMP one (format 4).
uint32_t pickCharacterMap(const Reader& r, uint32_t cmap)
{
    const uint32_t count = r.u16(cmap + 2);
    uint32_t best = 0;
    int bestRank = 0;
    for (uint32_t i = 0; i < count; ++i)
    {
        const size_t record = cmap + 4u + 8u * i;
        const uint32_t platform = r.u16(record);
        const uint32_t encoding = r.u16(record + 2);
        const uint32_t subtable = cmap + r.u32(record + 4);
        const uint32_t format = r.u16(subtable);
        const bool unicode = platform == 0 || (platform == 3 && (encoding == 1 || encoding == 10));
        if (!unicode) continue;
        const int rank = format == 12 ? 2 : format == 4 ? 1 : 0;
        if (rank > bestRank)
        {
            bestRank = rank;
            best = subtable;
        }
    }
    return best;
}

bool readableMapFormat(uint32_t format)
{
    return format == 0 || format == 4 || format == 6 || format == 12 || format == 13;
}

// RGBA (straight alpha) resized to width x height: an area average when it shrinks (the emoji strikes are 109 to
// 160 pixels and a line of text is 12 to 30), bilinear when it grows. Done on premultiplied values so that the
// transparent pixels around the picture do not darken its edge.
void resample(const unsigned char* src, int sw, int sh, unsigned char* dst, int dw, int dh)
{
    ct::Vector<float> pre(static_cast<size_t>(sw) * static_cast<size_t>(sh) * 4u);
    for (size_t i = 0; i < static_cast<size_t>(sw) * static_cast<size_t>(sh); ++i)
    {
        const float a = static_cast<float>(src[i * 4u + 3u]) / 255.0f;
        pre[i * 4u + 0u] = static_cast<float>(src[i * 4u + 0u]) * a;
        pre[i * 4u + 1u] = static_cast<float>(src[i * 4u + 1u]) * a;
        pre[i * 4u + 2u] = static_cast<float>(src[i * 4u + 2u]) * a;
        pre[i * 4u + 3u] = static_cast<float>(src[i * 4u + 3u]);
    }
    const float fx = static_cast<float>(sw) / static_cast<float>(dw);
    const float fy = static_cast<float>(sh) / static_cast<float>(dh);
    for (int y = 0; y < dh; ++y)
        for (int x = 0; x < dw; ++x)
        {
            float acc[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
            float total = 0.0f;
            if (fx > 1.0f || fy > 1.0f)
            {
                const float sx0 = static_cast<float>(x) * fx, sx1 = sx0 + fx;
                const float sy0 = static_cast<float>(y) * fy, sy1 = sy0 + fy;
                for (int sy = static_cast<int>(sy0); sy < sh && static_cast<float>(sy) < sy1; ++sy)
                {
                    const float wy = fminf(sy1, static_cast<float>(sy + 1)) - fmaxf(sy0, static_cast<float>(sy));
                    if (wy <= 0.0f) continue;
                    for (int sx = static_cast<int>(sx0); sx < sw && static_cast<float>(sx) < sx1; ++sx)
                    {
                        const float wx = fminf(sx1, static_cast<float>(sx + 1)) - fmaxf(sx0, static_cast<float>(sx));
                        if (wx <= 0.0f) continue;
                        const float w = wx * wy;
                        const float* p = &pre[(static_cast<size_t>(sy) * static_cast<size_t>(sw) + static_cast<size_t>(sx)) * 4u];
                        for (int c = 0; c < 4; ++c) acc[c] += p[c] * w;
                        total += w;
                    }
                }
            }
            else
            {
                const float sx = fmaxf(0.0f, (static_cast<float>(x) + 0.5f) * fx - 0.5f);
                const float sy = fmaxf(0.0f, (static_cast<float>(y) + 0.5f) * fy - 0.5f);
                const int x0 = static_cast<int>(sx), y0 = static_cast<int>(sy);
                const int x1 = x0 + 1 < sw ? x0 + 1 : x0, y1 = y0 + 1 < sh ? y0 + 1 : y0;
                const float tx = sx - static_cast<float>(x0), ty = sy - static_cast<float>(y0);
                const int xs[2] = { x0, x1 }, ys[2] = { y0, y1 };
                const float wxs[2] = { 1.0f - tx, tx }, wys[2] = { 1.0f - ty, ty };
                for (int j = 0; j < 2; ++j)
                    for (int i = 0; i < 2; ++i)
                    {
                        const float w = wxs[i] * wys[j];
                        const float* p = &pre[(static_cast<size_t>(ys[j]) * static_cast<size_t>(sw) + static_cast<size_t>(xs[i])) * 4u];
                        for (int c = 0; c < 4; ++c) acc[c] += p[c] * w;
                        total += w;
                    }
            }
            unsigned char* out = dst + (static_cast<size_t>(y) * static_cast<size_t>(dw) + static_cast<size_t>(x)) * 4u;
            if (total <= 0.0f || acc[3] <= 0.0f)
            {
                out[0] = out[1] = out[2] = out[3] = 0;
                continue;
            }
            const float alpha = acc[3] / total;
            for (int c = 0; c < 3; ++c)
            {
                const float v = acc[c] / total * 255.0f / alpha;
                out[c] = static_cast<unsigned char>(v >= 255.0f ? 255.0f : v + 0.5f);
            }
            out[3] = static_cast<unsigned char>(alpha >= 255.0f ? 255.0f : alpha + 0.5f);
        }
}

// A PNG of a strike made `ppem` pixels per em, placed with its top-left corner at (left, top) strike pixels from
// the pen (y down), scaled to the size asked for.
bool placePng(const Reader& r, size_t offset, size_t length, float factor, float left, float top, float advance,
        Bitmap& out)
{
    if (!length || !r.has(offset, length) || length > 0x7fffffffu) return false;
    int w = 0, h = 0, channels = 0;
    unsigned char* pixels = stbi_load_from_memory(r.data + offset, static_cast<int>(length), &w, &h, &channels, 4);
    if (!pixels) return false;
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096)
    {
        stbi_image_free(pixels);
        return false;
    }
    const float x0 = left * factor, y0 = top * factor;
    out.x0 = static_cast<int>(floorf(x0 + 0.5f));
    out.y0 = static_cast<int>(floorf(y0 + 0.5f));
    out.width = static_cast<int>(floorf(static_cast<float>(w) * factor + 0.5f));
    out.height = static_cast<int>(floorf(static_cast<float>(h) * factor + 0.5f));
    if (out.width < 1) out.width = 1;
    if (out.height < 1) out.height = 1;
    out.advance = advance;
    out.rgba.resize(static_cast<size_t>(out.width) * static_cast<size_t>(out.height) * 4u);
    resample(pixels, w, h, out.rgba.data(), out.width, out.height);
    stbi_image_free(pixels);
    return true;
}

bool renderCbdt(const Reader& r, const stbtt_fontinfo& info, const Tables& t, int glyph, float scale, Bitmap& out)
{
    const uint32_t cblc = t.cblc;
    const uint32_t sizes = r.u32(cblc + 4);
    const float wanted = scale * static_cast<float>(t.unitsPerEm);
    size_t strike = 0;
    uint32_t strikePpem = 0;
    for (uint32_t i = 0; i < sizes && i < 256; ++i)
    {
        const size_t record = cblc + 8u + 48u * i;
        if (!r.has(record, 48)) break;
        const uint32_t start = r.u16(record + 40), end = r.u16(record + 42);
        if (static_cast<uint32_t>(glyph) < start || static_cast<uint32_t>(glyph) > end) continue;
        const uint32_t ppem = r.u8(record + 45);
        if (!ppem) continue;
        const bool better = !strike || (strikePpem < wanted ? ppem > strikePpem : (ppem >= wanted && ppem < strikePpem));
        if (better)
        {
            strike = record;
            strikePpem = ppem;
        }
    }
    if (!strike) return false;
    const uint32_t arrayOffset = cblc + r.u32(strike);
    const uint32_t subtables = r.u32(strike + 8);
    for (uint32_t i = 0; i < subtables && i < 65536; ++i)
    {
        const size_t entry = arrayOffset + 8u * i;
        if (!r.has(entry, 8)) return false;
        const uint32_t first = r.u16(entry), last = r.u16(entry + 2);
        if (static_cast<uint32_t>(glyph) < first || static_cast<uint32_t>(glyph) > last) continue;
        const size_t sub = arrayOffset + r.u32(entry + 4);
        const uint32_t indexFormat = r.u16(sub), imageFormat = r.u16(sub + 2);
        const size_t imageData = t.cbdt + r.u32(sub + 4);
        const uint32_t index = static_cast<uint32_t>(glyph) - first;
        size_t start = 0, length = 0, bigMetrics = 0;
        if (indexFormat == 1 || indexFormat == 3)
        {
            const size_t a = indexFormat == 1 ? r.u32(sub + 8 + 4u * index) : r.u16(sub + 8 + 2u * index);
            const size_t b = indexFormat == 1 ? r.u32(sub + 8 + 4u * (index + 1)) : r.u16(sub + 8 + 2u * (index + 1));
            if (b <= a) return false;
            start = imageData + a;
            length = b - a;
        }
        else if (indexFormat == 2)
        {
            const uint32_t imageSize = r.u32(sub + 8);
            bigMetrics = sub + 12;
            start = imageData + static_cast<size_t>(imageSize) * index;
            length = imageSize;
        }
        else if (indexFormat == 4 || indexFormat == 5)
        {
            const bool four = indexFormat == 4;
            const uint32_t count = r.u32(four ? sub + 8 : sub + 20);
            bool found = false;
            for (uint32_t k = 0; k < count && k < 65536 && !found; ++k)
            {
                if (four)
                {
                    const size_t pair = sub + 12 + 4u * k;
                    if (r.u16(pair) != static_cast<uint32_t>(glyph)) continue;
                    const uint32_t a = r.u16(pair + 2), b = r.u16(pair + 6);
                    if (b <= a) return false;
                    start = imageData + a;
                    length = b - a;
                    found = true;
                }
                else if (r.u16(sub + 24 + 2u * k) == static_cast<uint32_t>(glyph))
                {
                    const uint32_t imageSize = r.u32(sub + 8);
                    bigMetrics = sub + 12;
                    start = imageData + static_cast<size_t>(imageSize) * k;
                    length = imageSize;
                    found = true;
                }
            }
            if (!found) return false;
        }
        else
            return false;
        if (!r.has(start, length)) return false;

        int width = 0, height = 0, bearingX = 0, bearingY = 0, advance = 0;
        size_t png = 0, pngLength = 0;
        if (imageFormat == 17 && length >= 9)
        {
            height = static_cast<int>(r.u8(start));
            width = static_cast<int>(r.u8(start + 1));
            bearingX = r.s8(start + 2);
            bearingY = r.s8(start + 3);
            advance = static_cast<int>(r.u8(start + 4));
            pngLength = r.u32(start + 5);
            png = start + 9;
        }
        else if (imageFormat == 18 && length >= 12)
        {
            bigMetrics = start;
            pngLength = r.u32(start + 8);
            png = start + 12;
        }
        else if (imageFormat == 19 && length >= 4 && bigMetrics)
        {
            pngLength = r.u32(start);
            png = start + 4;
        }
        else
            return false;
        if (bigMetrics)
        {
            height = static_cast<int>(r.u8(bigMetrics));
            width = static_cast<int>(r.u8(bigMetrics + 1));
            bearingX = r.s8(bigMetrics + 2);
            bearingY = r.s8(bigMetrics + 3);
            advance = static_cast<int>(r.u8(bigMetrics + 4));
        }
        (void) width;
        (void) height;
        if (pngLength > length) return false;
        const float factor = wanted / static_cast<float>(strikePpem);
        int hAdvance = 0, lsb = 0;
        stbtt_GetGlyphHMetrics(&info, glyph, &hAdvance, &lsb);
        const float pen = hAdvance > 0 ? static_cast<float>(hAdvance) * scale : static_cast<float>(advance) * factor;
        return placePng(r, png, pngLength, factor, static_cast<float>(bearingX), -static_cast<float>(bearingY), pen, out);
    }
    return false;
}

bool renderSbix(const Reader& r, const stbtt_fontinfo& info, const Tables& t, int glyph, float scale, Bitmap& out)
{
    const uint32_t strikes = r.u32(t.sbix + 4);
    const float wanted = scale * static_cast<float>(t.unitsPerEm);
    uint32_t strike = 0, strikePpem = 0;
    for (uint32_t i = 0; i < strikes && i < 256; ++i)
    {
        const uint32_t offset = t.sbix + r.u32(t.sbix + 8 + 4u * i);
        const uint32_t ppem = r.u16(offset);
        if (!ppem) continue;
        const bool better = !strike || (strikePpem < wanted ? ppem > strikePpem : (ppem >= wanted && ppem < strikePpem));
        if (better)
        {
            strike = offset;
            strikePpem = ppem;
        }
    }
    if (!strike || glyph < 0 || glyph >= t.numGlyphs) return false;
    for (int hops = 0; hops < 4; ++hops)
    {
        const uint32_t a = r.u32(strike + 4 + 4u * static_cast<uint32_t>(glyph));
        const uint32_t b = r.u32(strike + 4 + 4u * (static_cast<uint32_t>(glyph) + 1));
        if (b <= a || b - a < 8) return false;
        const size_t data = static_cast<size_t>(strike) + a;
        if (!r.has(data, b - a)) return false;
        const int originX = r.s16(data), originY = r.s16(data + 2);
        if (memcmp(r.data + data + 4, "dupe", 4) == 0)
        {
            glyph = static_cast<int>(r.u16(data + 8));
            if (glyph >= t.numGlyphs) return false;
            continue;
        }
        if (memcmp(r.data + data + 4, "png ", 4) != 0) return false;
        int w = 0, h = 0, channels = 0;
        if (!stbi_info_from_memory(r.data + data + 8, static_cast<int>(b - a - 8), &w, &h, &channels)) return false;
        const float factor = wanted / static_cast<float>(strikePpem);
        int hAdvance = 0, lsb = 0;
        stbtt_GetGlyphHMetrics(&info, glyph, &hAdvance, &lsb);
        return placePng(r, data + 8, b - a - 8, factor, static_cast<float>(originX),
                -static_cast<float>(originY + h), static_cast<float>(hAdvance) * scale, out);
    }
    return false;
}

bool renderColr(const Reader& r, const stbtt_fontinfo& info, const Tables& t, int glyph, float scale, Bitmap& out)
{
    if (t.bitmapOnly) return false;
    const uint32_t bases = r.u16(t.colr + 2);
    const uint32_t baseOffset = t.colr + r.u32(t.colr + 4);
    const uint32_t layerOffset = t.colr + r.u32(t.colr + 8);
    const uint32_t layerCount = r.u16(t.colr + 12);
    uint32_t lo = 0, hi = bases, firstLayer = 0, layers = 0;
    while (lo < hi)
    {
        const uint32_t mid = (lo + hi) / 2;
        const size_t record = baseOffset + 6u * mid;
        const uint32_t g = r.u16(record);
        if (g == static_cast<uint32_t>(glyph))
        {
            firstLayer = r.u16(record + 2);
            layers = r.u16(record + 4);
            break;
        }
        if (g < static_cast<uint32_t>(glyph))
            lo = mid + 1;
        else
            hi = mid;
    }
    if (!layers || firstLayer + layers > layerCount) return false;
    const uint32_t paletteEntries = r.u16(t.cpal + 2);
    const uint32_t colorRecords = t.cpal + r.u32(t.cpal + 8);
    const uint32_t paletteStart = r.u16(t.cpal + 12);

    int x0 = 0x7fffffff, y0 = 0x7fffffff, x1 = -0x7fffffff, y1 = -0x7fffffff;
    for (uint32_t i = 0; i < layers; ++i)
    {
        const int layerGlyph = static_cast<int>(r.u16(layerOffset + 4u * (firstLayer + i)));
        int a = 0, b = 0, c = 0, d = 0;
        stbtt_GetGlyphBitmapBox(&info, layerGlyph, scale, scale, &a, &b, &c, &d);
        if (c <= a || d <= b) continue;
        if (a < x0) x0 = a;
        if (b < y0) y0 = b;
        if (c > x1) x1 = c;
        if (d > y1) y1 = d;
    }
    int hAdvance = 0, lsb = 0;
    stbtt_GetGlyphHMetrics(&info, glyph, &hAdvance, &lsb);
    out.advance = static_cast<float>(hAdvance) * scale;
    if (x1 <= x0 || y1 <= y0)
    {
        out.width = out.height = 0;
        return true;
    }
    if (x1 - x0 > 1024 || y1 - y0 > 1024) return false;
    out.x0 = x0;
    out.y0 = y0;
    out.width = x1 - x0;
    out.height = y1 - y0;
    const size_t pixels = static_cast<size_t>(out.width) * static_cast<size_t>(out.height);
    ct::Vector<float> canvas(pixels * 4u, 0.0f);
    ct::Vector<unsigned char> coverage;
    for (uint32_t i = 0; i < layers; ++i)
    {
        const size_t layer = layerOffset + 4u * (firstLayer + i);
        const int layerGlyph = static_cast<int>(r.u16(layer));
        const uint32_t paletteIndex = r.u16(layer + 2);
        float rgb[3] = { 1.0f, 1.0f, 1.0f };
        float alpha = 1.0f;
        if (paletteIndex != 0xFFFFu && paletteIndex < paletteEntries)
        {
            const size_t color = colorRecords + 4u * (paletteStart + paletteIndex);
            rgb[2] = static_cast<float>(r.u8(color)) / 255.0f;
            rgb[1] = static_cast<float>(r.u8(color + 1)) / 255.0f;
            rgb[0] = static_cast<float>(r.u8(color + 2)) / 255.0f;
            alpha = static_cast<float>(r.u8(color + 3)) / 255.0f;
        }
        int a = 0, b = 0, c = 0, d = 0;
        stbtt_GetGlyphBitmapBox(&info, layerGlyph, scale, scale, &a, &b, &c, &d);
        const int lw = c - a, lh = d - b;
        if (lw <= 0 || lh <= 0) continue;
        coverage.assign(static_cast<size_t>(lw) * static_cast<size_t>(lh), 0);
        stbtt_MakeGlyphBitmap(&info, coverage.data(), lw, lh, lw, scale, scale, layerGlyph);
        for (int y = 0; y < lh; ++y)
            for (int x = 0; x < lw; ++x)
            {
                const float s = static_cast<float>(coverage[static_cast<size_t>(y) * static_cast<size_t>(lw) + static_cast<size_t>(x)]) / 255.0f * alpha;
                if (s <= 0.0f) continue;
                float* p = &canvas[(static_cast<size_t>(y + b - y0) * static_cast<size_t>(out.width) + static_cast<size_t>(x + a - x0)) * 4u];
                for (int k = 0; k < 3; ++k) p[k] = rgb[k] * s + p[k] * (1.0f - s);
                p[3] = s + p[3] * (1.0f - s);
            }
    }
    out.rgba.resize(pixels * 4u);
    for (size_t i = 0; i < pixels; ++i)
    {
        const float a = canvas[i * 4u + 3u];
        unsigned char* px = &out.rgba[i * 4u];
        if (a <= 0.0f)
        {
            px[0] = px[1] = px[2] = px[3] = 0;
            continue;
        }
        for (int k = 0; k < 3; ++k)
        {
            const float v = canvas[i * 4u + static_cast<size_t>(k)] / a * 255.0f;
            px[k] = static_cast<unsigned char>(v >= 255.0f ? 255.0f : v + 0.5f);
        }
        px[3] = static_cast<unsigned char>(a >= 1.0f ? 255.0f : a * 255.0f + 0.5f);
    }
    return true;
}

} // namespace

bool openFace(const unsigned char* data, size_t size, int fontOffset, stbtt_fontinfo& info, Tables& tables)
{
    tables = Tables();
    if (!data || fontOffset < 0) return false;
    const Reader r{ data, size };
    const uint32_t start = static_cast<uint32_t>(fontOffset);
    if (!r.has(start, 12)) return false;
    tables.size = size;
    tables.cblc = findTable(r, start, "CBLC");
    tables.cbdt = findTable(r, start, "CBDT");
    tables.sbix = findTable(r, start, "sbix");
    tables.colr = findTable(r, start, "COLR");
    tables.cpal = findTable(r, start, "CPAL");
    const uint32_t head = findTable(r, start, "head");
    const uint32_t maxp = findTable(r, start, "maxp");
    const uint32_t cmap = findTable(r, start, "cmap");
    tables.unitsPerEm = static_cast<int>(r.u16(head + 18));
    tables.numGlyphs = maxp ? static_cast<int>(r.u16(maxp + 4)) : 0;

    if (stbtt_InitFont(&info, data, fontOffset))
    {
        if (!readableMapFormat(r.u16(static_cast<size_t>(info.index_map))))
        {
            const uint32_t better = pickCharacterMap(r, cmap);
            if (!better) return false;
            info.index_map = static_cast<int>(better);
        }
        return tables.unitsPerEm > 0;
    }

    if (!((tables.cblc && tables.cbdt) || tables.sbix)) return false;
    const uint32_t hhea = findTable(r, start, "hhea");
    const uint32_t hmtx = findTable(r, start, "hmtx");
    const uint32_t map = cmap ? pickCharacterMap(r, cmap) : 0;
    if (!head || !hhea || !hmtx || !map || !tables.numGlyphs || tables.unitsPerEm <= 0) return false;
    memset(&info, 0, sizeof(info));
    info.data = const_cast<unsigned char*>(data);
    info.fontstart = fontOffset;
    info.numGlyphs = tables.numGlyphs;
    info.head = static_cast<int>(head);
    info.hhea = static_cast<int>(hhea);
    info.hmtx = static_cast<int>(hmtx);
    info.svg = -1;
    info.index_map = static_cast<int>(map);
    info.indexToLocFormat = static_cast<int>(r.u16(head + 50));
    tables.bitmapOnly = true;
    return true;
}

bool render(const stbtt_fontinfo& info, const Tables& tables, int glyph, float scale, Bitmap& out)
{
    if (!tables.hasColor() || glyph <= 0 || !(scale > 0.0f)) return false;
    const Reader r{ info.data, tables.size };
    out = Bitmap();
    if (tables.cblc && tables.cbdt && renderCbdt(r, info, tables, glyph, scale, out)) return true;
    if (tables.sbix && renderSbix(r, info, tables, glyph, scale, out)) return true;
    if (tables.colr && tables.cpal && renderColr(r, info, tables, glyph, scale, out)) return true;
    return false;
}

} // namespace fontcolor
} // namespace retained
} // namespace ig
