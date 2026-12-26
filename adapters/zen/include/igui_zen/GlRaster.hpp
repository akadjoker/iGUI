#pragma once

#include <ct/hashmap.hpp>
#include <igui/widgets/Retained.hpp>
#include <stdint.h>

namespace ig
{
namespace zen
{

// Draws the retained DrawData with OpenGL 3.3 core or OpenGL ES 3.0: one shader, one vertex and
// index buffer per pass, a draw call per command with its clip as a scissor.
// Textures live on the GPU; a TextureHandle holds the GL texture name.
// Every call needs the window's GL context to be current.
class GlRaster
{
public:
    ~GlRaster();
    // Frees the GPU objects. Needs the context current; the destructor calls it too.
    void shutdown();

    // Loads the GL functions and builds the shader and buffers. False when the
    // context is too old.
    bool init(void* (*procAddress)(const char* name));
    bool ready() const
    {
        return program_ != 0;
    }

    ig::retained::TextureHandle createTexture(int width, int height, const unsigned char* rgba);
    // A texture that is white with a coverage in alpha (a font page) from one byte a pixel: kept by the driver as one byte too.
    ig::retained::TextureHandle createTextureA8(int width, int height, const unsigned char* alpha);
    bool updateTextureA8(ig::retained::TextureHandle texture, const unsigned char* alpha, int width, int height);
    void destroyTexture(ig::retained::TextureHandle texture);
    bool updateTexture(ig::retained::TextureHandle texture, const unsigned char* rgba, int width,
            int height);

    // Clears the framebuffer to background (0xAARRGGBB) and draws every pass.
    void render(ig::retained::DrawData& data, int width, int height, uint32_t background);

    // true: render() draws into an RGBA8 framebuffer object of the size asked for (made on first use) instead of the window's, and
    // readPixels() reads that one: a screenshot of a window that is never shown. Default false.
    // `samples` (0: none) asks for a multisampled target like the window's own (msaa), resolved into a single sample target on read.
    void setOffscreen(bool on, int samples = 0)
    {
        offscreen_ = on;
        wantSamples_ = samples;
    }

    // With setOffscreen(true): the target keeps the last frame, and render() draws only the rectangle where the new one differs (Chrome's
    // viz::DirectRenderer: the root damage rectangle). When the draw lists are not those of the last frame, that is everything; when they
    // are, it is what the native draw callbacks say of themselves (NativeDamageFn). show() then puts the frame into the window.
    // The environment: ZEN_PARTIAL=0 draws every frame whole; ZEN_PARTIAL_CHECK=1 draws each frame both ways and reports a difference.
    void setPartial(bool on);
    bool partial() const
    {
        return partial_ && offscreen_;
    }
    // The windows other than the main one share one target, drawn whole each time (0: the main one's target, 1: the others').
    void selectTarget(int which);
    // Copies the frame into the window's framebuffer: the part that changed since the window's buffer was shown, `age` swaps ago (0: not
    // known, all of it; window_buffer_age). `changed`: x, y, w, h of what differs from the last frame shown (window_swap_damage).
    void show(int age, int changed[4]);
    // Frames of render(), and of these the ones that drew a part and the ones that drew nothing.
    struct PartialStats
    {
        uint64_t frames = 0, part = 0, none = 0, pixels = 0;
    };
    const PartialStats& partialStats() const
    {
        return partialStats_;
    }

    // With setOffscreen(true): makes the target for a window of this size now and says whether the driver completed it (a
    // multisampled one that it cannot complete is made single sample). false: offscreen drawing is not possible here and
    // render() draws nothing. Without setOffscreen it is true.
    bool prepareOffscreen(int width, int height);

    // Reads the framebuffer back as 0xAARRGGBB, top row first.
    void readPixels(uint32_t* dst, int width, int height) const;

    // Native draw callbacks (ig::retained::DrawList::addNativeCallback) are run by render() at their place in the draw order,
    // with the GL state described in docs/DRAW-CALLBACK.md. The multisample count of the target they draw into: the offscreen
    // target's, or the window framebuffer's as the context reported it at init().
    int targetSamples() const
    {
        return offscreen_ ? samples_ : windowSamples_;
    }
    ig::retained::NativeBackend nativeBackend() const
    {
        return program_ ? (es_ ? ig::retained::NativeBackend::OpenGLES3 : ig::retained::NativeBackend::OpenGL33Core)
                        : ig::retained::NativeBackend::None;
    }

    const char* renderer() const;
    // The context version that init() found, and whether it is an OpenGL ES context.
    int versionMajor() const
    {
        return major_;
    }
    int versionMinor() const
    {
        return minor_;
    }
    bool es() const
    {
        return es_;
    }

private:
    struct Size
    {
        int width = 0;
        int height = 0;
        uint64_t updated = 0;   // counts the times its pixels were given
        bool alphaOnly = false; // a one-byte texture read as white with that alpha (the font atlas pages)
    };

    bool offscreen_ = false;
    int wantSamples_ = 0;
    bool offscreenFailed_ = false;
    int samples_ = 0;        // what the offscreen target really has
    unsigned fbo_ = 0;       // drawn into (multisampled when samples_ > 0)
    unsigned rbo_ = 0;
    mutable unsigned resolveFbo_ = 0; // samples_ > 0: the single sample copy that readPixels() reads
    unsigned resolveRbo_ = 0;
    int fboWidth_ = 0;
    int fboHeight_ = 0;
    bool bindTarget(int width, int height); // false: no offscreen target could be made
    struct Box // framebuffer pixels, origin bottom left
    {
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        bool empty() const
        {
            return x1 <= x0 || y1 <= y0;
        }
        void join(const Box& b);
        Box cut(const Box& b) const;
    };
    enum
    {
        MaxAge = 4
    };
    // What there is of each target; the one in use is in the members above and in now_.
    struct Kept
    {
        uint64_t hash = 0;     // of the draw data the target holds
        bool valid = false;    // the target holds a frame
        Box pending;           // what was drawn since the last show()
        Box history[MaxAge];   // what each of the last shows changed, the latest first
        int shown = 0;         // how many of them there are
    } now_;
    struct Target
    {
        unsigned fbo = 0, rbo = 0, resolveFbo = 0, resolveRbo = 0;
        int width = 0, height = 0, samples = 0;
        Kept kept;
    } other_;
    int target_ = 0;
    bool partial_ = false, partialCheck_ = false;
    Box draw_; // what this render() draws
    PartialStats partialStats_;
    bool resolveKnown_ = false, resolveFirst_ = false; // the target cannot be resolved straight into the window (show)
    uint64_t hashOf(const ig::retained::DrawData& data, uint32_t background) const;
    struct Place;
    Box nativeDamage(const ig::retained::DrawData& data, int width, int height) const;
    void fillInfo(ig::retained::NativeDrawInfo& info, const ig::retained::DrawList::Special& special, const Place& place, int width, int height,
            const ig::retained::DrawData& data) const;
    void checkShown(int age, const Box& latest);
    void drawInto(ig::retained::DrawData& data, int width, int height, uint32_t background);
    int windowSamples_ = 0;
    // One native draw callback: the clean state it is entered with, the call, and the state put back.
    void runNative(const ig::retained::DrawList::Special& special, const Place& place, int width, int height, ig::retained::DrawData& data);
    uint64_t updates_ = 0;
    int major_ = 0;
    int minor_ = 0;
    bool es_ = false;
    unsigned program_ = 0;
    unsigned vao_ = 0;
    unsigned vbo_ = 0;
    unsigned ibo_ = 0;
    unsigned whiteTexture_ = 0;
    unsigned cbVao_ = 0; // the empty vertex array a native draw callback is entered with
    // Meshes drawn by reference (ig::retained::Mesh): the geometry of each on the GPU, sent again when its revision is not the one kept, forgotten when
    // the mesh is destroyed or has not been drawn for a while.
    struct GpuMesh
    {
        unsigned vao = 0, vbo = 0, ibo = 0;
        uint32_t revision = 0;
        uint32_t indexCount = 0;
        uint64_t lastFrame = 0;
    };
    ct::HashMap<uint64_t, GpuMesh> meshes_;
    uint64_t renderFrame_ = 0;
    GpuMesh* gpuMesh(const ig::retained::Mesh& mesh);
    void dropMesh(uint64_t id);
    void dropMeshes();
public:
    /// How many meshes the renderer keeps on the GPU, and how many bytes of vertices and indices were sent for them in the last frame (a test or a host looks at them).
    int meshCount() const
    {
        return static_cast<int>(meshes_.size());
    }
    size_t meshBytesSent() const
    {
        return meshBytesSent_;
    }
private:
    size_t meshBytesSent_ = 0;
    int uRotation_ = -1;
    int uTranslate_ = -1;
    int uInvDisplay_ = -1;
    int uTexture_ = -1;
    int uRoundCount_ = -1;
    int uRoundRect_ = -1;
    int uRoundRadii_ = -1;
    int uAaWidth_ = -1;
    int uAlphaOnly_ = -1;
    // the last texture looked up for uAlphaOnly (a frame's commands go through a few textures): reset when a texture is updated or destroyed
    uintptr_t lastTexture_ = 0;
    int lastAlphaOnly_ = 0;
    void setAlphaOnly(ig::retained::TextureHandle texture, int& current);
    ct::HashMap<uintptr_t, Size> sizes_;
};

} // namespace zen
} // namespace ig
