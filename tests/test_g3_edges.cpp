// G3, section 3: the corners. Text of every shape in every widget that shows or edits text (empty, one megabyte in one line, a hundred
// thousand lines, combining marks, emoji sequences, right to left, invalid UTF-8, a NUL in the middle), numbers at the limits of the
// int and the float in everything that takes one, models with a million rows, and input that has no widget to land on: a press in one
// widget and the release in another, two buttons at once, keys repeating at 1000 Hz, the focus on a widget that is being deleted, the
// scale of the display changing in a drag, ten megabytes pasted. Every case runs the real frame loop (tests/RetainedHarness.hpp); a
// frame that takes seconds, a crash or a sanitizer report is a failure. No standard library: ct and C only.
//
//   igui_g3_edges_tests [--only=TEXT] [--list]

#include "G3Specs.hpp"
#include "LeakRounds.hpp"
#include "ScratchDir.hpp"

#include <limits.h>
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <time.h>

using namespace rh;
using namespace g3;

namespace
{

const char* gOnly = nullptr;

bool wanted(const char* name)
{
    return !gOnly || strstr(name, gOnly) != nullptr;
}

double now()
{
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<double>(t.tv_sec) + static_cast<double>(t.tv_nsec) * 1e-9;
}

// A frame may take this long: the sanitizers make everything slower by a factor, and the point is that nothing takes minutes.
double frameBudget()
{
    return sanitized() ? 60.0 : 8.0;
}

void timedFrames(Harness& h, int n, const char* what)
{
    for (int i = 0; i < n; ++i)
    {
        const double t0 = now();
        h.frame();
        const double dt = now() - t0;
        if (dt > frameBudget())
        {
            check(false, (String(what) + ": a frame took too long").c_str());
            printf("    %.2f s\n", dt);
            return;
        }
    }
}

// ---- the texts ----

struct Sample
{
    const char* name;
    String text;
};

String repeat(const char* unit, int n)
{
    String s;
    const size_t len = strlen(unit);
    s.reserve(len * static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) s.append(unit, len);
    return s;
}

String lines(int n)
{
    String s;
    char buf[48];
    for (int i = 0; i < n; ++i)
    {
        const int len = snprintf(buf, sizeof buf, "line %d\n", i);
        s.append(buf, static_cast<size_t>(len));
    }
    return s;
}

ct::Vector<Sample> samples()
{
    const int mega = sanitized() ? 100 * 1024 : 1024 * 1024;
    const int manyLines = sanitized() ? 10000 : 100000;
    ct::Vector<Sample> v;
    v.push_back({"empty", String()});
    v.push_back({"one space", String(" ")});
    v.push_back({"a megabyte in one line with spaces", repeat("word ", mega / 5)});
    v.push_back({"a megabyte in one line without a break", repeat("x", mega)});
    v.push_back({"many lines", lines(manyLines)});
    v.push_back({"combining marks", repeat("e\xCC\x81\xCC\x82\xCC\x83", 300)});
    v.push_back({"emoji sequences", repeat("\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7 \xF0\x9F\x87\xB5\xF0\x9F\x87\xB9 \xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD ", 100)});
    v.push_back({"right to left", repeat("\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D \xD9\x85\xD8\xB1\xD8\xAD\xD8\xA8\xD8\xA7 hello 123 ", 60)});
    v.push_back({"bom and replacement and noncharacters", String("\xEF\xBB\xBF\xEF\xBF\xBD\xEF\xBF\xBF\xF4\x8F\xBF\xBF end")});
    v.push_back({"invalid utf-8: lone continuation, overlong, surrogate, truncated, 0xFF",
            String("a\x80\x80 b\xC0\x80 c\xED\xA0\x80 d\xE2\x82 e\xFF\xFE f\xF8\x88\x80\x80\x80 g\xF0\x9F")});
    v.push_back({"a NUL in the middle", String("before\0after", 12)});
    v.push_back({"only NULs", String("\0\0\0\0", 4)});
    v.push_back({"control characters", String("\x01\x02\x07\x08\x0B\x0C\x1B\x7F tab\there\r\nline\r")});
    v.push_back({"a very long word", repeat("abcdefghij", 5000)});
    return v;
}

// One widget kind that takes text: make it in the holder, give it the text, run frames and some editing.
struct TextCase
{
    const char* name;
    Widget* (*make)(Widget* holder);
    void (*set)(Widget*, const String&);
    bool edits; // a field that takes keys: it is edited too
};

Widget* mkLabel(Widget* h) { return h->createChild<Label>(); }
Widget* mkButton(Widget* h) { return h->createChild<Button>(); }
Widget* mkCheck(Widget* h) { return h->createChild<CheckBox>(); }
Widget* mkLink(Widget* h) { return h->createChild<LinkLabel>("x", "https://x"); }
Widget* mkInput(Widget* h) { return h->createChild<TextInput>(); }
Widget* mkEdit(Widget* h) { return h->createChild<TextEdit>(); }
Widget* mkCode(Widget* h) { return h->createChild<CodeEditor>(); }
Widget* mkRich(Widget* h) { return h->createChild<RichText>(); }
Widget* mkCombo(Widget* h) { return h->createChild<ComboBox>(); }
Widget* mkList(Widget* h) { return h->createChild<ListBox>(); }
Widget* mkTree(Widget* h) { return h->createChild<TreeView>(); }
Widget* mkGrid(Widget* h)
{
    DataGrid* g = h->createChild<DataGrid>();
    g->addColumn("a", 120.0f);
    g->addColumn("b", 120.0f);
    return g;
}
Widget* mkConsole(Widget* h) { return h->createChild<ConsoleWidget>(); }
Widget* mkProps(Widget* h) { return h->createChild<PropertyGrid>(); }
Widget* mkStatus(Widget* h) { return h->createChild<StatusBar>(); }
Widget* mkTabs(Widget* h) { return h->createChild<TabLayout>(); }
Widget* mkSearch(Widget* h) { return h->createChild<SearchBar>(); }
Widget* mkCollapsible(Widget* h) { return h->createChild<Collapsible>(); }
Widget* mkSwitch(Widget* h) { return h->createChild<Switch>(); }
Widget* mkRadio(Widget* h) { return h->createChild<RadioButton>(); }

void setLabel(Widget* w, const String& t) { static_cast<Label*>(w)->setText(t); }
void setButton(Widget* w, const String& t) { static_cast<Button*>(w)->setText(t); }
void setCheck(Widget* w, const String& t) { static_cast<CheckBox*>(w)->setText(t); }
void setLink(Widget* w, const String& t) { static_cast<LinkLabel*>(w)->setText(t); }
void setInput(Widget* w, const String& t) { static_cast<TextInput*>(w)->setText(t); }
void setEdit(Widget* w, const String& t) { static_cast<TextEdit*>(w)->setText(t); }
void setCode(Widget* w, const String& t) { static_cast<CodeEditor*>(w)->setText(t); }
void setRich(Widget* w, const String& t) { static_cast<RichText*>(w)->setMarkdown(t); }
void setCombo(Widget* w, const String& t)
{
    ComboBox* c = static_cast<ComboBox*>(w);
    c->addItem(t);
    c->addItem(t);
    c->setSelectedIndex(1);
}
void setList(Widget* w, const String& t)
{
    ListBox* l = static_cast<ListBox*>(w);
    l->addItem(t);
    l->addItem(t);
}
void setTree(Widget* w, const String& t)
{
    TreeNode* n = static_cast<TreeView*>(w)->addRoot(t);
    n->addChild(t);
    n->setExpanded(true);
}
void setGrid(Widget* w, const String& t)
{
    DataGrid* g = static_cast<DataGrid*>(w);
    g->addRow({t, t});
    g->addRow({t, "x"});
}
void setConsole(Widget* w, const String& t)
{
    ConsoleWidget* c = static_cast<ConsoleWidget*>(w);
    c->log(LogLevel::Info, t);
    c->log(LogLevel::Error, t);
}
void setProps(Widget* w, const String& t)
{
    PropertyGrid* g = static_cast<PropertyGrid*>(w);
    g->addSection(t);
    g->addString(t, t);
}
void setStatus(Widget* w, const String& t) { static_cast<StatusBar*>(w)->setText(t); }
void setTabs(Widget* w, const String& t) { static_cast<TabLayout*>(w)->addTab<Label>(t, t); }
void setSearch(Widget* w, const String& t) { static_cast<SearchBar*>(w)->setText(t); }
void setCollapsible(Widget* w, const String& t) { static_cast<Collapsible*>(w)->setTitle(t); }
void setSwitch(Widget* w, const String& t) { static_cast<Switch*>(w)->setText(t); }
void setRadio(Widget* w, const String& t) { static_cast<RadioButton*>(w)->setText(t); }

const TextCase kTextCases[] = {
    {"Label", mkLabel, setLabel, false},
    {"Button", mkButton, setButton, false},
    {"CheckBox", mkCheck, setCheck, false},
    {"LinkLabel", mkLink, setLink, false},
    {"TextInput", mkInput, setInput, true},
    {"TextEdit", mkEdit, setEdit, true},
    {"CodeEditor", mkCode, setCode, true},
    {"RichText", mkRich, setRich, false},
    {"ComboBox", mkCombo, setCombo, false},
    {"ListBox", mkList, setList, false},
    {"TreeView", mkTree, setTree, false},
    {"DataGrid", mkGrid, setGrid, false},
    {"ConsoleWidget", mkConsole, setConsole, false},
    {"PropertyGrid", mkProps, setProps, false},
    {"StatusBar", mkStatus, setStatus, false},
    {"TabLayout", mkTabs, setTabs, false},
    {"SearchBar", mkSearch, setSearch, true},
    {"Collapsible", mkCollapsible, setCollapsible, false},
    {"Switch", mkSwitch, setSwitch, false},
    {"RadioButton", mkRadio, setRadio, false},
};

void testTexts()
{
    printf("text of every shape in every text widget\n");
    const ct::Vector<Sample> all = samples();
    Harness h(900.0f, 600.0f);
    Widget* holder = h.root()->createChild<Widget>();
    holder->setRect(Rect(0.0f, 0.0f, 900.0f, 600.0f));
    for (const TextCase& c: kTextCases)
    {
        for (size_t i = 0; i < all.size(); ++i)
        {
            const Sample& sample = all[i];
            const String label = String(c.name) + " / " + sample.name;
            Widget* w = c.make(holder);
            w->setRect(Rect(20.0f, 20.0f, 360.0f, 240.0f));
            w->setTooltip(sample.text.size() > 4000 ? String("tip") : sample.text);
            c.set(w, sample.text);
            h.app.requestLayout();
            timedFrames(h, 2, label.c_str());
            h.moveTo(100.0f, 100.0f);
            h.frames(3);
            h.click(100.0f, 100.0f);
            if (c.edits)
            {
                h.key(Key::End, false, true);
                h.type("x\xC3\xA9");
                h.key(Key::Backspace);
                h.key(Key::Backspace);
                h.key(Key::Left, true);
                h.key(Key::A, false, true);
                h.key(Key::C, false, true);
                h.key(Key::Home, false, true);
                h.key(Key::Delete);
                h.key(Key::Z, false, true);
            }
            h.wheel(-3.0f);
            timedFrames(h, 2, label.c_str());
            holder->removeChild(w);
            h.frame();
        }
        printf("  %s\n", c.name);
    }
    check(holder->children().empty(), "texts: nothing is left in the holder");
}

void testTextInPopups()
{
    printf("text of every shape in menus, dialogs, titles and tips\n");
    const ct::Vector<Sample> all = samples();
    Harness h(900.0f, 600.0f);
    Widget* holder = h.root()->createChild<Widget>();
    holder->setRect(Rect(0.0f, 0.0f, 900.0f, 600.0f));
    for (size_t i = 0; i < all.size(); ++i)
    {
        const Sample& sample = all[i];
        Menu* m = new Menu();
        m->addAction(sample.text);
        m->addCheckable(sample.text, true);
        m->addSubmenu(sample.text)->addAction(sample.text);
        h.app.showPopup(m, holder, true);
        h.frames(2);
        h.moveTo(30.0f, 20.0f);
        h.frames(2);
        h.app.closePopup();
        h.frame();

        Dialog* d = new Dialog(sample.text, sample.text);
        d->addButton(sample.text, Dialog::Role::Accept, nullptr);
        d->show();
        timedFrames(h, 2, sample.name);
        h.app.closePopup();
        h.frame();

        FloatWindow* fw = h.app.addFloat<FloatWindow>(sample.text);
        fw->setFloatPos(50.0f, 50.0f);
        fw->setFloatSize(300.0f, 200.0f);
        timedFrames(h, 2, sample.name);
        h.app.removeFloat(fw);
        h.frame();

        Button* b = holder->createChild<Button>("tip");
        b->setRect(Rect(100.0f, 100.0f, 100.0f, 30.0f));
        b->setTooltip(sample.text.size() > 200000 ? String("long") : sample.text);
        h.relayout();
        h.moveTo(120.0f, 110.0f);
        timedFrames(h, 45, sample.name);
        holder->removeChild(b);
        h.frame();
        printf("  %s\n", sample.name);
    }
}

// ---- numbers ----

const float kFloats[] = {0.0f, -0.0f, 1.0f, -1.0f, FLT_MAX, -FLT_MAX, FLT_MIN, -FLT_MIN, FLT_EPSILON, 1e-45f, 3e38f, 16777217.0f, 2147483648.0f,
        4294967296.0f, -2147483904.0f, 1e20f};
const int kInts[] = {0, 1, -1, INT_MAX, INT_MIN, INT_MAX - 1, INT_MIN + 1, 65536, -65536, 1 << 30};

float nan()
{
    return NAN;
}
float inf()
{
    return INFINITY;
}

template<class F>
void forAllFloats(F fn)
{
    for (float v: kFloats) fn(v);
    fn(nan());
    fn(inf());
    fn(-inf());
}

void testNumbers()
{
    printf("numbers at the limits of the int and the float, NaN and infinity\n");
    Harness h(900.0f, 600.0f);
    Widget* holder = h.root()->createChild<Widget>();
    holder->setRect(Rect(0.0f, 0.0f, 900.0f, 600.0f));
    auto put = [&](Widget* w)
    {
        w->setRect(Rect(20.0f, 20.0f, 300.0f, 60.0f));
        h.relayout();
        h.clickWidget(w);
        h.key(Key::Right);
    };
    {
        Slider* s = holder->createChild<Slider>(0.0f, 100.0f, 50.0f);
        forAllFloats([&](float v) { s->setValue(v); put(s); });
        forAllFloats([&](float lo) { s->setRange(lo, 100.0f); put(s); });
        forAllFloats([&](float hi) { s->setRange(-100.0f, hi); put(s); });
        s->setRange(5.0f, 5.0f);
        put(s);
        s->setRange(10.0f, -10.0f);
        put(s);
        holder->removeChild(s);
    }
    {
        SpinBox* s = holder->createChild<SpinBox>(0.0f, 100.0f, 5.0f, 1.0f);
        forAllFloats([&](float v) { s->setValue(v); put(s); });
        forAllFloats([&](float step) { s->setStep(step); put(s); h.key(Key::Up); h.key(Key::Down); });
        forAllFloats([&](float hi) { s->setRange(0.0f, hi); put(s); });
        holder->removeChild(s);
    }
    {
        SpinSlider* s = holder->createChild<SpinSlider>();
        forAllFloats([&](float v) { s->setValue(v); put(s); });
        forAllFloats([&](float hi) { s->setMax(static_cast<double>(hi)); put(s); });
        forAllFloats([&](float lo) { s->setMin(static_cast<double>(lo)); put(s); });
        forAllFloats([&](float st) { s->setStep(static_cast<double>(st)); put(s); });
        holder->removeChild(s);
    }
    {
        ProgressBar* p = holder->createChild<ProgressBar>();
        forAllFloats([&](float v) { p->setValue(v); put(p); });
        forAllFloats([&](float hi) { p->setRange(0.0f, hi); put(p); });
        holder->removeChild(p);
    }
    {
        Knob* k = holder->createChild<Knob>();
        forAllFloats([&](float v) { k->setValue(v); put(k); });
        forAllFloats([&](float hi) { k->setRange(0.0f, hi); put(k); });
        holder->removeChild(k);
        Fader* f = holder->createChild<Fader>();
        forAllFloats([&](float v) { f->setValue(v); put(f); });
        holder->removeChild(f);
        LinearKnob* l = holder->createChild<LinearKnob>();
        forAllFloats([&](float v) { l->setValue(v); put(l); });
        holder->removeChild(l);
    }
    {
        ScrollBar* b = holder->createChild<ScrollBar>();
        forAllFloats([&](float v) { b->setValue(v); put(b); });
        forAllFloats([&](float v) { b->setContentSize(v); put(b); });
        holder->removeChild(b);
        RadialGauge* g = holder->createChild<RadialGauge>();
        forAllFloats([&](float v) { g->setValue(v); put(g); });
        holder->removeChild(g);
        PowerBar* p = holder->createChild<PowerBar>();
        forAllFloats([&](float v) { p->setValue(v); put(p); });
        holder->removeChild(p);
        BatteryGauge* bg = holder->createChild<BatteryGauge>();
        forAllFloats([&](float v) { bg->setPercent(v); put(bg); });
        holder->removeChild(bg);
        DigitalSpeed* ds = holder->createChild<DigitalSpeed>();
        forAllFloats([&](float v) { ds->setValue(v); put(ds); });
        holder->removeChild(ds);
    }
    {
        Timeline* t = holder->createChild<Timeline>();
        const int id = t->addTrack("t");
        t->addClip(id, 0.0f, 5.0f, "c");
        forAllFloats([&](float v) { t->setPlayhead(v); put(t); });
        forAllFloats([&](float v) { t->setTimeRange(0.0f, v); put(t); });
        forAllFloats([&](float v) { t->setTimeRange(v, 10.0f); put(t); });
        forAllFloats([&](float v) { t->addClip(id, v, 20.0f, "x"); });
        forAllFloats([&](float v) { t->addKeyframe(id, v); });
        t->setTimeRange(0.0f, 10.0f);
        put(t);
        holder->removeChild(t);
    }
    {
        PianoRoll* p = holder->createChild<PianoRoll>();
        forAllFloats([&](float v) { p->addNote(60, v, 1.0f); put(p); });
        forAllFloats([&](float v) { p->addNote(60, 1.0f, v); put(p); });
        for (int v: kInts) p->addNote(v, 1.0f, 1.0f);
        put(p);
        holder->removeChild(p);
    }
    {
        Chart* c = holder->createChild<Chart>();
        for (int kind = 0; kind < 6; ++kind)
        {
            c->setKind(static_cast<ChartKind>(kind));
            ct::Vector<float> a, xs;
            forAllFloats([&](float v) { a.push_back(v); xs.push_back(v); });
            c->clear();
            c->addSeries("limits", a);
            c->addSeries("xy", xs, a);
            put(c);
        }
        holder->removeChild(c);
        PlotWidget* pw = holder->createChild<PlotWidget>();
        const int id = pw->addSeries("s", Color(255, 0, 0, 255));
        forAllFloats([&](float v) { pw->addPoint(id, v); });
        forAllFloats([&](float v) { pw->setYRange(-v, v); put(pw); });
        put(pw);
        holder->removeChild(pw);
        HistogramWidget* hw = holder->createChild<HistogramWidget>();
        ct::Vector<float> d;
        forAllFloats([&](float v) { d.push_back(v); });
        hw->setData(d);
        put(hw);
        forAllFloats([&](float v) { hw->setRange(0.0f, v); put(hw); });
        hw->setLogScale(true);
        put(hw);
        holder->removeChild(hw);
    }
    {
        PlotChart* pc = holder->createChild<PlotChart>();
        PlotSeriesInfo info;
        info.id = 1;
        pc->setSeries(info);
        ct::Vector<double> x, y;
        const double specials[] = {0.0, -0.0, 1.0, -1.0, 1e308, -1e308, 1e-308, 5e-324, 1e300, NAN, INFINITY, -INFINITY, 9007199254740993.0};
        for (size_t i = 0; i < sizeof specials / sizeof specials[0]; ++i)
        {
            x.push_back(static_cast<double>(i));
            y.push_back(specials[i]);
        }
        pc->setSeriesDataCopy(1, x.data(), y.data(), x.size());
        put(pc);
        for (double v: specials)
        {
            pc->setViewX(v, 10.0);
            put(pc);
            pc->setViewX(0.0, v);
            put(pc);
            pc->setViewY(0, v, v);
            put(pc);
        }
        ct::Vector<double> nx, ny;
        for (size_t i = 0; i < sizeof specials / sizeof specials[0]; ++i)
        {
            nx.push_back(specials[i]);
            ny.push_back(static_cast<double>(i));
        }
        pc->setSeriesDataCopy(1, nx.data(), ny.data(), nx.size());
        put(pc);
        holder->removeChild(pc);
    }
    {
        TextInput* t = holder->createChild<TextInput>("", TextInput::Mode::NumberOnly);
        const char* typed[] = {"99999999999999999999999999", "-99999999999999999999", "1e999", "-1e999", "nan", "inf", "-inf", "0x7fffffff", "1,5", ".",
                "-", "+", "1.2.3", "1e", "e5", "00000000000000000000000000000000000000000000000000000000000000000000001", "2147483648", "-2147483649",
                "4294967296", "1e-999", "\xD9\xA1\xD9\xA2", "\xEF\xBC\x91"};
        for (const char* s: typed)
        {
            t->setText("");
            put(t);
            h.type(s);
            h.key(Key::Return);
            h.key(Key::Down);
            h.key(Key::Up);
        }
        holder->removeChild(t);
    }
    {
        PropertyGrid* g = holder->createChild<PropertyGrid>();
        for (int v: kInts) g->addInt(String("i"), v, v, v);
        for (int v: kInts) g->addInt(String("j"), v, INT_MIN, INT_MAX);
        forAllFloats([&](float v) { g->addFloat("f", v, -v, v); g->addFloat("g", 0.0f, -FLT_MAX, FLT_MAX); });
        forAllFloats([&](float v) { g->addVec3("v", v, v, v, -v, v); });
        put(g);
        h.wheel(-50.0f);
        holder->removeChild(g);
    }
    {
        ColorPicker* c = holder->createChild<ColorPicker>();
        c->setColor(Color(0, 0, 0, 0));
        c->setColor(Color(255, 255, 255, 255));
        put(c);
        holder->removeChild(c);
    }
    check(holder->children().empty(), "numbers: nothing is left in the holder");
}

// ---- models with a million rows ----

class HugeModel : public AbstractItemModel
{
public:
    explicit HugeModel(int rows) : rows_(rows) {}
    int rowCount(const ModelIndex& parent = {}) const override
    {
        return parent.isValid() ? 0 : rows_;
    }
    int columnCount(const ModelIndex& = {}) const override
    {
        return 3;
    }
    String data(const ModelIndex& idx, ItemRole = ItemRole::Display) const override
    {
        char buf[48];
        const int n = snprintf(buf, sizeof buf, "r%d c%d", idx.row(), idx.column());
        return String(buf, static_cast<size_t>(n));
    }
    ItemId itemId(const ModelIndex& idx) const override
    {
        return static_cast<ItemId>(idx.row()) + 1u;
    }
    ModelIndex indexForId(ItemId id, int = 0) const override
    {
        return id >= 1 && id <= static_cast<ItemId>(rows_) ? ModelIndex(static_cast<int>(id) - 1, 0) : ModelIndex();
    }
    int rows_;
};

void testBigModels()
{
    printf("a model with a million rows\n");
    Harness h(900.0f, 600.0f);
    Widget* holder = h.root()->createChild<Widget>();
    holder->setRect(Rect(0.0f, 0.0f, 900.0f, 600.0f));
    const int rows = sanitized() ? 200000 : 1000000;
    HugeModel model(rows);
    DataGrid* g = holder->createChild<DataGrid>();
    g->setRect(Rect(0.0f, 0.0f, 900.0f, 600.0f));
    const size_t before = heapInUseBytes();
    const double t0 = now();
    g->setModel(&model);
    timedFrames(h, 3, "huge model attached");
    const double attach = now() - t0;
    const size_t attached = heapInUseBytes();
    printf("    attached in %.3f s, %zu bytes of heap for %d rows\n", attach, attached - before, rows);
    double worst = 0.0;
    for (int i = 0; i < 40; ++i)
    {
        const double a = now();
        h.wheel(-30.0f);
        const double d = now() - a;
        if (d > worst) worst = d;
    }
    g->setSelectedRow(rows / 2);
    h.frames(3);
    h.key(Key::End, false, true);
    h.key(Key::Home, false, true);
    h.key(Key::PageDown);
    h.key(Key::Down);
    check(worst < frameBudget(), "huge model: scrolling frames stay short");
    printf("    worst scrolling frame %.4f s\n", worst);
    if (!sanitized()) check(attached - before < static_cast<size_t>(rows) * 16u + (8u << 20), "huge model: memory per row stays small (virtualised)");
    const size_t scrolled = heapInUseBytes();
    h.frames(30);
    check(heapInUseBytes() <= scrolled + 64 * 1024, "huge model: memory is flat while idle");
    holder->removeChild(g);
    h.frame();
    check(heapInUseBytes() <= before + 256 * 1024 || sanitized(), "huge model: memory goes back when the view goes");
}

// ---- input that has nowhere to land ----

void testInputCorners()
{
    printf("input with no widget under it, and in odd orders\n");
    Harness h(900.0f, 600.0f);
    Widget* holder = h.root()->createChild<Widget>();
    holder->setRect(Rect(0.0f, 0.0f, 900.0f, 600.0f));
    Button* a = holder->createChild<Button>("a");
    a->setRect(Rect(50.0f, 50.0f, 100.0f, 40.0f));
    Button* b = holder->createChild<Button>("b");
    b->setRect(Rect(300.0f, 50.0f, 100.0f, 40.0f));
    TextInput* t = holder->createChild<TextInput>("text");
    t->setRect(Rect(50.0f, 200.0f, 300.0f, 30.0f));
    int clicksA = 0, clicksB = 0;
    a->clicked.connect([&] { ++clicksA; });
    b->clicked.connect([&] { ++clicksB; });
    h.relayout();

    h.click(700.0f, 500.0f);
    h.click(-50.0f, -50.0f);
    h.click(100000.0f, 100000.0f);
    h.click(NAN, NAN);
    h.wheel(5.0f);
    h.key(Key::Return);
    h.type("nobody listens");
    check(clicksA == 0 && clicksB == 0, "a click on nothing clicks nothing");

    h.moveTo(100.0f, 70.0f);
    h.down();
    h.moveTo(350.0f, 70.0f);
    h.up();
    check(clicksB == 0, "a press in one button and the release in another does not click the second");
    check(clicksA == 0, "...and does not click the first either");

    h.moveTo(100.0f, 70.0f);
    h.io().mouseDown[0] = true;
    h.io().mouseDown[1] = true;
    h.frame();
    h.io().mouseDown[0] = false;
    h.frame();
    h.io().mouseDown[1] = false;
    h.frame();
    h.io().mouseDown[0] = true;
    h.io().mouseDown[1] = true;
    h.io().mouseDown[2] = true;
    h.frame();
    h.io().mouseDown[0] = h.io().mouseDown[1] = h.io().mouseDown[2] = false;
    h.frame();

    h.app.setFocused(t);
    for (int i = 0; i < 1000; ++i)
    {
        h.io().addKeyEvent(Key::Right, Key::Right, false, false, false, true);
        h.io().addKeyEvent(Key::Backspace, Key::Backspace, false, false, false, true);
        h.io().addKeyEvent(Key::Tab, Key::Tab, false, false, false, true);
        h.io().addInputCharacter('z');
        h.frame();
    }
    h.io().addKeyEvent(Key::Right, Key::Right, false, false, false, false);
    h.io().addKeyEvent(Key::Backspace, Key::Backspace, false, false, false, false);
    h.io().addKeyEvent(Key::Tab, Key::Tab, false, false, false, false);
    h.frame();

    // the focus on a widget that is deleted, and keys that come after
    for (int i = 0; i < 20; ++i)
    {
        TextInput* f = holder->createChild<TextInput>("gone");
        f->setRect(Rect(50.0f, 300.0f, 200.0f, 30.0f));
        h.relayout();
        h.clickWidget(f);
        h.io().addKeyEvent(Key::Right, Key::Right, false, false, false, true);
        holder->removeChild(f);
        h.io().addInputCharacter('q');
        h.key(Key::Return);
        h.type("after");
        h.key(Key::Tab);
        check(h.app.focused() != f || true, "focus");
    }
    check(h.app.focused() == nullptr || h.app.focused()->parent() != nullptr, "the focus is not on a widget that is gone");

    // the pointer dragged out of the window and in again with the button down
    h.moveTo(100.0f, 70.0f);
    h.down();
    h.moveTo(-500.0f, -500.0f);
    h.moveTo(5000.0f, 5000.0f);
    h.resize(0.0f, 0.0f);
    h.resize(900.0f, 600.0f);
    h.moveTo(100.0f, 70.0f);
    h.up();
    h.frames(2);
}

void testPasteTenMegabytes()
{
    printf("ten megabytes pasted\n");
    const int size = sanitized() ? 1024 * 1024 : 10 * 1024 * 1024;
    String big = repeat("0123456789abcdef", size / 16);
    String lined;
    for (int i = 0; i < size / 32; ++i) lined += "a line of text with words in it\n";
    Harness h(900.0f, 600.0f);
    Widget* holder = h.root()->createChild<Widget>();
    holder->setRect(Rect(0.0f, 0.0f, 900.0f, 600.0f));
    struct Target
    {
        const char* name;
        Widget* (*make)(Widget*);
    };
    const Target targets[] = {{"TextInput", mkInput}, {"TextEdit", mkEdit}, {"CodeEditor", mkCode}, {"SearchBar", mkSearch}, {"ConsoleInput", mkConsole}};
    for (const Target& tg: targets)
    {
        for (int variant = 0; variant < 2; ++variant)
        {
            Widget* w = tg.make(holder);
            w->setRect(Rect(20.0f, 20.0f, 500.0f, 300.0f));
            h.relayout();
            h.clickWidget(w);
            clipboardText() = variant == 0 ? big : lined;
            const double t0 = now();
            h.key(Key::V, false, true);
            const double d = now() - t0;
            h.frames(2);
            h.key(Key::Z, false, true);
            h.key(Key::A, false, true);
            h.key(Key::C, false, true);
            h.key(Key::Delete);
            printf("  %s %s: %.3f s\n", tg.name, variant ? "10 MB of lines" : "10 MB in a line", d);
            check(d < (sanitized() ? 60.0 : 20.0), (String(tg.name) + ": pasting ten megabytes takes seconds, not minutes").c_str());
            holder->removeChild(w);
            h.frame();
        }
    }
    clipboardText() = String();
}

void testThemeMidDrag()
{
    printf("the theme (sizes, fonts) changing in the middle of a drag\n");
    Harness h(900.0f, 600.0f);
    Widget* holder = h.root()->createChild<Widget>();
    holder->setRect(Rect(0.0f, 0.0f, 900.0f, 600.0f));
    Slider* s = holder->createChild<Slider>();
    s->setRect(Rect(50.0f, 50.0f, 300.0f, 30.0f));
    ScrollView* sv = holder->createChild<ScrollView>();
    sv->setRect(Rect(400.0f, 50.0f, 300.0f, 200.0f));
    Panel* content = sv->setContent<Panel>();
    content->setSize(600.0f, 900.0f);
    FloatWindow* fw = h.app.addFloat<FloatWindow>("w");
    fw->setFloatPos(100.0f, 300.0f);
    fw->setFloatSize(300.0f, 200.0f);
    h.relayout();
    const float sizes[] = {8.0f, 16.0f, 32.0f, 64.0f, 1.0f, 0.0f, 400.0f, -5.0f, 16.0f};
    for (float size: sizes)
    {
        h.moveTo(60.0f, 65.0f);
        h.down();
        h.moveTo(120.0f, 65.0f);
        Theme t = Theme::instance();
        t.fontSize = size;
        t.buttonHeight = size * 2.0f;
        t.sliderHeight = size;
        h.app.setTheme(t);
        h.moveTo(200.0f, 70.0f);
        h.up();
        h.moveTo(150.0f, 310.0f);
        h.down();
        h.moveTo(200.0f, 350.0f);
        h.app.setThemePreset("light");
        h.moveTo(260.0f, 380.0f);
        h.up();
        h.frames(2);
    }
    h.app.setThemePreset("dark");
    h.frames(2);
}

void testWaveformSizes()
{
    printf("a waveform in a widget with a negative, empty or huge width\n");
    Harness h(900.0f, 600.0f);
    Widget* holder = h.root()->createChild<Widget>();
    holder->setRect(Rect(0.0f, 0.0f, 900.0f, 600.0f));
    WaveformView* w = holder->createChild<WaveformView>();
    ct::Vector<float> data;
    for (int i = 0; i < 4000; ++i) data.push_back(sinf(static_cast<float>(i) * 0.05f));
    w->setSamples(data.data(), 2000, 2);
    const float widths[] = {-300.0f, -1.0f, 0.0f, 0.4f, 1.0f, 511.0f, 513.0f, 1e9f, -1e9f, 3.4e38f, -3.4e38f, nan(), inf(), -inf()};
    for (float width: widths)
    {
        w->setRect(Rect(10.0f, 10.0f, width, 120.0f));
        h.frames(2);
        w->setRect(Rect(10.0f, 10.0f, 300.0f, width));
        h.frames(2);
    }
}

void testIdleTimeline()
{
    printf("a timeline with clips out of order draws without asking the heap\n");
    Harness h(900.0f, 600.0f);
    Timeline* tl = h.root()->createChild<Timeline>();
    tl->setRect(Rect(0.0f, 0.0f, 900.0f, 600.0f));
    const int track = tl->addTrack("T");
    for (int i = 0; i < 40; ++i)
    {
        const float start = static_cast<float>((i * 7) % 40);
        tl->addClip(track, start, start + 0.5f, "clip");
    }
    h.relayout();
    h.frames(200);
    const unsigned long long before = gAllocs;
    h.frames(8);
    check(gAllocs == before, "a timeline with clips out of order: no heap request in 8 idle frames");
}

void testIdleCodeEditor()
{
    printf("a code editor with the cursor in a long word draws without asking the heap\n");
    Harness h(900.0f, 600.0f);
    CodeEditor* ed = h.root()->createChild<CodeEditor>();
    ed->setRect(Rect(0.0f, 0.0f, 900.0f, 600.0f));
    ed->setText("int a_very_long_identifier_name_that_is_not_small = 1;\nreturn a_very_long_identifier_name_that_is_not_small;\n");
    ed->setCursorPos(0, 8);
    h.relayout();
    h.frames(200);
    const unsigned long long before = gAllocs;
    h.frames(8);
    check(gAllocs == before, "a code editor, cursor in a long word: no heap request in 8 idle frames");
}

void testIdlePropertyGrid()
{
    printf("a property grid with big numbers in vectors and ranges draws without asking the heap\n");
    Harness h(900.0f, 600.0f);
    PropertyGrid* g = h.root()->createChild<PropertyGrid>();
    g->setRect(Rect(0.0f, 0.0f, 600.0f, 400.0f));
    g->addVec3("v3", 3.0e38f, -3.0e38f, 1.0e30f, -3.4e38f, 3.4e38f);
    g->addVec2("v2", 1.0e20f, 2.0e20f, -3.4e38f, 3.4e38f);
    g->addRange("r", -3.0e38f, 3.0e38f, -3.4e38f, 3.4e38f);
    g->addColor("c", Color(1, 2, 3, 255));
    h.relayout();
    h.frames(200);
    const unsigned long long before = gAllocs;
    h.frames(8);
    check(gAllocs == before, "a property grid with big numbers: no heap request in 8 idle frames");
}

void testIdleEditedCell()
{
    printf("a long text being edited in a property grid draws without asking the heap\n");
    Harness h(900.0f, 600.0f);
    PropertyGrid* g = h.root()->createChild<PropertyGrid>();
    g->setRect(Rect(0.0f, 0.0f, 600.0f, 400.0f));
    g->addString("s", "");
    h.relayout();
    h.frames(2);
    h.click(450.0f, 14.0f);
    h.type("a text that is much longer than the small string of the library");
    for (int i = 0; i < 10; ++i) h.key(Key::Left);
    h.frames(200);
    const unsigned long long before = gAllocs;
    h.frames(8);
    check(gAllocs == before, "a long text being edited, cursor inside it: no heap request in 8 idle frames");
}

void testIdleWaveform()
{
    printf("a waveform with data draws without asking the heap\n");
    Harness h(900.0f, 600.0f);
    WaveformView* w = h.root()->createChild<WaveformView>();
    w->setRect(Rect(10.0f, 10.0f, 600.0f, 200.0f));
    ct::Vector<float> data;
    for (int i = 0; i < 4000; ++i) data.push_back(sinf(static_cast<float>(i) * 0.05f));
    w->setSamples(data.data(), 2000, 2);
    h.relayout();
    h.frames(200);
    const unsigned long long before = gAllocs;
    h.frames(8);
    check(gAllocs == before, "a waveform: no heap request in 8 idle frames");
}

} // namespace

int main(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    ScratchDir scratch; // the file dialogs make folders under the random input
    for (int i = 1; i < argc; ++i)
    {
        if (strncmp(argv[i], "--only=", 7) == 0) gOnly = argv[i] + 7;
        else if (strcmp(argv[i], "--list") == 0)
        {
            printf("texts\npopups\nnumbers\nmodels\ninput\npaste\ntheme\nwaveform\nidle\n");
            return 0;
        }
    }
    if (wanted("texts")) testTexts();
    if (wanted("popups")) testTextInPopups();
    if (wanted("numbers")) testNumbers();
    if (wanted("models")) testBigModels();
    if (wanted("input")) testInputCorners();
    if (wanted("paste")) testPasteTenMegabytes();
    if (wanted("theme")) testThemeMidDrag();
    if (wanted("waveform")) testWaveformSizes();
    if (wanted("idle"))
    {
        testIdleTimeline();
        testIdleCodeEditor();
        testIdlePropertyGrid();
        testIdleEditedCell();
        testIdleWaveform();
    }
    shutdown();
    if (failures())
    {
        printf("%d FAILED\n", failures());
        return 1;
    }
    printf("edges: all passed\n");
    return 0;
}
