// CurveEditor with several keys selected: the click rules, the box, group drags, the keys, Escape, handlers that remove the
// editor, bad input, and the editor with the option off.
#include "RasterScreen.hpp"

#include <igui/widgets/ChartWidgets.hpp>
#include <igui/widgets/WidgetSerializer.hpp>

#include <math.h>
#include <stdio.h>

using namespace rh;

namespace
{

// The view: time 0..10 at 40 pixels a unit from x 60, value 0..10 at 20 pixels a unit up from y 234.
float tx(float t)
{
    return 60.0f + t * 40.0f;
}
float vy(float v)
{
    return 234.0f - v * 20.0f;
}
int bit(int curve, int key)
{
    return 1 << (curve * 8 + key);
}

struct Stage
{
    Screen s;
    CurveEditor* c = nullptr;
    int changes = 0;
    ct::Vector<int> told, removed; // (bits, in the order of the signals)
    explicit Stage(bool multi = true)
            : s(600.0f, 340.0f)
    {
        c = s.h.root()->createChild<CurveEditor>();
        s.h.frames(2);
        c->setRect({ 20, 10, 480, 248 });
        c->setViewRange(0, 10, 0, 10);
        c->addCurve("a", Color(80, 160, 240, 255));
        c->addCurve("b", Color(120, 220, 120, 255));
        c->addKey(0, 1, 2);
        c->addKey(0, 3, 4);
        c->addKey(0, 5, 6);
        c->addKey(0, 7, 2);
        c->addKey(1, 2, 8);
        c->addKey(1, 6, 8);
        c->setMultiSelect(multi);
        c->keySelectionChanged.connect([this] { ++changes; });
        c->onKeyChanged.connect([this](int cu, int k, float, float) { told.push_back(bit(cu, k)); });
        c->onKeyRemoved.connect([this](int cu, int k) { removed.push_back(bit(cu, k)); });
        s.h.frames(2);
    }
    void mods(bool ctrl, bool shift)
    {
        s.h.io().keyCtrl = ctrl;
        s.h.io().keyShift = shift;
    }
    void click(float t, float v, bool ctrl = false, bool shift = false)
    {
        mods(ctrl, shift);
        s.h.frames(40); // (past the double click time)
        s.h.click(tx(t), vy(v));
        mods(false, false);
    }
    void drag(float t0, float v0, float t1, float v1, bool ctrl = false, bool shift = false, bool release = true)
    {
        mods(ctrl, shift);
        s.h.frames(40);
        s.h.moveTo(tx(t0), vy(v0));
        s.h.down();
        s.h.moveTo(tx(t1), vy(v1));
        if (release) s.h.up();
        mods(false, false);
    }
    int picked() const
    {
        ct::Vector<CurveKeyRef> v;
        c->selectedKeys(v);
        int bits = 0;
        for (const CurveKeyRef& r: v) bits |= bit(r.curve, r.key);
        return bits;
    }
    void select(int bits)
    {
        ct::Vector<CurveKeyRef> v;
        for (int cu = 0; cu < 2; ++cu)
            for (int k = 0; k < 8; ++k)
                if (bits & bit(cu, k)) v.push_back({ cu, k });
        c->setSelectedKeys(v);
        s.h.frames(1);
    }
    bool key(int cu, int k, float t, float v) const
    {
        if (cu >= c->curveCount() || k >= static_cast<int>(c->curve(cu).keys.size())) return false;
        const CurveKey& key = c->curve(cu).keys[static_cast<size_t>(k)];
        return fabs(key.time - t) < 0.02 && fabsf(key.value - v) < 0.06f;
    }
    void clearLog()
    {
        told.clear();
        removed.clear();
        changes = 0;
    }
};

bool is(const ct::Vector<int>& got, int a, int b = 0, int c = 0)
{
    const int want[3] = { a, b, c };
    const size_t n = c ? 3 : b ? 2 : a ? 1 : 0;
    if (got.size() != n) return false;
    for (size_t i = 0; i < n; ++i)
        if (got[i] != want[i]) return false;
    return true;
}

void testClicks()
{
    printf("-- clicks\n");
    Stage st;
    st.click(3, 4);
    check(st.picked() == bit(0, 1) && st.changes == 1, "a press selects one");
    st.click(5, 6, true);
    check(st.picked() == (bit(0, 1) | bit(0, 2)) && st.changes == 2, "ctrl adds");
    st.click(2, 8, false, true);
    check(st.picked() == (bit(0, 1) | bit(0, 2) | bit(1, 0)), "shift adds, another curve");
    st.click(5, 6, true);
    check(st.picked() == (bit(0, 1) | bit(1, 0)), "ctrl takes out");
    st.click(2, 8, false, true);
    check(st.picked() == (bit(0, 1) | bit(1, 0)), "shift on a selected one keeps it");
    st.changes = 0;
    st.click(9, 9, true);
    st.click(9, 9, false, true);
    check(st.picked() == (bit(0, 1) | bit(1, 0)) && st.changes == 0, "ctrl or shift click on empty does nothing");
    st.click(3, 4);
    check(st.picked() == bit(0, 1) && st.changes == 1 && st.key(0, 1, 3, 4), "a click on a selected one leaves it alone selected");
    st.click(9, 9);
    check(st.picked() == 0 && st.changes == 2, "a click on empty clears");
    // the first key of a curve: its tangent handle lies on the key itself
    st.click(1, 2);
    st.click(3, 4, true);
    st.drag(1, 2, 1, 3);
    check(st.key(0, 0, 1, 3) && st.key(0, 1, 3, 5), "an end key is dragged, not its tangent");
}

void testBox()
{
    printf("-- box\n");
    Stage st;
    st.drag(0.5f, 7, 3.5f, 1);
    check(st.picked() == (bit(0, 0) | bit(0, 1)) && st.changes == 1, "a box selects what is inside");
    st.drag(1.5f, 9, 2.5f, 7, true);
    check(st.picked() == (bit(0, 0) | bit(0, 1) | bit(1, 0)), "ctrl adds");
    st.drag(6.5f, 3, 7.5f, 1, false, true);
    check(st.picked() == (bit(0, 0) | bit(0, 1) | bit(0, 3) | bit(1, 0)), "shift adds");
    st.drag(9, 9, 8, 1);
    check(st.picked() == 0, "an empty box clears");
    st.c->setCurveVisible(1, false);
    st.drag(0.2f, 9.5f, 9, 0.5f);
    check(st.picked() == (bit(0, 0) | bit(0, 1) | bit(0, 2) | bit(0, 3)), "hidden curves are not boxed");

    st.select(0);
    st.s.h.frames(2);
    const Shot before = st.s.take();
    st.drag(8, 9, 9.5f, 7, false, false, false);
    st.s.h.frames(2);
    const Shot during = st.s.take();
    check(differing(before, during, static_cast<int>(tx(8)), static_cast<int>(vy(9)), static_cast<int>(tx(9.5f)), static_cast<int>(vy(7))) > 500,
            "the box is drawn");
    st.s.h.up();
    st.s.h.frames(2);
    const Shot after = st.s.take();
    check(differing(before, after, static_cast<int>(tx(8)), static_cast<int>(vy(9)), static_cast<int>(tx(9.5f)), static_cast<int>(vy(7))) == 0,
            "and goes with the release");

    // the right button pans, as before
    st.s.h.moveTo(tx(8), vy(5));
    st.s.h.down(1);
    st.s.h.moveTo(tx(7), vy(5));
    st.s.h.up(1);
    check(fabsf(st.c->viewMinT() - 1) < 0.02f, "the right button pans");
}

// The box and the selected keys are in the theme's accent, the same one in every editor.
void testBoxColour()
{
    printf("-- box colour\n");
    Color& accent = Theme::instance().editor.selectedAccent;
    const Color was = accent;
    for (int round = 0; round < 2; ++round)
    {
        if (round == 1) accent = Color(20, 90, 250, 255);
        Stage st;
        st.s.h.frames(2);
        const Shot before = st.s.take();
        st.drag(8, 9, 9.5f, 7, false, false, false);
        st.s.h.frames(2);
        const Shot during = st.s.take();
        check(boxInAccent(before, during, static_cast<int>(tx(8)), static_cast<int>(vy(9)), static_cast<int>(tx(9.5f)), static_cast<int>(vy(7)),
                      accent.r, accent.g, accent.b),
                round ? "a changed accent" : "the default accent");
        st.s.h.up();
        st.select(bit(0, 1));
        st.s.h.frames(2);
        const Shot keys = st.s.take();
        const uint32_t middle = keys.px[static_cast<size_t>(vy(4)) * static_cast<size_t>(keys.w) + static_cast<size_t>(tx(3))];
        check(isOver(0, middle, accent.r, accent.g, accent.b, 255), "a selected key");
    }
    accent = was;
}

void testGroupDrag()
{
    printf("-- group drag\n");
    {
        Stage st;
        st.select(bit(0, 1) | bit(0, 2));
        st.drag(3, 4, 4, 5);
        check(st.key(0, 1, 4, 5) && st.key(0, 2, 6, 7) && st.picked() == (bit(0, 1) | bit(0, 2)), "all move together");
        check(is(st.told, bit(0, 2), bit(0, 1)), "told highest first");
        st.drag(4, 5, 9, 5);
        check(st.key(0, 1, 4.999f, 5) && st.key(0, 2, 6.999f, 7), "they stop together before the next key");
        st.drag(4.999f, 5, 0, 5);
        check(st.key(0, 1, 1.001f, 5) && st.key(0, 2, 3.001f, 7), "and after the one before");
        check(st.changes == 0, "a drag of selected keys selects nothing new");
    }
    {
        Stage st;
        st.select(bit(0, 1) | bit(1, 0));
        st.c->setKeyLimits(0, 10, 0, 10);
        st.drag(3, 4, 3, 9);
        check(st.key(0, 1, 3, 6) && st.key(1, 0, 2, 10), "the limits stop the group as a whole");
        check(is(st.told, bit(1, 0), bit(0, 1)), "two curves, highest first");
    }
    {
        Stage st;
        st.select(bit(0, 1) | bit(0, 3));
        st.drag(3, 4, 8, 4);
        check(st.key(0, 1, 4.999f, 4) && st.key(0, 3, 8.999f, 2) && st.key(0, 2, 5, 6), "keys apart: none passes a key that stays");
    }
    {
        Stage st;
        st.c->setSnapTime(1);
        st.c->setSnapValue(1);
        st.c->setKey(0, 2, 5.4f, 6);
        st.select(bit(0, 1) | bit(0, 2));
        st.drag(3, 4, 3.3f, 4);
        check(st.key(0, 1, 3, 4) && st.key(0, 2, 5.4f, 6), "snap: not yet a step");
        st.drag(3, 4, 3.8f, 4);
        check(st.key(0, 1, 4, 4) && st.key(0, 2, 6.4f, 6), "snap applies to the grabbed key");
    }
    {
        // auto tangents of the moved keys and of their neighbours
        Stage st;
        st.select(bit(0, 1) | bit(0, 2));
        const float t0 = st.c->curve(0).keys[0].tanOutY, t3 = st.c->curve(0).keys[3].tanInY;
        st.drag(3, 4, 3, 8);
        ct::Vector<CurveKey> want = st.c->curve(0).keys;
        for (int i = 0; i < 4; ++i) CurveEditor::autoTangentsAt(want, i);
        bool same = true;
        for (size_t i = 0; i < 4; ++i)
            same = same && fabsf(want[i].tanOutY - st.c->curve(0).keys[i].tanOutY) < 0.001f &&
                    fabsf(want[i].tanInY - st.c->curve(0).keys[i].tanInY) < 0.001f;
        check(same && t0 != st.c->curve(0).keys[0].tanOutY && t3 != st.c->curve(0).keys[3].tanInY, "tangents follow");
    }
}

void testKeys()
{
    printf("-- keys\n");
    Stage st;
    st.click(3, 4);
    st.click(5, 6, true);
    st.clearLog();
    st.s.h.key(Key::Right);
    st.s.h.key(Key::Up);
    check(st.key(0, 1, 3.1f, 4.1f) && st.key(0, 2, 5.1f, 6.1f), "arrows move by 1% of the view");
    check(st.told.size() == 4 && st.told[0] == bit(0, 2) && st.told[1] == bit(0, 1), "told highest first");
    st.c->setSnapTime(0.5f);
    st.c->setSnapValue(2);
    st.s.h.key(Key::Left);
    st.s.h.key(Key::Down);
    check(st.key(0, 1, 2.6f, 2.1f) && st.key(0, 2, 4.6f, 4.1f) && st.changes == 0, "arrows move by the snap");

    st.s.h.key(Key::A, false, true);
    check(st.picked() == (bit(0, 0) | bit(0, 1) | bit(0, 2) | bit(0, 3) | bit(1, 0) | bit(1, 1)) && st.changes == 1, "Ctrl+A");
    st.s.h.key(Key::A, false, true);
    check(st.changes == 1, "nothing new, no signal");
    st.s.h.key(Key::Escape);
    check(st.picked() == 0 && st.changes == 2, "Escape clears");

    st.c->setViewRange(-50, 50, -50, 50);
    st.s.h.key(Key::F);
    check(st.c->viewMinT() > -1 && st.c->viewMaxT() < 9, "F fits the view");

    st.select(bit(0, 1) | bit(0, 2) | bit(1, 0));
    st.clearLog();
    st.s.h.key(Key::Delete);
    check(st.c->curve(0).keys.size() == 2 && st.c->curve(1).keys.size() == 1 && st.picked() == 0 && st.changes == 1, "Delete removes them");
    check(is(st.removed, bit(1, 0), bit(0, 2), bit(0, 1)), "told highest first");
    st.clearLog();
    st.s.h.key(Key::Delete);
    st.s.h.key(Key::Right);
    check(st.removed.empty() && st.told.empty() && st.changes == 0, "nothing selected, nothing done");

    // with nobody listening to the removals
    Stage quiet;
    quiet.c->onKeyRemoved.disconnectAll();
    quiet.click(3, 4);
    quiet.click(7, 2, true);
    quiet.s.h.key(Key::Backspace);
    check(quiet.c->curve(0).keys.size() == 2 && quiet.key(0, 0, 1, 2) && quiet.key(0, 1, 5, 6), "Backspace, in one pass");
    ct::Vector<CurveKey> want = quiet.c->curve(0).keys;
    for (int i = 0; i < 2; ++i) CurveEditor::autoTangentsAt(want, i);
    check(fabsf(want[0].tanOutY - quiet.c->curve(0).keys[0].tanOutY) < 0.001f && fabsf(want[1].tanInY - quiet.c->curve(0).keys[1].tanInY) < 0.001f,
            "tangents of the neighbours");

    // hidden curves are left alone
    Stage hid;
    hid.select(bit(0, 1) | bit(1, 0));
    hid.s.h.moveTo(tx(9), vy(9));
    hid.s.h.down(2);
    hid.s.h.up(2);
    hid.click(3, 4, false, true);
    hid.c->setCurveVisible(1, false);
    hid.s.h.key(Key::Delete);
    check(hid.c->curve(1).keys.size() == 2 && hid.c->curve(0).keys.size() == 3, "a hidden curve keeps its keys");

    // the references follow keys that come and go
    Stage ref;
    ref.select(bit(0, 2));
    ref.c->addKey(0, 2, 2);
    check(ref.picked() == bit(0, 3), "a key added before");
    ref.c->setKey(0, 3, 0.5f, 6);
    check(ref.picked() == bit(0, 0), "a key that changes place keeps the selection");
    ref.c->removeKey(0, 0);
    check(ref.picked() == 0, "a removed key is not selected");
}

void testEscapeAndRight()
{
    printf("-- Escape during a drag\n");
    Stage st;
    st.select(bit(0, 1) | bit(0, 2));
    const float tan = st.c->curve(0).keys[0].tanOutY;
    st.drag(3, 4, 4, 8, false, false, false);
    check(st.key(0, 1, 4, 8), "moved");
    st.clearLog();
    st.s.h.key(Key::Escape);
    check(st.key(0, 1, 3, 4) && st.key(0, 2, 5, 6) && st.c->curve(0).keys[0].tanOutY == tan, "put back, tangents too");
    check(is(st.told, bit(0, 2), bit(0, 1)) && st.changes == 0 && st.picked() == (bit(0, 1) | bit(0, 2)), "told again, the same selection");
    st.s.h.moveTo(tx(8), vy(8));
    st.s.h.up();
    check(st.key(0, 1, 3, 4), "the rest of the drag does nothing");

    st.drag(8, 9, 0.5f, 1, false, false, false);
    st.s.h.key(Key::Escape);
    st.s.h.up();
    check(st.picked() == (bit(0, 1) | bit(0, 2)) && st.changes == 0, "Escape drops a box and what the press cleared");

    // the release of another button ends the gesture
    st.drag(8, 9, 2.5f, 1, false, false, false);
    st.s.h.down(2);
    st.s.h.up(2);
    st.s.h.up();
    st.s.h.moveTo(tx(9), vy(1));
    st.s.h.frames(2);
    check(st.picked() == (bit(0, 1) | bit(0, 2) | bit(0, 3) | bit(1, 1)) && st.changes == 1, "a middle click during a box");
}

void testOff()
{
    printf("-- off\n");
    Stage st(false);
    check(!st.c->multiSelect() && !st.c->acceptsFocus(), "off by default");
    st.click(3, 4);
    st.click(5, 6, true);
    check(st.c->curve(0).keys[2].selected && !st.c->curve(0).keys[1].selected, "one key at most");
    check(st.picked() == 0, "no list");
    st.select(bit(0, 1));
    st.c->selectAllKeys();
    st.c->clearKeySelection();
    check(st.c->curve(0).keys[2].selected && !st.c->curve(0).keys[0].selected, "the setters do nothing");
    st.s.h.key(Key::Delete);
    st.s.h.key(Key::Right);
    st.s.h.key(Key::A, false, true);
    check(st.c->curve(0).keys.size() == 4 && st.key(0, 2, 5, 6), "no keys");
    st.drag(8, 9, 0.5f, 1);
    check(!st.c->curve(0).keys[0].selected && !st.c->curve(0).keys[2].selected && st.changes == 0, "no box");
    st.drag(3, 4, 9, 4);
    check(st.key(0, 1, 4.999f, 4), "one key stops before its neighbour");

    st.c->setMultiSelect(true);
    st.select(bit(0, 0) | bit(0, 1));
    st.c->setMultiSelect(false);
    check(!st.c->curve(0).keys[0].selected && !st.c->curve(0).keys[1].selected, "switching off forgets");
}

void testGone()
{
    printf("-- handlers that remove the editor\n");
    for (int which = 0; which < 9; ++which)
    {
        Stage st;
        Widget* root = st.s.h.root();
        CurveEditor* c = st.c;
        int calls = 0;
        const auto gone = [&]
        {
            ++calls;
            root->removeChild(c);
        };
        st.c->setDoubleClickEdit(true);
        st.click(3, 4);
        st.click(5, 6, true);
        if (which <= 2) c->onKeyChanged.connect([&](int, int, float, float) { gone(); });
        if (which == 3 || which == 4) c->onKeyRemoved.connect([&](int, int) { gone(); });
        if (which >= 5) c->keySelectionChanged.connect([&] { gone(); });
        if (which == 0) st.drag(3, 4, 3.5f, 5);
        if (which == 1) st.s.h.key(Key::Right);
        if (which == 2)
        {
            c->onKeyChanged.disconnectAll();
            st.drag(3, 4, 3.5f, 5, false, false, false);
            c->onKeyChanged.connect([&](int, int, float, float) { gone(); });
            st.s.h.key(Key::Escape);
        }
        if (which == 3) st.s.h.key(Key::Delete);
        if (which == 4)
        {
            st.s.h.frames(40);
            st.s.h.click(tx(3), vy(4));
            st.s.h.click(tx(3), vy(4));
        }
        if (which == 5) st.click(2, 8);
        if (which == 6) st.s.h.key(Key::A, false, true);
        if (which == 7) st.s.h.key(Key::Delete);
        if (which == 8) st.s.h.key(Key::Escape);
        st.s.h.frames(2);
        char what[64];
        snprintf(what, sizeof(what), "handler %d: removed once, nothing after", which);
        check(calls == 1, what);
    }
}

void testBadInputAndFile()
{
    printf("-- bad input, the file\n");
    Stage st;
    ct::Vector<CurveKeyRef> bad;
    bad.push_back({ -1, 0 });
    bad.push_back({ 0, -1 });
    bad.push_back({ 9, 0 });
    bad.push_back({ 0, 99 });
    bad.push_back({ 0, 2 });
    bad.push_back({ 0, 2 });
    st.c->setSelectedKeys(bad);
    check(st.picked() == bit(0, 2) && st.changes == 0, "bad refs are ignored, no signal");

    const float nan = nanf("");
    st.s.h.frames(40);
    st.s.h.moveTo(tx(5), vy(6));
    st.s.h.down();
    st.s.h.moveTo(nan, nan);
    st.s.h.up();
    check(st.key(0, 2, 5, 6), "a pointer that is not a number moves nothing");
    st.c->setKeyLimits(nan, nan, nan, nan);
    st.select(bit(0, 2));
    st.s.h.moveTo(tx(9), vy(9));
    st.drag(5, 6, 5.5f, 7);
    check(st.key(0, 2, 5.5f, 7), "limits that are not numbers hold nothing");
    st.c->setSnapTime(nan);
    st.c->setSnapValue(1.0f / 0.0f);
    st.s.h.key(Key::Right);
    check(isfinite(st.c->curve(0).keys[2].time) && isfinite(st.c->curve(0).keys[2].value), "a snap that is not a number");

    WidgetSerializer::registerBuiltinTypes();
    Widget* holder = st.s.h.root()->createChild<Widget>();
    holder->createChild<CurveEditor>()->setMultiSelect(true);
    Widget* target = st.s.h.root()->createChild<Widget>();
    Widget* back = WidgetSerializer::load(WidgetSerializer::save(holder), target);
    CurveEditor* c = back && !back->children().empty() ? widget_cast<CurveEditor>(back->children()[0]) : nullptr;
    check(c && c->multiSelect() && c->acceptsFocus(), "the option is kept in a file");
}

} // namespace

int main()
{
    testClicks();
    testBox();
    testBoxColour();
    testGroupDrag();
    testKeys();
    testEscapeAndRight();
    testOff();
    testGone();
    testBadInputAndFile();
    shutdown();
    if (failures()) printf("%d failure(s)\n", failures());
    else printf("curve editor selection: all checks passed\n");
    return failures() ? 1 : 0;
}
