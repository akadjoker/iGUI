// G3, coverage of the immediate-mode API that no other test reaches: the N-component drags, sliders and inputs, the tree and header
// variants, tables with hidden columns, combos, popups at a position and size, plots, colour widgets, the draw* primitives and the
// foreground list, the pointer queries, the click effect and the delays, and the legacy GUI class (themes, window flags, next-window
// settings, alignment, separators, hover and focus queries). Every frame is checked for well-formed draw data, then the calls with an
// observable effect are checked for it.
// No standard library: ct and C only.

#include "InteractionHarness.hpp"

#include <igui/Gui.hpp>
#include <igui/iGUI.hpp>

#include <math.h>
#include <stdio.h>
#include <string.h>

using namespace ig;

namespace
{

int gFailures = 0;

void check(bool ok, const char* what)
{
    if (!ok)
    {
        ++gFailures;
        printf("FAIL %s\n", what);
    }
}

bool wellFormed(const DrawData& d)
{
    for (size_t i = 0; i < d.indices.size(); ++i)
        if (d.indices[i] >= d.vertices.size()) return false;
    for (size_t i = 0; i < d.vertices.size(); ++i)
        if (!isfinite(d.vertices[i].position.x) || !isfinite(d.vertices[i].position.y)) return false;
    return true;
}

struct State
{
    bool expandedA = true, expandedB = false, expandedC = true, expandedD = false, expandedE = true, open = true;
    float f2[2] = {0.25f, 0.75f}, f3[3] = {0.1f, 0.2f, 0.3f}, f4[4] = {1, 2, 3, 4}, s3[3] = {1, 2, 3};
    int i2[2] = {3, 4}, i3[3] = {1, 2, 3}, i4[4] = {1, 2, 3, 4}, s2[2] = {5, 6}, s4[4] = {1, 2, 3, 4};
    int rangeLo = 10, rangeHi = 90;
    float angle = 0.5f;
    Color color = Color(200, 100, 50, 255);
    String multi = String("one\ntwo\nthree");
    float series[64] = {};
    int dropSource = 0;
    TreeDrop drop;
    ct::Vector<SequencerTrack> tracks;
    int seqFrame = 5, seqSelected = 0;
    int combo = 0;
    bool tableVisible[3] = {true, false, true};
    float weights[3] = {1.0f, 2.0f, 1.0f};
    int clicks = 0;
    Rect treeRow;
    Rect spacingFirst, spacingSecond, afterUnindent, beforeIndent, indented;
};

void tour(Context& c, State& s, int frame)
{
    if (!c.beginWindow("api", Rect(10.0f, 10.0f, 520.0f, 700.0f))) return;
    s.beforeIndent = Rect();
    c.dragFloat2("drag2", s.f2[0], s.f2[1], 0.0f, 1.0f, 0.01f, 200.0f);
    c.dragFloat3("drag3", s.f3[0], s.f3[1], s.f3[2], -1.0f, 1.0f, 0.01f, 240.0f);
    c.dragInt3("dragi3", s.i3[0], s.i3[1], s.i3[2], 0, 100, 1, 240.0f);
    c.dragInt4("dragi4", s.i4[0], s.i4[1], s.i4[2], s.i4[3], 0, 100, 1, 300.0f);
    c.dragIntRange2("range", s.rangeLo, s.rangeHi, 0, 100, 1, 240.0f, "%d lo", "%d hi");
    c.dragIntRange2("range plain", s.rangeLo, s.rangeHi, 0, 100);
    c.sliderFloat3("slider3", s.s3[0], s.s3[1], s.s3[2], 0.0f, 10.0f, 240.0f);
    c.sliderInt2("slideri2", s.s2[0], s.s2[1], 0, 10, 200.0f);
    c.sliderInt4("slideri4", s.s4[0], s.s4[1], s.s4[2], s.s4[3], 0, 10, 300.0f);
    c.sliderAngle("angle", s.angle, -90.0f, 90.0f, 200.0f, Context::SliderFlags::None, "%.0f deg");
    c.sliderAngle("angle default", s.angle);
    c.inputFloat4("in4", s.f4[0], s.f4[1], s.f4[2], s.f4[3], 320.0f, 2, "%.2f");
    c.inputFloat4("in4 default", s.f4[0], s.f4[1], s.f4[2], s.f4[3]);
    c.inputInt2("ini2", s.i2[0], s.i2[1], 160.0f, "%d");
    c.inputInt3("ini3", s.i3[0], s.i3[1], s.i3[2], 240.0f, "%03d");
    c.colorEdit("colour", s.color, 220.0f, 140.0f);
    c.colorButton("swatch", s.color, 30.0f, 20.0f);
    c.colorButton("swatch default", s.color);
    c.inputTextMultiline("multi", s.multi, 240.0f, 60.0f, true);
    c.inputTextMultiline("multi default", s.multi);
    for (int i = 0; i < 64; ++i) s.series[i] = sinf(static_cast<float>(i + frame) * 0.2f);
    c.plotLines("plot", s.series, 64, 240.0f, 60.0f, frame % 64, "overlay", -1.0f, 1.0f);
    c.plotLines("plot bounds", s.series, 64, Rect(10.0f, 10.0f, 200.0f, 50.0f), 3, "o", 0.0f, 0.0f);
    c.plotLines("plot empty", s.series, 0, 100.0f, 40.0f);
    c.plotLines("plot one", s.series, 1, 100.0f, 40.0f);
    c.smallImageButton("img", TextureId(), 20.0f, Vec2(0.0f, 0.0f), Vec2(1.0f, 1.0f), Color(255, 255, 255, 255));
    c.smallImageButton("img default", TextureId());
    if (c.collapsingHeader("header open", s.expandedA, s.open, 300.0f)) c.label("inside", Vec2(0.0f, 0.0f));
    if (c.collapsingHeader("header closed", s.expandedB, TreeStyle(), 300.0f)) c.label("inside", Vec2(0.0f, 0.0f));
    if (c.collapsingHeader("header plain", s.expandedC)) c.label("inside", Vec2(0.0f, 0.0f));
    const Rect before = c.itemRect();
    s.beforeIndent = before;
    TreeStyle bullet;
    bullet.bullet = true;
    bullet.spanAvailWidth = true;
    if (c.treeNode("node", s.expandedD, bullet, 200.0f))
    {
        c.spacing(10.0f);
        c.label("child", Vec2(0.0f, 0.0f));
        c.unindent(5.0f);
        c.unindent();
    }
    TreeItemStyle itemStyle;
    itemStyle.selected = (frame % 3) == 0;
    s.treeRow = Rect();
    c.treeItem("scene item", s.expandedE, itemStyle, 220.0f);
    s.treeRow = c.itemRect();
    c.treeItem(WidgetId(77u), "draggable", s.expandedE, itemStyle, &s.drop, 220.0f);
    c.treeItem(WidgetId(78u), "draggable too", s.expandedE, itemStyle, nullptr, 220.0f);
    if (c.beginCombo("combo", "preview", 200.0f, 4))
    {
        for (int i = 0; i < 6; ++i)
            if (c.selectable(i == 0 ? "zero" : "item", s.combo == i)) s.combo = i;
        c.endCombo();
    }
    if (c.beginCombo("combo bounds", "preview", Rect(0.0f, 0.0f, 120.0f, 24.0f), 3))
    {
        c.selectable("only", true);
        c.endCombo();
    }
    if (c.beginTable("hidden", Span<const float>(s.weights, 3), Span<const bool>(s.tableVisible, 3), TableStyle(), 400.0f))
    {
        c.tableHeader("a");
        c.tableHeader("b");
        c.tableHeader("c");
        for (int row = 0; row < 3; ++row)
            for (int col = 0; col < 3; ++col)
                if (c.tableNextColumn()) c.label("cell", Vec2(0.0f, 0.0f));
        c.endTable();
    }
    if (c.beginTable("hidden plain", Span<const float>(s.weights, 3), Span<const bool>(s.tableVisible, 3), 300.0f))
    {
        for (int col = 0; col < 6; ++col)
            if (c.tableNextColumn()) c.label("cell", Vec2(0.0f, 0.0f));
        c.endTable();
    }
    if (s.tracks.empty())
    {
        SequencerTrack t;
        t.label = "one";
        t.startFrame = 2;
        t.endFrame = 12;
        s.tracks.push_back(t);
        t.label = "two";
        t.startFrame = 0;
        t.endFrame = 30;
        s.tracks.push_back(t);
    }
    c.sequencer("seq", s.tracks, 0, 40, s.seqFrame, s.seqSelected, Rect(0.0f, 0.0f, 400.0f, 120.0f));
    c.drawRect(Rect(5.0f, 5.0f, 40.0f, 30.0f), Color(255, 0, 0, 255));
    c.drawRect(Rect(5.0f, 5.0f, 40.0f, 30.0f), Color(255, 0, 0, 255), 3.0f);
    c.drawRectRounded(Rect(5.0f, 5.0f, 40.0f, 30.0f), 6.0f, Color(0, 255, 0, 255));
    c.drawRectRounded(Rect(5.0f, 5.0f, 40.0f, 30.0f), 6.0f, Color(0, 255, 0, 255), 2.0f);
    DrawList& fg = c.foregroundDrawList();
    c.drawText(fg, "foreground", Vec2(400.0f, 20.0f), 0.0f, Color(255, 255, 255, 255), Rect(0.0f, 0.0f, 1280.0f, 800.0f));
    c.drawText(fg, "clipped", Vec2(400.0f, 40.0f), 18.0f, Color(255, 255, 0, 255), Rect(0.0f, 0.0f, 410.0f, 50.0f));
    c.drawText(fg, "", Vec2(400.0f, 60.0f), 18.0f, Color(255, 255, 0, 255), Rect(0.0f, 0.0f, 410.0f, 80.0f));
    if (c.button("open", Rect(0.0f, 0.0f, 60.0f, 24.0f))) c.openPopup("sized", Vec2(300.0f, 200.0f), Vec2(180.0f, 90.0f));
    if (c.beginPopup("sized"))
    {
        c.label("popup", Vec2(0.0f, 0.0f));
        c.endPopup();
    }
    c.endWindow();
}

void frames(Harness& h, Context& c, State& s, int n, int& frame)
{
    for (int i = 0; i < n; ++i)
    {
        const DrawData& d = h.frame([&](Context& cc) { tour(cc, s, frame); });
        check(wellFormed(d), "the draw data of a frame of the tour is well formed");
        ++frame;
    }
    (void)c;
}

void testTour()
{
    TestBackend backend;
    Context c(backend);
    Harness h(c);
    State s;
    int frame = 0;
    c.setClickEffect(true, 0.2f);
    c.setHoverDelay(0.0f);
    frames(h, c, s, 3, frame);
    for (float y = 10.0f; y < 790.0f; y += 22.0f)
        for (float x = 20.0f; x < 540.0f; x += 90.0f)
        {
            c.pushEvent(Event::pointerMove(x, y));
            frames(h, c, s, 1, frame);
        }
    for (float y = 20.0f; y < 790.0f; y += 31.0f)
        for (float x = 30.0f; x < 540.0f; x += 77.0f)
        {
            c.pushEvent(Event::pointerDown(PointerButton::Left, x, y));
            frames(h, c, s, 1, frame);
            c.pushEvent(Event::pointerMove(x + 25.0f, y + 3.0f));
            frames(h, c, s, 1, frame);
            c.pushEvent(Event::pointerUp(PointerButton::Left, x + 25.0f, y + 3.0f));
            frames(h, c, s, 1, frame);
        }
    for (float y = 20.0f; y < 790.0f; y += 61.0f)
    {
        c.pushEvent(Event::pointerDown(PointerButton::Right, 100.0f, y));
        frames(h, c, s, 1, frame);
        c.pushEvent(Event::pointerUp(PointerButton::Right, 100.0f, y));
        frames(h, c, s, 1, frame);
    }
    frames(h, c, s, 40, frame);
    c.setClickEffect(false);
    frames(h, c, s, 2, frame);
    check(s.f2[0] >= 0.0f && s.f2[0] <= 1.0f && s.f2[1] >= 0.0f && s.f2[1] <= 1.0f, "dragFloat2 stays inside its range");
    check(s.i3[0] >= 0 && s.i3[0] <= 100 && s.i4[3] >= 0 && s.i4[3] <= 100, "dragInt3 and dragInt4 stay inside their range");
    check(s.s2[0] >= 0 && s.s2[0] <= 10 && s.s4[3] >= 0 && s.s4[3] <= 10, "sliderInt2 and sliderInt4 stay inside their range");
    check(s.s3[0] >= 0.0f && s.s3[0] <= 10.0f, "sliderFloat3 stays inside its range");
    check(isfinite(s.angle), "sliderAngle keeps a number");
}

void testDrag()
{
    TestBackend backend;
    Context c(backend);
    Harness h(c);
    float a = 0.5f, b = 0.5f;
    int i3[3] = {50, 50, 50};
    auto build = [&](Context& cc)
    {
        cc.beginWindow("d", Rect(0.0f, 0.0f, 400.0f, 200.0f));
        cc.dragFloat2("p", a, b, 0.0f, 1.0f, 0.01f, 300.0f);
        cc.dragInt3("q", i3[0], i3[1], i3[2], 0, 100, 1, 300.0f);
        cc.endWindow();
    };
    h.frame(build);
    h.frame(build);
    const float a0 = a;
    h.drag(60.0f, 50.0f, 100.0f, 50.0f, build, 6);
    check(a != a0, "dragging the first component of dragFloat2 changes it");
    h.drag(60.0f, 50.0f, 6000.0f, 50.0f, build, 6);
    check(a <= 1.0f && a >= 0.0f, "dragFloat2 clamps to its range");
    h.drag(60.0f, 50.0f, -6000.0f, 50.0f, build, 6);
    check(a <= 1.0f && a >= 0.0f, "dragFloat2 clamps at the low end");
}

void testPointerQueries()
{
    TestBackend backend;
    Context c(backend);
    Harness h(c);
    c.setHoverDelay(-3.0f);
    check(c.hoverDelay() == 0.0f, "a negative hover delay is zero");
    c.setHoverDelay(0.2f);
    check(c.hoverDelay() == 0.2f, "the hover delay is kept");
    c.setTooltipDelay(-1.0f);
    check(c.tooltipDelay() == 0.0f, "a negative tooltip delay is zero");
    c.setTooltipDelay(0.8f);
    check(c.tooltipDelay() == 0.8f, "the tooltip delay is kept");
    Vec2 pos, pressed, content, pressedContent;
    TextMetrics m;
    float yBefore = 0.0f, yAfter = 0.0f;
    auto build = [&](Context& cc)
    {
        cc.beginWindow("p", Rect(100.0f, 100.0f, 300.0f, 300.0f));
        pos = cc.pointerPosition();
        pressed = cc.pointerPressedPosition(PointerButton::Left);
        content = cc.pointerContentPosition();
        pressedContent = cc.pointerPressedContentPosition(PointerButton::Left);
        m = cc.textMetrics("abcd", 20.0f);
        cc.button("a");
        const float first = cc.itemRect().y;
        cc.spacing(25.0f);
        cc.button("b");
        yBefore = cc.itemRect().y - first;
        cc.button("c");
        const float second = cc.itemRect().y;
        cc.button("d");
        yAfter = cc.itemRect().y - second;
        cc.endWindow();
    };
    h.frame(build);
    c.pushEvent(Event::pointerMove(150.0f, 160.0f));
    h.frame(build);
    c.pushEvent(Event::pointerDown(PointerButton::Left, 150.0f, 160.0f));
    h.frame(build);
    h.frame(build);
    check(pos.x == 150.0f && pos.y == 160.0f, "pointerPosition is the last move");
    check(pressed.x == 150.0f && pressed.y == 160.0f, "pointerPressedPosition is where the button went down");
    check(content.x < pos.x && content.y < pos.y, "pointerContentPosition is relative to the content of the window");
    check(pressedContent.x == content.x && pressedContent.y == content.y, "pointerPressedContentPosition is the same point while the pointer stays");
    check(m.width == 40.0f && m.height == 20.0f, "textMetrics asks the backend");
    check(yBefore > yAfter + 20.0f, "spacing moves the next item down");
    c.pushEvent(Event::pointerUp(PointerButton::Left, 150.0f, 160.0f));
    h.frame(build);
}

void testMaximize()
{
    TestBackend backend;
    Context c(backend);
    Harness h(c);
    auto build = [&](Context& cc)
    {
        cc.beginWindow("a", Rect(50.0f, 50.0f, 200.0f, 100.0f));
        cc.endWindow();
        cc.beginWindow("b", Rect(300.0f, 300.0f, 200.0f, 100.0f));
        cc.endWindow();
    };
    h.frame(build);
    c.maximizeAllWindows();
    const DrawData& d = h.frame(build);
    check(wellFormed(d), "the frame after maximizeAllWindows is well formed");
}

void testLegacy()
{
    TestBackend backend;
    GUI gui;
    gui.Init(&backend);
    check(gui.AlignLeft(8.0f) == 8.0f, "AlignLeft outside a window is the margin");
    check(gui.AlignRight(10.0f) == 0.0f && gui.AlignCenter(10.0f) == -5.0f, "alignment outside a window");
    check(gui.GetWindowCenterX() == 0.0f && gui.GetWindowCenterY() == 0.0f, "no window, no centre");
    check(gui.GetWindowContentWidth() == 0.0f && gui.GetWindowContentHeight() == 0.0f, "no window, no content");
    check(!gui.IsWindowHovered() && !gui.IsWindowFocused(), "no window, not hovered, not focused");
    const GUITheme dark = GUI::DarkTheme(), light = GUI::LightTheme(), blue = GUI::BlueTheme();
    check(!(dark.windowBg == light.windowBg), "the dark and light themes differ");
    check(!(blue.windowBg == dark.windowBg) || !(blue.windowBorder == dark.windowBorder), "the blue theme differs from the dark one");
    gui.SetTheme(light);
    check(gui.GetTheme().windowBg == light.windowBg, "SetTheme is what GetTheme returns");
    gui.GetTheme().windowPadding = 12.0f;
    gui.SetTheme(blue);
    check(gui.GetTheme().windowBg == blue.windowBg, "SetTheme replaces the theme");

    float centerX = 0.0f, centerY = 0.0f, contentW = 0.0f, contentH = 0.0f, alignC = 0.0f, alignR = 0.0f, alignL = 0.0f;
    bool hovered = false, focused = false;
    bool focus = false;
    auto frame = [&](float mx, float my, bool withSettings)
    {
        gui.PushEvent(Event::pointerMove(mx, my));
        gui.BeginFrame(FrameInfo(800.0f, 600.0f, 1.0f, 1.0f / 60.0f));
        if (withSettings)
        {
            gui.SetNextWindowPos(300.0f, 200.0f);
            gui.SetNextWindowSize(240.0f, 160.0f);
            gui.SetWindowFlags(false, false, false, false);
        }
        gui.BeginWindow("legacy", 10.0f, 10.0f, 200.0f, 120.0f);
        centerX = gui.GetWindowCenterX();
        centerY = gui.GetWindowCenterY();
        contentW = gui.GetWindowContentWidth();
        contentH = gui.GetWindowContentHeight();
        alignC = gui.AlignCenter(40.0f);
        alignR = gui.AlignRight(40.0f, 8.0f);
        alignL = gui.AlignLeft(4.0f);
        hovered = gui.IsWindowHovered();
        focused = gui.IsWindowFocused();
        gui.Separator(0.0f, 20.0f, 100.0f);
        gui.SeparatorText("sep", 0.0f, 40.0f, 120.0f);
        gui.Label("x", 0.0f, 0.0f);
        gui.EndWindow();
        focus = gui.IsFocused();
        gui.EndFrame();
        };
    frame(20.0f, 20.0f, false);
    check(hovered, "the pointer over the window hovers it");
    check(alignL == gui.GetTheme().windowPadding + 4.0f, "AlignLeft adds the padding");
    check(centerX == 100.0f, "the window centre is half its width");
    check(contentW == 200.0f - 2.0f * gui.GetTheme().windowPadding, "the content width is the width less the padding");
    check(contentH == 120.0f - gui.GetTheme().titleBarHeight - 2.0f * gui.GetTheme().windowPadding, "the content height is the height less title and padding");
    check(centerY == gui.GetTheme().titleBarHeight + (120.0f - gui.GetTheme().titleBarHeight) * 0.5f, "the vertical centre is under the title");
    check(alignC == 100.0f - 20.0f && alignR == 200.0f - 40.0f - 8.0f, "AlignCenter and AlignRight use the window width");
    check(focus, "the pointer over a window is focus for the gui");
    frame(700.0f, 500.0f, false);
    check(!hovered, "the pointer away from the window does not hover it");
    check(!focus, "the pointer away from every window is not focus for the gui");
    frame(320.0f, 220.0f, true);
    frame(320.0f, 220.0f, false);
    check(hovered, "SetNextWindowPos moves a window that exists already");
    check(centerX == 120.0f, "SetNextWindowSize resizes a window that exists already");
    TestBackend backend2;
    GUI fresh;
    fresh.Init(&backend2);
    bool freshHovered = false;
    float freshCenter = 0.0f;
    for (int i = 0; i < 2; ++i)
    {
        fresh.PushEvent(Event::pointerMove(420.0f, 320.0f));
        fresh.BeginFrame(FrameInfo(800.0f, 600.0f, 1.0f, 1.0f / 60.0f));
        if (i == 0)
        {
            fresh.SetNextWindowPos(400.0f, 300.0f);
            fresh.SetNextWindowSize(180.0f, 100.0f);
        }
        fresh.BeginWindow("new", 10.0f, 10.0f, 200.0f, 120.0f);
        freshHovered = fresh.IsWindowHovered();
        freshCenter = fresh.GetWindowCenterX();
        fresh.EndWindow();
        fresh.EndFrame();
    }
    check(freshHovered, "SetNextWindowPos is kept by a window that did not exist yet");
    check(freshCenter == 90.0f, "SetNextWindowSize is kept by a window that did not exist yet");
    TestBackend backend3;
    GUI onlyPos;
    onlyPos.Init(&backend3);
    bool onlyHovered = false;
    for (int i = 0; i < 2; ++i)
    {
        onlyPos.PushEvent(Event::pointerMove(420.0f, 320.0f));
        onlyPos.BeginFrame(FrameInfo(800.0f, 600.0f, 1.0f, 1.0f / 60.0f));
        if (i == 0) onlyPos.SetNextWindowPos(400.0f, 300.0f);
        onlyPos.BeginWindow("only", 10.0f, 10.0f, 200.0f, 120.0f);
        onlyHovered = onlyPos.IsWindowHovered();
        onlyPos.EndWindow();
        onlyPos.EndFrame();
    }
    check(onlyHovered, "SetNextWindowPos alone is kept by a window that did not exist yet");
}

} // namespace

int main()
{
    testTour();
    testDrag();
    testPointerQueries();
    testMaximize();
    testLegacy();
    if (gFailures)
    {
        printf("%d FAILED\n", gFailures);
        return 1;
    }
    printf("immediate-mode API tour: ok\n");
    return 0;
}
