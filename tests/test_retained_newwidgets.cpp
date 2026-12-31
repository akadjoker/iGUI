// RangeSlider, ShortcutEdit, BusyIndicator, CommandPalette, TilePalette and SpriteSheetEditor;
// checks in a TreeGrid, buttons that stay down, drop handlers. igui_retained_newwidgets_tests [scenario]
// No standard library: ct and C only.

#include "RetainedHarness.hpp"

#include <igui/widgets/BasicWidgets.hpp>
#include <igui/widgets/BusyIndicator.hpp>
#include <igui/widgets/CommandPalette.hpp>
#include <igui/widgets/DataWidgets.hpp>
#include <igui/widgets/ImageWorkspace.hpp>
#include <igui/widgets/RangeSlider.hpp>
#include <igui/widgets/ShortcutEdit.hpp>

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
    Harness h;
    Widget* holder;
};

bool near(double a, double b, double tolerance = 0.01)
{
    return fabs(a - b) <= tolerance;
}

// ── RangeSlider ──────────────────────────────────────────────────────────────

void testRangeDrag()
{
    printf("RangeSlider: the handles and the part between them\n");
    Scene s;
    RangeSlider* r = s.put<RangeSlider>(214.0f, 24.0f); // 200 pixels of travel
    r->setRange(0.0f, 100.0f);
    r->setValues(20.0f, 60.0f);
    int told = 0;
    r->rangeChanged.connect([&](double low, double high) {
        ++told;
        check(low <= high && low >= 0.0f && high <= 100.0f, "what it tells is a range inside the limits");
        check(low == r->low() && high == r->high(), "and what it holds");
    });
    s.h.moveTo(r->handleX(0), 112.0f);
    s.h.down();
    s.h.moveTo(r->handleX(0) + 20.0f, 112.0f);
    s.h.up();
    check(near(r->low(), 30.0f) && near(r->high(), 60.0f), "the low handle follows the pointer");
    s.h.moveTo(r->handleX(0), 112.0f);
    s.h.down();
    s.h.moveTo(600.0f, 112.0f);
    check(near(r->low(), 60.0f) && near(r->high(), 60.0f), "it stops at the high one");
    s.h.moveTo(100.0f, 112.0f);
    s.h.up();
    check(near(r->low(), 0.0f), "and comes back");
    r->setValues(20.0f, 60.0f);
    const float middle = (r->handleX(0) + r->handleX(1)) * 0.5f;
    s.h.moveTo(middle, 112.0f);
    s.h.down();
    s.h.moveTo(middle + 40.0f, 112.0f);
    check(near(r->low(), 40.0f) && near(r->high(), 80.0f), "between them both move");
    s.h.moveTo(640.0f, 112.0f);
    check(near(r->low(), 60.0f) && near(r->high(), 100.0f), "and keep their distance at the end");
    s.h.up();
    s.h.moveTo(120.0f, 112.0f);
    s.h.down();
    s.h.up();
    check(r->low() < 10.0f && near(r->high(), 100.0f), "a press on the track brings the nearest handle");
    const int before = told;
    s.h.moveTo(400.0f, 300.0f);
    s.h.moveTo(150.0f, 112.0f);
    check(told == before, "the pointer alone moves nothing");
}

void testRangeSameValue()
{
    printf("RangeSlider: two handles in one place come apart\n");
    Scene s;
    RangeSlider* r = s.put<RangeSlider>(214.0f, 24.0f);
    r->setRange(0.0f, 100.0f);
    const float at[] = { 0.0f, 50.0f, 100.0f };
    for (float v: at)
    {
        r->setValues(v, v);
        float x = r->handleX(0) + (v == 0.0f ? 1.0f : v == 100.0f ? -1.0f : 1.0f);
        s.h.moveTo(x, 112.0f);
        s.h.down();
        s.h.moveTo(x + (v == 100.0f ? -40.0f : 40.0f), 112.0f);
        s.h.up();
        check(near(r->high() - r->low(), 20.0f, 0.6f), "one of them moved");
    }
}

void testRangeSetters()
{
    printf("RangeSlider: steps, least span, limits upside down, numbers that are none, keys\n");
    Scene s;
    RangeSlider* r = s.put<RangeSlider>(214.0f, 24.0f);
    r->setRange(10.0f, -10.0f);
    check(r->minValue() == -10.0f && r->maxValue() == 10.0f, "limits in either order");
    r->setValues(5.0f, -5.0f);
    check(r->low() == -5.0f && r->high() == 5.0f, "values in either order");
    r->setValues(NAN, 3.0f);
    r->setRange(NAN, 3.0f);
    r->setRange(-INFINITY, INFINITY);
    r->setRange(-1.7e308, 1.7e308);
    check(r->low() == -5.0f && r->high() == 5.0f && r->minValue() == -10.0f, "what is no number changes nothing");
    r->setStep(2.0f);
    r->setValues(-4.7f, 5.2f);
    check(r->low() == -4.0f && r->high() == 6.0f, "they snap from the minimum");
    r->setMinSpan(4.0f);
    r->setValues(9.0f, 9.0f);
    check(r->low() == 6.0f && r->high() == 10.0f, "the least span fits at the end");
    r->setValues(-10.0f, -10.0f);
    check(r->low() == -10.0f && r->high() == -6.0f, "and at the start");
    r->setValues(-4.0f, 6.0f);
    s.h.moveTo(r->handleX(1), 112.0f);
    s.h.down();
    s.h.up();
    check(r->isFocused(), "a press takes the focus");
    s.h.key(Key::Right);
    check(r->high() == 8.0f && r->low() == -4.0f, "an arrow moves the handle used last");
    s.h.key(Key::Home);
    check(r->high() == 0.0f, "Home takes it as far as the least span lets it");
    s.h.key(Key::End);
    check(r->high() == 10.0f, "End to its limit");
    r->setRange(5.0f, 5.0f);
    s.h.frames(1);
    check(r->low() == 5.0f && r->high() == 5.0f, "a range of nothing");
    s.h.key(Key::Left);
    s.h.moveTo(150.0f, 112.0f);
    s.h.down();
    s.h.moveTo(250.0f, 112.0f);
    s.h.up();
    check(r->low() == 5.0f && r->high() == 5.0f, "stays so");
}

void testRangePrecise()
{
    printf("RangeSlider: a Unix time to the millisecond, marks, one word at the end of a drag\n");
    Scene s;
    RangeSlider* r = s.put<RangeSlider>(214.0f, 24.0f);
    const double t0 = 1766600000.0;
    r->setRange(t0, t0 + 36000.0);
    r->setValues(t0 + 0.001, t0 + 35999.999);
    check(r->low() == t0 + 0.001 && r->high() == t0 + 35999.999, "a millisecond is not lost");
    r->setMinSpan(1.0);
    r->setStep(0.04);
    r->setValues(t0 + 10.0, t0 + 20.0);
    s.h.clickWidget(r);
    int moved = 0, done = 0;
    r->rangeChanged.connect([&](double, double) { ++moved; });
    r->rangeCommitted.connect([&](double low, double high) {
        ++done;
        check(low == r->low() && high == r->high(), "it ends with what it holds");
    });
    r->setValues(t0, t0 + 18000.0);
    check(done == 0, "the application's change is not the person's");
    const float x = r->handleX(1);
    s.h.moveTo(x, 112.0f);
    s.h.down();
    for (int i = 1; i <= 10; ++i) s.h.moveTo(x + static_cast<float>(i) * 4.0f, 112.0f);
    check(moved > 5 && done == 0 && r->isDragging(), "nothing ends while it moves");
    s.h.up();
    check(done == 1 && !r->isDragging(), "the end is told once");
    s.h.moveTo(r->handleX(1), 112.0f);
    s.h.down();
    s.h.up();
    check(done == 1, "a press that moves nothing is no change");
    const double high = r->high();
    s.h.key(Key::Right);
    check(done == 2 && near(r->high() - high, 0.04, 1e-5), "a key is a whole change, of one step");

    ct::Vector<RangeSlider::Mark> marks;
    marks.push_back({ t0 + 50.0, t0 + 10.0, Color(255, 0, 0, 255) });
    marks.push_back({ static_cast<double>(NAN), t0, Color(255, 0, 0, 255) });
    marks.push_back({ t0 - 1e9, t0 + 1e9, Color(0, 255, 0, 255) });
    marks.push_back({ t0 + 30.0, t0 + 30.0, Color(0, 0, 255, 255) });
    r->setMarks(marks);
    check(r->marks().size() == 3 && r->marks()[0].start == t0 + 10.0, "marks in either order, none that is no number");
    s.h.frames(2);
}

void testRangeDeletedByHandler()
{
    printf("RangeSlider: a handler that deletes it\n");
    Scene s;
    RangeSlider* r = s.put<RangeSlider>(214.0f, 24.0f);
    r->rangeChanged.connect([&](float, float) { s.holder->removeChild(r); });
    s.h.moveTo(r->handleX(0), 112.0f);
    s.h.down();
    s.h.moveTo(200.0f, 112.0f);
    s.h.moveTo(220.0f, 112.0f);
    s.h.up();
    check(s.holder->children().size() == 0u, "it is gone");
}

// ── ShortcutEdit ─────────────────────────────────────────────────────────────

void testShortcutEdit()
{
    printf("ShortcutEdit: what is pressed is what Action reads\n");
    Scene s;
    Menu* menu = new Menu();
    s.holder->addChild(menu);
    Action* save = menu->addAction("Save");
    int ran = 0;
    save->triggered.connect([&ran] { ++ran; });
    ShortcutEdit* e = s.put<ShortcutEdit>(140.0f, 28.0f);
    int told = 0;
    e->shortcutChanged.connect([&](const String& text) {
        ++told;
        save->setShortcut(text);
    });

    struct Combo
    {
        int key;
        bool shift, ctrl, alt;
        const char* text;
    };
    const Combo combos[] = {
        { 's', false, true, false, "Ctrl+S" },
        { 's', true, true, false, "Ctrl+Shift+S" },
        { Key::F5, false, false, false, "F5" },
        { Key::F12, true, false, true, "Shift+Alt+F12" },
        { Key::Delete, false, true, false, "Ctrl+Delete" },
        { Key::Return, false, true, false, "Ctrl+Enter" },
        { '+', false, true, false, "Ctrl+Plus" },
        { '-', false, true, false, "Ctrl+Minus" },
        { '/', false, true, false, "Ctrl+/" },
        { Key::PageDown, false, false, true, "Alt+PageDown" },
        { '1', false, true, false, "Ctrl+1" },
    };
    for (const Combo& c: combos)
    {
        s.h.clickWidget(e);
        check(e->isListening(), "a click starts to listen");
        const int before = ran;
        s.h.key(c.key, c.shift, c.ctrl, c.alt);
        check(!e->isListening() && strcmp(e->shortcut().c_str(), c.text) == 0, c.text);
        check(ran == before, "the combination itself runs nothing");
        s.h.key(c.key, c.shift, c.ctrl, c.alt);
        check(ran == before + 1, "and then it runs the action");
    }
    const int n = told;
    s.h.clickWidget(e);
    s.h.key(1073742048, false, true); // Ctrl alone
    check(e->isListening(), "a modifier alone is not a combination");
    s.h.key(Key::Escape);
    check(!e->isListening() && told == n && strcmp(e->shortcut().c_str(), "Ctrl+1") == 0, "Escape leaves it as it was");
    s.h.key(Key::Space);
    check(e->isListening(), "Space starts it from the keyboard");
    s.h.key(Key::Backspace);
    check(e->shortcut().empty() && told == n + 1, "Backspace clears it");
    s.h.clickWidget(e);
    WidgetApp::instance().setFocused(nullptr);
    check(!e->isListening(), "without the focus it does not listen");
    e->setEnabled(false);
    s.h.clickWidget(e);
    check(!e->isListening(), "nor disabled");
}

// ── BusyIndicator ────────────────────────────────────────────────────────────

void testBusy()
{
    printf("BusyIndicator: frames only while it runs and is seen\n");
    Scene s;
    BusyIndicator* b = s.put<BusyIndicator>(24.0f, 24.0f);
    s.h.moveTo(500.0f, 400.0f);
    s.h.frames(4);
    const int wait = WidgetApp::instance().nextFrameInMs();
    check(wait >= 0 && wait <= 100, "running, it asks for the next step");
    b->setRunning(false);
    s.h.frames(4);
    check(WidgetApp::instance().nextFrameInMs() < 0, "stopped, for nothing");
    b->setRunning(true);
    s.h.frames(2);
    check(WidgetApp::instance().nextFrameInMs() >= 0, "started again it does");
    b->setVisible(false);
    s.h.frames(4);
    check(WidgetApp::instance().nextFrameInMs() < 0, "hidden, for nothing");
    b->setIndicatorSize(NAN);
    check(b->indicatorSize() == 24.0f, "a size that is no number is refused");
}

// ── CommandPalette ───────────────────────────────────────────────────────────

void testScore()
{
    printf("CommandPalette: what is found and what comes first\n");
    check(CommandPalette::score("", "Save") == 0, "nothing typed finds all");
    check(CommandPalette::score("svas", "Save As") > 0, "letters in order");
    check(CommandPalette::score("asv", "Save") < 0, "not out of order");
    check(CommandPalette::score("SAVE", "save") > 0 && CommandPalette::score("save x", "Save") < 0, "in any case, all of them");
    check(CommandPalette::score("sa", "Save As") > CommandPalette::score("sa", "Close all tabs"), "a start of a word before a middle");
    check(CommandPalette::score("open", "Open file") > CommandPalette::score("open", "Order pens"), "together before apart");
    check(CommandPalette::score("ab", "xab b") > 0 && CommandPalette::score("ba", "ab a") > 0, "taking a word start never loses the rest");
    // Whatever a plain search for the letters in order finds, this finds, and nothing else.
    Rng rng(7);
    for (int i = 0; i < 20000; ++i)
    {
        char text[12] = {}, typed[5] = {};
        const char letters[] = "ab c";
        const int n = rng.below(11), m = rng.below(4);
        for (int k = 0; k < n; ++k) text[k] = letters[rng.below(4)];
        for (int k = 0; k < m; ++k) typed[k] = letters[rng.below(4)];
        const char* p = text;
        bool plain = true;
        for (const char* t = typed; *t && plain; ++t)
        {
            if (*t == ' ') continue;
            while (*p && *p != *t) ++p;
            plain = *p != 0;
            if (plain) ++p;
        }
        if (plain != (CommandPalette::score(typed, text) >= 0))
        {
            printf("  typed '%s' text '%s'\n", typed, text);
            check(false, "found by the plain search and not by the score, or the other way");
            break;
        }
    }
}

void testPalette()
{
    printf("CommandPalette: typing, moving, choosing\n");
    Scene s;
    CommandPalette palette;
    Menu file, recent;
    int saved = 0, opened = 0, told = -1;
    file.addAction("Save")->triggered.connect([&saved] { ++saved; });
    file.action(0)->setShortcut("Ctrl+S");
    file.addAction("Save As");
    file.addAction("Print")->setEnabled(false);
    Action* more = file.addAction("Recent");
    recent.addAction("one.txt")->triggered.connect([&opened] { ++opened; });
    more->setSubmenu(&recent, false);
    palette.addMenu(&file, "File");
    const int go = palette.addCommand("Go to line", "Ctrl+G");
    palette.chosen.connect([&told](int id) { told = id; });

    palette.openCentered();
    s.h.frames(2);
    check(palette.isOpen() && palette.input()->isFocused(), "it opens ready to type");
    check(palette.matchCount() == 4, "all but the disabled one");
    s.h.type("save");
    check(palette.matchCount() == 2 && palette.currentRow() == 0, "the ones that have it");
    s.h.key(Key::Return);
    s.h.frames(20);
    check(saved == 1 && !palette.isOpen(), "Return runs the first and closes");

    palette.openCentered();
    s.h.frames(2);
    check(palette.input()->text().empty() && palette.matchCount() == 4, "opened again it starts afresh");
    s.h.type("fr1");
    check(palette.matchCount() == 0, "nothing found");
    s.h.key(Key::Return);
    s.h.key(Key::Down);
    check(palette.isOpen(), "and nothing to run");
    for (int i = 0; i < 3; ++i) s.h.key(Key::Backspace);
    s.h.type("recent one");
    check(palette.matchCount() == 1, "the path finds what is in a submenu");
    s.h.key(Key::Return);
    s.h.frames(20);
    check(opened == 1, "and runs it");

    palette.openCentered();
    s.h.frames(2);
    s.h.key(Key::Down);
    s.h.key(Key::Down);
    s.h.key(Key::Down);
    check(palette.matchAt(palette.currentRow()) == go, "Down goes to the last");
    s.h.key(Key::Down);
    check(palette.currentRow() == 3, "and stays there");
    Rect row;
    check(palette.rowRect(3, row), "it is on screen");
    s.h.click(row.x + 20.0f, row.y + 10.0f);
    s.h.frames(20);
    check(told == go && !palette.isOpen(), "a click chooses");

    palette.openCentered();
    s.h.frames(2);
    s.h.key(Key::Escape);
    s.h.frames(20);
    check(!palette.isOpen(), "Escape closes it");
}

void testPaletteLong()
{
    printf("CommandPalette: a long list scrolls\n");
    Scene s;
    CommandPalette palette;
    char name[32];
    for (int i = 0; i < 500; ++i)
    {
        snprintf(name, sizeof name, "command %d", i);
        palette.addCommand(name);
    }
    palette.openCentered();
    s.h.frames(2);
    Rect r;
    check(palette.rowRect(9, r) && !palette.rowRect(10, r), "ten rows");
    for (int i = 0; i < 30; ++i) s.h.key(Key::Down);
    check(palette.currentRow() == 30 && palette.rowRect(30, r), "the current row is kept in sight");
    s.h.moveTo(r.x + 30.0f, r.y - 20.0f);
    s.h.wheel(-3.0f);
    s.h.frames(1);
    check(!palette.rowRect(21, r), "the wheel scrolls");
    for (int i = 0; i < 200; ++i) s.h.wheel(-10.0f);
    check(palette.rowRect(499, r), "to the end and no further");
    s.h.type("499");
    check(palette.matchCount() == 1 && palette.rowRect(0, r), "what is found starts at the top");
    palette.setMaxRows(-4);
    palette.setPaletteWidth(NAN);
    s.h.frames(2);
}

void testPaletteLifetimes()
{
    printf("CommandPalette: actions and the palette itself deleted\n");
    Scene s;
    CommandPalette* palette = new CommandPalette();
    Action* a = new Action("alpha");
    Action* b = new Action("beta");
    palette->addAction(a);
    const int id = palette->addAction(b);
    palette->openCentered();
    s.h.frames(2);
    delete a;
    check(palette->commandCount() == 1 && palette->matchCount() == 1 && palette->matchAt(0) == id, "a deleted action leaves the list");
    s.h.frames(1);
    palette->chosen.connect([&](int) {
        delete b;
        b = nullptr;
    });
    s.h.key(Key::Return);
    s.h.frames(20);
    check(palette->commandCount() == 0, "one deleted as it is chosen is not run");

    int ran = 0;
    Action c("gamma");
    c.triggered.connect([&ran] { ++ran; });
    palette->addAction(&c);
    palette->openCentered();
    s.h.frames(2);
    delete palette;
    s.h.frames(3);
    c.trigger();
    check(ran == 1, "an action outlives the palette");

    palette = new CommandPalette();
    palette->addAction(&c);
    palette->chosen.connect([&palette](int) {
        delete palette;
        palette = nullptr;
    });
    palette->openCentered();
    s.h.frames(2);
    palette->chooseCurrent();
    s.h.frames(3);
    check(!palette && ran == 1, "a palette deleted by its handler runs nothing after");
}

// ── ImageWorkspace ───────────────────────────────────────────────────────────

void drag(Harness& h, Vec2 a, Vec2 b)
{
    h.moveTo(a.x, a.y);
    h.down();
    h.moveTo((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
    h.moveTo(b.x, b.y);
    h.up();
}

void testWorkspace()
{
    printf("ImageWorkspace: it fits, zooms at the pointer, pans and is never lost\n");
    Scene s;
    TilePalette* p = s.put<TilePalette>(300.0f, 200.0f);
    s.h.wheel(1.0f);
    s.h.frames(2); // (no picture yet)
    p->setTexture(handle(3), 64, 32);
    s.h.relayout();
    check(p->zoom() == 4.0f, "as big as it goes, in whole steps");
    Vec2 a = p->toWindow(0.0f, 0.0f), b = p->toWindow(64.0f, 32.0f);
    check(a.x >= 100.0f && b.x <= 400.0f && a.y >= 100.0f && b.y <= 300.0f, "all of it is seen");
    p->setRect(Rect(100.0f, 100.0f, 150.0f, 200.0f));
    s.h.relayout();
    check(p->zoom() == 2.0f, "another size fits again");
    p->setRect(Rect(100.0f, 100.0f, 300.0f, 200.0f));
    s.h.relayout();

    s.h.moveTo(180.0f, 170.0f);
    const Vec2 under = p->toImage(180.0f, 170.0f);
    s.h.wheel(2.0f);
    Vec2 now = p->toImage(180.0f, 170.0f);
    check(p->zoom() > 4.0f && near(under.x, now.x) && near(under.y, now.y), "the pixel under the pointer stays");
    const float zoom = p->zoom();
    p->setRect(Rect(100.0f, 100.0f, 280.0f, 200.0f));
    s.h.relayout();
    check(p->zoom() == zoom, "a zoom that was chosen is kept");

    const Vec2 before = p->toWindow(0.0f, 0.0f);
    s.h.down(2);
    s.h.moveTo(200.0f, 160.0f);
    s.h.up(2);
    now = p->toWindow(0.0f, 0.0f);
    check(near(now.x - before.x, 20.0f) && near(now.y - before.y, -10.0f), "the middle button drags it");
    s.h.moveTo(150.0f, 150.0f);
    check(near(p->toWindow(0.0f, 0.0f).x, now.x), "and only while it is down");

    const float ways[][2] = { { 1e6f, 1e6f }, { -1e6f, -1e6f } };
    for (const auto& w: ways)
    {
        s.h.moveTo(200.0f, 200.0f);
        s.h.down(2);
        s.h.moveTo(w[0], w[1]);
        s.h.up(2);
        a = p->toWindow(0.0f, 0.0f);
        b = p->toWindow(64.0f, 32.0f);
        check(b.x > 100.0f && b.y > 100.0f && a.x < 380.0f && a.y < 300.0f, "a corner of it stays in sight");
    }
    p->setZoom(NAN);
    p->setZoom(1e30f);
    check(p->zoom() == 64.0f, "zoom has an end");
    p->setZoom(0.0f);
    check(p->zoom() == 1.0f / 16.0f, "and a start");
    p->zoomAt(NAN, INFINITY, 2.0f);
    p->fitView();
    check(p->zoom() == 4.0f, "and it fits again when asked");
    p->setTexture(handle(3), -5, 1 << 30);
    s.h.frames(2);
    check(p->imageWidth() == 0 && p->tileCount() == 0, "a size that is none has no tiles");
}

void testTiles()
{
    printf("TilePalette: tiles, blocks, spacing, keys\n");
    Scene s;
    TilePalette* p = s.put<TilePalette>(300.0f, 200.0f);
    p->setTexture(handle(3), 64, 32);
    p->setTileSize(8, 8);
    s.h.relayout();
    int told = 0, opened = -1;
    p->selectionChanged.connect([&] { ++told; });
    p->tileActivated.connect([&](int t) { opened = t; });
    check(p->columns() == 8 && p->rows() == 4 && p->currentTile() == -1, "8 by 4");
    const auto middle = [p](int t) {
        const PixelRect r = p->tileRect(t);
        return p->toWindow(static_cast<float>(r.x) + static_cast<float>(r.w) * 0.5f, static_cast<float>(r.y) + static_cast<float>(r.h) * 0.5f);
    };
    for (int t = 0; t < p->tileCount(); ++t) check(p->tileAt(middle(t).x, middle(t).y) == t, "each tile is where it is drawn");
    s.h.click(middle(10).x, middle(10).y);
    check(p->currentTile() == 10 && told == 1, "a click takes one");
    s.h.frames(60);
    drag(s.h, middle(19), middle(9)); // from 3,2 back to 1,1
    PixelRect want;
    want.x = 1; want.y = 1; want.w = 3; want.h = 2;
    check(p->selection() == want, "a drag takes a block, whichever way it goes");
    check(p->tileInSelection(2, 1) == 19 && p->tileInSelection(3, 0) == -1 && p->tileInSelection(0, -1) == -1, "and tells its tiles");
    const int before = told;
    s.h.moveTo(middle(30).x, middle(30).y);
    check(told == before, "the pointer alone takes nothing");
    s.h.frames(60);
    drag(s.h, middle(0), Vec2(5000.0f, 5000.0f));
    check(p->selection().w == 8 && p->selection().h == 4, "a drag outside stops at the last tile");

    p->selectTile(0);
    s.h.key(Key::Left);
    check(p->currentTile() == 0, "the arrows stop at the side");
    s.h.key(Key::Right);
    s.h.key(Key::Down);
    check(p->currentTile() == 9 && p->selection().w == 1, "they move it");
    s.h.key(Key::Right, true);
    s.h.key(Key::Down, true);
    check(p->selection().w == 2 && p->selection().h == 2, "with Shift they stretch it");
    s.h.key(Key::Left, true);
    check(p->selection().w == 1 && p->selection().h == 2, "and shrink it");
    s.h.frames(60);
    s.h.click(middle(12).x, middle(12).y);
    s.h.click(middle(12).x, middle(12).y);
    check(opened == 12, "a double click opens a tile");

    p->setTileSize(8, 8, 2, 1); // 1 + 6*(8+2) = 61, one more needs 69 + 1
    check(p->columns() == 6 && p->rows() == 3, "spacing and margin");
    check(p->tileRect(7).x == 11 && p->tileRect(7).y == 11, "are in the tile's place");
    const Vec2 gap = p->toWindow(10.0f, 5.0f);
    check(p->tileAt(gap.x, gap.y) == -1, "between two tiles there is none");
    PixelRect big;
    big.x = 4; big.y = 2; big.w = 2000000000; big.h = 2000000000;
    p->setSelection(big);
    check(p->selection().w == 2 && p->selection().h == 1, "a block is cut to the tiles there are");
    p->setTileSize(-3, 0, -7, 2000000000);
    s.h.frames(2);
    p->setTileSize(1000, 1000);
    check(p->tileCount() == 0 && p->currentTile() == -1, "a tile bigger than the picture");
    s.h.click(200.0f, 200.0f);
    s.h.key(Key::Right);
    s.h.frames(2);
}

void testSprites()
{
    printf("SpriteSheetEditor: draw, move, resize, pivot, keys, giving up\n");
    Scene s;
    SpriteSheetEditor* p = s.put<SpriteSheetEditor>(400.0f, 200.0f);
    p->setTexture(handle(3), 100, 50);
    s.h.relayout();
    check(p->zoom() == 4.0f, "four units a pixel");
    int changed = 0, current = -2;
    p->framesChanged.connect([&] { ++changed; });
    p->currentChanged.connect([&](int i) { current = i; });
    const auto is = [p](int i, int x, int y, int w, int h) {
        const PixelRect& r = p->frame(i).rect;
        return r.x == x && r.y == y && r.w == w && r.h == h;
    };
    drag(s.h, p->toWindow(40.0f, 30.0f), p->toWindow(20.0f, 10.0f));
    check(p->frameCount() == 1 && is(0, 20, 10, 20, 20), "a drag draws a frame");
    check(changed == 1 && current == 0 && p->currentFrame() == 0, "it is taken, and told once");
    s.h.frames(60);
    drag(s.h, p->toWindow(25.0f, 15.0f), p->toWindow(35.0f, 18.0f));
    check(is(0, 30, 13, 20, 20) && changed == 2, "a drag on it moves it");
    drag(s.h, p->toWindow(35.0f, 18.0f), Vec2(-4000.0f, 9000.0f));
    check(is(0, 0, 30, 20, 20), "not out of the picture");
    p->setFrameRect(0, { 30, 10, 20, 20 });
    drag(s.h, p->toWindow(50.0f, 30.0f), p->toWindow(60.0f, 35.0f));
    check(is(0, 30, 10, 30, 25), "a corner resizes it");
    drag(s.h, p->toWindow(30.0f, 15.0f), p->toWindow(95.0f, 15.0f));
    check(is(0, 59, 10, 1, 25), "one pixel is the least");
    p->setFrameRect(0, { 30, 10, 20, 20 });
    drag(s.h, p->toWindow(40.0f, 20.0f), p->toWindow(45.0f, 30.0f));
    check(is(0, 30, 10, 20, 20) && near(p->frame(0).pivotX, 0.75f) && near(p->frame(0).pivotY, 1.0f), "the pivot moves alone");

    const int before = changed;
    s.h.click(p->toWindow(35.0f, 15.0f).x, p->toWindow(35.0f, 15.0f).y);
    check(changed == before && is(0, 30, 10, 20, 20), "a click changes nothing");
    const Vec2 a = p->toWindow(35.0f, 15.0f);
    s.h.moveTo(a.x, a.y);
    s.h.down();
    s.h.moveTo(a.x + 40.0f, a.y);
    check(is(0, 40, 10, 20, 20) && p->isDragging(), "it follows the pointer");
    s.h.key(Key::Escape);
    s.h.up();
    check(is(0, 30, 10, 20, 20) && changed == before, "Escape gives it up");
    s.h.key(Key::Right);
    s.h.key(Key::Down, true);
    check(is(0, 31, 20, 20, 20) && changed == before + 2, "the arrows move it");
    s.h.key(Key::Down, true);
    s.h.key(Key::Down, true);
    check(is(0, 31, 30, 20, 20) && changed == before + 3, "up to the side");
    s.h.key(Key::Delete);
    check(p->frameCount() == 0 && current == -1, "Delete takes it out");

    s.h.frames(60);
    s.h.click(p->toWindow(5.0f, 5.0f).x, p->toWindow(5.0f, 5.0f).y);
    check(p->frameCount() == 0, "a click draws no frame");
    p->setSnap(8);
    s.h.frames(60);
    drag(s.h, p->toWindow(9.0f, 7.0f), p->toWindow(30.0f, 25.0f));
    check(is(0, 8, 8, 24, 16), "what is drawn snaps");
}

void testSpriteData()
{
    printf("SpriteSheetEditor: the grid, bad numbers, another picture, deleting while it is dragged\n");
    Scene s;
    SpriteSheetEditor* p = s.put<SpriteSheetEditor>(400.0f, 200.0f);
    check(p->sliceGrid(8, 8) == 0 && p->addFrame({ 0, 0, 5, 5 }) == -1, "nothing without a picture");
    p->setTexture(handle(3), 100, 50);
    s.h.relayout();
    check(p->sliceGrid(16, 16) == 18 && p->frame(7).rect.x == 16 && p->frame(7).rect.y == 16, "whole cells, by rows");
    check(p->sliceGrid(16, 16, 2, 1) == 5 * 2, "with spacing and margin");
    check(p->sliceGrid(0, 16) == 0 && p->sliceGrid(16, 16, -1) == 0 && p->sliceGrid(2147483647, 2147483647, 2147483647, 2147483647) == 0,
            "a grid that is none");
    check(p->addFrame({ -10, -10, 20, 20 }, "corner") == 0 && p->frame(0).rect.w == 10, "a frame is cut to the picture");
    check(p->addFrame({ 200, 0, 5, 5 }) == -1 && p->addFrame({ 5, 5, -5, 5 }) == -1, "none outside it");
    check(p->addFrame({ 2147483647, 2147483647, 2147483647, 2147483647 }) == -1, "nor past the numbers");
    p->setFramePivot(0, NAN, NAN);
    check(p->frame(0).pivotX == 0.5f && p->frame(0).pivotY == 0.5f, "a pivot is a number");
    p->setFrameRect(7, { 0, 0, 1, 1 });
    p->removeFrame(-1);
    p->setFrameName(9, "x");
    check(p->frame(-3).name.empty() && p->frame(0).name == "corner", "a bad index is no frame");
    p->addFrame({ 60, 20, 20, 20 });
    p->addFrame({ 70, 20, 20, 20 });
    const Vec2 both = p->toWindow(75.0f, 25.0f);
    check(p->frameAt(both.x, both.y) == 2, "the last one is on top");
    p->setCurrentFrame(1);
    check(p->frameAt(both.x, both.y) == 1, "but the one taken goes first");
    p->removeFrame(0);
    check(p->currentFrame() == 0 && p->frameCount() == 2, "the one taken is still that one");

    s.h.moveTo(both.x - 8.0f, both.y);
    s.h.down();
    s.h.moveTo(both.x + 8.0f, both.y);
    p->removeFrame(p->currentFrame());
    s.h.moveTo(both.x + 20.0f, both.y);
    s.h.up();
    check(p->frameCount() == 1 && p->frame(0).rect.x == 70, "a frame removed while it is dragged takes no other with it");
    p->setTexture(handle(3), 75, 50);
    check(p->frame(0).rect.w == 5, "a smaller picture cuts them");
    p->setTexture(handle(3), 10, 10);
    check(p->frameCount() == 0, "or takes them out");
    s.h.frames(2);

    // Its handler deletes it.
    p->setTexture(handle(3), 100, 50);
    s.h.relayout();
    p->framesChanged.connect([&] { s.holder->removeChild(p); p = nullptr; });
    drag(s.h, p->toWindow(40.0f, 30.0f), p->toWindow(20.0f, 10.0f));
    s.h.frames(2);
    check(p == nullptr, "a handler may delete it");
}

// ── TreeGrid: checks ─────────────────────────────────────────────────────────

using Check = TreeGrid::CheckState;

ct::Vector<String> cell(const char* text)
{
    ct::Vector<String> v;
    v.push_back(text);
    return v;
}

struct CheckTree
{
    explicit CheckTree(Scene& s)
    {
        grid = s.put<TreeGrid>(300.0f, 300.0f);
        grid->addColumn("Name", 280.0f);
        grid->setShowCheckboxes(true);
        root = grid->addRoot(cell("root"));
        for (int i = 0; i < 3; ++i)
        {
            branch[i] = root->addChild(cell("branch"));
            for (int k = 0; k < 3; ++k) leaf[i][k] = branch[i]->addChild(cell("leaf"));
        }
        s.h.relayout();
    }
    void click(Scene& s, TreeGrid::Node* n)
    {
        Rect r;
        check(grid->rowRect(n, r), "the row is shown");
        s.h.click(r.x + static_cast<float>(n->depth) * 16.0f + 14.0f + 7.0f, r.y + r.h * 0.5f);
    }
    TreeGrid* grid;
    TreeGrid::Node* root;
    TreeGrid::Node* branch[3];
    TreeGrid::Node* leaf[3][3];
};

void testTreeChecks()
{
    printf("TreeGrid: three states, parents and children, lazy ones, Space\n");
    Scene s;
    CheckTree t(s);
    t.grid->setIndentWidth(16.0f);
    int told = 0;
    TreeGrid::Node* last = nullptr;
    bool lastOn = false;
    t.grid->nodeCheckChanged.connect([&](TreeGrid::Node* n, bool on) { ++told; last = n; lastOn = on; });

    t.leaf[0][1]->setChecked(true);
    check(t.branch[0]->checkState() == Check::Partial && t.root->checkState() == Check::Partial && t.branch[1]->checkState() == Check::Unchecked,
            "one of three: the ones above are partial");
    t.leaf[0][0]->setChecked(true);
    t.leaf[0][2]->setChecked(true);
    check(t.branch[0]->checkState() == Check::Checked && t.root->checkState() == Check::Partial, "all of them: checked");
    check(told == 0, "the application's change is not told");
    t.click(s, t.root);
    check(told == 1 && last == t.root && lastOn, "a click on a partial node checks it, told once");
    for (int i = 0; i < 3; ++i)
        for (int k = 0; k < 3; ++k) check(t.leaf[i][k]->checkState() == Check::Checked, "and all that is under it");
    check(t.grid->checkedNodes().size() == 13u && t.grid->checkedNodes(true).size() == 9u, "the list of those checked");
    check(t.grid->checkedNodes()[1] == t.branch[0], "top to bottom");
    t.click(s, t.leaf[1][1]);
    t.click(s, t.leaf[1][1]);
    t.click(s, t.leaf[1][1]);
    check(told == 4 && t.leaf[1][1]->checkState() == Check::Unchecked, "quick clicks are as many changes");
    check(t.branch[1]->checkState() == Check::Partial && t.root->checkState() == Check::Partial, "and go up");
    t.root->setExpanded(false);
    t.click(s, t.root);
    check(t.leaf[1][1]->checkState() == Check::Checked, "also under a closed node");
    t.root->setExpanded(true);

    // Children made later.
    TreeGrid::Node* lazy = t.grid->addRoot(cell("lazy"));
    lazy->lazyChildren = true;
    lazy->expanded = false;
    int made = 0;
    t.grid->setChildProvider([&](TreeGrid::Node* n) { for (int i = 0; i < 2; ++i, ++made) n->addChild(cell("late")); });
    lazy->setChecked(true);
    check(t.grid->checkedNodes(true).size() == 9u, "a lazy node is no leaf");
    lazy->setExpanded(true);
    check(made == 2 && lazy->children[0]->checkState() == Check::Checked && lazy->checkState() == Check::Checked, "children of a checked node start checked");
    lazy->children[0]->setChecked(false);
    check(lazy->checkState() == Check::Partial, "then they are their own");
    lazy->clearChildren(true);
    check(lazy->checkState() == Check::Partial, "partial while its children are away: the choice is not lost unseen");
    lazy->setExpanded(true);
    check(lazy->children[0]->checkState() == Check::Unchecked && lazy->checkState() == Check::Partial, "those made again are not checked");
    lazy->children[0]->setChecked(true);
    lazy->children[1]->setChecked(true);
    check(lazy->checkState() == Check::Checked, "until the application puts them back");
    lazy->children[0]->setChecked(false);
    lazy->clearChildren();
    check(lazy->checkState() == Check::Unchecked, "partial of nothing is not checked");

    t.grid->selectNode(t.branch[2]);
    s.h.root()->layout();
    WidgetApp::instance().setFocused(t.grid);
    told = 0;
    s.h.key(Key::Space);
    check(told == 1 && last == t.branch[2] && !lastOn && t.leaf[2][0]->checkState() == Check::Unchecked, "Space turns over the one selected");

    t.grid->setCheckFollows(false);
    t.branch[2]->setChecked(true);
    check(t.leaf[2][0]->checkState() == Check::Unchecked && t.branch[2]->checkState() == Check::Checked, "each on its own when asked");
    t.grid->setCheckFollows(true);
    check(t.branch[2]->checkState() == Check::Unchecked, "and made from the children again");

    t.grid->nodeCheckChanged.connect([&](TreeGrid::Node*, bool) { s.holder->removeChild(t.grid); });
    s.h.key(Key::Space);
    check(s.holder->children().size() == 0u, "a handler may delete the grid");
    s.h.frames(2);
}

void testTreeChecksRandom()
{
    printf("TreeGrid: random checks against a plain count\n");
    Scene s;
    TreeGrid* g = s.put<TreeGrid>(300.0f, 300.0f);
    g->addColumn("Name", 280.0f);
    g->setShowCheckboxes(true);
    Rng rng(7u);
    ct::Vector<TreeGrid::Node*> all;
    all.push_back(g->addRoot(cell("root")));
    struct Truth
    {
        static Check of(const TreeGrid::Node* n)
        {
            if (n->children.empty()) return n->checkState();
            bool some = false, whole = true;
            for (const TreeGrid::Node* c: n->children)
            {
                const Check k = of(c);
                some = some || k != Check::Unchecked;
                whole = whole && k == Check::Checked;
            }
            return whole ? Check::Checked : some ? Check::Partial : Check::Unchecked;
        }
    };
    bool right = true;
    for (int step = 0; step < 3000; ++step)
    {
        TreeGrid::Node* n = all[static_cast<size_t>(rng.below(static_cast<int>(all.size())))];
        if (all.size() < 200u && rng.chance(30))
        {
            const Check above = n->checkState();
            const bool first = n->children.empty();
            all.push_back(n->addChild(cell("node")));
            if (first && above != Check::Partial) right = right && n->checkState() == above;
        }
        else
            n->setChecked(rng.chance(50));
        if (rng.chance(20)) all[static_cast<size_t>(rng.below(static_cast<int>(all.size())))]->checkState();
        if (step % 7 == 0)
            for (const TreeGrid::Node* k: all) right = right && k->checkState() == Truth::of(k);
    }
    check(right, "every state is that of the children");
}

// ── Button, drop handlers ────────────────────────────────────────────────────

void testCheckableButton()
{
    printf("Button: one that stays down\n");
    Scene s;
    Button* b = s.put<Button>(80.0f, 24.0f);
    int told = 0, clicks = 0;
    bool on = false;
    b->toggled.connect([&](bool now) { ++told; on = now; check(clicks < told, "toggled comes before clicked"); });
    b->clicked.connect([&] { ++clicks; });
    b->setChecked(true);
    s.h.clickWidget(b);
    check(!b->isChecked() && told == 0 && clicks == 1, "a plain button does not");
    clicks = 0;
    b->setCheckable(true);
    s.h.clickWidget(b);
    check(b->isChecked() && on && told == 1 && clicks == 1, "a click turns it on");
    s.h.key(Key::Space);
    check(!b->isChecked() && !on && told == 2 && clicks == 2, "a key turns it off");
    s.h.moveTo(110.0f, 110.0f);
    s.h.down();
    s.h.moveTo(400.0f, 400.0f);
    s.h.up();
    s.h.click(110.0f, 110.0f, 1);
    check(!b->isChecked() && told == 2, "let go outside, or another button: nothing");
    b->setChecked(true);
    check(b->isChecked() && told == 2, "the application's change is not told");
    b->setEnabled(false);
    s.h.clickWidget(b);
    check(b->isChecked(), "disabled it stays");
    b->setEnabled(true);
    b->toggled.connect([&](bool) { s.holder->removeChild(b); });
    s.h.clickWidget(b);
    check(clicks == 2 && s.holder->children().size() == 0u, "a handler may delete it");
}

class Source : public Widget
{
public:
    bool isDragSource() const override
    {
        return true;
    }
    DragPayload onDragBegin() override
    {
        DragPayload p;
        p.type = "thing";
        return p;
    }
};

void testDropHandler()
{
    printf("Widget: drops without a subclass\n");
    Scene s;
    Source* from = s.put<Source>(50.0f, 50.0f);
    Label* to = s.holder->createChild<Label>("target");
    to->setRect(Rect(300.0f, 100.0f, 80.0f, 80.0f));
    s.h.relayout();
    const auto dragIt = [&] {
        s.h.moveTo(120.0f, 120.0f);
        s.h.down();
        s.h.moveTo(200.0f, 120.0f);
        s.h.moveTo(320.0f, 130.0f);
        s.h.up();
    };
    int got = 0, asked = 0;
    dragIt();
    to->setDropHandler([&](const DragPayload& p) { ++asked; return p.type == "thing"; },
            [&](const DragPayload& p) { ++got; check(p.dropX == 320.0f && p.type == "thing", "with what and where"); });
    dragIt();
    check(got == 1 && asked == 1, "it is asked and it gets it");
    to->setDropHandler([&](const DragPayload&) { ++asked; return false; }, [&](const DragPayload&) { ++got; });
    dragIt();
    check(got == 1 && asked == 2, "what it does not want it does not get");
    to->setDropHandler(nullptr, nullptr);
    dragIt();
    check(got == 1 && asked == 2, "none after it is taken away");
    to->setDropHandler([&](const DragPayload&) { return true; }, [&](const DragPayload&) { ++got; to->setDropHandler(nullptr, nullptr); ++got; });
    dragIt();
    check(got == 3, "it may take itself away");
    to->setDropHandler([&](const DragPayload&) { return true; }, [&](const DragPayload&) { ++got; s.holder->removeChild(to); ++got; });
    dragIt();
    check(got == 5 && s.holder->children().size() == 1u, "or delete its widget");
    s.h.frames(2);
    check(from->isVisible(), "the source is still there");
}

} // namespace

int main(int argc, char** argv)
{
    const char* only = argc > 1 ? argv[1] : nullptr;
    setvbuf(stdout, nullptr, _IOLBF, 0);
#define RUN(fn) \
    if (!only || strcmp(only, #fn) == 0) fn()
    RUN(testRangeDrag);
    RUN(testRangeSameValue);
    RUN(testRangeSetters);
    RUN(testRangePrecise);
    RUN(testRangeDeletedByHandler);
    RUN(testShortcutEdit);
    RUN(testBusy);
    RUN(testScore);
    RUN(testPalette);
    RUN(testPaletteLong);
    RUN(testPaletteLifetimes);
    RUN(testWorkspace);
    RUN(testTiles);
    RUN(testSprites);
    RUN(testSpriteData);
    RUN(testTreeChecks);
    RUN(testTreeChecksRandom);
    RUN(testCheckableButton);
    RUN(testDropHandler);
    shutdown();
    if (failures()) printf("%d checks failed\n", failures());
    else
        printf("ok\n");
    return failures() ? 1 : 0;
}
