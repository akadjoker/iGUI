#pragma once

#include <igui/widgets/Retained.hpp>
#include <stdint.h>

namespace ig
{
namespace zen
{

// A renderer supplied by the application for the main window (Config::raster), in place of GlRaster
// and SoftRaster: the application owns the window and the graphics device (a prisma driver, for
// one), the adapter keeps the events, the input, the clipboard and the widgets, and gives the draw
// data to this. It draws the retained DrawData: the passes with their camera, the commands with
// their clip and rounded clips. Native draw callbacks and retained meshes are not offered to it
// (IO::nativeBackend is None, IO::retainedMeshes is false). Every call comes from the thread that
// runs the frame.
class ExternalRaster
{
public:
    virtual ~ExternalRaster()
    {
    }

    virtual ig::retained::TextureHandle createTexture(int width, int height,
            const unsigned char* rgba) = 0;
    virtual bool updateTexture(ig::retained::TextureHandle texture, const unsigned char* rgba,
            int width, int height) = 0;
    // A texture that is white with a coverage in alpha (a font page), from one byte a pixel.
    virtual ig::retained::TextureHandle createTextureA8(int width, int height,
            const unsigned char* alpha) = 0;
    virtual bool updateTextureA8(ig::retained::TextureHandle texture, const unsigned char* alpha,
            int width, int height) = 0;
    // Optional: only a rectangle of it, alpha its first byte and stride the bytes from a row to
    // the next. False sends the whole page instead.
    virtual bool updateTextureA8Region(ig::retained::TextureHandle, const unsigned char* /*alpha*/,
            int /*x*/, int /*y*/, int /*width*/, int /*height*/, int /*stride*/)
    {
        return false;
    }
    virtual void destroyTexture(ig::retained::TextureHandle texture) = 0;

    // Clears the window to background (0xAARRGGBB) and draws every pass, into a framebuffer of
    // width x height pixels.
    virtual void render(ig::retained::DrawData& data, int width, int height,
            uint32_t background) = 0;
    // Shows what render() drew; called once for each frame that was drawn.
    virtual void present() = 0;
    // The window as render() drew it, 0xAARRGGBB, top row first; called between render() and
    // present().
    virtual void readPixels(uint32_t* dst, int width, int height) = 0;
};

} // namespace zen
} // namespace ig
