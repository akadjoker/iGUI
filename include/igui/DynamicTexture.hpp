#pragma once

#include <stdint.h>

#include <ct/vector.hpp>

#include "Color.hpp"
#include "Types.hpp"

namespace ig
{

/// @brief The part of an image that a backend has still to send to its texture.
struct TextureUpdate
{
    uint32_t x = 0u;
    uint32_t y = 0u;
    uint32_t width = 0u;
    uint32_t height = 0u;
    /// @brief The image is new or has another size: the texture is made again.
    bool whole = false;

    bool empty() const
    {
        return !whole && (width == 0u || height == 0u);
    }
    /// @brief Grows to hold this rectangle too.
    void include(uint32_t left, uint32_t top, uint32_t wide, uint32_t tall);
};

/// @brief An RGBA image the application changes when it likes. Backend::syncTexture() sends
///        only what changed since the last call and gives it a texture; call it before the
///        frame that draws the image. The object goes away before the backend only after
///        Backend::releaseTexture().
class DynamicTexture
{
public:
    DynamicTexture() = default;
    DynamicTexture(int width, int height)
    {
        resize(width, height);
    }

    /// @brief A transparent image of this size, 16384 a side at most. Nothing is done when
    ///        the size is the same.
    void resize(int width, int height);
    int width() const
    {
        return static_cast<int>(width_);
    }
    int height() const
    {
        return static_cast<int>(height_);
    }
    /// @brief Four bytes for each pixel, from the top.
    Span<const uint8_t> pixels() const
    {
        return Span<const uint8_t>(pixels_.data(), pixels_.size());
    }
    /// @brief One colour in a rectangle; what falls outside of the image is left out.
    void fill(int x, int y, int width, int height, Color color);
    void setPixel(int x, int y, Color color)
    {
        fill(x, y, 1, 1, color);
    }
    /// @brief Copies RGBA rows, `pitch` bytes apart (0: one after the other).
    void write(int x, int y, int width, int height, const uint8_t* rgba, size_t pitch = 0u);

    /// @brief The texture to draw with; zero until a backend has it.
    TextureId texture() const
    {
        return texture_;
    }
    /// @brief For backends: what is still to be sent, and the word that it was.
    const TextureUpdate& pendingUpdate() const
    {
        return update_;
    }
    /// @brief The rectangle to send (all of it for a texture made now) and its RGBA rows,
    ///        one after the other.
    TextureUpdate pixelsToSend(ct::Vector<uint8_t>& rgba, bool everything = false) const;
    void setUploaded(TextureId texture)
    {
        texture_ = texture;
        update_ = TextureUpdate();
        if (texture.value == 0u && width_ != 0u) update_.whole = true;
    }

private:
    ct::Vector<uint8_t> pixels_;
    TextureUpdate update_;
    TextureId texture_;
    uint32_t width_ = 0u;
    uint32_t height_ = 0u;

    // Cuts the rectangle to the image. False when nothing is left.
    bool cut(int64_t& x, int64_t& y, int64_t& right, int64_t& bottom) const;
};

} // namespace ig
