#pragma once

#include <stddef.h>
#include <stdint.h>

#include <ct/vector.hpp>

#include "stb_truetype.h"

namespace ig
{
namespace retained
{
namespace fontcolor
{

// Where a face keeps its colour glyphs: CBLC/CBDT (Noto Color Emoji: PNG strikes), sbix (Apple Color Emoji: PNG
// strikes) or COLR/CPAL version 0 layers (Segoe UI Emoji, Twemoji). Offsets are from the start of the file, 0 when
// the table is absent.
struct Tables
{
    size_t size = 0;
    uint32_t cblc = 0;
    uint32_t cbdt = 0;
    uint32_t sbix = 0;
    uint32_t colr = 0;
    uint32_t cpal = 0;
    int numGlyphs = 0;
    int unitsPerEm = 0;
    // true when the face has no outlines at all (only bitmaps): stb's outline functions must not be called for it.
    bool bitmapOnly = false;

    bool hasColor() const
    {
        return (cblc && cbdt) || sbix || (colr && cpal);
    }
};

// stb_truetype's InitFont, plus what it lacks: a face with only bitmap glyphs (no glyf / CFF table, which InitFont
// refuses) is opened for its character map and metrics, and a character map stb picked but cannot read (format 14,
// the variation selectors, listed first by the emoji fonts) is replaced by a format 12 or 4 one.
bool openFace(const unsigned char* data, size_t size, int fontOffset, stbtt_fontinfo& info, Tables& tables);

// A colour glyph rasterised at `scale` (pixels per font unit): straight (not premultiplied) RGBA, its top-left
// corner at (x0, y0) from the pen on the baseline, y down, and its advance, all in device pixels.
struct Bitmap
{
    int width = 0;
    int height = 0;
    int x0 = 0;
    int y0 = 0;
    float advance = 0.0f;
    ct::Vector<unsigned char> rgba;
};

// False when the glyph has no colour form in the face (the caller draws its outline, if there is one).
bool render(const stbtt_fontinfo& info, const Tables& tables, int glyph, float scale, Bitmap& out);

} // namespace fontcolor
} // namespace retained
} // namespace ig
