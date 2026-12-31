// Combo header flags, framed and full width tree rows with Left to the parent, the colour edit flags
// (preview, HSV and hex fields, hue wheel, defaults) and plots over a getter or a stride.

#include "AllocCounter.hpp"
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

using Combo = ig::Context::ComboFlags;
using Edit = ig::Context::ColorEditFlags;
const ig::Rect kWindow(0.0f, 0.0f, 600.0f, 600.0f);

struct Scene
{
    ig::TestBackend backend;
    ig::Context context;
    ig::Harness harness;

    Scene()
            : context(backend),
              harness(context)
    {
    }

    template<typename Build>
    void key(ig::KeyCode code, const Build& build)
    {
        context.pushEvent(ig::Event::keyDown(code));
        harness.frame(build);
        context.pushEvent(ig::Event::keyUp(code));
        harness.frame(build);
    }
    template<typename Build>
    void click(const ig::Rect& rect, const Build& build)
    {
        harness.click(rect.x + rect.width * 0.5f, rect.y + rect.height * 0.5f, build);
        harness.frame(build);
    }
    template<typename Build>
    void type(const char* text, const Build& build)
    {
        context.pushEvent(ig::Event::textInput(text));
        harness.frame(build);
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

size_t vertexCount(const ig::DrawData& data, const ig::Color& color)
{
    size_t count = 0u;
    for (size_t i = 0u; i < data.vertices.size(); ++i)
    {
        const ig::Color& c = data.vertices[i].color;
        if (c.r == color.r && c.g == color.g && c.b == color.b && c.a == color.a) ++count;
    }
    return count;
}

bool finite(const ig::DrawData& data)
{
    for (size_t i = 0u; i < data.vertices.size(); ++i)
    {
        const ig::Vec2& p = data.vertices[i].position;
        if (!(p.x - p.x == 0.0f) || !(p.y - p.y == 0.0f)) return false;
    }
    return true;
}

// DrawData only views the context's buffers: a frame to compare later is copied.
using Shape = ct::Vector<ig::Vec2>;

Shape shapeOf(const ig::DrawData& data)
{
    Shape shape;
    for (size_t i = 0u; i < data.vertices.size(); ++i) shape.push_back(data.vertices[i].position);
    return shape;
}

bool sameGeometry(const Shape& a, const Shape& b)
{
    if (a.size() != b.size()) return false;
    for (size_t i = 0u; i < a.size(); ++i)
        if (a[i].x != b[i].x || a[i].y != b[i].y) return false;
    return true;
}

void testComboHeaders()
{
    Scene s;
    unsigned flags = 0u;
    float width = 200.0f;
    ig::Rect header, after, row;
    bool open = false;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        open = c.beginCombo("c", "abcdef", width, 4, flags);
        if (open)
        {
            c.selectable("one", false);
            row = c.itemRect();
            c.endCombo();
        }
        else
            header = c.itemRect();
        c.sameLine();
        c.button("next");
        after = c.itemRect();
        c.endWindow();
    };
    const size_t plain = s.harness.frame(build).vertices.size();
    const float height = header.height;
    const float padding = s.context.theme().windowPadding;
    const float spacing = s.context.theme().itemSpacing;
    const float text = 6.0f * s.context.theme().fontSize * 0.5f;
    check(near(header.width, 200.0f), "default combo width");

    flags = Combo::NoArrowButton;
    check(s.harness.frame(build).vertices.size() < plain, "no arrow is drawn");
    check(near(header.width, 200.0f), "no arrow keeps the width");

    flags = Combo::NoPreview;
    const ig::DrawData& onlyArrow = s.harness.frame(build);
    check(!drawn(onlyArrow, "abcdef"), "no preview text");
    check(near(header.width, height), "no preview is a square");
    check(near(after.x, header.right() + spacing), "the layout advances by the square");

    flags = Combo::WidthFitPreview;
    s.harness.frame(build);
    check(near(header.width, text + padding * 2.0f + height * 0.2f), "fits the preview");
    check(near(after.x, header.right() + spacing), "the layout advances by the fitted width");
    flags = Combo::WidthFitPreview | Combo::NoArrowButton;
    s.harness.frame(build);
    check(near(header.width, text + padding), "fits the preview without an arrow");

    flags = Combo::NoPreview;
    s.harness.frame(build);
    s.click(header, build);
    check(open, "the square opens");
    check(row.width > 200.0f - padding * 3.0f - s.context.theme().scrollbarWidth,
            "no preview: the popup has the width given");
    s.key(ig::KeyCode::Escape, build);

    flags = Combo::NoPreview | Combo::PopupAlignLeft;
    width = 300.0f;
    ig::Rect shifted;
    const auto right = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        if (c.beginCombo("c", "x", ig::Rect(400.0f, 10.0f, 200.0f, 28.0f), 4, flags))
        {
            c.selectable("one", false);
            row = c.itemRect();
            c.endCombo();
        }
        else
            shifted = c.itemRect();
        c.endWindow();
    };
    s.harness.frame(right);
    s.click(shifted, right);
    check(row.x < shifted.x - 100.0f, "a wider popup grows leftwards");
    check(row.right() <= shifted.right() + 0.5f, "and ends with the header");
    s.key(ig::KeyCode::Escape, right);

    flags = 0u;
    width = 4.0f;
    check(finite(s.harness.frame(build)), "narrower than the arrow");
    flags = Combo::NoPreview;
    check(finite(s.harness.frame(build)), "square from a narrow width");
    check(near(header.width, height), "still a square");
    s.click(header, build);
    check(open && finite(s.harness.frame(build)), "narrow combo opens");
}

void testComboBoxFlags()
{
    Scene s;
    const ig::StringView items[] = { "a", "a much longer item", "b" };
    int current = 0;
    unsigned flags = Combo::WidthFitPreview;
    ig::Rect header, after;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        c.comboBox("c", current, ig::Span<const ig::StringView>(items, 3), 200.0f, flags);
        header = c.itemRect();
        c.sameLine();
        c.button("next");
        after = c.itemRect();
        c.endWindow();
    };
    s.harness.frame(build);
    const float narrow = header.width;
    const float spacing = s.context.theme().itemSpacing;
    check(narrow < 80.0f, "fits a short item");
    check(near(after.x, header.right() + spacing), "advance follows the fit");

    s.click(header, build);
    const ig::DrawData& open = s.harness.frame(build);
    const ig::TextCommand* longest = drawn(open, "a much longer item");
    check(longest != nullptr, "the list is open");
    if (longest)
    {
        const float textWidth = 18.0f * s.context.theme().fontSize * 0.5f;
        check(longest->clip.right() >= longest->position.x + textWidth - 0.5f,
                "the popup holds the longest item");
        s.harness.click(longest->position.x + 2.0f, longest->position.y + 2.0f, build);
        s.harness.frame(build);
    }
    check(current == 1, "picked from the fitted combo");
    check(header.width > narrow, "the header refits");
    check(near(after.x, header.right() + spacing), "advance refits");

    flags = Combo::NoPreview;
    s.harness.frame(build);
    check(near(header.width, header.height) && near(after.x, header.right() + spacing),
            "comboBox without preview");
}

void testTrees()
{
    Scene s;
    s.context.setKeyboardNavigation(true);
    bool root = true, child = false, leaf = false;
    ig::TreeStyle style;
    ig::Rect rects[3];
    bool focused[3] = {};
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        root = c.treeNode("root", root, style);
        rects[0] = c.itemRect();
        focused[0] = c.isItemFocused();
        if (root)
        {
            c.indent();
            leaf = c.treeNode("first", leaf, style);
            rects[1] = c.itemRect();
            focused[1] = c.isItemFocused();
            child = c.treeNode("second", child, style);
            rects[2] = c.itemRect();
            focused[2] = c.isItemFocused();
            c.unindent();
        }
        c.endWindow();
    };
    s.harness.frame(build);
    s.click(rects[2], build);
    check(child && focused[2], "clicked node is open and focused");
    s.key(ig::KeyCode::Left, build);
    check(child, "without the flag Left leaves the node alone");

    style.navLeftJumpsToParent = true;
    s.click(rects[2], build);
    s.click(rects[2], build);
    check(child && focused[2], "open again");
    s.key(ig::KeyCode::Left, build);
    check(!child && focused[2], "Left closes an open node");
    s.key(ig::KeyCode::Right, build);
    check(child && focused[2], "Right opens it");
    s.key(ig::KeyCode::Left, build);
    s.key(ig::KeyCode::Left, build);
    check(focused[0] && !focused[2], "Left on a closed node goes to the parent");
    check(root, "and leaves the parent open");
    s.key(ig::KeyCode::Left, build);
    check(!root, "Left closes the parent");
    s.key(ig::KeyCode::Left, build);
    check(!root && focused[0], "a root has nowhere to go");
    s.key(ig::KeyCode::Right, build);
    check(root, "Right opens the root");

    style = ig::TreeStyle();
    s.harness.frame(build);
    const ig::Color frame = s.context.theme().collapsibleHeaderBg;
    const size_t before = vertexCount(s.harness.frame(build), frame);
    const float indented = rects[2].x;
    style.framed = true;
    check(vertexCount(s.harness.frame(build), frame) > before, "framed nodes have a background");
    style.spanFullWidth = true;
    s.harness.frame(build);
    check(near(rects[2].x, rects[0].x) && rects[2].x < indented, "full width starts at the edge");
    check(near(rects[2].right(), rects[0].right()), "and ends at the content edge");
    const bool wasOpen = child;
    s.harness.click(rects[2].x + 2.0f, rects[2].y + rects[2].height * 0.5f, build);
    check(child != wasOpen, "the indentation belongs to the row");

    bool header = false;
    ig::Rect headerRect;
    const auto headers = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        c.indent();
        header = c.collapsingHeader("h", header, style);
        headerRect = c.itemRect();
        c.unindent();
        c.endWindow();
    };
    s.harness.frame(headers);
    check(near(headerRect.x, rects[0].x), "a header spans the full width too");
}

void testSwatch()
{
    Scene s;
    float rgba[4] = { 1.0f, 0.0f, 0.0f, 0.5f };
    unsigned flags = Edit::NoInputs;
    ig::Rect swatch, after;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        c.colorEdit4("tint", rgba, 300.0f, flags);
        swatch = c.itemRect();
        c.sameLine();
        c.button("next");
        after = c.itemRect();
        c.endWindow();
    };
    const ig::Color dark(68u, 68u, 75u, 255u), opaque(255u, 0u, 0u, 255u);
    const ig::DrawData& plain = s.harness.frame(build);
    check(drawn(plain, "tint") != nullptr && vertexCount(plain, dark) == 0u, "plain swatch");
    const float spacing = s.context.theme().itemSpacing;
    const float labelled = after.x;

    flags = Edit::NoInputs | Edit::NoLabel;
    const ig::DrawData& bare = s.harness.frame(build);
    check(!drawn(bare, "tint"), "no label drawn");
    check(near(after.x, swatch.right() + spacing) && after.x < labelled - 1.0f,
            "no room for the label");

    flags = Edit::NoInputs | Edit::AlphaPreview;
    const ig::DrawData& checked = s.harness.frame(build);
    check(vertexCount(checked, dark) > 0u, "checkerboard under a translucent colour");
    const size_t solid = vertexCount(checked, opaque);
    flags = Edit::NoInputs | Edit::AlphaPreviewHalf;
    const ig::DrawData& halved = s.harness.frame(build);
    check(vertexCount(halved, opaque) > solid && vertexCount(halved, dark) > 0u, "half opaque");
    rgba[3] = 1.0f;
    check(vertexCount(s.harness.frame(build), dark) == 0u, "an opaque colour has no checker");
}

// Drags the field that shows `label` sideways; one pixel is one step of an integer field.
template<typename Build>
void dragField(Scene& s, const char* label, float pixels, const Build& build)
{
    const ig::TextCommand* text = drawn(s.harness.frame(build), label);
    check(text != nullptr, label);
    if (!text) return;
    const float x = text->position.x + 2.0f, y = text->position.y + 4.0f;
    s.harness.drag(x, y, x + pixels, y, build);
    s.harness.frame(build);
}

void testHsvFields()
{
    Scene s;
    float rgb[3] = { 0.5f, 0.5f, 0.5f };
    bool changed = false;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        changed = c.colorEdit3("c", rgb, 400.0f, Edit::DisplayHsv) || changed;
        c.endWindow();
    };
    const ig::DrawData& first = s.harness.frame(build);
    check(drawn(first, "H:0") && drawn(first, "S:0") && drawn(first, "V:128"), "HSV fields");
    check(!changed && rgb[0] == 0.5f, "showing HSV changes nothing");

    dragField(s, "H:0", 40.0f, build);
    const ig::DrawData& turned = s.harness.frame(build);
    check(!drawn(turned, "H:0"), "a grey keeps the hue chosen");
    check(!changed && rgb[0] == 0.5f && rgb[2] == 0.5f, "and stays the same grey");

    dragField(s, "S:0", 300.0f, build);
    check(changed && rgb[0] != rgb[1], "saturating gives the hue");
    check(drawn(s.harness.frame(build), "S:255") != nullptr, "full saturation");

    dragField(s, "V:128", -300.0f, build);
    check(rgb[0] == 0.0f && rgb[1] == 0.0f && rgb[2] == 0.0f, "black");
    check(drawn(s.harness.frame(build), "S:255") != nullptr, "black keeps the saturation");
    dragField(s, "V:0", 400.0f, build);
    const float top = fmaxf(rgb[0], fmaxf(rgb[1], rgb[2]));
    const float bottom = fminf(rgb[0], fminf(rgb[1], rgb[2]));
    check(top == 1.0f && bottom == 0.0f, "value restores the colour");

    rgb[0] = 0.0f;
    rgb[1] = 1.0f;
    rgb[2] = 0.0f;
    check(drawn(s.harness.frame(build), "H:85") != nullptr, "a change from outside is read");

    rgb[0] = nanf("");
    rgb[1] = -1.0f;
    check(finite(s.harness.frame(build)), "NaN channels draw");
}

void testHsvBytes()
{
    Scene s;
    ig::Color value(10u, 10u, 10u, 200u);
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        c.colorEdit4("c", value, 500.0f, Edit::DisplayHsv);
        c.endWindow();
    };
    dragField(s, "H:0", 100.0f, build);
    const ig::TextCommand* hue = drawn(s.harness.frame(build), "H:0");
    check(!hue && value == ig::Color(10u, 10u, 10u, 200u), "bytes: grey keeps the hue");
    dragField(s, "S:0", 300.0f, build);
    check(value.r != value.g && value.a == 200u, "bytes: saturating");
}

void testHexField()
{
    Scene s;
    float rgba[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
    int count = 3;
    bool changed = false;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        if (count == 3) changed = c.colorEdit3("c", rgba, 300.0f, Edit::DisplayHex) || changed;
        else
            changed = c.colorEdit4("d", rgba, 300.0f, Edit::DisplayHex) || changed;
        c.endWindow();
    };
    const auto focus = [&](const char* shown)
    {
        const ig::TextCommand* text = drawn(s.harness.frame(build), shown);
        check(text != nullptr, shown);
        if (!text) return;
        s.harness.click(text->position.x + 2.0f, text->position.y + 4.0f, build);
        s.harness.frame(build);
    };
    focus("#FF0000");
    s.type("00ff", build);
    check(!changed && rgba[0] == 1.0f && rgba[1] == 0.0f, "four digits change nothing");
    check(drawn(s.harness.frame(build), "00FF") != nullptr, "the half typed text stays");
    s.type("zz", build);
    check(drawn(s.harness.frame(build), "00FF") != nullptr, "letters outside hex are refused");
    s.type("80", build);
    check(changed && rgba[0] == 0.0f && rgba[1] == 1.0f && near(rgba[2] * 255.0f, 128.0f),
            "six digits apply");
    s.key(ig::KeyCode::Escape, build);
    check(drawn(s.harness.frame(build), "#00FF80") != nullptr, "shown with its mark");

    count = 4;
    changed = false;
    rgba[3] = 1.0f;
    focus("#00FF80FF");
    s.type("#102030", build);
    check(near(rgba[0] * 255.0f, 16.0f) && rgba[3] == 1.0f, "six digits keep the alpha");
    s.type("40", build);
    check(near(rgba[3] * 255.0f, 64.0f) && near(rgba[2] * 255.0f, 48.0f), "eight set the alpha");
    s.key(ig::KeyCode::Escape, build);

    rgba[0] = 1.0f;
    check(drawn(s.harness.frame(build), "#FF203040") != nullptr, "follows the colour");
}

void testWheel()
{
    Scene s;
    ig::Color value(255u, 0u, 0u, 255u);
    ig::Rect origin;
    unsigned flags = Edit::PickerHueWheel;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        c.colorButton("##origin", value, ig::Rect(0.0f, 0.0f, 4.0f, 4.0f));
        origin = c.itemRect();
        c.colorEdit("##p", value, ig::Rect(10.0f, 10.0f, 300.0f, 200.0f), flags);
        c.endWindow();
    };
    check(finite(s.harness.frame(build)), "wheel draws");
    // A 200 pixel wheel: ring between 80 and 100, triangle corners at 79.
    const auto press = [&](float degrees, float radius)
    {
        const float angle = degrees * 3.14159265f / 180.0f;
        s.harness.click(origin.x + 110.0f + cosf(angle) * radius,
                origin.y + 110.0f + sinf(angle) * radius, build);
        s.harness.frame(build);
    };
    press(120.0f, 90.0f);
    check(value.g == 255u && value.r < 8u && value.b < 8u, "ring picks the hue");
    press(240.0f, 77.0f);
    check(value.r > 240u && value.g > 250u && value.b > 240u, "white corner");
    press(0.0f, 77.0f);
    check(value.g < 10u, "black corner");
    press(120.0f, 77.0f);
    check(value.g > 245u && value.r < 8u && value.b < 8u, "the hue survived black and white");

    s.harness.drag(origin.x + 110.0f, origin.y + 110.0f, origin.x + 500.0f, origin.y + 110.0f,
            build);
    check(value.g < 200u, "a drag outside stays on the triangle");

    const ig::Color before = value;
    press(45.0f, 140.0f);
    check(value == before, "outside the wheel does nothing");

    flags = 0u;
    s.context.setColorEditOptions(Edit::PickerHueWheel);
    value = ig::Color(255u, 0u, 0u, 255u);
    press(120.0f, 90.0f);
    check(value.g == 255u && value.r < 8u, "wheel by default option");
}

void testDefaultOptions()
{
    Scene s;
    float rgb[3] = { 1.0f, 0.0f, 0.0f };
    unsigned flags = 0u;
    ig::Rect swatch;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        c.colorEdit3("c", rgb, 300.0f, flags);
        swatch = c.itemRect();
        c.endWindow();
    };
    check(drawn(s.harness.frame(build), "R:255") != nullptr, "RGB without options");
    s.context.setColorEditOptions(Edit::DisplayHsv | Edit::Float | Edit::NoLabel);
    const ig::DrawData& changed = s.harness.frame(build);
    check(drawn(changed, "S:1.000") != nullptr, "default display and type");
    check(drawn(changed, "c") != nullptr, "NoLabel is not an option");
    flags = Edit::DisplayRgb | Edit::Uint8;
    check(drawn(s.harness.frame(build), "R:255") != nullptr, "the call wins");

    flags = 0u;
    s.context.setColorEditOptions(Edit::DisplayHsv | Edit::PickerHueWheel);
    s.click(swatch, build);
    const ig::DrawData& popup = s.harness.frame(build);
    check(finite(popup) && vertexCount(popup, ig::Color(0u, 0u, 0u, 255u)) > 0u,
            "the popup draws the triangle");
    s.context.setColorEditOptions(0u);
}

// The popup's hue bar and the HSV fields show one hue, even for a grey.
void testHsvPopup()
{
    Scene s;
    float rgb[3] = { 0.5f, 0.5f, 0.5f };
    ig::Rect swatch;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        c.colorEdit3("c", rgb, 400.0f, Edit::DisplayHsv);
        swatch = c.itemRect();
        c.endWindow();
    };
    s.harness.frame(build);
    dragField(s, "H:0", 40.0f, build);
    check(drawn(s.harness.frame(build), "H:40") != nullptr, "hue set in the field");
    s.click(ig::Rect(swatch.x, swatch.y, swatch.height, swatch.height), build);
    // The popup is under the swatch, its hue bar right of the 170 pixel square.
    const float padding = s.context.theme().windowPadding;
    const float x = swatch.x + 1.0f + padding + 170.0f + padding + 7.0f;
    const float y = swatch.y + swatch.height + s.context.theme().itemSpacing + padding + 85.0f;
    s.harness.click(x, y, build);
    s.harness.frame(build);
    check(!drawn(s.harness.frame(build), "H:40"), "the hue bar moves the H field");
    check(rgb[0] == 0.5f && rgb[1] == 0.5f && rgb[2] == 0.5f, "and the grey stays");
}

struct Sample
{
    float value;
    float other;
};

float readSample(void* user, int index)
{
    return static_cast<const Sample*>(user)[index].value;
}

void testPlots()
{
    Scene s;
    const float plain[5] = { 1.0f, 4.0f, 2.0f, 8.0f, 3.0f };
    Sample samples[5];
    for (int i = 0; i < 5; ++i) samples[i] = Sample{ plain[i], -100.0f };
    int mode = 0;
    bool histogram = false;
    float low = 0.0f, high = 0.0f;
    int count = 5;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        const ig::Rect r(0.0f, 0.0f, 300.0f, 100.0f);
        if (mode == 0 && !histogram) c.plotLines("p", plain, count, r, 1, "", low, high);
        if (mode == 0 && histogram) c.plotHistogram("p", plain, count, r, 1, "", low, high);
        if (mode == 1 && !histogram) c.plotLines("p", readSample, samples, count, r, 1, "", low, high);
        if (mode == 1 && histogram)
            c.plotHistogram("p", readSample, samples, count, r, 1, "", low, high);
        if (mode == 2 && !histogram)
            c.plotLines("p", &samples[0].value, count, r, 1, "", low, high, sizeof(Sample));
        if (mode == 2 && histogram)
            c.plotHistogram("p", &samples[0].value, count, r, 1, "", low, high, sizeof(Sample));
        c.endWindow();
    };
    for (int h = 0; h < 2; ++h)
    {
        histogram = h != 0;
        mode = 0;
        const Shape array = shapeOf(s.harness.frame(build));
        mode = 1;
        check(sameGeometry(array, shapeOf(s.harness.frame(build))), "a getter draws as the array");
        mode = 2;
        check(sameGeometry(array, shapeOf(s.harness.frame(build))), "a stride draws as the array");
    }

    const float automatic = ig::Context::PlotAutoScale;
    mode = 0;
    histogram = false;
    const auto scaled = [&](float a, float b)
    {
        low = a;
        high = b;
        return shapeOf(s.harness.frame(build));
    };
    check(sameGeometry(scaled(automatic, 20.0f), scaled(1.0f, 20.0f)), "automatic minimum");
    check(sameGeometry(scaled(-4.0f, automatic), scaled(-4.0f, 8.0f)), "automatic maximum");
    check(sameGeometry(scaled(automatic, automatic), scaled(0.0f, 0.0f)), "both automatic");
    check(!sameGeometry(scaled(automatic, 20.0f), scaled(0.0f, 0.0f)), "one side stays fixed");
    low = high = 0.0f;

    mode = 1;
    s.harness.frame(build);
    const unsigned long long allocations = gAllocs;
    s.harness.frame(build);
    check(gAllocs == allocations, "no allocation on a getter plot");

    for (int m = 0; m < 3; ++m)
    {
        mode = m;
        count = 1;
        check(finite(s.harness.frame(build)), "one sample");
        count = 0;
        check(finite(s.harness.frame(build)), "no samples");
    }
    count = 5;
    mode = 1;
    samples[2].value = nanf("");
    histogram = false;
    check(finite(s.harness.frame(build)), "NaN sample in lines");
    histogram = true;
    check(finite(s.harness.frame(build)), "NaN sample in bars");

    int hovered = 0;
    const auto edges = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        const ig::Rect r(0.0f, 0.0f, 300.0f, 100.0f);
        c.plotLines("zero", plain, 5, r, 0, "", 0.0f, 0.0f, 0);
        hovered = c.plotLines("none", static_cast<ig::Context::PlotGetter>(nullptr), nullptr, 5,
                ig::Rect(0.0f, 120.0f, 300.0f, 100.0f));
        c.endWindow();
    };
    check(finite(s.harness.frame(edges)) && hovered == -1, "stride 0 and a null getter");
}

void testIdle()
{
    Scene s;
    float rgb[3] = { 0.2f, 0.4f, 0.6f };
    bool open = true, node = false;
    ig::TreeStyle style;
    style.spanFullWidth = style.framed = style.navLeftJumpsToParent = true;
    s.context.setKeyboardNavigation(true);
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        open = c.treeNode("a", open, style);
        node = c.treeNode("b", node, style);
        c.colorEdit3("hsv", rgb, 300.0f, Edit::DisplayHsv | Edit::AlphaPreview);
        c.colorEdit3("hex", rgb, 300.0f, Edit::DisplayHex);
        if (c.beginCombo("c", "x", 100.0f, 4, Combo::WidthFitPreview)) c.endCombo();
        c.endWindow();
    };
    for (int i = 0; i < 4; ++i) s.harness.frame(build);
    const unsigned long long allocations = gAllocs;
    for (int i = 0; i < 4; ++i) s.harness.frame(build);
    check(gAllocs == allocations, "no allocation when nothing changes");
}

} // namespace

int main()
{
    testComboHeaders();
    testComboBoxFlags();
    testTrees();
    testSwatch();
    testHsvFields();
    testHsvBytes();
    testHsvPopup();
    testHexField();
    testWheel();
    testDefaultOptions();
    testPlots();
    testIdle();
    if (gFailures) printf("%d failures\n", gFailures);
    else printf("ok\n");
    return gFailures ? 1 : 0;
}
