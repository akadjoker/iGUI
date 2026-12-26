#include <igui_zen/GlRaster.hpp>

#ifdef __EMSCRIPTEN__
#include <GLES3/gl3.h>
#else
#include <glad/gl.h>
#endif

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace ig
{
namespace zen
{

namespace
{

const char* const kVertexShader = R"(
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUv;
layout(location = 2) in vec4 aColor;
uniform mat2 uRotation;   // camera rotation and scale
uniform vec2 uTranslate;  // camera translation, in logical pixels
uniform vec2 uInvDisplay; // 1 / logical display size
out vec2 vUv;
out vec4 vColor;
out highp vec2 vPos;
void main()
{
    vec2 p = uRotation * aPos + uTranslate;
    gl_Position = vec4(p.x * uInvDisplay.x * 2.0 - 1.0, 1.0 - p.y * uInvDisplay.y * 2.0, 0.0, 1.0);
    vUv = aUv;
    vColor = aColor;
    vPos = aPos;
}
)";

const char* const kFragmentShader = R"(
precision mediump float;
in vec2 vUv;
in vec4 vColor;
in highp vec2 vPos;
uniform sampler2D uTexture;
// Rounded clips of the command (DrawCmd::roundClips): centre and half size of each rectangle, and
// its corner radii (top-left, top-right, bottom-right, bottom-left). uAaWidth is one framebuffer
// pixel in the DrawList's units.
uniform int uRoundCount;
uniform highp vec4 uRoundRect[4];
uniform highp vec4 uRoundRadii[4];
uniform highp float uAaWidth;
// 1: the texture is a one-byte page (GL_R8: the font atlas pages) that holds only coverage, and the texel is white with that alpha. Not a
// texture swizzle: WebGL 2 has none (GL_TEXTURE_SWIZZLE_* is an INVALID_ENUM there, and every page then read as (r, 0, 0, 1): a window drawn all in red).
uniform int uAlphaOnly;
out vec4 fragColor;
void main()
{
    float coverage = 1.0;
    for (int i = 0; i < 4; ++i)
    {
        if (i >= uRoundCount) break;
        highp vec2 p = vPos - uRoundRect[i].xy;
        highp vec4 r = uRoundRadii[i];
        highp float radius = p.x < 0.0 ? (p.y < 0.0 ? r.x : r.w) : (p.y < 0.0 ? r.y : r.z);
        highp vec2 q = abs(p) - uRoundRect[i].zw + radius;
        highp float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
        coverage *= clamp(0.5 - d / uAaWidth, 0.0, 1.0);
    }
    vec4 texel = texture(uTexture, vUv);
    if (uAlphaOnly != 0) texel = vec4(1.0, 1.0, 1.0, texel.r);
    fragColor = vColor * texel;
    fragColor.a *= coverage;
}
)";

// The same GLSL body serves both profiles: desktop 3.3 core and ES 3.0 differ only in the version
// line (the ES fragment shader also needs a default precision, which core ignores).
unsigned compile(unsigned type, const char* source, bool es)
{
    const char* sources[2] = { es ? "#version 300 es\n" : "#version 330 core\n", source };
    const unsigned shader = glCreateShader(type);
    glShaderSource(shader, 2, sources, nullptr);
    glCompileShader(shader);
    int ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok)
    {
        char log[1024];
        glGetShaderInfoLog(shader, sizeof log, nullptr, log);
        fprintf(stderr, "[GlRaster] shader: %s\n", log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

// Whether every pixel is white (what the font atlas is: white, the coverage in alpha).
bool allWhite(const unsigned char* rgba, size_t pixels)
{
    for (size_t i = 0; i < pixels; ++i)
        if ((rgba[i * 4u] & rgba[i * 4u + 1u] & rgba[i * 4u + 2u]) != 255u) return false;
    return true;
}

// (Such a texture is kept in the driver as one byte a pixel, a quarter of the memory, and the fragment shader reads it as (1, 1, 1, red), the
// same texel: uAlphaOnly, set for each command from Size::alphaOnly. There is no texture swizzle here: WebGL 2 does not have one.)

// The alpha of every pixel, in a buffer of its own (freed by the caller).
unsigned char* alphaBytes(const unsigned char* rgba, size_t pixels)
{
    unsigned char* out = new unsigned char[pixels];
    for (size_t i = 0; i < pixels; ++i) out[i] = rgba[i * 4u + 3u];
    return out;
}

unsigned uploadRgba(int width, int height, const unsigned char* rgba, bool* alphaOnly = nullptr)
{
    unsigned texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    const size_t pixels = static_cast<size_t>(width) * static_cast<size_t>(height);
    if (alphaOnly && allWhite(rgba, pixels))
    {
        unsigned char* alpha = alphaBytes(rgba, pixels);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, width, height, 0, GL_RED, GL_UNSIGNED_BYTE, alpha);
        delete[] alpha;
        *alphaOnly = true;
    }
    else
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return texture;
}

} // namespace

GlRaster::~GlRaster()
{
    shutdown();
}

void GlRaster::shutdown()
{
    if (!program_) return;
    dropMeshes();
    glDeleteTextures(1, &whiteTexture_);
    glDeleteBuffers(1, &vbo_);
    glDeleteBuffers(1, &ibo_);
    glDeleteVertexArrays(1, &vao_);
    if (cbVao_) glDeleteVertexArrays(1, &cbVao_);
    cbVao_ = 0;
    glDeleteProgram(program_);
    if (fbo_)
    {
        glDeleteFramebuffers(1, &fbo_);
        glDeleteRenderbuffers(1, &rbo_);
        fbo_ = rbo_ = 0;
        if (resolveFbo_)
        {
            glDeleteFramebuffers(1, &resolveFbo_);
            glDeleteRenderbuffers(1, &resolveRbo_);
            resolveFbo_ = resolveRbo_ = 0;
        }
    }
    if (other_.fbo)
    {
        glDeleteFramebuffers(1, &other_.fbo);
        glDeleteRenderbuffers(1, &other_.rbo);
        glDeleteFramebuffers(1, &other_.resolveFbo);
        glDeleteRenderbuffers(1, &other_.resolveRbo);
        other_ = Target();
    }
    now_ = Kept();
    program_ = 0;
}

#ifndef __EMSCRIPTEN__
namespace
{
// glad calls its loader as a function that returns a function pointer; the platform's returns
// void*. Calling one through a pointer of the other type is undefined (the function sanitizer says
// so on every load): a function of glad's own type forwards to the platform's.
void* (*gProcAddress)(const char* name) = nullptr;
GLADapiproc procThunk(const char* name)
{
    return reinterpret_cast<GLADapiproc>(gProcAddress(name));
}
} // namespace
#endif

bool GlRaster::init(void* (*procAddress)(const char* name))
{
#ifdef __EMSCRIPTEN__
    (void) procAddress; // WebGL 2 functions are linked directly
#else
    gProcAddress = procAddress;
    const bool loaded = gladLoadGL(procThunk) != 0;
    gProcAddress = nullptr;
    if (!loaded) return false;
#endif
    glGetIntegerv(GL_MAJOR_VERSION, &major_);
    glGetIntegerv(GL_MINOR_VERSION, &minor_);
    glGetIntegerv(GL_SAMPLES, &windowSamples_); // of the window's own framebuffer (the one bound now)
    const char* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    es_ = version && strncmp(version, "OpenGL ES", 9) == 0;
    if (major_ < 3 || (!es_ && major_ == 3 && minor_ < 3)) return false;

    const unsigned vs = compile(GL_VERTEX_SHADER, kVertexShader, es_);
    const unsigned fs = compile(GL_FRAGMENT_SHADER, kFragmentShader, es_);
    if (!vs || !fs)
    {
        // One can compile while the other fails, and the context keeps it alive
        // until it is deleted: shutdown() has no program to clean up here.
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return false;
    }
    program_ = glCreateProgram();
    glAttachShader(program_, vs);
    glAttachShader(program_, fs);
    glLinkProgram(program_);
    glDeleteShader(vs);
    glDeleteShader(fs);
    int ok = 0;
    glGetProgramiv(program_, GL_LINK_STATUS, &ok);
    if (!ok)
    {
        glDeleteProgram(program_);
        program_ = 0;
        return false;
    }
    uRotation_ = glGetUniformLocation(program_, "uRotation");
    uTranslate_ = glGetUniformLocation(program_, "uTranslate");
    uInvDisplay_ = glGetUniformLocation(program_, "uInvDisplay");
    uTexture_ = glGetUniformLocation(program_, "uTexture");
    uRoundCount_ = glGetUniformLocation(program_, "uRoundCount");
    uRoundRect_ = glGetUniformLocation(program_, "uRoundRect");
    uRoundRadii_ = glGetUniformLocation(program_, "uRoundRadii");
    uAaWidth_ = glGetUniformLocation(program_, "uAaWidth");
    uAlphaOnly_ = glGetUniformLocation(program_, "uAlphaOnly");

    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glGenBuffers(1, &ibo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo_);
    const GLsizei stride = sizeof(ig::retained::DrawVertex);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, stride,
            reinterpret_cast<void*>(offsetof(ig::retained::DrawVertex, x)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, stride,
            reinterpret_cast<void*>(offsetof(ig::retained::DrawVertex, u)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, stride,
            reinterpret_cast<void*>(offsetof(ig::retained::DrawVertex, color)));
    glBindVertexArray(0);

    const unsigned char white[4] = { 255, 255, 255, 255 };
    whiteTexture_ = uploadRgba(1, 1, white);
    return true;
}

const char* GlRaster::renderer() const
{
    return reinterpret_cast<const char*>(glGetString(GL_RENDERER));
}

ig::retained::TextureHandle GlRaster::createTexture(int width, int height,
        const unsigned char* rgba)
{
    ig::retained::TextureHandle handle;
    if (width <= 0 || height <= 0) return handle;
    bool alphaOnly = false;
    const unsigned texture = uploadRgba(width, height, rgba, &alphaOnly);
    handle.value = texture;
    Size size;
    size.width = width;
    size.height = height;
    size.updated = ++updates_;
    size.alphaOnly = alphaOnly;
    sizes_[handle.value] = size;
    lastTexture_ = 0;
    return handle;
}

ig::retained::TextureHandle GlRaster::createTextureA8(int width, int height, const unsigned char* alpha)
{
    ig::retained::TextureHandle handle;
    if (width <= 0 || height <= 0) return handle;
    unsigned texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, width, height, 0, GL_RED, GL_UNSIGNED_BYTE, alpha);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    handle.value = texture;
    Size size;
    size.width = width;
    size.height = height;
    size.updated = ++updates_;
    size.alphaOnly = true;
    sizes_[handle.value] = size;
    lastTexture_ = 0;
    return handle;
}

bool GlRaster::updateTextureA8(ig::retained::TextureHandle handle, const unsigned char* alpha, int width, int height)
{
    Size* size = handle ? sizes_.find(handle.value) : nullptr;
    if (!size || !size->alphaOnly || width <= 0 || height <= 0) return false;
    glBindTexture(GL_TEXTURE_2D, static_cast<unsigned>(handle.value));
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (size->width == width && size->height == height)
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RED, GL_UNSIGNED_BYTE, alpha);
    else
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, width, height, 0, GL_RED, GL_UNSIGNED_BYTE, alpha);
    size->width = width;
    size->height = height;
    size->updated = ++updates_;
    return true;
}

void GlRaster::destroyTexture(ig::retained::TextureHandle handle)
{
    if (!handle) return;
    const unsigned texture = static_cast<unsigned>(handle.value);
    glDeleteTextures(1, &texture);
    sizes_.erase(handle.value);
    lastTexture_ = 0;
}

bool GlRaster::updateTexture(ig::retained::TextureHandle handle, const unsigned char* rgba,
        int width, int height)
{
    Size* size = handle ? sizes_.find(handle.value) : nullptr;
    if (!size || width <= 0 || height <= 0) return false;
    glBindTexture(GL_TEXTURE_2D, static_cast<unsigned>(handle.value));
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    const size_t pixels = static_cast<size_t>(width) * static_cast<size_t>(height);
    const bool white = allWhite(rgba, pixels);
    if (size->alphaOnly && white)
    {
        // still white: one byte a pixel, as it was made
        unsigned char* alpha = alphaBytes(rgba, pixels);
        if (size->width == width && size->height == height)
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RED, GL_UNSIGNED_BYTE, alpha);
        else
            glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, width, height, 0, GL_RED, GL_UNSIGNED_BYTE, alpha);
        delete[] alpha;
    }
    else if (size->alphaOnly)
    {
        // no longer white: whole pixels, read as they are
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        size->alphaOnly = false;
    }
    else if (size->width == width && size->height == height)
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    else
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    size->width = width;
    size->height = height;
    size->updated = ++updates_;
    lastTexture_ = 0; // (the page may have stopped being a one-byte one)
    return true;
}

bool GlRaster::bindTarget(int width, int height)
{
    if (!offscreen_)
    {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return true;
    }
    if (offscreenFailed_ || width <= 0 || height <= 0) return false;
    if (!fbo_ || width != fboWidth_ || height != fboHeight_)
    {
        if (!fbo_)
        {
            glGenFramebuffers(1, &fbo_);
            glGenRenderbuffers(1, &rbo_);
            glGenFramebuffers(1, &resolveFbo_);
            glGenRenderbuffers(1, &resolveRbo_);
            int maxSamples = 0;
            glGetIntegerv(GL_MAX_SAMPLES, &maxSamples);
            samples_ = wantSamples_ < maxSamples ? wantSamples_ : maxSamples;
        }
        // The samples asked for first; a driver that cannot complete that target (a software one may lack the multisample
        // storage or the resolve) gets a single sample one; if that is not complete either, offscreen drawing is not possible.
        for (;;)
        {
            glBindRenderbuffer(GL_RENDERBUFFER, rbo_);
            if (samples_ > 0)
                glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples_, GL_RGBA8, width, height);
            else
                glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, width, height);
            glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rbo_);
            bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
            if (samples_ > 0)
            {
                glBindRenderbuffer(GL_RENDERBUFFER, resolveRbo_);
                glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, width, height);
                glBindFramebuffer(GL_FRAMEBUFFER, resolveFbo_);
                glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, resolveRbo_);
                complete = complete && glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
            }
            if (complete) break;
            if (samples_ > 0)
            {
                fprintf(stderr, "[GlRaster] offscreen target with %d samples is not complete, trying a single sample one\n", samples_);
                samples_ = 0;
                continue;
            }
            fprintf(stderr, "[GlRaster] the offscreen framebuffer (RGBA8, %dx%d) is not complete on this driver\n", width, height);
            offscreenFailed_ = true;
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            return false;
        }
        fboWidth_ = width;
        fboHeight_ = height;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    return true;
}

bool GlRaster::prepareOffscreen(int width, int height)
{
    return bindTarget(width, height);
}

// Where a command falls in the framebuffer.
struct GlRaster::Place
{
    float cosine = 1, sine = 0, translateX = 0, translateY = 0; // the camera of its pass
    float scaleX = 1, scaleY = 1;                               // logical units to framebuffer pixels
    int scissor[4] = { 0, 0, 0, 0 };                            // its clip: x, y, w, h, origin bottom left
    float clip[4] = { 0, 0, 0, 0 };                             // the same, x0, y0, x1, y1, origin top left

    void pass(const ig::retained::DrawPass& pass, const ig::retained::DrawData& data, int width, int height)
    {
        // The camera rotates and scales about its pivot, then moves.
        cosine = cosf(pass.camera.angle) * pass.camera.scale;
        sine = sinf(pass.camera.angle) * pass.camera.scale;
        const float pivotX = pass.camera.pivotX * data.displayWidth;
        const float pivotY = pass.camera.pivotY * data.displayHeight;
        const float offsetX = pass.camera.x - pivotX;
        const float offsetY = pass.camera.y - pivotY;
        translateX = cosine * offsetX - sine * offsetY + pivotX;
        translateY = sine * offsetX + cosine * offsetY + pivotY;
        scaleX = static_cast<float>(width) / data.displayWidth;
        scaleY = static_cast<float>(height) / data.displayHeight;
    }
    // false: nothing of the clip is in the framebuffer
    bool command(const ig::retained::DrawPass& pass, const ig::retained::Rect& box, int width, int height)
    {
        scissor[0] = scissor[1] = 0;
        scissor[2] = width;
        scissor[3] = height;
        clip[0] = clip[1] = clip[2] = clip[3] = 0;
        if (pass.camera.angle != 0.0f) return true;
        const float ax = (cosine * box.x + translateX) * scaleX, bx = (cosine * (box.x + box.w) + translateX) * scaleX;
        const float ay = (cosine * box.y + translateY) * scaleY, by = (cosine * (box.y + box.h) + translateY) * scaleY;
        const int fx = static_cast<int>(floorf(ax < bx ? ax : bx)), fy = static_cast<int>(floorf(ay < by ? ay : by));
        const int cx = static_cast<int>(ceilf(ax < bx ? bx : ax)), cy = static_cast<int>(ceilf(ay < by ? by : ay));
        const int x0 = fx < 0 ? 0 : fx, y0 = fy < 0 ? 0 : fy, x1 = cx > width ? width : cx, y1 = cy > height ? height : cy;
        if (x1 <= x0 || y1 <= y0) return false;
        scissor[0] = x0;
        scissor[1] = height - y1; // GL's origin is the bottom left
        scissor[2] = x1 - x0;
        scissor[3] = y1 - y0;
        clip[0] = static_cast<float>(x0);
        clip[1] = static_cast<float>(y0);
        clip[2] = static_cast<float>(x1);
        clip[3] = static_cast<float>(y1);
        return true;
    }
};

void GlRaster::fillInfo(ig::retained::NativeDrawInfo& info, const ig::retained::DrawList::Special& special, const Place& place, int width, int height,
        const ig::retained::DrawData& data) const
{
    const float ax = (place.cosine * special.rect.x + place.translateX) * place.scaleX;
    const float ay = (place.cosine * special.rect.y + place.translateY) * place.scaleY;
    const float bx = (place.cosine * (special.rect.x + special.rect.w) + place.translateX) * place.scaleX;
    const float by = (place.cosine * (special.rect.y + special.rect.h) + place.translateY) * place.scaleY;
    const float fbRect[4] = { ax < bx ? ax : bx, ay < by ? ay : by, ax < bx ? bx : ax, ay < by ? by : ay };
    const float* fbClip = place.clip;
    const float camera[3] = { place.cosine, place.translateX, place.translateY };
    info.user = special.user;
    info.backend = static_cast<int>(nativeBackend());
    info.framebufferWidth = width;
    info.framebufferHeight = height;
    info.samples = targetSamples();
    info.pixelScaleX = static_cast<float>(width) / data.displayWidth;
    info.pixelScaleY = static_cast<float>(height) / data.displayHeight;
    info.rect = { fbRect[0], fbRect[1], fbRect[2] - fbRect[0], fbRect[3] - fbRect[1] };
    info.clip = { fbClip[0], fbClip[1], fbClip[2] - fbClip[0], fbClip[3] - fbClip[1] };
    const int rx0 = static_cast<int>(floorf(fbRect[0])), rx1 = static_cast<int>(ceilf(fbRect[2]));
    const int ry0 = static_cast<int>(floorf(fbRect[1])), ry1 = static_cast<int>(ceilf(fbRect[3]));
    info.rectGl[0] = rx0;
    info.rectGl[1] = height - ry1;
    info.rectGl[2] = rx1 - rx0;
    info.rectGl[3] = ry1 - ry0;
    for (int i = 0; i < 4; ++i) info.scissorGl[i] = place.scissor[i];
    // logical units to clip space, with the camera (scale and translation; a rotating camera never gets here)
    const float invW = 1.0f / data.displayWidth, invH = 1.0f / data.displayHeight;
    info.projection[0] = 2.0f * camera[0] * invW;
    info.projection[5] = -2.0f * camera[0] * invH;
    info.projection[10] = 1.0f;
    info.projection[12] = 2.0f * camera[1] * invW - 1.0f;
    info.projection[13] = 1.0f - 2.0f * camera[2] * invH;
    info.projection[15] = 1.0f;
    // framebuffer pixels (top left origin) to clip space
    info.pixelProjection[0] = 2.0f / static_cast<float>(width);
    info.pixelProjection[5] = -2.0f / static_cast<float>(height);
    info.pixelProjection[10] = 1.0f;
    info.pixelProjection[12] = -1.0f;
    info.pixelProjection[13] = 1.0f;
    info.pixelProjection[15] = 1.0f;
    info.restoreState = special.restoreState;

}

// A native draw callback (docs/DRAW-CALLBACK.md). Entered with: the target bound and its viewport (0, 0, width, height); the
// scissor test on with the box of the clip; blend on (source alpha, one minus source alpha; colour and alpha as iGUI draws them);
// depth, stencil and face culling off; every colour channel written; and NOTHING of iGUI's objects bound: program 0, a vertex array
// of its own that is empty (made new for each call), no array buffer, texture unit 0 with no 2D texture. Left: with restoreState,
// all of that put back (and the callback may have changed any of it); without it the callback must have left the target, the viewport,
// the scissor, the blend, depth, stencil, culling and colour mask states, and the active texture unit as it found them. The program,
// vertex array, buffer and texture bindings iGUI uses it always binds again (they were cleared to enter).
void GlRaster::runNative(const ig::retained::DrawList::Special& special, const Place& place, int width, int height, ig::retained::DrawData& data)
{
    ig::retained::NativeDrawInfo info;
    fillInfo(info, special, place, width, height, data);
    const Box drawn = draw_.cut({ place.scissor[0], place.scissor[1], place.scissor[0] + place.scissor[2], place.scissor[1] + place.scissor[3] });
    const int scissor[4] = { drawn.x0, drawn.y0, drawn.x1 - drawn.x0, drawn.y1 - drawn.y0 };
    for (int i = 0; i < 4; ++i) info.damageGl[i] = scissor[i];

    // the clean state it is entered with
    if (cbVao_) glDeleteVertexArrays(1, &cbVao_);
    glGenVertexArrays(1, &cbVao_);
    glUseProgram(0);
    glBindVertexArray(cbVao_);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);

    special.fn(info);
    ++data.stats.nativeCallbacks;

    if (special.restoreState)
    {
        glBindFramebuffer(GL_FRAMEBUFFER, offscreen_ ? fbo_ : 0u);
        glViewport(0, 0, width, height);
        glEnable(GL_SCISSOR_TEST);
        glScissor(scissor[0], scissor[1], scissor[2], scissor[3]);
        glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_ADD);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_STENCIL_TEST);
        glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
        glDisable(GL_POLYGON_OFFSET_FILL);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glActiveTexture(GL_TEXTURE0);
    }
    glUseProgram(program_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
}

// uAlphaOnly for the texture the next draw samples (a one-byte page or not), written only when it changes
void GlRaster::setAlphaOnly(ig::retained::TextureHandle texture, int& current)
{
    int want = 0;
    if (texture)
    {
        if (texture.value == lastTexture_) want = lastAlphaOnly_;
        else
        {
            const Size* size = sizes_.find(texture.value);
            want = size && size->alphaOnly ? 1 : 0;
            lastTexture_ = texture.value;
            lastAlphaOnly_ = want;
        }
    }
    if (want != current)
    {
        glUniform1i(uAlphaOnly_, want);
        current = want;
    }
}

GlRaster::GpuMesh* GlRaster::gpuMesh(const ig::retained::Mesh& mesh)
{
    GpuMesh* g = meshes_.find(mesh.id());
    if (!g)
    {
        GpuMesh fresh;
        glGenVertexArrays(1, &fresh.vao);
        glGenBuffers(1, &fresh.vbo);
        glGenBuffers(1, &fresh.ibo);
        glBindVertexArray(fresh.vao);
        glBindBuffer(GL_ARRAY_BUFFER, fresh.vbo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, fresh.ibo);
        const GLsizei stride = sizeof(ig::retained::DrawVertex);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(ig::retained::DrawVertex, x)));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(ig::retained::DrawVertex, u)));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, stride, reinterpret_cast<void*>(offsetof(ig::retained::DrawVertex, color)));
        meshes_[mesh.id()] = fresh;
        g = meshes_.find(mesh.id());
    }
    if (g->revision != mesh.revision() || g->indexCount != mesh.indices.size())
    {
        glBindVertexArray(g->vao);
        glBindBuffer(GL_ARRAY_BUFFER, g->vbo);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.vertices.size() * sizeof(ig::retained::DrawVertex)), mesh.vertices.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g->ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.indices.size() * sizeof(uint32_t)), mesh.indices.data(), GL_STATIC_DRAW);
        g->revision = mesh.revision();
        g->indexCount = static_cast<uint32_t>(mesh.indices.size());
        meshBytesSent_ += mesh.vertices.size() * sizeof(ig::retained::DrawVertex) + mesh.indices.size() * sizeof(uint32_t);
    }
    return g;
}

void GlRaster::dropMesh(uint64_t id)
{
    GpuMesh* g = meshes_.find(id);
    if (!g) return;
    glDeleteVertexArrays(1, &g->vao);
    glDeleteBuffers(1, &g->vbo);
    glDeleteBuffers(1, &g->ibo);
    meshes_.erase(id);
}

void GlRaster::dropMeshes()
{
    ct::Vector<uint64_t> ids;
    for (auto it = meshes_.begin(); it != meshes_.end(); ++it) ids.push_back(it->key);
    for (size_t i = 0; i < ids.size(); ++i) dropMesh(ids[i]);
}

void GlRaster::render(ig::retained::DrawData& data, int width, int height, uint32_t background)
{
    data.stats.reset();
    meshBytesSent_ = 0;
    ++renderFrame_;
    {
        // the meshes that were destroyed since the last frame, and the ones that were not drawn for two seconds of frames
        ct::Vector<uint64_t> released;
        ig::retained::TakeReleasedMeshes(released);
        for (size_t i = 0; i < released.size(); ++i) dropMesh(released[i]);
        if (!meshes_.empty() && renderFrame_ % 64 == 0)
        {
            ct::Vector<uint64_t> stale;
            for (auto it = meshes_.begin(); it != meshes_.end(); ++it)
                if (renderFrame_ - it->value.lastFrame > 600) stale.push_back(it->key);
            for (size_t i = 0; i < stale.size(); ++i) dropMesh(stale[i]);
        }
    }
    const unsigned hadFbo = fbo_;
    const int hadWidth = fboWidth_, hadHeight = fboHeight_;
    if (!bindTarget(width, height)) return;
    const Box all{ 0, 0, width, height };
    draw_ = all;
    if (partial())
    {
        const uint64_t hash = hashOf(data, background);
        if (!hadFbo || hadWidth != width || hadHeight != height)
            now_ = Kept();
        else if (now_.valid && now_.hash == hash && target_ == 0)
            draw_ = nativeDamage(data, width, height).cut(all);
        now_.hash = hash;
        now_.valid = true;
        now_.pending.join(draw_);
        ++partialStats_.frames;
        if (draw_.empty())
        {
            ++partialStats_.none;
            if (!partialCheck_) return;
            draw_ = Box();
        }
        else if (draw_.x0 || draw_.y0 || draw_.x1 != width || draw_.y1 != height)
            ++partialStats_.part;
        partialStats_.pixels += draw_.empty() ? 0 : static_cast<uint64_t>(draw_.x1 - draw_.x0) * (draw_.y1 - draw_.y0);
        if (partialCheck_)
        {
            const Box part = draw_;
            const size_t pixels = static_cast<size_t>(width) * height;
            ct::Vector<uint32_t> one, two;
            one.resize(pixels);
            two.resize(pixels);
            if (!part.empty()) drawInto(data, width, height, background);
            readPixels(one.data(), width, height);
            draw_ = all;
            bindTarget(width, height);
            drawInto(data, width, height, background);
            readPixels(two.data(), width, height);
            size_t wrong = 0, first = 0;
            for (size_t i = pixels; i-- > 0;)
                if (one[i] != two[i])
                {
                    ++wrong;
                    first = i;
                }
            if (wrong)
                fprintf(stderr, "[GlRaster] partial frame %llu: %zu pixels differ from the whole one, the first at %zu, %zu (drew %d,%d %d,%d)\n",
                        static_cast<unsigned long long>(renderFrame_), wrong, first % width, first / width, part.x0, height - part.y1, part.x1, height - part.y0);
            return;
        }
    }
    drawInto(data, width, height, background);
}

// Draws draw_ of the frame into the target bound.
void GlRaster::drawInto(ig::retained::DrawData& data, int width, int height, uint32_t background)
{
    glViewport(0, 0, width, height);
    const bool whole = draw_.x0 == 0 && draw_.y0 == 0 && draw_.x1 == width && draw_.y1 == height;
    if (whole)
        glDisable(GL_SCISSOR_TEST);
    else
    {
        glEnable(GL_SCISSOR_TEST);
        glScissor(draw_.x0, draw_.y0, draw_.x1 - draw_.x0, draw_.y1 - draw_.y0);
    }
    glClearColor(((background >> 16) & 0xff) / 255.0f, ((background >> 8) & 0xff) / 255.0f,
            (background & 0xff) / 255.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    if (!program_ || data.displayWidth <= 0.0f || data.displayHeight <= 0.0f) return;

    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_SCISSOR_TEST);
    glUseProgram(program_);
    glUniform1i(uTexture_, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(vao_);
    glUniform2f(uInvDisplay_, 1.0f / data.displayWidth, 1.0f / data.displayHeight);

    glUniform1i(uRoundCount_, 0);
    int roundsSet = 0; // rounded clips currently in the uniforms
    glUniform1i(uAlphaOnly_, 0);
    int alphaSet = 0; // uAlphaOnly as it is now; -1: unknown (a native callback has run)
    for (const ig::retained::DrawPass& pass: data.passes)
    {
        if (!pass.list || pass.list->commands().empty()) continue;
        const auto& vertices = pass.list->vertices();
        const auto& indices = pass.list->indices();

        Place place;
        place.pass(pass, data, width, height);
        const float cosine = place.cosine, sine = place.sine, translateX = place.translateX, translateY = place.translateY;
        const float rotation[4] = { cosine, sine, -sine, cosine }; // column major
        glUniformMatrix2fv(uRotation_, 1, GL_FALSE, rotation);
        glUniform2f(uTranslate_, translateX, translateY);
        // One framebuffer pixel, in the list's units (the rounded clips' anti-aliasing width).
        glUniform1f(uAaWidth_, 2.0f / ((place.scaleX + place.scaleY) * pass.camera.scale));

        glBindBuffer(GL_ARRAY_BUFFER, vbo_);
        glBufferData(GL_ARRAY_BUFFER,
                static_cast<GLsizeiptr>(vertices.size() * sizeof(ig::retained::DrawVertex)),
                vertices.data(), GL_STREAM_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo_);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                static_cast<GLsizeiptr>(indices.size() * sizeof(uint32_t)), indices.data(),
                GL_STREAM_DRAW);

        for (const ig::retained::DrawCmd& command: pass.list->commands())
        {
            const bool special = command.isSpecial();
            if (!special && (command.indexCount == 0 ||
                                    command.indexOffset + command.indexCount > indices.size()))
                continue;
            if (special && (pass.camera.angle != 0.0f || command.indexOffset >= pass.list->specials().size()))
                continue; // (a native callback is not run under a camera that rotates)
            if (!place.command(pass, command.clip, width, height)) continue;
            const Box seen = draw_.cut({ place.scissor[0], place.scissor[1], place.scissor[0] + place.scissor[2], place.scissor[1] + place.scissor[3] });
            if (seen.empty()) continue;
            glScissor(seen.x0, seen.y0, seen.x1 - seen.x0, seen.y1 - seen.y0);
            if (special)
            {
                const ig::retained::DrawList::Special& entry = pass.list->special(command);
                if (entry.mesh)
                {
                    // a mesh drawn by reference: its own buffers, moved by (dx, dy) (through the translation of the pass), no rounded clip
                    GpuMesh* g = gpuMesh(*entry.mesh);
                    g->lastFrame = renderFrame_;
                    glUniform2f(uTranslate_, translateX + cosine * entry.dx - sine * entry.dy, translateY + sine * entry.dx + cosine * entry.dy);
                    if (roundsSet > 0)
                    {
                        glUniform1i(uRoundCount_, 0);
                        roundsSet = 0;
                    }
                    glBindTexture(GL_TEXTURE_2D, entry.mesh->texture ? static_cast<unsigned>(entry.mesh->texture.value) : whiteTexture_);
                    setAlphaOnly(entry.mesh->texture, alphaSet);
                    glBindVertexArray(g->vao);
                    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(g->indexCount), GL_UNSIGNED_INT, nullptr);
                    glBindVertexArray(vao_);
                    glUniform2f(uTranslate_, translateX, translateY);
                    data.stats.drawCalls++;
                    continue;
                }
                runNative(entry, place, width, height, data);
                alphaSet = -1;
                continue;
            }
            if (command.roundClipCount > 0 || roundsSet > 0)
            {
                float rects[ig::retained::DrawCmd::MaxRoundClips * 4] = {};
                float radii[ig::retained::DrawCmd::MaxRoundClips * 4] = {};
                const int count = command.roundClipCount;
                for (int i = 0; i < count; ++i)
                {
                    const ig::retained::RoundClip& clip = command.roundClips[i];
                    rects[i * 4] = clip.rect.x + clip.rect.w * 0.5f;
                    rects[i * 4 + 1] = clip.rect.y + clip.rect.h * 0.5f;
                    rects[i * 4 + 2] = clip.rect.w * 0.5f;
                    rects[i * 4 + 3] = clip.rect.h * 0.5f;
                    for (int c = 0; c < 4; ++c) radii[i * 4 + c] = clip.radii[c];
                }
                glUniform1i(uRoundCount_, count);
                if (count > 0)
                {
                    glUniform4fv(uRoundRect_, count, rects);
                    glUniform4fv(uRoundRadii_, count, radii);
                }
                roundsSet = count;
            }
            glBindTexture(GL_TEXTURE_2D,
                    command.texture ? static_cast<unsigned>(command.texture.value) : whiteTexture_);
            setAlphaOnly(command.texture, alphaSet);
            glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(command.indexCount), GL_UNSIGNED_INT,
                    reinterpret_cast<void*>(
                            static_cast<uintptr_t>(command.indexOffset) * sizeof(uint32_t)));
            data.stats.drawCalls++;
        }
    }
    glBindVertexArray(0);
    glDisable(GL_SCISSOR_TEST);
}

void GlRaster::Box::join(const Box& b)
{
    if (b.empty()) return;
    if (empty())
    {
        *this = b;
        return;
    }
    if (b.x0 < x0) x0 = b.x0;
    if (b.y0 < y0) y0 = b.y0;
    if (b.x1 > x1) x1 = b.x1;
    if (b.y1 > y1) y1 = b.y1;
}

GlRaster::Box GlRaster::Box::cut(const Box& b) const
{
    return { x0 > b.x0 ? x0 : b.x0, y0 > b.y0 ? y0 : b.y0, x1 < b.x1 ? x1 : b.x1, y1 < b.y1 ? y1 : b.y1 };
}

namespace
{
struct Hash
{
    uint64_t value = 0x9e3779b97f4a7c15ull;
    void word(uint64_t w)
    {
        value = (value ^ w) * 0xff51afd7ed558ccdull;
        value ^= value >> 32;
    }
    void bytes(const void* data, size_t size)
    {
        const unsigned char* at = static_cast<const unsigned char*>(data);
        word(size);
        for (; size >= 8; size -= 8, at += 8)
        {
            uint64_t w;
            memcpy(&w, at, 8);
            word(w);
        }
        uint64_t rest = 0;
        memcpy(&rest, at, size);
        word(rest);
    }
    void number(float f)
    {
        uint32_t w;
        memcpy(&w, &f, 4);
        word(w);
    }
    void rect(const ig::retained::Rect& r)
    {
        number(r.x);
        number(r.y);
        number(r.w);
        number(r.h);
    }
};
} // namespace

// Of everything the frame is drawn from but what its native callbacks draw: the same hash, the same pixels around them.
uint64_t GlRaster::hashOf(const ig::retained::DrawData& data, uint32_t background) const
{
    Hash hash;
    hash.word(background);
    hash.number(data.displayWidth);
    hash.number(data.displayHeight);
    const auto texture = [&](ig::retained::TextureHandle handle) {
        const Size* size = handle ? sizes_.find(handle.value) : nullptr;
        hash.word(handle ? handle.value : 0);
        hash.word(size ? size->updated : 0);
    };
    for (const ig::retained::DrawPass& pass: data.passes)
    {
        if (!pass.list || pass.list->commands().empty()) continue;
        const float camera[6] = { pass.camera.x, pass.camera.y, pass.camera.scale, pass.camera.angle, pass.camera.pivotX, pass.camera.pivotY };
        hash.bytes(camera, sizeof camera);
        hash.bytes(pass.list->vertices().data(), pass.list->vertices().size() * sizeof(ig::retained::DrawVertex));
        hash.bytes(pass.list->indices().data(), pass.list->indices().size() * sizeof(uint32_t));
        for (const ig::retained::DrawCmd& command: pass.list->commands())
        {
            hash.rect(command.clip);
            hash.word(static_cast<uint64_t>(command.indexOffset) << 32 | command.indexCount);
            hash.word(static_cast<uint64_t>(static_cast<int64_t>(command.roundClipCount)));
            if (command.isSpecial())
            {
                if (command.indexOffset >= pass.list->specials().size()) continue;
                const ig::retained::DrawList::Special& special = pass.list->special(command);
                hash.word(reinterpret_cast<uintptr_t>(special.fn));
                hash.word(reinterpret_cast<uintptr_t>(special.user));
                hash.rect(special.rect);
                if (special.mesh)
                {
                    hash.word(special.mesh->id());
                    hash.word(special.mesh->revision());
                    hash.number(special.dx);
                    hash.number(special.dy);
                    texture(special.mesh->texture);
                }
                continue;
            }
            texture(command.texture);
            for (int i = 0; i < command.roundClipCount; ++i)
            {
                hash.rect(command.roundClips[i].rect);
                for (int c = 0; c < 4; ++c) hash.number(command.roundClips[i].radii[c]);
            }
        }
    }
    return hash.value;
}

// What the native callbacks of the frame will not draw as they did in the last one.
GlRaster::Box GlRaster::nativeDamage(const ig::retained::DrawData& data, int width, int height) const
{
    Box damage;
    for (const ig::retained::DrawPass& pass: data.passes)
    {
        if (!pass.list || pass.list->specials().empty() || pass.camera.angle != 0.0f) continue;
        Place place;
        place.pass(pass, data, width, height);
        for (const ig::retained::DrawCmd& command: pass.list->commands())
        {
            if (!command.isSpecial() || command.indexOffset >= pass.list->specials().size()) continue;
            const ig::retained::DrawList::Special& special = pass.list->special(command);
            if (special.mesh || !place.command(pass, command.clip, width, height)) continue;
            const Box clip{ place.scissor[0], place.scissor[1], place.scissor[0] + place.scissor[2], place.scissor[1] + place.scissor[3] };
            if (!special.damage)
            {
                damage.join(clip);
                continue;
            }
            ig::retained::NativeDrawInfo info;
            fillInfo(info, special, place, width, height, data);
            int box[4] = { 0, 0, 0, 0 };
            special.damage(info, box);
            damage.join(clip.cut({ box[0], box[1], box[0] + box[2], box[1] + box[3] }));
        }
    }
    return damage;
}

void GlRaster::setPartial(bool on)
{
    const char* set = getenv("ZEN_PARTIAL");
    const char* check = getenv("ZEN_PARTIAL_CHECK");
    partial_ = on && !(set && !strcmp(set, "0"));
    partialCheck_ = check && strcmp(check, "0") != 0;
    now_ = Kept();
    other_.kept = Kept();
}

void GlRaster::selectTarget(int which)
{
    if (which == target_) return;
    target_ = which;
    Target mine;
    mine.fbo = fbo_;
    mine.rbo = rbo_;
    mine.resolveFbo = resolveFbo_;
    mine.resolveRbo = resolveRbo_;
    mine.width = fboWidth_;
    mine.height = fboHeight_;
    mine.samples = samples_;
    mine.kept = now_;
    fbo_ = other_.fbo;
    rbo_ = other_.rbo;
    resolveFbo_ = other_.resolveFbo;
    resolveRbo_ = other_.resolveRbo;
    fboWidth_ = other_.width;
    fboHeight_ = other_.height;
    samples_ = other_.samples;
    now_ = other_.kept;
    other_ = mine;
}

// ZEN_PARTIAL_CHECK: what the window's buffer has after show() is what the target has, everywhere.
void GlRaster::checkShown(int age, const Box& latest)
{
    const size_t pixels = static_cast<size_t>(fboWidth_) * fboHeight_;
    ct::Vector<uint32_t> want, have;
    want.resize(pixels);
    have.resize(pixels);
    readPixels(want.data(), fboWidth_, fboHeight_);
    const bool offscreen = offscreen_;
    offscreen_ = false;
    readPixels(have.data(), fboWidth_, fboHeight_);
    offscreen_ = offscreen;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    size_t wrong = 0, first = 0;
    for (size_t i = pixels; i-- > 0;)
        if ((want[i] ^ have[i]) & 0xffffffu)
        {
            ++wrong;
            first = i;
        }
    if (wrong)
        fprintf(stderr, "[GlRaster] shown frame %llu: %zu pixels of the window are not the target's, the first at %zu, %zu (age %d, changed %d,%d %d,%d)\n",
                static_cast<unsigned long long>(renderFrame_), wrong, first % fboWidth_, first / fboWidth_, age, latest.x0, fboHeight_ - latest.y1, latest.x1,
                fboHeight_ - latest.y0);
    if (partialStats_.frames % 10 == 0)
        fprintf(stderr, "[GlRaster] checked %llu frames: %llu in part, %llu with nothing, buffer age %d\n", static_cast<unsigned long long>(partialStats_.frames),
                static_cast<unsigned long long>(partialStats_.part), static_cast<unsigned long long>(partialStats_.none), age);
}

void GlRaster::show(int age, int changed[4])
{
    const Box all{ 0, 0, fboWidth_, fboHeight_ };
    if (!fbo_ || offscreenFailed_ || all.empty()) return;
    const Box latest = now_.pending;
    Box part = latest;
    if (target_ != 0 || age <= 0 || age > MaxAge || age - 1 > now_.shown)
        part = all;
    else
        for (int i = 0; i < age - 1; ++i) part.join(now_.history[i]);
    for (int i = MaxAge - 1; i > 0; --i) now_.history[i] = now_.history[i - 1];
    now_.history[0] = latest;
    if (now_.shown < MaxAge) ++now_.shown;
    now_.pending = Box();
    glDisable(GL_SCISSOR_TEST);
    // The multisampled target resolves straight into the window where the driver can (the same colour format): one copy less.
    if (samples_ > 0 && !resolveFirst_ && !part.empty())
    {
        while (glGetError() != GL_NO_ERROR) {}
        glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo_);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glBlitFramebuffer(part.x0, part.y0, part.x1, part.y1, part.x0, part.y0, part.x1, part.y1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        if (!resolveKnown_)
        {
            resolveFirst_ = glGetError() != GL_NO_ERROR;
            resolveKnown_ = true;
        }
    }
    if ((samples_ <= 0 || resolveFirst_) && !part.empty())
    {
        if (samples_ > 0)
        {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo_);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolveFbo_);
            glBlitFramebuffer(part.x0, part.y0, part.x1, part.y1, part.x0, part.y0, part.x1, part.y1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        }
        glBindFramebuffer(GL_READ_FRAMEBUFFER, samples_ > 0 ? resolveFbo_ : fbo_);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glBlitFramebuffer(part.x0, part.y0, part.x1, part.y1, part.x0, part.y0, part.x1, part.y1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (partialCheck_)
        checkShown(age, latest);
    changed[0] = latest.x0;
    changed[1] = latest.y0;
    changed[2] = latest.empty() ? 1 : latest.x1 - latest.x0; // (no rectangle at all would mean everything)
    changed[3] = latest.empty() ? 1 : latest.y1 - latest.y0;
}

void GlRaster::readPixels(uint32_t* dst, int width, int height) const
{
    if (offscreen_ && samples_ > 0)
    {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo_);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolveFbo_);
        glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, resolveFbo_);
    }
    else
        glBindFramebuffer(GL_READ_FRAMEBUFFER, offscreen_ ? fbo_ : 0);
#ifdef __EMSCRIPTEN__
    // WebGL reads RGBA bytes only: the screenshot path is not used in the browser
    (void) dst;
    (void) width;
    (void) height;
    return;
#else
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    // glReadPixels gives the bottom row first, so rows go in from the end.
    for (int y = 0; y < height; ++y)
    {
        glReadPixels(0, height - 1 - y, width, 1, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV,
                dst + static_cast<size_t>(y) * width);
    }
#endif
}

} // namespace zen
} // namespace ig
