// The debug log of the context: what it records, that it finds two items with one id and
// stays quiet for widgets that ask about their own id more than once.

#include "InteractionHarness.hpp"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace
{

int gFailures = 0;

void check(bool condition, const char* what)
{
    if (!condition)
    {
        ++gFailures;
        printf("FAIL %s\n", what);
    }
}

using Kind = ig::DebugEvent;

int countOf(const ig::Context& context, Kind kind, const char* label = nullptr)
{
    int found = 0;
    for (int i = 0; i < context.debugLogCount(); ++i)
    {
        const ig::DebugEntry entry = context.debugLogEntry(i);
        if (entry.kind == kind && (!label || strcmp(entry.label, label) == 0)) ++found;
    }
    return found;
}

struct Scene
{
    ig::TestBackend backend;
    ig::Context context;
    ig::Harness harness;
    bool check1 = false, toggle = false, expanded = false, header = true, open = true;
    bool tabOpen = true, collapsed = false, ascending = true;
    float slider = 0.5f, drag = 1.0f, split = 100.0f, fade = 0.5f, vertical = 0.5f;
    float rgb[3] = {0.2f, 0.4f, 0.6f};
    int integer = 3, step = 1, combo = 0, listItem = 0, sortColumn = -1;
    bool twice = false;
    bool askTwice = false;
    bool popup = false;
    bool second = false;
    ig::String text;
    ig::Rect first;
    ig::Rect sliderRect;

    Scene()
            : backend(),
              context(backend),
              harness(context),
              text("abc")
    {
    }

    void build(ig::Context& c)
    {
        static const ig::StringView items[3] = {"one", "two", "three"};
        if (c.beginWindow("main", ig::Rect(0.0f, 0.0f, 500.0f, 790.0f)))
        {
            c.button("go");
            first = c.itemRect();
            c.button("other");
            if (twice) c.button("go");
            if (askTwice)
                for (int i = 0; i < 2; ++i)
                {
                    c.isHovered("area", ig::Rect(300.0f, 0.0f, 20.0f, 20.0f));
                    c.isClicked("area2", ig::Rect(330.0f, 0.0f, 20.0f, 20.0f));
                }
            c.smallButton("small");
            c.arrowButton("arrow", ig::ArrowDirection::Left);
            c.checkbox("check", check1);
            c.toggleSwitch("toggle", toggle);
            c.radioButton("radio", true);
            c.selectable("selectable", false, 100.0f);
            c.collapsingHeader("header", expanded);
            c.collapsingHeader("closable", expanded, open);
            c.treeNode("node", expanded);
            c.treeItem("item", expanded, ig::TreeItemStyle());
            c.sliderFloat("slider", slider, 0.0f, 1.0f);
            sliderRect = c.itemRect();
            c.sliderInt("int", integer, 0, 10);
            c.dragFloat("drag", drag, 0.0f, 10.0f);
            c.comboBox("combo", combo, ig::Span<const ig::StringView>(items, 3));
            c.listBox("list", listItem, ig::Span<const ig::StringView>(items, 3));
            c.inputText("text", text);
            c.inputFloat("real", vertical);
            c.sliderAngle("angle", fade);
            c.stepperInt("step", step, 0, 9);
            c.colorEdit3("colour", rgb);
            if (c.beginTabBar("tabs"))
            {
                if (c.beginTabItem("tab a", &tabOpen)) c.endTabItem();
                if (c.beginTabItem("tab b")) c.endTabItem();
                c.endTabBar();
            }
            if (c.beginTable("table", 2))
            {
                c.tableNextColumn();
                c.tableHeader("H0", sortColumn, ascending);
                c.tableNextColumn();
                c.tableHeader("H1");
                c.endTable();
            }
            if (popup)
            {
                c.openPopup("the popup");
                popup = false;
            }
            if (c.beginPopup("the popup"))
            {
                c.button("inside");
                c.endPopup();
            }
            c.endWindow();
        }
        if (second && c.beginWindow("second", ig::Rect(520.0f, 0.0f, 200.0f, 200.0f)))
            c.endWindow();
    }

    void frame()
    {
        harness.frame([this](ig::Context& c) { build(c); });
    }

    void frames(int count = 3)
    {
        for (int i = 0; i < count; ++i) frame();
    }

    void click(float x, float y)
    {
        harness.click(x, y, [this](ig::Context& c) { build(c); });
    }
};

void testOff()
{
    Scene s;
    s.twice = true;
    s.frames();
    s.click(s.first.x + 4.0f, s.first.y + 4.0f);
    check(!s.context.debugLog(), "off by default");
    check(s.context.debugLogCount() == 0, "off: nothing stored");
    check(s.context.debugLogEntry(0).kind == Kind::None, "off: empty entry");
    s.context.clearDebugLog();
}

void testNoFalseClash()
{
    Scene s;
    s.askTwice = true;
    s.context.setDebugLog(true);
    s.frames();
    // Every widget under the pointer, then pressed and released.
    for (float y = 8.0f; y < 790.0f; y += 9.0f)
    {
        s.click(20.0f, y);
        s.click(200.0f, y);
        s.click(470.0f, y);
        // Clicked twice: fields that open on a click are typed into.
        s.click(200.0f, y);
        s.harness.queue(ig::Event::keyDown(ig::KeyCode::Enter));
        s.frames(2);
    }
    for (int i = 0; i < s.context.debugLogCount(); ++i)
    {
        const ig::DebugEntry entry = s.context.debugLogEntry(i);
        if (entry.kind == Kind::IdClash) printf("clash on '%s'\n", entry.label);
    }
    check(countOf(s.context, Kind::IdClash) == 0, "no clash among distinct widgets");
}

void testClash()
{
    Scene s;
    s.context.setDebugLog(true);
    s.twice = true;
    s.frames(10);
    check(countOf(s.context, Kind::IdClash) == 1, "one clash while it lasts");
    check(countOf(s.context, Kind::IdClash, "go") == 1, "clash carries the label");
    s.twice = false;
    s.frames();
    s.twice = true;
    s.frames();
    check(countOf(s.context, Kind::IdClash) == 2, "a clash that comes back is news");
    s.context.clearDebugLog();
    check(s.context.debugLog() && s.context.debugLogCount() == 0, "clear keeps the log on");
    s.frames();
    check(countOf(s.context, Kind::IdClash) == 1, "after clear a live clash is told again");
}

void testActions()
{
    Scene s;
    s.frames();
    s.context.setDebugLog(true);
    s.frames();
    s.context.clearDebugLog();
    s.click(s.first.x + 4.0f, s.first.y + 4.0f);
    check(countOf(s.context, Kind::Pressed, "go") == 1, "pressed");
    check(countOf(s.context, Kind::Activated, "go") == 1, "activated");
    check(countOf(s.context, Kind::Clicked, "go") == 1, "clicked");
    check(countOf(s.context, Kind::Deactivated, "go") == 1, "deactivated");
    check(countOf(s.context, Kind::FocusChanged, "go") == 1, "focus changed");
    uint64_t previous = 0u;
    for (int i = 0; i < s.context.debugLogCount(); ++i)
    {
        check(s.context.debugLogEntry(i).frame >= previous, "entries oldest first");
        previous = s.context.debugLogEntry(i).frame;
    }

    s.context.clearDebugLog();
    s.click(s.sliderRect.x + s.sliderRect.width * 0.4f, s.sliderRect.y + s.sliderRect.height * 0.5f);
    check(countOf(s.context, Kind::Pressed, "slider") == 1, "slider pressed");
    check(countOf(s.context, Kind::Clicked, "slider") == 1, "slider clicked");

    s.context.clearDebugLog();
    s.popup = true;
    s.frames();
    check(countOf(s.context, Kind::PopupOpened, "the popup") == 1, "popup opened");
    s.harness.queue(ig::Event::keyDown(ig::KeyCode::Escape));
    s.frames();
    check(countOf(s.context, Kind::PopupClosed) == 1, "popup closed");

    s.context.clearDebugLog();
    s.second = true;
    s.frames();
    check(countOf(s.context, Kind::WindowRaised, "second") == 1, "new window on top");
    s.click(400.0f, 780.0f);
    s.frames();
    check(countOf(s.context, Kind::WindowRaised, "main") == 1, "clicked window raised");
}

void testRing()
{
    Scene s;
    s.context.setDebugLog(true);
    s.frames();
    for (int i = 0; i < 200; ++i) s.click(s.first.x + 4.0f, s.first.y + 4.0f);
    const int count = s.context.debugLogCount();
    check(count == ig::Context::debugLogCapacity(), "ring holds its capacity");
    check(s.context.debugLogEntry(count - 1).frame >= s.context.debugLogEntry(0).frame, "ring order");
    check(s.context.debugLogEntry(0).frame > 10u, "oldest entries fell out");
    check(s.context.debugLogEntry(-1).kind == Kind::None, "negative index");
    check(s.context.debugLogEntry(count).kind == Kind::None, "index past the end");
    s.context.setDebugLog(false);
    check(s.context.debugLogCount() == 0, "off frees the log");
    s.context.setDebugLog(true);
    check(s.context.debugLogCount() == 0, "starts empty");
    s.frames();
    check(countOf(s.context, Kind::FocusChanged) == 0, "what was focused is not news");
}

} // namespace

int main()
{
    testOff();
    testNoFalseClash();
    testClash();
    testActions();
    testRing();
    if (gFailures == 0) printf("context debug tests passed\n");
    return gFailures == 0 ? 0 : 1;
}
