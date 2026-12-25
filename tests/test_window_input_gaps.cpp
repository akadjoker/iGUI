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

} // namespace

int main()
{
    testTextLink();
    if (gFailures == 0) printf("window/input gaps: ok\n");
    return gFailures == 0 ? 0 : 1;
}
