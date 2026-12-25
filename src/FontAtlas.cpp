#include "igui/FontAtlas.hpp"

// Private to this file: the retained widgets build their own stb_truetype (third_party/stb/
// stb_impl.cpp), and a program that links both modules must not see two copies. With
// IGUI_STB_TARGET the host's stb is the one implementation of the program.
#ifndef IGUI_EXTERNAL_STB
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#endif
#include <stb_truetype.h>

namespace ig
{
namespace detail
{
extern const uint8_t DefaultFontData[];
extern const uint32_t DefaultFontDataSize;
} // namespace detail

namespace
{
// truncf without the call: a float past 2^23 has no fraction left to drop.
inline float wholePixel(float value)
{
    return value > -8388608.0f && value < 8388608.0f
                   ? static_cast<float>(static_cast<int32_t>(value))
                   : value;
}

inline DrawVertex* writeQuad(DrawVertex* out, float x0, float y0, float x1, float y1, float u0,
        float v0, float u1, float v1, Color color)
{
    out[0].position.x = x0;
    out[0].position.y = y0;
    out[0].uv.x = u0;
    out[0].uv.y = v0;
    out[0].color = color;
    out[1].position.x = x1;
    out[1].position.y = y0;
    out[1].uv.x = u1;
    out[1].uv.y = v0;
    out[1].color = color;
    out[2].position.x = x1;
    out[2].position.y = y1;
    out[2].uv.x = u1;
    out[2].uv.y = v1;
    out[2].color = color;
    out[3].position.x = x0;
    out[3].position.y = y1;
    out[3].uv.x = u0;
    out[3].uv.y = v1;
    out[3].color = color;
    return out + 4;
}

// The few glyphs that touch the edge of the clip.
DrawVertex* writeTrimmed(DrawVertex* out, const Rect& clip, float x0, float y0, float x1, float y1,
        const FontGlyph& glyph, Color color)
{
    DrawList::Quad quad = { x0, y0, x1, y1, glyph.u0, glyph.v0, glyph.u1, glyph.v1 };
    if (!DrawList::trimQuad(quad, clip)) return out;
    return writeQuad(out, quad.x0, quad.y0, quad.x1, quad.y1, quad.u0, quad.v0, quad.u1, quad.v1,
            color);
}

static const uint32_t ReplacementCodepoint = 63u;
static const uint16_t NoGlyph = 0xFFFFu;
// Not asked for yet, in a dynamic atlas.
static const uint16_t UnknownGlyph = 0xFFFEu;
static const uint32_t FirstArrowCodepoint = 0x2190u;
static const uint32_t LastArrowCodepoint = 0x2193u;

// Ranges esparsos: Latin-1, pontuação, símbolos, setas, matemática e formas.
// Evita reservar todos os codepoints entre U+0020 e U+27BF.
static const FontRange DefaultRanges[] = { FontRange(0x0020u, 0x00FFu), FontRange(0x2000u, 0x206Fu),
    FontRange(0x2100u, 0x214Fu), FontRange(0x2190u, 0x21FFu), FontRange(0x2200u, 0x22FFu),
    FontRange(0x2300u, 0x23FFu), FontRange(0x2500u, 0x257Fu), FontRange(0x2580u, 0x259Fu),
    FontRange(0x25A0u, 0x25FFu), FontRange(0x2600u, 0x26FFu), FontRange(0x2700u, 0x27BFu) };

bool rangeContains(Span<const FontRange> ranges, uint32_t codepoint)
{
    for (Span<const FontRange>::size_type i = 0u; i < ranges.size(); ++i)
        if (codepoint >= ranges[i].first && codepoint <= ranges[i].last) return true;
    return false;
}

void applyMerge(FontGlyph& glyph, const FontMerge& merge)
{
    glyph.offsetX += merge.offset.x;
    glyph.offsetY += merge.offset.y;
    if (glyph.advance >= merge.minimumAdvance) return;
    glyph.offsetX += (merge.minimumAdvance - glyph.advance) * 0.5f;
    glyph.advance = merge.minimumAdvance;
}
} // namespace

Span<const FontRange> defaultFontRanges()
{
    return Span<const FontRange>(DefaultRanges,
            static_cast<Span<const FontRange>::size_type>(
                    sizeof(DefaultRanges) / sizeof(DefaultRanges[0])));
}

bool decodeUtf8(StringView text, StringView::size_type& offset, uint32_t& codepoint)
{
    if (offset >= text.size()) return false;

    const uint8_t first = static_cast<uint8_t>(text[offset++]);
    if (first < 0x80u)
    {
        codepoint = first;
        return true;
    }

    uint32_t value = 0u;
    uint32_t trailing = 0u;
    uint32_t minimum = 0u;
    if (first >= 0xC2u && first <= 0xDFu)
    {
        value = first & 0x1Fu;
        trailing = 1u;
        minimum = 0x80u;
    }
    else if (first >= 0xE0u && first <= 0xEFu)
    {
        value = first & 0x0Fu;
        trailing = 2u;
        minimum = 0x800u;
    }
    else if (first >= 0xF0u && first <= 0xF4u)
    {
        value = first & 0x07u;
        trailing = 3u;
        minimum = 0x10000u;
    }
    else
    {
        codepoint = 0xFFFDu;
        return true;
    }

    if (offset + trailing > text.size())
    {
        codepoint = 0xFFFDu;
        return true;
    }
    for (uint32_t i = 0; i < trailing; ++i)
    {
        const uint8_t next = static_cast<uint8_t>(text[offset + i]);
        if ((next & 0xC0u) != 0x80u)
        {
            codepoint = 0xFFFDu;
            return true;
        }
        value = (value << 6u) | (next & 0x3Fu);
    }
    offset += trailing;
    if (value < minimum || value > 0x10FFFFu || (value >= 0xD800u && value <= 0xDFFFu))
    {
        codepoint = 0xFFFDu;
        return true;
    }
    codepoint = value;
    return true;
}

namespace
{
uint32_t bigEndian32(const uint8_t* bytes)
{
    return (static_cast<uint32_t>(bytes[0]) << 24) | (static_cast<uint32_t>(bytes[1]) << 16) |
           (static_cast<uint32_t>(bytes[2]) << 8) | static_cast<uint32_t>(bytes[3]);
}

// A tabela está no directório? Quem chama já confirmou que o directório e todos
// os pedaços que ele aponta cabem nos bytes entregues.
bool hasTable(const uint8_t* bytes, uint32_t tableCount, const char* tag)
{
    for (uint32_t i = 0u; i < tableCount; ++i)
    {
        const uint8_t* record = bytes + 12u + static_cast<uint32_t>(i) * 16u;
        if (record[0] == static_cast<uint8_t>(tag[0]) &&
                record[1] == static_cast<uint8_t>(tag[1]) &&
                record[2] == static_cast<uint8_t>(tag[2]) &&
                record[3] == static_cast<uint8_t>(tag[3]))
            return true;
    }
    return false;
}

// stb_truetype não valida o que lhe dão: um ficheiro que não seja uma fonte, ou
// uma fonte truncada, fá-lo ler fora do buffer (segfault garantido num ficheiro
// escolhido pelo utilizador). O construtor e o loadFont levam bytes da aplicação,
// por isso confirma-se primeiro que cabe uma tabela de offsets, que o tipo é
// conhecido, que todas as tabelas cabem no que foi entregue e que estão lá as que
// o stb vai usar sem as procurar outra vez (o cmap sobretudo: sem ele o
// FindGlyphIndex segue o lixo que encontrar como se fosse uma tabela de
// segmentos). Só depois é que o stb lhe toca.
bool looksLikeFont(Span<const uint8_t> data)
{
    if (data.size() < 12u) return false;
    const uint8_t* bytes = data.data();
    const uint32_t tag = bigEndian32(bytes);
    if (tag == 0x74746366u) // 'ttcf': uma colecção; o stb resolve o índice 0 sozinho
        return data.size() >= 12u;
    const bool knownFormat = tag == 0x00010000u || // TrueType
                             tag == 0x74727565u || // 'true'
                             tag == 0x4F54544Fu;   // 'OTTO' (CFF/OpenType)
    if (!knownFormat) return false;
    const uint32_t tableCount =
            (static_cast<uint32_t>(bytes[4]) << 8) | static_cast<uint32_t>(bytes[5]);
    const uint64_t directoryEnd = 12u + static_cast<uint64_t>(tableCount) * 16u;
    if (directoryEnd > data.size()) return false;
    for (uint32_t i = 0u; i < tableCount; ++i)
    {
        const uint8_t* record = bytes + 12u + static_cast<uint32_t>(i) * 16u;
        const uint64_t offset = bigEndian32(record + 8);
        const uint64_t length = bigEndian32(record + 12);
        if (offset + length > data.size()) return false;
    }
    // As tabelas que o stb lê sem as validar: o cmap é o índice dos codepoints,
    // o head/hhea dão-lhe as métricas e o contorno vem do glyf (TrueType) ou do
    // CFF (OpenType). Sem qualquer uma delas o stb não sabe que não sabe: segfault
    // ou métricas a dividir por zero.
    const bool cff = tag == 0x4F54544Fu;
    return hasTable(bytes, tableCount, "cmap") && hasTable(bytes, tableCount, "head") &&
           hasTable(bytes, tableCount, "hhea") &&
           hasTable(bytes, tableCount, cff ? "CFF " : "glyf");
}

Span<const uint8_t> embeddedFontData()
{
    return Span<const uint8_t>(detail::DefaultFontData, detail::DefaultFontDataSize);
}
} // namespace

FontAtlas::FontAtlas()
        : FontAtlas(defaultFontRanges(), 2048u, 1024u, 16.0f)
{
}

FontAtlas::FontAtlas(Span<const FontRange> ranges, uint32_t atlasWidth, uint32_t atlasHeight,
        float requestedBakedSize)
        : FontAtlas(embeddedFontData(), ranges, atlasWidth, atlasHeight, requestedBakedSize)
{
}

FontAtlas::FontAtlas(Span<const uint8_t> fontData, Span<const FontRange> requestedRanges,
        uint32_t atlasWidth, uint32_t atlasHeight, float requestedBakedSize)
        : pixels_(),
          faces_(),
          ranges_(requestedRanges),
          width_(atlasWidth),
          height_(atlasHeight),
          texture_(),
          valid_(false),
          requestedHeight_(atlasHeight)
{
    loadFont(fontData, requestedBakedSize, requestedRanges);
}

FontId FontAtlas::loadFont(Span<const uint8_t> fontData, float bakedSize,
        Span<const FontRange> requestedRanges)
{
    const float resolvedSize =
            bakedSize > 0.0f ? bakedSize : (faces_.empty() ? 16.0f : faces_[0].bakedSize);
    if (requestedRanges.empty()) requestedRanges = ranges_;
    if (requestedRanges.empty() || !looksLikeFont(fontData) || width_ == 0u || height_ == 0u ||
            resolvedSize <= 0.0f)
        return FontId(0u);
    Face face;
    Source source;
    source.data.assign(fontData.begin(), fontData.end());
    source.ranges.assign(requestedRanges.begin(), requestedRanges.end());
    face.sources.push_back(source);
    face.bakedSize = resolvedSize;
    faces_.push_back(face);
    // O empacotador do stb não guarda estado entre chamadas, por isso uma face nova
    // reconstrói o atlas inteiro a partir das bytes que cada face guardou.
    rebuild();
    if (faces_.back().glyphs.empty())
    {
        // Uma face que não deu glifos nenhuns não fica no atlas nem ocupa um id: o
        // que já lá estava tem de ficar como estava (as uvs das outras foram
        // calculadas sobre uma imagem que esta podia ter mexido).
        faces_.pop_back();
        if (faces_.empty()) valid_ = false;
        else
            rebuild();
        return FontId(0u);
    }
    return FontId(static_cast<uint32_t>(faces_.size()));
}

uint32_t FontAtlas::faceCount() const
{
    return static_cast<uint32_t>(faces_.size());
}

uint32_t FontAtlas::faceIndex(FontId font) const
{
    // O id 0 não é de face nenhuma (o loadFont só devolve ids a partir de 1): um
    // texto com esse id não se desenha, em vez de sair na primeira face.
    if (font.value == 0u) return 0xFFFFFFFFu;
    const uint32_t index = static_cast<uint32_t>(font.value - 1u);
    return index < faces_.size() ? index : 0xFFFFFFFFu;
}

float FontAtlas::bakedSize(FontId font) const
{
    const uint32_t index = faceIndex(font);
    return index == 0xFFFFFFFFu ? 0.0f : faces_[index].bakedSize;
}

float FontAtlas::lineHeight(FontId font) const
{
    const uint32_t index = faceIndex(font);
    return index == 0xFFFFFFFFu ? 0.0f : faces_[index].lineHeight;
}

float FontAtlas::ascent(FontId font) const
{
    const uint32_t index = faceIndex(font);
    return index == 0xFFFFFFFFu ? 0.0f : faces_[index].ascent;
}

void FontAtlas::buildOnce()
{
    pixels_.resize(static_cast<ct::Vector<uint8_t>::size_type>(width_) * height_, 0u);
    // The first row is opaque white. Solid UI geometry is drawn sampling that
    // texel with this atlas as its texture, so shapes and glyphs share one
    // texture and a backend can merge them into a single draw command (see
    // DrawList::setSolidStyle). The packer is then handed the bitmap one row in,
    // which is why every stored glyph row is offset by one.
    for (uint32_t x = 0u; x < width_; ++x) pixels_[x] = 255u;
    dropped_ = 0u;
    wantsRoom_ = false;
    shelves_.clear();

    stbtt_pack_context pack;
    if (!stbtt_PackBegin(&pack, pixels_.data() + width_, static_cast<int>(width_),
                static_cast<int>(height_ - 1u), 0, 1, nullptr))
        return;
    stbtt_PackSetOversampling(&pack, 1u, 1u);
    stbtt_PackSetSkipMissingCodepoints(&pack, 1);
    bool any = false;
    for (ct::Vector<Face>::size_type faceIndex = 0u; faceIndex < faces_.size(); ++faceIndex)
        any = packFace(faces_[faceIndex], pack) || any;
    stbtt_PackEnd(&pack);
    valid_ = any;
    // The glyphs baked later go below all of these.
    top_ = 1u;
    for (const Face& face: faces_)
        for (const FontGlyph& glyph: face.glyphs)
            if (static_cast<uint32_t>(glyph.y) + glyph.height > top_)
                top_ = static_cast<uint32_t>(glyph.y) + glyph.height;
    update_ = TextureUpdate();
    update_.whole = true;
}

void FontAtlas::rebuild()
{
    if (width_ == 0u || height_ == 0u || faces_.empty()) return;
    // Two rows minimum: the first is reserved as opaque white (see below).
    if (width_ < 2u || height_ < 2u) return;
    // requestCompact() may have left less than what was asked for.
    if (height_ < requestedHeight_) height_ = requestedHeight_;
    buildOnce();
    while (dropped_ != 0u && (density_ != 1.0f || dynamic_) && height_ < maximumHeight_)
    {
        height_ = height_ > maximumHeight_ / 2u ? maximumHeight_ : height_ * 2u;
        buildOnce();
    }
}

bool FontAtlas::packSource(Face& face, size_t sourceIndex, stbtt_pack_context& pack)
{
    const Source& source = face.sources[sourceIndex];
    // Os ranges desta face (os do atlas se ela não tiver nenhuns).
    const Span<const FontRange> requestedRanges =
            source.ranges.empty() && sourceIndex == 0u
                    ? ranges_
                    : Span<const FontRange>(source.ranges.data(), source.ranges.size());
    const float size = source.merge.size > 0.0f ? source.merge.size : face.bakedSize;
    if (source.data.empty() || requestedRanges.empty() || face.bakedSize <= 0.0f) return false;
    stbtt_fontinfo info;
    if (!stbtt_InitFont(&info, source.data.data(), 0)) return false;

    uint32_t glyphCount = 0u;
    ct::Vector<FontRange> accepted;
    // A font that joins a face brings only what the face does not have, one by one.
    ct::Vector<int> joining;
    if (sourceIndex == 0u)
    {
        accepted.reserve(requestedRanges.size());
        for (const FontRange& range: requestedRanges)
        {
            if (range.last < range.first) continue;
            const uint32_t count = range.last - range.first + 1u;
            if (count > 0x7FFFFFFFu - glyphCount) return false;
            glyphCount += count;
            accepted.push_back(range);
        }
    }
    else
    {
        ct::Vector<uint8_t> taken;
        uint32_t lowest = 0xFFFFFFFFu;
        uint32_t highest = 0u;
        for (const FontRange& range: requestedRanges)
        {
            if (range.last < range.first || range.first > 0x10FFFFu) continue;
            if (range.first < lowest) lowest = range.first;
            const uint32_t last = range.last > 0x10FFFFu ? 0x10FFFFu : range.last;
            if (last > highest) highest = last;
        }
        if (lowest > highest) return false;
        taken.assign(highest - lowest + 1u, 0u);
        for (const FontGlyph& glyph: face.glyphs)
            if (glyph.codepoint >= lowest && glyph.codepoint <= highest)
                taken[glyph.codepoint - lowest] = 1u;
        for (const FontRange& range: requestedRanges)
            for (uint32_t code = range.first; code <= range.last && code <= highest; ++code)
            {
                if (taken[code - lowest]) continue;
                taken[code - lowest] = 1u;
                if (stbtt_FindGlyphIndex(&info, static_cast<int>(code)))
                    joining.push_back(static_cast<int>(code));
            }
        glyphCount = static_cast<uint32_t>(joining.size());
        accepted.push_back(FontRange(0u, glyphCount - 1u));
    }
    if (glyphCount == 0u) return false;

    ct::Vector<stbtt_packedchar> packed(glyphCount);
    ct::Vector<stbtt_pack_range> ranges(accepted.size());
    uint32_t packedOffset = 0u;
    for (size_t i = 0u; i < accepted.size(); ++i)
    {
        const uint32_t count = accepted[i].last - accepted[i].first + 1u;
        ranges[i].font_size = size * density_;
        ranges[i].first_unicode_codepoint_in_range = static_cast<int>(accepted[i].first);
        ranges[i].array_of_unicode_codepoints = joining.empty() ? nullptr : joining.data();
        ranges[i].num_chars = static_cast<int>(count);
        ranges[i].chardata_for_range = packed.data() + packedOffset;
        packedOffset += count;
    }
    // O retorno também é zero quando um range contém um codepoint ausente.
    // Os restantes glifos continuam corretamente empacotados.
    stbtt_PackFontRanges(&pack, source.data.data(), 0, ranges.data(),
            static_cast<int>(ranges.size()));
    if (sourceIndex == 0u)
    {
        int ascent = 0;
        int descent = 0;
        int lineGap = 0;
        stbtt_GetFontVMetrics(&info, &ascent, &descent, &lineGap);
        const float scale = stbtt_ScaleForPixelHeight(&info, face.bakedSize);
        face.ascent = static_cast<float>(ascent) * scale;
        face.descent = static_cast<float>(descent) * scale;
        face.lineHeight = static_cast<float>(ascent - descent + lineGap) * scale;
    }

    const size_t before = face.glyphs.size();
    face.glyphs.reserve(before + glyphCount);
    packedOffset = 0u;
    for (const FontRange& range: accepted)
    {
        const uint32_t count = range.last - range.first + 1u;
        for (uint32_t item = 0u; item < count; ++item)
        {
            const stbtt_packedchar& from = packed[packedOffset + item];
            const uint32_t codepoint =
                    joining.empty() ? range.first + item : static_cast<uint32_t>(joining[item]);
            if (from.x0 == from.x1 && from.y0 == from.y1 && from.xadvance == 0.0f)
            {
                const int index = stbtt_FindGlyphIndex(&info, static_cast<int>(codepoint));
                if (index != 0 && !stbtt_IsGlyphEmpty(&info, index)) ++dropped_;
                continue;
            }
            FontGlyph glyph;
            glyph.codepoint = codepoint;
            glyph.x = from.x0;
            glyph.y = static_cast<uint16_t>(from.y0 + 1);
            glyph.width = static_cast<uint16_t>(from.x1 - from.x0);
            glyph.height = static_cast<uint16_t>(from.y1 - from.y0);
            glyph.offsetX = from.xoff / density_;
            glyph.offsetY = from.yoff / density_;
            glyph.advance = from.xadvance / density_;
            glyph.boxWidth = static_cast<float>(glyph.width) / density_;
            glyph.boxHeight = static_cast<float>(glyph.height) / density_;
            applyMerge(glyph, source.merge);
            placeInTexture(glyph);
            face.glyphs.push_back(glyph);
        }
        packedOffset += count;
    }
    return face.glyphs.size() != before;
}

void FontAtlas::placeInTexture(FontGlyph& g) const
{
    g.u0 = static_cast<float>(g.x) / static_cast<float>(width_);
    g.v0 = static_cast<float>(g.y) / static_cast<float>(height_);
    g.u1 = static_cast<float>(g.x + g.width) / static_cast<float>(width_);
    g.v1 = static_cast<float>(g.y + g.height) / static_cast<float>(height_);
}

bool FontAtlas::packFace(Face& face, stbtt_pack_context& pack)
{
    face.glyphs.clear();
    face.lookup.clear();
    face.advances.clear();
    face.known.clear();
    face.waiting.clear();
    face.lookupLimit = 0u;
    for (GlyphCacheEntry& entry: face.glyphCache) entry = GlyphCacheEntry();
    for (size_t i = 0u; i < face.sources.size(); ++i)
    {
        const bool any = packSource(face, i, pack);
        if (i == 0u && !any) return false;
    }

    // Directional arrows are essential UI symbols. Some otherwise complete
    // text fonts (including Roboto Regular) omit them, so retain them as
    // vector glyphs instead of silently substituting '?'.
    const Source& base = face.sources[0];
    const Span<const FontRange> baseRanges =
            base.ranges.empty() ? ranges_
                                : Span<const FontRange>(base.ranges.data(), base.ranges.size());
    for (uint32_t arrow = FirstArrowCodepoint; arrow <= LastArrowCodepoint; ++arrow)
    {
        if (!rangeContains(baseRanges, arrow)) continue;
        bool present = false;
        for (ct::Vector<FontGlyph>::size_type i = 0u; i < face.glyphs.size(); ++i)
            if (face.glyphs[i].codepoint == arrow)
            {
                present = true;
                break;
            }
        if (present) continue;
        FontGlyph glyphInfo;
        glyphInfo.codepoint = arrow;
        glyphInfo.x = glyphInfo.y = glyphInfo.width = glyphInfo.height = 0u;
        glyphInfo.offsetX = glyphInfo.offsetY = 0.0f;
        glyphInfo.boxWidth = glyphInfo.boxHeight = 0.0f;
        glyphInfo.advance = face.bakedSize * 0.85f;
        glyphInfo.u0 = glyphInfo.v0 = glyphInfo.u1 = glyphInfo.v1 = 0.0f;
        face.glyphs.push_back(glyphInfo);
    }
    indexFace(face);
    return !face.glyphs.empty();
}

void FontAtlas::indexFace(Face& face)
{
    uint32_t highest = 0u;
    uint16_t replacement = NoGlyph;
    if (face.glyphs.empty() || face.glyphs.size() >= static_cast<size_t>(UnknownGlyph)) return;
    for (ct::Vector<FontGlyph>::size_type i = 0u; i < face.glyphs.size(); ++i)
    {
        const FontGlyph& g = face.glyphs[i];
        if (g.codepoint > highest) highest = g.codepoint;
        if (g.codepoint == ReplacementCodepoint && replacement == NoGlyph)
            replacement = static_cast<uint16_t>(i);
    }
    face.lookupLimit = highest >= 0xFFFFu ? 0x10000u : highest + 1u;
    if (dynamic_)
    {
        // The table of the fast path ends at the first codepoint a font could still give:
        // from there on the slower path bakes it.
        face.known.assign(0x10000u, UnknownGlyph);
        for (size_t i = 0u; i < face.glyphs.size(); ++i)
            if (face.glyphs[i].codepoint < face.known.size())
                face.known[face.glyphs[i].codepoint] = static_cast<uint16_t>(i);
        ct::Vector<stbtt_fontinfo> fonts;
        for (const Source& source: face.sources)
        {
            stbtt_fontinfo info;
            if (stbtt_InitFont(&info, source.data.data(), 0)) fonts.push_back(info);
        }
        for (uint32_t code = 0u; code < face.lookupLimit; ++code)
        {
            if (face.known[code] != UnknownGlyph) continue;
            bool exists = false;
            for (const stbtt_fontinfo& info: fonts)
                exists = exists || stbtt_FindGlyphIndex(&info, static_cast<int>(code)) != 0;
            if (exists) face.lookupLimit = code;
        }
    }
    face.lookup.assign(face.lookupLimit, replacement);
    for (ct::Vector<FontGlyph>::size_type i = 0u; i < face.glyphs.size(); ++i)
        if (face.glyphs[i].codepoint < face.lookupLimit)
            face.lookup[face.glyphs[i].codepoint] = static_cast<uint16_t>(i);
    face.advances.resize(face.lookupLimit);
    for (uint32_t i = 0u; i < face.lookupLimit; ++i)
        face.advances[i] = face.lookup[i] != NoGlyph ? face.glyphs[face.lookup[i]].advance : 0.0f;
}

bool FontAtlas::findRoom(uint32_t width, uint32_t height, uint32_t& x, uint32_t& y) const
{
    if (width + 2u > width_) return false;
    // A texel of space on each side, for the filter. The lowest shelf that fits, unless it
    // wastes half of itself.
    Shelf* best = nullptr;
    for (Shelf& shelf: shelves_)
        if (shelf.height >= height && shelf.height <= height * 2u + 4u &&
                shelf.x + width + 1u <= width_ && (!best || shelf.height < best->height))
            best = &shelf;
    if (!best)
    {
        Shelf shelf;
        shelf.x = 1u;
        shelf.y = top_ + 1u;
        shelf.height = (height + 3u) & ~3u;
        if (shelf.y + shelf.height > height_)
        {
            if (shelf.y + height > height_) return false;
            shelf.height = height;
        }
        top_ = shelf.y + shelf.height;
        shelves_.push_back(shelf);
        best = &shelves_.back();
    }
    x = best->x;
    y = best->y;
    best->x += width + 1u;
    return true;
}

bool FontAtlas::drawGlyph(FontGlyph& glyph, const stbtt_fontinfo& info, int index,
        float scale) const
{
    int x0 = 0;
    int y0 = 0;
    int x1 = 0;
    int y1 = 0;
    stbtt_GetGlyphBitmapBox(&info, index, scale, scale, &x0, &y0, &x1, &y1);
    if (x1 <= x0 || y1 <= y0) return true;
    const uint32_t width = static_cast<uint32_t>(x1 - x0);
    const uint32_t height = static_cast<uint32_t>(y1 - y0);
    uint32_t x = 0u;
    uint32_t y = 0u;
    if (!findRoom(width, height, x, y)) return false;
    stbtt_MakeGlyphBitmap(&info, pixels_.data() + static_cast<size_t>(y) * width_ + x, x1 - x0,
            y1 - y0, static_cast<int>(width_), scale, scale, index);
    glyph.x = static_cast<uint16_t>(x);
    glyph.y = static_cast<uint16_t>(y);
    glyph.width = static_cast<uint16_t>(width);
    glyph.height = static_cast<uint16_t>(height);
    placeInTexture(glyph);
    update_.include(x, y, width, height);
    return true;
}

int FontAtlas::bakeGlyph(Face& face, uint32_t codepoint) const
{
    if (codepoint > 0x10FFFFu || face.glyphs.size() + 1u >= static_cast<size_t>(UnknownGlyph))
        return -1;
    for (const Source& source: face.sources)
    {
        stbtt_fontinfo info;
        if (!stbtt_InitFont(&info, source.data.data(), 0)) continue;
        const int index = stbtt_FindGlyphIndex(&info, static_cast<int>(codepoint));
        if (index == 0) continue;
        const float size = source.merge.size > 0.0f ? source.merge.size : face.bakedSize;
        const float scale = stbtt_ScaleForPixelHeight(&info, size * density_);
        int advance = 0;
        int bearing = 0;
        int box[4] = { 0, 0, 0, 0 };
        stbtt_GetGlyphHMetrics(&info, index, &advance, &bearing);
        stbtt_GetGlyphBitmapBox(&info, index, scale, scale, &box[0], &box[1], &box[2], &box[3]);
        FontGlyph glyph;
        glyph.codepoint = codepoint;
        glyph.x = glyph.y = glyph.width = glyph.height = 0u;
        glyph.u0 = glyph.v0 = glyph.u1 = glyph.v1 = 0.0f;
        glyph.offsetX = static_cast<float>(box[0]) / density_;
        glyph.offsetY = static_cast<float>(box[1]) / density_;
        glyph.advance = static_cast<float>(advance) * scale / density_;
        glyph.boxWidth = static_cast<float>(box[2] - box[0]) / density_;
        glyph.boxHeight = static_cast<float>(box[3] - box[1]) / density_;
        applyMerge(glyph, source.merge);
        if (!drawGlyph(glyph, info, index, scale))
        {
            // Measured now, seen when there is room.
            face.waiting.push_back(static_cast<uint32_t>(face.glyphs.size()));
            wantsRoom_ = true;
        }
        face.glyphs.push_back(glyph);
        return static_cast<int>(face.glyphs.size()) - 1;
    }
    return -1;
}

bool FontAtlas::setHeight(uint32_t height)
{
    if (height < 2u || height == height_) return false;
    // The rows keep their place, so nothing is drawn again.
    pixels_.resize(static_cast<size_t>(width_) * height, 0u);
    height_ = height;
    for (Face& face: faces_)
        for (FontGlyph& glyph: face.glyphs) placeInTexture(glyph);
    update_ = TextureUpdate();
    update_.whole = true;
    return true;
}

void FontAtlas::compact()
{
    height_ = requestedHeight_;
    rebuild();
    uint32_t height = 16u;
    while (height < top_ + 1u) height *= 2u;
    if (height < height_) setHeight(height);
}

void FontAtlas::requestRasterDensity(float density)
{
    askedDensity_ = density > 0.0f ? density : 1.0f;
}

void FontAtlas::requestDynamic(bool enabled)
{
    askedDynamic_ = enabled ? 1 : 0;
}

void FontAtlas::newFrame()
{
    if (askedDynamic_ >= 0) setDynamic(askedDynamic_ == 1, maximumHeight_);
    if (askedDensity_ > 0.0f) setRasterDensity(askedDensity_);
    askedDynamic_ = -1;
    askedDensity_ = 0.0f;
    if (evictionWait_ > 0u) --evictionWait_;
    if (!valid_ || (!growAsked_ && !compactAsked_ && !wantsRoom_)) return;
    // Full, and nothing to be done about it yet.
    if (!growAsked_ && !compactAsked_ && height_ >= maximumHeight_ && evictionWait_ > 0u) return;
    if (compactAsked_) compact();
    else if (height_ < maximumHeight_)
        setHeight(height_ > maximumHeight_ / 2u ? maximumHeight_ : height_ * 2u);
    else if (wantsRoom_ && evictionWait_ == 0u)
    {
        // Full: the glyphs baked on demand go, and those still in use come back. Not again
        // for a while, or a text larger than the atlas would bake it in every frame.
        evictionWait_ = 240u;
        rebuild();
    }
    growAsked_ = compactAsked_ = false;
    if (!wantsRoom_) return;
    wantsRoom_ = false;
    for (Face& face: faces_)
    {
        ct::Vector<uint32_t> waiting;
        for (const uint32_t place: face.waiting)
        {
            FontGlyph& glyph = face.glyphs[place];
            for (const Source& source: face.sources)
            {
                stbtt_fontinfo info;
                if (!stbtt_InitFont(&info, source.data.data(), 0)) continue;
                const int index = stbtt_FindGlyphIndex(&info, static_cast<int>(glyph.codepoint));
                if (index == 0) continue;
                const float size = source.merge.size > 0.0f ? source.merge.size : face.bakedSize;
                if (!drawGlyph(glyph, info, index,
                            stbtt_ScaleForPixelHeight(&info, size * density_)))
                    waiting.push_back(place);
                break;
            }
        }
        face.waiting = waiting;
        // One wider than the texture never fits: it is not waited for.
        for (const uint32_t place: face.waiting)
            if (face.glyphs[place].boxWidth * density_ + 2.0f <= static_cast<float>(width_))
                wantsRoom_ = true;
    }
}

bool FontAtlas::mergeFont(FontId into, Span<const uint8_t> fontData, Span<const FontRange> ranges,
        const FontMerge& options)
{
    const uint32_t index = faceIndex(into);
    if (index >= faces_.size() || ranges.empty() || !looksLikeFont(fontData)) return false;
    Source source;
    source.data.assign(fontData.begin(), fontData.end());
    source.ranges.assign(ranges.begin(), ranges.end());
    source.merge = options;
    if (!(source.merge.size > 0.0f && source.merge.size < 1024.0f)) source.merge.size = 0.0f;
    if (!(source.merge.minimumAdvance > 0.0f)) source.merge.minimumAdvance = 0.0f;
    if (!(source.merge.offset.x > -4096.0f && source.merge.offset.x < 4096.0f))
        source.merge.offset.x = 0.0f;
    if (!(source.merge.offset.y > -4096.0f && source.merge.offset.y < 4096.0f))
        source.merge.offset.y = 0.0f;
    // Counted without what was baked on demand.
    rebuild();
    const size_t before = faces_[index].glyphs.size();
    faces_[index].sources.push_back(source);
    rebuild();
    if (faces_[index].glyphs.size() > before) return true;
    faces_[index].sources.pop_back();
    rebuild();
    return false;
}

void FontAtlas::setRasterDensity(float density)
{
    if (!(density > 0.0f)) density = 1.0f;
    if (density < 0.25f) density = 0.25f;
    if (density > 8.0f) density = 8.0f;
    if (density == density_) return;
    density_ = density;
    height_ = requestedHeight_;
    rebuild();
}

float FontAtlas::rasterDensity() const
{
    return density_;
}

void FontAtlas::setDynamic(bool enabled, uint32_t maximumHeight)
{
    // A row number has 16 bits.
    maximumHeight_ = maximumHeight > 32768u ? 32768u : maximumHeight;
    if (enabled == dynamic_) return;
    dynamic_ = enabled;
    height_ = requestedHeight_;
    rebuild();
}

bool FontAtlas::dynamic() const
{
    return dynamic_;
}

void FontAtlas::requestGrow()
{
    growAsked_ = true;
}

void FontAtlas::requestCompact()
{
    compactAsked_ = true;
}

uint32_t FontAtlas::droppedGlyphs() const
{
    return dropped_;
}

const TextureUpdate& FontAtlas::pendingUpdate() const
{
    return update_;
}

TextureUpdate FontAtlas::pixelsToSend(ct::Vector<uint8_t>& rgba, bool everything) const
{
    TextureUpdate part = update_;
    if (everything || part.whole)
    {
        part = TextureUpdate();
        part.include(0u, 0u, width_, height_);
        part.whole = true;
    }
    rgba.resize(static_cast<size_t>(part.width) * part.height * 4u);
    uint8_t* to = rgba.data();
    for (uint32_t y = 0u; y < part.height; ++y)
    {
        const uint8_t* from =
                pixels_.data() + static_cast<size_t>(part.y + y) * width_ + part.x;
        for (uint32_t x = 0u; x < part.width; ++x, to += 4)
        {
            to[0] = to[1] = to[2] = 255u;
            to[3] = from[x];
        }
    }
    return part;
}

void FontAtlas::setUploaded()
{
    update_ = TextureUpdate();
}

bool FontAtlas::valid() const
{
    return valid_;
}
FontId FontAtlas::defaultFont() const
{
    return FontId(1u);
}
uint32_t FontAtlas::width() const
{
    return width_;
}
uint32_t FontAtlas::height() const
{
    return height_;
}
float FontAtlas::bakedSize() const
{
    return bakedSize(FontId(1u));
}
float FontAtlas::lineHeight() const
{
    return lineHeight(FontId(1u));
}
float FontAtlas::ascent() const
{
    return ascent(FontId(1u));
}
Span<const uint8_t> FontAtlas::pixels() const
{
    return Span<const uint8_t>(pixels_);
}
void FontAtlas::setTexture(TextureId texture)
{
    texture_ = texture;
}
TextureId FontAtlas::texture() const
{
    return texture_;
}

Vec2 FontAtlas::whiteUv() const
{
    // Centre of the reserved white texel: sampling the centre is what keeps a
    // linearly filtered atlas from bleeding the neighbouring glyph into a solid
    // quad.
    return Vec2(0.5f / static_cast<float>(width_), 0.5f / static_cast<float>(height_));
}

TextProvider::SolidStyle FontAtlas::solidStyle() const
{
    SolidStyle style;
    if (valid_ && texture_.value != 0u)
    {
        style.texture = texture_;
        style.uv = whiteUv();
    }
    return style;
}

Span<const FontGlyph> FontAtlas::glyphs(FontId font) const
{
    const uint32_t index = faceIndex(font);
    if (index >= faces_.size()) return Span<const FontGlyph>();
    return Span<const FontGlyph>(faces_[index].glyphs.data(), faces_[index].glyphs.size());
}

const FontGlyph* FontAtlas::glyph(FontId font, uint32_t codepoint) const
{
    const uint32_t index = faceIndex(font);
    if (!valid_ || index >= faces_.size()) return nullptr;
    return lookupGlyph(faces_[index], codepoint);
}

const FontGlyph* FontAtlas::lookupGlyph(Face& face, uint32_t codepoint) const
{
    if (codepoint < face.lookupLimit)
    {
        const uint16_t index = face.lookup[codepoint];
        return index != NoGlyph ? &face.glyphs[index] : nullptr;
    }
    if (codepoint < face.known.size())
    {
        uint16_t& index = face.known[codepoint];
        if (index == UnknownGlyph)
        {
            const int made = bakeGlyph(face, codepoint);
            index = made >= 0 ? static_cast<uint16_t>(made) : NoGlyph;
            if (made < 0 && codepoint != ReplacementCodepoint)
            {
                const FontGlyph* other = lookupGlyph(face, ReplacementCodepoint);
                if (other) index = static_cast<uint16_t>(other - face.glyphs.data());
            }
        }
        return index < UnknownGlyph ? &face.glyphs[index] : nullptr;
    }
    GlyphCacheEntry& cached = face.glyphCache[codepoint % 256u];
    if (cached.occupied && cached.codepoint == codepoint)
        return cached.index >= 0 ? &face.glyphs[static_cast<size_t>(cached.index)] : nullptr;
    int found = -1;
    int replacement = -1;
    for (size_t i = 0u; i < face.glyphs.size(); ++i)
    {
        if (face.glyphs[i].codepoint == codepoint)
        {
            found = static_cast<int>(i);
            break;
        }
        if (face.glyphs[i].codepoint == ReplacementCodepoint) replacement = static_cast<int>(i);
    }
    if (found < 0 && dynamic_)
    {
        found = bakeGlyph(face, codepoint);
        const FontGlyph* other = found < 0 ? lookupGlyph(face, ReplacementCodepoint) : nullptr;
        if (other) replacement = static_cast<int>(other - face.glyphs.data());
    }
    cached.occupied = true;
    cached.codepoint = codepoint;
    cached.index = found >= 0 ? found : replacement;
    return cached.index >= 0 ? &face.glyphs[static_cast<size_t>(cached.index)] : nullptr;
}

TextMetrics FontAtlas::measureText(FontId font, StringView text, float logicalSize) const
{
    TextMetrics result;
    const uint32_t faceIndexValue = faceIndex(font);
    if (!valid_ || logicalSize <= 0.0f || faceIndexValue == 0xFFFFFFFFu) return result;
    Face& face = faces_[faceIndexValue];
    const float scale = logicalSize / face.bakedSize;
    const float* const advances = face.advances.data();
    float lineWidth = 0.0f;
    uint32_t lines = 1u;
    const char* const data = text.data();
    const StringView::size_type size = text.size();
    StringView::size_type offset = 0u;
    while (offset < size)
    {
        // Most UI text is ASCII: one byte, no decoder.
        uint32_t codepoint = static_cast<uint8_t>(data[offset]);
        if (codepoint < 0x80u) ++offset;
        else
            decodeUtf8(text, offset, codepoint);
        if (codepoint == static_cast<uint32_t>('\n'))
        {
            result.width = lineWidth > result.width ? lineWidth : result.width;
            lineWidth = 0.0f;
            ++lines;
            continue;
        }
        if (codepoint < face.lookupLimit)
        {
            lineWidth += advances[codepoint] * scale;
            continue;
        }
        const FontGlyph* glyphInfo = lookupGlyph(face, codepoint);
        if (glyphInfo) lineWidth += glyphInfo->advance * scale;
    }
    result.width = lineWidth > result.width ? lineWidth : result.width;
    result.height = face.lineHeight * scale * static_cast<float>(lines);
    result.ascent = face.ascent * scale;
    result.descent = -face.descent * scale;
    return result;
}

bool FontAtlas::appendTextRotated(DrawList& drawList, FontId font, StringView text,
        const Vec2& origin, const Vec2& direction, float logicalSize, const Color& color,
        const Rect& clip) const
{
    if (!valid_ || texture_.value == 0u || !(logicalSize > 0.0f)) return false;
    const uint32_t faceIndexValue = faceIndex(font);
    if (faceIndexValue == 0xFFFFFFFFu) return true;
    Face& face = faces_[faceIndexValue];
    const float scale = logicalSize / face.bakedSize;
    const Vec2 down(-direction.y, direction.x);
    const float baseline = face.ascent * scale;
    float pen = 0.0f;
    StringView::size_type offset = 0u;
    while (offset < text.size())
    {
        uint32_t codepoint = static_cast<uint8_t>(text[offset]);
        if (codepoint < 0x80u) ++offset;
        else
            decodeUtf8(text, offset, codepoint);
        if (codepoint == static_cast<uint32_t>('\n')) break;
        const FontGlyph* info = lookupGlyph(face, codepoint);
        if (!info) continue;
        if (info->width != 0u && info->height != 0u)
        {
            const float x0 = pen + info->offsetX * scale;
            const float y0 = baseline + info->offsetY * scale;
            const float x1 = x0 + info->boxWidth * scale;
            const float y1 = y0 + info->boxHeight * scale;
            const float local[4][2] = { { x0, y0 }, { x1, y0 }, { x1, y1 }, { x0, y1 } };
            Vec2 corners[4];
            for (int i = 0; i < 4; ++i)
                corners[i] = Vec2(origin.x + direction.x * local[i][0] + down.x * local[i][1],
                        origin.y + direction.y * local[i][0] + down.y * local[i][1]);
            const Vec2 uvs[4] = { Vec2(info->u0, info->v0), Vec2(info->u1, info->v0),
                Vec2(info->u1, info->v1), Vec2(info->u0, info->v1) };
            drawList.addImageQuad(texture_, corners, uvs, color, clip);
        }
        pen += info->advance * scale;
    }
    return true;
}

bool FontAtlas::appendText(DrawList& drawList, FontId font, StringView text, const Vec2& position,
        float logicalSize, const Color& color, const Rect& bounds) const
{
    const Rect clip = bounds; // a copy: the vertices written below cannot change it
    const float clipLeft = clip.x;
    const float clipUpper = clip.y;
    const float edgeRight = clip.x + clip.width;
    const float edgeBottom = clip.y + clip.height;
    const uint32_t faceIndexValue = faceIndex(font);
    if (!valid_ || texture_.value == 0u || logicalSize <= 0.0f) return false;
    // An unknown font has no glyphs here; the text is consumed, not drawn.
    if (faceIndexValue == 0xFFFFFFFFu) return true;
    Face& face = faces_[faceIndexValue];

    const float scale = logicalSize / face.bakedSize;
    float penX = position.x;
    float penY = position.y + face.ascent * scale;
    // Glyph quads share one clip rect and one texture, so they are written as a
    // single run: the whole text becomes one geometry command, and the vertices
    // go straight into the list instead of through one call per glyph.
    DrawList::QuadBatch quads(drawList, texture_, clip);
    // Worst case is one quad per byte. A longer run closes the batch and goes on.
    const StringView::size_type runLength = text.size();
    uint32_t room = runLength > 1048576u ? 1048576u : static_cast<uint32_t>(runLength);
    const Color shade = quads.shade(color);
    if (shade.a == 0u) return true;
    DrawVertex* out = quads.open(room);
    const DrawVertex* full = out + room * 4u;
    // Lines wholly outside the clip are skipped without decoding their glyphs
    // (DrawList would cull every quad anyway, but a long multi-line text is
    // thousands of glyph lookups per frame for nothing). A line's box is
    // padded by half a line above and below: accents and descenders reach
    // past ascent/lineHeight, and a false "visible" only costs the lookups.
    const float line = face.lineHeight * scale;
    const uint16_t* const lookup = face.lookup.data();
    const FontGlyph* glyphs = face.glyphs.data();
    const uint32_t lookupLimit = face.lookupLimit;
    const float clipRight = clip.x + clip.width + 2.0f;
    const float clipBottom = clip.y + clip.height + 2.0f;
    const float clipTop = clip.y - 2.0f;
    const char* const data = text.data();
    const StringView::size_type size = text.size();
    StringView::size_type offset = 0u;
    while (offset < size)
    {
        // Per line, not per glyph: where this line sits against the clip.
        const float lineTop = penY - face.ascent * scale - line * 0.5f;
        if (lineTop > clipBottom) break; // text only moves down from here
        const bool lineVisible = lineTop + line * 2.0f >= clipTop;
        bool newline = false;
        while (offset < size && !newline)
        {
            if (!lineVisible || penX > clipRight)
            {
                // Rest of this line is invisible: jump to its '\n' (a byte that
                // never occurs inside a UTF-8 multi-byte sequence).
                while (offset < size && data[offset] != '\n') ++offset;
                if (offset == size) break;
            }
            uint32_t codepoint = static_cast<uint8_t>(data[offset]);
            if (codepoint < 0x80u) ++offset;
            else
            {
                // Copies: a variable handed out by reference lives in memory for
                // the whole loop.
                StringView::size_type next = offset;
                uint32_t decoded = 0u;
                decodeUtf8(text, next, decoded);
                offset = next;
                codepoint = decoded;
            }
            if (codepoint == static_cast<uint32_t>('\n'))
            {
                penX = position.x;
                penY += line;
                newline = true;
                break;
            }
            const FontGlyph* glyphInfo;
            if (codepoint < lookupLimit)
            {
                const uint16_t index = lookup[codepoint];
                glyphInfo = index != NoGlyph ? glyphs + index : nullptr;
            }
            else
            {
                glyphInfo = lookupGlyph(face, codepoint);
                glyphs = face.glyphs.data(); // one may have been baked
            }
            if (!glyphInfo) continue;
            if (glyphInfo->width != 0u && glyphInfo->height != 0u)
            {
                // A posição de cada glifo cai em coordenadas inteiras, como no
                // ImGui: com uma posição fracionária o filtro linear do atlas
                // interpola entre texels vizinhos, e o texto sai desfocado e mais
                // baço do que a cor pedida. O avanço continua fracionário, por
                // isso o espaçamento entre letras é que absorve o arredondamento.
                if (out == full)
                {
                    quads.close(out);
                    out = quads.open(room);
                    full = out + room * 4u;
                }
                const float x0 = wholePixel(penX + glyphInfo->offsetX * scale);
                const float y0 = wholePixel(penY + glyphInfo->offsetY * scale);
                const float x1 = x0 + glyphInfo->boxWidth * scale;
                const float y1 = y0 + glyphInfo->boxHeight * scale;
                if (x0 >= clipLeft && y0 >= clipUpper && x1 <= edgeRight && y1 <= edgeBottom)
                    out = writeQuad(out, x0, y0, x1, y1, glyphInfo->u0, glyphInfo->v0,
                            glyphInfo->u1, glyphInfo->v1, shade);
                else
                    out = writeTrimmed(out, clip, x0, y0, x1, y1, *glyphInfo, shade);
            }
            else if (glyphInfo->codepoint >= FirstArrowCodepoint &&
                     glyphInfo->codepoint <= LastArrowCodepoint && glyphInfo->width == 0u &&
                     glyphInfo->height == 0u)
            {
                const float left = penX + logicalSize * 0.08f;
                const float right = penX + glyphInfo->advance * scale - logicalSize * 0.08f;
                const float top = penY - face.ascent * scale + logicalSize * 0.20f;
                const float bottom = top + logicalSize * 0.60f;
                const float centerX = (left + right) * 0.5f;
                const float centerY = (top + bottom) * 0.5f;
                const float thickness = logicalSize >= 12.0f ? 1.5f : 1.0f;
                if (glyphInfo->codepoint == 0x2190u || glyphInfo->codepoint == 0x2192u)
                {
                    const bool pointsLeft = glyphInfo->codepoint == 0x2190u;
                    const float tip = pointsLeft ? left : right;
                    const float tail = pointsLeft ? right : left;
                    const float head =
                            pointsLeft ? left + logicalSize * 0.28f : right - logicalSize * 0.28f;
                    // The lines belong to this run's position in the list, so what
                    // was batched so far is written before them.
                    quads.close(out);
                    drawList.addLine(Vec2(tip, centerY), Vec2(tail, centerY), color, clip,
                            thickness);
                    drawList.addLine(Vec2(tip, centerY), Vec2(head, top), color, clip, thickness);
                    drawList.addLine(Vec2(tip, centerY), Vec2(head, bottom), color, clip,
                            thickness);
                }
                else
                {
                    const bool pointsUp = glyphInfo->codepoint == 0x2191u;
                    const float tip = pointsUp ? top : bottom;
                    const float tail = pointsUp ? bottom : top;
                    const float head =
                            pointsUp ? top + logicalSize * 0.28f : bottom - logicalSize * 0.28f;
                    quads.close(out);
                    drawList.addLine(Vec2(centerX, tip), Vec2(centerX, tail), color, clip,
                            thickness);
                    drawList.addLine(Vec2(centerX, tip), Vec2(left, head), color, clip, thickness);
                    drawList.addLine(Vec2(centerX, tip), Vec2(right, head), color, clip, thickness);
                }
                out = quads.open(room);
                full = out + room * 4u;
            }
            penX += glyphInfo->advance * scale;
        }
    }
    quads.close(out);
    return true;
}

} // namespace ig
