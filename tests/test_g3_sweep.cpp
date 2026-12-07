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

String numbered(const char* prefix, int n)
{
    char buf[32];
    snprintf(buf, sizeof buf, "%d", n);
    return String(prefix) + buf;
}

Widget* plain(Widget* p)
{
    return p->createChild<Panel>();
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


void fillKids(Widget* w)
{
    w->createChild<Button>("one");
    w->createChild<Label>("two");
    w->createChild<TextInput>("three");
    w->createChild<Slider>();
    w->createChild<CheckBox>("five");
}

void fillBorder(Widget* w)
{
    BorderLayout* b = static_cast<BorderLayout*>(w);
    b->setWidget(BorderRegion::Top, new Button("top"));
    b->setWidget(BorderRegion::Bottom, new Label("bottom"));
    b->setWidget(BorderRegion::Left, new Slider());
    b->setWidget(BorderRegion::Right, new CheckBox("right"));
    b->setWidget(BorderRegion::Center, new TextEdit("centre"));
}

void fillForm(Widget* w)
{
    FormLayout* f = static_cast<FormLayout*>(w);
    f->addRow<TextInput>("name", "x");
    f->addRow<Slider>("level");
    f->addRow<CheckBox>("flag", "on");
}

void fillTabs(Widget* w)
{
    TabLayout* t = static_cast<TabLayout*>(w);
    t->addTab<Label>("first", "page one");
    t->addTab<Button>("second", "page two");
    t->addTab<TextEdit>("third", "page three");
    t->setTabsClosable(true);
}

void fillPages(Widget* w)
{
    PageView* p = static_cast<PageView*>(w);
    p->addPage<Label>("p1");
    p->addPage<Button>("p2");
    p->addPage<Slider>();
    p->setPage(1);
}

void fillCarousel(Widget* w)
{
    Carousel* c = static_cast<Carousel*>(w);
    c->addPage<Label>("c1");
    c->addPage<Label>("c2");
    c->addPage<Button>("c3");
}

void fillCollapsible(Widget* w)
{
    Collapsible* c = static_cast<Collapsible*>(w);
    c->setTitle("a title");
    fillKids(c);
}

void fillScroll(Widget* w)
{
    ScrollView* v = static_cast<ScrollView*>(w);
    Panel* p = v->setContent<Panel>();
    p->setSize(600.0f, 1200.0f);
    for (int i = 0; i < 40; ++i) p->createChild<Label>(numbered("line ", i))->setRect(Rect(4.0f, 4.0f + 24.0f * i, 300.0f, 20.0f));
}

void fillSideTabs(Widget* w)
{
    SideTabBar* b = static_cast<SideTabBar*>(w);
    b->addPage<Label>(IconId::File, "files", "files");
    b->addPage<Label>(IconId::Search, "search", "search");
    b->addPage<Button>(IconId::Gear, "settings", "settings");
}

void fillDock(Widget* w)
{
    DockPanel* d = static_cast<DockPanel*>(w);
    d->addPanel<Label>("first", "one");
    d->addPanel<Button>("second", "two");
    d->addPanel<TextEdit>("third", "three");
    d->addPanel<Slider>("fourth");
}

void fillToolBar(Widget* w)
{
    ToolBar* t = static_cast<ToolBar*>(w);
    t->addButton(IconId::Plus, "add");
    t->addToggle(IconId::Eye, "view", true);
    t->addSeparator();
    t->addButton(IconId::Trash, "delete");
    t->addSpacer();
    t->addButton(IconId::Gear, "settings");
}

void fillSplitter(Widget* w)
{
    w->createChild<Panel>()->createChild<Label>("left");
    w->createChild<Panel>()->createChild<Label>("right");
    w->createChild<Panel>()->createChild<Label>("third");
}

void fillStatus(Widget* w)
{
    StatusBar* s = static_cast<StatusBar*>(w);
    s->setText("status text");
    fillKids(w);
}

void fillSlide(Widget* w)
{
    fillKids(w);
}

void fillTreeNodes(TreeNode* root, int depth)
{
    for (int i = 0; i < 4; ++i)
    {
        TreeNode* n = root->addChild(numbered("node ", i + depth * 10));
        if (depth < 3) fillTreeNodes(n, depth + 1);
    }
}

void fillTreeView(Widget* w)
{
    TreeView* t = static_cast<TreeView*>(w);
    for (int i = 0; i < 3; ++i)
    {
        TreeNode* r = t->addRoot(numbered("root ", i));
        fillTreeNodes(r, 1);
        r->setExpanded(true);
    }
}

void fillOutliner(Widget* w)
{
    Outliner* o = static_cast<Outliner*>(w);
    for (int i = 0; i < 3; ++i)
    {
        TreeNode* r = o->addRoot(numbered("object ", i));
        fillTreeNodes(r, 2);
        r->setExpanded(true);
    }
}

void fillTreeGrid(Widget* w)
{
    TreeGrid* g = static_cast<TreeGrid*>(w);
    g->addColumn("name", 160.0f);
    g->addColumn("value", 100.0f);
    for (int i = 0; i < 6; ++i)
    {
        TreeGrid::Node* n = g->addRoot({numbered("row ", i), "v"});
        for (int j = 0; j < 3; ++j) n->addChild({numbered("child ", j), "c"});
        n->setExpanded(i % 2 == 0);
    }
}

void fillDataGrid(Widget* w)
{
    DataGrid* g = static_cast<DataGrid*>(w);
    g->addColumn("id", 60.0f);
    g->addColumn("name", 140.0f);
    g->addColumn("long column with a long header", 120.0f);
    for (int i = 0; i < 60; ++i) g->addRow({numbered("", i), numbered("name ", 60 - i), "a cell with some text in it"});
}

void fillPropertyGrid(Widget* w)
{
    PropertyGrid* g = static_cast<PropertyGrid*>(w);
    g->addSection("general");
    g->addString("name", "value");
    g->addFloat("float", 0.5f, 0.0f, 1.0f);
    g->addInt("int", 5, 0, 10);
    g->addBool("bool", true);
    g->addColor("colour", Color(10, 200, 30, 255));
    ct::Vector<String> options;
    options.push_back("a");
    options.push_back("b");
    g->addCombo("combo", options, 1);
    g->addVec2("vec2", 1.0f, 2.0f, -10.0f, 10.0f);
    g->addVec3("vec3", 1.0f, 2.0f, 3.0f, -10.0f, 10.0f);
    g->addVec4("vec4", 1.0f, 2.0f, 3.0f, 4.0f, -10.0f, 10.0f);
    g->addSeparator();
    g->addButton("button", []() {});
    g->addRange("range", 0.2f, 0.8f, 0.0f, 1.0f);
}

void fillThumbs(Widget* w)
{
    ThumbnailGrid* g = static_cast<ThumbnailGrid*>(w);
    for (int i = 0; i < 40; ++i) g->addItem(numbered("thumb ", i), Color(static_cast<unsigned char>(i * 6), 90, 140, 255));
    g->setItemIcon(2, IconId::File);
}

void fillAssets(Widget* w)
{
    AssetBrowser* a = static_cast<AssetBrowser*>(w);
    a->setPath("Assets/Textures");
    for (int i = 0; i < 24; ++i)
    {
        AssetItem it;
        it.name = numbered("asset ", i);
        it.type = static_cast<AssetType>(i % 9);
        a->addItem(it);
    }
}

void fillConsole(Widget* w)
{
    ConsoleWidget* c = static_cast<ConsoleWidget*>(w);
    for (int i = 0; i < 60; ++i) c->log(static_cast<LogLevel>(i % 4), numbered("a console line that is long enough to wrap maybe ", i / 2));
    c->log(LogLevel::Info, "h\xC3\xA9llo \xF0\x9F\x98\x80");
    c->log(LogLevel::Warn, "");
}

void fillTextEdit(Widget* w)
{
    TextEdit* t = static_cast<TextEdit*>(w);
    String text;
    for (int i = 0; i < 80; ++i) text += numbered("a line of text that goes on and on and on ", i) + "\n";
    t->setText(text);
}

void fillCode(Widget* w)
{
    CodeEditor* c = static_cast<CodeEditor*>(w);
    c->setHighlighterForFile("main.cpp");
    String text = "#include <stdio.h>\n// comment\nstruct A { int x; };\nint main(int argc, char** argv)\n{\n    /* block */\n    for (int i = 0; i < 10; ++i)\n    {\n        printf(\"%d \\n\", i);\n    }\n    return 0;\n}\n";
    String all;
    for (int i = 0; i < 20; ++i) all += text;
    c->setText(all);
    c->setShowMinimap(true);
    c->setBreakpoint(3, true);
    c->foldAll();
    c->addCursor(5, 2);
    c->findNext("int");
}

void fillRichText(Widget* w)
{
    RichText* r = static_cast<RichText*>(w);
    r->setMarkdown("# heading\n\n**bold** *italic* `code` [a link](https://example.com) and a long paragraph that has to wrap over more than one "
                   "line of the widget so that wrapping runs\n\n- item one\n- item two\n\n```\ncode block\n```\n");
}

const Spec kSpecs[] = {
    CHILDF(Panel, fillKids),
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
    CHILDF(ScrollView, fillScroll),
    CHILD(TextInput, "text"),
    CHILDF(TextEdit, fillTextEdit, "line one\nline two\nline three"),
    CHILD(SearchBar),
    CHILDF(RichText, fillRichText),
    CHILDF(ComboBox, fillCombo),
    CHILDF(ListBox, fillListBox),
    CHILDF(ListWidget, fillListWidget),
    CHILDF(TreeView, fillTreeView),
    CHILDF(TreeGrid, fillTreeGrid),
    CHILDF(DataGrid, fillDataGrid),
    CHILDF(PropertyGrid, fillPropertyGrid),
    CHILDF(Outliner, fillOutliner),
    CHILDF(ThumbnailGrid, fillThumbs),
    CHILDF(AssetBrowser, fillAssets),
    CHILD(Breadcrumbs),
    CHILDF(Collapsible, fillCollapsible, "collapsible"),
    CHILDF(Carousel, fillCarousel),
    CHILDF(PageView, fillPages),
    CHILDF(TabLayout, fillTabs),
    CHILDF(StackLayout, fillKids),
    CHILDF(AnchorLayout, fillKids),
    CHILDF(BorderLayout, fillBorder),
    CHILDF(BoxLayout, fillKids, LayoutDir::Horizontal),
    CHILDF(FlowLayout, fillKids),
    CHILDF(FormLayout, fillForm),
    CHILDF(GridLayout, fillKids),
    CHILDF(Splitter, fillSplitter),
    CHILDF(DockPanel, fillDock),
    CHILDF(SideTabBar, fillSideTabs),
    CHILDF(SlidePanel, fillSlide),
    CHILDF(StatusBar, fillStatus),
    CHILDF(ToolBar, fillToolBar),
    CHILD(Toolbar),
    CHILDF(Overlay, fillKids),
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
    CHILDF(CodeEditor, fillCode),
    CHILD(SymbolOutline),
    CHILDF(ConsoleWidget, fillConsole),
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
    app.setThemePreset(Theme::presetName(round % Theme::kPresetCount));
    if (round % 13 == 5)
    {
        h.resize(0.0f, 0.0f);
        h.resize(-20.0f, 7.0f);
        h.resize(1280.0f, 720.0f);
    }
    Widget* w = s.make(holder);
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
