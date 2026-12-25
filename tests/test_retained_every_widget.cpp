// Every widget of the toolkit, one at a time, through the same checks. The other tests know one widget well; this one
// knows nothing about any of them, so a new widget only needs a line in kWidgets to get all of it:
//
//   hidden   with setVisible(false) it draws nothing
//   sizes    at sizes from nothing to larger than the window the geometry is finite and the draw data well formed
//   inside   at reasonable sizes nothing is painted outside the widget's own rectangle
//   hover    the pointer passing over the widget and leaving leaves the picture as it was
//   release  a drag cut short (the widget hidden, disabled, or the release outside it) is over: the pointer moving
//            afterwards with no button down changes nothing
//   disabled the mouse, the wheel and the keyboard change nothing in a disabled widget
//   saved    WidgetSerializer: what is loaded from its file draws the same picture and is saved as the same file, also after
//            random events; and a file with any of its values spoilt loads into a widget that still draws
//   random   random events; the frame stays sound and the same seed draws the same pictures
//
// igui_retained_every_widget_tests [--list] [--only=TEXT] [--check=NAME] [--seeds=N] [--steps=N]
// No standard library: ct and C only.

#include "RetainedHarness.hpp"

#include <igui/widgets/AppWidgets.hpp>
#include <igui/widgets/AssetBrowser.hpp>
#include <igui/widgets/AudioWidgets.hpp>
#include <igui/widgets/AutomotiveWidgets.hpp>
#include <igui/widgets/BasicWidgets.hpp>
#include <igui/widgets/BusyIndicator.hpp>
#include <igui/widgets/ChartWidget.hpp>
#include <igui/widgets/ChartWidgets.hpp>
#include <igui/widgets/CodeEditor.hpp>
#include <igui/widgets/ComboBox.hpp>
#include <igui/widgets/ConsoleWidget.hpp>
#include <igui/widgets/DataWidgets.hpp>
#include <igui/widgets/DockPanel.hpp>
#include <igui/widgets/GizmoWidgets.hpp>
#include <igui/widgets/ImageWorkspace.hpp>
#include <igui/widgets/InputWidgets.hpp>
#include <igui/widgets/LayoutWidgets.hpp>
#include <igui/widgets/MenuWidgets.hpp>
#include <igui/widgets/NodeEditor.hpp>
#include <igui/widgets/PlotChart.hpp>
#include <igui/widgets/RangeSlider.hpp>
#include <igui/widgets/ScrollWidgets.hpp>
#include <igui/widgets/ShortcutEdit.hpp>
#include <igui/widgets/SideTabBar.hpp>
#include <igui/widgets/TitleBar.hpp>
#include <igui/widgets/SpinSlider.hpp>
#include <igui/widgets/StateMachineEditor.hpp>
#include <igui/widgets/StudioWidgets.hpp>
#include <igui/widgets/TextInputWidgets.hpp>
#include <igui/widgets/ThumbnailGrid.hpp>
#include <igui/widgets/Timeline.hpp>
#include <igui/widgets/ToolBar.hpp>
#include <igui/widgets/TreePropertyColorWidgets.hpp>
#include <igui/widgets/ViewWidgets.hpp>
#include <igui/widgets/WidgetSerializer.hpp>

#include <stdlib.h>

using namespace rh;

namespace
{

// ── The widgets ──────────────────────────────────────────────────────────────

enum Flags
{
    Plain = 0,
    Overlaid = 1, // draws over its parent by design (a gizmo): `inside` does not apply
    Holds = 4,    // a layout: children too big for it stand out of it, `inside` does not apply
    Fed = 8,      // shows what the application feeds it (an image, rows, nodes): a file has how it looks, not that
    Animated = 2  // its picture changes by itself: `hover`, `release`, `disabled` and `random` compare nothing
};

struct Entry
{
    const char* name;
    Widget* (*make)(Widget* parent);
    int flags;
};

const char* const kNames[] = { "Alpha", "Música e vídeo", "a much longer label that has to be cut somewhere", "x", "Delta 4" };

ct::Vector<String> cells(const char* a, const char* b, const char* c)
{
    ct::Vector<String> v;
    v.push_back(a);
    v.push_back(b);
    v.push_back(c);
    return v;
}
ct::Vector<float> wave(int n)
{
    ct::Vector<float> v;
    for (int i = 0; i < n; ++i) v.push_back(sinf(static_cast<float>(i) * 0.4f));
    return v;
}
ct::Vector<String> names()
{
    ct::Vector<String> v;
    for (const char* n: kNames) v.push_back(n);
    return v;
}

#define W(Type, body) { #Type, [](Widget* p) -> Widget* { Type* w = p->createChild<Type>(); body; return w; }, Plain }
#define WF(Type, flags, body) { #Type, [](Widget* p) -> Widget* { Type* w = p->createChild<Type>(); body; return w; }, flags }
#define WN(Name, Type, body, ...) { Name, [](Widget* p) -> Widget* { Type* w = p->createChild<Type>(__VA_ARGS__); body; return w; }, Plain }

const Entry kWidgets[] = {
    W(Label, w->setText(kNames[2])),
    W(LinkLabel, w->setText(kNames[1])),
    W(Line, ),
    W(Button, w->setText(kNames[2])),
    W(ImageButton, w->setTexture(handle(9), 32, 32)),
    W(IconButton, ),
    W(Panel, w->createChild<Label>("in a panel")),
    W(CheckBox, w->setText(kNames[2])),
    W(RadioButton, w->setText(kNames[2])),
    W(Switch, w->setText(kNames[2])),
    W(Toolbar, w->createChild<Button>("a"); w->createChild<Button>("b")),
    W(Slider, ),
    WN("Slider vertical", Slider, w->setOrientation(LayoutDir::Vertical)),
    W(ProgressBar, w->setValue(0.4f)),
    W(SpinBox, w->setValue(12.0f)),
    W(SpinSlider, w->setValue(12.0)),
    W(DatePicker, w->setDate(2026, 2, 28)),
    W(TimePicker, w->setTime(23, 59, 58)),
    W(ComboBox, for (const char* n: kNames) w->addItem(n); w->setSelectedIndex(2)),
    W(TextInput, w->setText(kNames[2])),
    W(TextEdit, w->setText("one\ntwo\n\tthree with a longer line than the others, much longer\nMúsica\n")),
    W(CodeEditor, w->setText("int main()\n{\n    return 0; // done\n}\n")),
    W(ScrollBar, w->setContentSize(1000.0f); w->setViewSize(100.0f)),
    W(ScrollView, for (int i = 0; i < 20; ++i) w->createChild<Button>(kNames[i % 5])),
    W(ListBox, for (int i = 0; i < 40; ++i) w->addItem(kNames[i % 5])),
    W(Breadcrumbs, w->setPath(names())),
    W(SearchBar, w->setPlaceholder(kNames[2])),
    W(SplitButton, w->setText(kNames[2]); w->addAction("Other", nullptr)),
    WF(Outliner, Fed, TreeNode* r = w->addRoot("Scene"); for (const char* n: kNames) r->addChild(n)),
    W(RichText, w->setMarkdown("# Title\n\nSome **bold** text and a [link](x).\n\n- one\n- two\n\n```\ncode\n```\n")),
    WF(Viewport3D, Fed, w->setTexture(handle(9), 64, 64)),
    WF(AssetBrowser, Fed, for (const char* n: kNames) { AssetItem it; it.name = n; w->addItem(it); }),
    W(Knob, ),
    W(Fader, ),
    W(LinearKnob, ),
    W(ADSRWidget, ),
    WF(VUMeter, Animated, w->setChannelCount(2); w->setLevel(0, 0.7f)),
    WF(SpectrumAnalyzer, Animated, ct::Vector<float> m = wave(64); w->setMagnitudes(m.data(), 64)),
    WF(WaveformView, Fed, ct::Vector<float> s = wave(2000); w->setSamples(s.data(), 2000)),
    W(PianoRoll, for (int i = 0; i < 12; ++i) w->addNote(60 + i, static_cast<float>(i) * 0.5f, 0.5f)),
    W(StepSequencer, w->setRowName(0, kNames[2]); w->setStep(0, 0, 1.0f); w->setStep(2, 5, 0.4f); w->setPlayStep(5)),
    W(EqualizerCurve, w->addBand({ EqBand::Type::LowShelf, 120.0f, 6.0f, 0.7f, true }); w->addBand({ EqBand::Type::Peak, 2000.0f, -8.0f, 3.0f, true })),
    W(Spectrogram, for (int i = 0; i < 20; ++i) { ct::Vector<float> s = wave(64); w->pushColumn(s.data(), 64); }),
    W(BalanceWheel, w->setLabel(kNames[2]); w->setBalance(0.3f, 0.4f)),
    W(RadialGauge, w->setValue(80.0f)),
    W(PowerBar, w->setValue(80.0f)),
    WN("InfoTile", InfoTile, , "i", "21", "km"),
    W(DriveMode, w->addMode("ECO", Color(0, 200, 0, 255)); w->addMode("SPORT", Color(200, 0, 0, 255))),
    W(DigitalSpeed, w->setValue(88.0f)),
    W(BatteryGauge, w->setPercent(55.0f)),
    W(Chart, w->bars(names(), wave(5)); w->setTitle(kNames[2])),
    { "Chart pie", [](Widget* p) -> Widget* { Chart* w = p->createChild<Chart>(); ct::Vector<float> v; for (int i = 1; i < 6; ++i) v.push_back(static_cast<float>(i)); w->pie(names(), v); return w; }, Plain },
    W(PlotWidget, int s = w->addSeries("s", Color(255, 0, 0, 255)); w->setPoints(s, wave(60)); w->setTitle(kNames[2])),
    W(HistogramWidget, w->setData(wave(200))),
    W(GradientEditor, w->addStop(0.0f, Color(255, 0, 0, 255)); w->addStop(0.5f, Color(0, 255, 0, 255)); w->addStop(1.0f, Color(0, 0, 255, 255))),
    W(CurveEditor, int c = w->addCurve("c", Color(255, 0, 0, 255)); w->addKey(c, 0.2f, 0.0f); w->addKey(c, 1.0f, 1.5f); w->addKey(c, 1.8f, -0.5f); w->setDoubleClickEdit(true)),
    W(PlotChart, ),
    WF(ConsoleWidget, Fed, w->setShowTimestamp(false); for (int i = 0; i < 30; ++i) w->log(LogLevel::Info, kNames[i % 5])),
    WF(DataGrid, Fed, w->addColumn("A", 80.0f); w->addColumn("B", 120.0f); w->addColumn("C", 60.0f); for (int i = 0; i < 30; ++i) w->addRow(cells(kNames[i % 5], "2", "3"))),
    WF(TreeGrid, Fed, w->addColumn("A", 120.0f); w->addColumn("B", 80.0f); for (int i = 0; i < 6; ++i) { auto* n = w->addRoot(cells(kNames[i % 5], "1", "")); n->addChild(cells("child", "2", "")); }),
    { "TreeGridChecks", [](Widget* p) -> Widget* { TreeGrid* w = p->createChild<TreeGrid>(); w->setShowCheckboxes(true); w->addColumn("A", 160.0f); for (int i = 0; i < 6; ++i) { auto* n = w->addRoot(cells(kNames[i % 5], "1", "")); n->addChild(cells("child", "2", ""))->setChecked(i % 2 == 0); n->addChild(cells("other", "2", "")); } return w; }, Fed },
    { "CheckableButton", [](Widget* p) -> Widget* { Button* w = p->createChild<Button>(kNames[1]); w->setCheckable(true); return w; }, Plain },
    W(RangeSlider, w->setMarks({ { 0.2, 0.4, Color(255, 0, 0, 255) }, { 0.5, 0.5, Color(0, 255, 0, 255) } }); w->setValues(0.3, 0.6)),
    W(ShortcutEdit, w->setShortcut("Ctrl+Shift+S")),
    WF(BusyIndicator, Animated, ),
    WF(TilePalette, Fed, w->setTexture(handle(9), 128, 64); w->selectTile(3)),
    WF(SpriteSheetEditor, Fed, w->setTexture(handle(9), 128, 64); w->sliceGrid(32, 32); w->setCurrentFrame(2)),
    WF(TreeView, Fed, TreeNode* r = w->addRoot("root"); for (const char* n: kNames) r->addChild(n); r->setExpanded(true)),
    WF(PropertyGrid, Fed, w->addSection("Section"); w->addString("Name", kNames[2]); w->addFloat("Mass", 1.5f, 0.0f, 10.0f); w->addInt("Layer", 3, 0, 31); w->addBool("On", true); w->addColor("Tint", Color(200, 80, 80, 255)); w->addVec3("Position", 1.0f, 2.0f, 3.0f, -100.0f, 100.0f); w->addCombo("Mode", names(), 1); w->addButton("Apply")),
    W(ColorPicker, ),
    W(ColorButton, ),
    WF(ThumbnailGrid, Fed, for (int i = 0; i < 20; ++i) w->addItem(kNames[i % 5])),
    W(SideTabBar, w->addPage<Label>(IconId::Gear, "One", "first page"); w->addPage<Label>(IconId::Check, "Two", "second page")),
    W(TitleBar, w->setTitle(kNames[2]); w->leading()->createChild<Button>("File"); w->trailing()->createChild<Button>("Run")),
    W(DockPanel, w->addPanel<Label>("One", "first"); w->addPanel<Label>("Two", "second"); w->splitOff("Two", DockSide::Right)),
    WF(NodeEditor, Fed, int a = w->addNode("A", 20.0f, 20.0f); int b = w->addNode("B", 200.0f, 60.0f); int o = w->addPin(a, "out", PinDir::Output, PinType::Float); int i = w->addPin(b, "in", PinDir::Input, PinType::Float); w->addLink(a, o, b, i)),
    WF(StateMachineEditor, Fed, w->addState("Idle", 20.0f, 20.0f); w->addState("Walk", 160.0f, 80.0f); w->addTransition(0, 1); w->addTransition(1, 0)),
    WF(Timeline, Fed, w->addTrack("Video", TrackKind::Video); w->addTrack("Audio", TrackKind::Audio); w->addClip(0, 0.0f, 3.0f, "clip"); w->addClip(1, 1.0f, 4.0f, "clip"); w->addKeyframe(0, 5.0f); w->setTimeRange(0.0f, 10.0f)),
    W(ToolBar, w->addButton(IconId::Gear, "tip"); w->addToggle(IconId::Check, "tip"); w->addSeparator(); w->addButton(IconId::Cross, "tip")),
    W(MenuBar, w->addMenu("File")->addAction("Open"); w->addMenu("Edit")->addAction("Undo")),
    WF(GridLayout, Holds, for (int i = 0; i < 6; ++i) w->createChild<Button>(kNames[i % 5])),
    { "BoxLayout", [](Widget* p) -> Widget* { BoxLayout* w = p->createChild<BoxLayout>(LayoutDir::Vertical); for (int i = 0; i < 4; ++i) w->createChild<Button>(kNames[i % 5]); return w; }, Holds },
    W(Collapsible, w->setTitle(kNames[2]); w->createChild<Button>("inside")),
    W(StatusBar, w->setText(kNames[2])),
    W(StackLayout, w->createChild<Button>("a"); w->createChild<Button>("b")),
    WF(FormLayout, Holds, w->addRow<TextInput>("Name", "value"); w->addRow<CheckBox>(kNames[2], "on")),
    WF(FlowLayout, Holds, for (int i = 0; i < 8; ++i) w->createChild<Button>(kNames[i % 5])),
    WF(BorderLayout, Holds, w->set<Button>(BorderRegion::Top, "top"); w->set<Button>(BorderRegion::Left, "left"); w->set<Panel>(BorderRegion::Center); w->setRegionSize(BorderRegion::Left, 70.0f)),
    WF(AnchorLayout, Holds, AnchorRule r; r.left = 0.25f; r.bottom = 0.5f; r.rightOff = -9.0f; AnchorLayout::setAnchors(w->createChild<Button>("anchored"), r)),
    W(ListWidget, for (int i = 0; i < 12; ++i) w->addRow<Label>(kNames[i % 5]); w->setSelectedIndex(2)),
    { "TabLayout at the side", [](Widget* p) -> Widget* { TabLayout* w = p->createChild<TabLayout>(); w->setTabPosition(TabPosition::Left); w->setTabBarSize(80.0f); w->addTab<Label>("One", "first"); w->addTab<Label>("Two", "second"); w->setCurrentIndex(1); return w; }, Plain },
    { "Splitter upright", [](Widget* p) -> Widget* { Splitter* w = p->createChild<Splitter>(LayoutDir::Vertical); w->createChild<Button>("a"); w->createChild<Button>("b"); w->setRatio(0.3f); return w; }, Plain },
    { "ScrollBar lying", [](Widget* p) -> Widget* { ScrollBar* w = p->createChild<ScrollBar>(ScrollBarOrientation::Horizontal); w->setContentSize(1000.0f); w->setViewSize(100.0f); w->setValue(200.0f); return w; }, Plain },
    W(Splitter, w->createChild<Panel>(); w->createChild<Panel>()),
    W(TabLayout, w->addTab<Label>("One", "first"); w->addTab<Label>(kNames[2], "second"); w->addTab<Label>("Three", "third")),
    WF(Carousel, Animated, w->addPage<Label>("one"); w->addPage<Label>("two")),
    WF(PageView, Animated, w->addPage<Label>("one"); w->addPage<Label>("two")),
    WF(ImageView, Fed, w->setTexture(handle(9), 64, 64)),
    WF(VideoCanvas, Fed, w->setTexture(handle(9), 320, 180)),
    W(Canvas, ),
    WF(Gizmo2D, Overlaid, w->setPosition(120.0f, 90.0f)),
    WF(ViewCube, Animated, ),
};
constexpr int kWidgetCount = static_cast<int>(sizeof kWidgets / sizeof kWidgets[0]);

// ── One frame, checked ───────────────────────────────────────────────────────

const char* gOnly = nullptr;
const char* gCheck = nullptr;
int gSeeds = 2, gSteps = 150;

bool finite(float v)
{
    return v - v == 0.0f;
}

bool treeFinite(const Widget* w)
{
    const Rect& r = w->rect();
    if (!finite(r.x) || !finite(r.y) || !finite(r.w) || !finite(r.h)) return false;
    for (const Widget* c: w->children())
        if (!treeFinite(c)) return false;
    return true;
}

// nullptr when the frame is right, else what is wrong with it.
const char* unsound(const Widget* root)
{
    const DrawList& dl = GetDrawList();
    if (!treeFinite(root)) return "a rectangle is not finite";
    if (dl.vertices().size() > 200000) return "far too many vertices";
    for (size_t i = 0; i < dl.vertices().size(); ++i)
        if (!finite(dl.vertices()[i].x) || !finite(dl.vertices()[i].y)) return "a vertex is not finite";
    for (size_t i = 0; i < dl.indices().size(); ++i)
        if (dl.indices()[i] >= dl.vertices().size()) return "an index points past the vertices";
    for (size_t i = 0; i < dl.commands().size(); ++i)
        if (dl.commands()[i].indexOffset + dl.commands()[i].indexCount > dl.indices().size()) return "a command runs past the indices";
    return nullptr;
}

uint64_t picture()
{
    const DrawList& dl = GetDrawList();
    uint64_t hv = 1469598103934665603ull;
    auto mix = [&hv](const void* p, size_t n)
    {
        const unsigned char* b = static_cast<const unsigned char*>(p);
        for (size_t i = 0; i < n; ++i) hv = (hv ^ b[i]) * 1099511628211ull;
    };
    mix(dl.vertices().data(), dl.vertices().size() * sizeof(DrawVertex));
    mix(dl.indices().data(), dl.indices().size() * sizeof(uint32_t));
    return hv;
}

// Leaves its children where they are, and lets each lay out its own.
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
    explicit Scene(const Entry& e, float w = 320.0f, float hgt = 200.0f) : h(640.0f, 480.0f)
    {
        h.moveTo(630.0f, 470.0f);
        // (the stage stretches its children over the window: the widget is in a plain holder, which leaves it where it is)
        widget = e.make(h.root()->createChild<Holder>());
        widget->setRect(Rect(100.0f, 100.0f, w, hgt));
        settle();
        const Rect r = widget->absoluteRect();
        placed = r.x == 100.0f && r.y == 100.0f && r.w == w && r.h == hgt;
    }
    // Popups shut, the focus nowhere, the pointer in the corner, and the time an animation takes to end.
    void settle()
    {
        h.app.closePopup();
        h.app.setFocused(nullptr);
        h.moveTo(630.0f, 470.0f);
        h.app.requestLayout();
        h.io().deltaTime = 0.25f;
        h.frames(8);
        h.io().deltaTime = 1.0f / 60.0f;
        h.frame();
    }
    Harness h;
    Widget* widget;
    bool placed = false; // it is where the checks think it is
};

void report(const Entry& e, const char* what, const char* why)
{
    check(false, (String(e.name) + ": " + what + ": " + why).c_str());
}

// ── The checks ───────────────────────────────────────────────────────────────

void checkPlaced(const Entry& e)
{
    if (e.flags & Overlaid) return;
    Scene s(e);
    const Rect r = s.widget->absoluteRect();
    char why[96];
    snprintf(why, sizeof why, "it put itself at %g,%g %gx%g", static_cast<double>(r.x), static_cast<double>(r.y), static_cast<double>(r.w),
            static_cast<double>(r.h));
    if (!s.placed) report(e, "placed", why);
}

// A hidden widget draws nothing: not from its parent, nor when a container of the application paints it itself.
void checkHidden(const Entry& e)
{
    struct Painter : Holder
    {
        void paint(PaintContext& ctx) override
        {
            for (Widget* c: children()) c->paint(ctx);
        }
    };
    Harness h(640.0f, 480.0f);
    h.frames(3);
    const size_t bare = GetDrawList().vertices().size();
    for (int own = 0; own < 2; ++own)
    {
        Widget* holder = own ? h.root()->createChild<Painter>() : h.root()->createChild<Holder>();
        Widget* w = e.make(holder);
        w->setRect(Rect(100.0f, 100.0f, 320.0f, 200.0f));
        h.relayout();
        w->setVisible(false);
        h.frames(3);
        if (GetDrawList().vertices().size() != bare) report(e, "hidden", own ? "it draws when it is painted" : "it draws");
        h.root()->removeChild(holder);
    }
}

void checkSizes(const Entry& e)
{
    const float sizes[][2] = { { 0, 0 }, { 1, 1 }, { 3, 200 }, { 300, 3 }, { 10, 10 }, { 25, 18 }, { 60, 40 }, { 320, 200 }, { 5000, 4000 }, { -20, -5 } };
    Scene s(e);
    for (const auto& z: sizes)
    {
        s.widget->setRect(Rect(100.0f, 100.0f, z[0], z[1]));
        s.h.app.requestLayout();
        for (int pass = 0; pass < 2; ++pass)
        {
            // drawn, then drawn with the pointer on it and a click and a drag inside
            if (pass)
            {
                s.h.click(101.0f, 101.0f);
                s.h.moveTo(100.0f + z[0] * 0.5f, 100.0f + z[1] * 0.5f);
                s.h.down();
                s.h.moveTo(110.0f + z[0] * 0.5f, 105.0f + z[1] * 0.5f);
                s.h.up();
                s.h.wheel(1.0f);
            }
            s.h.frame();
            if (const char* why = unsound(s.h.root()))
            {
                char what[64];
                snprintf(what, sizeof what, "at %g x %g%s", static_cast<double>(z[0]), static_cast<double>(z[1]), pass ? " with the mouse" : "");
                report(e, what, why);
                return;
            }
        }
        s.h.app.closePopup();
    }
}

void checkInside(const Entry& e)
{
    if (e.flags & (Overlaid | Holds)) return;
    const float sizes[][2] = { { 320, 200 }, { 160, 80 }, { 80, 30 }, { 40, 20 } };
    for (const auto& z: sizes)
    {
        Scene s(e, z[0], z[1]);
        const Rect r = s.widget->absoluteRect();
        const DrawList& dl = GetDrawList();
        float over = 0.0f;
        Rect worst;
        for (size_t c = 0; c < dl.commands().size(); ++c)
        {
            const DrawCmd& cmd = dl.commands()[c];
            for (uint32_t i = 0; i + 2 < cmd.indexCount; i += 3)
            {
                float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
                bool ink = false;
                for (int k = 0; k < 3; ++k)
                {
                    const DrawVertex& v = dl.vertices()[dl.indices()[cmd.indexOffset + i + static_cast<uint32_t>(k)]];
                    x0 = minf(x0, v.x); y0 = minf(y0, v.y); x1 = maxf(x1, v.x); y1 = maxf(y1, v.y);
                    ink = ink || v.color.a != 0;
                }
                x0 = maxf(x0, cmd.clip.x); y0 = maxf(y0, cmd.clip.y);
                x1 = minf(x1, cmd.clip.x + cmd.clip.w); y1 = minf(y1, cmd.clip.y + cmd.clip.h);
                // (the stage paints its background over the whole window)
                if (!ink || x1 <= x0 || y1 <= y0 || (x1 - x0 > 600.0f && y1 - y0 > 440.0f)) continue;
                const float o = maxf(maxf(r.x - x0, r.y - y0), maxf(x1 - (r.x + r.w), y1 - (r.y + r.h)));
                if (o > over) { over = o; worst = Rect(x0 - r.x, y0 - r.y, x1 - x0, y1 - y0); }
            }
        }
        if (over > 4.0f) // (a border, a shadow line or the edge of a glyph)
        {
            char why[160];
            snprintf(why, sizeof why, "%g pixels outside, at %g,%g %gx%g", static_cast<double>(over), static_cast<double>(worst.x),
                    static_cast<double>(worst.y), static_cast<double>(worst.w), static_cast<double>(worst.h));
            char what[48];
            snprintf(what, sizeof what, "at %g x %g", static_cast<double>(z[0]), static_cast<double>(z[1]));
            report(e, what, why);
            return;
        }
    }
}

void checkHover(const Entry& e)
{
    if (e.flags & Animated) return;
    Scene s(e);
    const uint64_t before = picture();
    for (int y = 0; y <= 200; y += 25)
        for (int x = 0; x <= 320; x += 20) s.h.moveTo(100.0f + static_cast<float>(x), 100.0f + static_cast<float>(y));
    s.settle();
    if (picture() != before) report(e, "hover", "the pointer left and the picture is not what it was");
}

void checkRelease(const Entry& e)
{
    if (e.flags & Animated) return;
    static const char* const how[] = { "hidden", "disabled", "released outside" };
    const float at[][2] = { { 0.5f, 0.5f }, { 0.1f, 0.1f }, { 0.97f, 0.5f }, { 0.3f, 0.8f }, { 0.5f, 0.06f } };
    for (int mode = 0; mode < 3; ++mode)
        for (const auto& a: at)
        {
            Scene s(e);
            const float x = 100.0f + 320.0f * a[0], y = 100.0f + 200.0f * a[1];
            s.h.moveTo(x, y);
            s.h.down();
            s.h.moveTo(x + 6.0f, y + 6.0f);
            if (mode == 0) s.widget->setVisible(false);
            if (mode == 1) s.widget->setEnabled(false);
            s.h.frame();
            if (mode == 2) s.h.moveTo(20.0f, 20.0f);
            s.h.up();
            s.widget->setVisible(true);
            s.widget->setEnabled(true);
            s.settle();
            const uint64_t before = picture();
            s.h.moveTo(x, y);
            s.h.moveTo(x + 40.0f, y + 25.0f);
            s.h.moveTo(x - 30.0f, y - 20.0f);
            s.settle();
            if (picture() != before)
            {
                char what[96];
                snprintf(what, sizeof what, "a drag from %g,%g %s", static_cast<double>(a[0]), static_cast<double>(a[1]), how[mode]);
                report(e, what, "the pointer still drags with no button down");
                return;
            }
        }
}

void checkDisabled(const Entry& e)
{
    if (e.flags & Animated) return;
    Scene s(e);
    s.widget->setEnabled(false);
    s.settle();
    const uint64_t before = picture();
    for (int y = 10; y < 200; y += 30)
        for (int x = 10; x < 320; x += 30)
        {
            const float px = 100.0f + static_cast<float>(x), py = 100.0f + static_cast<float>(y);
            s.h.click(px, py);
            s.h.click(px, py);
            s.h.down();
            s.h.moveTo(px + 15.0f, py + 9.0f);
            s.h.up();
        }
    s.h.wheel(-2.0f);
    s.h.type("abc");
    const int keys[] = { Key::Down, Key::Right, Key::Space, Key::Return, Key::Delete };
    for (int k: keys) s.h.key(k);
    s.settle();
    if (picture() != before) report(e, "disabled", "events changed it");
}

uint64_t randomRun(const Entry& e, uint32_t seed, bool& ok)
{
    Scene s(e);
    Rng rng(seed);
    uint64_t hv = 0;
    static const int keys[] = { Key::Tab, Key::Return, Key::Escape, Key::Left, Key::Right, Key::Up, Key::Down, Key::Home, Key::End, Key::PageUp,
        Key::PageDown, Key::Backspace, Key::Delete, Key::Space, 'a', 'c', 'd', 'v', 'x', 'y', 'z', '+', '-' };
    for (int i = 0; i < gSteps && ok; ++i)
    {
        const float x = 100.0f + rng.range(-10.0f, 330.0f), y = 100.0f + rng.range(-10.0f, 210.0f);
        const int op = rng.below(20);
        const int button = rng.chance(75) ? 0 : rng.below(3);
        s.h.io().keyCtrl = rng.chance(10);
        s.h.io().keyShift = rng.chance(10);
        if (op < 6) s.h.click(x, y, button);
        else if (op < 8)
        {
            s.h.click(x, y, button);
            s.h.click(x, y, button);
        }
        else if (op < 13)
        {
            s.h.moveTo(x, y);
            s.h.down(button);
            for (int k = rng.below(5); k >= 0; --k)
            {
                s.h.moveTo(x + rng.range(-120.0f, 120.0f), y + rng.range(-90.0f, 90.0f));
                if (const char* why = unsound(s.h.root())) { ok = false; report(e, "random drag", why); return 0; }
            }
            s.h.up(button);
        }
        else if (op < 15)
        {
            s.h.moveTo(x, y);
            s.h.wheel(rng.range(-6.0f, 6.0f), rng.chance(20) ? rng.range(-3.0f, 3.0f) : 0.0f);
        }
        else if (op < 18) s.h.key(keys[rng.below(static_cast<int>(sizeof keys / sizeof keys[0]))], rng.chance(25), rng.chance(20), rng.chance(5));
        else if (op < 19)
            s.h.type(rng.chance(50) ? "12.5" : "açã\xF0\x9F\x8E\xB5");
        else
        {
            s.widget->setRect(Rect(100.0f, 100.0f, rng.range(0.0f, 500.0f), rng.range(0.0f, 400.0f)));
            s.h.app.requestLayout();
        }
        s.h.io().keyCtrl = s.h.io().keyShift = false;
        s.h.frame();
        if (const char* why = unsound(s.h.root()))
        {
            char what[48];
            snprintf(what, sizeof what, "random, seed %u step %d", seed, i);
            report(e, what, why);
            ok = false;
        }
        hv = hv * 31u + picture();
    }
    return hv;
}

void checkRandom(const Entry& e)
{
    for (int seed = 1; seed <= gSeeds; ++seed)
    {
        bool ok = true;
        const uint32_t s = static_cast<uint32_t>(seed) * 2654435761u;
        const uint64_t a = randomRun(e, s, ok);
        if (!ok) return;
        if (e.flags & Animated) continue; // (the clock goes on between two runs)
        const uint64_t b = randomRun(e, s, ok);
        if (a != b)
        {
            report(e, "random", "the same seed drew two different runs");
            return;
        }
    }
}

// The picture of what a file holds, in a window of its own; `again` is the file it is saved as.
uint64_t loadedPicture(const json& file, String& again, const char*& why, int frames = 8)
{
    Harness h(640.0f, 480.0f);
    h.moveTo(630.0f, 470.0f);
    Widget* w = WidgetSerializer::load(file, h.root()->createChild<Holder>());
    if (!w)
    {
        why = "it does not load";
        return 0;
    }
    w->setRect(Rect(100.0f, 100.0f, 320.0f, 200.0f));
    h.app.requestLayout();
    h.io().deltaTime = 0.25f;
    h.frames(frames);
    h.io().deltaTime = 1.0f / 60.0f;
    h.frame();
    why = unsound(h.root());
    const uint64_t drawn = picture();
    again = WidgetSerializer::save(w).dump(1);
    return drawn;
}

// Every value of the file, one at a time, turned into each of these.
void spoil(const Entry& e, json& whole, json& at, int depth)
{
    static const char* const kBad[] = { "null", "-7", "1e39", "\"x\"", "[]", "[1e39,\"x\",-3]", "{}", "true" };
    const auto each = [&](json& value)
    {
        const json good = value;
        for (const char* bad: kBad)
        {
            value = json::parse(bad);
            String again;
            const char* why = nullptr;
            loadedPicture(whole, again, why, 1);
            if (why) report(e, bad, why);
        }
        value = good;
        if (depth < 3) spoil(e, whole, value, depth + 1);
    };
    if (at.is_object())
    {
        ct::Vector<String> keys;
        for (const auto& m: at.members()) keys.push_back(m.key);
        for (const String& k: keys)
            if (k != "type") each(at[k]);
    }
    else if (at.is_array() && !at.empty())
        each(at[static_cast<size_t>(0)]);
}

void checkSaved(const Entry& e)
{
    json file;
    uint64_t drawn = 0;
    {
        Scene s(e);
        drawn = picture();
        file = WidgetSerializer::save(s.widget);
        if (WidgetSerializer::typeName(s.widget) != String(s.widget->typeName())) return report(e, "saved", "as another type");
    }
    String again;
    const char* why = nullptr;
    const json read = json::parse(file.dump(1));
    const uint64_t back = loadedPicture(read, again, why);
    if (why) return report(e, "saved", why);
    if (again != file.dump(1))
    {
        printf("--- saved\n%s\n--- and again\n%s\n", file.dump(1).c_str(), again.c_str());
        return report(e, "saved", "what was loaded is saved as another file");
    }
    if (!(e.flags & (Animated | Fed)) && back != drawn) report(e, "saved", "what was loaded draws another picture");

    json whole = file;
    spoil(e, whole, whole, 0);

    Scene s(e);
    Rng rng(77);
    for (int i = 0; i < 60; ++i)
    {
        const float x = 100.0f + rng.range(0.0f, 320.0f), y = 100.0f + rng.range(0.0f, 200.0f);
        s.h.moveTo(x, y);
        s.h.down();
        if (rng.chance(50)) s.h.moveTo(x + rng.range(-60.0f, 60.0f), y + rng.range(-40.0f, 40.0f));
        s.h.up();
        if (rng.chance(30)) s.h.wheel(rng.range(-3.0f, 3.0f));
        if (rng.chance(30)) s.h.type("7");
        s.h.frame();
    }
    s.settle();
    s.widget->setRect(Rect(100.0f, 100.0f, 320.0f, 200.0f));
    s.h.app.requestLayout();
    s.h.frame();
    const String after = WidgetSerializer::save(s.widget).dump(1);
    loadedPicture(json::parse(after), again, why);
    if (why) report(e, "saved after events", why);
    if (again != after)
    {
        printf("--- saved\n%s\n--- and again\n%s\n", after.c_str(), again.c_str());
        report(e, "saved after events", "what was loaded is saved as another file");
    }
}

// ── What an application adds to a file, and the files of before ──────────────

class Meter : public Panel
{
public:
    IG_WIDGET_CLASS(Meter, Panel);
    int level = 0;
};

void checkFiles()
{
    Widget root;
    Meter* m = root.createChild<Meter>();
    m->level = 7;
    m->setBgColor(Color(1, 2, 3, 255));
    m->createChild<Label>("inside");
    check(WidgetSerializer::typeName(m) == "Panel", "a type that is not registered is saved as the class it derives from");
    WidgetSerializer::registerType(
            "Meter",
            [](const json& j, Widget* parent) -> Widget*
            {
                Meter* w = parent->createChild<Meter>();
                w->level = static_cast<int>(j["level"].as_int());
                return w;
            },
            [](const Widget* w, json& j) { j["level"] = static_cast<const Meter*>(w)->level; });
    Widget to;
    const Meter* back = widget_cast<Meter>(WidgetSerializer::load(WidgetSerializer::save(m), &to));
    check(back && back->level == 7 && back->bgColor().b == 3 && back->children().size() == 1, "a registered one comes back with its own, the fields of its class and its children");

    // radio buttons without a group are one of those with the same parent: what a file loads can be chosen
    {
        Harness h(400.0f, 200.0f);
        const json radios = json::parse("{\"type\":\"BoxLayout\",\"children\":[{\"type\":\"RadioButton\",\"text\":\"one\",\"selected\":true},{\"type\":\"RadioButton\",\"text\":\"two\"}]}");
        Widget* column = WidgetSerializer::load(radios, h.root());
        h.relayout();
        h.frame();
        RadioButton* one = widget_cast<RadioButton>(column->children()[0]);
        RadioButton* two = widget_cast<RadioButton>(column->children()[1]);
        check(one->isSelected() && !two->isSelected(), "(the first is selected)");
        const Rect r = two->absoluteRect();
        h.click(r.x + 8.0f, r.y + r.h * 0.5f);
        check(two->isSelected() && !one->isSelected(), "a click selects the second and takes the first off");
    }

    // a view and a list had their own scroll bars in the file, tabs had no name
    const json old = json::parse("{\"type\":\"BoxLayout\",\"dir\":\"Horizontal\",\"children\":["
                                 "{\"type\":\"ScrollView\",\"children\":[{\"type\":\"ScrollBar\",\"value\":0.0},{\"type\":\"ScrollBar\",\"value\":0.0},{\"type\":\"Label\",\"text\":\"x\"}]},"
                                 "{\"type\":\"ListBox\",\"items\":[\"a\",\"b\"],\"selected\":1,\"children\":[{\"type\":\"ScrollBar\",\"value\":0.0}]},"
                                 "{\"type\":\"TabLayout\",\"children\":[{\"type\":\"Label\",\"text\":\"one\"},{\"type\":\"Label\",\"text\":\"two\"}]}]}");
    Widget* box = WidgetSerializer::load(old, &to);
    check(box && box->children().size() == 3, "(the old file loads)");
    if (!box || box->children().size() != 3) return;
    check(box->children()[0]->children().size() == 3, "an old view has its two bars and its label, not four bars");
    const ListBox* list = widget_cast<ListBox>(box->children()[1]);
    check(list && list->itemCount() == 2 && list->selectedIndex() == 1 && list->children().size() <= 1, "an old list has its items and one bar");
    const TabLayout* tabs = widget_cast<TabLayout>(box->children()[2]);
    check(tabs && tabs->tabCount() == 2, "the pages of old tabs are tabs");
}

struct Check
{
    const char* name;
    void (*run)(const Entry&);
};
const Check kChecks[] = { { "placed", checkPlaced }, { "hidden", checkHidden }, { "sizes", checkSizes }, { "inside", checkInside }, { "hover", checkHover }, { "release", checkRelease },
    { "disabled", checkDisabled }, { "random", checkRandom }, { "saved", checkSaved } };

} // namespace

int main(int argc, char** argv)
{
    bool list = false;
    int part = 0, parts = 1; // --part=1/4: every fourth widget, from the second
    for (int i = 1; i < argc; ++i)
    {
        if (strcmp(argv[i], "--list") == 0) list = true;
        else if (strncmp(argv[i], "--only=", 7) == 0) gOnly = argv[i] + 7;
        else if (strncmp(argv[i], "--check=", 8) == 0) gCheck = argv[i] + 8;
        else if (strncmp(argv[i], "--seeds=", 8) == 0) gSeeds = atoi(argv[i] + 8);
        else if (strncmp(argv[i], "--part=", 7) == 0) sscanf(argv[i] + 7, "%d/%d", &part, &parts);
        else if (strncmp(argv[i], "--steps=", 8) == 0) gSteps = atoi(argv[i] + 8);
    }
    setvbuf(stdout, nullptr, _IOLBF, 0); // (what ran before a crash is in the output)
    int ran = 0, at = 0;
    for (const Entry& e: kWidgets)
    {
        if (parts > 1 && at++ % parts != part) continue;
        if (gOnly && !strstr(e.name, gOnly)) continue;
        printf("%s\n", e.name);
        if (list) continue;
        for (const Check& c: kChecks)
            if (!gCheck || strcmp(gCheck, c.name) == 0) c.run(e);
        ++ran;
    }
    if (!list && !gOnly && part == 0 && (!gCheck || strcmp(gCheck, "saved") == 0)) checkFiles();
    if (!list) check(ran > 0, "a widget was tested");
    shutdown();
    printf("%d of %d widgets, %d checks failed\n", ran, kWidgetCount, failures());
    return failures() ? 1 : 0;
}
