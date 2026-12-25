#include <assert.h>

#include <SDL.h>

#include <igui/Gui.hpp>
#include <igui_sdl2/SdlBackend.hpp>

static void test_pointer_translation()
{
    SDL_Event nativeEvent;
    SDL_zero(nativeEvent);
    nativeEvent.type = SDL_MOUSEBUTTONDOWN;
    nativeEvent.button.button = SDL_BUTTON_LEFT;
    nativeEvent.button.x = 24;
    nativeEvent.button.y = 48;

    ig::Event event;
    assert(ig::sdl2::translateEvent(nativeEvent, event));
    assert(event.type == ig::EventType::PointerDown);
    assert(event.button == ig::PointerButton::Left);
    assert(event.position.x == 24.0f);
    assert(event.position.y == 48.0f);
}

static void test_window_and_wheel_translation()
{
    SDL_Event nativeEvent;
    SDL_zero(nativeEvent);
    nativeEvent.type = SDL_WINDOWEVENT;
    nativeEvent.window.event = SDL_WINDOWEVENT_SIZE_CHANGED;
    nativeEvent.window.data1 = 800;
    nativeEvent.window.data2 = 600;

    ig::Event event;
    assert(ig::sdl2::translateEvent(nativeEvent, event, 2.0f));
    assert(event.type == ig::EventType::ViewportChanged);
    assert(event.viewportSize.x == 800.0f);
    assert(event.viewportSize.y == 600.0f);
    assert(event.dpiScale == 2.0f);

    SDL_zero(nativeEvent);
    nativeEvent.type = SDL_MOUSEWHEEL;
    nativeEvent.wheel.x = 2;
    nativeEvent.wheel.y = 3;
    nativeEvent.wheel.direction = SDL_MOUSEWHEEL_FLIPPED;
    assert(ig::sdl2::translateEvent(nativeEvent, event));
    assert(event.type == ig::EventType::PointerWheel);
    assert(event.wheelX == -2.0f);
    assert(event.wheelY == -3.0f);

    SDL_zero(nativeEvent);
    nativeEvent.type = SDL_KEYDOWN;
    nativeEvent.key.keysym.sym = SDLK_BACKSPACE;
    assert(ig::sdl2::translateEvent(nativeEvent, event));
    assert(event.type == ig::EventType::KeyDown);
    assert(event.key == ig::KeyCode::Backspace);

    SDL_zero(nativeEvent);
    nativeEvent.type = SDL_KEYDOWN;
    nativeEvent.key.keysym.sym = SDLK_f;
    nativeEvent.key.keysym.mod = KMOD_CTRL;
    assert(ig::sdl2::translateEvent(nativeEvent, event));
    assert(event.key == ig::KeyCode::F);
    assert(event.control);

    SDL_zero(nativeEvent);
    nativeEvent.type = SDL_KEYDOWN;
    nativeEvent.key.keysym.sym = SDLK_s;
    nativeEvent.key.keysym.mod = KMOD_CTRL;
    assert(ig::sdl2::translateEvent(nativeEvent, event));
    assert(event.key == ig::KeyCode::S);
    assert(event.control);

    SDL_zero(nativeEvent);
    nativeEvent.type = SDL_KEYDOWN;
    nativeEvent.key.keysym.sym = SDLK_PAGEUP;
    nativeEvent.key.keysym.mod = KMOD_SHIFT;
    assert(ig::sdl2::translateEvent(nativeEvent, event));
    assert(event.key == ig::KeyCode::PageUp);
    assert(event.shift);

    SDL_zero(nativeEvent);
    nativeEvent.type = SDL_TEXTINPUT;
    nativeEvent.text.text[0] = 'a';
    nativeEvent.text.text[1] = '\0';
    assert(ig::sdl2::translateEvent(nativeEvent, event));
    assert(event.type == ig::EventType::TextInput);
    assert(event.textLength == 1u);
}

static void test_software_rendering()
{
    SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormat(0, 160, 100, 32, SDL_PIXELFORMAT_RGBA32);
    assert(surface);
    SDL_Renderer* renderer = SDL_CreateSoftwareRenderer(surface);
    assert(renderer);

    ig::sdl2::Backend backend(renderer);
    ig::DrawList drawList;
    const ig::Rect clip(0.0f, 0.0f, 160.0f, 100.0f);
    drawList.addRectFilled(ig::Rect(8.0f, 8.0f, 80.0f, 36.0f), ig::Color(20u, 40u, 60u, 255u),
            clip);
    drawList.addText(u8"Olá SDL2", ig::Vec2(12.0f, 12.0f), ig::FontId(), 14.0f,
            ig::Color(255u, 255u, 255u, 255u), clip);
    const ig::DrawData data = drawList.data(ig::Vec2(160.0f, 100.0f), 1.0f);
    assert(backend.render(data));

    SDL_DestroyRenderer(renderer);
    SDL_FreeSurface(surface);
}

static void test_context_emits_textured_font_geometry()
{
    SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormat(0, 320, 160, 32, SDL_PIXELFORMAT_RGBA32);
    assert(surface);
    SDL_Renderer* renderer = SDL_CreateSoftwareRenderer(surface);
    assert(renderer);

    ig::sdl2::Backend backend(renderer);
    assert(backend.prepareFontAtlas());
    ig::Context context(backend, &backend.fontAtlas());
    context.beginFrame(ig::FrameInfo(320.0f, 160.0f));
    assert(context.beginWindow("main", ig::Rect(10.0f, 10.0f, 200.0f, 100.0f)));
    context.label(u8"Olá", ig::Vec2(8.0f, 8.0f));
    context.endWindow();
    const ig::DrawData& data = context.endFrame();

    bool hasFontGeometry = false;
    for (ig::Span<const ig::DrawCommand>::size_type i = 0; i < data.commands.size(); ++i)
    {
        assert(data.commands[i].type == ig::DrawCommandType::Geometry);
        if (data.commands[i].payload.geometry.texture.value != 0u) hasFontGeometry = true;
    }
    assert(hasFontGeometry);
    assert(backend.render(data));

    SDL_DestroyRenderer(renderer);
    SDL_FreeSurface(surface);
}

static bool anyInk(SDL_Surface* surface, const SDL_Rect& area)
{
    for (int y = area.y; y < area.y + area.h; ++y)
        for (int x = area.x; x < area.x + area.w; ++x)
            if ((static_cast<Uint8*>(surface->pixels) + y * surface->pitch)[x * 4]) return true;
    return false;
}

// Glyphs baked on demand, the atlas growing under a built frame, and an image that changes.
static void test_textures_that_change()
{
    SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormat(0, 320, 160, 32, SDL_PIXELFORMAT_RGBA32);
    assert(surface);
    SDL_Renderer* renderer = SDL_CreateSoftwareRenderer(surface);
    assert(renderer);
    {
        const ig::FontRange ranges[] = { ig::FontRange(0x20u, 0x7Eu) };
        ig::sdl2::Backend backend(renderer, ig::Span<const ig::FontRange>(ranges, 1u), 128u, 64u);
        assert(backend.capabilities() & ig::BackendFlags::TextureUpdates);
        ig::FontAtlas& atlas = backend.fontAtlas();
        atlas.setDynamic(true);
        assert(backend.prepareFontAtlas());
        const ig::Color white(255u, 255u, 255u, 255u);
        const ig::Rect clip(0.0f, 0.0f, 320.0f, 160.0f);
        const uint32_t before = atlas.height();
        for (int frame = 0; frame < 4; ++frame)
        {
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
            SDL_RenderClear(renderer);
            atlas.newFrame();
            ig::DrawList list;
            for (uint32_t code = 0xC0u; code < 0x17Fu; ++code) atlas.glyph(ig::FontId(1u), code);
            assert(atlas.appendText(list, ig::FontId(1u), "\xC5\xBD\xC5\xBE",
                    ig::Vec2(10.0f, 10.0f), 14.0f, white, clip));
            assert(backend.render(list.data(ig::Vec2(320.0f, 160.0f), 1.0f)));
            assert(atlas.pendingUpdate().empty());
        }
        assert(atlas.height() > before);
        SDL_RenderPresent(renderer);
        assert(anyInk(surface, SDL_Rect{ 10, 10, 20, 20 }));

        ig::DynamicTexture image(8, 8);
        image.fill(0, 0, 8, 8, ig::Color(0u, 0u, 0u, 255u));
        assert(backend.syncTexture(image));
        const ig::TextureId first = image.texture();
        assert(first.value != 0u);
        image.fill(4, 0, 4, 8, ig::Color(200u, 0u, 0u, 255u));
        assert(backend.syncTexture(image) && image.texture() == first);
        ig::DrawList list;
        list.addImage(image.texture(), ig::Rect(100.0f, 100.0f, 32.0f, 32.0f),
                ig::Vec2(0.0f, 0.0f), ig::Vec2(1.0f, 1.0f), white, clip);
        assert(backend.render(list.data(ig::Vec2(320.0f, 160.0f), 1.0f)));
        SDL_RenderPresent(renderer);
        assert(!anyInk(surface, SDL_Rect{ 102, 102, 10, 28 }));
        assert(anyInk(surface, SDL_Rect{ 120, 102, 10, 28 }));
        image.resize(16, 4);
        assert(backend.syncTexture(image) && image.pendingUpdate().empty());
        backend.releaseTexture(image);
        assert(image.texture().value == 0u && image.pendingUpdate().whole);
    }
    SDL_DestroyRenderer(renderer);
    SDL_FreeSurface(surface);
}

int main()
{
    test_pointer_translation();
    test_window_and_wheel_translation();
    test_software_rendering();
    test_context_emits_textured_font_geometry();
    test_textures_that_change();
    return 0;
}
