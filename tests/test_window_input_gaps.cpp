// Text links, image backgrounds, collapsed windows, capture overrides, key owners, shortcut routes
// and the global font scale.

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

bool near(float a, float b)
{
    return fabsf(a - b) < 0.75f;
}

const ig::Rect kWindow(0.0f, 0.0f, 600.0f, 600.0f);

struct Backend : ig::TestBackend
{
    ig::PointerCursor cursor = ig::PointerCursor::Arrow;
    void setPointerCursor(ig::PointerCursor value) override { cursor = value; }
};

struct Scene
{
    Backend backend;
    ig::Context context;
    ig::Harness harness;

    Scene()
            : context(backend),
              harness(context)
    {
    }

    template<typename Build>
    const ig::DrawData& frame(const Build& build)
    {
        return harness.frame(build);
    }
    template<typename Build>
    void move(float x, float y, const Build& build)
    {
        context.pushEvent(ig::Event::pointerMove(x, y));
        harness.frame(build);
        harness.frame(build);
    }
    template<typename Build>
    void click(const ig::Rect& rect, const Build& build)
    {
        harness.click(rect.x + rect.width * 0.5f, rect.y + rect.height * 0.5f, build);
        harness.frame(build);
    }
    template<typename Build>
    void key(ig::KeyCode code, const Build& build, bool control = false, bool shift = false)
    {
        context.pushEvent(ig::Event::keyDown(code, control, shift));
        harness.frame(build);
        context.pushEvent(ig::Event::keyUp(code));
        harness.frame(build);
    }
};

const ig::TextCommand* drawn(const ig::DrawData& data, const char* wanted)
{
    const size_t length = strlen(wanted);
    for (size_t i = 0u; i < data.commands.size(); ++i)
    {
        const ig::DrawCommand& command = data.commands[i];
        if (command.type != ig::DrawCommandType::Text) continue;
        const ig::TextCommand& text = command.payload.text;
        if (text.textSize == length &&
                memcmp(data.textBytes.data() + text.textOffset, wanted, length) == 0)
            return &text;
    }
    return nullptr;
}

bool sameColor(const ig::Color& a, const ig::Color& b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

// The box of the vertices of one colour; false when there are none.
bool colorBox(const ig::DrawData& data, const ig::Color& color, ig::Rect& box)
{
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (size_t i = 0u; i < data.vertices.size(); ++i)
    {
        if (!sameColor(data.vertices[i].color, color)) continue;
        const ig::Vec2& p = data.vertices[i].position;
        x0 = fminf(x0, p.x);
        y0 = fminf(y0, p.y);
        x1 = fmaxf(x1, p.x);
        y1 = fmaxf(y1, p.y);
    }
    if (x1 < x0) return false;
    box = ig::Rect(x0, y0, x1 - x0, y1 - y0);
    return true;
}

void testTextLink()
{
    Scene s;
    ig::Rect link, open;
    int clicks = 0, opened = 0, handled = 0;
    char url[64] = "";
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        if (c.textLink("docs##a")) ++clicks;
        link = c.itemRect();
        if (c.textLinkOpenUrl("home", "https://example.org")) ++opened;
        open = c.itemRect();
        c.endWindow();
    };

    const ig::Color color = s.context.theme().linkColor;
    const ig::DrawData& data = s.frame(build);
    const ig::TextCommand* text = drawn(data, "docs");
    check(text && sameColor(text->color, color), "link text in the link colour");
    ig::Rect line;
    check(colorBox(data, color, line), "link has an underline");
    check(s.backend.cursor == ig::PointerCursor::Arrow, "arrow away from the link");

    s.move(link.x + 2.0f, link.y + link.height * 0.5f, build);
    check(s.backend.cursor == ig::PointerCursor::Hand, "hand over the link");

    s.click(link, build);
    check(clicks == 1 && opened == 0, "a click reports once");
    s.key(ig::KeyCode::Enter, build);
    check(clicks == 2, "Enter activates the focused link");

    s.click(open, build);
    check(opened == 1 && handled == 0, "without a handler the click is only reported");
    s.context.setOpenUrlHandler([&](ig::StringView value)
            {
                ++handled;
                snprintf(url, sizeof url, "%.*s", static_cast<int>(value.size()), value.data());
            });
    s.click(open, build);
    check(opened == 2 && handled == 1 && strcmp(url, "https://example.org") == 0,
            "the handler gets the url");

    s.context.setKeyboardNavigation(true);
    clicks = 0;
    s.click(link, build);
    s.key(ig::KeyCode::Down, build);
    s.key(ig::KeyCode::Enter, build);
    check(opened == 3, "navigation reaches the next link");
}

void testImageBackground()
{
    Scene s;
    const ig::TextureId texture(7u);
    const ig::Color back(10, 200, 30, 255), tint(250, 20, 240, 255);
    bool with = false;
    ig::Color used = back;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        if (with) c.image(texture, 64.0f, 32.0f, ig::Vec2(0, 0), ig::Vec2(1, 1), tint, used);
        else c.image(texture, 64.0f, 32.0f, ig::Vec2(0, 0), ig::Vec2(1, 1), tint);
        c.label("after");
        c.endWindow();
    };

    const size_t plain = s.frame(build).vertices.size();
    ig::Rect box, image;
    check(!colorBox(s.frame(build), back, box), "no background by default");
    const float after = drawn(s.frame(build), "after")->position.y;

    with = true;
    const ig::DrawData& data = s.frame(build);
    check(colorBox(data, back, box) && colorBox(data, tint, image), "background and tinted image");
    check(near(box.x, image.x) && near(box.width, 64.0f) && near(box.height, 32.0f),
            "the background is the image's rect");
    check(data.vertices.size() > plain, "the background adds geometry");
    check(near(drawn(data, "after")->position.y, after), "same layout");
    size_t firstBack = data.vertices.size(), firstTint = data.vertices.size();
    for (size_t i = data.vertices.size(); i-- > 0u;)
    {
        if (sameColor(data.vertices[i].color, back)) firstBack = i;
        if (sameColor(data.vertices[i].color, tint)) firstTint = i;
    }
    check(firstBack < firstTint, "the background goes under the image");

    used = ig::Color(10, 200, 30, 0);
    check(s.frame(build).vertices.size() == plain, "a clear background draws nothing");
}

void testCollapsedWindows()
{
    Scene s;
    ig::Context::WindowOptions options;
    bool submitted = false, collapsed = false;
    int ask = -1;
    ig::Condition condition = ig::Condition::Always;
    bool show = true;
    const auto build = [&](ig::Context& c)
    {
        if (!show) return;
        if (ask >= 0) c.setNextWindowCollapsed(ask != 0, condition);
        submitted = c.beginWindow("w", kWindow, options);
        collapsed = c.isWindowCollapsed();
        if (!submitted) return;
        c.label("inside");
        c.endWindow();
    };
    const auto idle = [&]()
    {
        for (int i = 0; i < 60; ++i) s.frame(build);
    };
    const float barY = kWindow.y + 8.0f;
    const float titleX = kWindow.x + 80.0f;

    // Off: no arrow, and a double click on the title does nothing.
    const float plainTitle = drawn(s.frame(build), "w")->position.x;
    s.harness.click(titleX, barY, build);
    s.harness.click(titleX, barY, build);
    check(submitted && !collapsed, "double click is ignored by default");
    idle();

    options.collapsible = true;
    const ig::DrawData& open = s.frame(build);
    check(drawn(open, "w")->position.x > plainTitle + 8.0f, "the title makes room for the arrow");
    s.harness.click(kWindow.x + 8.0f, barY, build);
    s.frame(build);
    check(!submitted && collapsed, "the arrow collapses");
    check(!drawn(s.frame(build), "inside"), "no contents while collapsed");
    check(near(s.context.windowBounds("w").height, kWindow.height), "the full size is kept");
    s.key(ig::KeyCode::Enter, build);
    check(collapsed, "Enter does not toggle it back");
    idle();
    s.harness.click(kWindow.x + 8.0f, barY, build);
    s.frame(build);
    check(submitted && !collapsed, "the arrow expands");

    idle();
    s.harness.click(titleX, barY, build);
    s.harness.click(titleX, barY, build);
    s.frame(build);
    check(collapsed, "double click collapses");
    idle();
    s.harness.click(titleX, barY, build);
    s.harness.click(titleX, barY, build);
    s.frame(build);
    check(!collapsed, "double click expands");
    check(near(s.context.windowBounds("w").x, kWindow.x), "the double click does not move it");

    ask = 1;
    s.frame(build);
    check(!submitted && collapsed, "asked to collapse");
    ask = -1;
    s.frame(build);
    check(collapsed, "and it stays");
    ask = 0;
    condition = ig::Condition::Once;
    s.frame(build);
    check(collapsed, "Once was used by the earlier request");
    condition = ig::Condition::FirstUseEver;
    s.frame(build);
    check(collapsed, "so was FirstUseEver");
    condition = ig::Condition::Appearing;
    s.frame(build);
    check(collapsed, "not appearing");
    show = false;
    s.frame(build);
    s.frame(build);
    show = true;
    s.frame(build);
    check(!collapsed && submitted, "applies when it appears again");

    // A request is for the next window only.
    ask = -1;
    s.context.setNextWindowCollapsed(true);
    s.frame([&](ig::Context&) {});
    s.frame(build);
    check(!collapsed, "an unused request is dropped at the end of the frame");

    options = ig::Context::WindowOptions();
    options.titleBar = false;
    ask = 1;
    condition = ig::Condition::Always;
    s.frame(build);
    check(submitted && !collapsed, "no title bar, nothing to collapse to");
}

void testWantCapture()
{
    Scene s;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        c.button("go", ig::Rect(10.0f, 40.0f, 60.0f, 24.0f));
        c.endWindow();
    };
    // Over nothing: the library wants neither.
    s.move(700.0f, 500.0f, build);
    check(!s.context.wantsPointer() && !s.context.capturesPointer() && !s.context.wantsKeyboard(),
            "nothing wanted");

    s.context.setNextFrameWantCaptureMouse(true);
    s.context.setNextFrameWantCaptureKeyboard(true);
    check(!s.context.wantsPointer() && !s.context.wantsKeyboard(), "not before the frame");
    s.frame(build);
    check(s.context.wantsPointer() && s.context.capturesPointer() && s.context.wantsKeyboard(),
            "forced on for the frame");
    s.frame(build);
    check(!s.context.wantsPointer() && !s.context.capturesPointer() && !s.context.wantsKeyboard(),
            "one frame only");

    s.move(kWindow.x + 30.0f, kWindow.y + 70.0f, build);
    check(s.context.capturesPointer(), "over the window");
    s.context.setNextFrameWantCaptureMouse(true);
    s.context.setNextFrameWantCaptureMouse(false);
    s.frame(build);
    check(!s.context.wantsPointer() && !s.context.capturesPointer(), "forced off, last call wins");
    s.frame(build);
    check(s.context.capturesPointer(), "and back");
}

void testKeyOwner()
{
    Scene s;
    s.context.setKeyboardNavigation(true);
    int shortcuts = 0, raw = 0, after = 0, first = 0;
    bool own = true;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        c.button("a", ig::Rect(10.0f, 40.0f, 60.0f, 24.0f));
        first += c.isItemFocused() ? 1 : 0;
        if (own) c.setItemKeyOwner(ig::KeyCode::Up);
        if (own) c.setItemKeyOwner(ig::KeyCode::K);
        after += c.shortcut(ig::KeyCode::K) ? 1 : 0;
        c.button("b", ig::Rect(10.0f, 80.0f, 60.0f, 24.0f));
        shortcuts += c.shortcut(ig::KeyCode::K) ? 1 : 0;
        raw += c.isKeyPressed(ig::KeyCode::K) ? 1 : 0;
        c.endWindow();
    };
    const float x = kWindow.x + 30.0f;
    const float yA = drawn(s.frame(build), "a")->position.y + 3.0f;
    const float yB = drawn(s.frame(build), "b")->position.y + 3.0f;
    // Focus the second button, then keep the pointer over the first.
    s.harness.click(x, yB, build);
    s.move(x, yA, build);
    s.key(ig::KeyCode::K, build, true);
    check(after == 1 && shortcuts == 0, "only the code after the owner sees the shortcut");
    check(raw == 1, "isKeyPressed stays raw");
    first = 0;
    s.key(ig::KeyCode::Up, build);
    check(first == 0, "an owned arrow does not navigate");

    s.move(700.0f, 500.0f, build);
    s.key(ig::KeyCode::K, build, true);
    check(shortcuts == 1, "no owner once the pointer leaves");
    s.key(ig::KeyCode::Up, build);
    check(first > 0, "and the arrow navigates");

    own = false;
    s.move(x, yA, build);
    s.key(ig::KeyCode::K, build, true);
    check(shortcuts == 2, "default: hovering owns nothing");
}

void testShortcutRoutes()
{
    Scene s;
    int global = 0, outer = 0, inner = 0, other = 0, always = 0, plain = 0, lone = 0;
    bool wantInner = true;
    const ig::Rect side(500.0f, 100.0f, 200.0f, 200.0f);
    const auto build = [&](ig::Context& c)
    {
        global += c.shortcut(ig::KeyCode::S, ig::ShortcutRoute::Global) ? 1 : 0;
        lone += c.shortcut(ig::KeyCode::G, ig::ShortcutRoute::Global) ? 1 : 0;
        if (c.beginWindow("w", kWindow))
        {
            outer += c.shortcut(ig::KeyCode::S, ig::ShortcutRoute::Focused) ? 1 : 0;
            if (c.beginChild("child", 80.0f))
            {
                c.label("x");
                if (wantInner)
                    inner += c.shortcut(ig::KeyCode::S, ig::ShortcutRoute::Focused) ? 1 : 0;
                c.endChild();
            }
            always += c.shortcut(ig::KeyCode::S, ig::ShortcutRoute::Always) ? 1 : 0;
            plain += c.shortcut(ig::KeyCode::S) ? 1 : 0;
            c.endWindow();
        }
        if (c.beginWindow("side", side))
        {
            other += c.shortcut(ig::KeyCode::S, ig::ShortcutRoute::Focused) ? 1 : 0;
            c.endWindow();
        }
    };
    const auto press = [&]()
    {
        global = outer = inner = other = always = plain = 0;
        s.key(ig::KeyCode::S, build, true);
    };
    // The window below the child.
    s.harness.click(kWindow.x + 100.0f, kWindow.y + kWindow.height - 30.0f, build);
    s.frame(build);
    press();
    check(outer == 1 && inner == 0 && global == 0 && other == 0, "the focused window wins");
    check(always == 1 && plain == 1, "Always and the plain form do not take part");

    // Inside the child.
    const ig::Rect text = ig::Rect(drawn(s.frame(build), "x")->position.x,
            drawn(s.frame(build), "x")->position.y, 4.0f, 4.0f);
    s.click(text, build);
    s.frame(build);
    press();
    check(inner == 1 && outer == 0 && global == 0, "the focused child beats its window");
    wantInner = false;
    s.frame(build);
    s.frame(build);
    press();
    check(outer == 1 && inner == 0, "the window has it when the child stops asking");

    s.harness.click(side.x + 100.0f, side.y + 100.0f, build);
    s.frame(build);
    press();
    check(other == 1 && outer == 0 && global == 0, "another window, another winner");
    s.key(ig::KeyCode::G, build, true);
    check(lone == 1, "a global route nobody else wants");
}

// Every text command fits inside its clip from top to bottom.
bool textFits(const ig::DrawData& data, const char* what)
{
    bool fits = true;
    for (size_t i = 0u; i < data.commands.size(); ++i)
    {
        if (data.commands[i].type != ig::DrawCommandType::Text) continue;
        const ig::TextCommand& text = data.commands[i].payload.text;
        if (text.position.y >= text.clip.y - 0.5f &&
                text.position.y + text.logicalSize <= text.clip.bottom() + 0.5f)
            continue;
        fits = false;
        printf("%s: \"%.*s\" y %.1f size %.1f clip %.1f..%.1f\n", what, int(text.textSize),
                reinterpret_cast<const char*>(data.textBytes.data() + text.textOffset),
                double(text.position.y), double(text.logicalSize), double(text.clip.y),
                double(text.clip.bottom()));
    }
    return fits;
}

void testFontScale()
{
    Scene s;
    bool checked = true, header = true, node = true;
    float value = 0.5f;
    int current = 0;
    ig::String text("typed");
    const ig::StringView items[] = { "first", "second" };
    bool modal = false;
    const auto build = [&](ig::Context& c)
    {
        if (c.beginWindow("title", ig::Rect(10.0f, 10.0f, 600.0f, 780.0f)))
        {
            if (c.beginMenuBar(ig::Rect(0.0f, 0.0f, 500.0f, c.theme().menuBarHeight + 16.0f)))
            {
                if (c.beginMenu("File")) c.endMenu();
                c.endMenuBar();
            }
            c.spacing(40.0f);
            c.label("plain");
            c.button("button");
            c.smallButton("small");
            c.checkbox("check", checked);
            c.radioButton("radio", true);
            c.sliderFloat("slider", value, 0.0f, 1.0f);
            c.inputText("input", text);
            c.comboBox("combo", current, ig::Span<const ig::StringView>(items, 2u));
            c.selectable("selectable", false);
            c.collapsingHeader("header", header);
            c.treeNode("node", node);
            if (c.beginTabBar("tabs"))
            {
                if (c.beginTabItem("one")) c.endTabItem();
                c.endTabBar();
            }
            c.endWindow();
        }
        if (modal)
        {
            bool open = true;
            ig::MessageBoxOptions options;
            options.showCancel = true;
            options.showDiscard = true;
            c.messageBox("Question", "Keep it?", open, options);
        }
    };

    const float plainSize = drawn(s.frame(build), "plain")->logicalSize;
    const size_t plainVertices = s.frame(build).vertices.size();
    const float barHeight = drawn(s.frame(build), "button")->position.y -
                            drawn(s.frame(build), "plain")->position.y;
    s.context.setFontScale(0.0f);
    s.context.setFontScale(-2.0f);
    s.context.setFontScale(nanf(""));
    s.context.setFontScale(HUGE_VALF);
    s.context.setFontScale(1000.0f);
    check(s.context.fontScale() == 1.0f, "invalid scales are ignored");
    s.context.setFontScale(1.0f);
    check(s.frame(build).vertices.size() == plainVertices &&
                    near(drawn(s.frame(build), "plain")->logicalSize, plainSize),
            "scale 1 changes nothing");

    const float scales[] = { 1.5f, 2.0f };
    for (const float scale: scales)
    {
        modal = false;
        s.context.setFontScale(scale);
        s.frame(build);
        const ig::DrawData& data = s.frame(build);
        check(near(drawn(data, "plain")->logicalSize, plainSize * scale), "drawing follows");
        check(near(s.context.textMetrics("ab", 0.0f).width, plainSize * scale), "measuring follows");
        check(drawn(data, "button")->position.y - drawn(data, "plain")->position.y > barHeight,
                "rows grow");
        check(textFits(data, "widgets"), "no text is cut in the widgets");
        modal = true;
        s.frame(build);
        check(textFits(s.frame(build), "message box"), "nor in a message box");
    }
    s.context.setFontScale(1.0f);
    modal = false;
    s.frame(build);
    check(s.frame(build).vertices.size() == plainVertices, "and back");
}

} // namespace

int main()
{
    testTextLink();
    testImageBackground();
    testCollapsedWindows();
    testWantCapture();
    testKeyOwner();
    testShortcutRoutes();
    testFontScale();
    if (gFailures == 0) printf("window/input gaps: ok\n");
    return gFailures == 0 ? 0 : 1;
}
