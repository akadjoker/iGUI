#include "RetainedHarness.hpp"
#include <igui/widgets/DockPanel.hpp>
#include <igui/widgets/BasicWidgets.hpp>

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

} // namespace

int main()
{
    hiddenPanelStaysHidden();
    visibleLayoutHasNoHiddenList();
    idsOutliveNames();
    oldLayoutsLoad();
    oddIds();
    shutdown();
    printf("g2 layout: %d failures\n", failures());
    return failures() != 0;
}
