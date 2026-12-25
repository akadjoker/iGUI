#pragma once

#include <stdint.h>

#include <ct/vector.hpp>

#include "Backend.hpp"
#include "DynamicTexture.hpp"

struct stbtt_pack_context;
struct stbtt_fontinfo;

namespace ig
{

struct FontGlyph
{
    uint32_t codepoint;
    uint16_t x;
    uint16_t y;
    uint16_t width;
    uint16_t height;
    float offsetX;
    float offsetY;
    float advance;
    // The glyph box in pixels of the baked size: width and height above are those of
    // the texture, larger when the atlas has a raster density.
    float boxWidth;
    float boxHeight;
    // Atlas texture coordinates of the glyph box, computed once here rather
    // than once per glyph per frame.
    float u0;
    float v0;
    float u1;
    float v1;
};

struct FontRange
{
    uint32_t first;
    uint32_t last;

    FontRange(uint32_t firstCodepoint, uint32_t lastCodepoint)
            : first(firstCodepoint),
              last(lastCodepoint)
    {
    }
};

/// @brief How the glyphs of a second font sit among those of the face they join.
struct FontMerge
{
    /// @brief Baked size of the new glyphs; zero for the size of the face.
    float size = 0.0f;
    /// @brief Moves the new glyphs, in pixels of the baked size (y down).
    Vec2 offset;
    /// @brief The least advance; a narrower glyph is centred in it. Icons get one width.
    float minimumAdvance = 0.0f;
};

// Defaults úteis, não um limite: a aplicação pode fornecer quaisquer ranges.
Span<const FontRange> defaultFontRanges();

class FontAtlas : public TextProvider
{
public:
    FontAtlas();
    FontAtlas(Span<const FontRange> ranges, uint32_t width, uint32_t height,
            float bakedSize = 16.0f);
    // Same atlas, built from the application's own TTF/OTF bytes instead of the
    // embedded default (see IGUI_FONT_INPUT): what an application needs to pick a
    // font at run time, or to load one from a file it was given. The bytes are
    // read while the atlas is built - the packed bitmaps are copied into the
    // atlas - so the buffer does not have to outlive the call. Note that
    // bakedSize, like stb's, is the font's ascent-to-descent span and not the em
    // square: a font whose ascent+descent is wider than its em (Roboto, most text
    // fonts) bakes a little smaller than the number suggests.
    FontAtlas(Span<const uint8_t> fontData, Span<const FontRange> ranges, uint32_t width,
            uint32_t height, float bakedSize = 16.0f);

    bool valid() const;
    FontId defaultFont() const;
    uint32_t width() const;
    uint32_t height() const;
    float bakedSize() const;
    float lineHeight() const;
    float ascent() const;
    Span<const uint8_t> pixels() const;

    // ── Mais do que uma face no mesmo atlas ──────────────────────────────────
    // Uma face é um tipo de letra (ou o mesmo noutro tamanho) empacotado no mesmo
    // atlas: os glifos ficam ao lado uns dos outros e o Context só carrega no
    // FontId (ver pushFont). As bytes e os ranges são copiados, por isso podem ser
    // largados depois da chamada. O tamanho de fabrico e os ranges são os desta
    // face (os ranges vazios são os do atlas).
    //
    // O atlas é reconstruído (todas as faces, do zero) para caber a nova: quem já
    // tem a textura tem de a voltar a subir com pixels() depois disto - é o que a
    // aplicação faz uma vez, ao carregar as fontes, antes de criar a textura.
    FontId loadFont(Span<const uint8_t> fontData, float bakedSize = 0.0f,
            Span<const FontRange> ranges = Span<const FontRange>());
    /// @brief Adds the glyphs of another font to a face, so text and icons are written with
    ///        one FontId. A codepoint the face has already stays as it is. The bytes are
    ///        copied. False, and nothing changed, when no glyph came out of it.
    bool mergeFont(FontId into, Span<const uint8_t> fontData, Span<const FontRange> ranges,
            const FontMerge& options = FontMerge());
    /// @brief Texture pixels for each pixel of the baked size, 0.25 to 8 (1 at first). With
    ///        the scale of the display the text stays sharp there; the measures do not
    ///        change. The atlas gets taller when the glyphs need it. Not during a frame.
    void setRasterDensity(float density);
    float rasterDensity() const;
    /// @brief Glyphs outside of the ranges are baked when a text first asks for them, and the
    ///        atlas grows in height up to the maximum. A glyph that finds no room shows in
    ///        the next frame, already measured in this one. The backend has to follow
    ///        pendingUpdate(). Off at first. Not during a frame.
    void setDynamic(bool enabled, uint32_t maximumHeight = 4096u);
    bool dynamic() const;
    /// @brief Asks for twice the height, at the next newFrame().
    void requestGrow();
    /// @brief Asks for the smallest height that holds the ranges, without the glyphs baked
    ///        on demand (they come back when a text needs them), at the next newFrame().
    void requestCompact();
    /// @brief setRasterDensity() and setDynamic() when the next frame begins: these may be
    ///        asked for in the middle of one.
    void requestRasterDensity(float density);
    void requestDynamic(bool enabled);
    void newFrame() override;
    /// @brief Glyphs of the ranges that found no room in the last build.
    uint32_t droppedGlyphs() const;
    /// @brief What changed in pixels() since setUploaded(). A backend sends that part, or
    ///        makes the texture again when it is whole. One backend for each atlas.
    const TextureUpdate& pendingUpdate() const;
    /// @brief The rectangle to send (all of it for a texture made now) and its rows as RGBA:
    ///        white, with the coverage as alpha.
    TextureUpdate pixelsToSend(ct::Vector<uint8_t>& rgba, bool everything = false) const;
    void setUploaded();
    uint32_t faceCount() const override;
    // As métricas de uma face (as sem argumento são as da primeira).
    float bakedSize(FontId font) const override;
    float lineHeight(FontId font) const;
    float ascent(FontId font) const;

    void setTexture(TextureId texture);
    TextureId texture() const;

    // UV of the opaque white texel reserved in the first atlas row. Solid
    // geometry drawn with this texel and texture() shares the texture the glyphs
    // come from, so a backend merges shapes and text into one draw command - see
    // TextProvider::SolidStyle.
    Vec2 whiteUv() const;
    TextProvider::SolidStyle solidStyle() const override;

    TextMetrics measureText(FontId font, StringView text, float logicalSize) const override;
    const FontGlyph* glyph(FontId font, uint32_t codepoint) const;
    /// @brief Every glyph of a face, in the order it was baked; empty for an unknown font.
    ///        Valid until the atlas changes: a new face, or a glyph baked on demand.
    Span<const FontGlyph> glyphs(FontId font) const;
    bool appendText(DrawList& drawList, FontId font, StringView text, const Vec2& position,
            float logicalSize, const Color& color, const Rect& clip) const override;
    bool appendTextRotated(DrawList& drawList, FontId font, StringView text, const Vec2& origin,
            const Vec2& direction, float logicalSize, const Color& color,
            const Rect& clip) const override;

private:
    // Fixed-size, per-face lookup cache. Indices remain valid when copied.
    struct GlyphCacheEntry
    {
        uint32_t codepoint = 0;
        int index = -1;
        bool occupied = false;
    };
    // One font inside a face: the first is the one it was made with.
    struct Source
    {
        ct::Vector<uint8_t> data;
        ct::Vector<FontRange> ranges;
        FontMerge merge;
    };
    struct Shelf
    {
        uint32_t x;
        uint32_t y;
        uint32_t height;
    };
    // Uma face empacotada: as bytes ficam guardadas porque o atlas é reconstruído
    // inteiro sempre que uma face nova entra (o empacotador do stb não tem estado
    // que se guarde entre chamadas).
    struct Face
    {
        ct::Vector<Source> sources;
        ct::Vector<FontGlyph> glyphs;
        // Dynamic atlas: where each codepoint up to U+FFFF is in glyphs, and the glyphs
        // that wait for room in the texture.
        ct::Vector<uint16_t> known;
        ct::Vector<uint32_t> waiting;
        float ascent;
        float descent;
        float lineHeight;
        float bakedSize;
        // codepoint -> index into glyphs for every codepoint below lookupLimit
        // (one past the highest baked codepoint, at most U+FFFF): a text run does
        // one load per glyph instead of a search. A missing codepoint maps to the
        // replacement glyph. Codepoints at or above the limit use the cache.
        ct::Vector<uint16_t> lookup;
        // The advance of each of those, beside each other: all that measuring reads.
        ct::Vector<float> advances;
        uint32_t lookupLimit;
        GlyphCacheEntry glyphCache[256];

        Face()
                : sources(),
                  glyphs(),
                  known(),
                  waiting(),
                  ascent(0.0f),
                  descent(0.0f),
                  lineHeight(0.0f),
                  bakedSize(0.0f),
                  lookup(),
                  advances(),
                  lookupLimit(0u),
                  glyphCache()
        {
        }
    };

    // Mutable: measuring and drawing bake what a dynamic atlas does not have yet.
    mutable ct::Vector<uint8_t> pixels_;
    mutable ct::Vector<Face> faces_;
    mutable ct::Vector<Shelf> shelves_;
    mutable TextureUpdate update_;
    mutable bool wantsRoom_ = false;
    Span<const FontRange> ranges_;
    uint32_t width_;
    uint32_t height_;
    TextureId texture_;
    bool valid_;
    bool dynamic_ = false;
    bool growAsked_ = false;
    bool compactAsked_ = false;
    float askedDensity_ = 0.0f;
    int askedDynamic_ = -1;
    float density_ = 1.0f;
    uint32_t requestedHeight_;
    uint32_t maximumHeight_ = 4096u;
    uint32_t dropped_ = 0u;
    // Frames until a full atlas may drop the glyphs baked on demand again.
    uint32_t evictionWait_ = 0u;
    mutable uint32_t top_ = 0u;
    // O índice da face de um FontId (0 se o id não for de nenhuma).
    uint32_t faceIndex(FontId font) const;
    const FontGlyph* lookupGlyph(Face& face, uint32_t codepoint) const;
    // The index of a glyph made now, or -1 when no font of the face has it.
    int bakeGlyph(Face& face, uint32_t codepoint) const;
    bool drawGlyph(FontGlyph& glyph, const stbtt_fontinfo& info, int index, float scale) const;
    bool findRoom(uint32_t width, uint32_t height, uint32_t& x, uint32_t& y) const;
    void placeInTexture(FontGlyph& glyph) const;
    bool setHeight(uint32_t height);
    void compact();
    void buildOnce();
    // Common body of the constructors and of loadFont: packs every face into the
    // atlas the members describe (the pixels are cleared first).
    void rebuild();
    // Empacota uma face no contexto que o rebuild abriu (é o mesmo contexto para
    // todas: os glifos de uma ficam ao lado dos da outra). Devolve false se a face
    // não deu glifos nenhuns.
    bool packFace(Face& face, stbtt_pack_context& pack);
    bool packSource(Face& face, size_t index, stbtt_pack_context& pack);
    void indexFace(Face& face);
};

// Lê um codepoint UTF-8. Para uma sequência inválida devolve U+FFFD e avança um byte.
bool decodeUtf8(StringView text, StringView::size_type& offset, uint32_t& codepoint);

} // namespace ig
