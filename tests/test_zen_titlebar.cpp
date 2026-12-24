// The TitleBar of a window of ig::zen::App: what the platform is told of each point of the window, the buttons, two windows
// with a bar each, the bar deleted while the window lives. Needs an X server (77: skipped); only on a throwaway one.
// No standard library: ct and C only.

#include "ThrowawayDisplay.hpp"

#include <igui_zen/ZenApp.hpp>

#include "BasicWidgets.hpp"
#include "TitleBar.hpp"

#include <platform.h>

#include <stdio.h>

using namespace ig::retained;

namespace ig
{
namespace zen
{
struct AppTestAccess
{
    static HitTestResult hit(App& app, App::Window* w, int x, int y)
    {
        return App::titleHit(w->platform, x, y, &app);
    }
};
} // namespace zen
} // namespace ig

namespace
{

int g_failed = 0;

void check(bool ok, const char* what)
{
    if (ok) return;
    printf("  FAIL %s\n", what);
    ++g_failed;
}

TitleBar* build(WidgetApp& app, const char* stage)
{
    Widget* root = app.addStage(stage);
    auto* page = root->createChild<BoxLayout>(LayoutDir::Vertical);
    page->setStretch(1);
    page->setSpacing(0);
    page->setPadding(0);
    TitleBar* bar = page->createChild<TitleBar>(stage);
    bar->leading()->createChild<Button>("File");
    page->createChild<Panel>()->setStretch(1);
    app.setTransition(TransitionType::None, 0.0f);
    app.setStage(stage);
    return bar;
}

} // namespace

int main()
{
    if (!igui_test::onThrowawayDisplay("test_zen_titlebar")) return 77;
    ig::zen::App::Config config;
    config.title = "iGUI TitleBar test";
    config.width = 600;
    config.height = 400;
    config.placement.decorated = false;
    config.vsync = false;
    config.showStats = false;
    config.msaa = 0;

    ig::zen::App zen;
    zen.setMaxIdleWait(4);
    if (!zen.create(config))
    {
        fprintf(stderr, "test_zen_titlebar: no window, skipped\n");
        return 77;
    }
    using Access = ig::zen::AppTestAccess;
    float mx = 300.0f, my = 300.0f;
    bool down = false;
    zen.setInputHook([&](int, IO& io) {
        io.mouseX = mx;
        io.mouseY = my;
        io.mouseDown[0] = down;
    });
    const auto frames = [&zen](int n) {
        bool open = true;
        for (int i = 0; i < n; ++i) open = zen.pump();
        return open;
    };

    TitleBar* bar = build(zen.widgets(), "main");
    frames(3);
    auto* w = zen.mainWindow();
    check(Access::hit(zen, w, 300, 20) == HIT_NORMAL, "a bar that was not given to the window does nothing");
    check(zen.setTitleBar(bar), "it is given");
    frames(3);
    check(bar->absoluteRect().w == 600.0f, "the bar is as wide as the window");
    check(Access::hit(zen, w, 300, 20) == HIT_DRAG, "its middle drags");
    check(Access::hit(zen, w, 300, 200) == HIT_NORMAL, "the page does not");
    check(Access::hit(zen, w, 1, 200) == HIT_RESIZE_LEFT && Access::hit(zen, w, 598, 200) == HIT_RESIZE_RIGHT, "the sides resize");
    check(Access::hit(zen, w, 300, 1) == HIT_RESIZE_TOP && Access::hit(zen, w, 300, 398) == HIT_RESIZE_BOTTOM, "the top and the bottom too");
    check(Access::hit(zen, w, 1, 8) == HIT_RESIZE_TOPLEFT && Access::hit(zen, w, 592, 1) == HIT_RESIZE_TOPRIGHT &&
                    Access::hit(zen, w, 8, 398) == HIT_RESIZE_BOTTOMLEFT && Access::hit(zen, w, 598, 392) == HIT_RESIZE_BOTTOMRIGHT,
            "and the corners");
    Rect close;
    bar->buttonRect(TitleBar::Button::Close, close);
    const int cx = static_cast<int>(close.x + close.w * 0.5f), cy = static_cast<int>(close.y + close.h * 0.5f);
    check(Access::hit(zen, w, cx, cy) == HIT_NORMAL, "a window button is the application's");
    const Rect file = bar->leading()->children()[0]->absoluteRect();
    check(Access::hit(zen, w, static_cast<int>(file.x + file.w * 0.5f), 20) == HIT_NORMAL, "and so is a widget of the bar");

    if (zen.supportsWindows())
    {
        zen.setScale(w, 2.0f);
        frames(3);
        check(Access::hit(zen, w, 300, 60) == HIT_DRAG, "drawn twice as big, the bar reaches twice as far down");
        zen.setScale(w, 1.0f);
        frames(3);

        ig::zen::App::WindowDesc desc;
        desc.title = "second";
        desc.width = 300;
        desc.height = 200;
        desc.placement.decorated = false;
        desc.placement.resizable = false;
        auto* second = zen.openWindow(desc);
        check(second != nullptr, "a second window opens");
        if (second)
        {
            TitleBar* other = build(zen.widgets(), "second");
            other->setBarHeight(80.0f);
            check(zen.setTitleBar(other, second), "with a bar of its own");
            frames(4);
            auto* current = zen.current();
            check(Access::hit(zen, second, 150, 60) == HIT_DRAG && Access::hit(zen, w, 300, 60) == HIT_NORMAL,
                    "each window answers with its own widgets");
            check(zen.current() == current, "and the window that was current still is");
            check(Access::hit(zen, second, 1, 150) == HIT_NORMAL, "a window of a fixed size has no edges");
            zen.closeWindow(second);
            check(frames(3), "closing it leaves the main window");
            check(zen.windowCount() == 1, "alone");
        }
    }
    else
        printf("  one window only here: the second is not tested\n");

    check(zen.setTitleBar(nullptr), "the bar is taken from the window");
    check(Access::hit(zen, w, 300, 20) == HIT_NORMAL && Access::hit(zen, w, 1, 200) == HIT_NORMAL, "and nothing drags or resizes");
    check(zen.setTitleBar(bar), "given again");
    zen.makeCurrent(w);
    bar->parent()->removeChild(bar);
    frames(3);
    check(Access::hit(zen, w, 300, 20) == HIT_NORMAL, "a deleted bar is forgotten");

    bar = build(zen.widgets(), "again");
    check(zen.setTitleBar(bar), "another takes its place");
    frames(3);
    bar->buttonRect(TitleBar::Button::Close, close);
    mx = close.x + close.w * 0.5f;
    my = close.y + close.h * 0.5f;
    frames(2);
    check(!zen.mainWindow()->closeRequested(), "the window is open");
    down = true;
    frames(2);
    down = false;
    bool open = true;
    for (int i = 0; i < 5 && open; ++i) open = zen.pump();
    check(!open, "the close button closes it");

    printf(g_failed ? "%d checks failed\n" : "test_zen_titlebar: ok\n", g_failed);
    return g_failed ? 1 : 0;
}
