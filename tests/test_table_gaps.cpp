// Child regions in table cells and property rows, automatic child width and saved size, fixed and
// stretch table columns, grouped and angled headers, lists of items with different heights and the
// look of the scrollbars.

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

using Child = ig::Context::ChildOptions;
using Style = ig::TableStyle;
using Group = ig::TableColumnGroup;
const ig::Rect kWindow(0.0f, 0.0f, 600.0f, 500.0f);
const char* const kState = "igui_table_gaps_state.ini";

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
    void point(float x, float y, const Build& build)
    {
        context.pushEvent(ig::Event::pointerMove(x, y));
        harness.frame(build);
        harness.frame(build);
    }
    template<typename Build>
    void wheel(float x, float y, float amount, const Build& build)
    {
        point(x, y, build);
        ig::Event event;
        event.type = ig::EventType::PointerWheel;
        event.wheelY = amount;
        context.pushEvent(event);
        harness.frame(build);
        harness.frame(build);
    }
    template<typename Build>
    void key(ig::KeyCode code, const Build& build)
    {
        context.pushEvent(ig::Event::keyDown(code));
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

void testChildInCell()
{
    Scene s;
    bool early = true, opened[4] = {};
    ig::Rect inside[4], after;
    float scroll[2] = {};
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        Style style;
        style.scrollY = true;
        style.freezeRows = 1;
        style.height = 200.0f;
        if (c.beginTable("t", 2, style))
        {
            early = c.beginChild("early", 40.0f);
            if (early) c.endChild();
            c.tableNextColumn();
            c.tableHeader("A");
            c.tableNextColumn();
            c.tableHeader("B");
            for (int row = 0; row < 12; ++row)
            {
                c.pushId(static_cast<uint64_t>(row));
                for (int column = 0; column < 2; ++column)
                {
                    c.tableNextColumn();
                    if (row == 0)
                    {
                        opened[column] = c.beginChild("same", 60.0f);
                        if (opened[column])
                        {
                            for (int i = 0; i < 8; ++i)
                            {
                                c.pushId(static_cast<uint64_t>(i));
                                c.button("x");
                                if (i == 0) inside[column] = c.itemRect();
                                c.popId();
                            }
                            scroll[column] = c.scrollY();
                            c.endChild();
                        }
                    }
                    else
                    {
                        c.label("cell");
                        if (row == 1 && column == 0) after = c.itemRect();
                    }
                }
                c.popId();
            }
            c.endTable();
        }
        c.endWindow();
    };
    s.harness.frame(build);
    s.harness.frame(build);
    check(!early, "refused before the first cell");
    check(opened[0] && opened[1], "opened in two cells");
    check(inside[1].x > inside[0].x + 100.0f && near(inside[0].y, inside[1].y), "one per cell");
    check(after.y >= inside[0].y + 50.0f, "the row is as tall as the child");
    const float still = after.y;
    s.wheel(inside[0].x + 4.0f, inside[0].y + 20.0f, -1.0f, build);
    check(after.y == still, "the table does not move while the child can");
    check(scroll[0] > 0.0f, "the child scrolls");
    check(scroll[1] == 0.0f, "the other child does not");
    for (int i = 0; i < 20; ++i) s.wheel(inside[0].x + 4.0f, inside[0].y + 20.0f, -1.0f, build);
    const float below = after.y;
    s.wheel(after.x + 4.0f, after.y + 4.0f, -1.0f, build);
    check(after.y < below, "the wheel outside the child moves the table");
}

void testChildInNestedAndProperty()
{
    Scene s;
    bool child = false, nested = false, row = false, deep = false;
    ig::Rect inner, next, cellText, property;
    const auto build = [&](ig::Context& c)
    {
        child = nested = row = deep = false;
        if (!c.beginWindow("w", kWindow)) return;
        if (c.beginTable("t", 2))
        {
            c.tableNextColumn();
            child = c.beginChild("c", 120.0f);
            if (child)
            {
                nested = c.beginTable("n", 2);
                if (nested)
                {
                    c.tableNextColumn();
                    deep = c.beginChild("d", 40.0f);
                    if (deep)
                    {
                        c.label("deep");
                        c.endChild();
                    }
                    c.tableNextColumn();
                    c.label("n1");
                    c.endTable();
                }
                c.button("in child");
                inner = c.itemRect();
                c.endChild();
            }
            c.tableNextColumn();
            c.label("second");
            cellText = c.itemRect();
            c.endTable();
        }
        if (c.beginPropertyRow("Label"))
        {
            row = c.beginChild("p", 50.0f);
            if (row)
            {
                c.button("prop");
                property = c.itemRect();
                c.endChild();
            }
            c.endPropertyRow();
        }
        c.button("next");
        next = c.itemRect();
        c.endWindow();
    };
    s.harness.frame(build);
    s.harness.frame(build);
    check(child && nested && deep, "table in a child in a cell, with a child of its own");
    check(row, "child in a property row");
    check(cellText.x > inner.x + 100.0f, "the outer table goes on in the second column");
    check(property.x > 100.0f, "the property child is beside its label");
    check(next.y >= property.y + 40.0f, "what follows is below the property child");
}

void testChildOptions()
{
    Scene s;
    float wide = 180.0f, width = 0.0f;
    Child options;
    options.autoWidth = true;
    options.autoHeight = true;
    ig::Rect child;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        if (c.beginChild("auto", options))
        {
            c.button("fills");
            c.dummy(wide, 20.0f);
            width = c.availableWidth();
            c.endChild();
        }
        child = c.itemRect();
        c.endWindow();
    };
    for (int i = 0; i < 4; ++i) s.harness.frame(build);
    const float settled = child.width;
    check(settled >= 180.0f && settled < 220.0f, "as wide as the content");
    s.harness.frame(build);
    check(near(child.width, settled), "no oscillation");
    wide = 300.0f;
    for (int i = 0; i < 4; ++i) s.harness.frame(build);
    check(near(child.width, settled + 120.0f), "grows with the content");
    wide = 100.0f;
    for (int i = 0; i < 4; ++i) s.harness.frame(build);
    check(near(child.width, settled - 80.0f), "shrinks with the content");
    options.maximumSize = ig::Vec2(30.0f, 0.0f);
    options.scrollX = true;
    for (int i = 0; i < 4; ++i) s.harness.frame(build);
    const float limited = child.width;
    s.harness.frame(build);
    check(near(limited, 30.0f) && near(child.width, 30.0f), "limit, with a bar, is stable");
    options.maximumSize = ig::Vec2(NAN, NAN);
    options.minimumSize = ig::Vec2(NAN, NAN);
    for (int i = 0; i < 3; ++i) s.harness.frame(build);
    check(isfinite(child.width) && child.width > 0.0f, "NaN limits are no limits");
}

void testSavedSize()
{
    remove(kState);
    Child options;
    options.width = 150.0f;
    options.height = 80.0f;
    options.resizeX = options.resizeY = true;
    options.saveSize = true;
    ig::Rect child;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        if (c.beginChild("kept", options)) c.endChild();
        child = c.itemRect();
        c.endWindow();
    };
    {
        Scene s;
        s.context.setWindowStatePath(kState);
        s.harness.frame(build);
        s.harness.frame(build);
        const float x = child.x + child.width - 2.0f, y = child.y + child.height * 0.5f;
        s.harness.drag(x, y, x + 60.0f, y, build);
        s.harness.frame(build);
        check(near(child.width, 210.0f), "dragged");
        check(s.context.saveWindowState(), "written");
    }
    {
        Scene s;
        s.context.setWindowStatePath(kState);
        s.harness.frame(build);
        s.harness.frame(build);
        check(near(child.width, 210.0f) && near(child.height, 80.0f), "read back");
    }
    const char* const bad[] = {"nan", "-5", "0", "1e30", "abc", "inf"};
    for (size_t i = 0u; i < sizeof(bad) / sizeof(bad[0]); ++i)
    {
        FILE* file = fopen(kState, "rb");
        char text[4096] = {};
        const size_t size = file ? fread(text, 1u, sizeof(text) - 1u, file) : 0u;
        if (file) fclose(file);
        char* section = size ? strstr(text, "[child:") : nullptr;
        char* at = section ? strstr(section, "size_w=") : nullptr;
        check(at != nullptr, "the key is in the file");
        if (!at) break;
        char* end = strchr(at, '\n');
        file = fopen(kState, "wb");
        if (!file) break;
        fwrite(text, 1u, static_cast<size_t>(at - text), file);
        fprintf(file, "size_w=%s", bad[i]);
        if (end) fputs(end, file);
        fclose(file);
        Scene s;
        s.context.setWindowStatePath(kState);
        s.harness.frame(build);
        s.harness.frame(build);
        check(near(child.width, 150.0f), bad[i]);
    }
    // A file from before children were saved.
    FILE* file = fopen(kState, "wb");
    if (file)
    {
        fputs("[w]\nx=5\ny=6\nwidth=300\nheight=200\n", file);
        fclose(file);
    }
    {
        Scene s;
        s.context.setWindowStatePath(kState);
        s.harness.frame(build);
        s.harness.frame(build);
        check(near(child.width, 150.0f), "old file loads");
    }
    // Only now: a Context writes the file again as it goes.
    remove(kState);
}

void testFlatNavigation()
{
    Scene s;
    s.context.setKeyboardNavigation(true);
    int above = 0, within = 0, below = 0;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        if (c.button("above")) ++above;
        if (c.beginChild("c", 80.0f))
        {
            if (c.button("within")) ++within;
            c.endChild();
        }
        if (c.button("below")) ++below;
        c.endWindow();
    };
    s.harness.frame(build);
    s.harness.frame(build);
    for (int i = 0; i < 3; ++i)
    {
        s.key(ig::KeyCode::Down, build);
        s.key(ig::KeyCode::Enter, build);
    }
    check(above == 1 && within == 1 && below == 1, "arrows go into the child and out");
    above = within = below = 0;
    for (int i = 0; i < 3; ++i)
    {
        s.key(ig::KeyCode::Tab, build);
        s.key(ig::KeyCode::Enter, build);
    }
    check(above == 1 && within == 1 && below == 1, "so does Tab");
}

void testColumnWidths()
{
    Scene s;
    float widths[3] = {100.0f, 0.0f, 0.0f};
    float weights[3] = {1.0f, 3.0f, 1.0f};
    bool visible[3] = {true, true, true};
    ig::Rect cell[3];
    bool horizontal = false, reorder = false;
    size_t given = 3u;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        Style style;
        style.columnWidths = ig::Span<const float>(widths, given);
        style.scrollX = horizontal;
        style.scrollY = horizontal;
        style.height = horizontal ? 200.0f : 0.0f;
        style.reorderable = reorder;
        if (c.beginTable("t", ig::Span<float>(weights, 3), style, 500.0f))
        {
            c.tableColumnVisibility(ig::Span<bool>(visible, 3));
            const char* names[3] = {"A", "B", "C"};
            for (int i = 0; i < 3; ++i)
            {
                if (c.tableNextColumn()) c.tableHeader(names[c.tableColumnIndex()]);
                if (visible[i]) cell[i] = c.itemRect();
            }
            c.endTable();
        }
        c.endWindow();
    };
    s.harness.frame(build);
    s.harness.frame(build);
    check(near(cell[0].width, 100.0f), "fixed column in pixels");
    check(near(cell[1].width, 3.0f * cell[2].width), "the others share by weight");
    check(near(cell[0].width + cell[1].width + cell[2].width, 500.0f), "and fill the table");

    // The grip between the fixed column and a stretch one changes the pixels only.
    const float y = cell[0].y + cell[0].height * 0.5f;
    const float x = cell[0].x + cell[0].width;
    s.harness.drag(x, y, x + 50.0f, y, build);
    s.harness.frame(build);
    check(near(cell[0].width, 150.0f), "fixed column resized");
    check(weights[0] == 1.0f && weights[1] == 3.0f && weights[2] == 1.0f, "weights untouched");
    check(near(cell[0].width + cell[1].width + cell[2].width, 500.0f), "still fills");
    const float edge = cell[1].x + cell[1].width;
    const float before = cell[1].width + cell[2].width;
    s.harness.drag(edge, y, edge - 40.0f, y, build);
    s.harness.frame(build);
    check(near(cell[1].width + cell[2].width, before) && weights[1] < 3.0f && weights[0] == 1.0f,
            "between two stretch columns the weights move");

    visible[0] = false;
    s.harness.frame(build);
    s.harness.frame(build);
    check(near(cell[1].width + cell[2].width, 500.0f), "a hidden fixed column takes nothing");
    visible[0] = true;

    widths[0] = 400.0f;
    widths[1] = 300.0f;
    widths[2] = 200.0f;
    s.context.clearWidgetState();
    horizontal = true;
    for (int i = 0; i < 3; ++i) s.harness.frame(build);
    check(near(cell[0].width, 400.0f) && near(cell[1].width, 300.0f), "pixels kept with scrollX");
    check(cell[2].x > cell[0].x + 690.0f, "laid out past the table");
    ig::Event event;
    event.type = ig::EventType::PointerWheel;
    event.wheelX = -3.0f;
    s.point(cell[0].x + 10.0f, cell[0].y + 5.0f, build);
    const float unscrolled = cell[2].x;
    s.context.pushEvent(event);
    s.harness.frame(build);
    s.harness.frame(build);
    check(cell[2].x < unscrolled - 1.0f, "and they scroll");

    horizontal = false;
    reorder = true;
    s.context.clearWidgetState();
    widths[0] = NAN;
    widths[1] = -10.0f;
    widths[2] = INFINITY;
    weights[0] = weights[1] = weights[2] = 1.0f;
    s.harness.frame(build);
    s.harness.frame(build);
    check(near(cell[0].width, cell[1].width) && near(cell[1].width, cell[2].width),
            "bad widths are stretch columns");
    given = 1u;
    widths[0] = 60.0f;
    s.harness.frame(build);
    s.harness.frame(build);
    check(near(cell[0].width, 60.0f) && near(cell[1].width, 220.0f), "a short list");
    // Dragging the first header onto the last one takes its width with it.
    s.harness.drag(cell[0].x + 20.0f, y, cell[2].x + cell[2].width - 20.0f, y, build, 6);
    s.harness.frame(build);
    s.harness.frame(build);
    check(cell[2].x > cell[1].x && near(cell[2].width, 60.0f), "the width follows the column");
}

void testGroupedHeaders()
{
    Scene s;
    bool visible[4] = {true, true, true, true};
    bool horizontal = false;
    ig::Rect cell[4];
    const Group groups[] = {{"Left", 0, 2}, {"Right", 2, 2}, {"bad", 9, 3}, {"none", 1, 0},
            {"neg", -2, -1}};
    const float widths[4] = {200.0f, 200.0f, 200.0f, 200.0f};
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        Style style;
        style.freezeRows = 2;
        style.scrollX = style.scrollY = horizontal;
        style.height = horizontal ? 200.0f : 0.0f;
        style.freezeCols = horizontal ? 1 : 0;
        if (horizontal) style.columnWidths = ig::Span<const float>(widths, 4);
        if (c.beginTable("t", 4, style, 400.0f))
        {
            c.tableColumnVisibility(ig::Span<bool>(visible, 4));
            c.tableGroupHeadersRow(ig::Span<const Group>(groups, 5));
            const char* names[4] = {"a", "b", "c", "d"};
            for (int i = 0; i < 4; ++i)
            {
                if (c.tableNextColumn()) c.tableHeader(names[c.tableColumnIndex()]);
                if (visible[i]) cell[i] = c.itemRect();
            }
            c.endTable();
        }
        c.endWindow();
    };
    s.harness.frame(build);
    const ig::DrawData* data = &s.harness.frame(build);
    const ig::TextCommand* left = drawn(*data, "Left");
    const ig::TextCommand* right = drawn(*data, "Right");
    check(left && right, "both groups drawn");
    check(!drawn(*data, "bad") && !drawn(*data, "none") && !drawn(*data, "neg"), "bad ranges");
    if (left && right)
    {
        check(left->position.y < cell[0].y, "above the headers");
        check(left->position.x >= cell[0].x && left->position.x < cell[1].x, "over its columns");
        check(right->position.x >= cell[2].x && right->position.x < cell[3].x, "over its columns");
    }
    visible[0] = false;
    s.harness.frame(build);
    data = &s.harness.frame(build);
    left = drawn(*data, "Left");
    check(left && left->position.x >= cell[1].x && left->position.x < cell[2].x,
            "a hidden column leaves the group");
    visible[1] = false;
    s.harness.frame(build);
    data = &s.harness.frame(build);
    check(!drawn(*data, "Left") && drawn(*data, "Right"), "a group with nothing to show is gone");
    visible[0] = visible[1] = true;

    horizontal = true;
    s.context.clearWidgetState();
    for (int i = 0; i < 3; ++i) s.harness.frame(build);
    ig::Event event;
    event.type = ig::EventType::PointerWheel;
    event.wheelX = -2.0f;
    s.point(cell[0].x + 10.0f, cell[0].y + 5.0f, build);
    const float unscrolled = cell[2].x;
    s.context.pushEvent(event);
    s.harness.frame(build);
    data = &s.harness.frame(build);
    check(cell[2].x < unscrolled - 1.0f, "scrolled sideways");
    size_t lefts = 0u;
    for (size_t i = 0u; i < data->commands.size(); ++i)
    {
        const ig::DrawCommand& command = data->commands[i];
        if (command.type != ig::DrawCommandType::Text) continue;
        const ig::TextCommand& text = command.payload.text;
        if (text.textSize == 4u &&
                memcmp(data->textBytes.data() + text.textOffset, "Left", 4u) == 0)
            ++lefts;
    }
    check(lefts >= 1u, "the group split by the frozen column keeps its label");
}

void testAngledHeaders()
{
    Scene s;
    float angle = 35.0f;
    ig::Rect cell, plain;
    const ig::StringView labels[2] = {"Alpha", ""};
    size_t count = 2u;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        if (c.beginTable("t", 2))
        {
            c.tableAngledHeadersRow(ig::Span<const ig::StringView>(labels, count), angle);
            c.tableNextColumn();
            c.tableHeader("a");
            cell = c.itemRect();
            c.tableNextColumn();
            c.tableHeader("b");
            c.endTable();
        }
        c.button("plain");
        plain = c.itemRect();
        c.endWindow();
    };
    s.harness.frame(build);
    s.harness.frame(build);
    const float slanted = cell.y;
    check(slanted > 40.0f && plain.y > cell.y, "a tall row above the headers");
    const float values[] = {0.0f, -35.0f, NAN, INFINITY, 1000.0f};
    for (size_t i = 0u; i < sizeof(values) / sizeof(values[0]); ++i)
    {
        angle = values[i];
        s.harness.frame(build);
        const ig::DrawData& data = s.harness.frame(build);
        check(isfinite(cell.y) && cell.y > 20.0f && cell.y < 400.0f, "bad angles are clamped");
        for (size_t v = 0u; v < data.vertices.size(); ++v)
            if (!isfinite(data.vertices[v].position.x) || !isfinite(data.vertices[v].position.y))
            {
                check(false, "finite vertices");
                break;
            }
    }
    angle = 35.0f;
    count = 0u;
    s.harness.frame(build);
    s.harness.frame(build);
    check(cell.y < slanted, "no labels, a short row");
}

struct Heights
{
    int calls = 0;
    float first = 20.0f;
    bool bad = false;
};

float heightOf(int index, void* user)
{
    Heights& h = *static_cast<Heights*>(user);
    ++h.calls;
    if (h.bad) return index % 3 == 0 ? NAN : (index % 3 == 1 ? -1.0f : INFINITY);
    if (index == 0) return h.first;
    return 20.0f + static_cast<float>(index % 3) * 10.0f;
}

void testVariableList()
{
    Scene s;
    Heights h;
    int items = 30000, first = 0, last = 0;
    float scroll = 0.0f, most = 0.0f, request = -1.0f;
    ig::Rect rect, next;
    bool invalidate = false;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        if (invalidate) c.invalidateVirtualList("list");
        invalidate = false;
        if (c.beginVirtualList("list", items, heightOf, &h, 200.0f, first, last))
        {
            if (request >= 0.0f) c.setScrollY(request);
            request = -1.0f;
            for (int i = first; i < last; ++i)
            {
                c.pushId(static_cast<uint64_t>(i));
                c.button("row", c.virtualListItemRect(i));
                c.popId();
            }
            rect = c.virtualListItemRect(first);
            scroll = c.scrollY();
            most = c.maximumScrollY();
            c.endVirtualList();
        }
        c.button("next");
        next = c.itemRect();
        c.endWindow();
    };
    s.harness.frame(build);
    check(h.calls >= items && h.calls < items + 40, "every height once");
    s.harness.frame(build);
    h.calls = 0;
    s.harness.frame(build);
    check(h.calls > 0 && h.calls < 30, "then only what is in view");
    check(first == 0 && last >= 6 && last <= 10, "range from the top");
    const float total = most;
    // 20, 30, 40 repeating: 30 an item.
    check(total > 899000.0f && total < 900000.0f, "total of all items");

    request = 450000.0f;
    for (int i = 0; i < 3; ++i) s.harness.frame(build);
    check(first >= 14990 && first <= 15001, "the middle");
    check(rect.height >= 20.0f && rect.height <= 40.0f, "rect of its own height");
    check(near(most, total), "total stable while scrolling");
    check(next.y < 260.0f, "what follows is after the region");

    // An item above that grows out of view does not move anything until asked.
    h.first = 520.0f;
    const float at = scroll;
    s.harness.frame(build);
    check(near(scroll, at) && near(most, total), "out of view, unchanged");
    invalidate = true;
    s.harness.frame(build);
    s.harness.frame(build);
    check(near(most, total + 500.0f), "counted once asked");

    // In view: an item above the anchor grows, the first one in view stays.
    h.first = 20.0f;
    invalidate = true;
    s.harness.frame(build);
    request = 25.0f;
    for (int i = 0; i < 3; ++i) s.harness.frame(build);
    check(first <= 1, "second item on top");
    const float offset = scroll;
    h.first = 70.0f;
    s.harness.frame(build);
    s.harness.frame(build);
    check(near(scroll, offset + 50.0f), "the item in view stays put");
    h.calls = 0;
    items += 5;
    s.harness.frame(build);
    check(h.calls < 40, "appending asks only the new items");
    items = 10;
    s.harness.frame(build);
    s.harness.frame(build);
    check(last <= 10 && most < 400.0f, "shrunk");
    items = 0;
    s.harness.frame(build);
    s.harness.frame(build);
    check(first == 0 && last == 0 && most == 0.0f, "empty");
    items = 9;
    h.bad = true;
    invalidate = true;
    s.harness.frame(build);
    s.harness.frame(build);
    check(isfinite(most) && isfinite(scroll), "bad heights");

    bool refused = true;
    s.harness.frame(
            [&](ig::Context& c)
            {
                if (!c.beginWindow("w", kWindow)) return;
                refused = !c.beginVirtualList("n", -1, heightOf, &h, 100.0f, first, last) &&
                        !c.beginVirtualList("m", 3, nullptr, &h, 100.0f, first, last);
                c.endWindow();
            });
    check(refused, "negative count and no callback are refused");

    h.bad = false;
    items = 1000;
    invalidate = true;
    for (int i = 0; i < 3; ++i) s.harness.frame(build);
    const unsigned long long allocations = gAllocs;
    for (int i = 0; i < 5; ++i) s.harness.frame(build);
    check(gAllocs == allocations, "no allocation on a still list");
}

void testScrollbars()
{
    Scene s;
    const ig::Color track(11, 22, 33, 255), thumb(44, 55, 66, 255), hover(77, 88, 99, 255),
            active(111, 122, 133, 255);
    bool hide = false;
    float scroll = 0.0f;
    ig::Rect child;
    const auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("w", kWindow)) return;
        Child options;
        options.width = 200.0f;
        options.height = 100.0f;
        options.hideScrollbar = hide;
        if (c.beginChild("c", options))
        {
            c.dummy(20.0f, 600.0f);
            scroll = c.scrollY();
            c.endChild();
        }
        child = c.itemRect();
        c.endWindow();
    };
    s.context.theme().scrollbarTrack = track;
    s.context.theme().scrollbarThumb = thumb;
    s.context.theme().scrollbarThumbHovered = hover;
    s.context.theme().scrollbarThumbActive = active;
    s.harness.frame(build);
    const ig::DrawData* data = &s.harness.frame(build);
    check(vertexCount(*data, track) == 4u && vertexCount(*data, thumb) == 4u, "track and thumb");
    const float x = child.x + child.width - s.context.theme().padding - 3.0f, y = child.y + 8.0f;
    s.point(x, y, build);
    data = &s.harness.frame(build);
    check(vertexCount(*data, hover) > 0u, "hovered");
    s.context.pushEvent(ig::Event::pointerDown(ig::PointerButton::Left, x, y));
    s.harness.frame(build);
    data = &s.harness.frame(build);
    check(vertexCount(*data, active) > 0u, "held");
    s.context.pushEvent(ig::Event::pointerUp(ig::PointerButton::Left, x, y));
    s.harness.frame(build);
    s.context.theme().scrollbarRounding = 6.0f;
    s.context.theme().scrollbarPadding = 2.0f;
    s.point(400.0f, 400.0f, build);
    data = &s.harness.frame(build);
    check(vertexCount(*data, thumb) > 4u, "rounded");
    s.context.theme().scrollbarRounding = NAN;
    s.context.theme().scrollbarPadding = INFINITY;
    data = &s.harness.frame(build);
    for (size_t v = 0u; v < data->vertices.size(); ++v)
        if (!isfinite(data->vertices[v].position.x) || !isfinite(data->vertices[v].position.y))
        {
            check(false, "finite vertices");
            break;
        }
    hide = true;
    s.harness.frame(build);
    data = &s.harness.frame(build);
    check(vertexCount(*data, track) == 0u && vertexCount(*data, thumb) == 0u, "hidden");
    s.wheel(child.x + 20.0f, child.y + 20.0f, -2.0f, build);
    check(scroll > 0.0f, "the wheel still scrolls");
}

} // namespace

int main()
{
    testChildInCell();
    testChildInNestedAndProperty();
    testChildOptions();
    testSavedSize();
    testFlatNavigation();
    testColumnWidths();
    testGroupedHeaders();
    testAngledHeaders();
    testVariableList();
    testScrollbars();
    if (gFailures) printf("%d failures\n", gFailures);
    else printf("ok\n");
    return gFailures ? 1 : 0;
}
