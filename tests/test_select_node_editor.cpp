// NodeEditor with several nodes selected: clicks with Ctrl and Shift, the box, group moves, the keys, handlers that take the editor
// away, and the single selection left as it was.
#include "RetainedHarness.hpp"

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
    int changes = 0, picked = -1, nothing = 0, activated = 0;
    ct::Vector<int> moved, deleted;

    explicit Stage(bool multi = true)
            : h(800.0f, 600.0f)
    {
        ed = h.root()->createChild<NodeEditor>();
        h.frames(2);
        ed->setRect({ 0, 0, 700, 500 });
        ed->setGridSnap(0.0f);
        ed->setView(0, 0, 1);
        ed->setMultiSelect(multi);
        // three in a row and one below; a node without pins is 140 by 32
        ed->addNode("a", 40, 40);
        ed->addNode("b", 220, 40);
        ed->addNode("c", 400, 40);
        ed->addNode("d", 40, 200);
        ed->selectionSetChanged.connect([this]() { ++changes; });
        ed->onNodeSelected.connect([this](int i) { picked = i; });
        ed->onNothingSelected.connect([this]() { ++nothing; });
        ed->onNodeActivated.connect([this](int) { ++activated; });
        ed->onNodeMoved.connect([this](int i, float, float) { moved.push_back(i); });
        ed->onNodeDeleteRequested.connect([this](int i) { deleted.push_back(i); });
        h.frames(2);
    }
    void wait()
    {
        h.frames(40); // (so that the next press is not a double click)
    }
    void mods(bool ctrl, bool shift)
    {
        h.io().keyCtrl = ctrl;
        h.io().keyShift = shift;
    }
    void click(float x, float y, bool ctrl = false, bool shift = false)
    {
        wait();
        mods(ctrl, shift);
        h.click(x, y);
        mods(false, false);
        h.frame();
    }
    void press(float x, float y, int button = 0)
    {
        wait();
        h.moveTo(x, y);
        h.down(button);
    }
    void drag(float x0, float y0, float x1, float y1, bool ctrl = false, bool shift = false)
    {
        mods(ctrl, shift);
        press(x0, y0);
        h.moveTo(x1, y1);
        h.up();
        mods(false, false);
        h.frame();
    }
    bool is(const char* mask) const
    {
        for (int i = 0; mask[i]; ++i)
            if (ed->node(i).selected != (mask[i] == '1')) return false;
        return true;
    }
    void pick(const char* mask)
    {
        ct::Vector<int> ids;
        for (int i = 0; mask[i]; ++i)
            if (mask[i] == '1') ids.push_back(i);
        ed->setSelectedNodes(ids);
    }
    bool at(int i, float x, float y) const
    {
        return fabsf(ed->node(i).x - x) < 0.01f && fabsf(ed->node(i).y - y) < 0.01f;
    }
};

void testClicks()
{
    printf("-- clicks\n");
    Stage s;
    s.click(60, 50);
    check(s.is("1000") && s.changes == 1 && s.picked == 0, "a plain click selects one");
    s.click(60, 50);
    check(s.changes == 1, "the same click again changes nothing");
    s.click(240, 50, true);
    check(s.is("1100") && s.changes == 2 && s.picked == 0, "Ctrl adds, without onNodeSelected");
    s.click(420, 50, false, true);
    check(s.is("1110") && s.changes == 3, "Shift adds");
    s.click(420, 50, false, true);
    check(s.is("1110") && s.changes == 3, "Shift on a selected one keeps it");
    s.click(240, 50, true);
    check(s.is("1010") && s.changes == 4, "Ctrl takes one away");
    s.press(60, 50);
    check(s.is("1010") && s.changes == 4, "a press on a selected one keeps the set");
    s.h.up();
    check(s.is("1000") && s.changes == 5, "and the release without a move reduces to it");
    s.click(60, 210);
    check(s.is("0001"), "another one");
    s.wait();
    s.h.click(60, 210);
    s.h.click(60, 210);
    check(s.activated == 1, "a double click still activates");
    s.click(600, 400, true);
    check(s.is("0001") && s.nothing == 0, "Ctrl on the background keeps the set");
    const int before = s.changes;
    s.click(600, 400);
    check(s.is("0000") && s.nothing == 1 && s.changes == before + 1, "a click on the background clears");
}

void testBox()
{
    printf("-- the box\n");
    Stage s;
    s.drag(20, 20, 300, 100);
    check(s.is("1100") && s.changes == 1 && s.nothing == 0, "the box takes what it touches, one signal");
    check(s.ed->panX() == 0.0f && s.ed->panY() == 0.0f, "and does not pan");
    s.drag(20, 180, 100, 220, true);
    check(s.is("1101") && s.changes == 2, "Ctrl adds to the set");
    s.drag(380, 20, 420, 45, false, true);
    check(s.is("1111") && s.changes == 3, "Shift too");
    s.press(380, 100);
    s.h.moveTo(420, 60);
    check(s.is("0010"), "the set follows the box while it is drawn");
    s.h.moveTo(590, 130);
    check(s.is("0000"), "and lets go of what it leaves");
    s.h.key(Key::Escape);
    s.h.up();
    check(s.is("1111") && s.changes == 3, "Escape puts the set back, no signal");
    s.press(600, 400);
    s.h.moveTo(602, 401);
    s.h.up();
    check(s.is("0000") && s.nothing == 1, "under the threshold it is a click");
    s.press(20, 20, 2);
    s.h.moveTo(70, 40);
    s.h.up(2);
    check(s.ed->panX() == -50.0f && s.ed->panY() == -20.0f, "the middle button pans");
}

void testMove()
{
    printf("-- moving\n");
    Stage s;
    s.pick("1101");
    s.drag(60, 50, 90, 70);
    check(s.at(0, 70, 60) && s.at(1, 250, 60) && s.at(3, 70, 220) && s.at(2, 400, 40), "the selected ones move together");
    check(s.moved.size() == 3 && s.moved[0] == 3 && s.moved[1] == 1 && s.moved[2] == 0, "one signal each, highest first");
    check(s.is("1101") && s.changes == 0, "and stay selected");

    s.ed->setGridSnap(16.0f);
    s.moved.clear();
    s.drag(90, 70, 100, 80);
    check(s.at(0, 80, 64) && s.at(1, 260, 64) && s.at(3, 80, 224), "the grabbed one snaps, the others keep their offsets");

    s.ed->setGridSnap(0.0f);
    s.moved.clear();
    s.press(90, 70);
    s.h.moveTo(190, 170);
    s.h.key(Key::Escape);
    check(s.at(0, 80, 64) && s.at(1, 260, 64) && s.at(3, 80, 224), "Escape puts the nodes back");
    s.h.moveTo(300, 300);
    s.h.up();
    check(s.at(0, 80, 64) && s.moved.empty() && s.is("1101"), "and nothing more happens at the release");

    s.press(90, 70);
    s.h.moveTo(100, 80);
    s.h.down(1);
    s.h.up(1);
    s.h.moveTo(120, 90);
    s.h.up();
    check(s.at(0, 110, 84) && s.is("1101"), "another button does not break into the move");

    s.press(120, 90);
    s.h.moveTo(130, 100);
    s.ed->removeNode(1);
    s.moved.clear();
    s.h.moveTo(140, 100);
    s.h.up();
    check(s.ed->nodeCount() == 3 && s.moved.size() == 2 && s.moved[0] == 2 && s.moved[1] == 0, "a node removed during the move");
}

void testKeys()
{
    printf("-- keys\n");
    Stage s;
    s.click(600, 400);
    s.h.key(Key::A, false, true);
    check(s.is("1111") && s.changes == 1, "Ctrl+A");
    s.h.key(Key::Escape);
    check(s.is("0000") && s.changes == 2, "Escape clears");
    s.pick("1010");
    s.h.key(Key::Right);
    check(s.at(0, 41, 40) && s.at(2, 401, 40) && s.at(1, 220, 40), "arrows move by one without a grid");
    check(s.moved.size() == 2 && s.moved[0] == 2 && s.moved[1] == 0, "with a signal each");
    s.ed->setGridSnap(16.0f);
    s.h.key(Key::Down);
    check(s.at(0, 41, 56) && s.at(2, 401, 56), "or by the grid");
    s.h.key(Key::Delete);
    check(s.deleted.empty(), "Delete does nothing without edit requests");
    s.ed->setEditRequests(true);
    s.h.key(Key::Delete);
    check(s.deleted.size() == 2 && s.deleted[0] == 2 && s.deleted[1] == 0, "Delete asks for each, highest first");
    s.ed->setEditRequests(false);
    s.h.key(Key::Left);
    check(s.at(0, 25, 56), "the keys still come after edit requests go off");
    s.ed->onNodeDeleteRequested.connect([&s](int i) { s.ed->removeNode(i); });
    s.ed->setEditRequests(true);
    s.h.key(Key::Delete);
    check(s.ed->nodeCount() == 2 && s.ed->node(0).title == String("b") && s.ed->node(1).title == String("d"),
            "a handler may remove each one");
}

void testRightClick()
{
    printf("-- right click\n");
    Stage s;
    s.ed->setEditRequests(true);
    s.pick("1100");
    s.wait();
    s.h.click(240, 50, 1);
    check(s.is("1100") && s.changes == 0, "on a selected node it keeps the set");
    s.h.click(420, 50, 1);
    check(s.is("0010") && s.changes == 1 && s.picked == 2, "on another one it selects that");
}

void testApi()
{
    printf("-- setters\n");
    Stage s;
    ct::Vector<int> ids;
    ids.push_back(-5);
    ids.push_back(2);
    ids.push_back(99);
    ids.push_back(0);
    s.ed->setSelectedNodes(ids);
    ct::Vector<int> out;
    out.push_back(7);
    s.ed->selectedNodes(out);
    check(out.size() == 2 && out[0] == 0 && out[1] == 2 && s.changes == 0, "bad ids are ignored, ascending, no signal");
    s.ed->selectAll();
    s.ed->setMultiSelect(false);
    check(s.is("1000"), "turning it off keeps the first");
    s.ed->selectAll();
    check(s.is("1000"), "selectAll needs multi selection");
    s.ed->setView(10, 20, 100);
    check(s.ed->panX() == 10 && s.ed->panY() == 20 && s.ed->zoom() == 4.0f, "setView clamps the zoom");
    s.ed->setView(NAN, INFINITY, NAN);
    check(s.ed->panX() == 10 && isfinite(s.ed->panY()) && s.ed->zoom() == 4.0f, "and keeps what is not a number");
    s.ed->setView(0, 0, -INFINITY);
    check(fabsf(s.ed->zoom() - 0.2f) < 1e-6f, "low zoom");
    s.ed->fitAll();
    s.ed->setView(3, 4, 1);
    s.h.frames(2);
    check(s.ed->panX() == 3 && s.ed->panY() == 4, "setView stops a pending fit");
    s.ed->setMultiSelect(true);
    const auto file = WidgetSerializer::save(s.ed);
    Widget* host = s.h.root()->createChild<Widget>();
    Widget* copy = WidgetSerializer::load(file, host);
    check(copy && static_cast<NodeEditor*>(copy)->multiSelect() && copy->acceptsFocus(), "the option is kept in a file");
}

void testOff()
{
    printf("-- off\n");
    Stage s(false);
    check(!s.ed->multiSelect() && !s.ed->acceptsFocus(), "off by default, no focus");
    s.click(60, 50);
    s.click(240, 50, true);
    check(s.is("0100") && s.picked == 1 && s.changes == 0, "one at a time");
    s.press(600, 400);
    check(s.is("0000") && s.nothing == 1, "the background clears at the press");
    s.h.moveTo(580, 390);
    s.h.up();
    check(s.ed->panX() == 20 && s.ed->panY() == 10, "and pans");
}

void testRemoval()
{
    printf("-- handlers that take the editor away\n");
    for (int way = 0; way < 7; ++way)
    {
        Stage s;
        NodeEditor* ed = s.ed;
        Widget* root = s.h.root();
        bool gone = false;
        auto drop = [&]()
        {
            if (gone) return;
            gone = true;
            root->removeChild(ed);
        };
        if (way == 0 || way == 1) ed->selectionSetChanged.connect([&]() { drop(); });
        if (way == 2) ed->onNodeMoved.connect([&](int, float, float) { drop(); });
        if (way == 3) ed->onNodeDeleteRequested.connect([&](int) { drop(); });
        if (way == 4) ed->onNothingSelected.connect([&]() { drop(); });
        if (way == 5) ed->onNodeSelected.connect([&](int) { drop(); });
        if (way == 6) ed->onNodeMoved.connect([&](int, float, float) { drop(); });
        if (way == 0) s.click(60, 50);
        if (way == 1) s.drag(20, 20, 300, 100);
        if (way == 2)
        {
            s.pick("1100");
            s.drag(60, 50, 90, 70);
        }
        if (way == 3 || way == 6)
        {
            ed->setEditRequests(true);
            s.click(600, 400);
            s.pick("1100");
            s.h.key(way == 3 ? Key::Delete : Key::Right);
        }
        if (way == 4) s.click(600, 400);
        if (way == 5) s.click(60, 50);
        s.h.frames(3);
        check(gone, "the editor went away in the handler and nothing broke");
    }
}

} // namespace

int main()
{
    testClicks();
    testBox();
    testMove();
    testKeys();
    testRightClick();
    testApi();
    testOff();
    testRemoval();
    shutdown();
    if (failures()) printf("%d checks failed\n", failures());
    else
        printf("ok\n");
    return failures() ? 1 : 0;
}
