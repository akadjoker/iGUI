// G3, section 2: every widget class, one lifetime at a time. Each class is created, filled, laid out, painted, driven with
// input (hover, click, double click, drag, right click, wheel, keys, text), disabled, hidden, shown and destroyed, many
// times in a row, in the real frame loop (tests/RetainedHarness.hpp). After a warm-up the number of live heap blocks and
// the bytes in use must be the same after every round: a class that keeps a block per instance is found by the round it
// fails in, not by a leak report at exit. Under a sanitizer the counters are off (the allocator is not ours) and
// LeakSanitizer and the use-after-free checks do the work.
//
//   igui_g3_sweep_tests [rounds] [--only=TEXT] [--list]
//
// No standard library: ct and C only.

#include "G3Specs.hpp"
#include "LeakRounds.hpp"
#include "ScratchDir.hpp"

#include <stdlib.h>

using namespace rh;
using namespace g3;

namespace
{

ct::Vector<const char*>& constructed()
{
    static ct::Vector<const char*> v;
    return v;
}

const int kKeys[] = {Key::Return, Key::Space, Key::Tab, Key::Escape, Key::Left, Key::Right, Key::Up, Key::Down, Key::Home,
        Key::End, Key::PageUp, Key::PageDown, Key::Delete, Key::Backspace, Key::Insert, Key::F2, Key::A, Key::C, Key::V,
        Key::Z};

void keys(WidgetApp& app, bool ctrl)
{
    for (size_t i = 0; i < sizeof kKeys / sizeof kKeys[0]; ++i)
    {
        app.feedKey(kKeys[i], true, false, ctrl);
        app.feedKey(kKeys[i], false, false, ctrl);
    }
}

struct Subject
{
    Harness& h;
    Widget* w;
    uint32_t seen;
    bool alive() const
    {
        return !h.app.hasGone(w, seen);
    }
};

void drive(Subject& t, int round)
{
    Harness& h = t.h;
    WidgetApp& app = h.app;
    const Rect r = t.w->absoluteRect();
    const float x = r.x + r.w * 0.5f, y = r.y + r.h * 0.5f;
    app.feedMouseMove(x, y);
    app.feedMouseMove(x + 3.0f, y + 2.0f);
    if (round % 8 == 0) h.frames(40);
    if (!t.alive()) return;
    app.feedMouseButton(0, true);
    app.feedMouseMove(x + 40.0f, y + 12.0f);
    app.feedMouseMove(x - 40.0f, y - 12.0f);
    app.feedMouseButton(0, false);
    if (!t.alive()) return;
    app.feedMouseButton(0, true);
    app.feedMouseButton(0, false);
    app.feedMouseButton(0, true);
    app.feedMouseButton(0, false);
    if (!t.alive()) return;
    app.feedMouseButton(1, true);
    app.feedMouseButton(1, false);
    app.feedMouseWheel(0.0f, -2.0f);
    app.feedMouseWheel(0.0f, 2.0f);
    app.feedMouseWheel(1.0f, 0.0f, true);
    if (!t.alive()) return;
    app.setFocused(t.w);
    keys(app, false);
    if (!t.alive()) return;
    app.setFocused(t.w);
    keys(app, true);
    if (!t.alive()) return;
    app.feedText("h\xC3\xA9llo \xF0\x9F\x98\x80 \xD7\x90 12.5");
    if (!t.alive()) return;
    app.feedMouseMove(r.x + 1.0f, r.y + 1.0f);
    app.feedMouseButton(0, true);
    app.feedMouseMove(r.x + r.w - 1.0f, r.y + r.h - 1.0f);
    app.feedMouseButton(0, false);
    h.frame();
    app.feedMouseMove(5000.0f, 5000.0f);
    h.frame();
}

void roundOf(Harness& h, Widget* holder, const Spec& s, int round)
{
    WidgetApp& app = h.app;
    app.setThemePreset(Theme::presetName(round % Theme::kPresetCount));
    if (round % 13 == 5)
    {
        h.resize(0.0f, 0.0f);
        h.resize(-20.0f, 7.0f);
        h.resize(1280.0f, 720.0f);
    }
    Widget* w = s.make(holder);
    check(s.meta(w), (String(s.name) + ": the class macros agree with the object").c_str());
    Subject t{h, w, app.deletions()};
    if (s.kind == InHolder)
    {
        static const float sizes[8][2] = {{320.0f, 220.0f}, {1.0f, 1.0f}, {0.0f, 0.0f}, {900.0f, 600.0f}, {-50.0f, -30.0f},
                {100000.0f, 100000.0f}, {100000.0f, 1.0f}, {1.0f, 100000.0f}};
        const int r = round % 16;
        const int k = r >= 1 && r <= 7 ? r : 0;
        w->setRect(Rect(40.0f, 40.0f, sizes[k][0], sizes[k][1]));
    }
    w->setTooltip("a tip");
    if (s.fill) s.fill(w);
    if (s.kind == AsPopup) app.showPopup(w, holder, true);
    else if (s.kind == AsDialog) static_cast<Dialog*>(w)->show();
    else if (s.kind == AsFloat) w->setRect(Rect(100.0f, 100.0f, 360.0f, 260.0f));
    h.relayout();
    t.seen = app.deletions();
    drive(t, round);
    if (s.kind == InHolder)
    {
        w->setEnabled(false);
        h.frame();
        drive(t, round + 1);
        w->setEnabled(true);
        w->setVisible(false);
        h.frame();
        w->setVisible(true);
        h.frame();
        holder->removeChild(w);
    }
    else if (s.kind == AsFloat)
    {
        if (t.alive())
        {
            w->setVisible(false);
            h.frame();
            w->setVisible(true);
            app.removeFloat(static_cast<FloatWindow*>(w));
        }
    }
    else
    {
        app.closePopup();
        h.frame();
    }
    h.frames(2);
}

void runClass(const Spec& s, int rounds)
{
    constructed().push_back(s.name);
    Harness h(1280.0f, 720.0f);
    Widget* holder = h.root()->createChild<Widget>();
    holder->setRect(Rect(0.0f, 0.0f, 1280.0f, 720.0f));
    leakRounds(s.name, rounds, [&](int i) { roundOf(h, holder, s, i); }, 24);
    check(holder->children().empty(), (String(s.name) + ": nothing is left in the holder").c_str());
}

// The test of the test: a block lost every round is found, blocks that come and go are not.
void selfTest()
{
    if (sanitized()) return;
    printf("the leak check finds a block lost every round and lets blocks that come and go pass\n");
    static void* lost[400];
    static void* held[64];
    check(!leakRoundsQuiet("leak", 200, [&](int i) { lost[i] = malloc(48); }), "a block lost every round is found");
    check(leakRoundsQuiet("churn", 200, [&](int i) {
        for (int k = 0; k < 64; ++k)
        {
            free(held[k]);
            held[k] = (i % 4 == 0) ? nullptr : malloc(32);
        }
    }), "blocks that come and go are not a leak");
    for (void*& p: lost) free(p), p = nullptr;
    for (void*& p: held) free(p), p = nullptr;
}

} // namespace

int main(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    ScratchDir scratch; // the file dialogs make folders under the random input
    int rounds = 1000;
    const char* only = nullptr;
    bool list = false;
    for (int i = 1; i < argc; ++i)
    {
        if (strncmp(argv[i], "--only=", 7) == 0) only = argv[i] + 7;
        else if (strcmp(argv[i], "--list") == 0) list = true;
        else if (argv[i][0] >= '0' && argv[i][0] <= '9') rounds = atoi(argv[i]);
    }
    if (rounds < 30) rounds = 30;
    if (list)
    {
        for (int i = 0; i < kSpecCount; ++i) printf("%s\n", kSpecs[i].name);
        return 0;
    }
    {
        Harness probe;
        if (!probe.ok())
        {
            printf("no font atlas\n");
            return 1;
        }
    }
    if (!only) selfTest();
    for (int i = 0; i < kSpecCount; ++i)
        if (!only || strstr(kSpecs[i].name, only)) runClass(kSpecs[i], rounds);
    shutdown();
    if (failures())
    {
        printf("%d FAILED\n", failures());
        return 1;
    }
    printf("all %d classes, %d rounds each: no live block left behind\n", kSpecCount, rounds);
    return 0;
}
