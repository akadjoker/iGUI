// PianoRoll with several notes selected: the click rules, the box, group drags and resizes, the keys, Escape, what a selected note
// looks like (one by one and dense), handlers that remove the roll, bad input, and the roll with the option off.
#include "RasterScreen.hpp"

#include <igui/widgets/AudioWidgets.hpp>
#include <igui/widgets/WidgetSerializer.hpp>

#include <math.h>
#include <stdio.h>

using namespace rh;

namespace
{

// The grid: x from 56, 60 pixels a beat; rows of 12 pixels from y 10, pitch 71 at the top.
float bx(float beat)
{
    return 56.0f + beat * 60.0f;
}
float py(int pitch)
{
    return 10.0f + static_cast<float>(71 - pitch) * 12.0f + 6.0f;
}

struct Stage
{
    Screen s;
    PianoRoll* r = nullptr;
    int changes = 0, added = 0, created = 0;
    ct::Vector<int> moved, resized, removed, deleted;
    explicit Stage(bool multi = true)
            : s(600.0f, 340.0f)
    {
        r = s.h.root()->createChild<PianoRoll>();
        s.h.frames(2);
        r->setRect({ 20, 10, 516, 288 });
        r->setPitchRange(48, 72);
        r->setTimeRange(0, 8);
        r->setMultiSelect(multi);
        r->noteSelectionChanged.connect([this] { ++changes; });
        r->onNoteAdded.connect([this](int, float, float) { ++added; });
        r->onNoteCreated.connect([this](int) { ++created; });
        r->onNoteMoved.connect([this](int i) { moved.push_back(i); });
        r->onNoteResized.connect([this](int i) { resized.push_back(i); });
        r->onNoteRemoved.connect([this](int i) { removed.push_back(i); });
        r->onNoteDeleted.connect([this](int i, const PianoNote&) { deleted.push_back(i); });
        s.h.frames(2);
    }
    void three()
    {
        r->addNote(60, 0.0f, 1.0f);
        r->addNote(64, 2.0f, 1.0f);
        r->addNote(67, 4.0f, 0.5f);
        s.h.frames(1);
    }
    void mods(bool ctrl, bool shift)
    {
        s.h.io().keyCtrl = ctrl;
        s.h.io().keyShift = shift;
    }
    void click(float x, float y, bool ctrl = false, bool shift = false)
    {
        mods(ctrl, shift);
        s.h.frames(40); // (past the double click time)
        s.h.click(x, y);
        mods(false, false);
    }
    void drag(float x0, float y0, float x1, float y1, bool ctrl = false, bool shift = false, bool release = true)
    {
        mods(ctrl, shift);
        s.h.frames(40);
        s.h.moveTo(x0, y0);
        s.h.down();
        s.h.moveTo(x1, y1);
        if (release) s.h.up();
        mods(false, false);
    }
    // the selected indices as bits
    int picked() const
    {
        ct::Vector<int> v;
        r->selectedNotes(v);
        int bits = 0;
        for (int i: v) bits |= 1 << i;
        check(static_cast<int>(v.size()) == r->selectedNoteCount(), "count matches the list");
        return bits;
    }
    void select(int a, int b = -1)
    {
        ct::Vector<int> v;
        v.push_back(a);
        v.push_back(b);
        r->setSelectedNotes(v);
        s.h.frames(1);
    }
    bool note(int i, int pitch, float start, float length) const
    {
        if (i >= static_cast<int>(r->notes().size())) return false;
        const PianoNote& n = r->notes()[static_cast<size_t>(i)];
        return n.pitch == pitch && fabsf(n.start - start) < 0.001f && fabsf(n.length - length) < 0.001f;
    }
};

void testClicks()
{
    printf("-- clicks\n");
    Stage st;
    st.three();
    st.click(bx(0.3f), py(60));
    check(st.picked() == 1 && st.changes == 1, "a press selects the note");
    st.click(bx(0.3f), py(60));
    check(st.picked() == 1 && st.changes == 1, "again: nothing changes");
    st.click(bx(2.3f), py(64), true);
    check(st.picked() == 3 && st.changes == 2, "ctrl adds");
    st.click(bx(2.3f), py(64), true);
    check(st.picked() == 1 && st.changes == 3, "ctrl takes away");
    st.click(bx(2.3f), py(64), false, true);
    st.click(bx(2.3f), py(64), false, true);
    check(st.picked() == 3 && st.changes == 4, "shift adds and does not take away");
    st.click(bx(0.3f), py(60));
    check(st.picked() == 1 && st.changes == 5, "a click on one of the set leaves it alone");
    st.click(bx(6.0f), py(55), true);
    st.click(bx(6.0f), py(55), false, true);
    check(st.picked() == 1 && st.changes == 5 && st.r->notes().size() == 3, "ctrl or shift click on empty: nothing");
    st.click(bx(6.0f), py(55));
    check(st.r->notes().size() == 4 && st.picked() == 8 && st.changes == 6 && st.created == 1, "a plain press puts a note, the only selected one");
}

void testBox()
{
    printf("-- box\n");
    Stage st;
    st.three();
    const Shot before = st.s.take();
    st.drag(bx(5.0f), py(70), bx(1.5f), py(63), true, false, false);
    check(st.r->selectedNoteCount() == 0, "nothing before the release");
    const Shot during = st.s.take();
    check(differing(before, during, static_cast<int>(bx(3.2f)), static_cast<int>(py(68)), static_cast<int>(bx(3.4f)), static_cast<int>(py(68)) + 3) > 0,
            "the box is drawn");
    st.s.h.up();
    check(st.picked() == 6 && st.changes == 1, "the box takes what it touches");
    st.drag(bx(1.5f), py(58), bx(0.5f), py(61), false, true);
    check(st.picked() == 7 && st.changes == 2, "shift box adds");
    st.drag(bx(6.0f), py(55), bx(6.0f) + 2, py(55), true);
    check(st.picked() == 7 && st.changes == 2 && st.r->notes().size() == 3 && st.added == 0, "under 3 pixels: no box, no note");
}

// The box is in the theme's accent, the same one in every editor.
void testBoxColour()
{
    printf("-- box colour\n");
    Color& accent = Theme::instance().editor.selectedAccent;
    const Color was = accent;
    check(was.r == 255 && was.g == 200 && was.b == 60 && was.a == 255, "yellow by default");
    for (int round = 0; round < 2; ++round)
    {
        if (round == 1) accent = Color(20, 90, 250, 255);
        Stage st;
        st.three();
        const Shot before = st.s.take();
        st.drag(bx(5.0f), py(70), bx(1.5f), py(63), true, false, false);
        const Shot during = st.s.take();
        check(boxInAccent(before, during, static_cast<int>(bx(1.5f)), static_cast<int>(py(70)), static_cast<int>(bx(5.0f)), static_cast<int>(py(63)),
                      accent.r, accent.g, accent.b),
                round ? "a changed accent" : "the default accent");
        st.s.h.up();
    }
    accent = was;
}

void testGroupDrag()
{
    printf("-- group drag\n");
    Stage st;
    st.three();
    st.select(0, 1);
    st.drag(bx(2.3f), py(64), bx(3.3f), py(66));
    check(st.note(0, 62, 1, 1) && st.note(1, 66, 3, 1) && st.note(2, 67, 4, 0.5f), "both move by the same");
    check(st.moved.size() == 2 && st.moved[0] == 1 && st.moved[1] == 0 && st.added == 1 && st.changes == 0, "signals, highest first");
    st.drag(bx(3.3f), py(66), bx(0.0f), py(66));
    check(st.note(0, 62, 0, 1) && st.note(1, 66, 2, 1), "the group stops at beat 0 and keeps its spacing");
    st.moved.clear();
    st.click(bx(2.3f), py(66));
    check(st.picked() == 2 && st.moved.empty(), "a click without a move reduces to the pressed one");
    st.select(0, 1);
    st.drag(bx(2.0f) + 57, py(66), bx(3.0f) + 57, py(66));
    check(st.note(0, 62, 0, 2) && st.note(1, 66, 2, 2) && st.resized.size() == 2 && st.resized[0] == 1, "resize by the same");
    st.drag(bx(3.9f) + 3, py(66), bx(0.0f), py(66));
    check(st.note(0, 62, 0, 0.25f) && st.note(1, 66, 2, 0.25f), "never under a quarter");
    // pitch limits
    st.r->setPitchRange(104, 128);
    st.r->clearNotes();
    st.r->addNote(127, 1, 1);
    st.r->addNote(110, 3, 1);
    st.select(0, 1);
    st.drag(bx(3.3f), 10.0f + (127 - 110) * 12 + 6, bx(3.3f), 10.0f + 6);
    check(st.note(0, 127, 1, 1) && st.note(1, 110, 3, 1), "no note above 127");
}

void testKeys()
{
    printf("-- keys\n");
    Stage st;
    st.three();
    st.click(bx(0.3f), py(60));
    st.changes = st.added = 0;
    st.s.h.key(Key::Right);
    st.s.h.key(Key::Up);
    st.s.h.key(Key::Up, true);
    check(st.note(0, 73, 0.25f, 1) && st.moved.size() == 3, "arrows");
    st.s.h.key(Key::Down, true);
    st.s.h.key(Key::Down);
    st.s.h.key(Key::Left);
    st.s.h.key(Key::Left);
    check(st.note(0, 60, 0, 1) && st.moved.size() == 6, "no move past beat 0, no signal for it");
    st.s.h.key(Key::A, false, true);
    check(st.picked() == 7 && st.changes == 1, "ctrl+a");
    st.s.h.key(Key::D, false, true);
    // the span is 0..4.5 beats: 5
    check(st.r->notes().size() == 6 && st.note(3, 60, 5, 1) && st.note(4, 64, 7, 1) && st.note(5, 67, 9, 0.5f), "ctrl+d copies after");
    check(st.picked() == 56 && st.created == 3 && st.changes == 2, "the copies are selected");
    st.s.h.key(Key::Delete);
    check(st.r->notes().size() == 3 && st.removed.size() == 3 && st.removed[0] == 5 && st.deleted[2] == 3, "delete, highest first");
    check(st.picked() == 0 && st.changes == 3, "nothing left selected");
    st.select(1);
    st.s.h.key(Key::Backspace);
    check(st.r->notes().size() == 2 && st.note(1, 67, 4, 0.5f), "backspace");
    st.select(0);
    st.s.h.key(Key::Escape);
    check(st.picked() == 0 && st.changes == 5, "escape clears");

    // many notes with nobody to tell: one pass
    Stage big;
    big.r->onNoteRemoved.disconnectAll();
    big.r->onNoteDeleted.disconnectAll();
    for (int i = 0; i < 200000; ++i) big.r->addNote(48 + i % 24, static_cast<float>(i) * 0.25f, 0.25f);
    big.click(bx(0.1f), py(48));
    ct::Vector<int> odd;
    for (int i = 1; i < 200000; i += 2) odd.push_back(i);
    big.r->setSelectedNotes(odd);
    big.s.h.key(Key::Delete);
    check(big.r->notes().size() == 100000 && big.note(1, 50, 0.5f, 0.25f) && big.r->selectedNoteCount() == 0, "a large delete");
}

void testEscapeAndRight()
{
    printf("-- escape and the right button\n");
    Stage st;
    st.three();
    st.select(0, 1);
    st.drag(bx(2.3f), py(64), bx(3.3f), py(66), false, false, false);
    st.s.h.key(Key::Escape);
    check(st.note(0, 60, 0, 1) && st.note(1, 64, 2, 1) && st.picked() == 3, "a drag is put back");
    st.s.h.moveTo(bx(5.0f), py(50));
    st.s.h.up();
    check(st.note(1, 64, 2, 1) && st.moved.empty() && st.added == 0 && st.changes == 0, "and the release says nothing");
    st.drag(bx(5.0f), py(70), bx(1.5f), py(59), true, false, false);
    st.s.h.key(Key::Escape);
    st.s.h.up();
    check(st.picked() == 3 && st.changes == 0, "a box is dropped");
    st.drag(bx(6.0f), py(55), bx(7.0f), py(55), false, false, false);
    st.s.h.key(Key::Escape);
    st.s.h.up();
    check(st.r->notes().size() == 3 && st.picked() == 3 && st.created == 0 && st.changes == 0, "a note being put goes away");
    st.s.h.click(bx(0.3f), py(60), 1);
    check(st.r->notes().size() == 2 && st.picked() == 1 && st.changes == 1, "right button removes a selected note");
    st.s.h.click(bx(4.2f), py(67), 1);
    check(st.r->notes().size() == 1 && st.picked() == 1 && st.changes == 1, "an unselected one: the set is the same");
    st.r->clearNotes();
    check(st.picked() == 0, "clear");
}

// The centre of a note's body.
uint32_t colourAt(const Shot& shot, float x, float y)
{
    return shot.px[static_cast<size_t>(y) * static_cast<size_t>(shot.w) + static_cast<size_t>(x)];
}

void testLooks()
{
    printf("-- what is drawn\n");
    Stage st;
    st.three();
    st.select(1);
    Shot shot = st.s.take();
    const uint32_t plain = colourAt(shot, bx(0.5f), py(60));
    const uint32_t lit = colourAt(shot, bx(2.5f), py(64));
    check(plain != lit, "a selected note has another colour");
    st.select(0);
    shot = st.s.take();
    check(colourAt(shot, bx(0.5f), py(60)) == lit && colourAt(shot, bx(2.5f), py(64)) == plain, "it follows the selection");

    // more notes than cells: runs
    st.r->clearNotes();
    for (int k = 0; k < 6000; ++k)
        for (int p = 0; p < 2; ++p) st.r->addNote(60 + p * 4, static_cast<float>(k % 400) * 0.01f, 0.02f);
    st.s.h.frames(2);
    shot = st.s.take();
    check(colourAt(shot, bx(2.5f), py(60)) == plain, "a dense run");
    st.select(4000); // (pitch 60, inside the run)
    shot = st.s.take();
    check(colourAt(shot, bx(2.5f), py(60)) == lit && colourAt(shot, bx(2.5f), py(64)) == plain, "a run with a selected note is drawn selected");
    st.r->clearNoteSelection();
    st.s.h.frames(1);
    check(colourAt(st.s.take(), bx(2.5f), py(60)) == plain, "and no longer");
}

// The velocity lane is the 60 pixels at the foot of the roll (y 238 to 298): a velocity of 0 at 296, of 1 at 242.
float laneY(float v)
{
    return 296.0f - 54.0f * v;
}

bool velocity(const Stage& st, int i, float v)
{
    return fabsf(st.r->notes()[static_cast<size_t>(i)].velocity - v) < 0.03f;
}

void testVelocity()
{
    printf("-- velocity lane with a selection\n");
    Stage st;
    ct::Vector<int> told;
    st.r->setShowVelocityLane(true);
    st.r->onNoteVelocityChanged.connect([&](int i) { told.push_back(i); });
    st.r->addNote(60, 0.0f, 1.0f, 0.3f);
    st.r->addNote(64, 2.0f, 1.0f, 0.5f);
    st.r->addNote(67, 4.0f, 1.0f, 0.9f);
    st.r->addNote(62, 2.0f, 1.0f, 0.2f); // in a chord with the second, not selected
    st.s.h.frames(1);

    // what is drawn: the bar of a selected note has the colour of a selected note (the playhead is over the bar at beat 0)
    const float low = laneY(0.1f);
    const Shot none = st.s.take();
    st.select(0, 1);
    const Shot shot = st.s.take();
    const uint32_t lit = colourAt(shot, bx(2.0f), low);
    check(lit == colourAt(shot, bx(0.5f), py(60)) && lit != colourAt(none, bx(2.0f), low), "a selected bar, over the chord");
    check(colourAt(shot, bx(4.0f), low) == colourAt(none, bx(4.0f), low), "the others as they were");

    // a drag on the bar of a selected note moves both by the same
    st.s.h.frames(40);
    st.s.h.moveTo(bx(2.0f), laneY(0.5f));
    st.s.h.down();
    st.s.h.moveTo(bx(3.0f), laneY(0.7f));
    check(velocity(st, 0, 0.5f) && velocity(st, 1, 0.7f) && velocity(st, 2, 0.9f) && velocity(st, 3, 0.2f) && told.empty(), "by the same amount");
    st.s.h.moveTo(bx(4.0f), laneY(1.0f));
    check(velocity(st, 0, 0.8f) && velocity(st, 1, 1.0f) && velocity(st, 2, 0.9f), "only the selected, wherever the pointer is");
    st.s.h.moveTo(bx(2.0f), laneY(0.0f));
    check(velocity(st, 0, 0.0f) && velocity(st, 1, 0.0f), "each clamped");
    st.s.h.moveTo(bx(2.0f), laneY(0.6f));
    check(velocity(st, 0, 0.4f) && velocity(st, 1, 0.6f), "and back from where it was, not from the clamp");
    st.s.h.up();
    check(told.size() == 2 && told[0] == 1 && told[1] == 0 && st.changes == 0 && st.picked() == 3, "told once, highest first");

    // Escape puts them back
    told.clear();
    st.s.h.frames(40);
    st.s.h.moveTo(bx(0.0f), laneY(0.4f));
    st.s.h.down();
    st.s.h.moveTo(bx(0.0f), laneY(0.8f));
    st.s.h.key(Key::Escape);
    st.s.h.up();
    check(velocity(st, 0, 0.4f) && velocity(st, 1, 0.6f) && told.empty(), "Escape");

    // the bar of a note that is not selected: only the notes under the pointer, as before
    st.click(bx(4.0f), laneY(0.4f));
    check(velocity(st, 2, 0.4f) && velocity(st, 0, 0.4f) && velocity(st, 1, 0.6f) && told.size() == 1 && told[0] == 2, "not a selected one");
    // one selected: the chord is painted as before
    st.select(1);
    st.click(bx(2.0f), laneY(0.8f));
    check(velocity(st, 1, 0.8f) && velocity(st, 3, 0.8f) && velocity(st, 0, 0.4f), "one selected: as before");

    // a handler that takes the roll away at the first of the group
    st.select(0, 1);
    st.r->onNoteVelocityChanged.disconnectAll();
    int heard = 0;
    st.r->onNoteVelocityChanged.connect(
            [&](int)
            {
                ++heard;
                st.s.h.root()->removeChild(st.r);
            });
    st.click(bx(0.0f), laneY(0.9f));
    st.s.h.frames(2);
    check(heard == 1, "removed by the first signal");
}

// More notes than two for each pixel column: the column that holds a selected note is lit, and follows the selection.
void testDenseVelocity()
{
    printf("-- dense velocity lane\n");
    Stage st;
    st.r->setShowVelocityLane(true);
    for (int k = 0; k < 1500; ++k) st.r->addNote(60, static_cast<float>(k % 8), 0.5f, 0.5f);
    st.s.h.frames(2);
    const float y = laneY(0.1f);
    const uint32_t plain = colourAt(st.s.take(), bx(2.0f), y);
    st.select(2);
    check(colourAt(st.s.take(), bx(2.0f), y) != plain && colourAt(st.s.take(), bx(3.0f), y) == plain, "the column of a selected note");
    st.r->clearNoteSelection();
    st.s.h.frames(1);
    check(colourAt(st.s.take(), bx(2.0f), y) == plain, "and no longer");
}

void testOff()
{
    printf("-- off\n");
    Stage st(false);
    st.three();
    const Shot before = st.s.take();
    st.select(0, 1);
    st.r->selectAllNotes();
    check(st.r->selectedNoteCount() == 0 && differing(before, st.s.take(), 0, 0, 600, 340) == 0, "no selection");
    check(!st.r->acceptsFocus(), "no focus");
    st.click(bx(0.3f), py(60));
    st.s.h.key(Key::Delete);
    st.s.h.key(Key::Right);
    check(st.r->notes().size() == 3 && st.note(0, 60, 0, 1) && st.changes == 0, "no keys");
    st.click(bx(6.0f), py(55), true);
    check(st.r->notes().size() == 4 && st.r->selectedNoteCount() == 0, "ctrl click puts a note as before");

    st.r->setMultiSelect(true);
    st.select(0, 1);
    st.r->setMultiSelect(false);
    check(st.r->selectedNoteCount() == 0, "switching off forgets");
}

void testGone()
{
    printf("-- handlers that remove the roll\n");
    for (int which = 0; which < 7; ++which)
    {
        Stage st;
        st.three();
        Widget* root = st.s.h.root();
        PianoRoll* r = st.r;
        int calls = 0;
        const auto gone = [&]
        {
            ++calls;
            root->removeChild(r);
        };
        if (which == 0) r->onNoteAdded.connect([&](int, float, float) { gone(); });
        if (which == 1) r->onNoteMoved.connect([&](int) { gone(); });
        if (which == 2) r->onNoteResized.connect([&](int) { gone(); });
        if (which == 3) r->onNoteRemoved.connect([&](int) { gone(); });
        if (which == 4) r->onNoteDeleted.connect([&](int, const PianoNote&) { gone(); });
        if (which == 5) r->onNoteCreated.connect([&](int) { gone(); });
        if (which == 6) r->noteSelectionChanged.connect([&] { gone(); });
        if (which == 3 || which == 4)
        {
            st.click(bx(0.3f), py(60));
            st.s.h.key(Key::A, false, true);
            st.s.h.key(Key::Delete);
        }
        else if (which == 5)
        {
            st.click(bx(0.3f), py(60));
            st.s.h.key(Key::A, false, true);
            st.s.h.key(Key::D, false, true);
        }
        else if (which == 6)
            st.click(bx(0.3f), py(60));
        else
        {
            st.select(0, 1);
            if (which == 2) st.drag(bx(2.0f) + 57, py(64), bx(3.0f) + 57, py(64));
            else
                st.drag(bx(2.3f), py(64), bx(3.3f), py(64));
        }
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
    st.three();
    ct::Vector<int> bad;
    bad.push_back(-1);
    bad.push_back(99);
    bad.push_back(2);
    bad.push_back(2);
    st.r->setSelectedNotes(bad);
    check(st.picked() == 4 && st.changes == 0, "bad indices are ignored, no signal");
    check(!st.r->isNoteSelected(-1) && !st.r->isNoteSelected(99), "bad index is not selected");
    const float nan = nanf("");
    st.drag(bx(0.3f), py(60), nan, nan);
    st.drag(bx(5.0f), py(70), 1.0e30f, -1.0e30f, true);
    check(st.note(0, 60, 0, 1), "a pointer that is not a number moves nothing");
    st.select(2);
    st.r->removeNote(0);
    check(st.picked() == 2, "the set follows a removal");

    WidgetSerializer::registerBuiltinTypes();
    Widget* holder = st.s.h.root()->createChild<Widget>();
    holder->createChild<PianoRoll>()->setMultiSelect(true);
    Widget* target = st.s.h.root()->createChild<Widget>();
    Widget* back = WidgetSerializer::load(WidgetSerializer::save(holder), target);
    PianoRoll* r = back && !back->children().empty() ? widget_cast<PianoRoll>(back->children()[0]) : nullptr;
    check(r && r->multiSelect() && r->acceptsFocus(), "the option is kept in a file");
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
    testLooks();
    testVelocity();
    testDenseVelocity();
    testOff();
    testGone();
    testBadInputAndFile();
    shutdown();
    if (failures()) printf("%d failure(s)\n", failures());
    else printf("piano roll selection: all checks passed\n");
    return failures() ? 1 : 0;
}
