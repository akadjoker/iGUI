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

#include "LeakRounds.hpp"

#include <igui/widgets/Widgets.hpp>
#include <igui/widgets/AppWidgets.hpp>
#include <igui/widgets/CodeEditor.hpp>
#include <igui/widgets/PlotChart.hpp>
#include <igui/widgets/SymbolOutline.hpp>
#include <igui/widgets/ToolBar.hpp>

#include <stdlib.h>

using namespace rh;

namespace
{

enum Kind
{
    InHolder,
    AsFloat,
    AsPopup,
    AsDialog
};

struct Spec
{
    const char* name;
    Widget* (*make)(Widget* parent);
    void (*fill)(Widget*);
    Kind kind;
};

#define CHILD(T, ...) {#T, [](Widget* p) -> Widget* { return p->createChild<T>(__VA_ARGS__); }, nullptr, InHolder}
#define CHILDF(T, fill, ...) {#T, [](Widget* p) -> Widget* { return p->createChild<T>(__VA_ARGS__); }, fill, InHolder}
#define FLOAT(T, ...) {#T, [](Widget*) -> Widget* { return WidgetApp::instance().addFloat<T>(__VA_ARGS__); }, nullptr, AsFloat}
#define POPUP(T, fill, ...) {#T, [](Widget*) -> Widget* { return new T(__VA_ARGS__); }, fill, AsPopup}
#define DIALOG(T, ...) {#T, [](Widget*) -> Widget* { return new T(__VA_ARGS__); }, nullptr, AsDialog}

Widget* plain(Widget* p)
{
    return p->createChild<Panel>();
}

String numbered(const char* prefix, int n)
{
    char buf[32];
    snprintf(buf, sizeof buf, "%d", n);
    return String(prefix) + buf;
}

void fillMenu(Widget* w)
{
    Menu* m = static_cast<Menu*>(w);
    m->addAction("one");
    m->addCheckable("two", true);
    m->addSeparator();
    Menu* sub = m->addSubmenu("sub");
    sub->addAction("inner");
    m->addAction("three", []() {});
}

void fillMenuBar(Widget* w)
{
    MenuBar* b = static_cast<MenuBar*>(w);
    for (int i = 0; i < 3; ++i)
    {
        Menu* m = b->addMenu(i == 0 ? "File" : i == 1 ? "Edit" : "View");
        m->addAction("a");
        m->addAction("b");
        m->addSubmenu("more")->addAction("c");
    }
}

void fillPopupPanel(Widget* w)
{
    w->createChild<Label>("in a popup");
    w->createChild<Button>("button");
}

void fillCombo(Widget* w)
{
    ComboBox* c = static_cast<ComboBox*>(w);
    c->addItem("one");
    c->addItem("two");
    c->addItem("three");
}

void fillListBox(Widget* w)
{
    ListBox* l = static_cast<ListBox*>(w);
    for (int i = 0; i < 30; ++i) l->addItem(numbered("item ", i));
}

void fillListWidget(Widget* w)
{
    ListWidget* l = static_cast<ListWidget*>(w);
    for (int i = 0; i < 30; ++i) l->addRow<Label>(numbered("row ", i));
}

const Spec kSpecs[] = {
    CHILD(Panel),
    CHILD(Label, "a label"),
    CHILD(LinkLabel, "a link", "https://example.com"),
    CHILD(Button, "button"),
    CHILD(CheckBox, "check"),
    CHILD(RadioButton, "radio"),
    CHILD(Switch, "switch"),
    CHILD(IconButton),
    CHILD(ImageButton),
    CHILD(ImageView),
    CHILD(SplitButton, "split"),
    CHILD(Line),
    CHILD(Spacer, 12.0f),
    CHILD(ProgressBar),
    CHILD(Slider),
    CHILD(SpinBox),
    CHILD(SpinSlider),
    CHILD(ScrollBar),
    CHILD(ScrollView),
    CHILD(TextInput, "text"),
    CHILD(TextEdit, "line one\nline two\nline three"),
    CHILD(SearchBar),
    CHILD(RichText),
    CHILDF(ComboBox, fillCombo),
    CHILDF(ListBox, fillListBox),
    CHILDF(ListWidget, fillListWidget),
    CHILD(TreeView),
    CHILD(TreeGrid),
    CHILD(DataGrid),
    CHILD(PropertyGrid),
    CHILD(Outliner),
    CHILD(ThumbnailGrid),
    CHILD(AssetBrowser),
    CHILD(Breadcrumbs),
    CHILD(Collapsible, "collapsible"),
    CHILD(Carousel),
    CHILD(PageView),
    CHILD(TabLayout),
    CHILD(StackLayout),
    CHILD(AnchorLayout),
    CHILD(BorderLayout),
    CHILD(BoxLayout, LayoutDir::Vertical),
    CHILD(FlowLayout),
    CHILD(FormLayout),
    CHILD(GridLayout),
    CHILD(Splitter),
    CHILD(DockPanel),
    CHILD(SideTabBar),
    CHILD(SlidePanel),
    CHILD(StatusBar),
    CHILD(ToolBar),
    CHILD(Toolbar),
    CHILD(Overlay),
    CHILD(Canvas),
    CHILD(NativeView),
    CHILD(VideoCanvas),
    CHILD(Viewport3D),
    CHILD(Chart),
    CHILD(PlotChart),
    CHILD(PlotWidget),
    CHILD(HistogramWidget),
    CHILD(WaveformView),
    CHILD(SpectrumAnalyzer),
    CHILD(VUMeter),
    CHILD(Knob),
    CHILD(LinearKnob),
    CHILD(Fader),
    CHILD(ADSRWidget),
    CHILD(PianoRoll),
    CHILD(CurveEditor),
    CHILD(GradientEditor),
    CHILD(ColorButton),
    CHILD(ColorPicker),
    CHILD(DatePicker),
    CHILD(TimePicker),
    CHILD(Timeline),
    CHILD(NodeEditor),
    CHILD(StateMachineEditor),
    CHILD(Gizmo2D),
    CHILD(Gizmo3D),
    CHILD(CodeEditor),
    CHILD(SymbolOutline),
    CHILD(ConsoleWidget),
    CHILD(RadialGauge),
    CHILD(PowerBar),
    CHILD(BatteryGauge),
    CHILD(DigitalSpeed),
    CHILD(DriveMode),
    CHILD(InfoTile, "i", "42", "km"),
    CHILDF(MenuBar, fillMenuBar),
    POPUP(Menu, fillMenu),
    POPUP(PopupPanel, fillPopupPanel),
    FLOAT(FloatWindow, "window"),
    FLOAT(FileDialog, "files"),
    DIALOG(Dialog, "title", "a message that is long enough to be wrapped over more than one line of the dialog"),
    DIALOG(AlertDialog, "alert", "message"),
    DIALOG(ConfirmDialog, "confirm", "message"),
    DIALOG(ChoiceDialog, "choice", "message"),
    DIALOG(InputBox, "input", "prompt"),
    DIALOG(MessageBox, "box", "message"),
};
constexpr int kSpecCount = static_cast<int>(sizeof kSpecs / sizeof kSpecs[0]);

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
    Widget* w = s.make(holder);
    Subject t{h, w, app.deletions()};
    if (s.kind == InHolder)
    {
        static const float sizes[4][2] = {{320.0f, 220.0f}, {1.0f, 1.0f}, {0.0f, 0.0f}, {900.0f, 600.0f}};
        const int k = round % 11 == 1 ? 1 : round % 11 == 2 ? 2 : round % 11 == 3 ? 3 : 0;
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

} // namespace

int main(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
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
