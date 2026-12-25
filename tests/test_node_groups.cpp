// NodeEditor frames around nodes (and the minimap): the mouse and the keys, what moves with a frame, handlers that change the graph or
// take the editor away, and bad input. With an argument, a picture of an editor is written there (PPM).
#include "AllocCounter.hpp"
#include "RasterScreen.hpp"

#include <igui/widgets/NodeEditor.hpp>
#include <igui/widgets/WidgetSerializer.hpp>

#include <math.h>
#include <stdio.h>

using namespace rh;

namespace
{

struct Stage
{
    Harness h;
    NodeEditor* ed = nullptr;
    int selected = -1, activated = -1, menu = -1, changes = 0, nodePicked = 0;
    ct::Vector<int> moved, nodesMoved, deletes;

    explicit Stage(bool multi = false, bool requests = false)
            : h(800.0f, 600.0f)
    {
        ed = h.root()->createChild<NodeEditor>();
        h.frames(2);
        ed->setRect({ 0, 0, 700, 500 });
        ed->setGridSnap(0.0f);
        ed->setView(0, 0, 1);
        ed->setMultiSelect(multi);
        ed->setEditRequests(requests);
        // two nodes (140 by 32) inside the frame 20,20 400x200 and one outside
        ed->addNode("a", 40, 60);
        ed->addNode("b", 220, 60);
        ed->addNode("c", 500, 300);
        ed->addGroup("outer", 20, 20, 400, 200);
        ed->onGroupSelected.connect([this](int i) { selected = i; });
        ed->onGroupActivated.connect([this](int i) { activated = i; });
        ed->onGroupMoved.connect([this](int i) { moved.push_back(i); });
        ed->onGroupDeleteRequested.connect([this](int i) { deletes.push_back(i); });
        ed->onGroupContextRequested.connect([this](int i, float, float) { menu = i; });
        ed->onNodeMoved.connect([this](int i, float, float) { nodesMoved.push_back(i); });
        ed->onNodeSelected.connect([this](int) { ++nodePicked; });
        ed->selectionSetChanged.connect([this]() { ++changes; });
        h.frames(2);
    }
    void wait()
    {
        h.frames(40); // (so that the next press is not a double click)
    }
    void press(float x, float y, int button = 0)
    {
        wait();
        h.moveTo(x, y);
        h.down(button);
    }
    void click(float x, float y, int button = 0)
    {
        press(x, y, button);
        h.up(button);
    }
    void drag(float x0, float y0, float x1, float y1)
    {
        press(x0, y0);
        h.moveTo(x1, y1);
        h.up();
    }
    bool nodeAt(int i, float x, float y) const
    {
        return fabsf(ed->node(i).x - x) < 0.01f && fabsf(ed->node(i).y - y) < 0.01f;
    }
    bool frameAt(int i, float x, float y, float w, float hh) const
    {
        const NodeGroup& g = ed->group(i);
        return fabsf(g.x - x) < 0.01f && fabsf(g.y - y) < 0.01f && fabsf(g.w - w) < 0.01f && fabsf(g.h - hh) < 0.01f;
    }
    void reset()
    {
        ed->setNodeHeader(0, ed->node(0).headerColor);
        ed->node(0).x = 40;
        ed->node(0).y = 60;
        ed->node(1).x = 220;
        ed->node(1).y = 60;
        ed->setGroupRect(0, 20, 20, 400, 200);
        moved.clear();
        nodesMoved.clear();
        h.frame();
    }
};

void testApi()
{
    printf("-- api\n");
    Stage s;
    ct::Vector<int> ids;
    s.ed->groupNodes(0, ids);
    check(ids.size() == 2 && ids[0] == 0 && ids[1] == 1, "the nodes inside");
    ids.clear();
    ids.push_back(2);
    ids.push_back(99);
    const int g = s.ed->groupAround(ids, "around");
    check(g == 1 && s.ed->group(g).x == 480 && s.ed->group(g).y == 256 && s.ed->group(g).w == 180 && s.ed->group(g).h == 96,
            "a frame around a node, with margin and title");
    s.ed->groupNodes(g, ids);
    check(ids.size() == 1 && ids[0] == 2, "holds it");
    ids.clear();
    ids.push_back(-1);
    check(s.ed->groupAround(ids, "none") == -1 && s.ed->groupCount() == 2, "no good id, no frame");
    s.ed->setGroupRect(g, NAN, INFINITY, -5, NAN);
    check(s.ed->group(g).x == 480 && isfinite(s.ed->group(g).y) && s.ed->group(g).w == 80 && s.ed->group(g).h == 96, "bad values");
    s.ed->setGroupTitle(99, "x");
    s.ed->setGroupColor(-1, Color(1, 2, 3, 4));
    s.ed->setGroupRect(99, 0, 0, 1, 1);
    s.ed->removeGroup(99);
    s.ed->groupNodes(99, ids);
    check(ids.empty() && s.ed->groupCount() == 2, "bad ids");
    s.ed->selectGroup(1);
    check(s.ed->selectedGroup() == 1, "selected by the application");
    s.ed->selectNode(0);
    check(s.ed->selectedGroup() == -1 && s.ed->node(0).selected, "a node selection lets the frame go");
    s.ed->selectGroup(0);
    check(!s.ed->node(0).selected, "and the other way round");
    s.ed->removeGroup(0);
    check(s.ed->groupCount() == 1 && s.ed->nodeCount() == 3, "the nodes stay");
    s.ed->clearAll();
    check(s.ed->groupCount() == 0 && s.ed->nodeCount() == 0, "clearAll takes the frames");
    s.ed->addGroup("alone", 1000, 1000, 100, 100);
    s.ed->fitAll();
    s.h.frames(2);
    check(fabsf(s.ed->panX() - (1050 - 350)) < 1 && fabsf(s.ed->panY() - (1050 - 250)) < 1, "fitAll counts frames");
    s.ed->setView(0, 0, 1);
    s.ed->fitView();
    check(fabsf(s.ed->panX() - (1050 - 350)) < 1, "fitView too");
}

void testMouse(bool multi)
{
    printf("-- mouse, multi %d\n", multi);
    Stage s(multi);
    s.click(100, 30);
    check(s.selected == 0 && s.ed->group(0).selected, "a click on the bar selects");
    s.click(60, 70);
    check(s.ed->selectedGroup() == -1 && s.ed->node(0).selected, "a node press lets it go");
    const int before = s.changes;
    s.click(100, 30);
    check(!s.ed->node(0).selected && s.changes == before + (multi ? 1 : 0), "and the frame the nodes");
    s.click(300, 150);
    check(s.ed->selectedGroup() == -1, "the body is background");
    s.wait();
    s.h.click(100, 30);
    s.h.click(100, 30);
    check(s.activated == 0, "a double click on the bar activates");

    s.reset();
    s.drag(100, 30, 130, 50);
    check(s.frameAt(0, 50, 40, 400, 200) && s.nodeAt(0, 70, 80) && s.nodeAt(1, 250, 80) && s.nodeAt(2, 500, 300),
            "the frame moves what is inside");
    check(s.moved.size() == 1 && s.nodesMoved.size() == 2 && s.nodesMoved[0] == 1 && s.nodesMoved[1] == 0, "signals at release");

    s.reset();
    s.h.io().keyAlt = true;
    s.drag(100, 30, 130, 50);
    s.h.io().keyAlt = false;
    s.h.frame();
    check(s.frameAt(0, 50, 40, 400, 200) && s.nodeAt(0, 40, 60) && s.nodesMoved.empty(), "Alt: the frame alone");

    s.reset();
    s.drag(416, 216, 466, 256);
    check(s.frameAt(0, 20, 20, 450, 240) && s.nodeAt(0, 40, 60) && s.moved.size() == 1 && s.nodesMoved.empty(), "resize");
    s.drag(466, 256, 0, 0);
    check(s.frameAt(0, 20, 20, 80, 48), "minimum size");

    s.reset();
    s.press(100, 30);
    s.h.moveTo(200, 130);
    s.h.key(Key::Escape);
    s.h.up();
    check(s.frameAt(0, 20, 20, 400, 200) && s.nodeAt(0, 40, 60) && s.moved.empty() && s.nodesMoved.empty(), "Escape");
    s.press(416, 216);
    s.h.moveTo(500, 300);
    s.h.key(Key::Escape);
    s.h.up();
    check(s.frameAt(0, 20, 20, 400, 200) && s.moved.empty(), "Escape on a resize");

    s.ed->setGridSnap(16);
    s.drag(100, 30, 110, 40);
    check(s.frameAt(0, 32, 32, 400, 200) && s.nodeAt(0, 52, 72), "the frame snaps, the nodes keep their places");
    s.ed->setGridSnap(0);

    s.reset();
    const int inner = s.ed->addGroup("inner", 30, 45, 170, 80);
    s.h.frame();
    s.click(100, 55);
    check(s.selected == inner, "the smaller is hit first");
    s.drag(100, 30, 110, 30);
    check(s.frameAt(inner, 40, 45, 170, 80) && s.moved.size() == 2 && s.moved[0] == inner && s.moved[1] == 0,
            "nested frames are carried");
    s.click(100, 55, 1);
    check(s.menu == inner && s.ed->selectedGroup() == inner, "right click on the bar");
}

void testKeys()
{
    printf("-- keys\n");
    {
        Stage s;
        s.click(100, 30);
        s.h.key(Key::Escape);
        check(s.ed->selectedGroup() == -1, "Escape lets go");
        s.click(100, 30);
        ct::Vector<int> gone;
        s.ed->onGroupRemoved.connect([&](int i) { gone.push_back(i); });
        s.h.key(Key::Delete);
        check(s.ed->groupCount() == 0 && s.ed->nodeCount() == 3, "Delete removes the frame only");
        check(gone.size() == 1 && gone[0] == 0, "and says which");
        s.ed->addGroup("again", 20, 20, 400, 200);
        s.ed->removeGroup(0);
        check(gone.size() == 1, "no signal when the application removes one");
    }
    {
        Stage s;
        s.click(100, 30);
        s.ed->onGroupRemoved.connect([&](int) { s.ed->clearAll(); });
        s.h.key(Key::Delete);
        s.h.frames(2);
        check(s.ed->groupCount() == 0 && s.ed->nodeCount() == 0, "cleared by the handler");
    }
    Stage s(true, true);
    int removed = 0;
    s.ed->onGroupRemoved.connect([&](int) { ++removed; });
    s.click(100, 30);
    s.h.key(Key::Delete);
    check(removed == 0 && s.ed->groupCount() == 1 && s.deletes.size() == 1 && s.deletes[0] == 0, "with requests it asks");
    s.h.key(Key::A, false, true);
    check(s.ed->selectedGroup() == -1 && s.ed->node(2).selected, "Ctrl+A takes the nodes");
}

// A graph changed, or the editor taken away, by a handler or in the middle of a drag
void testSafety()
{
    printf("-- safety\n");
    {
        Stage s;
        const int inner = s.ed->addGroup("inner", 30, 45, 170, 80);
        s.press(100, 30);
        s.h.moveTo(120, 30);
        s.ed->removeNode(0);
        s.ed->removeGroup(inner);
        s.h.moveTo(130, 30);
        s.h.up();
        check(s.nodesMoved.size() == 1 && s.nodesMoved[0] == 0 && s.moved.size() == 1, "removed during the drag");
        s.press(130, 30);
        s.h.moveTo(150, 30);
        s.ed->removeGroup(0);
        s.moved.clear();
        s.h.moveTo(170, 30);
        s.h.up();
        check(s.moved.empty(), "the dragged frame removed");
        s.ed->addGroup("g", 20, 20, 400, 200);
        s.press(100, 30);
        s.h.moveTo(120, 30);
        s.ed->clearAll();
        s.h.moveTo(140, 30);
        s.h.up();
        check(s.ed->groupCount() == 0, "cleared during the drag");
    }
    for (int which = 0; which < 7; ++which)
    {
        Stage s(true, which != 6);
        NodeEditor* ed = s.ed;
        bool gone = false;
        auto kill = [&]()
        {
            if (gone) return;
            gone = true;
            ed->parent()->removeChild(ed);
        };
        if (which == 0) ed->onGroupSelected.connect([&](int) { kill(); });
        if (which == 1) ed->onGroupActivated.connect([&](int) { kill(); });
        if (which == 2) ed->onGroupContextRequested.connect([&](int, float, float) { kill(); });
        if (which == 3) ed->onGroupDeleteRequested.connect([&](int) { kill(); });
        if (which == 4) ed->onGroupMoved.connect([&](int) { kill(); });
        if (which == 5) ed->onNodeMoved.connect([&](int, float, float) { kill(); });
        if (which == 6) ed->onGroupRemoved.connect([&](int) { kill(); });
        if (which == 1)
        {
            s.wait();
            s.h.click(100, 30);
            s.h.click(100, 30);
        }
        else if (which == 2)
            s.click(100, 30, 1);
        else if (which == 4 || which == 5)
            s.drag(100, 30, 130, 50);
        else
        {
            s.click(100, 30);
            if (which == 3 || which == 6) s.h.key(Key::Delete);
        }
        s.h.frames(3);
        check(gone, "the editor taken away by a handler");
    }
    {
        Stage s(true);
        s.ed->selectNode(0);
        s.ed->selectionSetChanged.connect([&]() { s.ed->clearAll(); });
        s.selected = -1;
        s.click(100, 30);
        check(s.selected == -1 && s.ed->groupCount() == 0, "cleared by the selection signal");
    }
}

void testMinimap()
{
    printf("-- minimap\n");
    Stage s(true);
    check(!s.ed->minimap(), "off by default");
    s.ed->setMinimap(true);
    s.h.frame();
    // bottom right: 180 by 120 at (512, 372)
    s.ed->addNode("under", 540, 400);
    s.h.frame();
    s.press(600, 430);
    check(!s.ed->node(3).selected && s.nodePicked == 0 && s.changes == 0, "the press does not reach the node under it");
    const float px = s.ed->panX(), py = s.ed->panY();
    check(px != 0 || py != 0, "and centres the view");
    s.h.moveTo(620, 440);
    check(s.ed->panX() > px && s.ed->panY() > py, "a drag follows");
    const float dx = s.ed->panX() - px;
    s.h.moveTo(600, 430);
    check(fabsf(s.ed->panX() - px) < 0.01f && dx > 0, "the map holds still during the drag");
    s.h.up();
    check(s.ed->zoom() == 1.0f && s.nodeAt(3, 540, 400), "nothing else changed");

    s.ed->setView(0, 0, 1);
    s.click(600, 430, 1);
    check(s.menu == -1 && s.ed->panX() == 0, "a right press does nothing");
    s.h.moveTo(600, 430);
    s.h.wheel(1.0f);
    check(s.ed->zoom() > 1.0f, "the wheel zooms");

    s.ed->setView(0, 0, 1);
    s.press(600, 430);
    s.ed->clearAll();
    s.h.moveTo(610, 430);
    s.ed->setMinimap(false);
    s.h.moveTo(650, 450);
    const float held = s.ed->panX();
    s.h.moveTo(680, 470);
    s.h.up();
    check(s.ed->panX() == held, "switched off during the drag");

    s.ed->setMinimap(true);
    s.ed->setMinimapSize(NAN, -3);
    s.ed->setMinimapSize(INFINITY, 100);
    s.h.frame();
    s.ed->setRect({ 0, 0, 20, 20 });
    s.h.frame();
    s.click(10, 10);
    check(isfinite(s.ed->panX()) && isfinite(s.ed->panY()), "bad sizes and a tiny editor");

    s.ed->setMinimapSize(200, 150);
    const auto file = WidgetSerializer::save(s.ed);
    Harness other;
    NodeEditor* copy = static_cast<NodeEditor*>(WidgetSerializer::load(file, other.root()));
    check(copy && copy->minimap(), "saved");
    const auto again = WidgetSerializer::save(copy);
    check(again.dump() == file.dump(), "with its size");
}

void testMany()
{
    printf("-- many nodes\n");
    Stage s;
    for (int i = 0; i < 5000; ++i) s.ed->addNode("n", static_cast<float>(i % 100) * 400.0f, static_cast<float>(i / 100) * 200.0f);
    s.ed->setMinimap(true);
    s.h.frames(4);
    s.press(600, 430);
    const unsigned long long before = gAllocs;
    for (int i = 0; i < 20; ++i) s.h.moveTo(600.0f + i * 2.0f, 430.0f + i);
    const unsigned long long during = gAllocs - before;
    s.h.up();
    char what[96];
    snprintf(what, sizeof what, "20 frames of a drag in the map allocate nothing (%llu)", during);
    check(during == 0, what);
    check(isfinite(s.ed->panX()) && s.ed->panX() > 1000.0f, "the whole graph is in the map");
}

void picture(const char* path)
{
    Screen screen(800, 600);
    Harness& h = screen.h;
    NodeEditor* ed = h.root()->createChild<NodeEditor>();
    h.frames(2);
    ed->setRect({ 0, 0, 800, 600 });
    const char* names[] = { "Texture", "Multiply", "Output", "Time", "Noise", "Add" };
    const float at[][2] = { { 60, 80 }, { 300, 120 }, { 560, 160 }, { 60, 320 }, { 260, 380 }, { 900, 620 } };
    for (int i = 0; i < 6; ++i)
    {
        ed->addNode(names[i], at[i][0], at[i][1]);
        ed->addPin(i, "In", PinDir::Input, PinType::Float);
        ed->addPin(i, "Out", PinDir::Output, PinType::Float);
    }
    ed->setNodeHeader(3, Color(120, 80, 50, 255));
    ed->addLink(0, 1, 1, 0);
    ed->addLink(1, 1, 2, 0);
    ed->addLink(3, 1, 4, 0);
    ed->addGroup("Surface colour", 40, 40, 440, 200);
    ed->addGroup("Animation with a rather long title that does not fit", 40, 280, 380, 200);
    ed->setGroupColor(1, Color(110, 160, 90, 255));
    ed->addGroup("nested", 250, 340, 160, 120);
    ed->selectGroup(0);
    ed->setGroupTitle(1, "Animation with a rather long title that certainly does not fit in this frame");
    ed->setMinimap(true);
    ed->setView(0, 0, 1);
    h.frames(3);
    const Shot shot = screen.take();
    FILE* f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", shot.w, shot.h);
    for (uint32_t p: shot.px)
    {
        const unsigned char rgb[3] = { static_cast<unsigned char>(p >> 16), static_cast<unsigned char>(p >> 8),
            static_cast<unsigned char>(p) };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

} // namespace

int main(int argc, char** argv)
{
    testApi();
    testMouse(false);
    testMouse(true);
    testKeys();
    testSafety();
    testMinimap();
    testMany();
    if (argc > 1) picture(argv[1]);
    printf(failures() ? "%d checks failed\n" : "ok\n", failures());
    return failures() ? 1 : 0;
}
