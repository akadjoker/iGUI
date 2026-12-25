#include "igui/DynamicTexture.hpp"

#include <string.h>

namespace ig
{

void TextureUpdate::include(uint32_t left, uint32_t top, uint32_t wide, uint32_t tall)
{
    if (wide == 0u || tall == 0u) return;
    if (width == 0u || height == 0u)
    {
        x = left;
        y = top;
        width = wide;
        height = tall;
        return;
    }
    const uint32_t right = x + width > left + wide ? x + width : left + wide;
    const uint32_t bottom = y + height > top + tall ? y + height : top + tall;
    if (left < x) x = left;
    if (top < y) y = top;
    width = right - x;
    height = bottom - y;
}

void DynamicTexture::resize(int width, int height)
{
    if (width <= 0 || height <= 0) width = height = 0;
    if (width > 16384) width = 16384;
    if (height > 16384) height = 16384;
    if (static_cast<uint32_t>(width) == width_ && static_cast<uint32_t>(height) == height_) return;
    width_ = static_cast<uint32_t>(width);
    height_ = static_cast<uint32_t>(height);
    pixels_.assign(static_cast<size_t>(width_) * height_ * 4u, 0u);
    update_ = TextureUpdate();
    update_.whole = width_ != 0u;
}

bool DynamicTexture::cut(int64_t& x, int64_t& y, int64_t& right, int64_t& bottom) const
{
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (right > static_cast<int64_t>(width_)) right = width_;
    if (bottom > static_cast<int64_t>(height_)) bottom = height_;
    return x < right && y < bottom;
}

void DynamicTexture::fill(int x, int y, int width, int height, Color color)
{
    int64_t left = x;
    int64_t top = y;
    int64_t right = left + width;
    int64_t bottom = top + height;
    if (!cut(left, top, right, bottom)) return;
    for (int64_t row = top; row < bottom; ++row)
    {
        uint8_t* out = pixels_.data() + static_cast<size_t>(row * width_ + left) * 4u;
        for (int64_t column = left; column < right; ++column, out += 4)
        {
            out[0] = color.r;
            out[1] = color.g;
            out[2] = color.b;
            out[3] = color.a;
        }
    }
    update_.include(static_cast<uint32_t>(left), static_cast<uint32_t>(top),
            static_cast<uint32_t>(right - left), static_cast<uint32_t>(bottom - top));
}

void DynamicTexture::write(int x, int y, int width, int height, const uint8_t* rgba, size_t pitch)
{
    int64_t left = x;
    int64_t top = y;
    int64_t right = left + width;
    int64_t bottom = top + height;
    if (!rgba || !cut(left, top, right, bottom)) return;
    if (pitch == 0u) pitch = static_cast<size_t>(width) * 4u;
    const size_t bytes = static_cast<size_t>(right - left) * 4u;
    for (int64_t row = top; row < bottom; ++row)
        memcpy(pixels_.data() + static_cast<size_t>(row * width_ + left) * 4u,
                rgba + static_cast<size_t>(row - y) * pitch + static_cast<size_t>(left - x) * 4u,
                bytes);
    update_.include(static_cast<uint32_t>(left), static_cast<uint32_t>(top),
            static_cast<uint32_t>(right - left), static_cast<uint32_t>(bottom - top));
}

TextureUpdate DynamicTexture::pixelsToSend(ct::Vector<uint8_t>& rgba, bool everything) const
{
    TextureUpdate part = update_;
    if (everything || part.whole)
    {
        part = TextureUpdate();
        part.include(0u, 0u, width_, height_);
        part.whole = true;
    }
    const size_t row = static_cast<size_t>(part.width) * 4u;
    rgba.resize(row * part.height);
    for (uint32_t y = 0u; row != 0u && y < part.height; ++y)
        memcpy(rgba.data() + row * y,
                pixels_.data() + (static_cast<size_t>(part.y + y) * width_ + part.x) * 4u, row);
    return part;
}

} // namespace ig
