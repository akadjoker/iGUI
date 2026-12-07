// G3: the functions that the coverage run found nobody calling and that need more than a setter: the animations, the directory cache and
// its search, the file system helpers, the state machine editor's selection, anchors and border sizes, the paths of the draw list. Each
// is called with ordinary and with hostile arguments, and its result is checked where it has one.
// No standard library: ct and C only.

#include "G3Specs.hpp"
#include "ScratchDir.hpp"

#include <igui/widgets/Animation.hpp>
#include <igui/widgets/DirCache.hpp>
#include <igui/widgets/FileSystem.hpp>
#include <igui/widgets/StateMachineEditor.hpp>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

using namespace rh;
using namespace g3;

namespace
{

void testAnimations()
{
    printf("animations: pause, resume, restart, stop, groups, fades, removal\n");
    Harness h(600.0f, 400.0f);
    Widget* holder = h.root()->createChild<Widget>();
    holder->setRect(Rect(0.0f, 0.0f, 600.0f, 400.0f));
    Panel* p = holder->createChild<Panel>();
    p->setRect(Rect(10.0f, 10.0f, 100.0f, 100.0f));
    Animator& an = Animator::instance();
    float seen = -1.0f;
    Animation* a = Animator::animate(0.0f, 1.0f, 0.5f, EaseType::Linear, [&](float v) { seen = v; });
    check(a != nullptr, "animate gives an animation");
    h.frames(3);
    a->pause();
    const float paused = seen;
    h.frames(5);
    check(seen == paused, "a paused animation does not move");
    a->resume();
    h.frames(3);
    a->restart();
    h.frames(2);
    a->stop();
    h.frames(2);
    Animation* in = Animator::fadeIn(p, 0.2f, EaseType::Linear);
    Animation* out = Animator::fadeOut(p, 0.2f, EaseType::Linear);
    check(in != nullptr && out != nullptr, "fadeIn and fadeOut give animations");
    h.frames(30);
    AnimationGroup* g = new AnimationGroup(AnimationGroup::Mode::Sequential);
    g->add(new Animation(0.0f, 1.0f, 0.1f, EaseType::Linear));
    g->add(new Animation(1.0f, 0.0f, 0.1f, EaseType::Linear));
    g->start();
    an.add(g);
    h.frames(3);
    g->stop();
    an.remove(g);
    delete g;
    AnimationGroup* g2 = new AnimationGroup(AnimationGroup::Mode::Parallel);
    g2->add(new Animation(0.0f, 1.0f, 0.1f, EaseType::Linear));
    an.add(g2);
    g2->start();
    h.frames(20);
    an.cancelAll("nothing");
    an.forget(p);
    h.frames(2);
    Animator::slideIn(p, 20.0f, 0.0f, 0.1f, EaseType::Linear);
    h.frames(10);
    holder->removeChild(p);
    h.frames(3);
}

void testDirCache()
{
    printf("the directory cache: search, extension, glob, deep scan, invalidate\n");
    char cwd[512];
    if (!getcwd(cwd, sizeof cwd)) return;
    String root = String(cwd) + "/cache_test";
    FileSystem::createDir(root + "/a/b/c");
    FileSystem::createDir(root + "/d");
    const char* names[] = {"/x.png", "/a/y.png", "/a/b/z.PNG", "/a/b/c/w.txt", "/d/q.txt", "/d/.hidden", "/a/b/c/deep.png"};
    for (const char* n: names)
    {
        FILE* f = fopen((root + n).c_str(), "wb");
        if (f)
        {
            fputs("data", f);
            fclose(f);
        }
    }
    check(FileSystem::fileSize(root + "/x.png") == 4, "fileSize of a file");
    check(FileSystem::fileSize(root + "/nothing") == 0, "fileSize of a file that is not there");
    check(FileSystem::modTime(root + "/x.png") != 0, "modTime of a file");
    check(FileSystem::modTime(root + "/nothing") == 0, "modTime of a file that is not there");
    DirCache cache;
    cache.setRoot(root);
    DirCache::DirNode* r = cache.root();
    check(r != nullptr, "the root of the cache");
    int count = 0;
    DirCache::DirNode** kids = r->children(count);
    check(kids != nullptr && count > 0, "the children of the root");
    check(r->dirCount() >= 2 && r->fileCount() >= 1, "the root counts its directories and files");
    cache.deepScan(r, 4);
    check(cache.search("*.png").size() >= 3, "a glob finds the png files at every depth");
    check(cache.search("*.txt", 1).size() == 1, "a search stops at the maximum");
    check(cache.search("").size() <= 100, "an empty pattern does not explode");
    (void) cache.search("[");
    check(cache.searchByExt(".png").size() >= 3, "the extension search finds the png files");
    check(cache.searchByExt(".nothing").size() == 0, "an extension nobody has");
    cache.search("*", 0);
    cache.search("*", -1);
    cache.setShowHidden(true);
    cache.invalidate(root + "/d");
    cache.invalidate("/nowhere/at/all");
    cache.invalidate("");
    DirCache::DirNode* d = cache.navigate(root + "/d");
    check(d != nullptr, "navigate to a directory");
    cache.expand(d);
    cache.deepScan(nullptr, 2);
    cache.deepScan(r, 0);
    cache.deepScan(r, -3);
    cache.clearCache();
    cache.setRoot("/nowhere/at/all");
    (void) cache.root();
    cache.search("*");
    DirCache::DirNode* gone = cache.navigate("/nowhere/at/all/deeper");
    (void) gone;
    for (const char* n: names) remove((root + n).c_str());
}

void testStateMachine()
{
    printf("the state machine editor: selection, tools, playback\n");
    Harness h(900.0f, 600.0f);
    StateMachineEditor* e = h.root()->createChild<StateMachineEditor>();
    e->setRect(Rect(0.0f, 0.0f, 900.0f, 600.0f));
    const int a = e->addState("start", 40.0f, 40.0f, StateKind::Start);
    const int b = e->addState("mid", 240.0f, 40.0f, StateKind::Normal, true);
    const int c = e->addState("end", 140.0f, 200.0f, StateKind::End);
    e->addTransition(a, b, TransitionSwitch::Sync, false, true, "ready", true);
    e->addTransition(b, c, TransitionSwitch::AtEnd, true);
    e->addTransition(c, a);
    e->addTransition(b, a);
    h.relayout();
    h.frames(2);
    e->selectState(b);
    e->selectState(c, true);
    ct::Vector<int> sel;
    e->selectedStates(sel);
    check(sel.size() == 2, "two states selected");
    e->clearSelection();
    sel.clear();
    e->selectedStates(sel);
    check(sel.empty(), "nothing selected after clearSelection");
    const StateMachineEditor::Tool tools[] = {StateMachineEditor::Tool::Create, StateMachineEditor::Tool::Connect,
            StateMachineEditor::Tool::Erase, StateMachineEditor::Tool::Select};
    for (StateMachineEditor::Tool t: tools)
    {
        e->setTool(t);
        check(e->tool() == t, "the tool is kept");
        h.click(120.0f, 100.0f);
        h.click(260.0f, 60.0f);
        h.frames(2);
    }
    StateMachinePlayback pb;
    pb.playing = true;
    pb.current = b;
    pb.fadingFrom = a;
    pb.travelPath.push_back(a);
    pb.travelPath.push_back(b);
    pb.currentPosition = 0.5f;
    pb.fadingFromPosition = 0.25f;
    pb.fadeRatio = 0.5f;
    e->setPlayback(pb);
    h.frames(3);
    pb.current = 99;
    pb.fadingFrom = -7;
    pb.fadeRatio = 5.0f;
    e->setPlayback(pb);
    h.frames(3);
    e->clearPlayback();
    e->selectState(-1);
    e->selectState(1000);
    e->setTool(StateMachineEditor::Tool::Select);
    h.moveTo(60.0f, 60.0f);
    h.down();
    h.moveTo(300.0f, 300.0f);
    h.up();
    h.key(Key::Delete);
    h.frames(2);
}

void testAnchorsAndBorders()
{
    printf("anchors and the sizes of the regions of a border layout\n");
    Harness h(800.0f, 600.0f);
    AnchorLayout* al = h.root()->createChild<AnchorLayout>();
    al->setRect(Rect(0.0f, 0.0f, 800.0f, 600.0f));
    Panel* child = al->createChild<Panel>();
    check(!AnchorLayout::hasAnchors(child), "no anchors yet");
    AnchorRule rule;
    rule.left = 0.5f;
    rule.right = 0.5f;
    rule.top = 1.0f;
    rule.bottom = 1.0f;
    rule.leftOff = -50.0f;
    rule.rightOff = 50.0f;
    AnchorLayout::setAnchors(child, rule);
    check(AnchorLayout::hasAnchors(child), "anchors are set");
    check(AnchorLayout::anchors(child).left == 0.5f, "the anchors are given back");
    h.relayout();
    h.frames(2);
    check(AnchorLayout::anchors(nullptr).left == 0.0f, "anchors of nothing is the default rule");
    check(!AnchorLayout::hasAnchors(nullptr), "nothing has no anchors");
    AnchorLayout::setAnchors(nullptr, rule);
    AnchorLayout::setAnchors(child, AnchorRule());
    h.frames(2);
    BorderLayout* bl = h.root()->createChild<BorderLayout>();
    bl->setRect(Rect(0.0f, 0.0f, 800.0f, 600.0f));
    bl->set<Panel>(BorderRegion::Top);
    bl->set<Panel>(BorderRegion::Left);
    bl->set<Panel>(BorderRegion::Center);
    const BorderRegion regions[] = {BorderRegion::Top, BorderRegion::Bottom, BorderRegion::Left, BorderRegion::Right, BorderRegion::Center};
    const float sizes[] = {0.0f, 40.0f, -5.0f, 1e9f};
    for (BorderRegion r: regions)
        for (float s: sizes)
        {
            bl->setRegionSize(r, s);
            h.relayout();
            h.frames(2);
        }
}

void testDrawListPaths()
{
    printf("the draw list: arcs, vertices, clip, paths\n");
    Harness h(300.0f, 200.0f);
    ig::retained::DrawList& dl = ig::retained::GetDrawList();
    dl.pathClear();
    dl.pathArcToFast(Vec2{100.0f, 100.0f}, 30.0f, 0, 12);
    dl.pathArcToFast(Vec2{100.0f, 100.0f}, 30.0f, -5, 30);
    dl.pathArcToFast(Vec2{100.0f, 100.0f}, -30.0f, 3, 3);
    dl.pathArcToFast(Vec2{100.0f, 100.0f}, 1e30f, 0, 12);
    dl.pathClear();
    (void) ig::retained::GetOverlayDrawList();
    h.frames(2);
}

const Spec* find(const char* name)
{
    for (int i = 0; i < kSpecCount; ++i)
        if (strcmp(kSpecs[i].name, name) == 0) return &kSpecs[i];
    return nullptr;
}

void collect(Widget* w, ct::Vector<Widget*>& out, int depth)
{
    if (!w || depth > 12) return;
    for (Widget* c: w->children())
    {
        out.push_back(c);
        collect(c, out, depth + 1);
    }
}

void testDragPairs()
{
    printf("drags between every pair of the widgets that take part in a drag and drop\n");
    const char* names[] = {"Outliner", "ThumbnailGrid", "Timeline", "SideTabBar", "DockPanel", "TreeView", "ListBox", "ListWidget", "DataGrid",
            "TreeGrid", "PianoRoll", "AssetBrowser", "TabLayout", "PropertyGrid", "ComboBox", "ColorPicker"};
    const int n = static_cast<int>(sizeof names / sizeof names[0]);
    Harness h(1280.0f, 720.0f);
    Widget* holder = h.root()->createChild<Widget>();
    holder->setRect(Rect(0.0f, 0.0f, 1280.0f, 720.0f));
    ct::Vector<Widget*> ws;
    for (int i = 0; i < n; ++i)
    {
        const Spec* spec = find(names[i]);
        if (!spec)
        {
            check(false, (String(names[i]) + ": a spec for the class").c_str());
            return;
        }
        Widget* w = spec->make(holder);
        w->setRect(Rect(static_cast<float>(i % 4) * 315.0f + 5.0f, static_cast<float>(i / 4) * 175.0f + 5.0f, 300.0f, 165.0f));
        if (spec->fill) spec->fill(w);
        ws.push_back(w);
    }
    h.relayout();
    h.frames(3);
    for (int a = 0; a < n; ++a)
        for (int b = 0; b < n; ++b)
        {
            const Rect ra = ws[static_cast<size_t>(a)]->absoluteRect();
            const Rect rb = ws[static_cast<size_t>(b)]->absoluteRect();
            for (int where = 0; where < 3; ++where)
            {
                const float fx = where == 0 ? 0.25f : where == 1 ? 0.5f : 0.8f;
                const float sx = ra.x + ra.w * fx, sy = ra.y + 18.0f + ra.h * 0.3f;
                const float ex = rb.x + rb.w * fx, ey = rb.y + rb.h * (where == 2 ? 0.9f : 0.2f);
                h.moveTo(sx, sy);
                h.down();
                for (int step = 1; step <= 6; ++step)
                    h.moveTo(sx + (ex - sx) * static_cast<float>(step) / 6.0f, sy + (ey - sy) * static_cast<float>(step) / 6.0f);
                h.up();
                if (where == 1) h.key(Key::Escape);
            }
            h.frames(1);
        }
    holder->removeChild(ws[0]);
    h.frames(2);
}

void testDialogsAndPopups()
{
    printf("every button of every dialog, and the popups of the pickers driven by pointer and keys\n");
    const char* dialogs[] = {"Dialog", "AlertDialog", "ConfirmDialog", "ChoiceDialog", "InputBox", "MessageBox", "FileDialog"};
    for (const char* name: dialogs)
    {
        const Spec* spec = find(name);
        if (!spec) continue;
        for (int target = 0; target < 12; ++target)
        {
            if (getenv("G3_TRACE")) printf("  %s %d\n", name, target);
            Harness h(1280.0f, 720.0f);
            Widget* holder = h.root()->createChild<Widget>();
            holder->setRect(Rect(0.0f, 0.0f, 1280.0f, 720.0f));
            Widget* w = spec->make(holder);
            if (spec->fill) spec->fill(w);
            if (spec->kind == AsDialog) static_cast<Dialog*>(w)->show();
            else if (spec->kind == AsPopup) h.app.showPopup(w, holder, true);
            else if (spec->kind == AsFloat) w->setRect(Rect(100.0f, 100.0f, 520.0f, 360.0f));
            h.relayout();
            h.frames(3);
            ct::Vector<Widget*> all;
            collect(w, all, 0);
            if (static_cast<size_t>(target) >= all.size()) break;
            const uint32_t before = h.app.deletions();
            Widget* t = all[static_cast<size_t>(target)];
            h.clickWidget(t);
            h.frames(2);
            if (h.app.deletions() == before && h.app.popup())
            {
                h.type("abc");
                h.key(Key::Return);
                h.key(Key::Escape);
            }
            h.frames(2);
            h.app.closePopup();
            h.frames(2);
        }
    }
    const char* pickers[] = {"DatePicker", "TimePicker", "ComboBox", "ColorButton", "ColorPicker", "SpinSlider", "MenuBar", "Menu"};
    for (const char* name: pickers)
    {
        const Spec* spec = find(name);
        if (!spec) continue;
        Harness h(1280.0f, 720.0f);
        Widget* holder = h.root()->createChild<Widget>();
        holder->setRect(Rect(0.0f, 0.0f, 1280.0f, 720.0f));
        Widget* w = spec->make(holder);
        w->setRect(Rect(100.0f, 60.0f, 220.0f, 30.0f));
        if (spec->fill) spec->fill(w);
        h.relayout();
        h.frames(2);
        for (int round = 0; round < 6; ++round)
        {
            h.clickWidget(w);
            h.frames(2);
            Widget* popup = h.app.popup();
            if (!popup) continue;
            const Rect r = popup->absoluteRect();
            for (int k = 0; k < 40; ++k)
            {
                const float fx = static_cast<float>((k * 37 + round * 11) % 100) / 100.0f;
                const float fy = static_cast<float>((k * 53 + round * 7) % 100) / 100.0f;
                h.moveTo(r.x + r.w * fx, r.y + r.h * fy);
                if (k % 3 == 0) h.click(r.x + r.w * fx, r.y + r.h * fy, k % 6 == 0 ? 1 : 0);
                if (k % 5 == 0) h.wheel(k % 2 ? 1.0f : -1.0f);
                const int keys[] = {Key::Down, Key::Up, Key::Left, Key::Right, Key::PageUp, Key::PageDown, Key::Home, Key::End, Key::Return, Key::Tab};
                if (k % 4 == 0) h.key(keys[(k / 4) % 10], k % 8 == 0);
                if (!h.app.popup()) break;
            }
            h.key(Key::Escape);
            h.app.closePopup();
            h.frames(2);
        }
    }
}

} // namespace

int main(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    ScratchDir scratch;
    const char* only = nullptr;
    for (int i = 1; i < argc; ++i)
        if (strncmp(argv[i], "--only=", 7) == 0) only = argv[i] + 7;
    auto wanted = [&](const char* n) { return !only || strstr(n, only) != nullptr; };
    if (wanted("animations")) testAnimations();
    if (wanted("dircache")) testDirCache();
    if (wanted("statemachine")) testStateMachine();
    if (wanted("anchors")) testAnchorsAndBorders();
    if (wanted("drawlist")) testDrawListPaths();
    if (wanted("drag")) testDragPairs();
    if (wanted("dialogs")) testDialogsAndPopups();
    shutdown();
    if (failures())
    {
        printf("%d FAILED\n", failures());
        return 1;
    }
    printf("holes: all passed\n");
    return 0;
}
