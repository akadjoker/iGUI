// G3, section 4: the monkey. The stages of the SDL2 gallery (examples/sdl2_original_widgets) driven like a user would, with seeded random
// input: clicks, double clicks, drags (some of them cut short by a resize, a stage switch, a key, the theme), right clicks, keys with
// modifiers, text of every shape, the wheel, file drops, resizes (to nothing too), stage switches with every transition, idle time.
// After every frame: the widget tree is consistent (parents and children agree, no widget twice, rectangles that are numbers), the focus,
// the popup's owner and the drag source are widgets that are alive, the draw data is well formed, no frame takes longer than a ceiling,
// and now and then, when the program is left alone, the heap requests per frame are zero. A sanitizer report ends the run by itself.
//
// Each seed runs in a process of its own (fork), recording its events in memory the parent can read after a crash: a seed that fails is
// reduced (delta debugging, the candidates run in processes of their own) to the shortest list of events that still fails, printed in the
// format the seed files use. Files of tests/monkey_seeds/*.events are failing seeds that were reduced and kept: they are replayed first and
// must pass.
//
//   igui_g3_monkey_tests [--seeds N] [--frames N] [--first SEED] [--no-reduce] [--replay FILE] [--selftest] [--out DIR]
//   defaults: 3 seeds, 2000 frames (a sanitizer build: an eighth of them). The full run: --seeds 20 --frames 100000.

#define IGUI_ALLOC_COUNTER_LIVE 1
#include "AllocCounter.hpp"
#include "G3IdleFixtures.hpp"
#include "RetainedHarness.hpp"
#include "ScratchDir.hpp"

#include <igui/widgets/Widgets.hpp>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

using namespace rh;

void registerDemoStage(ig::retained::WidgetApp& app);
void registerMenuStage(ig::retained::WidgetApp& app);
void registerBasicStage(ig::retained::WidgetApp& app);
void registerControlsStage(ig::retained::WidgetApp& app);
void registerScrollStage(ig::retained::WidgetApp& app);
void registerInputsStage(ig::retained::WidgetApp& app);
void registerMenusStage(ig::retained::WidgetApp& app);
void registerDialogsStage(ig::retained::WidgetApp& app);
void registerDockStage(ig::retained::WidgetApp& app);
void registerPropertiesStage(ig::retained::WidgetApp& app);
void registerEditorStage(ig::retained::WidgetApp& app);
void registerNodeStage(ig::retained::WidgetApp& app);
void registerTimelineStage(ig::retained::WidgetApp& app);
void registerGizmosStage(ig::retained::WidgetApp& app);
void registerToolsStage(ig::retained::WidgetApp& app);
void registerGalleryStage(ig::retained::WidgetApp& app);
void registerSpecialtyStage(ig::retained::WidgetApp& app);
void registerVideoStage(ig::retained::WidgetApp& app);
void registerSideTabsStage(ig::retained::WidgetApp& app);

namespace
{

bool sanitizedBuild()
{
#if defined(__SANITIZE_ADDRESS__)
    return true;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
    return true;
#else
    return false;
#endif
#else
    return false;
#endif
}

// The CPU time of the process: a frame that waited for the machine (the monkey runs niced beside other work) is not a slow frame.
double cpuNow()
{
    timespec t;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return static_cast<double>(t.tv_sec) + static_cast<double>(t.tv_nsec) * 1e-9;
}

double now()
{
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<double>(t.tv_sec) + static_cast<double>(t.tv_nsec) * 1e-9;
}

const char* const kStages[] = {"demo", "menu", "basic", "controls", "scroll", "inputs", "menus", "dialogs", "dock", "properties", "editor", "nodes",
        "timeline", "gizmos", "tools", "gallery", "specialty", "video", "sidetabs", "collapsible"};
constexpr int kStageCount = static_cast<int>(sizeof kStages / sizeof kStages[0]);

struct IdleStage
{
    const char* name;
    void (*build)(Widget&);
};

const IdleStage kIdleStages[] = {
    {"idle code editor", g3::idleCodeEditor},
    {"idle timeline", g3::idleTimeline},
    {"idle property grid", g3::idlePropertyGrid},
};

// ---- the events ---------------------------------------------------------------------------------------------------

enum Kind : uint8_t
{
    EvMove,
    EvDown,
    EvUp,
    EvWheel,
    EvKey,
    EvText,
    EvResize,
    EvStage,
    EvIdle,
    EvTheme,
    EvDrop,
    EvKindCount
};

const char* const kKindNames[] = {"move", "down", "up", "wheel", "key", "text", "resize", "stage", "idle", "theme", "drop"};

struct Ev
{
    uint8_t kind = EvIdle;
    uint8_t b0 = 0, b1 = 0, b2 = 0;
    int32_t n = 0;
    float x = 0.0f, y = 0.0f;
    char text[20] = {};
};

struct Shared
{
    volatile int count;
    volatile int failedStep;
    char message[320];
    Ev events[1];
};

Shared* makeShared(int capacity)
{
    const size_t bytes = sizeof(Shared) + sizeof(Ev) * static_cast<size_t>(capacity);
    void* p = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) return nullptr;
    Shared* sh = static_cast<Shared*>(p);
    sh->count = 0;
    sh->failedStep = -1;
    sh->message[0] = 0;
    return sh;
}

// A fault that is not in the toolkit, for the test of the reducer: a text that starts with "!!" after a resize to a width of 777.
bool gInjectFault = false;

// ---- running events -----------------------------------------------------------------------------------------------

void registerStages(WidgetApp& app)
{
    registerDemoStage(app);
    registerMenuStage(app);
    registerBasicStage(app);
    registerControlsStage(app);
    registerScrollStage(app);
    registerInputsStage(app);
    registerMenusStage(app);
    registerDialogsStage(app);
    registerDockStage(app);
    registerPropertiesStage(app);
    registerEditorStage(app);
    registerNodeStage(app);
    registerTimelineStage(app);
    registerGizmosStage(app);
    registerToolsStage(app);
    registerGalleryStage(app);
    registerSpecialtyStage(app);
    registerVideoStage(app);
    registerSideTabsStage(app);
}

class Run
{
public:
    Run(Shared* shared, bool checks) : h_(1280.0f, 720.0f), shared_(shared), checks_(checks)
    {
        registerStages(h_.app);
        h_.app.setStage("menu", TransitionType::None);
        h_.relayout();
        h_.frames(2);
    }

    Harness& harness()
    {
        return h_;
    }

    // Runs one event, then one frame, then the checks. Returns false (and says why) at the first failure.
    bool step(const Ev& e, int index)
    {
        const double t0 = cpuNow();
        execute(e);
        times_.push_back(static_cast<float>(cpuNow() - t0));
        static const char* slowEnv = getenv("IGUI_MONKEY_SLOW_MS");
        if (slowEnv && checks_ && static_cast<double>(times_.back()) * 1000.0 > atof(slowEnv))
            fprintf(stderr, "slow step %d: %.0f ms, event kind %d n %d at %.0f,%.0f, stage %s, popup %s\n", index,
                    static_cast<double>(times_.back()) * 1000.0, e.kind, e.n, static_cast<double>(e.x), static_cast<double>(e.y),
                    h_.app.currentStageName().c_str(), h_.app.popup() ? h_.app.popup()->typeName() : "none");
        if (!checks_) return true;
        if (!consistent(index)) return false;
        if (times_.back() > ceiling())
        {
            report(index, "a frame took %.2f s (the ceiling is %.0f s)", static_cast<double>(times_.back()), static_cast<double>(ceiling()));
            return false;
        }
        return true;
    }

    // Left alone: after the frames have settled, a frame must not ask the heap for anything.
    bool idleAllocations(int index)
    {
        h_.io().mouseDown[0] = h_.io().mouseDown[1] = h_.io().mouseDown[2] = false;
        h_.io().deltaTime = 1.0f / 60.0f;
        const String stage = h_.app.currentStageName();
        if (stage == String("video")) return true; // its clock runs on purpose
        // the gallery's video stage has a 30 fps clock that runs wherever the program is: it leaves while the program is measured
        const bool hadVideo = h_.app.removeStage("video");
        h_.frames(200);
        bool ok = true;
        if (!h_.app.isTransitioning() && !h_.app.isDragging())
        {
            const unsigned long long before = gAllocs;
            gTraceAllocs = getenv("IGUI_TRACE_ALLOCS") != nullptr;
            h_.frames(8);
            gTraceAllocs = false;
            const unsigned long long asked = gAllocs - before;
            if (asked != 0)
            {
                report(index, "%llu heap requests in 8 idle frames of the stage %s (popup: %s)", asked, stage.c_str(),
                        h_.app.popup() ? h_.app.popup()->typeName() : "none");
                ok = false;
                // where they come from (on stderr: addr2line -f -C -i -e <this program> <the addresses>)
                gTraceAllocs = true;
                h_.frames(2);
                gTraceAllocs = false;
            }
        }
        if (hadVideo) registerVideoStage(h_.app);
        return ok;
    }

    void medians(float& first, float& last) const
    {
        first = last = 0.0f;
        const size_t n = times_.size();
        if (n < 4000) return;
        ct::Vector<float> a, b;
        for (size_t i = 200; i < 1200; ++i) a.push_back(times_[i]);
        for (size_t i = n - 1000; i < n; ++i) b.push_back(times_[i]);
        first = median(a);
        last = median(b);
    }
    float worst() const
    {
        float w = 0.0f;
        for (size_t i = 0; i < times_.size(); ++i)
            if (times_[i] > w) w = times_[i];
        return w;
    }
    size_t steps() const
    {
        return times_.size();
    }

    void finish()
    {
        h_.app.closePopup();
        h_.app.setStage("menu", TransitionType::None);
        h_.frames(2);
    }

private:
    static float median(ct::Vector<float>& v)
    {
        for (size_t i = 1; i < v.size(); ++i)
        {
            const float k = v[i];
            size_t j = i;
            while (j > 0 && v[j - 1] > k)
            {
                v[j] = v[j - 1];
                --j;
            }
            v[j] = k;
        }
        return v[v.size() / 2];
    }

    float ceiling() const
    {
        return sanitizedBuild() ? 30.0f : 3.0f;
    }

    __attribute__((format(printf, 3, 4))) void report(int index, const char* fmt, ...)
    {
        if (shared_)
        {
            va_list ap;
            va_start(ap, fmt);
            vsnprintf(shared_->message, sizeof shared_->message, fmt, ap);
            va_end(ap);
            shared_->failedStep = index;
        }
        else
        {
            va_list ap;
            va_start(ap, fmt);
            vfprintf(stderr, fmt, ap);
            va_end(ap);
        }
    }

    void execute(const Ev& e)
    {
        IO& io = h_.io();
        switch (e.kind)
        {
            case EvMove: h_.moveTo(e.x, e.y); break;
            case EvDown: h_.down(e.b0 % 3); break;
            case EvUp: h_.up(e.b0 % 3); break;
            case EvWheel: h_.wheel(e.y, e.x); break;
            case EvKey: h_.key(e.n, e.b0 != 0, e.b1 != 0, e.b2 != 0); break;
            case EvText:
                if (gInjectFault && e.text[0] == '!' && e.text[1] == '!' && faultArmed_) _exit(3);
                h_.type(e.text);
                break;
            case EvResize:
                if (e.x == 777.0f) faultArmed_ = true;
                h_.resize(e.x, e.y);
                break;
            case EvStage:
            {
                const int fixture = e.n >= kStageCount ? e.n - kStageCount : -1;
                const char* name = nullptr;
                if (fixture >= 0 && static_cast<size_t>(fixture) < sizeof kIdleStages / sizeof kIdleStages[0])
                {
                    const auto& stage = kIdleStages[fixture];
                    name = stage.name;
                    if (!h_.app.stage(name))
                        stage.build(*h_.app.addStage(name));
                }
                else name = kStages[static_cast<unsigned>(e.n) % kStageCount];
                if (h_.app.stage(name))
                    h_.app.setStage(name, static_cast<TransitionType>(e.b0 % 15));
                h_.frame();
                break;
            }
            case EvIdle:
                io.deltaTime = e.b0 ? 0.25f : 1.0f / 60.0f;
                h_.frames(1 + (e.n & 31));
                io.deltaTime = 1.0f / 60.0f;
                break;
            case EvTheme:
                h_.app.setThemePreset(Theme::presetName(e.n % Theme::kPresetCount));
                h_.frame();
                break;
            case EvDrop:
            {
                ct::Vector<String> paths;
                paths.push_back("/tmp/nothing/M\xC3\xBAsica.mp4");
                paths.push_back("/tmp/nothing/b.wav");
                io.addDropEvent(e.x, e.y, paths, e.b0 ? "dropped text" : "");
                h_.frame();
                break;
            }
            default: h_.frame(); break;
        }
    }

    void collect(Widget* w, ct::Vector<Widget*>& out, int depth, bool& deep) const
    {
        if (depth > 200)
        {
            deep = true;
            return;
        }
        out.push_back(w);
        for (size_t i = 0; i < w->children().size(); ++i) collect(w->children()[i], out, depth + 1, deep);
    }

    static bool finiteRect(const Rect& r)
    {
        return r.x == r.x && r.y == r.y && r.w == r.w && r.h == r.h && r.x - r.x == 0.0f && r.w - r.w == 0.0f;
    }

    bool consistent(int index)
    {
        ct::Vector<Widget*> all;
        bool deep = false;
        if (h_.app.root()) collect(h_.app.root(), all, 0, deep);
        for (size_t i = 0; i < h_.app.floats().size(); ++i) collect(h_.app.floats()[i], all, 0, deep);
        if (h_.app.popup()) collect(h_.app.popup(), all, 0, deep);
        if (deep)
        {
            report(index, "the tree is deeper than 200 levels (a cycle?)");
            return false;
        }
        for (size_t i = 0; i < all.size(); ++i)
        {
            Widget* w = all[i];
            for (size_t k = 0; k < w->children().size(); ++k)
                if (w->children()[k]->parent() != w)
                {
                    report(index, "the parent of a child of a %s is not that widget", w->typeName());
                    return false;
                }
            if (!finiteRect(w->rect()))
            {
                report(index, "the rectangle of a %s is not a number", w->typeName());
                return false;
            }
        }
        // no widget in two places: the parent chain of each is one chain; a duplicate in the walk would be a diamond or a cycle
        if (all.size() > 20000)
        {
            report(index, "%zu widgets in the tree", all.size());
            return false;
        }
        if (index % 8 == 0)
        {
            for (size_t i = 0; i < all.size(); ++i)
                for (size_t j = i + 1; j < all.size() && j < i + 64; ++j)
                    if (all[i] == all[j])
                    {
                        report(index, "a %s is in the tree twice", all[i]->typeName());
                        return false;
                    }
        }
        auto live = [&](Widget* w)
        {
            if (!w) return true;
            for (size_t i = 0; i < all.size(); ++i)
                if (all[i] == w) return true;
            for (int s = 0; s < kStageCount; ++s)
            {
                Widget* root = h_.app.stage(kStages[s]);
                if (!root) continue;
                ct::Vector<Widget*> other;
                bool d = false;
                collect(root, other, 0, d);
                for (size_t i = 0; i < other.size(); ++i)
                    if (other[i] == w) return true;
            }
            return false;
        };
        if (!live(h_.app.focused()))
        {
            report(index, "the focus is at a widget that is not in any tree");
            return false;
        }
        if (!live(h_.app.popupOwner()))
        {
            report(index, "the popup's owner is not in any tree");
            return false;
        }
        if (!live(h_.app.dragSource()))
        {
            report(index, "the drag source is not in any tree");
            return false;
        }
        if (index % 16 == 0)
        {
            const DrawList& dl = GetDrawList();
            for (size_t i = 0; i < dl.indices().size(); ++i)
                if (dl.indices()[i] >= dl.vertices().size())
                {
                    report(index, "an index points past the vertices");
                    return false;
                }
            for (size_t i = 0; i < dl.commands().size(); ++i)
                if (dl.commands()[i].indexOffset + dl.commands()[i].indexCount > dl.indices().size())
                {
                    report(index, "a command runs past the indices");
                    return false;
                }
        }
        return true;
    }

    Harness h_;
    Shared* shared_;
    bool checks_;
    bool faultArmed_ = false;
    ct::Vector<float> times_;
};

// ---- the generator ------------------------------------------------------------------------------------------------

class Generator
{
public:
    explicit Generator(uint32_t seed) : rng_(seed) {}

    // The next event; macros (a click, a drag) come out one event at a time.
    Ev next(Run& run)
    {
        if (queue_.empty()) make(run);
        Ev e = queue_[0];
        for (size_t i = 1; i < queue_.size(); ++i) queue_[i - 1] = queue_[i];
        queue_.pop_back();
        return e;
    }

private:
    void push(const Ev& e)
    {
        queue_.push_back(e);
    }
    static Ev ev(Kind k, float x = 0.0f, float y = 0.0f, int n = 0, int b0 = 0, int b1 = 0, int b2 = 0)
    {
        Ev e;
        e.kind = k;
        e.x = x;
        e.y = y;
        e.n = n;
        e.b0 = static_cast<uint8_t>(b0);
        e.b1 = static_cast<uint8_t>(b1);
        e.b2 = static_cast<uint8_t>(b2);
        return e;
    }
    static Ev text(const char* s)
    {
        Ev e;
        e.kind = EvText;
        strncpy(e.text, s, sizeof e.text - 1);
        return e;
    }

    void collect(Widget* w, ct::Vector<Widget*>& out) const
    {
        if (!w->isVisible()) return;
        out.push_back(w);
        for (size_t i = 0; i < w->children().size(); ++i) collect(w->children()[i], out);
    }

    // A place to point at: usually inside a widget (one that is there to be used), now and then anywhere, outside the window too.
    void aim(Run& run, float& x, float& y)
    {
        WidgetApp& app = run.harness().app;
        const int mode = rng_.below(100);
        if (mode < 8)
        {
            x = rng_.range(-50.0f, 1400.0f);
            y = rng_.range(-50.0f, 800.0f);
            return;
        }
        ct::Vector<Widget*> all;
        if (app.popup()) collect(app.popup(), all);
        if (!app.floats().empty() && rng_.chance(40)) collect(app.floats()[static_cast<size_t>(rng_.below(static_cast<int>(app.floats().size())))], all);
        if (all.empty() || rng_.chance(30))
        {
            all.clear();
            if (app.root()) collect(app.root(), all);
        }
        for (int tries = 0; tries < 12 && !all.empty(); ++tries)
        {
            Widget* w = all[static_cast<size_t>(rng_.below(static_cast<int>(all.size())))];
            const Rect r = w->absoluteRect();
            if (r.w < 1.0f || r.h < 1.0f || r.w > 5000.0f || r.h > 5000.0f) continue;
            if (mode < 40)
            {
                x = r.x + r.w * 0.5f;
                y = r.y + r.h * 0.5f;
            }
            else
            {
                x = r.x + rng_.range(0.0f, 1.0f) * r.w;
                y = r.y + rng_.range(0.0f, 1.0f) * r.h;
            }
            return;
        }
        x = rng_.range(0.0f, 1280.0f);
        y = rng_.range(0.0f, 720.0f);
    }

    void disruption()
    {
        switch (rng_.below(6))
        {
            case 0: push(ev(EvResize, rng_.range(0.0f, 1600.0f), rng_.range(0.0f, 900.0f))); break;
            case 1: push(ev(EvStage, 0.0f, 0.0f, rng_.below(kStageCount), rng_.below(15))); break;
            case 2: push(ev(EvKey, 0.0f, 0.0f, key(), rng_.chance(30), rng_.chance(30), rng_.chance(10))); break;
            case 3: push(text(textPool())); break;
            case 4: push(ev(EvTheme, 0.0f, 0.0f, rng_.below(Theme::kPresetCount))); break;
            default: push(ev(EvIdle, 0.0f, 0.0f, rng_.below(32), rng_.chance(20))); break;
        }
    }

    int key()
    {
        static const int keys[] = {Key::Return, Key::Escape, Key::Tab, Key::Backspace, Key::Delete, Key::Left, Key::Right, Key::Up, Key::Down,
                Key::Home, Key::End, Key::PageUp, Key::PageDown, Key::Space, Key::Insert, Key::F1, Key::F2, Key::F5, Key::F10, Key::F11, 'a',
                'c', 'v', 'x', 'z', 'y', 'f', 's', 'd', '1', '2', '-', '=', '/', Key::KP1, Key::KPEnter};
        return keys[rng_.below(static_cast<int>(sizeof keys / sizeof keys[0]))];
    }

    const char* textPool()
    {
        static const char* const pool[] = {"hello", "M\xC3\xBAsica", "\xF0\x9F\x98\x80", "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D", "e\xCC\x81\xCC\x82", "12.5", "-3",
                "1e999", "a b c", "\t", "\xFF\xFE", "\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9", "x", "{[(", "\"'", "0", "Z"};
        return pool[rng_.below(static_cast<int>(sizeof pool / sizeof pool[0]))];
    }

    void make(Run& run)
    {
        const int what = rng_.below(100);
        float x, y;
        if (what < 18)
        {
            aim(run, x, y);
            push(ev(EvMove, x, y));
        }
        else if (what < 34) // a click, with now and then a different button, or two
        {
            aim(run, x, y);
            const int button = rng_.chance(80) ? 0 : (rng_.chance(60) ? 1 : 2);
            push(ev(EvMove, x, y));
            push(ev(EvDown, 0.0f, 0.0f, 0, button));
            push(ev(EvUp, 0.0f, 0.0f, 0, button));
            if (rng_.chance(15))
            {
                push(ev(EvDown, 0.0f, 0.0f, 0, button));
                push(ev(EvUp, 0.0f, 0.0f, 0, button));
            }
        }
        else if (what < 46) // a drag, perhaps cut short or disturbed
        {
            aim(run, x, y);
            const int button = rng_.chance(85) ? 0 : 1;
            push(ev(EvMove, x, y));
            push(ev(EvDown, 0.0f, 0.0f, 0, button));
            const int moves = 2 + rng_.below(10);
            for (int i = 0; i < moves; ++i)
            {
                push(ev(EvMove, x + rng_.range(-300.0f, 300.0f), y + rng_.range(-200.0f, 200.0f)));
                if (rng_.chance(6)) disruption();
            }
            if (!rng_.chance(5)) push(ev(EvUp, 0.0f, 0.0f, 0, button));
        }
        else if (what < 60) // keys, some with modifiers, some repeated
        {
            const int k = key();
            const bool shift = rng_.chance(25), ctrl = rng_.chance(25), alt = rng_.chance(8);
            const int repeats = rng_.chance(15) ? 2 + rng_.below(6) : 1;
            for (int i = 0; i < repeats; ++i) push(ev(EvKey, 0.0f, 0.0f, k, shift, ctrl, alt));
        }
        else if (what < 68)
        {
            aim(run, x, y);
            push(ev(EvMove, x, y));
            push(text(textPool()));
        }
        else if (what < 76)
        {
            aim(run, x, y);
            push(ev(EvMove, x, y));
            const int n = 1 + rng_.below(3);
            for (int i = 0; i < n; ++i) push(ev(EvWheel, rng_.chance(15) ? rng_.range(-3.0f, 3.0f) : 0.0f, rng_.range(-6.0f, 6.0f)));
        }
        else if (what < 84)
            push(ev(EvIdle, 0.0f, 0.0f, rng_.below(32), rng_.chance(25)));
        else if (what < 88)
            push(ev(EvResize, static_cast<float>(rng_.below(1800)), static_cast<float>(rng_.below(1000))));
        else if (what < 93)
            push(ev(EvStage, 0.0f, 0.0f, rng_.below(kStageCount), rng_.below(15)));
        else if (what < 95)
            push(ev(EvTheme, 0.0f, 0.0f, rng_.below(Theme::kPresetCount)));
        else if (what < 97)
        {
            aim(run, x, y);
            push(ev(EvDrop, x, y, 0, rng_.chance(30)));
        }
        else
        {
            // a right click on something, then a click somewhere else (a menu opens and closes)
            aim(run, x, y);
            push(ev(EvMove, x, y));
            push(ev(EvDown, 0.0f, 0.0f, 0, 1));
            push(ev(EvUp, 0.0f, 0.0f, 0, 1));
            aim(run, x, y);
            push(ev(EvMove, x, y));
            push(ev(EvDown, 0.0f, 0.0f, 0, 0));
            push(ev(EvUp, 0.0f, 0.0f, 0, 0));
        }
    }

    Rng rng_;
    ct::Vector<Ev> queue_;
};

// ---- the files of events -------------------------------------------------------------------------------------------

void writeEvent(FILE* f, const Ev& e)
{
    fprintf(f, "%s %d %d %d %d %.9g %.9g ", kKindNames[e.kind], e.b0, e.b1, e.b2, e.n, static_cast<double>(e.x), static_cast<double>(e.y));
    for (const char* s = e.text; *s; ++s) fprintf(f, "%02x", static_cast<unsigned>(static_cast<unsigned char>(*s)));
    fprintf(f, "\n");
}

bool readEvents(const char* path, ct::Vector<Ev>& out)
{
    FILE* f = fopen(path, "r");
    if (!f) return false;
    char line[512];
    while (fgets(line, sizeof line, f))
    {
        if (line[0] == '#' || line[0] == '\n') continue;
        char name[16] = {};
        int b0, b1, b2, n;
        float x, y;
        char hex[64] = {};
        const int got = sscanf(line, "%15s %d %d %d %d %f %f %63s", name, &b0, &b1, &b2, &n, &x, &y, hex);
        if (got < 7) continue;
        Ev e;
        bool known = false;
        for (int k = 0; k < EvKindCount; ++k)
            if (!strcmp(name, kKindNames[k]))
            {
                e.kind = static_cast<uint8_t>(k);
                known = true;
            }
        if (!known) continue;
        e.b0 = static_cast<uint8_t>(b0);
        e.b1 = static_cast<uint8_t>(b1);
        e.b2 = static_cast<uint8_t>(b2);
        e.n = n;
        e.x = x;
        e.y = y;
        size_t t = 0;
        for (size_t i = 0; hex[i] && hex[i + 1] && t + 1 < sizeof e.text; i += 2)
        {
            char pair[3] = {hex[i], hex[i + 1], 0};
            e.text[t++] = static_cast<char>(strtol(pair, nullptr, 16));
        }
        out.push_back(e);
    }
    fclose(f);
    return true;
}

// ---- processes ----------------------------------------------------------------------------------------------------

// A crash in a seed's process says where it was (on stderr: addr2line -f -C -i -e <this program> <the addresses>) and then goes on dying.
void crashHandler(int sig)
{
    void* frames[32];
    const int n = backtrace(frames, 32);
    backtrace_symbols_fd(frames, n, 2);
    signal(sig, SIG_DFL);
    raise(sig);
}

void installCrashHandlers()
{
    signal(SIGABRT, crashHandler);
    signal(SIGSEGV, crashHandler);
    signal(SIGBUS, crashHandler);
    signal(SIGFPE, crashHandler);
}

struct Outcome
{
    bool ok = true;
    int status = 0;
    int failedStep = -1;
    char message[320] = {};
};

// Runs a list of events in a process of its own: 0 when every check held.
Outcome runEventsInChild(const ct::Vector<Ev>& events, bool idleChecks, bool idleAtEnd = false)
{
    Shared* sh = makeShared(1);
    Outcome out;
    fflush(stdout);
    fflush(stderr);
    const pid_t pid = fork();
    if (pid == 0)
    {
        installCrashHandlers();
        Run run(sh, true);
        for (size_t i = 0; i < events.size(); ++i)
        {
            sh->failedStep = static_cast<int>(i);
            if (!run.step(events[i], static_cast<int>(i)))
                _exit(1);
            if (idleChecks && i % 997 == 996 && !run.idleAllocations(static_cast<int>(i))) _exit(1);
        }
        if (idleAtEnd && !events.empty() && !run.idleAllocations(static_cast<int>(events.size()))) _exit(1);
        run.finish();
        shutdown();
        _exit(0);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    out.status = status;
    out.ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    out.failedStep = sh->failedStep;
    strncpy(out.message, sh->message, sizeof out.message - 1);
    munmap(sh, sizeof(Shared) + sizeof(Ev));
    return out;
}

bool failsQuietly(const ct::Vector<Ev>& events, bool idleAtEnd = false)
{
    // the candidates of the reducer: their own output (a sanitizer's report) is not wanted
    const int saved = dup(2);
    const int devnull = open("/dev/null", O_WRONLY);
    if (devnull >= 0) dup2(devnull, 2);
    const Outcome o = runEventsInChild(events, false, idleAtEnd);
    if (saved >= 0)
    {
        dup2(saved, 2);
        close(saved);
    }
    if (devnull >= 0) close(devnull);
    return !o.ok;
}

// Delta debugging: the shortest list that still fails (as far as removing chunks of it finds), within a time budget.
ct::Vector<Ev> reduce(const ct::Vector<Ev>& failing, double budgetSeconds, bool idleAtEnd = false)
{
    const double start = now();
    ct::Vector<Ev> cur = failing;
    // most failures need only what happened just before them: the last few events first, then the usual halving
    for (size_t tail = 8; tail < cur.size() && now() - start < budgetSeconds; tail *= 4)
    {
        ct::Vector<Ev> candidate;
        for (size_t i = cur.size() - tail; i < cur.size(); ++i) candidate.push_back(cur[i]);
        if (failsQuietly(candidate, idleAtEnd))
        {
            cur = candidate;
            break;
        }
    }
    size_t chunks = 2;
    while (cur.size() >= 2 && now() - start < budgetSeconds)
    {
        const size_t size = (cur.size() + chunks - 1) / chunks;
        bool reduced = false;
        for (size_t from = 0; from < cur.size(); from += size)
        {
            ct::Vector<Ev> candidate;
            for (size_t i = 0; i < cur.size(); ++i)
                if (i < from || i >= from + size) candidate.push_back(cur[i]);
            if (candidate.empty()) continue;
            if (failsQuietly(candidate, idleAtEnd))
            {
                cur = candidate;
                chunks = chunks > 2 ? chunks - 1 : 2;
                reduced = true;
                break;
            }
            if (now() - start >= budgetSeconds) break;
        }
        if (!reduced)
        {
            if (chunks >= cur.size()) break;
            chunks = chunks * 2 > cur.size() ? cur.size() : chunks * 2;
        }
    }
    return cur;
}

void saveEvents(const char* dir, const char* name, const ct::Vector<Ev>& events, const char* why)
{
    String path = String(dir && *dir ? dir : ".") + "/" + name;
    FILE* f = fopen(path.c_str(), "w");
    if (!f)
    {
        printf("  could not write %s\n", path.c_str());
        return;
    }
    fprintf(f, "# %s\n", why);
    for (size_t i = 0; i < events.size(); ++i) writeEvent(f, events[i]);
    fclose(f);
    printf("  reduced list (%zu events) written to %s\n", events.size(), path.c_str());
}

// One seed: generated and run in a process of its own, the events recorded in memory the parent reads.
bool runSeed(uint32_t seed, int frames, bool doReduce, const char* outDir, double& worstFrame)
{
    Shared* sh = makeShared(frames * 2 + 64);
    if (!sh) return false;
    fflush(stdout);
    fflush(stderr);
    const double t0 = now();
    const pid_t pid = fork();
    if (pid == 0)
    {
        installCrashHandlers();
        Run run(sh, true);
        Generator gen(seed * 2654435761u + 12345u);
        for (int i = 0; i < frames; ++i)
        {
            const Ev e = gen.next(run);
            sh->events[i] = e;
            sh->count = i + 1;
            sh->failedStep = i;
            if (!run.step(e, i)) _exit(1);
            if (i % 997 == 996 && !run.idleAllocations(i)) _exit(1);
        }
        float first, last;
        run.medians(first, last);
        if (first > 0.0f && last > first * 4.0f + 0.004f)
        {
            snprintf(sh->message, sizeof sh->message, "frame time grew: median %.3f ms at the start, %.3f ms at the end",
                    static_cast<double>(first) * 1000.0, static_cast<double>(last) * 1000.0);
            sh->failedStep = frames - 1;
            _exit(1);
        }
        printf("  seed %u: %d frames, %.1f s, worst frame %.1f ms, median %.3f ms at the start and %.3f ms at the end\n", seed, frames, now() - t0,
                static_cast<double>(run.worst()) * 1000.0, static_cast<double>(first) * 1000.0, static_cast<double>(last) * 1000.0);
        run.finish();
        shutdown();
        exit(0);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    const bool ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    if (!ok)
    {
        const int at = sh->failedStep;
        printf("  FAIL seed %u at step %d of %d (status %d, signal %d): %s\n", seed, at, frames, WIFEXITED(status) ? WEXITSTATUS(status) : -1,
                WIFSIGNALED(status) ? WTERMSIG(status) : 0, sh->message);
        ++failures();
        if (doReduce && at >= 0 && strncmp(sh->message, "frame time grew", 15) != 0)
        {
            ct::Vector<Ev> upTo;
            for (int i = 0; i <= at && i < sh->count; ++i) upTo.push_back(sh->events[i]);
            printf("  reducing %zu events...\n", upTo.size());
            const ct::Vector<Ev> small = reduce(upTo, 1200.0, strstr(sh->message, "heap requests") != nullptr);
            char name[64];
            snprintf(name, sizeof name, "seed_%u.events", seed);
            char why[400];
            snprintf(why, sizeof why, "seed %u, reduced from %zu events: %s", seed, upTo.size(), sh->message);
            saveEvents(outDir, name, small, why);
        }
    }
    munmap(sh, sizeof(Shared) + sizeof(Ev) * static_cast<size_t>(frames * 2 + 64));
    worstFrame = 0.0;
    return ok;
}

// The reducer, tried on a fault that is not in the toolkit: a resize to 777 wide, and later a text that starts with "!!".
void selfTestReducer()
{
    printf("the reducer finds the two events of an injected fault among thousands\n");
    gInjectFault = true;
    Generator gen(99);
    ct::Vector<Ev> events;
    {
        // the events of a short run, generated against a live window in a process of its own would need the tree: use a fixed list instead
        Rng rng(7);
        for (int i = 0; i < 700; ++i)
        {
            Ev e;
            const int k = rng.below(5);
            e.kind = k == 0 ? EvMove : k == 1 ? EvDown : k == 2 ? EvUp : k == 3 ? EvKey : EvIdle;
            e.x = rng.range(0.0f, 1200.0f);
            e.y = rng.range(0.0f, 700.0f);
            e.n = k == 3 ? Key::Right : rng.below(8);
            events.push_back(e);
        }
    }
    Ev resize;
    resize.kind = EvResize;
    resize.x = 777.0f;
    resize.y = 500.0f;
    Ev bang;
    bang.kind = EvText;
    strcpy(bang.text, "!!");
    ct::Vector<Ev> failing;
    for (size_t i = 0; i < events.size(); ++i)
    {
        if (i == 150) failing.push_back(resize);
        if (i == 560) failing.push_back(bang);
        failing.push_back(events[i]);
    }
    check(failsQuietly(failing), "the injected fault makes the list fail");
    ct::Vector<Ev> noFault;
    for (size_t i = 0; i < events.size(); ++i) noFault.push_back(events[i]);
    check(!failsQuietly(noFault), "the same events without it pass");
    const ct::Vector<Ev> small = reduce(failing, 600.0);
    printf("  reduced %zu events to %zu\n", failing.size(), small.size());
    check(small.size() == 2, "the reducer ends with exactly the two events");
    if (small.size() == 2)
    {
        check(small[0].kind == EvResize && small[0].x == 777.0f, "the first is the resize");
        check(small[1].kind == EvText && small[1].text[0] == '!', "the second is the text");
    }
    (void) gen;
    gInjectFault = false;
}

} // namespace

#ifndef IGUI_MONKEY_SEEDS_DIR
#define IGUI_MONKEY_SEEDS_DIR "tests/monkey_seeds"
#endif

int main(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    int seeds = 3, frames = 2000;
    uint32_t first = 1;
    bool doReduce = true, selftest = false, framesGiven = false;
    const char* replay = nullptr;
    const char* outDir = getenv("IGUI_MONKEY_OUT");
    for (int i = 1; i < argc; ++i)
    {
        if (!strcmp(argv[i], "--seeds") && i + 1 < argc) seeds = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc)
        {
            frames = atoi(argv[++i]);
            framesGiven = true;
        }
        else if (!strcmp(argv[i], "--first") && i + 1 < argc) first = static_cast<uint32_t>(atoi(argv[++i]));
        else if (!strcmp(argv[i], "--no-reduce")) doReduce = false;
        else if (!strcmp(argv[i], "--selftest")) selftest = true;
        else if (!strcmp(argv[i], "--replay") && i + 1 < argc) replay = argv[++i];
        else if (!strcmp(argv[i], "--out") && i + 1 < argc) outDir = argv[++i];
    }
    if (sanitizedBuild() && !framesGiven) frames = 400;
    static char replayPath[1024], outPath[1024];
    if (replay)
    {
        ScratchDir::absolute(replay, replayPath, sizeof replayPath);
        replay = replayPath;
    }
    if (outDir && *outDir)
    {
        ScratchDir::absolute(outDir, outPath, sizeof outPath);
        outDir = outPath;
    }
    ScratchDir scratch; // the file dialogs of the gallery make folders: they do it here
    if (selftest)
    {
        selfTestReducer();
        return failures() ? 1 : 0;
    }
    if (replay)
    {
        ct::Vector<Ev> events;
        if (!readEvents(replay, events))
        {
            printf("cannot read %s\n", replay);
            return 2;
        }
        const Outcome o = runEventsInChild(events, false, true);
        printf("%s: %zu events, %s %s\n", replay, events.size(), o.ok ? "pass" : "FAIL", o.message);
        return o.ok ? 0 : 1;
    }
    // the failing seeds that were kept
    int replayed = 0;
    if (DIR* d = opendir(IGUI_MONKEY_SEEDS_DIR))
    {
        while (dirent* de = readdir(d))
        {
            const size_t n = strlen(de->d_name);
            if (n < 8 || strcmp(de->d_name + n - 7, ".events") != 0) continue;
            ct::Vector<Ev> events;
            const String path = String(IGUI_MONKEY_SEEDS_DIR) + "/" + de->d_name;
            if (!readEvents(path.c_str(), events)) continue;
            const Outcome o = runEventsInChild(events, false, true);
            printf("  kept seed %s (%zu events): %s %s\n", de->d_name, events.size(), o.ok ? "pass" : "FAIL", o.message);
            check(o.ok, (String("the kept seed ") + de->d_name + " passes").c_str());
            ++replayed;
        }
        closedir(d);
    }
    printf("%d kept seeds replayed\n", replayed);
    printf("the monkey: %d seeds from %u, %d frames each\n", seeds, first, frames);
    for (int s = 0; s < seeds; ++s)
    {
        double worst = 0.0;
        runSeed(first + static_cast<uint32_t>(s), frames, doReduce, outDir, worst);
    }
    if (failures())
    {
        printf("%d FAILED\n", failures());
        return 1;
    }
    printf("monkey: %d seeds of %d frames, no failure\n", seeds, frames);
    return 0;
}
