// The table of widget classes of the G3 tests: how to make one of each class (every IG_WIDGET_CLASS), how to give it content, and where
// it lives (in a holder, as a float window, as a popup, as a dialog). Included by one file of a program (the functions are static).
// No standard library: ct and C only.
#pragma once

#include "RetainedHarness.hpp"

#include <igui/widgets/Widgets.hpp>
#include <igui/widgets/AppWidgets.hpp>
#include <igui/widgets/CodeEditor.hpp>
#include <igui/widgets/PlotChart.hpp>
#include <igui/widgets/SymbolOutline.hpp>
#include <igui/widgets/ToolBar.hpp>

namespace g3
{
namespace
{

using namespace rh;

enum Kind
{
    InHolder,
    AsFloat,
    AsPopup,
    AsDialog
};

static int gMetaProbe;

struct Spec
{
    const char* name;
    Widget* (*make)(Widget* parent);
    void (*fill)(Widget*);
    Kind kind;
    bool (*meta)(Widget*);
};

// The class macros of a widget (IG_WIDGET_CLASS): the name, the class pointer and the cast agree with what was made.
template<class T>
bool metaOf(Widget* w)
{
    T* t = widget_cast<T>(w);
    return t != nullptr && strcmp(T::typeNameStatic(), w->typeName()) == 0 && w->isClassPtr(T::classPtrStatic()) &&
           T::classPtrStatic() != nullptr && !w->isClassPtr(&gMetaProbe);
}

#define CHILD(T, ...) {#T, [](Widget* p) -> Widget* { return p->createChild<T>(__VA_ARGS__); }, nullptr, InHolder, &metaOf<T>}
#define CHILDF(T, fill, ...) {#T, [](Widget* p) -> Widget* { return p->createChild<T>(__VA_ARGS__); }, fill, InHolder, &metaOf<T>}
#define FLOAT(T, ...) {#T, [](Widget*) -> Widget* { return WidgetApp::instance().addFloat<T>(__VA_ARGS__); }, nullptr, AsFloat, &metaOf<T>}
#define POPUP(T, fill, ...) {#T, [](Widget*) -> Widget* { return new T(__VA_ARGS__); }, fill, AsPopup, &metaOf<T>}
#define DIALOG(T, ...) {#T, [](Widget*) -> Widget* { return new T(__VA_ARGS__); }, nullptr, AsDialog, &metaOf<T>}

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

void fillTimeline(Widget* w)
{
    Timeline* t = static_cast<Timeline*>(w);
    t->setTimeRange(0.0f, 20.0f);
    for (int i = 0; i < 4; ++i)
    {
        const int id = t->addTrack(numbered("track ", i));
        for (int k = 0; k < 5; ++k)
        {
            t->addKeyframe(id, 1.0f + k * 2.5f + i);
            t->addClip(id, 0.5f + k * 3.0f, 2.0f + k * 3.0f, numbered("clip ", k));
        }
    }
    t->setPlayhead(4.0f);
    t->setMarkedRange(2.0f, 9.0f);
    t->setBarRuler(120.0f);
}

void fillNodes(Widget* w)
{
    NodeEditor* e = static_cast<NodeEditor*>(w);
    int ids[4];
    for (int i = 0; i < 4; ++i)
    {
        ids[i] = e->addNode(numbered("node ", i), 30.0f + 160.0f * i, 40.0f + 30.0f * (i % 2));
        e->addPin(ids[i], "in", PinDir::Input, PinType::Float);
        e->addPin(ids[i], "out", PinDir::Output, PinType::Float);
    }
    e->addLink(ids[0], 1, ids[1], 0);
    e->addLink(ids[1], 1, ids[2], 0);
    e->addLink(ids[2], 1, ids[3], 0);
    e->setNodeError(ids[1], "an error");
}

void fillStates(Widget* w)
{
    StateMachineEditor* e = static_cast<StateMachineEditor*>(w);
    const int a = e->addState("idle", 40.0f, 40.0f);
    const int b = e->addState("run", 240.0f, 40.0f);
    const int c = e->addState("jump", 140.0f, 160.0f);
    e->addTransition(a, b);
    e->addTransition(b, c);
    e->addTransition(c, a);
    e->setView(10.0f, 10.0f, 1.2f);
}

void fillChart(Widget* w)
{
    static int n = 0;
    Chart* c = static_cast<Chart*>(w);
    c->setKind(static_cast<ChartKind>(n++ % 6));
    c->setTitle("a chart");
    ct::Vector<String> cats;
    ct::Vector<float> a, b, xs;
    for (int i = 0; i < 12; ++i)
    {
        cats.push_back(numbered("c", i));
        a.push_back(static_cast<float>(i * i % 17));
        b.push_back(static_cast<float>(30 - i));
        xs.push_back(static_cast<float>(i) * 0.5f);
    }
    c->setCategories(cats);
    c->addSeries("first", a);
    c->addSeries("second", xs, b);
    c->setShowLegend(true);
    c->setShowValues(true);
}

void fillPlotWidget(Widget* w)
{
    PlotWidget* p = static_cast<PlotWidget*>(w);
    p->setTitle("plot");
    for (int s = 0; s < 3; ++s)
    {
        const int id = p->addSeries(numbered("series ", s), Color(200, 60 * s, 90, 255), static_cast<PlotType>(s));
        for (int i = 0; i < 80; ++i) p->addPoint(id, static_cast<float>((i * (s + 3)) % 23));
    }
}

void fillHistogram(Widget* w)
{
    HistogramWidget* h = static_cast<HistogramWidget*>(w);
    ct::Vector<float> v;
    for (int i = 0; i < 500; ++i) v.push_back(static_cast<float>((i * 37) % 101));
    h->setData(v);
    h->setShowMean(true);
}

void fillPlotChart(Widget* w)
{
    PlotChart* c = static_cast<PlotChart*>(w);
    for (int id = 1; id <= 3; ++id)
    {
        PlotSeriesInfo info;
        info.id = id;
        info.name = numbered("signal ", id);
        info.yAxis = id == 3 ? 1 : 0;
        c->setSeries(info);
        ct::Vector<double> x, y;
        for (int i = 0; i < 2000; ++i)
        {
            x.push_back(i * 0.01);
            y.push_back(static_cast<double>((i * (id + 5)) % 97));
        }
        c->setSeriesDataCopy(id, x.data(), y.data(), x.size());
    }
    c->setViewX(2.0, 12.0);
    c->setRangeTool(true);
    c->setMarker(1, 5.0, Color(255, 0, 0, 255), "mark");
}

void fillCurve(Widget* w)
{
    CurveEditor* c = static_cast<CurveEditor*>(w);
    const int id = c->addCurve("curve", Color(200, 120, 40, 255));
    for (int i = 0; i < 6; ++i) c->addKey(id, 0.15f * i, 0.5f + 0.4f * ((i % 2) ? 1.0f : -1.0f));
}

void fillGradient(Widget* w)
{
    GradientEditor* g = static_cast<GradientEditor*>(w);
    g->addStop(0.2f, Color(255, 0, 0, 255));
    g->addStop(0.6f, Color(0, 255, 0, 255));
    g->addStop(0.9f, Color(0, 0, 255, 255));
}

void fillPiano(Widget* w)
{
    PianoRoll* p = static_cast<PianoRoll*>(w);
    for (int i = 0; i < 40; ++i) p->addNote(48 + (i * 5) % 24, i * 0.5f, 0.5f, 0.8f);
}

void fillWave(Widget* w)
{
    WaveformView* v = static_cast<WaveformView*>(w);
    ct::Vector<float> d;
    for (int i = 0; i < 20000; ++i) d.push_back(static_cast<float>((i * 13) % 200 - 100) / 100.0f);
    v->setSamples(d.data(), static_cast<int>(d.size()), 2);
    v->setLoopRegion(0.1f, 0.2f);
    v->setPlayhead(0.15f);
}

void fillSpectrum(Widget* w)
{
    SpectrumAnalyzer* a = static_cast<SpectrumAnalyzer*>(w);
    a->setBinCount(64);
    float m[64];
    for (int i = 0; i < 64; ++i) m[i] = static_cast<float>((i * 7) % 64) / 64.0f;
    a->setMagnitudes(m, 64);
    a->setLogFrequency(true);
}

void fillVU(Widget* w)
{
    VUMeter* v = static_cast<VUMeter*>(w);
    v->setChannelCount(2);
    v->setLevel(0, 0.7f);
    v->setLevel(1, 1.2f);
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
    CHILDF(Chart, fillChart),
    CHILDF(PlotChart, fillPlotChart),
    CHILDF(PlotWidget, fillPlotWidget),
    CHILDF(HistogramWidget, fillHistogram),
    CHILDF(WaveformView, fillWave),
    CHILDF(SpectrumAnalyzer, fillSpectrum),
    CHILDF(VUMeter, fillVU),
    CHILD(Knob),
    CHILD(LinearKnob),
    CHILD(Fader),
    CHILD(ADSRWidget),
    CHILDF(PianoRoll, fillPiano),
    CHILDF(CurveEditor, fillCurve),
    CHILDF(GradientEditor, fillGradient),
    CHILD(ColorButton),
    CHILD(ColorPicker),
    CHILD(DatePicker),
    CHILD(TimePicker),
    CHILDF(Timeline, fillTimeline),
    CHILDF(NodeEditor, fillNodes),
    CHILDF(StateMachineEditor, fillStates),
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


} // namespace
} // namespace g3
