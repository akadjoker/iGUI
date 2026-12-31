#pragma once

#include "FontAtlas.hpp"
#include "Gui.hpp"

namespace ig
{

/// @brief What a FontAtlas holds: the metrics of each face, the texture with zoom and the
///        box of every glyph, a grid of the glyphs and the numbers of the chosen one. The
///        application keeps the object and calls draw() inside a window.
struct FontInspector
{
    /// @brief The face shown (0 is the first).
    int face = 0;
    /// @brief The glyph shown enlarged, chosen by a click in the grid or in the texture.
    uint32_t codepoint = 'A';
    /// @brief Screen pixels for each pixel of the texture, 0.25 to 8.
    float zoom = 1.0f;
    /// @brief Draw the box of every glyph over the texture.
    bool outlines = false;

    /// @brief Submits the inspector at the layout cursor. Without a texture (see
    ///        FontAtlas::setTexture) only the numbers show.
    void draw(Context& ui, const FontAtlas& atlas);
    /// @brief The same under a row that changes the atlas: glyphs on demand, raster density,
    ///        Grow and Compact. For a backend that updates the texture.
    void drawEditable(Context& ui, FontAtlas& atlas);

private:
    float density_ = 0.0f;
};

} // namespace ig
