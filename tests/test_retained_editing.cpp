// What the editors do with their own data while it changes under them: an item removed before the one that is
// selected, edited or dragged, two stops of a gradient at the same place, a snap grid wider than the steps of a
// drag, a grid drawn where a float no longer advances. igui_retained_editing_tests [scenario]
// No standard library: ct and C only.

#include "RetainedHarness.hpp"

#include <igui/widgets/AudioWidgets.hpp>
#include <igui/widgets/AutomotiveWidgets.hpp>
#include <igui/widgets/BasicWidgets.hpp>
#include <igui/widgets/ChartWidgets.hpp>
#include <igui/widgets/DataWidgets.hpp>
#include <igui/widgets/GizmoWidgets.hpp>
#include <igui/widgets/InputWidgets.hpp>
#include <igui/widgets/LayoutWidgets.hpp>
#include <igui/widgets/NodeEditor.hpp>
#include <igui/widgets/TextInputWidgets.hpp>
#include <igui/widgets/ThumbnailGrid.hpp>
#include <igui/widgets/TreePropertyColorWidgets.hpp>

#include <unistd.h>

using namespace rh;

namespace
{

class Holder : public Widget
{
public:
    void layout() override
    {
        for (Widget* c: children()) c->layout();
    }
};

struct Scene
{
    Scene() : h(640.0f, 480.0f)
    {
        holder = h.root()->createChild<Holder>();
        h.relayout();
    }
    template<class W>
    W* put(float w, float hgt)
    {
        W* made = holder->createChild<W>();
        made->setRect(Rect(100.0f, 100.0f, w, hgt));
        h.relayout();
        return made;
    }
    // A drag in small steps, the way a hand moves a mouse.
    void drag(float x0, float y0, float x1, float y1, int steps)
    {
        h.moveTo(x0, y0);
        h.down();
        for (int i = 1; i <= steps; ++i)
        {
            const float f = static_cast<float>(i) / static_cast<float>(steps);
            h.moveTo(x0 + (x1 - x0) * f, y0 + (y1 - y0) * f);
        }
        h.up();
    }
    Harness h;
    Widget* holder;
};

bool near(float a, float b, float tolerance = 0.01f)
{
    return fabsf(a - b) <= tolerance;
}

// ── Gizmo2D ──────────────────────────────────────────────────────────────────

void testGizmoSnapSlowDrag()
{
    printf("Gizmo2D: a slow drag moves on the snap grid as a fast one does\n");
    float ended[2] = { 0.0f, 0.0f };
    for (int slow = 0; slow < 2; ++slow)
    {
        Scene s;
        Panel* area = s.put<Panel>(400.0f, 300.0f);
        Gizmo2D* g = area->createChild<Gizmo2D>();
        s.h.relayout();
        g->setPosition(100.0f, 100.0f);
        g->setSnapTranslate(10.0f);
        float told = 0.0f;
        g->onTranslate.connect([&told](float dx, float) { told += dx; });
        s.drag(200.0f, 200.0f, 253.0f, 200.0f, slow ? 53 : 1);
        ended[slow] = g->positionX();
        check(near(g->positionX(), 150.0f), "53 pixels on a grid of 10 are 50");
        check(near(told, g->positionX() - 100.0f), "the deltas it told add up to where it is");
    }
    check(near(ended[0], ended[1]), "the number of mouse events does not change where it ends");
}

void testGizmoRotateAcrossHalfTurn()
{
    printf("Gizmo2D: a turn through the half turn does not jump\n");
    Scene s;
    Panel* area = s.put<Panel>(400.0f, 300.0f);
    Gizmo2D* g = area->createChild<Gizmo2D>();
    s.h.relayout();
    g->setPosition(200.0f, 150.0f);
    g->setMode(GizmoMode::Rotate);
    g->setAxisLength(100.0f); // the ring is at 80
    float last = 0.0f, jump = 0.0f;
    g->onRotate.connect([&](float deg) {
        jump = maxf(jump, fabsf(deg - last));
        last = deg;
    });
    const float cx = 300.0f, cy = 250.0f;
    s.h.moveTo(cx + 80.0f, cy);
    s.h.down();
    for (int deg = 5; deg <= 270; deg += 5)
    {
        const float a = static_cast<float>(deg) * 3.14159265f / 180.0f;
        s.h.moveTo(cx + 80.0f * cosf(a), cy + 80.0f * sinf(a));
    }
    s.h.up();
    check(jump < 10.0f, "each step of five degrees turns it about five degrees");
    check(near(g->rotation(), 270.0f, 1.0f), "three quarters of a turn is 270 degrees");
}

// ── GradientEditor ───────────────────────────────────────────────────────────

// The place of a stop's handle: the bar is inset 8 pixels, its handles are under it.
float stopX(const GradientEditor* g, float pos)
{
    const Rect r = g->absoluteRect();
    return r.x + 8.0f + pos * (r.w - 16.0f);
}
float stopY(const GradientEditor* g)
{
    return g->absoluteRect().y + 2.0f + g->barHeight() + 6.0f;
}
const Color kRed(255, 0, 0, 255), kGreen(0, 255, 0, 255), kBlue(0, 0, 255, 255);

GradientEditor* gradient(Scene& s)
{
    GradientEditor* g = s.put<GradientEditor>(316.0f, 58.0f);
    g->clearStops();
    g->addStop(0.0f, kRed);
    g->addStop(0.5f, kGreen);
    g->addStop(1.0f, kBlue);
    return g;
}
float positionOf(const GradientEditor* g, const Color& c)
{
    for (const GradientStop& st: g->stops())
        if (st.color.r == c.r && st.color.g == c.g && st.color.b == c.b) return st.pos;
    return -1.0f;
}

void testGradientDragOverAnotherStop()
{
    printf("GradientEditor: a stop dragged onto another is still the one that is dragged\n");
    Scene s;
    GradientEditor* g = gradient(s);
    const float y = stopY(g);
    s.h.moveTo(stopX(g, 0.5f), y);
    s.h.down();
    s.h.moveTo(stopX(g, 0.2f), y);
    s.h.moveTo(stopX(g, -0.3f), y); // past the end: both are at 0
    s.h.moveTo(stopX(g, 0.3f), y);
    s.h.up();
    check(near(positionOf(g, kRed), 0.0f), "the stop at the start did not move");
    check(near(positionOf(g, kGreen), 0.3f), "the dragged one came back");
    check(g->selectedStop() >= 0 && g->stops()[static_cast<size_t>(g->selectedStop())].color.g == 255, "and is the one selected");
}

void testGradientSelectionFollows()
{
    printf("GradientEditor: the selection stays on its stop\n");
    Scene s;
    GradientEditor* g = gradient(s);
    s.h.click(stopX(g, 1.0f), stopY(g));
    check(g->selectedStop() == 2, "the last stop is selected");
    g->removeStop(0);
    check(g->selectedStop() == 1, "a stop removed before it moves the index with it");
    g->addStop(0.1f, kRed);
    check(g->selectedStop() == 2, "so does one added before it");
    g->setStopPos(2, 0.0f);
    check(g->selectedStop() >= 0 && g->stops()[static_cast<size_t>(g->selectedStop())].color.b == 255, "and moving it to the front");
}

void testGradientRemoveWhileDragging()
{
    printf("GradientEditor: a stop removed under a drag\n");
    Scene s;
    GradientEditor* g = gradient(s);
    s.h.moveTo(stopX(g, 0.5f), stopY(g));
    s.h.down();
    g->removeStop(1);
    s.h.moveTo(stopX(g, 0.8f), stopY(g));
    s.h.up();
    check(near(positionOf(g, kRed), 0.0f) && near(positionOf(g, kBlue), 1.0f), "the drag does not go on with another stop");
}

// ── CurveEditor ──────────────────────────────────────────────────────────────

void testCurveZoomEnds()
{
    printf("CurveEditor: zooming in and out as far as the wheel goes\n");
    Scene s;
    CurveEditor* c = s.put<CurveEditor>(400.0f, 200.0f);
    const int id = c->addCurve("c", kRed);
    c->addKey(id, 0.0f, 0.0f);
    c->addKey(id, 2.0f, 1.0f);
    alarm(60); // (a grid whose float stops advancing never ends)
    s.h.moveTo(390.0f, 150.0f);
    for (int i = 0; i < 400; ++i) s.h.wheel(1.0f);
    check(c->viewMaxT() > c->viewMinT() && c->viewMaxV() > c->viewMinV(), "the view is never empty zoomed in");
    for (int i = 0; i < 1500; ++i) s.h.wheel(-1.0f);
    check(c->viewMaxT() - c->viewMinT() < 1.0e30f, "nor infinite zoomed out");
    const float t = c->viewMaxT();
    s.h.wheel(0.0f, 1.0f);
    check(c->viewMaxT() == t, "a sideways wheel does not zoom");
    c->setViewRange(16777216.0f, 16777220.0f, 1.0e9f, 1.0e9f + 200.0f);
    s.h.frame();
    c->setViewRange(1.0f, 1.0f, 2.0f, 2.0f);
    s.h.frame();
    bool finite = true;
    for (const DrawVertex& v: GetDrawList().vertices()) finite = finite && v.x - v.x == 0.0f && v.y - v.y == 0.0f;
    check(finite, "an empty view range draws finite vertices");
    alarm(0);
}

void testCurveFitWithoutKeys()
{
    printf("CurveEditor: fitView of a curve with no keys\n");
    Scene s;
    CurveEditor* c = s.put<CurveEditor>(400.0f, 200.0f);
    c->addCurve("empty", kRed);
    c->setViewRange(0.0f, 2.0f, -1.0f, 2.0f);
    c->fitView();
    check(near(c->viewMinT(), 0.0f) && near(c->viewMaxT(), 2.0f), "the view stays where it was");
}

void testCurveSetKeyKeepsOrder()
{
    printf("CurveEditor: keys stay in time order whoever moves them\n");
    Scene s;
    CurveEditor* c = s.put<CurveEditor>(400.0f, 200.0f);
    const int id = c->addCurve("c", kRed);
    c->addKey(id, 0.0f, 0.0f);
    c->addKey(id, 1.0f, 1.0f);
    c->addKey(id, 2.0f, 0.0f);
    int toldKey = -1;
    c->onKeyChanged.connect([&toldKey](int, int key, float, float) { toldKey = key; });
    c->setKey(id, 0, 3.0f, 5.0f);
    const ct::Vector<CurveKey>& k = c->curve(id).keys;
    check(k[0].time <= k[1].time && k[1].time <= k[2].time, "sorted after setKey");
    check(near(c->evaluate(id, 3.0f), 5.0f), "the curve goes through the key that moved");
    check(near(c->evaluate(id, 1.0f), 1.0f), "and through the others");
    check(toldKey == 2, "the signal gives the index the key has now");
}

void testCurveRemoveWhileDragging()
{
    printf("CurveEditor: keys and curves removed under a drag\n");
    for (int what = 0; what < 4; ++what)
    {
        Scene s;
        CurveEditor* c = s.put<CurveEditor>(400.0f, 200.0f);
        const int id = c->addCurve("c", kRed);
        c->setViewRange(0.0f, 2.0f, 0.0f, 1.0f);
        c->addKey(id, 0.5f, 0.5f);
        c->addKey(id, 1.0f, 0.5f);
        c->addKey(id, 1.5f, 0.5f);
        // the key at 1.5: 40 pixels of margin at each side
        const float x = 100.0f + 40.0f + 0.75f * 320.0f, y = 200.0f;
        s.h.moveTo(x, y);
        s.h.down();
        s.h.moveTo(x + 3.0f, y);
        if (what == 0) c->removeKey(id, 0); // one before it
        if (what == 1) c->removeKey(id, 2); // the key itself
        if (what == 2) c->removeCurve(id);
        if (what == 3) c->clearCurves();
        s.h.moveTo(x + 20.0f, y + 10.0f);
        s.h.up();
        if (what == 0)
        {
            const ct::Vector<CurveKey>& k = c->curve(id).keys;
            check(k.size() == 2 && near(k[0].time, 1.0f, 0.001f) && k[1].time > 1.55f, "the drag goes on with the same key");
        }
        if (what == 1) check(near(c->curve(id).keys[1].time, 1.0f, 0.001f), "the drag ends with its key");
    }
}

// ── PlotWidget ───────────────────────────────────────────────────────────────

void testPlotLargeValues()
{
    printf("PlotWidget: large values close together (seconds since 1970)\n");
    Scene s;
    PlotWidget* p = s.put<PlotWidget>(400.0f, 200.0f);
    const int id = p->addSeries("s", kRed);
    ct::Vector<float> v;
    for (int i = 0; i < 40; ++i) v.push_back(1.7e9f + static_cast<float>(i) * 128.0f);
    alarm(60);
    p->setPoints(id, v);
    p->setAutoYRange(true);
    s.h.frames(2);
    p->setYRange(1.0e8f, 1.0e8f + 16.0f);
    s.h.frames(2);
    alarm(0);
    check(GetDrawList().vertices().size() < 50000, "the frame is drawn and small");
}

// Whether a text or a line is drawn (not clipped away) in a rectangle.
int inkIn(const Rect& r)
{
    const DrawList& dl = GetDrawList();
    int n = 0;
    for (size_t c = 0; c < dl.commands().size(); ++c)
    {
        const DrawCmd& cmd = dl.commands()[c];
        for (uint32_t i = 0; i < cmd.indexCount; ++i)
        {
            const DrawVertex& v = dl.vertices()[dl.indices()[cmd.indexOffset + i]];
            const Rect& k = cmd.clip;
            if (v.x > r.x && v.x < r.x + r.w && v.y > r.y && v.y < r.y + r.h && v.x >= k.x && v.x <= k.x + k.w && v.y >= k.y && v.y <= k.y + k.h) ++n;
        }
    }
    return n;
}

void testPlotRange()
{
    printf("PlotWidget: setYRange is the range that is shown, and its numbers are seen\n");
    Scene s;
    PlotWidget* p = s.put<PlotWidget>(400.0f, 200.0f);
    const int id = p->addSeries("s", kRed);
    ct::Vector<float> v;
    v.push_back(10.0f);
    v.push_back(10.0f);
    p->setPoints(id, v);
    p->setShowLegend(false);
    p->setYRange(0.0f, 20.0f);
    s.h.frame();
    // the plot area: 46 pixels of numbers at the left, 24 above and 28 under it; 10 of 20 is its middle
    const float middle = 100.0f + 24.0f + 148.0f * 0.5f;
    bool there = false;
    for (const DrawVertex& d: GetDrawList().vertices())
        there = there || (d.color.r == 255 && d.color.g == 0 && d.color.b == 0 && fabsf(d.y - middle) < 3.0f);
    check(there, "a value in the middle of the range is drawn in the middle");
    check(inkIn(Rect(101.0f, 126.0f, 43.0f, 140.0f)) > 0, "the numbers of the y axis are drawn at its left");
    check(inkIn(Rect(150.0f, 276.0f, 340.0f, 22.0f)) > 0, "those of the x axis under it");
}

// ── Audio and gauges ─────────────────────────────────────────────────────────

void testEnvelopeShortStages()
{
    printf("ADSRWidget: handles dragged where the stages leave no room, or the widget has none\n");
    Scene s;
    ADSRWidget* a = s.put<ADSRWidget>(300.0f, 120.0f);
    const float sizes[][2] = { { 300.0f, 120.0f }, { 16.0f, 16.0f }, { 4.0f, 4.0f }, { 0.0f, 0.0f } };
    for (const auto& z: sizes)
        for (int handle = 0; handle < 40; ++handle)
        {
            a->setRect(Rect(100.0f, 100.0f, z[0], z[1]));
            a->setADSR(0.001f, 0.001f, 0.5f, 5.0f);
            s.h.relayout();
            const float x = 100.0f + z[0] * static_cast<float>(handle) / 40.0f;
            for (int row = 0; row < 3; ++row)
                s.drag(x, 100.0f + z[1] * (0.1f + 0.4f * static_cast<float>(row)), x + 20.0f, 130.0f, 2);
            const float sum = a->attack() + a->decay() + a->sustain() + a->release();
            if (!(sum - sum == 0.0f))
            {
                check(false, "the stages stay finite");
                return;
            }
        }
    a->setRect(Rect(100.0f, 100.0f, 300.0f, 120.0f));
}

void testGaugeSmallTicks()
{
    printf("RadialGauge: ticks closer than one, and too many\n");
    Scene s;
    RadialGauge* g = s.put<RadialGauge>(200.0f, 200.0f);
    g->setRange(0.0f, 1.0f);
    const float intervals[] = { 0.1f, 0.2f, 0.25f, 1.0e-6f, 1.0e-30f, 100.0f };
    for (float i: intervals)
    {
        g->setTickInterval(i);
        s.h.frame();
        check(GetDrawList().vertices().size() < 30000, "the frame is drawn and small");
    }
}

void testRangesUpsideDown()
{
    printf("a range given upside down, and the ends of a view\n");
    Scene s;
    Knob* k = s.put<Knob>(80.0f, 80.0f);
    k->setRange(10.0f, 0.0f);
    k->setValue(4.0f);
    check(near(k->value(), 4.0f), "a knob from 10 to 0 holds 4");
    Fader* f = s.put<Fader>(40.0f, 200.0f);
    f->setRange(10.0f, 0.0f);
    f->setValue(4.0f);
    check(near(f->value(), 4.0f), "and so does a fader");
    s.put<WaveformView>(200.0f, 80.0f)->setViewRange(1.0f, 1.0f);
    s.put<PianoRoll>(300.0f, 200.0f)->setPitchRange(127, 127);
    s.h.frame();
}

// ── Disabled under a drag ────────────────────────────────────────────────────

void testDisabledWhileDragging()
{
    printf("a widget disabled while it is dragged lets go\n");
    Scene s;
    Slider* sl = s.put<Slider>(300.0f, 24.0f);
    s.h.moveTo(200.0f, 112.0f);
    s.h.down();
    s.h.moveTo(220.0f, 112.0f);
    sl->setEnabled(false);
    s.h.moveTo(250.0f, 112.0f);
    s.h.up();
    sl->setEnabled(true);
    const float value = sl->value();
    s.h.moveTo(300.0f, 112.0f);
    s.h.moveTo(350.0f, 112.0f);
    check(near(sl->value(), value, 0.0001f), "enabled again, it does not follow a pointer with no button down");

    // two buttons held: the first one up is not the end of it
    s.h.moveTo(200.0f, 112.0f);
    s.h.down(0);
    s.h.down(1);
    sl->setEnabled(false);
    s.h.up(1);
    s.h.up(0);
    sl->setEnabled(true);
    const float again = sl->value();
    s.h.moveTo(320.0f, 112.0f);
    check(near(sl->value(), again, 0.0001f), "with another button held too");

    Button* b = s.put<Button>(100.0f, 30.0f);
    sl->setVisible(false);
    int clicks = 0;
    b->clicked.connect([&clicks] { ++clicks; });
    s.h.moveTo(120.0f, 110.0f);
    s.h.down();
    b->setEnabled(false);
    s.h.up();
    b->setEnabled(true);
    s.h.frame();
    check(clicks == 0, "a button disabled while it is held is not clicked");
    s.h.click(120.0f, 110.0f);
    check(clicks == 1, "and works again afterwards");
}

// ── DataGrid, NodeEditor, Carousel ───────────────────────────────────────────

void testGridRowRemovedWhileEditing()
{
    printf("DataGrid: a row removed while a cell is edited\n");
    for (int what = 0; what < 3; ++what)
    {
        Scene s;
        DataGrid* g = s.put<DataGrid>(400.0f, 200.0f);
        g->addColumn("A", 200.0f);
        static const char* const names[] = { "a", "b", "c", "d" };
        for (const char* n: names)
        {
            ct::Vector<String> cells;
            cells.push_back(n);
            g->addRow(cells);
        }
        s.h.app.setFocused(g);
        g->setSelectedRow(2);
        s.h.key(Key::Return);
        s.h.type("X");
        if (what == 0) g->removeRow(0);
        if (what == 1) g->removeRow(2);
        if (what == 2)
        {
            g->clearRows();
            for (const char* n: names)
            {
                ct::Vector<String> cells;
                cells.push_back(n);
                g->addRow(cells);
            }
        }
        s.h.key(Key::Return);
        if (what == 0)
        {
            check(g->cell(0, 0) == String("b") && g->cell(2, 0) == String("d"), "the other rows keep their text");
            check(strchr(g->cell(1, 0).c_str(), 'X') != nullptr, "what was typed is in the row that was edited");
        }
        else
            for (int r = 0; r < (what == 1 ? 3 : 4); ++r) check(!strchr(g->cell(r, 0).c_str(), 'X'), "what was typed for a row that is gone goes nowhere");
    }
}

void testGridSelectionFollows()
{
    printf("DataGrid: the selection goes up with its row\n");
    Scene s;
    DataGrid* g = s.put<DataGrid>(400.0f, 200.0f);
    g->addColumn("A", 200.0f);
    for (int i = 0; i < 5; ++i)
    {
        ct::Vector<String> cells;
        cells.push_back("x");
        g->addRow(cells);
    }
    g->setSelectedRow(3);
    g->removeRow(1);
    check(g->selectedRow() == 2 && g->isSelected(2) && !g->isSelected(3), "a row removed before it");
    g->removeRow(2);
    check(g->selectedRow() == -1 && !g->isSelected(2), "and the row itself");
}

void testNodeRemovedWhileDragging()
{
    printf("NodeEditor: a node removed under a drag\n");
    for (int what = 0; what < 2; ++what)
    {
        Scene s;
        NodeEditor* n = s.put<NodeEditor>(500.0f, 300.0f);
        n->addNode("A", 20.0f, 20.0f);
        const int b = n->addNode("B", 250.0f, 20.0f);
        s.h.frame();
        const float x = 100.0f + 250.0f + 30.0f, y = 100.0f + 20.0f + 8.0f;
        s.h.moveTo(x, y);
        s.h.down();
        s.h.moveTo(x + 10.0f, y + 10.0f);
        const float moved = n->node(b).x;
        check(moved > 255.0f, "the node is being dragged");
        n->removeNode(what == 0 ? 0 : b);
        s.h.moveTo(x + 40.0f, y + 10.0f);
        s.h.up();
        if (what == 0) check(n->node(0).x > moved + 20.0f, "the drag goes on with the same node");
        else
            check(near(n->node(0).x, 20.0f), "the drag ends with its node");
    }
}

void testCarouselRemoveBefore()
{
    printf("Carousel: a page removed before the current one\n");
    Scene s;
    Carousel* c = s.put<Carousel>(300.0f, 200.0f);
    c->addPage<Label>("one");
    Label* two = c->addPage<Label>("two");
    c->addPage<Label>("three");
    c->setCurrentPage(1);
    s.h.io().deltaTime = 0.5f;
    s.h.frames(8);
    c->removePage(0);
    s.h.frames(8);
    check(c->currentPage() == 0 && two->isVisible(), "the page on screen stays on screen");
}

// While something is typed, the keys it has no use for reach the shortcuts of the application.
void shortcutsPast(Scene& s, const char* what, bool ownUndo = true)
{
    int heard = 0;
    const auto slot = s.h.app.unhandledKey.connect([&](KeyEvent&) { ++heard; });
    s.h.key(Key::S, false, true);
    check(heard == 1, what);
    s.h.key(Key::Z, false, true);
    check(heard == (ownUndo ? 1 : 2), "undo stays only with a field that has its own");
    heard = 1;
    s.h.key(Key::Delete);
    s.h.key('a');
    check(heard == 1, "Delete and letters stay with the text");
    check(s.h.app.textInputWidget() != nullptr, "and the text is still being typed");
    s.h.app.unhandledKey.disconnect(slot);
}

void testTypingLeavesShortcuts()
{
    {
        Scene s;
        s.h.app.setFocused(s.put<TextInput>(200.0f, 24.0f));
        shortcutsPast(s, "Ctrl+S goes past a text field");
    }
    {
        Scene s;
        TreeView* tree = s.put<TreeView>(200.0f, 200.0f);
        TreeNode* node = tree->addRoot("Lamp");
        s.h.relayout();
        tree->setRenameEnabled(true);
        check(tree->beginRename(node), "the node is renamed");
        s.h.frame();
        shortcutsPast(s, "Ctrl+S goes past a tree rename");
    }
    {
        Scene s;
        ThumbnailGrid* grid = s.put<ThumbnailGrid>(300.0f, 200.0f);
        grid->addItem("photo");
        s.h.relayout();
        grid->setRenameEnabled(true);
        grid->beginRename(0);
        s.h.frame();
        shortcutsPast(s, "Ctrl+S goes past a thumbnail rename");
    }
    {
        Scene s;
        DataGrid* grid = s.put<DataGrid>(300.0f, 200.0f);
        grid->addColumn("A", 100.0f);
        grid->addRow({ "x" });
        s.h.relayout();
        grid->setSelectedRow(0);
        s.h.app.setFocused(grid);
        s.h.key(Key::Return);
        shortcutsPast(s, "Ctrl+S goes past a grid cell being edited", false);
    }
}

} // namespace

int main(int argc, char** argv)
{
    const char* only = argc > 1 ? argv[1] : nullptr;
    setvbuf(stdout, nullptr, _IOLBF, 0);
#define RUN(fn) \
    if (!only || strcmp(only, #fn) == 0) fn()
    RUN(testGizmoSnapSlowDrag);
    RUN(testGizmoRotateAcrossHalfTurn);
    RUN(testGradientDragOverAnotherStop);
    RUN(testGradientSelectionFollows);
    RUN(testGradientRemoveWhileDragging);
    RUN(testCurveZoomEnds);
    RUN(testCurveFitWithoutKeys);
    RUN(testCurveSetKeyKeepsOrder);
    RUN(testCurveRemoveWhileDragging);
    RUN(testPlotLargeValues);
    RUN(testPlotRange);
    RUN(testEnvelopeShortStages);
    RUN(testGaugeSmallTicks);
    RUN(testRangesUpsideDown);
    RUN(testDisabledWhileDragging);
    RUN(testGridRowRemovedWhileEditing);
    RUN(testGridSelectionFollows);
    RUN(testNodeRemovedWhileDragging);
    RUN(testTypingLeavesShortcuts);
    RUN(testCarouselRemoveBefore);
    shutdown();
    if (failures()) printf("%d checks failed\n", failures());
    else
        printf("ok\n");
    return failures() ? 1 : 0;
}
