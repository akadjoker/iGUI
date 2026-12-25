// Headless benchmark of the retained widgets' hot paths, on an editor-sized window
// (tests/EditorTree.hpp: menu bar, tool bars, a side panel of ~50 labels, sliders,
// combos and check boxes, and a timeline of 300 or 3000 clips): the cost of a frame
// where nothing changed (the apps run continuously, so this is the idle CPU), of the
// layout, of the update alone, of measuring text, of mouse movement over the timeline
// and of a clip drag. Every figure is the best of --reps repetitions (CPU time of the
// process, so a busy machine does not move it), in microseconds per iteration, with
// the heap allocations one iteration makes. No standard library: ct and C only.
//
//   igui_retained_bench [--reps=7] [--scale=1] [--only=substring] [--trace-allocs] [--profile] [--profile-only] [--hash]
//   --profile-only samples the timed loops of the scenes --only selects and prints the program counters (PC lines)
//
// Comparing two builds (A/B of a change): a row is not only what its code does but where the linker put that code and where
// malloc put its buffers. With the code of a row unchanged, 400 bytes of NOP appended to an unrelated object file moved
// loops/pianoroll_32_beats between 16.10 and 17.61 us (9%), and a change that only resizes a big buffer moved
// softraster/cached_frame by 5% (see the note above it). So a difference under ~10% on one row, with the functions it runs
// byte-for-byte equal in both binaries (compare them with objdump), is placement until shown otherwise: bench at least six
// alternating runs per side pinned to one core, compare the minima, and repeat with -falign-functions=64 -falign-loops=64.
// docs/FONTS-GL.md has the numbers and the sweep.
#include "../../tests/EditorTree.hpp"

#include <igui/widgets/AutomotiveWidgets.hpp>
#include <igui/widgets/BasicWidgets.hpp>
#include <igui/widgets/BusyIndicator.hpp>
#include <igui/widgets/ChartWidgets.hpp>
#include <igui/widgets/DockPanel.hpp>
#include <igui/widgets/GizmoWidgets.hpp>
#include <igui/widgets/ImageWorkspace.hpp>
#include <igui/widgets/LayoutWidgets.hpp>
#include <igui/widgets/MenuWidgets.hpp>
#include <igui/widgets/PlotChart.hpp>
#include <igui/widgets/RangeSlider.hpp>
#include <igui/widgets/ShortcutEdit.hpp>
#include <igui/widgets/SideTabBar.hpp>
#include <igui/widgets/TitleBar.hpp>
#include <igui/widgets/StateMachineEditor.hpp>
#include <igui/widgets/StudioWidgets.hpp>
#include <igui/widgets/ThumbnailGrid.hpp>
#include <igui/widgets/Timeline.hpp>
#include <igui/widgets/ToolBar.hpp>
#include <igui/widgets/ViewWidgets.hpp>
#include <igui/widgets/AppWidgets.hpp>
#include <igui/widgets/ComboBox.hpp>
#include <igui/widgets/TextInputWidgets.hpp>
#include <igui/widgets/AssetBrowser.hpp>
#include <igui/widgets/AudioWidgets.hpp>
#include <igui/widgets/ChartWidget.hpp>
#include <igui/widgets/CodeEditor.hpp>
#include <igui/widgets/ConsoleWidget.hpp>
#include <igui/widgets/DataWidgets.hpp>
#include <igui/widgets/InputWidgets.hpp>
#include <igui/widgets/ItemModel.hpp>
#include <igui/widgets/NodeEditor.hpp>
#include <igui/widgets/ScrollWidgets.hpp>
#include <igui/widgets/SpinSlider.hpp>
#include <igui/widgets/TreePropertyColorWidgets.hpp>
#include <igui_zen/SoftRaster.hpp>

#include <dlfcn.h>
#include <signal.h>
#include <sys/time.h>
#include <time.h>
#include <ucontext.h>

#include "../../tests/AllocCounter.hpp"

using namespace rh;

namespace
{

// --profile: a sampling profiler without perf: every millisecond of CPU time the program counter
// is recorded, and printed at the end as addresses with their counts (pipe through
// scripts that run addr2line on them: tools in the build log of this change).
unsigned long long gSamples[200000];
volatile unsigned long gSampleCount = 0;
void onProf(int, siginfo_t*, void* ctx)
{
    if (gSampleCount < sizeof gSamples / sizeof gSamples[0])
        gSamples[gSampleCount++] = static_cast<unsigned long long>(static_cast<ucontext_t*>(ctx)->uc_mcontext.gregs[REG_RIP]);
}
void profileStart()
{
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = onProf;
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigaction(SIGPROF, &sa, nullptr);
    struct itimerval it;
    it.it_interval.tv_sec = 0;
    it.it_interval.tv_usec = 500;
    it.it_value = it.it_interval;
    setitimer(ITIMER_PROF, &it, nullptr);
}
void profileStopQuiet()
{
    struct itimerval it;
    memset(&it, 0, sizeof it);
    setitimer(ITIMER_PROF, &it, nullptr);
}
void profileStop()
{
    struct itimerval it;
    memset(&it, 0, sizeof it);
    setitimer(ITIMER_PROF, &it, nullptr);
    for (unsigned long i = 0; i < gSampleCount; ++i) printf("PC %llx\n", gSamples[i]);
}

double cpuUs()
{
    struct timespec t;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return static_cast<double>(t.tv_sec) * 1e6 + static_cast<double>(t.tv_nsec) * 1e-3;
}

bool gProfileMeasure = false; // --profile-only: the timed loops of the selected scene are sampled
int gReps = 7;
float gScale = 1.0f;
const char* gOnly = nullptr;

struct Result
{
    double bestUs = 1e30;
    double allocs = 0;
};

// Runs `body` `iters` times per repetition, `reps` repetitions, after a warm-up; the best
// repetition's time per iteration, and the allocations per iteration of the last one.
template<typename F>
Result measure(int iters, F body)
{
    for (int i = 0; i < (iters < 20 ? iters : 20); ++i) body();
    Result r;
    for (int rep = 0; rep < gReps; ++rep)
    {
        const unsigned long long a0 = gAllocs;
        if (gProfileMeasure) profileStart();
        const double t0 = cpuUs();
        for (int i = 0; i < iters; ++i) body();
        const double dt = (cpuUs() - t0) / static_cast<double>(iters);
        if (gProfileMeasure) profileStopQuiet();
        if (dt < r.bestUs) r.bestUs = dt;
        r.allocs = static_cast<double>(gAllocs - a0) / static_cast<double>(iters);
    }
    return r;
}

void report(const char* scene, const char* metric, const Result& r)
{
    char name[96];
    snprintf(name, sizeof name, "%s/%s", scene, metric);
    if (gOnly && !strstr(name, gOnly)) return;
    printf("%-34s %10.2f us   %9.1f allocs\n", name, r.bestUs, r.allocs);
    fflush(stdout);
}

bool wanted(const char* scene, const char* metric)
{
    if (!gOnly) return true;
    char name[96];
    snprintf(name, sizeof name, "%s/%s", scene, metric);
    return strstr(name, gOnly) != nullptr;
}

#define RUN_IF(scene, metric, iters, body) \
    do \
    { \
        if (wanted(scene, metric)) report(scene, metric, measure(iters, body)); \
    } while (0)

void editorScene(const char* scene, int clips)
{
    Harness h(1600.0f * gScale, 900.0f * gScale);
    EditorTree ed;
    ed.build(h, clips);
    h.relayout();
    h.frames(5);

    if (wanted(scene, "draw_list_size"))
    {
        // What a frame produces: vertices, indices and draw commands (the work of the backend).
        const DrawList& dl = GetDrawList();
        printf("%-34s %10u vertices %u indices %u commands\n", scene, static_cast<unsigned>(dl.vertices().size()),
                static_cast<unsigned>(dl.indices().size()), static_cast<unsigned>(dl.commands().size()));
    }

    // A frame where nothing changed: the idle CPU of an application sitting open.
    RUN_IF(scene, "idle_frame", 200, [&] { h.frame(); });

    // The same frame in pieces.
    RUN_IF(scene, "update_only", 2000, [&] { h.app.update(h.io()); });
    RUN_IF(scene, "paint_only", 200,
            [&]
            {
                NewFrame();
                h.app.paint(*GetDrawData(), h.font(), nullptr);
                Render();
            });
    RUN_IF(scene, "layout_only", 200, [&] { h.root()->layout(); });
    RUN_IF(scene, "layout_frame", 100, [&] { h.relayout(); });

    // A text that changes every frame, as a clock, a timecode or a meter value do while a project plays: the frame that follows
    // a setText. Same width: the digits all have one width, so nothing moves and the tree must not be laid out again; the
    // label that cuts asks for its dots whatever it says. Wider: the width changes each time, so the layout must run (the
    // _requestlayout row asks for it by hand too, as an application did before the tree asked for it by itself).
    {
        Label* timecode = ed.labels[2]; // the transport's timecode
        Label* status = ed.labels[3];   // cuts with "...", takes the room the stretch gives it
        const String digits[2] = { String("00:00:01:00"), String("00:00:02:00") };
        const String messages[2] = { String("Rendering 12%"), String("Rendering 13%") };
        const String widths[2] = { String("00:00:00:00"), String("00:00:00:00 +12 frames") };
        int n = 0;
        RUN_IF(scene, "frame_settext_same_width", 200,
                [&]
                {
                    timecode->setText(digits[n++ & 1]);
                    h.frame();
                });
        RUN_IF(scene, "frame_settext_cut_label", 200,
                [&]
                {
                    status->setText(messages[n++ & 1]);
                    h.frame();
                });
        RUN_IF(scene, "frame_settext_wider", 200,
                [&]
                {
                    timecode->setText(widths[n++ & 1]);
                    h.frame();
                });
        RUN_IF(scene, "frame_settext_wider_requestlayout", 200,
                [&]
                {
                    timecode->setText(widths[n++ & 1]);
                    h.app.requestLayout();
                    h.frame();
                });
        timecode->setText("00:00:00:00");
        status->setText("Ready");
        h.relayout();
        h.frames(2);
    }

    // Text: the widths of the side panel's labels, as sizeHint and paint ask for them.
    RUN_IF(scene, "label_sizehints", 500,
            [&]
            {
                float sum = 0;
                for (size_t i = 0; i < ed.labels.size(); ++i) sum += ed.labels[i]->sizeHint().x;
                if (sum < 0) printf("?");
            });
    RUN_IF(scene, "text_width_x100", 500,
            [&]
            {
                float sum = 0;
                for (int i = 0; i < 100; ++i) sum += h.app.textWidth("Parâmetro número 7 da cena");
                if (sum < 0) printf("?");
            });

    // The pointer moving over the timeline (hover, tooltip, the clip under it): a frame each.
    RUN_IF(scene, "timeline_hover_move", 300,
            [&]
            {
                static float x = 300.0f;
                x += 7.0f;
                if (x > 1500.0f) x = 300.0f;
                h.moveTo(x, 760.0f * gScale);
            });

    // A clip drag: press on a clip, then frames of mouse movement, released at the end.
    if (wanted(scene, "clip_drag_frame"))
    {
        float x = 0, y = 0;
        ed.timeline->pointAt(0, 3.0f, x, y);
        h.moveTo(x, y);
        h.down();
        const Result r = measure(300,
                [&]
                {
                    static int step = 0;
                    step = (step + 1) % 80;
                    h.moveTo(x + static_cast<float>(step), y);
                });
        h.up();
        report(scene, "clip_drag_frame", r);
    }

    // Where the idle frame goes: the same frame with parts of the window hidden.
    if (wanted(scene, "idle_frame_no_timeline"))
    {
        ed.timeline->setVisible(false);
        report(scene, "idle_frame_no_timeline", measure(200, [&] { h.frame(); }));
        ed.sidePanel->setVisible(false);
        report(scene, "idle_frame_no_tl_no_side", measure(200, [&] { h.frame(); }));
        ed.menuBar->setVisible(false);
        ed.tools->setVisible(false);
        report(scene, "idle_frame_no_tl_side_menu", measure(200, [&] { h.frame(); }));
        ed.timeline->setVisible(true);
        ed.sidePanel->setVisible(true);
        ed.menuBar->setVisible(true);
        ed.tools->setVisible(true);
        h.relayout();
    }

    // The idle frame in other states: a text edit with the focus (a blinking cursor), a menu
    // open, a drop-down open, a tooltip showing.
    if (wanted(scene, "idle_frame_text_focus"))
    {
        h.clickWidget(ed.notes);
        h.frames(2);
        report(scene, "idle_frame_text_focus", measure(200, [&] { h.frame(); }));
        ed.menuBar->openMenu(1);
        h.frames(3);
        report(scene, "idle_frame_menu_open", measure(200, [&] { h.frame(); }));
        ed.menuBar->closeMenu();
        h.frames(30);
        ed.combos[1]->openDropdown();
        h.frames(30);
        report(scene, "idle_frame_combo_open", measure(200, [&] { h.frame(); }));
        h.app.closePopup();
        h.frames(30);
        ed.sliders[0]->setTooltip("a tooltip");
        float x = 0, y = 0;
        Harness::centre(ed.sliders[0], x, y);
        h.moveTo(x, y);
        h.io().deltaTime = 1.0f;
        h.frames(3);
        h.io().deltaTime = 1.0f / 60.0f;
        report(scene, "idle_frame_tooltip", measure(200, [&] { h.frame(); }));
        h.moveTo(5.0f, 5.0f);
        h.frames(2);
    }

    // A frame with the window being resized: layout + paint every time.
    RUN_IF(scene, "resize_frame", 100,
            [&]
            {
                static int w = 0;
                w = (w + 1) % 40;
                h.resize(1600.0f * gScale - static_cast<float>(w), 900.0f * gScale);
            });
}

void timelineScene(const char* scene, int clips)
{
    Harness h(1600.0f * gScale, 500.0f * gScale);
    BoxLayout* box = h.root()->createChild<BoxLayout>(LayoutDir::Vertical);
    Timeline* tl = box->createChild<Timeline>();
    tl->setStretch(1.0f);
    for (int t = 0; t < 4; ++t) tl->addTrack("Track", t >= 2 ? TrackKind::Audio : TrackKind::Video);
    tl->setTimeRange(0.0f, 20.0f);
    Rng rng(99);
    float cursor[4] = { 0, 0, 0, 0 };
    for (int i = 0; i < clips; ++i)
    {
        const int t = i % 4;
        const float length = 0.4f + rng.unit() * 2.0f;
        const int id = tl->addClip(t, cursor[t], cursor[t] + length, "Clip");
        tl->track(t).clips[id].media = t >= 2 ? i : -1;
        cursor[t] += length;
    }
    // A waveform for the audio clips, as the application provides it.
    tl->setPeakProvider([](int media, float from, float to) { return 0.2f + 0.6f * fabsf(sinf(from * 3.0f + static_cast<float>(media))) * (to > from ? 1.0f : 0.0f); });
    h.relayout();
    h.frames(3);
    RUN_IF(scene, "idle_frame", 200, [&] { h.frame(); });
    // Zoomed on all of it: every clip on screen.
    tl->setTimeRange(0.0f, cursor[0] > 1.0f ? cursor[0] : 1.0f);
    h.frames(3);
    RUN_IF(scene, "idle_frame_all_visible", 100, [&] { h.frame(); });
}

// What one widget of each kind costs in an idle frame: 200 of them in a box, the frame time
// divided by 200.
template<typename Make>
void widgetCost(const char* name, Make make)
{
    Harness h(800.0f, 12000.0f); // tall enough that all 200 are on screen
    BoxLayout* box = h.root()->createChild<BoxLayout>(LayoutDir::Vertical);
    box->setPadding(0.0f);
    box->setSpacing(0.0f);
    for (int i = 0; i < 200; ++i) make(box, i);
    h.relayout();
    h.frames(3);
    if (!wanted("widget", name) && !wanted("widget", "geometry")) return;
    Result r = measure(wanted("widget", name) ? 200 : 1, [&] { h.frame(); });
    r.bestUs /= 200.0;
    r.allocs /= 200.0;
    char metric[64];
    snprintf(metric, sizeof metric, "%s_per_widget", name);
    if (wanted("widget", name)) report("widget", metric, r);
    if (wanted("widget", "geometry"))
    {
        const DrawList& dl = GetDrawList();
        printf("%-34s %10.1f vertices %.1f indices per widget\n", name, static_cast<double>(dl.vertices().size()) / 200.0,
                static_cast<double>(dl.indices().size()) / 200.0);
    }
}

// The software rasteriser (the zen adapter without OpenGL) on the editor window: a frame whose draw
// data did not change is copied from its cache (the data is hashed to tell), a changed one is drawn.
void softRasterScene()
{
    // baked fonts only, and the atlas as a texture of the rasteriser itself (the handles the
    // other scenes use are not memory it can read)
    Harness h(1600.0f, 900.0f, false);
    ig::zen::SoftRaster raster;
    h.atlas().setTexture(raster.createTexture(h.atlas().width(), h.atlas().height(), h.atlas().pixels()));
    EditorTree ed;
    ed.build(h, 300);
    h.relayout();
    h.frames(5);
    ct::Vector<uint32_t> pixels;
    pixels.resize(1600u * 900u);
    const uint32_t bg = 0xff181a1eu;
    raster.render(*GetDrawData(), pixels.data(), 1600, 900, 1600, bg);
    // render() reads the draw data of the last frame; the frame itself is not repeated here
    // cached_frame is a hash of the draw data and a copy of 1600x900 pixels (5.76 MB) from the rasteriser's cache to `pixels`.
    // Its time moves by about 5% with where glibc puts those two buffers, on the brk heap or in mmap chunks, which the dynamic mmap
    // threshold decides (freeing a big block raises it to that block's size, so the sizes of the atlas buffers the earlier scenes
    // free change it). To compare two builds, pin it for both: GLIBC_TUNABLES=glibc.malloc.mmap_threshold=33554432.
    RUN_IF("softraster", "cached_frame", 100, [&] { raster.render(*GetDrawData(), pixels.data(), 1600, 900, 1600, bg); });
    RUN_IF("softraster", "full_render_aa2", 5,
            [&]
            {
                static uint32_t shade = 0;
                shade ^= 1; // a changed background: the cache is not used
                raster.render(*GetDrawData(), pixels.data(), 1600, 900, 1600, bg + shade);
            });
}

void textScene()
{
    Harness h(800.0f, 400.0f);
    BoxLayout* box = h.root()->createChild<BoxLayout>(LayoutDir::Vertical);
    String longName;
    for (int i = 0; i < 400; ++i) longName += "Entrevista com Ação ";
    Label* elided = box->createChild<Label>(longName);
    elided->setElide(true);
    Label* plain = box->createChild<Label>(String("short label"));
    (void) plain;
    h.relayout();
    h.frames(3);
    RUN_IF("text", "elided_8000_chars_frame", 5, [&] { h.frame(); });
}

// DataGrid and TreeGrid with thousands of rows, scrolled to the middle: only the rows on screen are
// painted, so what is measured is the cost of the cells in view (28 rows of 6 columns on this window).
// kind 0: short texts (they fit, and stay in the string's own buffer: 11 characters), 1: texts of 30
// characters in columns that hold them (a copy of each needs the heap), 2: the same kind of text in
// columns too narrow for it, in every cell. kind 3: the short texts of kind 0 in a tree whose first
// column is wide enough for the deepest node (the same as kind 0 without the elision of that column).
void gridScene(const char* scene, bool tree, int kind)
{
    Harness h(1280.0f, 720.0f);
    BoxLayout* box = h.root()->createChild<BoxLayout>(LayoutDir::Vertical);
    box->setPadding(0.0f);
    auto text = [kind](int row, int col)
    {
        if (kind == 0 || kind == 3) return String("Item ") + String::number(row) + "." + String::number(col);
        return String("Entrevista ") + String::number(row) + " com o cliente " + String::number(col);
    };
    const int columns = 6;
    const float columnWidth = kind == 1 ? 280.0f : 140.0f;
    if (!tree)
    {
        DataGrid* grid = box->createChild<DataGrid>();
        grid->setStretch(1.0f);
        for (int c = 0; c < columns; ++c) grid->addColumn(String("Coluna ") + String::number(c), columnWidth);
        for (int r = 0; r < 5000; ++r)
        {
            ct::Vector<String> cells;
            for (int c = 0; c < columns; ++c) cells.push_back(text(r, c));
            grid->addRow(cells);
        }
    }
    else
    {
        TreeGrid* grid = box->createChild<TreeGrid>();
        grid->setStretch(1.0f);
        for (int c = 0; c < columns; ++c) grid->addColumn(String("Coluna ") + String::number(c), c == 0 && kind == 3 ? 400.0f : columnWidth);
        int n = 0;
        auto cells = [&](int depth)
        {
            ct::Vector<String> v;
            for (int c = 0; c < columns; ++c) v.push_back(text(n, c) + String::number(depth));
            ++n;
            return v;
        };
        for (int a = 0; a < 50; ++a)
        {
            TreeGrid::Node* root = grid->addRoot(cells(0));
            for (int b = 0; b < 20; ++b)
            {
                TreeGrid::Node* child = root->addChild(cells(1));
                for (int d = 0; d < 4; ++d) child->addChild(cells(2));
            }
        }
        grid->rebuild();
    }
    h.relayout();
    h.frames(3);
    float x = 0, y = 0;
    Harness::centre(box->children()[0], x, y);
    h.moveTo(x, y);
    h.wheel(-1250.0f); // 2400 rows down (a notch is two rows)
    h.moveTo(5.0f, 5.0f);
    h.frames(3);
    RUN_IF(scene, "paint_only", 200,
            [&]
            {
                NewFrame();
                h.app.paint(*GetDrawData(), h.font(), nullptr);
                Render();
            });
    RUN_IF(scene, "frame", 200, [&] { h.frame(); });
    // The wheel moving the list a notch (two rows) up and down: a frame each, with update and layout.
    if (wanted(scene, "scroll_frame"))
    {
        h.moveTo(x, y);
        report(scene, "scroll_frame", measure(200,
                [&]
                {
                    static int step = 0;
                    h.wheel((step++ & 1) ? 1.0f : -1.0f);
                }));
    }
    if (wanted(scene, "draw_list_size"))
    {
        const DrawList& dl = GetDrawList();
        printf("%-34s %10u vertices %u indices %u commands\n", scene, static_cast<unsigned>(dl.vertices().size()),
                static_cast<unsigned>(dl.indices().size()), static_cast<unsigned>(dl.commands().size()));
    }
}

// A PropertyGrid of 200 rows (a section, then rows of every kind in turn), the first screenful in view:
// kind 0: short names and values (they fit), 1: names and values too long for their columns.
void propertyScene(const char* scene, int kind)
{
    Harness h(480.0f, 720.0f);
    BoxLayout* box = h.root()->createChild<BoxLayout>(LayoutDir::Vertical);
    box->setPadding(0.0f);
    PropertyGrid* grid = box->createChild<PropertyGrid>();
    grid->setStretch(1.0f);
    auto name = [kind](int i)
    {
        return kind == 0 ? String("Propriedade ") + String::number(i)
                         : String("Propriedade numero ") + String::number(i) + " com um nome bem mais comprido do que a coluna";
    };
    ct::Vector<String> options;
    options.push_back(kind == 0 ? String("Opcao") : String("Uma opcao com um texto bem mais comprido do que a caixa"));
    options.push_back("Outra");
    for (int i = 0; i < 200; ++i)
    {
        switch (i % 10)
        {
            case 0: grid->addSection(name(i)); break;
            case 1: grid->addString(name(i), kind == 0 ? String("valor") : String("um valor de texto bem mais comprido do que a caixa")); break;
            case 2: grid->addFloat(name(i), 0.5f, 0.0f, 1.0f); break;
            case 3: grid->addInt(name(i), 3, 0, 10); break;
            case 4: grid->addBool(name(i), true); break;
            case 5: grid->addColor(name(i), Color(200, 40, 40, 255)); break;
            case 6: grid->addCombo(name(i), options, 0); break;
            case 7: grid->addVec3(name(i), 1.0f, 2.0f, 3.0f, 0.0f, 10.0f); break;
            case 8: grid->addButton(name(i)); break;
            default: grid->addRange(name(i), 2.0f, 6.0f, 0.0f, 10.0f); break;
        }
    }
    h.relayout();
    h.frames(3);
    RUN_IF(scene, "paint_only", 300,
            [&]
            {
                NewFrame();
                h.app.paint(*GetDrawData(), h.font(), nullptr);
                Render();
            });
    RUN_IF(scene, "frame", 300, [&] { h.frame(); });
    if (wanted(scene, "draw_list_size"))
    {
        const DrawList& dl = GetDrawList();
        printf("%-34s %10u vertices %u indices %u commands\n", scene, static_cast<unsigned>(dl.vertices().size()),
                static_cast<unsigned>(dl.indices().size()), static_cast<unsigned>(dl.commands().size()));
    }
}

// What an input event costs on top of an idle frame, and what it allocates: the pointer moving over widgets
// that react (a button, a slider, a list, a grid, a text field) and over one that does not (a label), and
// keys in a text field, a text editor and a list. Every figure is a whole frame (the update with the event,
// the layout it asks for and the paint), so the idle frame of the same window is the zero.
void inputScene()
{
    Harness h(900.0f, 700.0f);
    BoxLayout* box = h.root()->createChild<BoxLayout>(LayoutDir::Vertical);
    Label* label = box->createChild<Label>("Um texto que nao faz nada");
    Button* button = box->createChild<Button>("Botao");
    Slider* slider = box->createChild<Slider>(0.0f, 1.0f, 0.3f);
    TextInput* field = box->createChild<TextInput>("um campo de texto com bastante texto dentro");
    ComboBox* combo = box->createChild<ComboBox>();
    combo->addItem("um");
    combo->addItem("dois");
    String doc;
    for (int i = 0; i < 40; ++i) doc += String("uma linha de texto numero ") + String::number(i) + " do documento\n";
    TextEdit* editor = box->createChild<TextEdit>(doc);
    editor->setStretch(1.0f);
    ListBox* list = box->createChild<ListBox>();
    for (int i = 0; i < 1000; ++i) list->addItem(String("Item ") + String::number(i));
    list->setStretch(1.0f);
    DataGrid* grid = box->createChild<DataGrid>();
    for (int c = 0; c < 4; ++c) grid->addColumn(String("Coluna ") + String::number(c), 120.0f);
    for (int r = 0; r < 1000; ++r) grid->addRow({ String::number(r), "b", "c", "d" });
    grid->setStretch(1.0f);
    h.relayout();
    h.frames(5);
    RUN_IF("input", "idle_frame", 300, [&] { h.frame(); });
    if (wanted("input", "trace_idle_frame"))
    {
        // one idle frame of this window, every allocation with its call stack (--only=trace_idle_frame)
        gTraceAllocs = true;
        h.frame();
        gTraceAllocs = false;
    }
    // the pointer moving over a widget: a step of a pixel each frame, back and forth
    auto sweep = [&](const char* metric, Widget* w)
    {
        if (!wanted("input", metric)) return;
        const Rect r = w->absoluteRect();
        const float y = r.y + (r.h > 40.0f ? 40.0f : r.h * 0.5f);
        h.moveTo(r.x + 20.0f, y);
        h.frames(2);
        int step = 0;
        report("input", metric, measure(300,
                [&]
                {
                    step = (step + 1) % 60;
                    h.moveTo(r.x + 20.0f + static_cast<float>(step < 30 ? step : 60 - step), y);
                }));
    };
    sweep("move_label", label);
    sweep("move_button", button);
    sweep("move_slider", slider);
    sweep("move_textinput", field);
    sweep("move_combo", combo);
    sweep("move_textedit", editor);
    sweep("move_list", list);
    sweep("move_datagrid", grid);
    // keys
    if (wanted("input", "key_textinput"))
    {
        h.clickWidget(field);
        h.frames(2);
        int n = 0;
        report("input", "key_textinput", measure(300, [&] { h.key((n++ & 1) ? Key::Right : Key::Left); }));
        report("input", "type_textinput", measure(300,
                [&]
                {
                    h.type("a");
                    h.key(Key::Backspace);
                }));
    }
    if (wanted("input", "key_textedit"))
    {
        h.clickWidget(editor);
        h.frames(2);
        int n = 0;
        report("input", "key_textedit", measure(300, [&] { h.key((n++ & 1) ? Key::Right : Key::Left); }));
        report("input", "type_textedit", measure(300,
                [&]
                {
                    h.type("a");
                    h.key(Key::Backspace);
                }));
    }
    if (wanted("input", "key_list"))
    {
        h.clickWidget(list);
        h.frames(2);
        int n = 0;
        report("input", "key_list", measure(300, [&] { h.key((n++ & 1) ? Key::Down : Key::Up); }));
    }
    if (wanted("input", "wheel_list"))
    {
        float x = 0, y = 0;
        Harness::centre(list, x, y);
        h.moveTo(x, y);
        int n = 0;
        report("input", "wheel_list", measure(300, [&] { h.wheel((n++ & 1) ? 1.0f : -1.0f); }));
    }
}

// Text fields with a lot of text: a document of 20000 lines, one line of 200000 characters, a single-line
// field with 100000: the frame, a letter typed, a key, and a big paste (what the clipboard gives).
void bigTextScene()
{
    {
        Harness h(900.0f, 600.0f);
        BoxLayout* box = h.root()->createChild<BoxLayout>(LayoutDir::Vertical);
        String doc;
        for (int i = 0; i < 20000; ++i) doc += String("linha numero ") + String::number(i) + " com um texto razoavel para ter largura\n";
        TextEdit* editor = box->createChild<TextEdit>(doc);
        editor->setStretch(1.0f);
        h.relayout();
        h.frames(3);
        h.clickWidget(editor);
        h.key(Key::Home, false, true); // Ctrl+Home: the start
        h.frames(2);
        RUN_IF("bigtext", "doc20000_frame", 100, [&] { h.frame(); });
        RUN_IF("bigtext", "doc20000_type", 20, [&] { h.type("a"); });
        RUN_IF("bigtext", "doc20000_key_down", 50, [&] { h.key(Key::Down); });
        RUN_IF("bigtext", "doc20000_key_pagedown", 50, [&] { h.key(Key::PageDown); });
        RUN_IF("bigtext", "doc20000_wheel", 50,
                [&]
                {
                    static int n = 0;
                    h.wheel((n++ & 1) ? 3.0f : -3.0f);
                });
        // paste: the clipboard holds a megabyte of text
        if (wanted("bigtext", "doc20000_paste_1MB"))
        {
            String big;
            for (int i = 0; i < 16000; ++i) big += "uma linha colada com uns sessenta e tal caracteres de texto\n";
            clipboardText() = big;
            h.key(Key::Home, false, true);
            report("bigtext", "doc20000_paste_1MB", measure(1, [&] { h.key(Key::V, false, true); }));
        }
    }
    {
        Harness h(900.0f, 300.0f);
        BoxLayout* box = h.root()->createChild<BoxLayout>(LayoutDir::Vertical);
        String line;
        for (int i = 0; i < 20000; ++i) line += "dez letras";
        TextEdit* editor = box->createChild<TextEdit>(line);
        editor->setStretch(1.0f);
        h.relayout();
        h.frames(3);
        h.clickWidget(editor);
        h.key(Key::End);
        h.frames(2);
        RUN_IF("bigtext", "line200000_frame", 20, [&] { h.frame(); });
        RUN_IF("bigtext", "line200000_type", 10, [&] { h.type("a"); });
        RUN_IF("bigtext", "line200000_key_left", 20, [&] { h.key(Key::Left); });
    }
    {
        // The same very long line in each language: { file, what is repeated }
        static const struct
        {
            const char *name, *file, *piece;
        } languages[] = { { "code", "a.cpp", "a = b * 7;" }, { "cs", "a.cs", "a = b * 7;" }, { "java", "a.java", "a = b * 7;" }, { "py", "a.py", "a = b * 7;" },
            { "lua", "a.lua", "a = b * 7;" }, { "js", "a.js", "a = b * 7;" } };
        for (const auto& language: languages)
        {
            char frame[64], type[64], left[64];
            snprintf(frame, sizeof frame, "%s200000_frame", language.name);
            snprintf(type, sizeof type, "%s200000_type", language.name);
            snprintf(left, sizeof left, "%s200000_key_left", language.name);
            char full[96];
            snprintf(full, sizeof full, "bigtext/%s200000", language.name);
            if (gOnly && !strstr(full, gOnly) && !strstr(gOnly, full + 8)) continue;
            Harness h(900.0f, 300.0f);
            CodeEditor* editor = h.root()->createChild<CodeEditor>();
            editor->setHighlighterForFile(language.file);
            String line;
            for (int i = 0; i < 20000; ++i) line += language.piece;
            editor->setText(line);
            h.relayout();
            h.frames(3);
            h.click(400.0f, 10.0f);
            h.key(Key::End);
            h.frames(2);
            RUN_IF("bigtext", frame, 10, [&] { h.frame(); });
            RUN_IF("bigtext", type, 5, [&] { h.type("a"); });
            RUN_IF("bigtext", left, 5, [&] { h.key(Key::Left); });
        }
    }
    {
        Harness h(900.0f, 200.0f);
        BoxLayout* box = h.root()->createChild<BoxLayout>(LayoutDir::Vertical);
        String line;
        for (int i = 0; i < 10000; ++i) line += "dez letras";
        TextInput* field = box->createChild<TextInput>(line);
        h.relayout();
        h.frames(3);
        h.clickWidget(field);
        h.key(Key::End);
        h.frames(2);
        RUN_IF("bigtext", "field100000_frame", 20, [&] { h.frame(); });
        RUN_IF("bigtext", "field100000_type", 10, [&] { h.type("a"); });
        RUN_IF("bigtext", "field100000_key_left", 20, [&] { h.key(Key::Left); });
    }
}

// The widgets that draw by stepping through a range with a loop (grid lines, ticks, rulers), as one idle frame each
// on a window of 1280x720: what a change to those loops costs (the frame, with every other widget the same).
void loopScenes()
{
    {
        Harness h(1280.0f, 720.0f);
        BoxLayout* box = h.root()->createChild<BoxLayout>(LayoutDir::Vertical);
        PianoRoll* roll = box->createChild<PianoRoll>();
        roll->setStretch(1.0f);
        roll->setPitchRange(36, 96);
        for (int i = 0; i < 200; ++i) roll->addNote(40 + (i * 7) % 50, static_cast<float>(i) * 0.5f, 0.5f + 0.25f * static_cast<float>(i % 4));
        roll->setTimeRange(0.0f, 32.0f);
        h.relayout();
        h.frames(3);
        RUN_IF("loops", "pianoroll_32_beats", 300, [&] { h.frame(); });
        roll->setTimeRange(0.0f, 400.0f);
        h.frames(3);
        RUN_IF("loops", "pianoroll_400_beats", 300, [&] { h.frame(); });
    }
    // Many notes (round 6): a roll with more notes than half the cells it shows draws what they cover, and the lane one bar for
    // each pixel column, so a frame is bounded by the pixels and not by the notes. 3000 notes in 32 beats are an ordinary roll
    // (drawn note by note, as always); 200000 notes in 400 beats cover every row; the same with the lane on; and 100000 notes
    // far out of view next to the 200 of the roll above, which is the pass over notes that are not seen.
    {
        Harness h(1280.0f, 720.0f);
        BoxLayout* box = h.root()->createChild<BoxLayout>(LayoutDir::Vertical);
        PianoRoll* roll = box->createChild<PianoRoll>();
        roll->setStretch(1.0f);
        roll->setPitchRange(36, 96);
        for (int i = 0; i < 3000; ++i) roll->addNote(40 + (i * 7) % 50, static_cast<float>(i) * (32.0f / 3000.0f), 0.5f + 0.25f * static_cast<float>(i % 4));
        roll->setTimeRange(0.0f, 32.0f);
        h.relayout();
        h.frames(3);
        RUN_IF("loops", "pianoroll_3000_notes_32_beats", 100, [&] { h.frame(); });
    }
    {
        Harness h(1280.0f, 720.0f);
        BoxLayout* box = h.root()->createChild<BoxLayout>(LayoutDir::Vertical);
        PianoRoll* roll = box->createChild<PianoRoll>();
        roll->setStretch(1.0f);
        roll->setPitchRange(36, 96);
        for (int i = 0; i < 200000; ++i) roll->addNote(40 + (i * 7) % 50, static_cast<float>(i) * 0.002f, 0.25f + 0.25f * static_cast<float>(i % 4), 0.1f + 0.1f * static_cast<float>(i % 9));
        roll->setTimeRange(0.0f, 400.0f);
        h.relayout();
        h.frames(2);
        RUN_IF("loops", "pianoroll_200000_notes", 3, [&] { h.frame(); });
        roll->setShowVelocityLane(true);
        h.frames(2);
        RUN_IF("loops", "pianoroll_200000_notes_lane", 3, [&] { h.frame(); });
    }
    {
        Harness h(1280.0f, 720.0f);
        BoxLayout* box = h.root()->createChild<BoxLayout>(LayoutDir::Vertical);
        PianoRoll* roll = box->createChild<PianoRoll>();
        roll->setStretch(1.0f);
        roll->setPitchRange(36, 96);
        for (int i = 0; i < 200; ++i) roll->addNote(40 + (i * 7) % 50, static_cast<float>(i) * 0.5f, 0.5f + 0.25f * static_cast<float>(i % 4));
        for (int i = 0; i < 100000; ++i) roll->addNote(40 + (i * 7) % 50, 1000.0f + static_cast<float>(i), 0.5f);
        roll->setTimeRange(0.0f, 32.0f);
        h.relayout();
        h.frames(3);
        RUN_IF("loops", "pianoroll_100000_notes_out_of_view", 20, [&] { h.frame(); });
    }
}

// Many children, rows, nodes or cells, most of them out of the view.
class BenchModel : public AbstractItemModel
{
public:
    int rowCount(const ModelIndex&) const override { return 10000; }
    int columnCount(const ModelIndex&) const override { return 4; }
    String data(const ModelIndex& index, ItemRole) const override
    {
        char text[64];
        snprintf(text, sizeof text, "A cell of row %d and column %d", index.row(), index.column());
        return String(text);
    }
};

void manyScenes()
{
    {
        Harness h(500.0f, 700.0f);
        ListWidget* list = h.root()->createChild<ListWidget>();
        auto fill = [&]
        {
            for (int i = 0; i < 10000; ++i) list->addRow<Label>(String("Row ") + String::number(i));
            h.relayout();
        };
        fill();
        h.frames(3);
        RUN_IF("many", "list10000_frame", 100, [&] { h.frame(); });
        RUN_IF("many", "list10000_relayout", 20, [&] { h.relayout(); });
        int n = 0;
        RUN_IF("many", "list10000_hover", 100, [&] { h.moveTo(100.0f, 100.0f + static_cast<float>(n++ % 400)); });
        if (wanted("many", "list10000_clear"))
        {
            Result r;
            for (int rep = 0; rep < gReps; ++rep)
            {
                const double t0 = cpuUs();
                list->clearRows();
                h.frame();
                const double dt = cpuUs() - t0;
                if (dt < r.bestUs) r.bestUs = dt;
                fill();
            }
            report("many", "list10000_clear", r);
        }
        if (wanted("many", "list10000_remove_first"))
            report("many", "list10000_remove_first", measure(20, [&] { list->removeRow(0); }));
    }
    {
        Harness h(500.0f, 700.0f);
        ScrollView* view = h.root()->createChild<ScrollView>();
        BoxLayout* box = view->setContent<BoxLayout>(LayoutDir::Vertical);
        Label* first = nullptr;
        for (int i = 0; i < 10000; ++i)
        {
            Label* l = box->createChild<Label>(String("Label ") + String::number(i));
            if (!first) first = l;
        }
        h.relayout();
        h.frames(3);
        RUN_IF("many", "scroll10000_frame", 100, [&] { h.frame(); });
        RUN_IF("many", "scroll10000_relayout", 20, [&] { h.relayout(); });
        int n = 0;
        RUN_IF("many", "scroll10000_settext_wider", 20,
                [&]
                {
                    first->setText(++n & 1 ? "Label" : "Label of another width");
                    h.frame();
                });
        RUN_IF("many", "scroll10000_hover", 100, [&] { h.moveTo(100.0f, 100.0f + static_cast<float>(n++ % 400)); });
    }
    for (int count: { 200, 2000 })
    {
        Harness h(1280.0f, 720.0f);
        NodeEditor* nodes = h.root()->createChild<NodeEditor>();
        int before = 0;
        for (int i = 0; i < count; ++i)
        {
            const int id = nodes->addNode(String("Node ") + String::number(i), static_cast<float>(i % 40) * 220.0f, static_cast<float>(i / 40) * 160.0f);
            nodes->addPin(id, "A", PinDir::Input, PinType::Float);
            nodes->addPin(id, "B", PinDir::Input, PinType::Float);
            nodes->addPin(id, "Result", PinDir::Output, PinType::Float);
            if (i > 0) nodes->addLink(before, 2, id, 0);
            before = id;
        }
        h.relayout();
        h.frames(3);
        const char* name = count == 200 ? "nodes200_frame" : "nodes2000_frame";
        RUN_IF("many", name, 50, [&] { h.frame(); });
        int n = 0;
        RUN_IF("many", count == 200 ? "nodes200_hover" : "nodes2000_hover", 50, [&] { h.moveTo(100.0f + static_cast<float>(n++ % 900), 300.0f); });
    }
    {
        Harness h(900.0f, 700.0f);
        BenchModel model;
        DataGrid* grid = h.root()->createChild<DataGrid>();
        grid->setModel(&model);
        h.relayout();
        h.frames(3);
        RUN_IF("many", "gridmodel_frame", 100, [&] { h.frame(); });
        int n = 0;
        RUN_IF("many", "gridmodel_hover", 100, [&] { h.moveTo(100.0f, 100.0f + static_cast<float>(n++ % 400)); });
        grid->setModel(nullptr);
    }
}

// The widgets that hold data, each with a lot of it: an idle frame, a pointer over it, the wheel, and a relayout.
template<typename Make>
void heavyScene(const char* name, Make make)
{
    const char* const kinds[] = { "frame", "hover", "wheel", "relayout" };
    char labels[4][64];
    bool any = false;
    for (int i = 0; i < 4; ++i)
    {
        snprintf(labels[i], sizeof labels[i], "%s_%s", name, kinds[i]);
        any = any || wanted("heavy", labels[i]);
    }
    if (!any) return;
    Harness h(900.0f, 700.0f);
    make(h);
    h.relayout();
    h.frames(3);
    h.moveTo(300.0f, 300.0f);
    h.frames(20);
    int n = 0;
    RUN_IF("heavy", labels[0], 10, [&] { h.frame(); });
    RUN_IF("heavy", labels[1], 10, [&] { h.moveTo(300.0f, 200.0f + static_cast<float>(n++ % 300)); });
    RUN_IF("heavy", labels[2], 10, [&] { h.wheel(n++ % 2 ? 1.0f : -1.0f); });
    RUN_IF("heavy", labels[3], 5, [&] { h.relayout(); });
}

template<typename Tree>
void fillTree(Tree* w, int groups)
{
    for (int i = 0; i < groups; ++i)
    {
        TreeNode* r = w->addRoot(String("Group ") + String::number(i));
        for (int k = 0; k < 100; ++k) r->addChild(String("Node ") + String::number(k));
        r->setExpanded(true);
    }
}

void heavyScenes()
{
    const auto text = [](const char* what, int i) { return String(what) + " " + String::number(i); };
    heavyScene("listbox_100k", [&](Harness& h) { ListBox* w = h.root()->createChild<ListBox>(); for (int i = 0; i < 100000; ++i) w->addItem(text("Item", i)); });
    heavyScene("treeview_50k", [&](Harness& h) { fillTree(h.root()->createChild<TreeView>(), 500); });
    heavyScene("outliner_20k", [&](Harness& h) { fillTree(h.root()->createChild<Outliner>(), 200); });
    heavyScene("console_50k",
            [&](Harness& h)
            {
                ConsoleWidget* w = h.root()->createChild<ConsoleWidget>();
                w->setMaxLines(50000);
                for (int i = 0; i < 50000; ++i) w->log(LogLevel::Info, text("A line of the log, number", i));
            });
    heavyScene("waveform_4M",
            [&](Harness& h)
            {
                ct::Vector<float> v;
                v.resize(4000000);
                for (size_t i = 0; i < v.size(); ++i) v[i] = static_cast<float>(i % 200) * 0.01f - 1.0f;
                h.root()->createChild<WaveformView>()->setSamples(v.data(), static_cast<int>(v.size()));
            });
    heavyScene("curve_20k_keys",
            [&](Harness& h)
            {
                CurveEditor* w = h.root()->createChild<CurveEditor>();
                const int c = w->addCurve("c", Color(255, 0, 0, 255));
                for (int i = 0; i < 20000; ++i) w->addKey(c, static_cast<float>(i) * 0.0001f, static_cast<float>(i % 10) * 0.1f);
            });
    heavyScene("timeline_100k_keys",
            [&](Harness& h)
            {
                Timeline* w = h.root()->createChild<Timeline>();
                for (int t = 0; t < 20; ++t)
                {
                    w->addTrack("Track", TrackKind::Video);
                    for (int i = 0; i < 5000; ++i) w->addKeyframe(t, i * 0.1);
                }
                w->setTimeRange(0.0, 500.0);
            });
    heavyScene("plot_200k",
            [&](Harness& h)
            {
                PlotWidget* w = h.root()->createChild<PlotWidget>();
                ct::Vector<float> v;
                for (int i = 0; i < 200000; ++i) v.push_back(sinf(static_cast<float>(i) * 0.001f));
                w->setPoints(w->addSeries("s", Color(255, 0, 0, 255)), v);
            });
    heavyScene("propgrid_5000",
            [&](Harness& h)
            {
                PropertyGrid* w = h.root()->createChild<PropertyGrid>();
                for (int i = 0; i < 5000; ++i)
                {
                    if (i % 20 == 0) w->addSection(text("Section", i));
                    w->addFloat(text("Value", i), 1.5f, 0.0f, 10.0f);
                }
            });
    heavyScene("thumbnails_20k", [&](Harness& h) { ThumbnailGrid* w = h.root()->createChild<ThumbnailGrid>(); for (int i = 0; i < 20000; ++i) w->addItem(text("Picture", i)); });
    heavyScene("assets_20k",
            [&](Harness& h)
            {
                AssetBrowser* w = h.root()->createChild<AssetBrowser>();
                for (int i = 0; i < 20000; ++i)
                {
                    AssetItem it;
                    it.name = text("Asset", i);
                    w->addItem(it);
                }
            });
    heavyScene("states_1000",
            [&](Harness& h)
            {
                StateMachineEditor* w = h.root()->createChild<StateMachineEditor>();
                for (int i = 0; i < 1000; ++i)
                {
                    w->addState(text("State", i), static_cast<float>(i % 40) * 200.0f, static_cast<float>(i / 40) * 90.0f);
                    if (i) w->addTransition(i - 1, i);
                }
            });
    heavyScene("tabs_500", [&](Harness& h) { TabLayout* w = h.root()->createChild<TabLayout>(); for (int i = 0; i < 500; ++i) w->addTab<Label>(text("Tab", i), "page"); });
    heavyScene("steps_64x256", [&](Harness& h) { StepSequencer* w = h.root()->createChild<StepSequencer>(64, 256); for (int i = 0; i < 64 * 256; i += 3) w->setStep(i / 256, i % 256, 0.7f); });
    heavyScene("equalizer_24", [&](Harness& h) { EqualizerCurve* w = h.root()->createChild<EqualizerCurve>(); for (int i = 0; i < 24; ++i) { EqBand b; b.frequency = 40.0f * static_cast<float>(i + 1); b.gain = 3.0f; w->addBand(b); } });
    heavyScene("dock_200_tabs", [&](Harness& h) { DockPanel* w = h.root()->createChild<DockPanel>(); for (int i = 0; i < 200; ++i) w->addPanel<Label>(text("Panel", i), "x"); w->showPanel(text("Panel", 150)); });
    heavyScene("flow_5000", [&](Harness& h) { FlowLayout* w = h.root()->createChild<ScrollView>()->setContent<FlowLayout>(); for (int i = 0; i < 5000; ++i) w->createChild<Button>(text("B", i)); });
    heavyScene("richtext_5000",
            [&](Harness& h)
            {
                String md;
                for (int i = 0; i < 5000; ++i) md += text("Some **bold** text and a [link](x), paragraph", i) + "\n\n";
                h.root()->createChild<RichText>()->setMarkdown(md);
            });
    heavyScene("histogram_1M",
            [&](Harness& h)
            {
                ct::Vector<float> v;
                for (int i = 0; i < 1000000; ++i) v.push_back(static_cast<float>((i * 37) % 1000));
                h.root()->createChild<HistogramWidget>()->setData(v);
            });
}

// The Chart with many points: one idle frame (the chart repaints everything it has), a mouse move over it (the frame and
// the search for the point under the pointer), and the cost of giving it the data (a copy of the numbers) and of binning a
// histogram. Only the calls that exist with floats, so that the same source measures a Chart that stores floats and one
// that stores doubles.
void chartScenes()
{
    const int n = 100000;
    ct::Vector<float> xs, ys, samples;
    for (int i = 0; i < n; ++i)
    {
        xs.push_back(static_cast<float>(i) * 0.01f);
        ys.push_back(50.0f * sinf(static_cast<float>(i) * 0.001f) + static_cast<float>(i % 7));
        samples.push_back(static_cast<float>((i * 37) % 1000) * 0.1f);
    }
    {
        Harness h(900.0f, 500.0f);
        Chart* c = h.root()->createChild<Chart>();
        c->plot(xs, ys, String("signal"));
        h.relayout();
        h.frames(3);
        RUN_IF("chart", "line_100k_frame", 20, [&] { h.frame(); });
        const Rect r = c->plotRect();
        RUN_IF("chart", "line_100k_hover", 20, [&] { h.moveTo(r.x + r.w * 0.5f, r.y + r.h * 0.5f); });
        RUN_IF("chart", "line_100k_new_data", 20, [&] { c->setSeriesValues(0, ys); h.frame(); });
        RUN_IF("chart", "line_100k_set_values", 20, [&] { c->setSeriesValues(0, ys); });
        RUN_IF("chart", "line_100k_set_xs", 20, [&] { c->setSeriesX(0, xs); });
    }
    {
        Harness h(900.0f, 500.0f);
        Chart* c = h.root()->createChild<Chart>();
        ct::Vector<float> fewX, fewY;
        for (int i = 0; i < 20000; ++i)
        {
            fewX.push_back(xs[static_cast<size_t>(i)]);
            fewY.push_back(ys[static_cast<size_t>(i)]);
        }
        c->scatter(fewX, fewY, String("points"));
        h.relayout();
        h.frames(3);
        RUN_IF("chart", "scatter_20k_frame", 10, [&] { h.frame(); });
        RUN_IF("chart", "scatter_20k_new_data", 10, [&] { c->setSeriesValues(0, fewY); h.frame(); });
    }
    {
        Harness h(900.0f, 500.0f);
        Chart* c = h.root()->createChild<Chart>();
        ct::Vector<String> names;
        ct::Vector<float> heights;
        for (int i = 0; i < 1000; ++i)
        {
            names.push_back(String("c") + String::number(i));
            heights.push_back(static_cast<float>((i * 13) % 97));
        }
        c->bars(names, heights, String("bars"));
        h.relayout();
        h.frames(3);
        RUN_IF("chart", "bars_1000_frame", 20, [&] { h.frame(); });
    }
    {
        Harness h(900.0f, 500.0f);
        Chart* c = h.root()->createChild<Chart>();
        c->hist(samples, 40, String("hist"));
        h.relayout();
        h.frames(3);
        RUN_IF("chart", "hist_100k_frame", 20, [&] { h.frame(); });
        int k = 0;
        RUN_IF("chart", "hist_100k_rebin", 20, [&] { c->setBins(40 + (++k & 1)); });
    }
    {
        // the small charts of an ordinary window: what the Chart costs when it has little to draw
        Harness h(900.0f, 500.0f);
        Chart* c = h.root()->createChild<Chart>();
        ct::Vector<float> a, b;
        for (int i = 0; i < 100; ++i)
        {
            a.push_back(static_cast<float>(i));
            b.push_back(static_cast<float>((i * 7) % 31));
        }
        c->plot(a, b, String("small"));
        h.relayout();
        h.frames(3);
        RUN_IF("chart", "line_100_frame", 200, [&] { h.frame(); });
        ct::Vector<String> names;
        ct::Vector<float> heights;
        for (int i = 0; i < 12; ++i)
        {
            names.push_back(String("m") + String::number(i));
            heights.push_back(static_cast<float>(10 + (i * 5) % 17));
        }
        c->bars(names, heights, String("bars"));
        h.frames(3);
        RUN_IF("chart", "bars_12_frame", 200, [&] { h.frame(); });
        c->pie(names, heights);
        h.frames(3);
        RUN_IF("chart", "pie_12_frame", 200, [&] { h.frame(); });
    }
}

// The vertices, indices and commands of the draw list folded into a checksum (FNV-1a).
void mixDrawList(const DrawList& dl, unsigned long long& hv)
{
    auto mix = [&hv](const void* p, size_t n)
    {
        const unsigned char* b = static_cast<const unsigned char*>(p);
        for (size_t i = 0; i < n; ++i) hv = (hv ^ b[i]) * 1099511628211ull;
    };
    mix(dl.vertices().data(), dl.vertices().size() * sizeof(DrawVertex));
    mix(dl.indices().data(), dl.indices().size() * sizeof(uint32_t));
    for (size_t i = 0; i < dl.commands().size(); ++i)
    {
        const DrawCmd& c = dl.commands()[i];
        mix(&c.indexOffset, sizeof c.indexOffset);
        mix(&c.indexCount, sizeof c.indexCount);
        mix(&c.clip, sizeof c.clip);
    }
}

} // namespace

int main(int argc, char** argv)
{
    bool traceIdle = false, profile = false, hashOnly = false;
    for (int i = 1; i < argc; ++i)
    {
        if (!strncmp(argv[i], "--reps=", 7)) gReps = atoi(argv[i] + 7);
        else if (!strncmp(argv[i], "--scale=", 8))
            gScale = static_cast<float>(atof(argv[i] + 8));
        else if (!strncmp(argv[i], "--only=", 7))
            gOnly = argv[i] + 7;
        else if (!strcmp(argv[i], "--trace-allocs"))
            traceIdle = true;
        else if (!strcmp(argv[i], "--profile"))
            profile = true;
        else if (!strcmp(argv[i], "--profile-only"))
            gProfileMeasure = true;
        else if (!strcmp(argv[i], "--hash"))
            hashOnly = true;
    }
    if (traceIdle)
    {
        // One idle frame of the editor window, every allocation with its call stack.
        Harness h(1600.0f, 900.0f);
        EditorTree ed;
        ed.build(h, 300);
        h.relayout();
        h.frames(5);
        gTraceAllocs = true;
        h.frame();
        gTraceAllocs = false;
        shutdown();
        return 0;
    }
    if (hashOnly)
    {
        // A checksum of what the frames of the editor window draw (vertices, indices, commands): the
        // same before and after a change that is only meant to make drawing faster.
        for (int clips = 300; clips <= 3000; clips *= 10)
        {
            Harness h(1600.0f, 900.0f);
            EditorTree ed;
            ed.build(h, clips);
            h.relayout();
            h.frames(5);
            h.clickWidget(ed.notes);
            h.frame();
            ed.menuBar->openMenu(1);
            h.frames(3);
            const DrawList& dl = GetDrawList();
            unsigned long long hv = 1469598103934665603ull;
            mixDrawList(dl, hv);
            printf("draw checksum with %d clips: %016llx (%u vertices, %u indices, %u commands)\n", clips, hv,
                    static_cast<unsigned>(dl.vertices().size()), static_cast<unsigned>(dl.indices().size()),
                    static_cast<unsigned>(dl.commands().size()));
        }
        // The piano roll (rows, grid lines, bar numbers, notes, playhead, keys) in a few views and bars: the
        // grid is drawn from a count worked out before the loop, and from the rectangle the paint was given,
        // which must not change what is on the screen. Only views with fewer beats than pixels (a view with
        // more draws every few beats, on purpose).
        {
            const float views[][2] = { { 0.0f, 32.0f }, { 0.0f, 400.0f }, { -5.0f, 20.0f }, { 3.5f, 9.2f }, { 100000.0f, 100040.0f } };
            const int bars[] = { 1, 3, 4, 7 };
            unsigned long long hv = 1469598103934665603ull;
            unsigned vertices = 0, indices = 0, commands = 0;
            int scenes = 0;
            for (const auto& view: views)
                for (int bpb: bars)
                {
                    Harness h(1280.0f, 720.0f);
                    BoxLayout* box = h.root()->createChild<BoxLayout>(LayoutDir::Vertical);
                    PianoRoll* roll = box->createChild<PianoRoll>();
                    roll->setStretch(1.0f);
                    roll->setPitchRange(36, 96);
                    for (int i = 0; i < 200; ++i)
                        roll->addNote(40 + (i * 7) % 50, static_cast<float>(i) * 0.5f - 3.0f, 0.5f + 0.25f * static_cast<float>(i % 4));
                    roll->setTimeRange(view[0], view[1]);
                    roll->setBeatsPerBar(bpb);
                    roll->setPlayhead(view[0] + (view[1] - view[0]) * 0.37f);
                    h.relayout();
                    h.frames(2);
                    const DrawList& dl = GetDrawList();
                    mixDrawList(dl, hv);
                    vertices += static_cast<unsigned>(dl.vertices().size());
                    indices += static_cast<unsigned>(dl.indices().size());
                    commands += static_cast<unsigned>(dl.commands().size());
                    ++scenes;
                }
            printf("draw checksum of the piano roll in %d views: %016llx (%u vertices, %u indices, %u commands)\n", scenes, hv,
                    vertices, indices, commands);
        }
        // The charts (bars with values and a legend, negative bars, a line with numeric x and one over the indices, a scatter,
        // a histogram, a pie and a donut) with titles and axis titles, at two sizes: the geometry of every kind of chart, and
        // the labels of its axes.
        {
            unsigned long long hv = 1469598103934665603ull;
            unsigned vertices = 0, indices = 0, commands = 0;
            int scenes = 0;
            const float sizes[][2] = { { 640.0f, 400.0f }, { 300.0f, 260.0f } };
            for (const auto& size: sizes)
                for (int kind = 0; kind < 8; ++kind)
                {
                    Harness h(size[0], size[1]);
                    Chart* c = h.root()->createChild<Chart>();
                    ct::Vector<String> names;
                    ct::Vector<float> a, b, xs;
                    for (int i = 0; i < 6; ++i)
                    {
                        names.push_back(String("cat") + String::number(i));
                        a.push_back(static_cast<float>((i * 5) % 11) * (kind == 1 ? -1.5f : 1.0f) + 1.0f);
                        b.push_back(static_cast<float>((i * 3) % 7) * 12.5f + 0.25f);
                        xs.push_back(static_cast<float>(i) * 0.75f + 2.0f);
                    }
                    switch (kind)
                    {
                        case 0:
                            c->bars(names, a, String("first"));
                            c->addSeries(String("second"), b);
                            c->setShowValues(true);
                            break;
                        case 1: c->bars(names, a, String("negative")); break;
                        case 2:
                            c->plot(xs, b, String("numeric"));
                            c->plot(xs, a, String("other"));
                            break;
                        case 3: c->plot(ct::Vector<float>(), a, String("indexed")); break;
                        case 4: c->scatter(xs, b, String("scatter")); break;
                        case 5:
                        {
                            ct::Vector<float> samples;
                            for (int i = 0; i < 400; ++i) samples.push_back(static_cast<float>((i * 37) % 101) * 0.37f);
                            c->hist(samples, 9, String("hist"));
                            break;
                        }
                        case 6: c->pie(names, b); break;
                        default: c->donut(names, b); break;
                    }
                    c->setTitle(String("Chart ") + String::number(kind));
                    c->setXAxisTitle(String("x axis"));
                    c->setYAxisTitle(String("y axis"));
                    h.relayout();
                    h.frames(2);
                    const DrawList& dl = GetDrawList();
                    mixDrawList(dl, hv);
                    vertices += static_cast<unsigned>(dl.vertices().size());
                    indices += static_cast<unsigned>(dl.indices().size());
                    commands += static_cast<unsigned>(dl.commands().size());
                    ++scenes;
                }
            printf("draw checksum of the charts in %d scenes: %016llx (%u vertices, %u indices, %u commands)\n", scenes, hv,
                    vertices, indices, commands);
        }
        shutdown();
        return 0;
    }
    if (profile)
    {
        // the idle frame of the editor window with 300 clips, many times, sampled
        Harness h(1600.0f, 900.0f);
        EditorTree ed;
        ed.build(h, 300);
        h.relayout();
        h.frames(5);
        profileStart();
        for (int i = 0; i < 60000; ++i) h.frame();
        profileStop();
        shutdown();
        return 0;
    }
    printf("igui_retained_bench: best of %d, CPU time per iteration\n", gReps);
    if (gOnly && !strncmp(gOnly, "chart", 5))
    {
        // only the chart scenes
        chartScenes();
        shutdown();
        return 0;
    }
    if (gOnly && !strncmp(gOnly, "heavy", 5))
    {
        // only the widgets with a lot of data
        heavyScenes();
        shutdown();
        return 0;
    }
    if (gOnly && !strncmp(gOnly, "loops", 5))
    {
        // only the loop scenes: the other scenes take seconds to build and are not measured then
        loopScenes();
        shutdown();
        return 0;
    }
    struct SampleDump
    {
        ~SampleDump()
        {
            if (gProfileMeasure)
            {
                Dl_info info;
                dladdr(reinterpret_cast<void*>(&profileStart), &info);
                for (unsigned long i = 0; i < gSampleCount; ++i)
                    printf("PC %llx\n", gSamples[i] - static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(info.dli_fbase)));
            }
        }
    } sampleDump;
    if (gOnly && !strncmp(gOnly, "many", 4))
    {
        manyScenes();
        shutdown();
        return 0;
    }
    if (gOnly && !strncmp(gOnly, "bigtext", 7))
    {
        bigTextScene();
        shutdown();
        return 0;
    }
    editorScene("editor300", 300);
    editorScene("editor3000", 3000);
    timelineScene("timeline300", 300);
    timelineScene("timeline3000", 3000);
    widgetCost("label", [](BoxLayout* b, int i) { b->createChild<Label>(String("Parâmetro ") + String::number(i)); });
    widgetCost("label_elide", [](BoxLayout* b, int i) { b->createChild<Label>(String("Parâmetro número ") + String::number(i))->setElide(true); });
    widgetCost("button", [](BoxLayout* b, int i) { b->createChild<Button>(String("Botão ") + String::number(i)); });
    widgetCost("slider", [](BoxLayout* b, int) { b->createChild<Slider>(0.0f, 1.0f, 0.3f); });
    widgetCost("checkbox", [](BoxLayout* b, int i) { b->createChild<CheckBox>(String("Opção ") + String::number(i)); });
    widgetCost("combo", [](BoxLayout* b, int) { b->createChild<ComboBox>()->addItem("Cross dissolve"); });
    widgetCost("textinput", [](BoxLayout* b, int i) { b->createChild<TextInput>(String("texto ") + String::number(i)); });
    widgetCost("panel_empty", [](BoxLayout* b, int) { b->createChild<Panel>(); });
    widgetCost("radiobutton", [](BoxLayout* b, int i) { b->createChild<RadioButton>(String("Opção ") + String::number(i)); });
    widgetCost("switch", [](BoxLayout* b, int i) { b->createChild<Switch>(String("Opção ") + String::number(i)); });
    widgetCost("splitbutton", [](BoxLayout* b, int i) { b->createChild<SplitButton>(String("Acção ") + String::number(i)); });
    widgetCost("collapsible", [](BoxLayout* b, int i) { b->createChild<Collapsible>(String("Secção ") + String::number(i), false); });
    widgetCost("statusbar", [](BoxLayout* b, int i) { b->createChild<StatusBar>()->setText(String("Pronto ") + String::number(i)); });
    widgetCost("spinbox", [](BoxLayout* b, int) { b->createChild<SpinBox>(); });
    widgetCost("breadcrumbs",
            [](BoxLayout* b, int)
            {
                ct::Vector<String> path;
                path.push_back("Projecto");
                path.push_back("Média");
                path.push_back("Clips");
                b->createChild<Breadcrumbs>()->setPath(path);
            });
    widgetCost("progressbar", [](BoxLayout* b, int i) { b->createChild<ProgressBar>()->setText(String("Passo ") + String::number(i)); });
    widgetCost("spinslider", [](BoxLayout* b, int i) { b->createChild<SpinSlider>()->setLabel(String("Ganho ") + String::number(i)); });
    widgetCost("tablayout",
            [](BoxLayout* b, int i)
            {
                TabLayout* t = b->createChild<TabLayout>();
                t->addTab<Panel>(String("Separador ") + String::number(i));
                t->addTab<Panel>("Outro");
            });
    widgetCost("listbox",
            [](BoxLayout* b, int i)
            {
                ListBox* l = b->createChild<ListBox>();
                l->addItem(String("Item ") + String::number(i));
            });
    widgetCost("assetbrowser",
            [](BoxLayout* b, int i)
            {
                AssetBrowser* a = b->createChild<AssetBrowser>();
                a->setStretch(1.0f);
                a->setPath(String("/projecto/media/clips/") + String::number(i));
                AssetItem item;
                item.name = "clip.mp4";
                a->addItem(item);
            });
    widgetCost("console",
            [](BoxLayout* b, int i)
            {
                ConsoleWidget* c = b->createChild<ConsoleWidget>();
                c->setStretch(1.0f);
                c->log(LogLevel::Info, String("Linha de registo ") + String::number(i));
            });
    widgetCost("searchbar", [](BoxLayout* b, int i) { b->createChild<SearchBar>()->setText(String("busca ") + String::number(i)); });
    softRasterScene();
    textScene();
    gridScene("datagrid_short", false, 0);
    gridScene("datagrid_fit", false, 1);
    gridScene("datagrid_long", false, 2);
    gridScene("treegrid_short", true, 0);
    gridScene("treegrid_fit", true, 1);
    gridScene("treegrid_long", true, 2);
    gridScene("treegrid_short_wide", true, 3);
    propertyScene("propgrid_short", 0);
    propertyScene("propgrid_long", 1);
    inputScene();
    bigTextScene();
    loopScenes();
    chartScenes();
    manyScenes();
    heavyScenes();
    shutdown();
    return 0;
}
