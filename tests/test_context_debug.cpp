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

struct ClipBackend : ig::TestBackend
{
    ig::String copied;
    bool setClipboardText(ig::StringView text) override
    {
        copied = ig::String(text.data(), text.size());
        return true;
    }
};

void testWindow()
{
    ClipBackend backend;
    ig::Context context(backend);
    ig::Harness harness(context);
    bool open = true;
    const auto build = [&](ig::Context& c)
    {
        if (c.beginWindow("main", ig::Rect(700.0f, 0.0f, 300.0f, 300.0f)))
        {
            c.button("same");
            c.button("same");
        }
        c.endWindow();
        c.debugLogWindow(&open);
    };
    harness.frame(build);
    check(!context.debugLog(), "the window alone does not record");
    const size_t empty = harness.frame(build).vertices.size();
    context.setDebugLog(true);
    for (int i = 0; i < 4; ++i) harness.frame(build);
    check(countOf(context, Kind::IdClash, "same") == 1, "the window has no clashes of its own");
    check(countOf(context, Kind::IdClash) == 1, "... whatever their label");
    check(harness.frame(build).vertices.size() > empty, "the entries are drawn");

    // Copy is the last control of its row: from the right, it is the first one hit.
    for (float y = 116.0f; y < 140.0f && backend.copied.size() == 0u; y += 6.0f)
        for (float x = 495.0f; x > 330.0f && backend.copied.size() == 0u; x -= 10.0f)
            harness.click(x, y, build);
    check(backend.copied.size() > 0u, "Copy sends the log to the clipboard");
    open = false;
    harness.frame(build);
    check(context.frameStats().windows == 1u, "closed: not submitted");
}

void testConfigDefaults()
{
    ig::TestBackend backend;
    ig::Context context(backend);
    const ig::ContextConfig fresh;
    const ig::ContextConfig now = context.config();
    check(now.doubleClickTime == fresh.doubleClickTime &&
                    now.doubleClickDistance == fresh.doubleClickDistance &&
                    now.dragThreshold == fresh.dragThreshold &&
                    now.buttonRepeatDelay == fresh.buttonRepeatDelay &&
                    now.buttonRepeatInterval == fresh.buttonRepeatInterval &&
                    now.hoverDelay == fresh.hoverDelay && now.tooltipDelay == fresh.tooltipDelay &&
                    now.keyboardNavigation == fresh.keyboardNavigation &&
                    now.clickEffect == fresh.clickEffect &&
                    now.clickEffectSeconds == fresh.clickEffectSeconds &&
                    now.debugLog == fresh.debugLog && now.windowStatePath.empty(),
            "a new context has the defaults of the struct");

    context.setDoubleClickInterval(0.5f);
    context.setDoubleClickDistance(9.0f);
    context.setHoverDelay(1.0f);
    context.setTooltipDelay(2.0f);
    context.setKeyboardNavigation(true);
    context.setClickEffect(true, 0.25f);
    context.setDebugLog(true);
    const ig::ContextConfig set = context.config();
    check(set.doubleClickTime == 0.5f && set.doubleClickDistance == 9.0f &&
                    set.hoverDelay == 1.0f && set.tooltipDelay == 2.0f && set.keyboardNavigation &&
                    set.clickEffect && set.clickEffectSeconds == 0.25f && set.debugLog,
            "config() reads what the setters wrote");

    context.setConfig(ig::ContextConfig());
    check(context.doubleClickInterval() == 0.30f && context.doubleClickDistance() == 6.0f &&
                    context.hoverDelay() == 0.45f && context.tooltipDelay() == 0.45f &&
                    !context.keyboardNavigation() && !context.clickEffect() && !context.debugLog(),
            "setConfig() reaches the getters");

    ig::ContextConfig bad;
    const float notNumber = NAN;
    bad.doubleClickTime = notNumber;
    bad.doubleClickDistance = -1.0f;
    bad.dragThreshold = notNumber;
    bad.buttonRepeatDelay = -5.0f;
    bad.buttonRepeatInterval = notNumber;
    bad.hoverDelay = -1.0f;
    bad.tooltipDelay = notNumber;
    bad.clickEffectSeconds = notNumber;
    context.setConfig(bad);
    const ig::ContextConfig kept = context.config();
    check(kept.doubleClickTime == 0.0f && kept.doubleClickDistance == 0.0f &&
                    kept.dragThreshold == 0.0f && kept.buttonRepeatDelay == 0.0f &&
                    kept.buttonRepeatInterval == 0.0f && kept.hoverDelay == 0.0f &&
                    kept.tooltipDelay == 0.0f && kept.clickEffectSeconds > 0.0f,
            "bad values are tolerated");
}

// The drag threshold and the key repeat of a button, seen through the mouse.
void testConfigUsed()
{
    for (int far = 0; far < 2; ++far)
    {
        ig::TestBackend backend;
        ig::Context context(backend);
        ig::Harness harness(context);
        ig::ContextConfig config;
        if (far) config.dragThreshold = 40.0f;
        context.setConfig(config);
        ig::Rect source;
        bool dragging = false;
        auto build = [&](ig::Context& c)
        {
            if (!c.beginWindow("drag", ig::Rect(0.0f, 0.0f, 300.0f, 200.0f))) return;
            const ig::Rect local(0.0f, 0.0f, 100.0f, 24.0f);
            c.button("source", local);
            source = c.itemRect();
            dragging = c.beginDragSource(c.itemId(), 1u, 0u, "x", local);
            c.endWindow();
        };
        harness.frame(build);
        const float x = source.x + 5.0f, y = source.y + 5.0f;
        harness.queue(ig::Event::pointerDown(ig::PointerButton::Left, x, y));
        harness.frame(build);
        harness.queue(ig::Event::pointerMove(x + 10.0f, y));
        harness.frame(build);
        check(dragging == (far == 0), "drag threshold");
    }
    for (int slow = 0; slow < 2; ++slow)
    {
        ig::TestBackend backend;
        ig::Context context(backend);
        ig::ContextConfig config;
        config.buttonRepeatDelay = slow ? 10.0f : 0.1f;
        config.buttonRepeatInterval = 0.1f;
        context.setConfig(config);
        ig::Rect button;
        int clicks = 0;
        auto frame = [&]()
        {
            ig::FrameInfo info(400.0f, 300.0f);
            info.deltaSeconds = 0.11f;
            context.beginFrame(info);
            if (context.beginWindow("repeat", ig::Rect(0.0f, 0.0f, 300.0f, 200.0f)))
            {
                context.pushButtonRepeat(true);
                if (context.button("more")) ++clicks;
                button = context.itemRect();
                context.popButtonRepeat();
                context.endWindow();
            }
            context.endFrame();
        };
        frame();
        context.pushEvent(ig::Event::pointerDown(ig::PointerButton::Left, button.x + 5.0f,
                button.y + 5.0f));
        for (int i = 0; i < 8; ++i) frame();
        check(slow ? clicks <= 1 : clicks >= 5, "button repeat delay");
    }
}

// Two scroll bars with one id, isRectVisible() and the counts of each window.
// One very short frame does not stay in the mean rate.
void testFrameRate()
{
    ig::TestBackend backend;
    ig::Context context(backend);
    for (int i = 0; i < 61; ++i)
    {
        context.beginFrame(ig::FrameInfo(800.0f, 600.0f, 1.0f, i == 0 ? 0.000001f : 0.01f));
        context.endFrame();
    }
    const float rate = context.frameStats().framesPerSecond;
    check(rate > 99.0f && rate < 110.0f, "the rate is that of the frames");
}

void testBarsAndCounts()
{
    ig::TestBackend backend;
    ig::Context context(backend);
    ig::Harness harness(context);
    ig::ContextConfig config = context.config();
    config.debugLog = true;
    context.setConfig(config);
    bool same = false, inside = false, outside = true, metrics = true;
    const auto build = [&](ig::Context& c)
    {
        if (c.beginWindow("main", ig::Rect(300.0f, 0.0f, 400.0f, 600.0f)))
        {
            for (int i = 0; i < 2; ++i)
            {
                if (c.beginChild(i == 0 || same ? "a" : "b", 60.0f))
                    for (int k = 0; k < 12; ++k) c.label("line");
                c.endChild();
            }
            inside = c.isRectVisible(ig::Rect(290.0f, 100.0f, 30.0f, 10.0f));
            outside = c.isRectVisible(ig::Rect(100.0f, 100.0f, 30.0f, 10.0f));
            c.endWindow();
        }
        c.metricsWindow(&metrics);
    };
    harness.frame(build);
    harness.frame(build);
    check(countOf(context, Kind::IdClash) == 0, "bars of two children do not clash");
    check(inside && !outside, "isRectVisible");
    ig::String text;
    harness.frame(
            [&](ig::Context& c)
            {
                c.logToString(text);
                build(c);
                c.logFinish();
            });
    check(strstr(text.c_str(), " triangles, ") != nullptr, "the metrics count each window");
    check(strstr(text.c_str(), "  0 triangles, ") == nullptr, "... and each one drew something");
    same = true;
    harness.frame(build);
    harness.frame(build);
    check(countOf(context, Kind::IdClash) >= 1, "two bars with one id clash");
}

} // namespace

int main()
{
    testFrameRate();
    testBarsAndCounts();
    testOff();
    testNoFalseClash();
    testClash();
    testActions();
    testRing();
    testWindow();
    testConfigDefaults();
    testConfigUsed();
    if (gFailures == 0) printf("context debug tests passed\n");
    return gFailures == 0 ? 0 : 1;
}
