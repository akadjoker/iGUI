// Round 11, part 2 item 1 (docs/ROUND11.md): the software rasteriser draws a Mesh by reference, as the OpenGL renderer does. A chart's layer
// (a Mesh) is not copied into the frame's draw list: the list holds a command that names the mesh and the rasteriser reads it, converts its
// vertices once and keeps them while the mesh, its place and the camera do not change.
//   - the picture is bit for bit the one the copy gives (IO::retainedMeshes false), with one sample per pixel and with the default 2x2;
//   - a clock and a pointer that move do not convert the mesh again, and the picture follows them;
//   - new data (a new revision) is drawn, never the old layer: the frame cache of the rasteriser knows the mesh (the signature has it);
//   - a chart that goes away takes its mesh with it (the rasteriser forgets it); another chart, another place, another size: all as the copy.
// No standard library: ct and C only.

#include "RasterScreen.hpp"

#include <igui/widgets/PlotChart.hpp>

using namespace rh;

namespace
{

struct Signal
{
    ct::Vector<double> x, y;
    void make(size_t n, double hz, double phase)
    {
        x.resize(n);
        y.resize(n);
        for (size_t i = 0; i < n; ++i)
        {
            x[i] = static_cast<double>(i) * 0.005;
            y[i] = sin(x[i] * hz * 6.2831853 + phase) * (1.0 + 0.3 * sin(x[i] * 0.7));
        }
    }
};

// A window with a chart of two series; `samples` per axis in the rasteriser.
struct Scene
{
    Screen screen;
    PlotChart* chart = nullptr;
    Signal a, b;
    Scene(int samples) : screen(900.0f, 420.0f)
    {
        screen.setSamples(samples);
        Harness& h = screen.h;
        Widget* holder = h.root()->createChild<Widget>();
        holder->setRect({ 0, 0, 900, 420 });
        chart = holder->createChild<PlotChart>();
        chart->setRect({ 0, 0, 900, 420 });
        a.make(6000, 1.5, 0.0);
        b.make(6000, 4.0, 1.0);
        PlotSeriesInfo info;
        info.id = 1;
        info.name = "a";
        chart->setSeries(info);
        chart->setSeriesData(1, a.x.data(), a.y.data(), a.x.size(), 1);
        info.id = 2;
        info.name = "b";
        chart->setSeries(info);
        chart->setSeriesData(2, b.x.data(), b.y.data(), b.x.size(), 1);
        chart->fit();
        h.relayout();
        h.frames(3);
    }
    // the picture of one frame, with the mesh copied into the list or drawn by reference
    Shot shot(bool byReference)
    {
        screen.h.io().retainedMeshes = byReference;
        chart->setClock(clock_, true); // (a change: the frame is painted)
        screen.h.frame();
        return screen.take();
    }
    // how many mesh commands the last frame's list holds
    int meshCommands() const
    {
        int n = 0;
        for (const DrawPass& pass: GetDrawData()->passes)
            if (pass.list)
                for (size_t i = 0; i < pass.list->specials().size(); ++i)
                    if (pass.list->specials()[i].mesh) ++n;
        return n;
    }
    double clock_ = 1.0;
};

void testSameAsTheCopy(int samples)
{
    Scene s(samples);
    char what[160];
    const Shot copy = s.shot(false);
    check(s.meshCommands() == 0, "copied: the list has no command that names a mesh");
    const Shot ref = s.shot(true);
    snprintf(what, sizeof what, "by reference, %d sample(s): the list names the mesh (%d commands)", samples, s.meshCommands());
    check(s.meshCommands() >= 1, what);
    snprintf(what, sizeof what, "by reference, %d sample(s): the same pixels as the copy (%d differ)", samples, differing(copy, ref, 0, 0, 900, 420));
    check(differing(copy, ref, 0, 0, 900, 420) == 0, what);
    int painted = 0;
    for (const uint32_t p: ref.px) painted += (p != 0xff000000u) ? 1 : 0;
    check(painted > 20000, "and there is a picture (a chart on a dark window)");

    // the clock and the pointer move: the picture follows, and is the copy's each time
    int bad = 0;
    for (int i = 0; i < 6; ++i)
    {
        s.clock_ = 1.0 + 0.4 * i;
        s.screen.h.io().mouseX = 100.0f + 90.0f * static_cast<float>(i);
        s.screen.h.io().mouseY = 150.0f;
        const Shot r = s.shot(true);
        const Shot c = s.shot(false);
        bad += differing(r, c, 0, 0, 900, 420) != 0 ? 1 : 0;
    }
    check(bad == 0, "a clock and a pointer that move: by reference is the copy's picture every frame");
    // and a frame that is the same twice is a frame from the rasteriser's cache: the same picture
    const Shot first = s.shot(true);
    const Shot again = s.shot(true);
    check(differing(first, again, 0, 0, 900, 420) == 0, "the same frame twice: the same picture");
}

void testNewDataIsDrawn()
{
    Scene s(2);
    const Shot before = s.shot(true);
    // the same chart with other numbers and a new revision: the layer is made again, and that is what is drawn
    Signal other;
    other.make(6000, 9.0, 2.0);
    s.chart->setSeriesData(1, other.x.data(), other.y.data(), other.x.size(), 2);
    s.chart->fit();
    s.screen.h.frames(2);
    const Shot after = s.shot(true);
    check(differing(before, after, 0, 0, 900, 420) > 500, "new data: the picture changes (not the old layer from a cache)");
    const Shot copy = s.shot(false);
    check(differing(after, copy, 0, 0, 900, 420) == 0, "and it is the picture the copy gives of the new data");
    // zoomed: the layer is made again for the view
    s.chart->setViewX(0.0, 5.0);
    s.screen.h.frames(2);
    const Shot zoomedRef = s.shot(true);
    const Shot zoomedCopy = s.shot(false);
    check(differing(zoomedRef, zoomedCopy, 0, 0, 900, 420) == 0, "zoomed: by reference is the copy's picture");
    check(differing(after, zoomedRef, 0, 0, 900, 420) > 500, "and the zoom shows");
}

void testTwoChartsAndAGoneOne()
{
    Scene s(2);
    Harness& h = s.screen.h;
    // a second chart over the first (another place: the mesh is drawn at an offset)
    Signal c;
    c.make(3000, 3.0, 0.5);
    auto* second = h.root()->createChild<PlotChart>();
    second->setRect({ 450, 210, 440, 200 });
    PlotSeriesInfo info;
    info.id = 7;
    info.name = "c";
    second->setSeries(info);
    second->setSeriesData(7, c.x.data(), c.y.data(), c.x.size(), 1);
    second->fit();
    h.relayout();
    h.frames(2);
    const Shot ref = s.shot(true);
    check(s.meshCommands() >= 2, "two charts: two meshes named in the list");
    const Shot copy = s.shot(false);
    check(differing(ref, copy, 0, 0, 900, 420) == 0, "two charts, the second at another place: the copy's picture");
    // the second goes away (its mesh dies: the rasteriser must not keep drawing it, nor read it)
    second->parent()->removeChild(second); // (removes and deletes it)
    h.relayout();
    h.frames(2);
    const Shot gone = s.shot(true);
    const Shot goneCopy = s.shot(false);
    check(differing(gone, goneCopy, 0, 0, 900, 420) == 0, "a chart removed: the picture without it, as the copy");
    check(differing(gone, ref, 430, 190, 900, 420) > 100, "and it is gone from where it was");
    // a window that is resized: the layer is made again, and drawn at the new size
    h.resize(700.0f, 400.0f);
    s.chart->setRect({ 0, 0, 700, 400 });
    h.relayout();
    h.frames(2);
    h.io().retainedMeshes = true;
    h.frame();
    check(s.meshCommands() >= 1, "after a resize the mesh is still named");
}

} // namespace

int main()
{
    testSameAsTheCopy(1);
    testSameAsTheCopy(2);
    testNewDataIsDrawn();
    testTwoChartsAndAGoneOne();
    shutdown();
    if (failures())
    {
        printf("softmesh: %d failure(s)\n", failures());
        return 1;
    }
    printf("softmesh: all checks passed\n");
    return 0;
}
