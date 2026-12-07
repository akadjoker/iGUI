// G3, section 2: the lifetimes that leak or crash in real programs, each one run many times with the heap counted (tests/LeakRounds.hpp)
// and, under a sanitizer, with LeakSanitizer and the use-after-free checks: a widget deleted from its own signal (a button that closes
// the popup, the dialog, the window or the stage it is in), widgets moved or removed while hovered, pressed or dragged, a window closed
// during a drag or with a popup open, a stage switched or removed in mid-transition and mid-animation, closures of signals that go
// away in every order, a model that changes or goes away while a view edits a cell. The last case leaves animations, a tooltip, a
// float window and every kind of popup alive and shuts the application down: what it leaves behind is reported at exit by the leak
// checker, not by a number here. No standard library: ct and C only.
//
//   igui_g3_lifetimes_tests [rounds] [--only=TEXT]

#include "LeakRounds.hpp"
#include "ScratchDir.hpp"

#include <igui/widgets/Widgets.hpp>
#include <igui/widgets/TextInputWidgets.hpp>
#include <igui/widgets/ToolBar.hpp>

#include <stdlib.h>

using namespace rh;

namespace
{

const char* gOnly = nullptr;
int gRounds = 300;

bool wanted(const char* name)
{
    return !gOnly || strstr(name, gOnly) != nullptr;
}

void clickAt(Harness& h, const Widget* w)
{
    h.clickWidget(w);
}

// ---- a widget that deletes what holds it, from its own signal ----

void testButtonClosesItsPopup()
{
    Harness h;
    Widget* holder = h.root()->createChild<Widget>();
    int clicks = 0, rounds = 0;
    leakRounds("a button closes the popup it is in", gRounds, [&](int)
    {
        ++rounds;
        auto* popup = new PopupPanel();
        popup->setRect(Rect(100.0f, 100.0f, 220.0f, 120.0f));
        auto* b = popup->createChild<Button>("close");
        b->setRect(Rect(10.0f, 10.0f, 100.0f, 30.0f));
        b->clicked.connect([&] { ++clicks; h.app.closePopup(); });
        h.app.showPopup(popup, holder, true);
        h.relayout();
        clickAt(h, b);
        h.frames(2);
        check(h.app.popup() == nullptr, "the popup is gone after the click");
    });
    check(clicks == rounds, "the button was clicked in every round");
}

void testDialogClosesItself()
{
    Harness h;
    int actions = 0, rounds = 0;
    leakRounds("a dialog button closes the dialog", gRounds, [&](int)
    {
        ++rounds;
        auto* dlg = new Dialog("title", "message");
        dlg->addButton("OK", Dialog::Role::Accept, [&actions, dlg] { ++actions; dlg->close(); });
        dlg->show();
        h.relayout();
        h.frame();
        const Rect b = dlg->btnRect_(0);
        h.click(b.x + b.w * 0.5f, b.y + b.h * 0.5f);
        h.frames(2);
        if (h.app.popup()) h.app.closePopup();
        h.frames(2);
    });
    check(actions == rounds, "the dialog button ran in every round");
}

void testButtonClosesItsFloat()
{
    Harness h;
    int clicks = 0, rounds = 0;
    leakRounds("a button closes the float window it is in", gRounds, [&](int)
    {
        ++rounds;
        auto* fw = h.app.addFloat<FloatWindow>("window");
        fw->setFloatPos(200.0f, 150.0f);
        fw->setFloatSize(300.0f, 200.0f);
        auto* b = fw->setContent<Button>("close");
        b->clicked.connect([&] { ++clicks; h.app.removeFloat(fw); });
        h.relayout();
        h.clickWidget(b);
        h.frames(2);
        check(h.app.floats().empty(), "the window is gone after the click");
    });
    check(clicks == rounds, "the button was clicked in every round");
}

void testButtonRemovesItsPanelAndStage()
{
    Harness h;
    int clicks = 0, rounds = 0;
    leakRounds("a button removes its panel, then the stage it is on", gRounds, [&](int round)
    {
        ++rounds;
        String name = String("s") + (round % 2 ? "a" : "b");
        Widget* stage = h.app.addStage(name);
        auto* panel = stage->createChild<Panel>();
        panel->setRect(Rect(50.0f, 50.0f, 300.0f, 200.0f));
        auto* b = panel->createChild<Button>("remove");
        b->setRect(Rect(10.0f, 10.0f, 120.0f, 30.0f));
        const bool wholeStage = round % 3 == 0;
        b->clicked.connect([&, stage, panel, name, wholeStage]
        {
            ++clicks;
            if (wholeStage)
            {
                h.app.setStage("harness", TransitionType::None);
                h.app.removeStage(name);
            }
            else
                stage->removeChild(panel);
        });
        h.app.setStage(name, TransitionType::None);
        h.relayout();
        h.clickWidget(b);
        h.frames(2);
        h.app.setStage("harness", TransitionType::None);
        h.app.removeStage(name);
        h.frames(2);
    });
    check(clicks == rounds, "the button was clicked in every round");
}

void testTextInputDeletesItself()
{
    Harness h;
    int events = 0;
    leakRounds("a text field deletes itself while it is typed in", gRounds, [&](int round)
    {
        Widget* holder = h.root()->createChild<Widget>();
        holder->setRect(Rect(0.0f, 0.0f, 400.0f, 300.0f));
        auto* t = holder->createChild<TextInput>("abc");
        t->setRect(Rect(10.0f, 10.0f, 200.0f, 28.0f));
        auto kill = [&, holder, t] { ++events; holder->removeChild(t); };
        if (round % 2) t->textChanged.connect([kill](const String&) { kill(); });
        else
            t->submitted.connect([kill](const String&) { kill(); });
        h.relayout();
        h.clickWidget(t);
        h.type("x");
        h.key(Key::Return);
        h.frames(2);
        h.root()->removeChild(holder);
        h.frame();
    });
    check(events > 0, "the handler ran");
}

// ---- moved, removed while hovered, pressed, dragged ----

void testMoveAndRemoveWhileDragged()
{
    Harness h;
    leakRounds("slider moved among its siblings, then its parent removed, mid-drag", gRounds, [&](int round)
    {
        Widget* box = h.root()->createChild<BoxLayout>(LayoutDir::Vertical);
        box->setRect(Rect(20.0f, 20.0f, 400.0f, 300.0f));
        Slider* a = box->createChild<Slider>();
        box->createChild<Slider>();
        box->createChild<Button>("b");
        h.relayout();
        float x, y;
        Harness::centre(a, x, y);
        h.moveTo(x, y);
        h.down();
        h.moveTo(x + 30.0f, y);
        box->moveChild(a, 2);
        h.relayout();
        h.moveTo(x + 60.0f, y + 40.0f);
        if (round % 2) box->moveChild(a, 0);
        h.moveTo(x + 5.0f, y + 5.0f);
        h.root()->removeChild(box);
        h.moveTo(x + 90.0f, y);
        h.up();
        h.frames(2);
    });
}

void testHoverThenRemove()
{
    Harness h;
    leakRounds("hovered and pressed widgets removed under the pointer", gRounds, [&](int round)
    {
        Widget* holder = h.root()->createChild<Widget>();
        holder->setRect(Rect(0.0f, 0.0f, 600.0f, 400.0f));
        auto* b = holder->createChild<Button>("x");
        b->setRect(Rect(100.0f, 100.0f, 120.0f, 40.0f));
        b->setTooltip("tip");
        h.relayout();
        h.moveTo(150.0f, 120.0f);
        if (round % 3 == 0) h.frames(45);
        if (round % 3 == 1) h.down();
        h.root()->removeChild(holder);
        h.frames(2);
        h.moveTo(150.0f, 121.0f);
        h.up();
        h.frames(2);
    });
}

void testFloatClosedDuringDragAndPopup()
{
    Harness h;
    leakRounds("a float window closed in a title drag, and with a combo popup open", gRounds, [&](int round)
    {
        auto* fw = h.app.addFloat<FloatWindow>("w");
        fw->setFloatPos(200.0f, 100.0f);
        fw->setFloatSize(320.0f, 240.0f);
        auto* combo = fw->setContent<ComboBox>();
        combo->addItem("one");
        combo->addItem("two");
        combo->addItem("three");
        h.relayout();
        if (round % 2 == 0)
        {
            h.moveTo(260.0f, 112.0f);
            h.down();
            h.moveTo(300.0f, 150.0f);
            h.app.removeFloat(fw);
            h.moveTo(340.0f, 190.0f);
            h.up();
        }
        else
        {
            h.clickWidget(combo);
            h.frame();
            h.app.removeFloat(fw);
            h.frames(2);
            h.moveTo(10.0f, 10.0f);
            h.click(10.0f, 10.0f);
        }
        h.frames(2);
        h.app.closePopup();
        h.frame();
    });
}

// ---- stages and animations ----

void testStageSwitchMidTransition()
{
    Harness h;
    int moved = 0;
    leakRounds("stages switched and removed in the middle of a transition and an animation", gRounds, [&](int round)
    {
        Widget* a = h.app.addStage("ta");
        a->createChild<Label>("a")->setRect(Rect(10.0f, 10.0f, 100.0f, 20.0f));
        Widget* b = h.app.addStage("tb");
        auto* bb = b->createChild<Button>("b");
        bb->setRect(Rect(10.0f, 10.0f, 100.0f, 20.0f));
        auto* anim = new Animation(0.0f, 1.0f, 0.5f, EaseType::OutCubic);
        anim->setTarget(bb);
        anim->onUpdate.connect([&moved](float) { ++moved; });
        Animator::instance().add(anim);
        anim->start();
        auto* looping = new Animation(0.0f, 1.0f, 0.2f, EaseType::Linear);
        looping->setLoopMode(Animation::LoopMode::PingPong);
        looping->setLoopCount(0);
        looping->setTarget(a);
        Animator::instance().add(looping);
        looping->start();
        h.app.setStage("ta", TransitionType::SlideLeft);
        h.frames(4);
        h.app.setStage("tb", static_cast<TransitionType>(1 + round % 14));
        h.frames(3);
        if (round % 3 == 0) h.app.removeStage("ta");
        h.frames(2);
        h.app.setStage("harness", TransitionType::ZoomOut);
        h.frames(2);
        h.app.removeStage("tb");
        h.frames(2);
        h.app.removeStage("ta");
        h.app.setStage("harness", TransitionType::None);
        h.frames(2);
        Animator::instance().cancelAll("");
    });
    check(moved > 0, "the animations ran");
}

// ---- signals ----

struct Tracker
{
    static int live;
    int id;
    explicit Tracker(int i) : id(i) { ++live; }
    Tracker(const Tracker& o) : id(o.id) { ++live; }
    ~Tracker() { --live; }
};
int Tracker::live = 0;

void testSignalClosures()
{
    printf("signal closures\n");
    {
        Signal<int> s;
        for (int i = 0; i < 10; ++i)
        {
            Tracker t(i);
            s.connect([t](int) { (void) t; });
        }
        check(Tracker::live == 10, "each closure owns one tracker");
        s.emit(1);
        check(Tracker::live == 10, "emitting keeps them");
    }
    check(Tracker::live == 0, "the closures go with the signal");

    {
        Signal<int> s;
        Signal<int>::SlotId ids[4];
        for (int i = 0; i < 4; ++i)
        {
            Tracker t(i);
            ids[i] = s.connect([t, &s, &ids, i](int) { if (i == 1) s.disconnect(ids[2]); });
        }
        s.emit(0);
        check(Tracker::live == 3, "a slot disconnected by another slot is freed after the emit");
        s.emit(0);
    }
    check(Tracker::live == 0, "no closure is left after disconnects in an emit");

    {
        Signal<int> s;
        for (int i = 0; i < 3; ++i)
        {
            Tracker t(i);
            s.connect([t, &s, i](int) { if (i == 1) s.disconnectAll(); });
        }
        s.emit(0);
        check(Tracker::live == 0, "disconnectAll inside an emit frees every closure after it");
    }
    check(Tracker::live == 0, "nothing left after disconnectAll in an emit");

    {
        Signal<int>* s = new Signal<int>;
        s->connect([s](int) { delete s; });
        Tracker t(3);
        s->connect([t](int) { (void) t; });
        s->emit(0);
    }
    check(Tracker::live == 0, "a signal that deletes itself in its own slot frees its closures");

    {
        Signal<int> a, b;
        {
            Tracker t(1);
            a.connect([t](int) { (void) t; });
            Tracker u(2);
            b.connect([u](int) { (void) u; });
        }
        b = static_cast<Signal<int>&&>(a);
        check(Tracker::live == 1, "move assignment frees the closures it replaces");
    }
    check(Tracker::live == 0, "no closure is left after a move assignment");

    {
        Signal<int> s;
        s.connect([&s](int)
        {
            Tracker t(9);
            s.connect([t](int) { (void) t; });
        });
        s.emit(0);
        s.emit(0);
        s.emit(0);
    }
    check(Tracker::live == 0, "slots connected inside an emit are freed");
}

// ---- models and cells being edited ----

void testModelChangesWhileEditing()
{
    Harness h(480, 320);
    leakRounds("a model changed under a cell being edited", gRounds / 2, [&](int round)
    {
        auto* model = new ListModel(2);
        for (int i = 0; i < 6; ++i)
        {
            char a[16], b[16];
            snprintf(a, sizeof a, "a%d", i);
            snprintf(b, sizeof b, "b%d", i);
            model->addRow({a, b});
        }
        auto* grid = h.root()->createChild<DataGrid>();
        grid->setRect(Rect(0.0f, 0.0f, 480.0f, 320.0f));
        grid->setModel(model);
        h.relayout();
        grid->setSelectedRow(2);
        h.key(Key::Return);
        h.type("edit");
        switch (round % 7)
        {
            case 0: model->removeRow(2); break;
            case 1: model->clear(); break;
            case 2: delete model; model = nullptr; break;
            case 3: grid->setModel(nullptr); break;
            case 4: model->sort(1, false); break;
            case 5: h.root()->removeChild(grid); grid = nullptr; model->removeRow(0); break;
            default: model->setData(model->index(2, 0), "changed under you"); break;
        }
        h.frames(2);
        if (grid)
        {
            h.key(Key::Return);
            h.type("more");
            h.key(Key::Escape);
            h.frames(2);
            h.root()->removeChild(grid);
        }
        delete model;
        h.frame();
    });
}

void testTreeModelChangesWhileEditing()
{
    Harness h(480, 320);
    leakRounds("tree rows changed under a cell being edited", gRounds / 2, [&](int round)
    {
        auto* grid = h.root()->createChild<TreeGrid>();
        grid->setRect(Rect(0.0f, 0.0f, 480.0f, 320.0f));
        grid->addColumn("a", 200.0f);
        grid->addColumn("b", 200.0f);
        auto* first = grid->addRoot({"first", "x"});
        first->addChild({"child", "y"});
        first->setExpanded(true);
        grid->addRoot({"second", "z"});
        h.relayout();
        h.click(60.0f, 40.0f);
        h.key(Key::Return);
        h.type("edit");
        switch (round % 4)
        {
            case 0: grid->clearAll(); break;
            case 1: grid->rebuild(); break;
            case 2: h.root()->removeChild(grid); grid = nullptr; break;
            default: first->setExpanded(false); break;
        }
        h.frames(2);
        if (grid) h.root()->removeChild(grid);
        h.frame();
    });

    leakRounds("a tree view with a model that changes and goes away", gRounds / 2, [&](int round)
    {
        auto* model = new TreeModel(1);
        auto* first = model->addRoot({"first"});
        first->addChild({"child"});
        auto* view = h.root()->createChild<TreeView>();
        view->setRect(Rect(0.0f, 0.0f, 480.0f, 320.0f));
        view->setModel(model);
        h.relayout();
        h.click(60.0f, 20.0f);
        switch (round % 4)
        {
            case 0: model->removeNode(first); break;
            case 1: model->clear(); break;
            case 2: delete model; model = nullptr; break;
            default: view->setModel(nullptr); break;
        }
        h.frames(2);
        h.root()->removeChild(view);
        delete model;
        h.frame();
    });
}

// ---- the end: everything alive at exit ----

void testEverythingOpenAtShutdown()
{
    printf("everything alive when the application shuts down\n");
    static Harness* keep = new Harness; // reachable from here for the leak checker, never destroyed: the program just ends
    Harness& h = *keep;
    Widget* holder = h.root()->createChild<Widget>();
    holder->setRect(Rect(0.0f, 0.0f, 1280.0f, 720.0f));
    for (int i = 0; i < 20; ++i)
    {
        auto* loop = new Animation(0.0f, 1.0f, 1.0f + i * 0.1f, EaseType::InOutQuad);
        loop->setLoopMode(Animation::LoopMode::Loop);
        loop->setLoopCount(0);
        Animator::instance().add(loop);
        loop->start();
    }
    auto* group = new AnimationGroup(AnimationGroup::Mode::Sequential);
    group->add(new Animation(0.0f, 1.0f, 5.0f, EaseType::Linear));
    group->add(new Animation(1.0f, 0.0f, 5.0f, EaseType::Linear));
    Animator::instance().add(group);
    group->start();
    auto* timer = new Animation(0.0f, 1.0f, 3600.0f, EaseType::Linear);
    Animator::instance().add(timer);
    timer->start();

    auto* b = holder->createChild<Button>("hover me");
    b->setRect(Rect(20.0f, 20.0f, 120.0f, 32.0f));
    b->setTooltip("a tooltip that is showing");
    auto* fw = h.app.addFloat<FloatWindow>("floating");
    fw->setFloatPos(400.0f, 100.0f);
    fw->setFloatSize(300.0f, 200.0f);
    fw->setContent<ComboBox>()->addItem("x");
    auto* fd = h.app.addFloat<FileDialog>("files");
    (void) fd;
    auto* menu = new Menu();
    menu->addAction("one");
    menu->addSubmenu("sub")->addAction("two");
    h.relayout();
    h.moveTo(60.0f, 36.0f);
    h.frames(60);
    h.app.showPopup(menu, holder, true);
    h.frames(2);
    auto* dlg = new Dialog("pending", "this dialog is open at exit");
    dlg->addButton("OK", Dialog::Role::Accept, nullptr);
    dlg->show();
    h.frames(3);
    h.app.requestFrameIn(5.0f);
    check(h.app.popup() != nullptr, "a popup is open");
    // no cleanup: the end of the program is the test
}

} // namespace

int main(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    ScratchDir scratch; // the file dialogs make folders under the random input
    for (int i = 1; i < argc; ++i)
    {
        if (strncmp(argv[i], "--only=", 7) == 0) gOnly = argv[i] + 7;
        else if (argv[i][0] >= '0' && argv[i][0] <= '9') gRounds = atoi(argv[i]);
    }
    if (wanted("popup")) testButtonClosesItsPopup();
    if (wanted("dialog")) testDialogClosesItself();
    if (wanted("float")) testButtonClosesItsFloat();
    if (wanted("panel")) testButtonRemovesItsPanelAndStage();
    if (wanted("textfield")) testTextInputDeletesItself();
    if (wanted("drag")) testMoveAndRemoveWhileDragged();
    if (wanted("hover")) testHoverThenRemove();
    if (wanted("floatdrag")) testFloatClosedDuringDragAndPopup();
    if (wanted("stage")) testStageSwitchMidTransition();
    if (wanted("signal")) testSignalClosures();
    if (wanted("model")) testModelChangesWhileEditing();
    if (wanted("tree")) testTreeModelChangesWhileEditing();
    const bool leftOpen = wanted("exit");
    if (leftOpen) testEverythingOpenAtShutdown();
    else
        shutdown();
    if (failures())
    {
        printf("%d FAILED\n", failures());
        return 1;
    }
    printf("lifetimes: all passed\n");
    return 0;
}
