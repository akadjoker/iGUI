#pragma once

#include "DrawData.hpp"
#include "DynamicTexture.hpp"

namespace ig
{

enum class PointerCursor : uint8_t
{
    Arrow,
    Hand,
    ResizeHorizontal,
    ResizeVertical,
    TextInput,
    Move,
    Crosshair,
    NotAllowed,
    /// @brief No cursor: the application or the library draws its own.
    None
};

/// @brief What a backend can do, as bits of Backend::capabilities().
struct BackendFlags
{
    enum : unsigned
    {
        None = 0u,
        /// @brief setPointerCursor() changes the shape of the system cursor.
        PointerCursors = 1u << 0,
        /// @brief The clipboard is the one of the system.
        Clipboard = 1u << 1,
        /// @brief The font texture can change after it was made.
        TextureUpdates = 1u << 2
    };
};

struct TextMetrics
{
    float width;
    float height;
    float ascent;
    float descent;

    TextMetrics()
            : width(0.0f),
              height(0.0f),
              ascent(0.0f),
              descent(0.0f)
    {
    }
};

class Backend
{
public:
    virtual ~Backend()
    {
    }

    virtual TextMetrics measureText(FontId font, StringView text, float logicalSize,
            float dpiScale) = 0;
    // Each command clip is in logical display coordinates and must be honoured.
    virtual bool render(const DrawData& data) = 0;
    virtual void setPointerCursor(PointerCursor) {}
    /// @brief BackendFlags of what it really does; none unless the backend says so.
    virtual unsigned capabilities() const { return BackendFlags::None; }

    /// @brief Makes or brings up to date the texture of an image the application changes.
    ///        Call it before the frame that draws it. False when the backend cannot.
    virtual bool syncTexture(DynamicTexture&) { return false; }
    /// @brief Gives the texture back; the image can be synchronised again later.
    virtual void releaseTexture(DynamicTexture&) {}

    // Platform clipboard hooks. Backends that cannot access a native clipboard
    // can keep the defaults; text input will simply ignore those requests.
    virtual String clipboardText()
    {
        return String();
    }
    virtual bool setClipboardText(StringView)
    {
        return false;
    }
};

// Fonte independente do backend: mede e escreve glyphs no DrawList.
class TextProvider
{
public:
    virtual ~TextProvider()
    {
    }

    /// @brief Called when a frame begins, before any text of it: the moment to change what
    ///        the texture coordinates of the last frame point at.
    virtual void newFrame() {}

    virtual TextMetrics measureText(FontId font, StringView text, float logicalSize) const = 0;
    virtual bool appendText(DrawList& drawList, FontId font, StringView text, const Vec2& position,
            float logicalSize, const Color& color, const Rect& clip) const = 0;

    // One line of text on a slanted baseline: origin is the top left corner of the
    // line in the text's own frame and direction the unit vector it runs along.
    // false (the default) means the provider cannot turn glyphs and the caller
    // places upright ones instead; an empty text asks only that.
    virtual bool appendTextRotated(DrawList& drawList, FontId font, StringView text,
            const Vec2& origin, const Vec2& direction, float logicalSize, const Color& color,
            const Rect& clip) const
    {
        (void) drawList;
        (void) font;
        (void) text;
        (void) origin;
        (void) direction;
        (void) logicalSize;
        (void) color;
        (void) clip;
        return false;
    }

    // The size a font is meant to be drawn at (its baked size), or zero when the
    // provider has no such notion. pushFont() uses it to pick the logical size
    // that goes with the face, so a face drawn at its own size is not rescaled;
    // a provider that cannot answer keeps whatever size is in use.
    virtual float bakedSize(FontId font) const
    {
        (void) font;
        return 0.0f;
    }

    // Faces the provider holds, ids 1 to the count; zero when it cannot list them.
    virtual uint32_t faceCount() const
    {
        return 0u;
    }

    // Which texture, and which texel of it, solid-colour geometry should use.
    // A provider whose atlas holds a white texel returns the atlas and that
    // texel: shapes and glyphs then come from one texture, so a backend that
    // merges consecutive geometry with the same texture gets one draw command
    // per run instead of one per switch between them. The default leaves
    // geometry untextured, which is what a provider without such a texel wants.
    struct SolidStyle
    {
        TextureId texture;
        Vec2 uv;

        SolidStyle()
                : texture(),
                  uv(0.0f, 0.0f)
        {
        }
    };

    virtual SolidStyle solidStyle() const
    {
        return SolidStyle();
    }
};

} // namespace ig
