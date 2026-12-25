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

} // namespace

int main()
{
    testNoResize();
    testNoReorder();
    testNoHide();
    testSort();
    testNoClip();
    testIndent();
    testDefaultHide();
    testNoPadding();
    testContextMenuInBody();
    printf("table options: %d failures\n", gFailures);
    return gFailures == 0 ? 0 : 1;
}
