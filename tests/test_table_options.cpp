// Per column table flags, the no padding and body context menu options, and tables inside
// cells, driven with pointer events and checked on what is drawn.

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
    return fabsf(a - b) < 0.01f;
}

using Flags = ig::TableColumnFlags;

const ig::Rect kWindow(0.0f, 0.0f, 700.0f, 500.0f);

// Where a text was drawn and what cuts it. Returns false when it was not drawn.
bool findText(const ig::DrawData& data, const char* text, ig::Vec2& position, ig::Rect& clip)
{
    const size_t size = strlen(text);
    for (size_t i = 0; i < data.commands.size(); ++i)
    {
        if (data.commands[i].type != ig::DrawCommandType::Text) continue;
        const ig::TextCommand& command = data.commands[i].payload.text;
        if (command.textSize != size || memcmp(data.textBytes.data() + command.textOffset, text, size) != 0)
            continue;
        position = command.position;
        clip = command.clip;
        return true;
    }
    return false;
}

struct Scene
{
    ig::TestBackend backend;
    ig::Context context;
    ig::Harness harness;
    ig::TableStyle style;
    unsigned flags[3] = {0u, 0u, 0u};
    float weights[3] = {1.0f, 1.0f, 1.0f};
    bool visible[3] = {true, true, true};
    bool useVisible = false;
    bool ownVisibility = false;
    bool sortable = false;
    bool indents = false;
    bool open = false;
    int sortColumn = -1;
    bool ascending = true;
    int changes = 0;
    int hovered = -2;
    ig::Rect headers[3];
    ig::Rect cells[3][3];
    bool submitted[3] = {false, false, false};
    const ig::DrawData* data = nullptr;

    Scene()
            : backend(),
              context(backend),
              harness(context)
    {
    }

    void build(ig::Context& c)
    {
        if (!c.beginWindow("window", kWindow)) return;
        style.columnFlags = ig::Span<const unsigned>(flags, 3);
        open = useVisible ? c.beginTable("t", ig::Span<const float>(weights, 3),
                                    ig::Span<const bool>(visible, 3), style, 300.0f)
                          : c.beginTable("t", ig::Span<float>(weights, 3), style, 300.0f);
        if (open)
        {
            if (ownVisibility)
                check(c.tableColumnVisibility(ig::Span<bool>(visible, 3)), "visibility applied");
            static const char* const names[3] = {"H0", "H1", "H2"};
            for (int i = 0; i < 3; ++i)
            {
                submitted[i] = false;
                if (!c.tableNextColumn()) continue;
                submitted[i] = true;
                const int model = c.tableColumnIndex();
                if (sortable)
                {
                    if (c.tableHeader(names[model], sortColumn, ascending)) ++changes;
                }
                else
                    c.tableHeader(names[model]);
                headers[model] = c.itemRect();
            }
            for (int row = 0; row < 3; ++row)
            {
                for (int i = 0; i < 3; ++i)
                {
                    if (!c.tableNextColumn()) continue;
                    const int model = c.tableColumnIndex();
                    if (indents && row == 0 && i == 0) c.indent(20.0f);
                    if (indents && row == 2 && i == 0) c.unindent(20.0f);
                    char text[8];
                    snprintf(text, sizeof(text), "c%d%d", row, model);
                    c.label(text);
                    cells[row][model] = c.itemRect();
                }
            }
            hovered = c.tableHoveredColumn();
            c.endTable();
        }
        c.endWindow();
    }

    void frame()
    {
        data = &harness.frame([this](ig::Context& c) { build(c); });
    }

    void frames(int count = 3)
    {
        for (int i = 0; i < count; ++i) frame();
    }

    void click(float x, float y)
    {
        data = &harness.click(x, y, [this](ig::Context& c) { build(c); });
    }

    void drag(float fromX, float fromY, float toX)
    {
        harness.drag(fromX, fromY, toX, fromY, [this](ig::Context& c) { build(c); }, 4);
        frames(2);
    }

    void move(float x, float y)
    {
        harness.queue(ig::Event::pointerMove(x, y));
        frames(2);
    }

    float textX(const char* text)
    {
        ig::Vec2 position(-1.0f, -1.0f);
        ig::Rect clip;
        check(findText(*data, text, position, clip), text);
        return position.x;
    }
};

void testNoResize()
{
    for (int flagged = -1; flagged < 3; ++flagged)
    {
        for (int grip = 0; grip < 2; ++grip)
        {
            Scene s;
            if (flagged >= 0) s.flags[flagged] = Flags::NoResize;
            s.frames();
            const ig::Rect h = s.headers[grip];
            s.drag(h.right(), h.y + h.height * 0.5f, h.right() + 25.0f);
            const bool moved = s.weights[grip] != 1.0f;
            const bool expected = flagged != grip && flagged != grip + 1;
            check(moved == expected, "NoResize: the grip moves only when both sides may change");
        }
    }
    // Fit to content sizes each column on its own: only the flag of the dragged one counts.
    Scene s;
    s.style.sizingFixedFit = true;
    s.flags[1] = Flags::NoResize;
    s.frames();
    const float before = s.headers[0].width;
    s.drag(s.headers[0].right(), s.headers[0].y + 4.0f, s.headers[0].right() + 25.0f);
    check(s.headers[0].width > before + 20.0f, "NoResize neighbour does not lock a fit column");
}

void testNoReorder()
{
    for (int flagged = -1; flagged < 3; ++flagged)
    {
        Scene s;
        s.style.reorderable = true;
        if (flagged >= 0) s.flags[flagged] = Flags::NoReorder;
        s.frames();
        const ig::Rect from = s.headers[0];
        const ig::Rect to = s.headers[2];
        s.drag(from.x + 10.0f, from.y + 5.0f, to.x + 30.0f);
        const bool moved = s.headers[0].x > from.x + 1.0f;
        check(moved == (flagged < 0), "NoReorder: not dragged and not crossed");
    }
}

void testNoHide()
{
    Scene s;
    s.useVisible = true;
    s.visible[0] = false;
    s.visible[1] = false;
    s.flags[1] = Flags::NoHide;
    s.frames();
    check(!s.submitted[0] && s.submitted[1] && s.submitted[2], "NoHide stays visible");
    s.visible[2] = false;
    s.frames();
    check(s.open && s.submitted[1] && near(s.headers[1].width, 300.0f), "only the NoHide column is left");
    s.flags[1] = Flags::None;
    s.frames();
    check(!s.open, "all hidden: no table");
}

void testSort()
{
    Scene s;
    s.sortable = true;
    s.flags[0] = Flags::NoSort;
    s.flags[1] = Flags::PreferSortDescending;
    s.frames();
    s.click(s.headers[0].x + 10.0f, s.headers[0].y + 5.0f);
    check(s.sortColumn == -1 && s.changes == 0, "NoSort does not sort");
    s.click(s.headers[1].x + 10.0f, s.headers[1].y + 5.0f);
    check(s.sortColumn == 1 && !s.ascending, "first click sorts descending");
    s.frames(1);
    s.click(s.headers[1].x + 10.0f, s.headers[1].y + 5.0f);
    check(s.sortColumn == 1 && s.ascending, "second click toggles");
    s.click(s.headers[2].x + 10.0f, s.headers[2].y + 5.0f);
    check(s.sortColumn == 2 && s.ascending, "other columns start ascending");

    Scene d;
    d.sortable = true;
    d.flags[2] = Flags::DefaultSort | Flags::PreferSortDescending;
    d.frames();
    check(d.sortColumn == 2 && !d.ascending && d.changes == 1, "default sort, reported once");
    d.click(d.headers[0].x + 10.0f, d.headers[0].y + 5.0f);
    d.frames();
    check(d.sortColumn == 0 && d.changes == 2, "the default does not come back");
}

void testNoClip()
{
    Scene s;
    s.style.scrollX = true;
    s.style.innerWidth = 600.0f;
    s.style.freezeCols = 1;
    s.frames();
    ig::Vec2 position;
    ig::Rect clip;
    check(findText(*s.data, "c01", position, clip), "cell drawn");
    const float tableLeft = s.headers[0].x;
    check(near(clip.x, tableLeft + 200.0f), "cut at the frozen column");
    s.flags[1] = Flags::NoClip;
    s.frames();
    findText(*s.data, "c01", position, clip);
    check(near(clip.x, tableLeft), "NoClip is not cut there");
}

void testIndent()
{
    Scene s;
    s.indents = true;
    s.frames();
    check(near(s.cells[1][0].x, s.headers[0].x), "no flag: a new cell has no indent");
    s.flags[0] = Flags::IndentEnable;
    s.frames();
    check(near(s.cells[0][0].x, s.headers[0].x + 20.0f), "indented cell");
    check(near(s.cells[0][1].x, s.headers[1].x), "the other column is not indented");
    check(near(s.cells[1][0].x, s.headers[0].x + 20.0f), "carried to the next row");
    check(near(s.cells[2][0].x, s.headers[0].x), "unindent takes it back");
}

void testDefaultHide()
{
    Scene s;
    s.ownVisibility = true;
    s.flags[1] = Flags::DefaultHide;
    s.flags[2] = Flags::DefaultHide | Flags::NoHide;
    s.frame();
    check(!s.visible[1] && s.visible[2], "written on the first frame");
    check(s.submitted[0] && !s.submitted[1] && s.submitted[2], "applied on the first frame");
    s.visible[1] = true;
    s.frames();
    check(s.visible[1] && s.submitted[1], "the application can show it again");
}

void testNoPadding()
{
    Scene s;
    s.frames();
    const float padding = s.context.theme().windowPadding;
    check(near(s.textX("H0"), s.headers[0].x + padding * 0.5f), "header padding");
    s.style.noPadding = true;
    s.frames();
    check(near(s.textX("H0"), s.headers[0].x), "no header padding");

    Scene f;
    f.style.sizingFixedFit = true;
    f.frames();
    const float padded = f.headers[0].width;
    // A fit column never shrinks, so the two are compared from the start.
    Scene g;
    g.style.sizingFixedFit = true;
    g.style.noPadding = true;
    g.frames();
    check(near(g.headers[0].width, padded - padding * 2.0f), "no margin in a fit column");
}

void testContextMenuInBody()
{
    Scene s;
    s.frames();
    const float x = s.headers[1].x + 30.0f;
    const float y = s.cells[1][1].y + 3.0f;
    s.move(x, y);
    check(s.hovered == -1, "off: the body reports no column");
    s.style.contextMenuInBody = true;
    s.frames();
    check(s.hovered == 1, "the column under the pointer, in the body");
    s.move(s.headers[2].x + 10.0f, s.headers[2].y + 3.0f);
    check(s.hovered == 2, "the header still answers");
    s.move(x, s.cells[2][1].y + 80.0f);
    check(s.hovered == -1, "below the table");
    s.move(s.headers[2].right() + 20.0f, y);
    check(s.hovered == -1, "beside the table");
}

// An outer table "outer" with a table "inner" in row 1, column 1.
struct Nest
{
    ig::TestBackend backend;
    ig::Context context;
    ig::Harness harness;
    ig::TableStyle outerStyle;
    ig::TableStyle innerStyle;
    float outerWeights[3] = {1.0f, 1.0f, 1.0f};
    float innerWeights[2] = {1.0f, 1.0f};
    float outerWidth = 300.0f;
    bool opened = false;
    int columnAfter = -1;
    int hovered = -2;
    int innerHovered = -2;
    ig::Rect cells[4][3];
    ig::Rect inner[4][2];
    ig::Rect after;
    const ig::DrawData* data = nullptr;

    Nest()
            : backend(),
              context(backend),
              harness(context)
    {
    }

    void buildInner(ig::Context& c)
    {
        opened = c.beginTable("inner", ig::Span<float>(innerWeights, 2), innerStyle);
        if (!opened) return;
        static const char* const names[2] = {"IA", "IB"};
        for (int i = 0; i < 2; ++i)
        {
            if (!c.tableNextColumn()) continue;
            const int model = c.tableColumnIndex();
            c.tableHeader(names[model]);
            inner[0][model] = c.itemRect();
        }
        for (int row = 1; row < 4; ++row)
        {
            for (int i = 0; i < 2; ++i)
            {
                if (!c.tableNextColumn()) continue;
                const int model = c.tableColumnIndex();
                char text[8];
                snprintf(text, sizeof(text), "i%d%d", row, model);
                c.label(text);
                inner[row][model] = c.itemRect();
            }
        }
        innerHovered = c.tableHoveredColumn();
        c.endTable();
    }

    void build(ig::Context& c)
    {
        if (!c.beginWindow("window", kWindow)) return;
        if (c.beginTable("outer", ig::Span<float>(outerWeights, 3), outerStyle, outerWidth))
        {
            for (int row = 0; row < 4; ++row)
            {
                for (int i = 0; i < 3; ++i)
                {
                    if (!c.tableNextColumn()) continue;
                    if (row == 1 && i == 1)
                    {
                        buildInner(c);
                        columnAfter = c.tableColumnIndex();
                        continue;
                    }
                    char text[8];
                    snprintf(text, sizeof(text), "o%d%d", row, i);
                    c.label(text);
                    cells[row][i] = c.itemRect();
                }
            }
            hovered = c.tableHoveredColumn();
            c.endTable();
        }
        c.label("after");
        after = c.itemRect();
        c.endWindow();
    }

    void frame()
    {
        data = &harness.frame([this](ig::Context& c) { build(c); });
    }

    void frames(int count = 3)
    {
        for (int i = 0; i < count; ++i) frame();
    }

    void move(float x, float y)
    {
        harness.queue(ig::Event::pointerMove(x, y));
        frames(2);
    }

    void wheel(float x, float y)
    {
        ig::Event event;
        event.type = ig::EventType::PointerWheel;
        event.wheelX = x;
        event.wheelY = y;
        harness.queue(event);
        frames(3);
    }

    ig::Rect textClip(const char* text)
    {
        ig::Vec2 position;
        ig::Rect clip;
        check(findText(*data, text, position, clip), text);
        return clip;
    }

    // Whether a border vertex lies on the vertical line at x, between two heights.
    bool lineAt(float x, float from, float to) const
    {
        const ig::Color border = context.theme().borderColor;
        for (size_t i = 0; i < data->vertices.size(); ++i)
        {
            const ig::DrawVertex& v = data->vertices[i];
            if (v.color.r == border.r && v.color.g == border.g && v.color.b == border.b &&
                    fabsf(v.position.x - x) <= 1.0f && v.position.y > from && v.position.y <= to)
                return true;
        }
        return false;
    }
};

void testNestedLayout()
{
    Nest s;
    s.frames();
    check(s.opened, "a table opens inside a cell");
    check(near(s.inner[0][0].x, s.cells[0][1].x), "the inner table starts where the cell does");
    check(near(s.inner[0][1].x + s.inner[0][1].width, s.cells[0][2].x),
            "and is as wide as the column");
    check(s.inner[0][0].y > s.cells[0][1].y, "below the first row");
    check(s.columnAfter == 1, "the outer column is back after the inner table");
    check(s.cells[2][0].y >= s.inner[3][0].y + s.inner[3][0].height, "the outer row grows");
    check(near(s.cells[1][2].x, s.cells[0][2].x), "the next cell of the row is in place");
    check(near(s.cells[1][2].y, s.cells[1][0].y), "and at the top of the row");
    check(s.after.y >= s.cells[3][0].y + s.cells[3][0].height, "layout goes on below");
}

void testNestedBorders()
{
    Nest s;
    s.outerStyle.borders = true;
    s.frames();
    const float x = s.cells[0][2].x;
    check(s.lineAt(x, s.cells[2][0].y - 12.0f, s.cells[2][0].y),
            "the column line reaches the bottom of a tall row");
}

void testNestedState()
{
    Nest s;
    s.outerStyle.contextMenuInBody = true;
    s.innerStyle.contextMenuInBody = true;
    s.innerStyle.reorderable = true;
    s.outerStyle.reorderable = true;
    s.frames();
    s.move(s.inner[2][1].x + 5.0f, s.inner[2][1].y + 3.0f);
    check(s.innerHovered == 1, "the inner table answers for its body");
    check(s.hovered == -1, "and the outer one stays quiet there");
    s.move(s.cells[2][2].x + 5.0f, s.cells[2][2].y + 3.0f);
    check(s.hovered == 2 && s.innerHovered == -1, "outside it the outer one answers");

    const ig::Rect from = s.inner[0][0];
    const ig::Rect to = s.inner[0][1];
    const float outerX = s.cells[0][0].x;
    s.harness.drag(from.x + 5.0f, from.y + 5.0f, to.x + to.width - 8.0f, to.y + 5.0f,
            [&s](ig::Context& c) { s.build(c); }, 4);
    s.frames();
    check(s.inner[0][0].x > s.inner[0][1].x, "the inner columns change places");
    check(near(s.cells[0][0].x, outerX), "the outer ones do not");
}

// Tables inside tables up to the limit.
int gDeepest = 0;

void deepTable(ig::Context& c, int level)
{
    if (!c.beginTable("t", 1)) return;
    if (level > gDeepest) gDeepest = level;
    check(c.tableNextColumn(), "cell");
    deepTable(c, level + 1);
    check(c.tableColumnIndex() == 0, "the table is the current one again");
    c.label("x");
    c.endTable();
}

void testNestedLimit()
{
    ig::TestBackend backend;
    ig::Context context(backend);
    ig::Harness harness(context);
    ig::Rect after;
    for (int i = 0; i < 3; ++i)
    {
        gDeepest = 0;
        harness.frame(
                [&after](ig::Context& c)
                {
                    if (!c.beginWindow("window", kWindow)) return;
                    deepTable(c, 1);
                    c.label("after");
                    after = c.itemRect();
                    c.endWindow();
                });
    }
    check(gDeepest == ig::Context::kMaxTableDepth, "one table too many is refused");
    check(after.y > 0.0f && near(after.x, context.theme().windowPadding), "the layout survives");
}

void testNestedScrolled()
{
    Nest s;
    s.outerStyle.scrollY = true;
    s.outerStyle.freezeRows = 1;
    s.outerStyle.height = 90.0f;
    s.frames();
    const float top = s.cells[0][0].y + s.cells[0][0].height;
    const float bottom = s.cells[0][0].y + 90.0f;
    ig::Rect clip = s.textClip("IA");
    check(clip.y >= top - 3.0f && clip.y + clip.height <= bottom + 3.0f,
            "a scrolled outer table cuts the inner one");
    const float y = s.inner[0][0].y;
    s.move(s.cells[1][0].x + 5.0f, s.cells[1][0].y + 3.0f);
    s.wheel(0.0f, -1.0f);
    check(s.inner[0][0].y < y, "the inner table scrolls with the rows");
    clip = s.textClip("i20");
    check(clip.y >= top - 3.0f && clip.y + clip.height <= bottom + 3.0f, "still cut after scrolling");
}

void testNestedFrozenColumns()
{
    Nest s;
    s.outerStyle.scrollX = true;
    s.outerStyle.innerWidth = 600.0f;
    s.outerStyle.freezeCols = 1;
    s.frames();
    const float x = s.inner[0][0].x;
    const float pin = s.cells[0][0].x + 200.0f;
    s.move(s.cells[0][0].x + 5.0f, s.cells[0][0].y + 3.0f);
    s.wheel(-1.0f, 0.0f);
    if (near(s.inner[0][0].x, x)) s.wheel(1.0f, 0.0f);
    check(s.inner[0][0].x < x, "the inner table scrolls with its column");
    check(s.textClip("IA").x >= pin - 0.5f, "and goes under the frozen column");
    check(near(s.cells[0][0].x + 200.0f, pin), "which stays");
}

void testNestedInnerFrozen()
{
    Nest s;
    s.innerStyle.scrollX = true;
    s.innerStyle.innerWidth = 300.0f;
    s.innerStyle.freezeCols = 1;
    s.outerStyle.scrollX = true;
    s.outerStyle.innerWidth = 600.0f;
    s.frames();
    const float outerX = s.cells[0][0].x;
    const float innerX = s.inner[0][1].x;
    // The outer table shows 300 of its 600, so the pointer stays on the first inner column.
    s.move(s.inner[1][0].x + 5.0f, s.inner[1][0].y + 3.0f);
    s.wheel(-1.0f, 0.0f);
    if (near(s.inner[0][1].x, innerX) && near(s.cells[0][0].x, outerX)) s.wheel(1.0f, 0.0f);
    check(s.inner[0][1].x < innerX, "the inner table takes the horizontal wheel");
    check(near(s.cells[0][0].x, outerX), "the outer one does not move with it");
}

void testNestedInnerScroll()
{
    Nest s;
    s.outerStyle.scrollY = true;
    s.outerStyle.height = 120.0f;
    s.innerStyle.scrollY = true;
    s.innerStyle.freezeRows = 1;
    s.innerStyle.height = 60.0f;
    s.frames();
    const float outerY = s.cells[0][0].y;
    const float innerY = s.inner[1][0].y;
    s.move(s.inner[1][0].x + 5.0f, s.inner[1][0].y + 3.0f);
    s.wheel(0.0f, -1.0f);
    check(s.inner[1][0].y < innerY, "the inner table takes the wheel");
    check(near(s.cells[0][0].y, outerY), "the outer one stays");
}

// The band behind every other row covers a tall one, from the second frame on.
void testTallRowBand()
{
    ig::TestBackend backend;
    ig::Context context(backend);
    ig::Harness harness(context);
    ig::TableStyle style;
    style.alternateRows = true;
    ig::Rect tall;
    const ig::DrawData* last = nullptr;
    for (int f = 0; f < 3; ++f)
        last = &harness.frame(
                [&](ig::Context& c)
                {
                    if (c.beginWindow("w", kWindow))
                    {
                        if (c.beginTable("t", 1, style, 300.0f))
                        {
                            for (int row = 0; row < 3; ++row)
                            {
                                c.tableNextColumn();
                                c.dummy(50.0f, row == 1 ? 120.0f : 10.0f);
                                if (row == 1) tall = c.itemRect();
                            }
                            c.endTable();
                        }
                        c.endWindow();
                    }
                });
    const ig::DrawData& data = *last;
    bool covered = false;
    for (size_t i = 0; i + 3u < data.vertices.size(); ++i)
        if (data.vertices[i].color.a == 14u && data.vertices[i].position.y <= tall.y + 0.01f &&
                data.vertices[i + 2u].color.a == 14u &&
                data.vertices[i + 2u].position.y >= tall.y + 119.0f)
            covered = true;
    check(tall.height > 119.0f, "the row is tall");
    check(covered, "the band covers a tall row");
}

} // namespace

int main()
{
    testTallRowBand();
    testNoResize();
    testNoReorder();
    testNoHide();
    testSort();
    testNoClip();
    testIndent();
    testDefaultHide();
    testNoPadding();
    testContextMenuInBody();
    testNestedLayout();
    testNestedBorders();
    testNestedState();
    testNestedLimit();
    testNestedScrolled();
    testNestedFrozenColumns();
    testNestedInnerFrozen();
    testNestedInnerScroll();
    printf("table options: %d failures\n", gFailures);
    return gFailures == 0 ? 0 : 1;
}
