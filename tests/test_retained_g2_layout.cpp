#include "RetainedHarness.hpp"
#include <igui/widgets/DockPanel.hpp>
#include <igui/widgets/BasicWidgets.hpp>
#include <igui/widgets/MenuWidgets.hpp>

using namespace rh;

namespace
{

struct Dock
{
    DockPanel* dock;
    Panel* tools;
    Panel* canvas;
    Panel* timeline;
};

Dock build(Harness& h, const char* toolsName, const char* canvasName, const char* timelineName, bool ids)
{
    Dock d;
    d.dock = h.root()->createChild<DockPanel>();
    d.dock->setRect({ 0, 0, 600, 400 });
    d.tools = new Panel();
    d.canvas = new Panel();
    d.timeline = new Panel();
    if (ids)
    {
        d.dock->addPanel(canvasName, d.canvas, "canvas");
        d.dock->addPanel(toolsName, d.tools, "tools");
        d.dock->addPanel(timelineName, d.timeline, "timeline");
    }
    else
    {
        d.dock->addPanel(canvasName, d.canvas);
        d.dock->addPanel(toolsName, d.tools);
        d.dock->addPanel(timelineName, d.timeline);
    }
    d.dock->splitOff(toolsName, DockSide::Left, 0.25f);
    d.dock->splitOff(timelineName, DockSide::Bottom, 0.3f);
    h.relayout();
    return d;
}

void hiddenPanelStaysHidden()
{
    Harness h(640, 440);
    Dock d = build(h, "Tools", "Canvas", "Timeline", false);
    d.dock->hidePanel("Timeline");
    h.relayout();
    const String saved = d.dock->saveLayout();
    check(!d.timeline->isVisible(), "a hidden panel is not visible");

    check(d.dock->restoreLayout(saved), "the saved layout loads");
    h.relayout();
    check(d.dock->isPanelHidden("Timeline") && !d.dock->hasPanel("Timeline"), "restoring keeps the panel hidden");
    check(!d.timeline->isVisible(), "and its widget is not shown");
    check(d.dock->saveLayout() == saved, "and it is saved the same way again");

    d.dock->showPanel("Timeline");
    h.relayout();
    check(!d.dock->isPanelHidden("Timeline") && d.timeline->isVisible(), "showPanel brings it back");
    check(d.dock->restoreLayout(saved), "restoring the older text again");
    check(d.dock->isPanelHidden("Timeline"), "hides it again");

    Harness h2(640, 440);
    Dock fresh = build(h2, "Tools", "Canvas", "Timeline", false);
    check(!fresh.dock->isPanelHidden("Timeline"), "a new dock starts with every panel shown");
    check(fresh.dock->restoreLayout(saved), "a fresh dock loads it");
    h2.relayout();
    check(fresh.dock->isPanelHidden("Timeline") && !fresh.timeline->isVisible(), "and hides the panel");
    check(fresh.tools->isVisible() && fresh.canvas->isVisible(), "the others stay");
}

void visibleLayoutHasNoHiddenList()
{
    Harness h(640, 440);
    Dock d = build(h, "Tools", "Canvas", "Timeline", false);
    check(strstr(d.dock->saveLayout().c_str(), ";h") == nullptr, "no hidden list when nothing is hidden");
}

void idsOutliveNames()
{
    Harness h(640, 440);
    Dock d = build(h, "Tools", "Canvas", "Timeline", true);
    const String saved = d.dock->saveLayout();
    check(strstr(saved.c_str(), "tools") != nullptr && strstr(saved.c_str(), "Tools") == nullptr,
            "the layout names panels by id");

    check(d.dock->renamePanel("Tools", "Ferramentas"), "a panel can be renamed");
    check(d.dock->panelId("Ferramentas") == "tools" && d.dock->hasPanel("Ferramentas") && !d.dock->hasPanel("Tools"),
            "the id stays with the panel");
    check(d.dock->saveLayout() == saved, "renaming does not change the saved layout");
    check(!d.dock->renamePanel("Ferramentas", "Canvas"), "a name in use is refused");

    Harness h2(640, 440);
    Dock translated = build(h2, "Werkzeuge", "Leinwand", "Zeitleiste", true);
    translated.dock->moveTabToLeaf("Zeitleiste", "Leinwand");
    check(translated.dock->saveLayout() != saved, "the translated dock starts arranged differently");
    check(translated.dock->restoreLayout(saved), "the layout loads under other names");
    h2.relayout();
    check(translated.dock->saveLayout() == saved, "every panel found its place by id");
    check(translated.tools->rect().x < translated.canvas->rect().x && translated.tools->rect().w < 200,
            "the tools are on the left");
    check(translated.timeline->rect().y > translated.canvas->rect().y, "the timeline is below");

    translated.dock->hidePanel("Zeitleiste");
    const String hidden = translated.dock->saveLayout();
    Harness h3(640, 440);
    Dock other = build(h3, "Tools", "Canvas", "Timeline", true);
    check(other.dock->restoreLayout(hidden) && other.dock->isPanelHidden("Timeline"),
            "hidden panels are found by id too");
}

void oldLayoutsLoad()
{
    Harness h(640, 440);
    Dock d = build(h, "Tools", "Canvas", "Timeline", false);
    const String old = "H250[{Tools}|V700[{Canvas}|{Timeline}]]";
    check(d.dock->restoreLayout(old), "a layout from before ids loads");
    h.relayout();
    check(d.tools->rect().x < d.canvas->rect().x && d.timeline->rect().y > d.canvas->rect().y, "and arranges the panels");
    check(d.tools->isVisible() && d.canvas->isVisible() && d.timeline->isVisible(), "all shown");

    d.dock->hidePanel("Timeline");
    check(d.dock->restoreLayout(old) && !d.dock->isPanelHidden("Timeline") && d.dock->hasPanel("Timeline"),
            "an old layout still brings back a panel it names");

    check(!d.dock->restoreLayout("H250[{Tools}|"), "a broken text is refused");
    check(!d.dock->restoreLayout("{Tools};h{Canvas"), "an unfinished hidden list is refused");

    Harness h2(640, 440);
    Dock named = build(h2, "Werkzeuge", "Leinwand", "Zeitleiste", true);
    check(named.dock->restoreLayout("H250[{Werkzeuge}|V700[{Leinwand}|{Zeitleiste}]]"),
            "a layout saved by display name loads into panels that have ids");
    h2.relayout();
    check(named.tools->rect().x < named.canvas->rect().x, "found by the name it had");

}

void oddIds()
{
    Harness h(640, 440);
    DockPanel* dock = h.root()->createChild<DockPanel>();
    dock->setRect({ 0, 0, 600, 400 });
    dock->addPanel("A", new Panel(), "a,b{c}/d|e[f];g%h");
    dock->addPanel("B", new Panel(), "plain");
    dock->splitOff("B", DockSide::Right, 0.4f);
    dock->hidePanel("A");
    const String saved = dock->saveLayout();
    check(dock->restoreLayout(saved) && dock->isPanelHidden("A") && dock->saveLayout() == saved,
            "ids with the characters of the format survive");
    check(!dock->setPanelId("B", "a,b{c}/d|e[f];g%h"), "an id in use is refused");
    check(dock->setPanelId("B", "other") && dock->panelId("B") == "other", "an id can be changed");
}

// A tab dragged along its own bar changes place and stays the current one
void dockReorders()
{
    Harness h(800, 400);
    DockPanel* dock = h.root()->createChild<DockPanel>();
    for (const char* n: { "A", "A much wider tab", "C", "D" }) dock->addPanel<Label>(n, n);
    h.relayout();
    h.frames(2);
    const Rect r = dock->absoluteRect();
    h.moveTo(r.x + 12.0f, r.y + 12.0f);
    h.down();
    for (float x = 12.0f; x < 700.0f; x += 5.0f) h.moveTo(r.x + x, r.y + 12.0f);
    h.moveTo(r.x + 215.0f, r.y + 12.0f);
    const String held = dock->saveLayout();
    h.frames(5);
    h.moveTo(r.x + 215.0f, r.y + 13.0f);
    check(dock->saveLayout() == held, "a tab held still stays where it is");
    h.up();
    check(held == "{A much wider tab,C,D,A/3}", "a tab is dragged to the end of its bar");
    h.moveTo(r.x + 500.0f, r.y + 12.0f);
    check(dock->saveLayout() == held, "and nothing moves after it is dropped");
}

// More tabs than the bar has room for: all of them are reached
void dockManyTabs()
{
    Harness h(800, 400);
    DockPanel* dock = h.root()->createChild<DockPanel>();
    const int count = 12;
    for (int i = 0; i < count; ++i) dock->addPanel<Label>(String("Panel number ") + String::number(i), "x");
    dock->addPanel<Label>("Other", "y");
    dock->splitOff("Other", DockSide::Right, 0.5f);
    h.relayout();
    h.frames(2);
    String active;
    dock->panelActivated.connect([&](const String& name) { active = name; });
    const Rect whole = dock->absoluteRect();
    const float half = whole.x + (whole.w - dock->handleSize()) * 0.5f;
    const auto name = [](int i) { return String("Panel number ") + String::number(i); };

    // Shown from the program, the tab is under the pointer somewhere in the bar
    bool all = true;
    for (int i = count - 1; i >= 0; --i)
    {
        dock->showPanel(name((i * 5) % count));
        const String wanted = dock->saveLayout();
        h.frames(2);
        dock->showPanel("Other");
        h.frames(2);
        bool seen = false;
        dock->tabMenuRequested.disconnectAll();
        dock->tabMenuRequested.connect([&](const String& n) { seen = seen || n == name((i * 5) % count); });
        for (float x = whole.x + 3.0f; x < half - 24.0f && !seen; x += 9.0f) h.click(x, whole.y + 12.0f, 1);
        all = all && seen && dock->saveLayout() == wanted;
    }
    check(all, "the tab of the panel shown is always in the bar");

    // The wheel over the bar goes through the tabs, from the first to the last
    dock->showPanel(name(0));
    h.frames(2);
    ct::Vector<String> found;
    dock->tabMenuRequested.disconnectAll();
    dock->tabMenuRequested.connect([&](const String& n)
            {
                for (const String& f: found)
                    if (f == n) return;
                found.push_back(n);
            });
    for (int step = 0; step < 60; ++step)
    {
        h.click(whole.x + 30.0f, whole.y + 12.0f, 1);
        h.click(half - 60.0f, whole.y + 12.0f, 1);
        h.wheel(-1.0f);
    }
    check(static_cast<int>(found.size()) == count, "the wheel over the bar reaches every tab");
    for (int step = 0; step < 80; ++step) h.wheel(1.0f);
    found.clear();
    h.click(whole.x + 30.0f, whole.y + 12.0f, 1);
    check(found.size() == 1 && found[0] == name(0), "and comes back to the first");

    // The button at the end lists them all
    const float buttonX = half - 10.0f;
    h.click(buttonX, whole.y + 12.0f);
    h.frames(2);
    Menu* menu = widget_cast<Menu>(h.app.popup());
    check(menu && menu->actionCount() == count, "the button at the end of the bar lists the panels");
    if (menu)
    {
        const Rect r = menu->actionRect(9);
        active = String();
        h.click(r.x + r.w * 0.5f, r.y + r.h * 0.5f);
        h.frames(2);
        check(active == name(9), "a panel is chosen from the list");
    }

    // With icons the names of the others go: the tooltip says them
    for (int i = 0; i < count; ++i) dock->setPanelIcon(name(i), IconId::Gear);
    check(dock->panelIcon(name(3)) == IconId::Gear && !dock->setPanelIcon("none", IconId::Gear), "an icon for a panel");
    dock->showPanel(name(0));
    h.resize(1100, 400);
    h.relayout();
    h.frames(2);
    bool tip = false;
    for (float x = whole.x + 3.0f; x < whole.x + 500.0f; x += 7.0f)
    {
        h.moveTo(x, whole.y + 12.0f);
        tip = tip || dock->tooltip() == name(7);
    }
    check(tip, "a tab that shows only its icon has its name as a tooltip");
    h.moveTo(whole.x + 100.0f, whole.y + 200.0f);
    check(dock->tooltip().empty(), "the tooltip goes with the pointer");
    dock->setTooltip("mine");
    h.moveTo(whole.x + 300.0f, whole.y + 12.0f);
    check(dock->tooltip() == "mine", "a tooltip of the application stays");

    h.resize(500, 300);
    h.relayout();
    h.frames(2);
    for (int i = 0; i < count; ++i) dock->hidePanel(name(i));
    for (int i = 0; i < count; ++i) dock->showPanel(name(i));
    h.frames(2);
    dock->closePanel(name(11));
    dock->closePanel(name(0));
    h.frames(2);
    check(!dock->hasPanel(name(0)) && dock->hasPanel(name(5)), "tabs close in a scrolled bar");
    for (const float width: { 60.0f, 20.0f, 1.0f, 300.0f })
    {
        h.resize(width, 200);
        h.relayout();
        h.wheel(-3.0f);
    }
}

} // namespace

int main()
{
    hiddenPanelStaysHidden();
    visibleLayoutHasNoHiddenList();
    idsOutliveNames();
    oldLayoutsLoad();
    oddIds();
    dockReorders();
    dockManyTabs();
    shutdown();
    printf("g2 layout: %d failures\n", failures());
    return failures() != 0;
}
