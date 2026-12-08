#pragma once

#include "ThrowawayDisplay.hpp"

#include <igui_zen/ZenApp.hpp>

#include <assert.h>

namespace igui_test
{

class ZenDriver
{
public:
    static ig::zen::App::Config config()
    {
        ig::zen::App::Config cfg;
        cfg.width = 640;
        cfg.height = 480;
        cfg.preferOpenGL = false;
        cfg.vsync = false;
        cfg.showStats = false;
        cfg.samples = 1;
        return cfg;
    }

    bool open(const char* test, const ig::zen::App::Config& cfg = config())
    {
        if (!onThrowawayDisplay(test)) return false;
        app.setMaxIdleWait(0);
        if (!app.create(cfg)) return false;
        window_set_input_source(app.window(), INPUT_SOURCE_MANUAL);
        return true;
    }

    static ig::Vec2 find(const ig::retained::Widget& widget)
    {
        const ig::Rect rect = widget.absoluteRect();
        return {rect.x + rect.w * 0.5f, rect.y + rect.h * 0.5f};
    }

    void move(ig::Vec2 pos)
    {
        const float scale = app.usesOpenGL() ? target()->scale : 1.0f;
        assert(window_inject_mouse_move(target()->platform, static_cast<int>(pos.x * scale),
                static_cast<int>(pos.y * scale)));
    }

    void button(bool down, int button = MOUSE_LEFT)
    {
        assert(window_inject_mouse_button(target()->platform, button, down));
    }

    void click(ig::Vec2 pos)
    {
        move(pos);
        button(true);
        button(false);
    }

    void doubleClick(ig::Vec2 pos)
    {
        click(pos);
        click(pos);
    }

    void drag(ig::Vec2 from, ig::Vec2 to)
    {
        move(from);
        button(true);
        frames();
        move(to);
        frames();
        button(false);
        frames();
    }

    void wheel(float dx, float dy)
    {
        assert(window_inject_wheel(target()->platform, dx, dy));
    }

    void key(int key, bool down, int mods)
    {
        assert(window_inject_key(target()->platform, key, down, mods));
    }

    void key(int code, int mods = 0)
    {
        key(code, true, mods);
        key(code, false, mods);
    }

    void type(const char* utf8)
    {
        assert(window_inject_text(target()->platform, utf8));
    }

    void drop(const char* const* paths, int count)
    {
        assert(window_inject_drop(target()->platform, paths, count));
    }

    void frames(int count = 1)
    {
        for (int i = 0; i < count; ++i)
            assert(app.pump());
    }

    void setTarget(ig::zen::App::Window* window)
    {
        target_ = window;
        if (window) window_set_input_source(window->platform, INPUT_SOURCE_MANUAL);
    }

    ig::zen::App app;

private:
    ig::zen::App::Window* target()
    {
        return target_ ? target_ : app.mainWindow();
    }

    ig::zen::App::Window* target_ = nullptr;
};

} // namespace igui_test
