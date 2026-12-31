// Columns, palettes, the keys of the multiline field, where the log goes and the free tooltip.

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

class ClipboardBackend : public ig::TestBackend
{
public:
    ig::String clipboard;
    bool setClipboardText(ig::StringView text) override
    {
        clipboard = ig::String(text.data(), text.size());
        return true;
    }
};

struct Scene
{
    ClipboardBackend backend;
    ig::Context context;
    ig::Harness harness;

    Scene()
            : backend(),
              context(backend),
              harness(context)
    {
    }
};

const ig::Rect kBounds(10.0f, 10.0f, 400.0f, 400.0f);

ig::Vec2 middle(const ig::Rect& r)
{
    return ig::Vec2(r.x + r.width * 0.5f, r.y + r.height * 0.5f);
}

bool same(const ig::String& text, const char* expected)
{
    const bool equal = strcmp(text.c_str(), expected) == 0;
    if (!equal) printf("  got <%s>\n", text.c_str());
    return equal;
}

void testColumns()
{
    Scene s;
    ig::Rect cells[6];
    ig::Rect after;
    float widths[3] = { 0.0f, 0.0f, 0.0f };
    int index = -1;
    int count = -1;
    int outside = -1;
    float ask = -1.0f;
    const auto build = [&](ig::Context& ui)
    {
        if (ui.beginWindow("w", kBounds))
        {
            if (ui.beginColumns("cols", 3))
            {
                if (ask >= 0.0f) ui.setColumnWidth(0, ask);
                for (int i = 0; i < 6; ++i)
                {
                    if (i == 1) ui.button("tall");
                    ui.label("cell");
                    cells[i] = ui.itemRect();
                    if (i == 1)
                    {
                        index = ui.columnIndex();
                        count = ui.columnCount();
                    }
                    ui.nextColumn();
                }
                for (int i = 0; i < 3; ++i) widths[i] = ui.columnWidth(i);
                ui.endColumns();
            }
            outside = ui.columnCount();
            ui.button("after");
            after = ui.itemRect();
            ui.endWindow();
        }
    };
    s.harness.frame(build);
    s.harness.frame(build);
    check(index == 1 && count == 3 && outside == 1, "columns know where they are");
    check(fabsf(widths[0] - widths[1]) < 0.5f && fabsf(widths[1] - widths[2]) < 0.5f,
            "columns start even");
    check(cells[1].x > cells[0].x + widths[0] - 1.0f && cells[2].x > cells[1].x, "side by side");
    check(cells[0].y == cells[2].y, "the same row");
    check(cells[3].y >= cells[1].y + cells[1].height && cells[3].x == cells[0].x,
            "the next row is below the tallest cell");
    check(after.y >= cells[3].y + cells[3].height && after.x <= cells[0].x + 8.0f,
            "what follows is below the columns");

    const float total = widths[0] + widths[1] + widths[2];
    ask = 60.0f;
    s.harness.frame(build);
    ask = -1.0f;
    s.harness.frame(build);
    check(fabsf(widths[0] - 60.0f) < 1.0f, "setColumnWidth takes effect");
    check(fabsf(widths[0] + widths[1] + widths[2] - total) < 1.0f, "the neighbour gives the space");

    const float line = cells[3].x + widths[0];
    const float y = cells[3].y + 4.0f;
    const float left = widths[0];
    s.harness.drag(line, y, line + 50.0f, y, build, 5);
    s.harness.frame(build);
    check(fabsf(widths[0] - left - 50.0f) < 2.0f, "a border can be dragged");

    const float kept = widths[0];
    const auto bad = [&](ig::Context& ui)
    {
        if (ui.beginWindow("w", kBounds))
        {
            if (ui.beginColumns("cols", 3))
            {
                ui.setColumnWidth(0, NAN);
                ui.setColumnWidth(9, 10.0f);
                ui.setColumnWidth(-1, 10.0f);
                widths[1] = ui.columnWidth(99);
                ui.endColumns();
            }
            ui.endColumns();
            ui.nextColumn();
            if (ui.beginColumns("none", -4)) ui.endColumns();
            ui.endWindow();
        }
    };
    s.harness.frame(bad);
    s.harness.frame(build);
    check(fabsf(widths[0] - kept) < 0.5f, "nonsense is ignored");
}

void testNestedColumns()
{
    Scene s;
    ig::Rect inner[2];
    ig::Rect second;
    const auto build = [&](ig::Context& ui)
    {
        if (ui.beginWindow("w", kBounds))
        {
            if (ui.beginColumns("outer", 2, false))
            {
                if (ui.beginColumns("inner", 2))
                {
                    ui.label("a");
                    inner[0] = ui.itemRect();
                    ui.nextColumn();
                    ui.label("b");
                    inner[1] = ui.itemRect();
                    ui.endColumns();
                }
                ui.nextColumn();
                ui.label("c");
                second = ui.itemRect();
                ui.endColumns();
            }
            ui.endWindow();
        }
    };
    s.harness.frame(build);
    s.harness.frame(build);
    check(inner[0].x < inner[1].x && inner[1].x < second.x, "columns inside columns");
}

void testPalette()
{
    Scene s;
    ig::Color colors[4] = { ig::Color(255u, 0u, 0u, 255u), ig::Color(0u, 255u, 0u, 255u),
        ig::Color(0u, 0u, 255u, 255u), ig::Color(9u, 8u, 7u, 6u) };
    const ig::Color original[4] = { colors[0], colors[1], colors[2], colors[3] };
    ig::Color value(1u, 2u, 3u, 255u);
    ig::Rect area;
    bool editable = false;
    int changes = 0;
    const auto build = [&](ig::Context& ui)
    {
        if (ui.beginWindow("w", kBounds))
        {
            const bool changed =
                    editable ? ui.colorPaletteEdit("p", ig::Span<ig::Color>(colors, 4u), value, 20.0f)
                             : ui.colorPalette("p", ig::Span<const ig::Color>(colors, 4u), value,
                                       20.0f);
            if (changed) ++changes;
            area = ui.itemRect();
            ui.endWindow();
        }
    };
    s.harness.frame(build);
    const float step = (area.width - 20.0f) / 3.0f;
    const ig::Vec2 first(area.x + 10.0f, area.y + 10.0f);
    s.harness.click(first.x + step, first.y, build);
    check(value == colors[1] && changes == 1, "a click picks the colour");
    s.harness.click(first.x, first.y, build, ig::PointerButton::Right);
    check(colors[0] == original[0], "a fixed palette does not change");
    s.harness.drag(first.x, first.y, first.x + step * 2.0f, first.y, build, 5);
    check(colors[2] == original[2], "nor by a drop");

    editable = true;
    value = original[1];
    s.harness.frame(build);
    s.harness.click(first.x + step * 3.0f, first.y, build, ig::PointerButton::Right);
    check(colors[3] == value, "a right click stores the colour");
    s.harness.drag(first.x, first.y, first.x + step * 2.0f, first.y, build, 5);
    s.harness.frame(build);
    check(colors[2] == original[0], "a drop replaces the colour");
    check(ig::Context::unpackDragColor(ig::Context::packDragColor(original[3])) == original[3],
            "the dragged data holds the colour");
}

void testSwatchDrop()
{
    Scene s;
    ig::Color a(200u, 100u, 50u, 255u);
    ig::Color b(0u, 0u, 0u, 255u);
    ig::Rect from;
    ig::Rect to;
    unsigned flags = ig::Context::ColorEditFlags::DragDrop | ig::Context::ColorEditFlags::NoInputs |
                     ig::Context::ColorEditFlags::NoLabel;
    const auto build = [&](ig::Context& ui)
    {
        if (ui.beginWindow("w", kBounds))
        {
            ui.colorEdit4("a", a, 0.0f, flags);
            from = ui.itemRect();
            ui.colorEdit4("b", b, 0.0f, flags);
            to = ui.itemRect();
            ui.endWindow();
        }
    };
    s.harness.frame(build);
    const ig::Vec2 p = middle(from);
    const ig::Vec2 q = middle(to);
    s.harness.drag(p.x, p.y, q.x, q.y, build, 5);
    s.harness.frame(build);
    check(b == a, "a swatch takes the colour of another");
}

void testHsvColor()
{
    Scene s;
    ig::Color hsv(85u, 255u, 255u, 255u);
    const ig::Color before = hsv;
    ig::Rect swatch;
    bool changed = false;
    const auto build = [&](ig::Context& ui)
    {
        if (ui.beginWindow("w", kBounds))
        {
            changed = ui.colorEdit4("c", hsv, 0.0f,
                    ig::Context::ColorEditFlags::InputHsv | ig::Context::ColorEditFlags::NoInputs |
                            ig::Context::ColorEditFlags::NoLabel);
            swatch = ui.itemRect();
            ui.endWindow();
        }
    };
    const ig::DrawData& data = s.harness.frame(build);
    check(!changed && hsv == before, "a colour in HSV is left alone");
    bool green = false;
    for (size_t i = 0u; i < data.vertices.size(); ++i)
    {
        const ig::Color c = data.vertices[i].color;
        green = green || (c.g == 255u && c.r < 3u && c.b < 3u);
    }
    check(green, "and shown as the colour it is");
}

void testMultilineKeys()
{
    Scene s;
    ig::String text("ab");
    unsigned flags = 0u;
    bool result = false;
    ig::Rect field;
    const auto build = [&](ig::Context& ui)
    {
        if (ui.beginWindow("w", kBounds))
        {
            result = ui.inputTextMultiline("t", text, ig::Rect(0.0f, 0.0f, 200.0f, 100.0f), false,
                    flags);
            field = ui.itemRect();
            ui.endWindow();
        }
    };
    const auto enter = [&](bool ctrl)
    {
        s.harness.queue(ig::Event::keyDown(ig::KeyCode::Enter, ctrl));
        s.harness.frame(build);
        const bool answer = result;
        s.harness.queue(ig::Event::keyUp(ig::KeyCode::Enter));
        s.harness.frame(build);
        return answer;
    };
    s.harness.frame(build);
    s.harness.click(field.x + 150.0f, field.y + 10.0f, build);
    check(enter(false) && same(text, "ab\n"), "Enter breaks the line");
    flags = ig::Context::InputTextFlags::EnterReturnsTrue;
    check(!enter(false) && same(text, "ab\n\n"), "a new line does not confirm");
    check(enter(true) && same(text, "ab\n\n"), "Ctrl+Enter confirms and writes nothing");
    flags |= ig::Context::InputTextFlags::CtrlEnterForNewLine;
    check(enter(false) && same(text, "ab\n\n"), "swapped, Enter confirms");
    check(!enter(true) && same(text, "ab\n\n\n"), "swapped, Ctrl+Enter breaks the line");
    flags = ig::Context::InputTextFlags::CtrlEnterForNewLine;
    check(!enter(false) && same(text, "ab\n\n\n"), "swapped alone, Enter does nothing");

    const auto typeAfterUp = [&](unsigned with)
    {
        text = "one\ntwo";
        flags = 0u;
        s.harness.frame(build);
        s.harness.queue(ig::Event::keyDown(ig::KeyCode::End, true));
        s.harness.frame(build);
        s.harness.queue(ig::Event::keyUp(ig::KeyCode::End));
        flags = with;
        s.harness.queue(ig::Event::keyDown(ig::KeyCode::Up));
        s.harness.frame(build);
        s.harness.queue(ig::Event::keyUp(ig::KeyCode::Up));
        s.harness.queue(ig::Event::textInput("!"));
        s.harness.frame(build);
    };
    typeAfterUp(0u);
    check(same(text, "one!\ntwo"), "Up moves the caret");
    typeAfterUp(ig::Context::InputTextFlags::CaptureUpDown);
    check(same(text, "one\ntwo!"), "unless the arrows are captured");
}

void testMultilinePassword()
{
    // The masked text must measure and draw as the same asterisks typed by hand.
    Scene s;
    Scene t;
    ig::String secret("a\xc3\xa7o\nWi");
    ig::String stars("***\n**");
    const auto scene = [](Scene& on, ig::String& text, unsigned flags) -> size_t
    {
        const auto build = [&](ig::Context& ui)
        {
            if (ui.beginWindow("w", kBounds))
            {
                ui.inputTextMultiline("t", text, ig::Rect(0.0f, 0.0f, 200.0f, 100.0f), false,
                        flags);
                ui.endWindow();
            }
        };
        on.harness.frame(build);
        on.harness.click(150.0f, 70.0f, build);
        on.harness.queue(ig::Event::keyDown(ig::KeyCode::A, true));
        on.harness.frame(build);
        on.harness.queue(ig::Event::keyUp(ig::KeyCode::A));
        on.harness.frame(build);
        return on.harness.vertexCount();
    };
    const size_t masked = scene(s, secret, ig::Context::InputTextFlags::Password);
    const size_t plain = scene(t, stars, 0u);
    check(masked == plain, "a password in several lines is drawn as asterisks");
    check(same(secret, "a\xc3\xa7o\nWi"), "and the text stays");
}

void testLogTargets()
{
    Scene s;
    ig::String out;
    int mode = 0;
    bool finished = false;
    bool open = false;
    bool header = false;
    bool ticked = true;
    int inside = 0;
    char path[64];
    snprintf(path, sizeof(path), "igui_log_test_%p.txt", static_cast<void*>(&s));
    ig::Context::LogOptions options;
    const auto build = [&](ig::Context& ui)
    {
        if (ui.beginWindow("w", kBounds))
        {
            if (mode == 0) ui.logToString(out, options);
            if (mode == 1) ui.logToFile(path, options);
            if (mode == 2) ui.logToFile("no/such/folder/log.txt", options);
            if (mode == 3) ui.logToClipboard(options);
            ui.button("OK");
            ui.checkbox("tick", ticked);
            ui.radioButton("one", false);
            ui.separator();
            if (ui.collapsingHeader("Head", header)) ui.label("in head");
            if (ui.treeNode("Node", open))
            {
                ++inside;
                ui.indent();
                ui.label("leaf");
                ui.unindent();
            }
            finished = ui.logFinish();
            ui.endWindow();
        }
    };
    s.harness.frame(build);
    check(finished && same(out, "OK\ntick\none\nHead\nNode\n"), "a plain log is as before");
    out.clear();
    options.decorations = true;
    options.autoOpenDepth = 1;
    s.harness.frame(build);
    check(same(out, "[ OK ]\n[x] tick\n( ) one\n---\n### Head ###\nin head\n> Node\n    leaf\n"),
            "marks and nodes opened for the log");
    check(!open && !header && inside == 1, "the nodes stay closed");

    mode = 1;
    options = ig::Context::LogOptions();
    s.harness.frame(build);
    check(finished, "the file is written");
    s.harness.frame(build);
    char read[128] = "";
    if (FILE* file = fopen(path, "rb"))
    {
        read[fread(read, 1u, sizeof(read) - 1u, file)] = '\0';
        fclose(file);
    }
    remove(path);
    check(strcmp(read, "OK\ntick\none\nHead\nNode\nOK\ntick\none\nHead\nNode\n") == 0,
            "and the next log goes after it");
    mode = 2;
    s.harness.frame(build);
    check(!finished, "a file that cannot be opened is reported");
    mode = 3;
    s.harness.frame(build);
    check(finished && same(s.backend.clipboard, "OK\ntick\none\nHead\nNode\n"), "the clipboard");
    mode = 4;
    s.harness.frame(build);
    check(!finished, "no log to finish");
}

void testFreeTooltip()
{
    Scene s;
    ig::Vec2 at(300.0f, 200.0f);
    bool pointer = false;
    bool nested = true;
    ig::Rect text;
    const auto build = [&](ig::Context& ui)
    {
        if (ui.beginWindow("w", kBounds))
        {
            if (pointer ? ui.beginTooltipAtPointer() : ui.beginTooltipAt(at))
            {
                nested = ui.beginTooltipAtPointer();
                ui.label("free");
                text = ui.itemRect();
                ui.endTooltip();
            }
            ui.endWindow();
        }
    };
    s.harness.frame(build);
    s.harness.frame(build);
    check(!nested, "one tooltip at a time");
    check(text.x >= 300.0f && text.x < 330.0f && text.y >= 200.0f && text.y < 230.0f,
            "a tooltip at a place");
    at = ig::Vec2(5000.0f, NAN);
    s.harness.frame(build);
    check(text.x + text.width <= 1280.0f && text.x > 1000.0f && text.y >= 0.0f && text.y < 40.0f,
            "kept inside the display");
    pointer = true;
    s.harness.queue(ig::Event::pointerMove(600.0f, 500.0f));
    s.harness.frame(build);
    check(text.x > 600.0f && text.x < 650.0f && text.y > 500.0f && text.y < 550.0f,
            "a tooltip beside the pointer, over nothing");
}

} // namespace

int main()
{
    testColumns();
    testNestedColumns();
    testPalette();
    testSwatchDrop();
    testHsvColor();
    testMultilineKeys();
    testMultilinePassword();
    testLogTargets();
    testFreeTooltip();
    if (gFailures == 0) printf("context extras: ok\n");
    return gFailures == 0 ? 0 : 1;
}
