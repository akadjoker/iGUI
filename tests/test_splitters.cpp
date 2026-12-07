#include "AllocCounter.hpp"
#include "InteractionHarness.hpp"
#include "RasterScreen.hpp"

#include <igui/widgets/DockPanel.hpp>
#include <igui/widgets/LayoutWidgets.hpp>
#include <igui/widgets/TextInputWidgets.hpp>
#include <igui/widgets/WidgetSerializer.hpp>

namespace
{

namespace rt = ig::retained;
using rh::check;

bool near(float a, float b)
{
    return fabsf(a - b) < 0.01f;
}

struct CollapseEvents
{
    int count = 0;
    int index = -1;
    bool closed = false;

    void listen(rt::Signal<int, bool>& signal)
    {
        signal.connect([this](int child, bool collapsed) {
            ++count;
            index = child;
            closed = collapsed;
        });
    }
};

void retainedSplitter()
{
    rt::Theme::instance() = rt::Theme::dark();
    rt::Theme::instance().layout.splitAnimationSeconds = 0.0f;
    rh::Harness h(320, 220);
    auto* splitter = h.root()->createChild<rt::Splitter>();
    auto* first = splitter->createChild<rt::Panel>();
    auto* second = splitter->createChild<rt::Panel>();
    splitter->setHandleSize(6);
    splitter->setMinSize(40);
    splitter->setRatio(0.375f);
    h.relayout();
    const float oldWidth = first->rect().w;
    h.click(oldWidth + 3, 110);
    check(first->rect().w == oldWidth, "splitter is opt-in");

    CollapseEvents events;
    events.listen(splitter->collapsedChanged);
    splitter->setCollapsible(0, true);
    h.moveTo(oldWidth + 3, 80);
    check(splitter->cursor() == rt::CursorType::SizeH, "splitter has a resize cursor on the handle");
    h.moveTo(oldWidth + 3, 110);
    check(splitter->cursor() == rt::CursorType::Hand, "splitter has a hand cursor on the grip");
    h.click(oldWidth + 3, 110);
    check(splitter->isCollapsed(0) && first->rect().w == 0 && second->rect().x == 6,
            "splitter closes to zero with the full handle at the edge");
    check(events.count == 1 && events.index == 0 && events.closed, "splitter emits collapse once");
    h.click(3, 80);
    check(!splitter->isCollapsed(0) && near(first->rect().w, oldWidth),
            "splitter reopens from outside the grip at the old width");
    check(events.count == 2 && !events.closed, "splitter emits reopening once");

    h.moveTo(oldWidth + 3, 80);
    h.down();
    h.moveTo(23, 80);
    check(first->rect().w == 40, "splitter clamps at exactly half the minimum");
    h.moveTo(22, 80);
    check(first->rect().w == 0, "splitter snaps below half the minimum");
    h.up();
    h.click(3, 110);
    check(near(first->rect().w, oldWidth), "splitter remembers the width from before the drag");
    h.moveTo(oldWidth + 3, 80);
    h.down();
    h.moveTo(10, 80);
    h.up();
    h.moveTo(3, 110);
    h.down();
    h.moveTo(73, 110);
    h.up();
    check(!splitter->isCollapsed(0) && near(first->rect().w, 70),
            "dragging the closed splitter starts at the edge and reopens it");

    h.moveTo(73, 80);
    h.down();
    h.moveTo(82, 80);
    h.moveTo(83, 80);
    auto allocations = gAllocs;
    for (int i = 0; i < 30; ++i) h.moveTo(82 + (i % 2), 80);
    check(gAllocs == allocations, "splitter dragging allocates nothing per frame");
    h.up();
    h.frames(3);
    allocations = gAllocs;
    h.frames(30);
    check(gAllocs == allocations && !h.app.needsFrame(), "idle splitter allocates and schedules nothing");

    const float savedWidth = first->rect().w;
    h.click(savedWidth + 3, 110);
    rt::WidgetSerializer::registerBuiltinTypes();
    const json saved = rt::WidgetSerializer::save(splitter);
    h.root()->removeChild(splitter);
    h.resize(400, 220);
    splitter = rt::widget_cast<rt::Splitter>(rt::WidgetSerializer::load(saved, h.root()));
    h.relayout();
    check(splitter && splitter->isCollapsible(0) && splitter->isCollapsed(0),
            "serializer reloads the enabled and collapsed pane");
    if (!splitter || splitter->children().size() != 2) return;
    h.click(3, 110);
    check(near(splitter->children()[0]->rect().w, savedWidth),
            "loaded splitter restores the saved pixel width after a resize");
}

void collapsedPaneFocus()
{
    rt::Theme::instance() = rt::Theme::dark();
    rt::Theme::instance().layout.splitAnimationSeconds = 0;
    rh::Harness h(320, 220);
    auto* splitter = h.root()->createChild<rt::Splitter>();
    auto* first = splitter->createChild<rt::TextInput>();
    auto* second = splitter->createChild<rt::TextInput>();
    splitter->setCollapsible(0, true);
    h.relayout();
    h.app.setFocused(first);
    h.click(first->rect().w + 2, 110);
    h.type("hidden");
    check(first->text().empty(), "a collapsed pane stops receiving text input");
    h.key(rt::Key::Tab);
    check(h.app.focused() == second, "Tab skips the collapsed pane");
    h.click(2, 110);
    h.key(rt::Key::Tab, true);
    check(h.app.focused() == first, "reopening the pane restores its tab stop before the divider");
}

void retainedDoubleClick()
{
    rt::Theme::instance() = rt::Theme::dark();
    rh::Harness h(320, 220);
    auto* splitter = h.root()->createChild<rt::Splitter>(rt::LayoutDir::Vertical);
    splitter->setHandleSize(6);
    splitter->setCollapsible(1, true);
    auto* first = splitter->createChild<rt::Panel>();
    auto* second = splitter->createChild<rt::Panel>();
    h.relayout();
    const float barY = first->rect().h + 3;
    const float oldHeight = second->rect().h;
    h.io().deltaTime = 0.0f;
    h.click(45, barY);
    check(!splitter->isCollapsed(1), "ordinary single click outside the grip keeps the splitter open");
    h.click(45, barY);
    check(splitter->isCollapsed(1) && near(second->rect().h, oldHeight),
            "double click outside the grip starts closing the bottom pane");
    h.io().deltaTime = 0.06f;
    h.frame();
    check(second->rect().h > 0 && second->rect().h < oldHeight, "splitter animates through an intermediate size");
    h.frames(2);
    check(second->rect().h == 0, "splitter animation finishes at zero");
    h.io().deltaTime = 0.0f;
    h.click(160, 217);
    h.click(160, 217);
    check(!splitter->isCollapsed(1), "double clicking an animated grip toggles it once");
    h.io().deltaTime = 0.06f;
    h.frames(3);
    check(near(second->rect().h, oldHeight), "splitter animates back to its old height");
}

void dockSplitter()
{
    rt::Theme::instance() = rt::Theme::dark();
    rt::Theme::instance().layout.splitAnimationSeconds = 0.0f;
    rh::Harness h(320, 220);
    auto* dock = h.root()->createChild<rt::DockPanel>();
    auto* pane = dock->addPanel<rt::Panel>("Tools");
    dock->addPanel<rt::Panel>("Canvas");
    dock->setHandleSize(6);
    dock->splitOff("Tools", rt::DockSide::Right, 0.27654f);
    dock->setCollapsible("Tools", true);
    CollapseEvents events;
    events.listen(dock->collapsedChanged);
    h.relayout();
    const float oldWidth = pane->rect().w;
    const float barX = pane->rect().x - 3;
    h.moveTo(barX, 70);
    check(dock->cursor() == rt::CursorType::SizeH, "dock has a resize cursor on the handle");
    h.moveTo(barX, 110);
    check(dock->cursor() == rt::CursorType::Hand, "dock has a hand cursor on the grip");
    h.click(barX, 110);
    check(dock->isCollapsed("Tools") && pane->rect().w == 0 && !pane->isVisible(),
            "dock collapses its right-hand pane fully");
    check(dock->hasPanel("Tools") && events.count == 1 && events.index == 1 && events.closed,
            "dock preserves the tab and emits its outer child index");

    const rt::String saved = dock->saveLayout();
    check(!dock->restoreLayout("H700-1:0.7:inf[{Canvas}|{Tools}]") && dock->saveLayout() == saved,
            "dock rejects a malformed saved width and keeps the current layout");
    check(dock->restoreLayout("H700[{Canvas}|{Tools}]") && !dock->isCollapsible("Tools"),
            "dock still reads its old layout format");
    h.resize(400, 220);
    check(dock->restoreLayout(saved) && dock->saveLayout() == saved, "dock round trips its collapsed layout");
    h.frame();
    h.click(397, 70);
    check(!dock->isCollapsed("Tools") && near(pane->rect().w, oldWidth),
            "dock reopens from the outer handle at the saved width after resizing");

    h.moveTo(pane->rect().x - 3, 70);
    h.down();
    h.moveTo(386, 70);
    check(!dock->isCollapsed("Tools") && near(pane->rect().w, 394 * 0.05f),
            "dock applies its open minimum until the half-minimum threshold");
    h.moveTo(389, 70);
    check(dock->isCollapsed("Tools"), "dock drag snaps toward the right edge");
    h.up();
    h.moveTo(397, 70);
    h.down();
    h.moveTo(365, 70);
    h.moveTo(364, 70);
    check(!dock->isCollapsed("Tools") && near(pane->rect().w, 33),
            "dock drag reopens a collapsed outer pane");
    auto allocations = gAllocs;
    for (int i = 0; i < 30; ++i) h.moveTo(364 + (i % 2), 70);
    check(gAllocs == allocations, "dock dragging allocates nothing per frame");
    h.up();
    h.frames(3);
    allocations = gAllocs;
    h.frames(30);
    check(gAllocs == allocations && !h.app.needsFrame(), "idle dock allocates and schedules nothing");

    rt::Theme::instance().layout.splitAnimationSeconds = 0.12f;
    h.io().deltaTime = 0.0f;
    dock->setCollapsed("Tools", true);
    h.frame();
    const float start = pane->rect().w;
    h.io().deltaTime = 0.06f;
    h.frame();
    check(pane->rect().w < start && pane->rect().w > 0, "dock animates toward its outer edge");
    h.frames(2);
    check(pane->rect().w == 0, "dock animation ends at the edge");
}

void nestedDockSplits()
{
    rt::Theme::instance() = rt::Theme::dark();
    rt::Theme::instance().layout.splitAnimationSeconds = 0;
    rh::Harness h(320, 220);
    auto* dock = h.root()->createChild<rt::DockPanel>();
    auto* tools = dock->addPanel<rt::Panel>("Tools");
    dock->addPanel<rt::Panel>("Canvas");
    auto* timeline = dock->addPanel<rt::Panel>("Timeline");
    dock->splitOff("Tools", rt::DockSide::Left, 0.25f);
    dock->splitOff("Timeline", rt::DockSide::Bottom, 0.35f);
    dock->setCollapsible("Tools", true);
    dock->setCollapsible("Timeline", true);
    h.relayout();
    const float toolsWidth = tools->rect().w;
    const float timelineHeight = timeline->rect().h;
    h.click(toolsWidth + 2, 110);
    h.click(162, timeline->rect().y - dock->tabBarHeight() - 2);
    check(dock->isCollapsed("Tools") && dock->isCollapsed("Timeline"),
            "nested dock handles collapse independently");
    h.click(2, 110);
    check(near(tools->rect().w, toolsWidth) && dock->isCollapsed("Timeline"),
            "opening the outer pane leaves the inner pane collapsed");
    h.click((toolsWidth + 5 + 320) * 0.5f, 218);
    check(near(timeline->rect().h, timelineHeight), "the inner handle stays hittable at the bottom edge");

    h.moveTo(toolsWidth + 2, 110);
    h.down();
    dock->closePanel("Tools");
    h.moveTo(20, 110);
    h.up();
    check(!dock->hasPanel("Tools") && dock->hasPanel("Canvas"),
            "pruning a split cancels its captured drag");
}

struct CursorBackend : ig::TestBackend
{
    ig::PointerCursor cursor = ig::PointerCursor::Arrow;

    void setPointerCursor(ig::PointerCursor value) override
    {
        cursor = value;
    }
};

struct ImmediateSplitter
{
    CursorBackend backend;
    ig::Context context{backend};
    ig::SplitterAxis axis = ig::SplitterAxis::Vertical;
    ig::SplitterSide side = ig::SplitterSide::First;
    float value = 110;
    bool collapsed = false;
    bool toggled = false;

    const ig::DrawData& frame(float delta = 0.0f)
    {
        context.beginFrame(ig::FrameInfo(320, 240, 1, delta));
        ig::Context::WindowOptions options;
        options.titleBar = options.move = options.resize = options.saveSettings = false;
        options.fixedBounds = true;
        if (context.beginWindow("Splitter", {0, 0, 320, 240}, options))
        {
            float position = 110;
            bool closed = false;
            const float maximum = axis == ig::SplitterAxis::Vertical ? 260.0f : 160.0f;
            context.splitter("grip", position, closed, 40, maximum, axis, {10, 10, 280, 200}, 6, side);
            value = position;
            collapsed = closed;
            toggled = context.isItemToggledOpen();
            context.endWindow();
        }
        return context.endFrame();
    }

    void move(float x, float y)
    {
        context.pushEvent(ig::Event::pointerMove(x, y));
        frame();
    }
    void down(float x, float y)
    {
        context.pushEvent(ig::Event::pointerDown(ig::PointerButton::Left, x, y));
        frame();
    }
    void up(float x, float y)
    {
        context.pushEvent(ig::Event::pointerUp(ig::PointerButton::Left, x, y));
        frame();
    }
    void click(float x, float y)
    {
        down(x, y);
        up(x, y);
    }
};

void immediateSplitter()
{
    ImmediateSplitter s;
    s.context.theme().windowPadding = 0;
    s.context.theme().splitAnimationSeconds = 0;
    s.frame(1.0f);
    s.move(120, 80);
    check(s.backend.cursor == ig::PointerCursor::ResizeHorizontal, "immediate handle shows resize cursor");
    s.move(120, 110);
    check(s.backend.cursor == ig::PointerCursor::Hand, "immediate grip shows hand cursor");
    s.context.pushEvent(ig::Event::pointerDown(ig::PointerButton::Left, 120, 110));
    s.context.pushEvent(ig::Event::pointerMove(123, 110));
    s.context.pushEvent(ig::Event::pointerUp(ig::PointerButton::Left, 120, 110));
    s.frame();
    check(!s.collapsed && near(s.value, 110), "motion within one frame prevents an immediate grip click");
    s.click(120, 110);
    check(s.collapsed && s.toggled && s.value == 0, "immediate grip closes the first pane");
    s.frame();
    check(s.collapsed && !s.toggled && s.value == 0, "immediate Context preserves state with fresh caller variables");
    s.click(13, 80);
    check(!s.collapsed && s.toggled && near(s.value, 110), "immediate collapsed handle reopens to its remembered size");

    s.down(120, 80);
    s.move(30, 80);
    check(!s.collapsed && s.value == 40, "immediate drag honors the minimum at the threshold");
    s.move(29, 80);
    check(s.collapsed && s.value == 0, "immediate splitter snaps below half the minimum");
    s.up(29, 80);
    s.click(13, 110);
    check(!s.collapsed && near(s.value, 110), "immediate splitter keeps its size from before the drag");
    s.frame(0.5f);
    s.click(120, 110);
    s.down(13, 80);
    s.move(83, 80);
    check(!s.collapsed && near(s.value, 70), "immediate splitter drags out from zero width");
    s.move(82, 80);
    auto allocations = gAllocs;
    for (int i = 0; i < 30; ++i) s.move(82 + (i % 2), 80);
    check(gAllocs == allocations, "immediate dragging allocates nothing per frame");
    s.up(83, 80);
    s.frame();
    allocations = gAllocs;
    for (int i = 0; i < 30; ++i) s.frame();
    check(gAllocs == allocations, "immediate idle frames allocate nothing");
}

void immediateAnimation()
{
    ImmediateSplitter s;
    s.axis = ig::SplitterAxis::Horizontal;
    s.side = ig::SplitterSide::Second;
    s.context.theme().windowPadding = 0;
    s.frame(1.0f);
    s.click(65, 120);
    check(!s.collapsed, "first click on the immediate handle only resizes");
    s.click(65, 120);
    check(s.collapsed && s.toggled && near(s.value, 110), "immediate double click starts closing the second pane");
    s.frame(0.06f);
    check(s.value > 110 && s.value < 200, "immediate splitter animates along its split axis");
    s.frame(0.07f);
    check(near(s.value, 200), "immediate second pane collapses to its far edge");
    s.click(150, 207);
    s.click(150, 207);
    check(!s.collapsed, "immediate double click on an animating grip toggles once");
    s.frame(0.13f);
    check(near(s.value, 110), "immediate animation restores the second pane");
}

void keyboardSplitters()
{
    rt::Theme::instance() = rt::Theme::dark();
    rt::Theme::instance().layout.splitAnimationSeconds = 0;
    {
        rh::Screen screen(320, 220);
        auto& h = screen.h;
        auto* splitter = h.root()->createChild<rt::Splitter>();
        auto* pane = splitter->createChild<rt::Panel>();
        splitter->createChild<rt::Panel>();
        splitter->setCollapsible(0, true);
        h.relayout();
        const float width = pane->rect().w;
        const int x = static_cast<int>(width) + 2;
        const auto normal = screen.take();
        h.key(rt::Key::Tab);
        const auto focused = screen.take();
        check(h.app.focused() == splitter, "Tab reaches the retained divider");
        check(normal.px[80 * normal.w + x] != focused.px[80 * focused.w + x],
                "the retained divider paints keyboard focus");
        h.key(rt::Key::Return);
        check(splitter->isCollapsed(0), "Enter collapses the retained divider");
        h.key(rt::Key::Space);
        check(!splitter->isCollapsed(0) && near(pane->rect().w, width),
                "Space restores the retained divider width");
        h.key(rt::Key::Right);
        check(pane->rect().w > width, "Right resizes the retained divider");
    }
    {
        rh::Screen screen(320, 220);
        auto& h = screen.h;
        auto* dock = h.root()->createChild<rt::DockPanel>();
        dock->addPanel<rt::Panel>("Tools");
        dock->addPanel<rt::Panel>("Canvas");
        auto* timeline = dock->addPanel<rt::Panel>("Timeline");
        dock->splitOff("Tools", rt::DockSide::Left, 0.25f);
        dock->splitOff("Timeline", rt::DockSide::Bottom, 0.35f);
        dock->setCollapsible("Tools", true);
        dock->setCollapsible("Timeline", true);
        h.relayout();
        const float height = timeline->rect().h;
        const auto normal = screen.take();
        h.key(rt::Key::Tab);
        const auto focused = screen.take();
        check(normal.px != focused.px, "the dock paints its focused divider");
        h.key(rt::Key::Return);
        check(dock->isCollapsed("Tools") && !dock->isCollapsed("Timeline"),
                "the first dock divider gets its own tab stop");
        h.key(rt::Key::Space);
        check(!dock->isCollapsed("Tools"), "Space reopens the focused dock divider");
        h.key(rt::Key::Tab);
        h.key(rt::Key::Down);
        check(timeline->rect().h < height, "the nested dock divider has its own resizing keys");
    }
    {
        ImmediateSplitter s;
        s.context.theme().windowPadding = 0;
        s.context.theme().splitAnimationSeconds = 0;
        s.frame(1);
        s.context.pushEvent(ig::Event::keyDown(ig::KeyCode::Tab));
        s.frame();
        s.context.pushEvent(ig::Event::keyDown(ig::KeyCode::Enter));
        s.frame();
        check(s.collapsed && s.toggled, "Tab and Enter activate the immediate divider");
        s.context.pushEvent(ig::Event::keyDown(ig::KeyCode::Space));
        s.frame();
        check(!s.collapsed && near(s.value, 110), "Space restores the immediate divider width");
        s.context.pushEvent(ig::Event::keyDown(ig::KeyCode::Right));
        s.frame();
        check(s.value > 110, "Right resizes the immediate divider");
    }
}

void customTabOrder()
{
    rh::Harness h(320, 220);
    auto* a = h.root()->createChild<rt::Button>("A");
    auto* b = h.root()->createChild<rt::Button>("B");
    auto* c = h.root()->createChild<rt::Button>("C");
    auto* d = h.root()->createChild<rt::Button>("D");
    h.relayout();
    h.key(rt::Key::Tab);
    check(h.app.focused() == a, "default tab order starts at the first widget in the layout");
    h.key(rt::Key::Tab);
    check(h.app.focused() == b, "default tab order follows the layout");
    check(h.app.setTabOrder(c, b) && h.app.setTabOrder(a, c), "a custom chain can be set out of order");
    check(!h.app.setTabOrder(b, a), "a circular custom chain is rejected");
    h.app.setFocused(a);
    h.key(rt::Key::Tab);
    check(h.app.focused() == c, "Tab uses the custom successor");
    h.key(rt::Key::Tab);
    check(h.app.focused() == b, "Tab follows the rest of the custom chain");
    h.key(rt::Key::Tab, true);
    check(h.app.focused() == c, "Shift+Tab reverses the custom chain");
    c->setVisible(false);
    h.app.setFocused(a);
    h.key(rt::Key::Tab);
    check(h.app.focused() == b, "a hidden custom tab stop is skipped");
    h.root()->removeChild(b);
    h.app.setFocused(a);
    h.key(rt::Key::Tab);
    check(h.app.focused() == d, "a deleted stop is removed from the custom order");
}

bool threeDots(const rh::Shot& shot, int x, int y, bool vertical)
{
    const auto pixel = [&](int offset) {
        const int px = x + (vertical ? 0 : offset);
        const int py = y + (vertical ? offset : 0);
        return shot.px[py * shot.w + px];
    };
    const uint32_t bar = pixel(9);
    return pixel(-5) == pixel(0) && pixel(0) == pixel(5) && pixel(0) != bar &&
            pixel(-10) == bar && pixel(-3) == bar && pixel(2) == bar;
}

rh::Shot rasterImmediate(const ig::DrawData& draw)
{
    rt::DrawList list;
    rt::Mesh mesh;
    mesh.vertices.reserve(draw.vertices.size());
    for (const auto& v: draw.vertices)
        mesh.vertices.push_back({v.position.x, v.position.y, v.uv.x, v.uv.y, v.color});
    for (const auto& command: draw.commands)
    {
        if (command.type != ig::DrawCommandType::Geometry) continue;
        const auto& g = command.payload.geometry;
        mesh.indices.clear();
        mesh.indices.reserve(g.indexCount);
        for (uint32_t i = 0; i < g.indexCount; ++i)
            mesh.indices.push_back(g.vertexOffset + draw.indices[g.firstIndex + i]);
        list.pushClip(g.clip);
        list.addMesh(mesh, 0.0f, 0.0f);
        list.popClip();
    }
    rt::DrawData data;
    data.displayWidth = draw.displaySize.x;
    data.displayHeight = draw.displaySize.y;
    data.passes.push_back({&list, {}});
    rh::Shot shot;
    shot.w = 320;
    shot.h = 240;
    shot.px.resize(shot.w * shot.h);
    ig::zen::SoftRaster raster;
    raster.setSamples(1);
    raster.render(data, shot.px.data(), shot.w, shot.h, shot.w, 0xff000000u);
    return shot;
}

void rasterGrips()
{
    for (int i = 0; i < rt::Theme::kPresetCount; ++i)
    {
        rt::Theme::instance() = rt::Theme::byName(rt::Theme::presetName(i));
        rt::Theme::instance().layout.splitAnimationSeconds = 0;
        rh::Screen screen(320, 220);
        auto* splitter = screen.h.root()->createChild<rt::Splitter>();
        splitter->createChild<rt::Panel>();
        splitter->createChild<rt::Panel>();
        splitter->setHandleSize(6);
        splitter->setCollapsible(0, true);
        splitter->setCollapsed(0, true);
        screen.h.relayout();
        const auto normal = screen.take();
        check(threeDots(normal, 2, 110, true), "retained preset raster has three vertical dots");
        screen.h.moveTo(2, 110);
        const auto hot = screen.take();
        check(threeDots(hot, 2, 110, true) && hot.px[110 * hot.w + 2] != normal.px[110 * normal.w + 2],
                "retained preset raster distinguishes grip hover");

        screen.h.root()->removeChild(splitter);
        auto* dock = screen.h.root()->createChild<rt::DockPanel>();
        dock->addPanel<rt::Panel>("Canvas");
        dock->addPanel<rt::Panel>("Timeline");
        dock->splitOff("Timeline", rt::DockSide::Bottom, 0.3f);
        dock->setHandleSize(6);
        dock->setCollapsible("Timeline", true);
        dock->setCollapsed("Timeline", true);
        screen.h.relayout();
        const auto dockNormal = screen.take();
        check(threeDots(dockNormal, 160, 216, false), "dock preset raster has three horizontal dots");
        screen.h.moveTo(160, 216);
        const auto dockHot = screen.take();
        check(threeDots(dockHot, 160, 216, false) &&
                        dockHot.px[216 * dockHot.w + 160] != dockNormal.px[216 * dockNormal.w + 160],
                "dock preset raster distinguishes grip hover");
    }

    const ig::ThemePreset presets[] = {ig::ThemePreset::Dark, ig::ThemePreset::Light,
        ig::ThemePreset::Blender, ig::ThemePreset::VSCode};
    for (const auto preset: presets)
    {
        ImmediateSplitter s;
        s.context.setTheme(ig::makeTheme(preset));
        s.context.theme().windowPadding = 0;
        const auto normal = rasterImmediate(s.frame());
        check(threeDots(normal, 119, 110, true), "immediate preset raster has three vertical dots");
        s.move(120, 110);
        const auto hot = rasterImmediate(s.frame());
        check(threeDots(hot, 119, 110, true) && hot.px[110 * hot.w + 119] != normal.px[110 * normal.w + 119],
                "immediate preset raster distinguishes grip hover");
    }
}

} // namespace

int main()
{
    retainedSplitter();
    collapsedPaneFocus();
    retainedDoubleClick();
    dockSplitter();
    nestedDockSplits();
    immediateSplitter();
    immediateAnimation();
    rasterGrips();
    keyboardSplitters();
    customTabOrder();
    rh::shutdown();
    printf("splitters: %d failures\n", rh::failures());
    return rh::failures() ? 1 : 0;
}
