#include "igui_raylib/RaylibBackend.hpp"

#include <math.h>

#include <rlgl.h>

namespace ig
{
namespace raylib
{

namespace
{

::Color nativeColor(const Color& color)
{
    ::Color result;
    result.r = color.r;
    result.g = color.g;
    result.b = color.b;
    result.a = color.a;
    return result;
}

bool keyCode(int nativeKey, KeyCode& key)
{
    switch (nativeKey)
    {
        case KEY_BACKSPACE:
            key = KeyCode::Backspace;
            return true;
        case KEY_ENTER:
            key = KeyCode::Enter;
            return true;
        case KEY_DELETE:
            key = KeyCode::Delete;
            return true;
        case KEY_SPACE:
            key = KeyCode::Space;
            return true;
        case KEY_TAB:
            key = KeyCode::Tab;
            return true;
        case KEY_LEFT:
            key = KeyCode::Left;
            return true;
        case KEY_RIGHT:
            key = KeyCode::Right;
            return true;
        case KEY_UP:
            key = KeyCode::Up;
            return true;
        case KEY_DOWN:
            key = KeyCode::Down;
            return true;
        case KEY_HOME:
            key = KeyCode::Home;
            return true;
        case KEY_END:
            key = KeyCode::End;
            return true;
        case KEY_PAGE_UP:
            key = KeyCode::PageUp;
            return true;
        case KEY_PAGE_DOWN:
            key = KeyCode::PageDown;
            return true;
        case KEY_ESCAPE:
            key = KeyCode::Escape;
            return true;
        case KEY_A:
            key = KeyCode::A;
            return true;
        case KEY_C:
            key = KeyCode::C;
            return true;
        case KEY_D:
            key = KeyCode::D;
            return true;
        case KEY_F:
            key = KeyCode::F;
            return true;
        case KEY_H:
            key = KeyCode::H;
            return true;
        case KEY_S:
            key = KeyCode::S;
            return true;
        case KEY_V:
            key = KeyCode::V;
            return true;
        case KEY_X:
            key = KeyCode::X;
            return true;
        case KEY_Y:
            key = KeyCode::Y;
            return true;
        case KEY_Z:
            key = KeyCode::Z;
            return true;
        case KEY_N:
            key = KeyCode::N;
            return true;
        case KEY_O:
            key = KeyCode::O;
            return true;
        case KEY_F4:
            key = KeyCode::F4;
            return true;
        case KEY_F5:
            key = KeyCode::F5;
            return true;
        case KEY_B:
            key = KeyCode::B;
            return true;
        case KEY_E:
            key = KeyCode::E;
            return true;
        case KEY_G:
            key = KeyCode::G;
            return true;
        case KEY_I:
            key = KeyCode::I;
            return true;
        case KEY_J:
            key = KeyCode::J;
            return true;
        case KEY_K:
            key = KeyCode::K;
            return true;
        case KEY_L:
            key = KeyCode::L;
            return true;
        case KEY_M:
            key = KeyCode::M;
            return true;
        case KEY_P:
            key = KeyCode::P;
            return true;
        case KEY_Q:
            key = KeyCode::Q;
            return true;
        case KEY_R:
            key = KeyCode::R;
            return true;
        case KEY_T:
            key = KeyCode::T;
            return true;
        case KEY_U:
            key = KeyCode::U;
            return true;
        case KEY_W:
            key = KeyCode::W;
            return true;
        case KEY_ZERO:
            key = KeyCode::Digit0;
            return true;
        case KEY_ONE:
            key = KeyCode::Digit1;
            return true;
        case KEY_TWO:
            key = KeyCode::Digit2;
            return true;
        case KEY_THREE:
            key = KeyCode::Digit3;
            return true;
        case KEY_FOUR:
            key = KeyCode::Digit4;
            return true;
        case KEY_FIVE:
            key = KeyCode::Digit5;
            return true;
        case KEY_SIX:
            key = KeyCode::Digit6;
            return true;
        case KEY_SEVEN:
            key = KeyCode::Digit7;
            return true;
        case KEY_EIGHT:
            key = KeyCode::Digit8;
            return true;
        case KEY_NINE:
            key = KeyCode::Digit9;
            return true;
        case KEY_F1:
            key = KeyCode::F1;
            return true;
        case KEY_F2:
            key = KeyCode::F2;
            return true;
        case KEY_F3:
            key = KeyCode::F3;
            return true;
        case KEY_F6:
            key = KeyCode::F6;
            return true;
        case KEY_F7:
            key = KeyCode::F7;
            return true;
        case KEY_F8:
            key = KeyCode::F8;
            return true;
        case KEY_F9:
            key = KeyCode::F9;
            return true;
        case KEY_F10:
            key = KeyCode::F10;
            return true;
        case KEY_F11:
            key = KeyCode::F11;
            return true;
        case KEY_F12:
            key = KeyCode::F12;
            return true;
        case KEY_INSERT:
            key = KeyCode::Insert;
            return true;
        case KEY_MINUS:
            key = KeyCode::Minus;
            return true;
        case KEY_EQUAL:
            key = KeyCode::Equal;
            return true;
        case KEY_COMMA:
            key = KeyCode::Comma;
            return true;
        case KEY_PERIOD:
            key = KeyCode::Period;
            return true;
        case KEY_SLASH:
            key = KeyCode::Slash;
            return true;
        case KEY_GRAVE:
            key = KeyCode::Grave;
            return true;
        case KEY_LEFT_SHIFT:
            key = KeyCode::Shift;
            return true;
        case KEY_RIGHT_SHIFT:
            key = KeyCode::Shift;
            return true;
        case KEY_LEFT_CONTROL:
            key = KeyCode::Control;
            return true;
        case KEY_RIGHT_CONTROL:
            key = KeyCode::Control;
            return true;
        case KEY_LEFT_ALT:
            key = KeyCode::Alt;
            return true;
        case KEY_RIGHT_ALT:
            key = KeyCode::Alt;
            return true;
        case KEY_LEFT_SUPER:
            key = KeyCode::Super;
            return true;
        case KEY_RIGHT_SUPER:
            key = KeyCode::Super;
            return true;
        default:
            return false;
    }
}

bool appendCodepointEvent(Context& context, int codepoint)
{
    if (codepoint <= 0 || codepoint > 0x10ffff) return false;

    char utf8[5] = {};
    uint32_t length = 0u;
    if (codepoint <= 0x7f)
    {
        utf8[0] = static_cast<char>(codepoint);
        length = 1u;
    }
    else if (codepoint <= 0x7ff)
    {
        utf8[0] = static_cast<char>(0xc0 | (codepoint >> 6));
        utf8[1] = static_cast<char>(0x80 | (codepoint & 0x3f));
        length = 2u;
    }
    else if (codepoint <= 0xffff)
    {
        utf8[0] = static_cast<char>(0xe0 | (codepoint >> 12));
        utf8[1] = static_cast<char>(0x80 | ((codepoint >> 6) & 0x3f));
        utf8[2] = static_cast<char>(0x80 | (codepoint & 0x3f));
        length = 3u;
    }
    else
    {
        utf8[0] = static_cast<char>(0xf0 | (codepoint >> 18));
        utf8[1] = static_cast<char>(0x80 | ((codepoint >> 12) & 0x3f));
        utf8[2] = static_cast<char>(0x80 | ((codepoint >> 6) & 0x3f));
        utf8[3] = static_cast<char>(0x80 | (codepoint & 0x3f));
        length = 4u;
    }
    context.pushEvent(Event::textInput(StringView(utf8, length)));
    return true;
}

} // namespace

void processInput(Context& context)
{
    // focusLost only on the transition: pushing it every frame while the
    // window is unfocused kept wiping pointer state on the frames a click
    // landing back in the window had just set it.
    static bool wasFocused = true;
    const bool focused = ::IsWindowFocused();
    if (!focused && wasFocused) context.pushEvent(Event::focusLost());
    wasFocused = focused;

    const ::Vector2 pointer = ::GetMousePosition();
    context.pushEvent(Event::pointerMove(pointer.x, pointer.y));

    const bool control = ::IsKeyDown(KEY_LEFT_CONTROL) || ::IsKeyDown(KEY_RIGHT_CONTROL);
    const bool shift = ::IsKeyDown(KEY_LEFT_SHIFT) || ::IsKeyDown(KEY_RIGHT_SHIFT);
    const bool alt = ::IsKeyDown(KEY_LEFT_ALT) || ::IsKeyDown(KEY_RIGHT_ALT);
    const bool super = ::IsKeyDown(KEY_LEFT_SUPER) || ::IsKeyDown(KEY_RIGHT_SUPER);

    const int buttons[] = { MOUSE_BUTTON_LEFT, MOUSE_BUTTON_MIDDLE, MOUSE_BUTTON_RIGHT };
    const PointerButton pointerButtons[] = { PointerButton::Left, PointerButton::Middle,
        PointerButton::Right };
    for (uint32_t i = 0u; i < 3u; ++i)
    {
        // Os modificadores vão no clique (ver Event::pointerDown): é o que uma
        // escolha múltipla lê para o Ctrl/Shift do rato.
        if (::IsMouseButtonPressed(buttons[i]))
            context.pushEvent(
                    Event::pointerDown(pointerButtons[i], pointer.x, pointer.y, control, shift));
        if (::IsMouseButtonReleased(buttons[i]))
            context.pushEvent(
                    Event::pointerUp(pointerButtons[i], pointer.x, pointer.y, control, shift));
    }

    const ::Vector2 wheel = ::GetMouseWheelMoveV();
    if (wheel.x != 0.0f || wheel.y != 0.0f)
    {
        Event event;
        event.type = EventType::PointerWheel;
        event.wheelX = wheel.x;
        event.wheelY = wheel.y;
        event.control = control;
        event.shift = shift;
        context.pushEvent(event);
    }

    const int keys[] = { KEY_BACKSPACE, KEY_ENTER, KEY_DELETE, KEY_TAB, KEY_LEFT, KEY_RIGHT, KEY_UP,
        KEY_DOWN, KEY_HOME, KEY_END, KEY_PAGE_UP, KEY_PAGE_DOWN, KEY_ESCAPE, KEY_A, KEY_C, KEY_D,
        KEY_F, KEY_H, KEY_S, KEY_V, KEY_X, KEY_Y, KEY_Z, KEY_N, KEY_O, KEY_F4, KEY_F5, KEY_SPACE,
        KEY_B, KEY_E, KEY_G, KEY_I, KEY_J, KEY_K,
        KEY_L, KEY_M, KEY_P, KEY_Q, KEY_R, KEY_T,
        KEY_U, KEY_W, KEY_ZERO, KEY_ONE, KEY_TWO, KEY_THREE,
        KEY_FOUR, KEY_FIVE, KEY_SIX, KEY_SEVEN, KEY_EIGHT, KEY_NINE,
        KEY_F1, KEY_F2, KEY_F3, KEY_F6, KEY_F7, KEY_F8,
        KEY_F9, KEY_F10, KEY_F11, KEY_F12, KEY_INSERT, KEY_MINUS,
        KEY_EQUAL, KEY_COMMA, KEY_PERIOD, KEY_SLASH, KEY_GRAVE, KEY_LEFT_SHIFT,
        KEY_RIGHT_SHIFT, KEY_LEFT_CONTROL, KEY_RIGHT_CONTROL, KEY_LEFT_ALT, KEY_RIGHT_ALT, KEY_LEFT_SUPER,
        KEY_RIGHT_SUPER };
    for (uint32_t i = 0u; i < sizeof(keys) / sizeof(keys[0]); ++i)
    {
        if (::IsKeyPressed(keys[i]) || ::IsKeyPressedRepeat(keys[i]))
        {
            KeyCode key;
            if (keyCode(keys[i], key)) context.pushEvent(Event::keyDown(key, control, shift, alt, super));
        }
        else if (::IsKeyReleased(keys[i]))
        {
            KeyCode key;
            if (keyCode(keys[i], key)) context.pushEvent(Event::keyUp(key, control, shift, alt, super));
        }
    }

    int codepoint = 0;
    while ((codepoint = ::GetCharPressed()) != 0) appendCodepointEvent(context, codepoint);
}

FrameInfo frameInfo(float deltaSeconds, float dpiScale)
{
    return FrameInfo(static_cast<float>(::GetScreenWidth()),
            static_cast<float>(::GetScreenHeight()), dpiScale, deltaSeconds);
}

TextureId textureId(const ::Texture2D& texture)
{
    return TextureId(static_cast<uint64_t>(texture.id));
}

Backend::Backend()
        // Rasterize at twice the usual UI size. Text is normally displayed at
        // 14 px, so downsampling this atlas keeps curved glyph edges sharp.
        : fontAtlas_(defaultFontRanges(), 2048u, 1024u, 28.0f),
          fontTexture_(),
          fontPixels_()
{
}

Backend::Backend(Span<const FontRange> ranges, uint32_t atlasWidth, uint32_t atlasHeight,
        float bakedSize)
        : fontAtlas_(ranges, atlasWidth, atlasHeight, bakedSize),
          fontTexture_(),
          fontPixels_()
{
}

Backend::~Backend()
{
    if (fontTexture_.id != 0u && ::IsWindowReady()) ::UnloadTexture(fontTexture_);
    fontAtlas_.setTexture(TextureId());
}

FontAtlas& Backend::fontAtlas()
{
    return fontAtlas_;
}

bool Backend::prepareFontAtlas()
{
    return ensureFontTexture();
}

TextMetrics Backend::measureText(FontId font, StringView text, float logicalSize, float)
{
    return fontAtlas_.measureText(font, text, logicalSize);
}

String Backend::clipboardText()
{
    if (!::IsWindowReady()) return String();
    const char* text = ::GetClipboardText();
    return text ? String(text) : String();
}

bool Backend::setClipboardText(StringView text)
{
    if (!::IsWindowReady()) return false;
    const String copy(text.data(), text.size());
    ::SetClipboardText(copy.c_str());
    return true;
}

bool Backend::sendPixels(::Texture2D& texture, const TextureUpdate& part)
{
    if (!part.whole)
    {
        const ::Rectangle area = { static_cast<float>(part.x), static_cast<float>(part.y),
            static_cast<float>(part.width), static_cast<float>(part.height) };
        ::UpdateTextureRec(texture, area, fontPixels_.data());
        return true;
    }
    ::Image image = {};
    image.data = fontPixels_.data();
    image.width = static_cast<int>(part.width);
    image.height = static_cast<int>(part.height);
    image.mipmaps = 1;
    image.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
    const ::Texture2D made = ::LoadTextureFromImage(image);
    if (made.id == 0u) return false;
    // A font atlas contains alpha coverage, not pixel art. Bilinear sampling
    // keeps the high-resolution glyphs smooth when their logical size differs
    // from the baked size.
    ::SetTextureFilter(made, TEXTURE_FILTER_BILINEAR);
    if (texture.id != 0u) ::UnloadTexture(texture);
    texture = made;
    return true;
}

bool Backend::ensureFontTexture()
{
    if (fontTexture_.id != 0u && fontAtlas_.pendingUpdate().empty()) return true;
    if (!::IsWindowReady() || !fontAtlas_.valid()) return false;
    const TextureUpdate part = fontAtlas_.pixelsToSend(fontPixels_, fontTexture_.id == 0u);
    const TextureId old = fontAtlas_.texture();
    if (!sendPixels(fontTexture_, part)) return false;
    fontAtlas_.setUploaded();
    fontAtlas_.setTexture(textureId(fontTexture_));
    // A larger texture is another one, and the frame was built with the name of the old.
    if (part.whole) replacedFont_ = old;
    return true;
}

bool Backend::syncTexture(DynamicTexture& image)
{
    if (!::IsWindowReady() || image.width() == 0 || image.height() == 0) return false;
    if (image.pendingUpdate().empty()) return true;
    ::Texture2D texture = {};
    texture.id = static_cast<unsigned int>(image.texture().value);
    texture.width = image.width();
    texture.height = image.height();
    texture.mipmaps = 1;
    texture.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
    if (!sendPixels(texture, image.pixelsToSend(fontPixels_, texture.id == 0u))) return false;
    image.setUploaded(textureId(texture));
    return true;
}

void Backend::releaseTexture(DynamicTexture& image)
{
    if (image.texture().value != 0u && ::IsWindowReady())
        ::rlUnloadTexture(static_cast<unsigned int>(image.texture().value));
    image.setUploaded(TextureId());
}

bool Backend::renderGeometry(const DrawData& data, const GeometryCommand& command)
{
    if (command.firstIndex > data.indices.size() ||
            command.indexCount > data.indices.size() - command.firstIndex)
        return false;
    for (uint32_t i = 0u; i < command.indexCount; ++i)
    {
        const int32_t resolved =
                static_cast<int32_t>(data.indices[command.firstIndex + i]) + command.vertexOffset;
        if (resolved < 0 || static_cast<uint32_t>(resolved) >= data.vertices.size()) return false;
    }

    // rlBegin() resets the active batch texture when the primitive mode
    // changes. Select the image after it so glyph quads sample their atlas
    // instead of Raylib's solid-white default texture.
    ::rlBegin(RL_TRIANGLES);
    const bool replaced = command.texture.value != 0u && command.texture == replacedFont_;
    ::rlSetTexture(replaced ? fontTexture_.id
                            : static_cast<unsigned int>(command.texture.value));
    // Emit triangles with inverted winding so they are front-facing under
    // Raylib's default backface culling (GL_CULL_FACE is enabled by rlgl).
    for (uint32_t tri = 0u; tri + 2u < command.indexCount; tri += 3u)
    {
        for (uint32_t k = 0u; k < 3u; ++k)
        {
            const uint32_t i = tri + (2u - k);
            const DrawVertex& vertex = data.vertices[static_cast<uint32_t>(
                    static_cast<int32_t>(data.indices[command.firstIndex + i]) +
                    command.vertexOffset)];
            ::rlColor4ub(vertex.color.r, vertex.color.g, vertex.color.b, vertex.color.a);
            ::rlTexCoord2f(vertex.uv.x, vertex.uv.y);
            ::rlVertex2f(vertex.position.x, vertex.position.y);
        }
    }
    ::rlEnd();
    ::rlSetTexture(0u);
    return true;
}

bool Backend::renderText(const DrawData& data, const TextCommand& command)
{
    if (command.textOffset > data.textBytes.size() ||
            command.textSize > data.textBytes.size() - command.textOffset || !ensureFontTexture())
        return false;

    const float scale = command.logicalSize / fontAtlas_.bakedSize();
    float penX = command.position.x;
    float penY = command.position.y + fontAtlas_.ascent() * scale;
    const StringView text(data.textBytes.data() + command.textOffset, command.textSize);
    StringView::size_type offset = 0u;
    uint32_t codepoint = 0u;
    while (decodeUtf8(text, offset, codepoint))
    {
        if (codepoint == static_cast<uint32_t>('\n'))
        {
            penX = command.position.x;
            penY += fontAtlas_.lineHeight() * scale;
            continue;
        }
        const FontGlyph* glyph = fontAtlas_.glyph(command.font, codepoint);
        if (!glyph) continue;
        if (!ensureFontTexture()) return false; // it may have been baked just now
        if (glyph->width != 0u && glyph->height != 0u)
        {
            const ::Rectangle source = { static_cast<float>(glyph->x), static_cast<float>(glyph->y),
                static_cast<float>(glyph->width), static_cast<float>(glyph->height) };
            const ::Rectangle destination = { floorf(penX + glyph->offsetX * scale + 0.5f),
                floorf(penY + glyph->offsetY * scale + 0.5f),
                glyph->boxWidth * scale, glyph->boxHeight * scale };
            ::DrawTexturePro(fontTexture_, source, destination, ::Vector2{ 0.0f, 0.0f }, 0.0f,
                    nativeColor(command.color));
        }
        penX += glyph->advance * scale;
    }
    return true;
}

void Backend::setPointerCursor(PointerCursor cursor)
{
    if (!::IsWindowReady()) return;
    // Shown again only by who hid it: the application may have its own reasons.
    if (cursor == PointerCursor::None)
    {
        if (!::IsCursorHidden())
        {
            ::HideCursor();
            cursorHidden_ = true;
        }
        return;
    }
    if (cursorHidden_) ::ShowCursor();
    cursorHidden_ = false;
    switch (cursor)
    {
        case PointerCursor::None: break;
        case PointerCursor::Hand: ::SetMouseCursor(MOUSE_CURSOR_POINTING_HAND); break;
        case PointerCursor::ResizeHorizontal: ::SetMouseCursor(MOUSE_CURSOR_RESIZE_EW); break;
        case PointerCursor::ResizeVertical: ::SetMouseCursor(MOUSE_CURSOR_RESIZE_NS); break;
        case PointerCursor::TextInput: ::SetMouseCursor(MOUSE_CURSOR_IBEAM); break;
        case PointerCursor::Move: ::SetMouseCursor(MOUSE_CURSOR_RESIZE_ALL); break;
        case PointerCursor::Crosshair: ::SetMouseCursor(MOUSE_CURSOR_CROSSHAIR); break;
        case PointerCursor::NotAllowed: ::SetMouseCursor(MOUSE_CURSOR_NOT_ALLOWED); break;
        case PointerCursor::Arrow: ::SetMouseCursor(MOUSE_CURSOR_ARROW); break;
    }
}

bool Backend::render(const DrawData& data)
{
    if (!::IsWindowReady()) return false;
    if (fontTexture_.id != 0u && !ensureFontTexture()) return false;

    // Raw rlBegin/rlEnd immediate mode bypasses Raylib's 2D state management.
    // rlEnd() bumps the depth per draw, so with the depth test enabled later
    // commands would be rejected against earlier ones. 2D UI needs no depth.
    ::rlDisableDepthTest();
    ::rlDisableDepthMask();
    ::rlDisableBackfaceCulling();
    ::rlEnableColorBlend();
    ::rlSetBlendMode(RL_BLEND_ALPHA);

    for (Span<const DrawCommand>::size_type i = 0u; i < data.commands.size(); ++i)
    {
        const DrawCommand& command = data.commands[i];
        const Rect& clip = command.type == DrawCommandType::Geometry ? command.payload.geometry.clip
                                                                     : command.payload.text.clip;
        const int left = static_cast<int>(floorf(clip.x));
        const int top = static_cast<int>(floorf(clip.y));
        const int right = static_cast<int>(ceilf(clip.x + clip.width));
        const int bottom = static_cast<int>(ceilf(clip.y + clip.height));
        const int width = right - left;
        const int height = bottom - top;
        if (width <= 0 || height <= 0) continue;

        ::BeginScissorMode(left, top, width, height);
        const bool rendered = command.type == DrawCommandType::Geometry
                                      ? renderGeometry(data, command.payload.geometry)
                                      : renderText(data, command.payload.text);
        ::EndScissorMode();
        if (!rendered) return false;
    }
    replacedFont_ = TextureId();
    return true;
}

} // namespace raylib
} // namespace ig
