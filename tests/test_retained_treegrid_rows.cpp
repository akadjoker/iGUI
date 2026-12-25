#include "RasterScreen.hpp"
#include "RetainedHarness.hpp"

#include <igui/Syntax.hpp>
#include <igui/widgets/BasicWidgets.hpp>
#include <igui/widgets/DataWidgets.hpp>
#include <igui/widgets/LayoutWidgets.hpp>

using namespace rh;

namespace
{

const float kWindowW = 640.0f;
const float kWindowH = 320.0f;
const float kHeaderH = 28.0f;
const float kRowH = 24.0f;

using Kind = TreeGrid::ValueKind;
using Token = ig::syntax::SyntaxHighlighter::TokenType;

struct Fixture
{
    Screen screen;
    TreeGrid* grid = nullptr;
    Rect rect;

    explicit Fixture(int rowsWanted = 0) : screen(kWindowW, kWindowH)
    {
        BoxLayout* box = screen.h.root()->createChild<BoxLayout>(LayoutDir::Vertical);
        box->setPadding(0.0f);
        grid = box->createChild<TreeGrid>();
        grid->setStretch(1.0f);
        grid->setZebraStripes(false);
        grid->addColumn("Field", 200.0f);
        grid->addColumn("Value", 200.0f);
        grid->addColumn("Type", 120.0f);
        for (int i = 0; i < rowsWanted; ++i) grid->addRoot({ "row", "1", "int32" });
    }
    void layout()
    {
        grid->rebuild();
        screen.h.relayout();
        rect = grid->absoluteRect();
    }
    float rowY(int row) const
    {
        return rect.y + kHeaderH + static_cast<float>(row) * kRowH + kRowH * 0.5f;
    }
    void clickArrow(int row, int depth = 0)
    {
        screen.h.click(rect.x + static_cast<float>(depth) * 16.0f + 6.0f, rowY(row));
    }
};

uint32_t pixel(const Shot& s, int x, int y)
{
    return s.px[static_cast<size_t>(y) * static_cast<size_t>(s.w) + static_cast<size_t>(x)];
}

bool sameColor(uint32_t p, const Color& c, int tol = 2)
{
    const int r = static_cast<int>((p >> 16) & 0xff), g = static_cast<int>((p >> 8) & 0xff), b = static_cast<int>(p & 0xff);
    return abs(r - c.r) <= tol && abs(g - c.g) <= tol && abs(b - c.b) <= tol;
}

int countColor(const Shot& s, int x0, int y0, int x1, int y1, const Color& c, int tol = 2)
{
    int n = 0;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
            if (sameColor(pixel(s, x, y), c, tol)) ++n;
    return n;
}

Color over(const Color& top, const Color& under)
{
    const float a = static_cast<float>(top.a) / 255.0f;
    return Color(static_cast<uint8_t>(top.r * a + under.r * (1.0f - a) + 0.5f), static_cast<uint8_t>(top.g * a + under.g * (1.0f - a) + 0.5f),
            static_cast<uint8_t>(top.b * a + under.b * (1.0f - a) + 0.5f), 255);
}

void testLazyChildren()
{
    printf("a lazy node makes its children the first time it is expanded, and again after clearChildren(true)\n");
    Fixture f;
    int calls = 0;
    f.grid->setChildProvider([&](TreeGrid::Node* n)
            {
                ++calls;
                for (int i = 0; i < 3; ++i) n->addChild({ "child", "2", "int32" });
            });
    TreeGrid::Node* root = f.grid->addRoot({ "msg", "", "Pose" });
    root->lazyChildren = true;
    root->expanded = false;
    f.layout();
    check(f.grid->visibleRowCount() == 1 && calls == 0, "a closed lazy node has no children yet");

    f.clickArrow(0);
    check(calls == 1 && f.grid->visibleRowCount() == 4, "the arrow of a lazy node makes its children");
    f.clickArrow(0);
    check(f.grid->visibleRowCount() == 1, "the arrow closes it");
    f.clickArrow(0);
    check(calls == 1 && f.grid->visibleRowCount() == 4, "opening it again does not make them again");

    f.screen.h.click(f.rect.x + 60.0f, f.rowY(2));
    check(f.grid->selectedNode() == root->children[1], "a click selects a child");
    root->clearChildren(true);
    f.screen.h.frames(1);
    check(f.grid->selectedNode() == nullptr, "a selected child that is deleted is no longer selected");
    check(f.grid->visibleRowCount() == 1 && !root->expanded && root->lazyChildren, "clearChildren(true) closes the node, lazy again");

    f.screen.h.click(f.rect.x + 60.0f, f.rowY(0));
    f.screen.h.key(Key::Right);
    check(calls == 2 && f.grid->visibleRowCount() == 4, "the Right key expands a lazy node and makes its children again");

    TreeGrid::Node* empty = f.grid->addRoot({ "empty", "", "" });
    empty->lazyChildren = true;
    empty->expanded = false;
    f.grid->setChildProvider(nullptr);
    f.layout();
    f.clickArrow(4);
    check(!empty->lazyChildren && empty->children.empty() && f.grid->visibleRowCount() == 5, "without a provider a lazy node opens empty");
}

void testRowsInSightOnly()
{
    printf("a grid of 100000 rows paints the same as one of 50: only the rows in sight\n");
    auto vertices = [](int rows, bool scrollToEnd)
    {
        Fixture f;
        TreeGrid::Node* root = f.grid->addRoot({ "data", "", "uint8[]" });
        root->lazyChildren = true;
        root->expanded = false;
        f.grid->setChildProvider([rows](TreeGrid::Node* n)
                {
                    for (int i = 0; i < rows; ++i) n->addChild({ "[i]", "7", "uint8" });
                });
        f.layout();
        f.clickArrow(0);
        TreeGrid::Node* last = root->children.back();
        if (scrollToEnd) f.grid->scrollTo(last);
        f.screen.h.frames(2);
        Rect r;
        const bool shown = f.grid->rowRect(last, r);
        const bool inSight = shown && r.y >= f.rect.y + kHeaderH && r.y + r.h <= f.rect.y + f.rect.h + 0.5f;
        if (scrollToEnd) check(inSight, "scrollTo brings the last of 100000 rows into sight");
        check(f.grid->visibleRowCount() == rows + 1, "every row is in the list");
        return static_cast<int>(GetDrawList().vertices().size());
    };
    const int small = vertices(50, false);
    const int big = vertices(100000, false);
    const int bigEnd = vertices(100000, true);
    check(small == big, "100000 rows cost the vertices of the 50 first");
    check(bigEnd > 0 && bigEnd <= small + 64, "scrolled to the end it is about the same");
}

void testNodeColours()
{
    printf("group bar, row background, text colour, bold and dim are drawn per node\n");
    Fixture f;
    const Color group(220, 60, 60, 255);
    const Color rowBg(30, 90, 40, 255);
    TreeGrid::Node* pose = f.grid->addRoot({ "pose", "", "Pose" });
    pose->groupColor = group;
    TreeGrid::Node* pos = pose->addChild({ "position", "", "Point" });
    TreeGrid::Node* x = pos->addChild({ "x", "1.5", "float64" });
    TreeGrid::Node* plain = f.grid->addRoot({ "plain", "", "" });
    x->rowColor = rowBg;
    f.layout();
    Shot s = f.screen.take();
    const int bx = static_cast<int>(f.rect.x);
    for (int row = 0; row < 3; ++row)
        check(sameColor(pixel(s, bx + 1, static_cast<int>(f.rowY(row))), group), "the group bar runs down the group's rows");
    check(!sameColor(pixel(s, bx + 1, static_cast<int>(f.rowY(3))), group), "and stops after them");
    check(sameColor(pixel(s, bx + 380, static_cast<int>(f.rowY(2)) - 8), rowBg), "the row background fills the row");
    check(!sameColor(pixel(s, bx + 380, static_cast<int>(f.rowY(1)) - 8), rowBg), "and only that row");

    const Color red(250, 20, 20, 255);
    plain->textColor = red;
    f.screen.h.frames(1);
    s = f.screen.take();
    const int y0 = static_cast<int>(f.rowY(3) - kRowH * 0.5f), y1 = y0 + static_cast<int>(kRowH);
    const int redPx = countColor(s, bx, y0, bx + 200, y1, red, 6);
    check(redPx > 0, "the text of the row takes its colour");

    plain->bold = true;
    f.screen.h.frames(1);
    s = f.screen.take();
    check(countColor(s, bx, y0, bx + 200, y1, red, 6) > redPx, "bold draws more of the text");

    plain->bold = false;
    plain->dimmed = true;
    f.screen.h.frames(1);
    s = f.screen.take();
    check(countColor(s, bx, y0, bx + 200, y1, red, 6) == 0, "dimmed text is not drawn at full colour");
}

void testValueKinds()
{
    printf("the value column is coloured by kind with the code editor's palette, dark and light\n");
    Fixture f;
    f.grid->setValueColumn(1);
    struct Case
    {
        Kind kind;
        Token token;
    };
    const Case cases[] = { { Kind::Integer, Token::Number }, { Kind::Float, Token::Number }, { Kind::String, Token::String },
        { Kind::Bool, Token::Keyword }, { Kind::Enum, Token::Type }, { Kind::Time, Token::Function }, { Kind::Bytes, Token::Comment } };
    for (const Case& c: cases)
    {
        const Color want = ig::syntax::SyntaxHighlighter::paletteColor(c.token, false);
        const Color got = f.grid->kindColor(c.kind);
        check(got.r == want.r && got.g == want.g && got.b == want.b && got.a == want.a, "a kind has its token's dark colour");
    }
    const Color invalid = f.grid->kindColor(Kind::Invalid);
    const Color error = ig::syntax::SyntaxHighlighter::paletteColor(Token::Error, false);
    check(invalid.r == error.r && invalid.a < 255, "an invalid value is the error colour, faded");
    check(f.grid->kindColor(Kind::None).a == 0, "no kind: no colour of its own");

    TreeGrid::Node* n = f.grid->addRoot({ "count", "123456789", "int32" });
    n->valueKind = Kind::String;
    n->textColor = Color(10, 10, 250, 255);
    f.layout();
    Shot s = f.screen.take();
    const int bx = static_cast<int>(f.rect.x);
    const int y0 = static_cast<int>(f.rowY(0) - kRowH * 0.5f), y1 = y0 + static_cast<int>(kRowH);
    const Color str = f.grid->kindColor(Kind::String);
    check(countColor(s, bx + 200, y0, bx + 400, y1, str, 6) > 0, "the value is drawn in its kind's colour");
    check(countColor(s, bx + 200, y0, bx + 400, y1, n->textColor, 6) == 0, "the row's text colour does not change the value's");
    check(countColor(s, bx + 400, y0, bx + 520, y1, n->textColor, 6) > 0, "but it colours the other cells");

    const Color mine(240, 240, 0, 255);
    f.grid->setKindColor(Kind::String, mine);
    check(f.grid->kindColor(Kind::String).b == 0, "setKindColor replaces the editor's colour");
    f.grid->setKindColor(Kind::String, Color(0, 0, 0, 0));
    check(f.grid->kindColor(Kind::String).r == str.r, "alpha 0 goes back to it");

    f.screen.h.app.setThemePreset("light");
    const Color light = ig::syntax::SyntaxHighlighter::paletteColor(Token::String, true);
    const Color got = f.grid->kindColor(Kind::String);
    check(got.r == light.r && got.g == light.g && got.b == light.b, "a light theme takes the light palette");
    f.screen.h.app.setThemePreset("dark");
}

void testPulse()
{
    printf("a pulse lights the row and fades in the time set\n");
    Fixture f;
    TreeGrid::Node* a = f.grid->addRoot({ "speed", "1.0", "float64" });
    f.grid->addRoot({ "other", "2.0", "float64" });
    const Color pc(0, 200, 255, 255);
    f.grid->setPulse(500, pc);
    f.screen.h.io().deltaTime = 0.0f;
    f.layout();
    const int px = static_cast<int>(f.rect.x) + 380, py = static_cast<int>(f.rowY(0)) - 8;
    const uint32_t before = pixel(f.screen.take(), px, py);

    f.grid->pulse(a);
    f.screen.h.frames(1);
    check(f.grid->isPulsing(a), "the row pulses");
    check(sameColor(pixel(f.screen.take(), px, py), pc, 3), "at the start it has the pulse colour");
    check(f.screen.h.app.nextFrameInMs() >= 0 && f.screen.h.app.nextFrameInMs() <= 20, "while it fades it asks for frames");

    f.screen.h.io().deltaTime = 0.25f;
    f.screen.h.frames(1);
    const uint32_t mid = pixel(f.screen.take(), px, py);
    check(mid != before && !sameColor(mid, pc, 3), "half way it is between");

    f.screen.h.frames(2);
    f.screen.h.io().deltaTime = 0.0f;
    f.screen.h.frames(1);
    check(!f.grid->isPulsing(a), "after the time it is over");
    check(pixel(f.screen.take(), px, py) == before, "and the row is as before");

    f.grid->setPulse(0);
    f.grid->pulse(a);
    check(!f.grid->isPulsing(a), "a duration of 0 turns the pulse off");
}

void testFilter()
{
    printf("the filter keeps the matches and the nodes above them, hides the rest and marks the text\n");
    Fixture f;
    TreeGrid::Node* pose = f.grid->addRoot({ "pose", "", "Pose" });
    TreeGrid::Node* orient = pose->addChild({ "orientation", "", "Quaternion" });
    TreeGrid::Node* yaw = orient->addChild({ "Yaw", "0.5", "float64" });
    orient->addChild({ "pitch", "0.1", "float64" });
    TreeGrid::Node* position = pose->addChild({ "position", "", "Point" });
    position->addChild({ "x", "1", "float64" });
    TreeGrid::Node* header = f.grid->addRoot({ "header", "", "Header" });
    header->addChild({ "frame_id", "map", "string" });
    position->expanded = false;
    f.layout();
    const int all = f.grid->visibleRowCount();
    check(all == 7, "seven rows before the filter");

    f.grid->setFilter("yAW");
    f.screen.h.frames(1);
    check(f.grid->filterMatchCount() == 1, "one match, case ignored");
    check(f.grid->visibleRowCount() == 3 && f.grid->visibleNode(2) == yaw, "pose > orientation > yaw, nothing else");

    Shot s = f.screen.take();
    const int bx = static_cast<int>(f.rect.x);
    const int y0 = static_cast<int>(f.rowY(2) - kRowH * 0.5f), y1 = y0 + static_cast<int>(kRowH);
    const Color bg = over(Theme::instance().app.gridFilterMatch, Theme::instance().panelColor);
    check(countColor(s, bx, y0, bx + 200, y1, bg, 3) > 20, "the text found is marked");
    check(countColor(s, bx, y0 - static_cast<int>(kRowH), bx + 200, y0, bg, 3) == 0, "a row without it is not");

    f.grid->setFilter("position");
    f.screen.h.frames(1);
    check(f.grid->visibleRowCount() == 2, "a match without matches under it is shown closed");
    f.clickArrow(1, 1);
    check(f.grid->visibleRowCount() == 3, "opening it shows its children");
    f.clickArrow(0, 0);
    check(f.grid->visibleRowCount() == 1, "an open ancestor can be closed");

    f.grid->setFilter("zzz");
    f.screen.h.frames(1);
    check(f.grid->visibleRowCount() == 0 && f.grid->filterMatchCount() == 0, "no match: no rows");

    f.grid->setFilter("");
    f.screen.h.frames(1);
    check(f.grid->visibleRowCount() == all && pose->expanded && !position->expanded, "no filter: the rows and their expansion as before");

    f.grid->setFilter("frame");
    f.screen.h.frames(1);
    header->children[0]->setCell(0, "child_frame_id");
    yaw->setCell(0, "frame_yaw");
    f.screen.h.frames(1);
    check(f.grid->filterMatchCount() == 2 && f.grid->visibleRowCount() == 5, "a cell changed in place is filtered again");
}

void testContextTooltipDrag()
{
    printf("a right press asks for a menu, a row shows its tooltip and can be dragged out\n");
    Fixture f;
    TreeGrid::Node* a = f.grid->addRoot({ "/imu", "100 Hz", "sensor_msgs/Imu" });
    a->tooltip = "sensor_msgs/msg/Imu";
    a->tag = 42;
    TreeGrid::Node* b = f.grid->addRoot({ "/gps", "10 Hz", "sensor_msgs/NavSatFix" });
    f.layout();

    TreeGrid::Node* menuNode = nullptr;
    int menuCol = -1;
    f.grid->contextRequested.connect([&](TreeGrid::Node* n, int col, float, float)
            {
                menuNode = n;
                menuCol = col;
            });
    f.screen.h.click(f.rect.x + 250.0f, f.rowY(1), 1);
    check(menuNode == b && menuCol == 1 && f.grid->selectedNode() == b, "the right press selects the row and names it and the column");

    f.screen.h.moveTo(f.rect.x + 60.0f, f.rowY(0));
    check(f.grid->tooltip() == "sensor_msgs/msg/Imu", "the row's tooltip");
    f.screen.h.moveTo(f.rect.x + 60.0f, f.rowY(1));
    check(f.grid->tooltip().empty(), "a row without one: none");

    TreeGrid::Node* dragged = nullptr;
    f.grid->setDragPayload([&dragged](TreeGrid::Node* n, DragPayload& p)
            {
                if (n->tag == 0) return false;
                dragged = n;
                p.type = "topic";
                p.data = n->tag;
                return true;
            });
    f.screen.h.moveTo(f.rect.x + 60.0f, f.rowY(1));
    check(!f.grid->isDragSource(), "a row the application refuses is not dragged");
    f.screen.h.moveTo(f.rect.x + 60.0f, f.rowY(0));
    f.screen.h.down();
    f.screen.h.moveTo(f.rect.x + 60.0f, f.rowY(0) + 40.0f);
    f.screen.h.moveTo(f.rect.x + 60.0f, f.rowY(0) + 80.0f);
    const DragPayload* p = f.screen.h.app.dragPayload();
    check(p && p->type == "topic" && dragged == a, "dragging a row carries the application's payload for it");
    f.screen.h.up();
}

void testSelectNode()
{
    printf("selectNode opens the ancestors, scrolls the row into sight and is where the keyboard continues\n");
    Fixture f;
    TreeGrid::Node* a = f.grid->addRoot({ "a", "", "group" });
    TreeGrid::Node* target = nullptr;
    TreeGrid::Node* after = nullptr;
    for (int i = 0; i < 40; ++i)
    {
        TreeGrid::Node* c = a->addChild({ "c", "1", "int32" });
        if (i == 30) target = c;
        if (i == 31) after = c;
    }
    a->expanded = false;
    TreeGrid::Node* b = f.grid->addRoot({ "b", "2", "int32" });
    int signals = 0;
    TreeGrid::Node* last = nullptr;
    f.grid->selectionChanged.connect([&signals, &last](TreeGrid::Node* n)
            {
                ++signals;
                last = n;
            });
    f.layout();
    f.screen.h.click(f.rect.x + 100.0f, f.rowY(1));
    check(f.grid->selectedNode() == b && signals == 1, "a click selects b");
    f.grid->selectNode(target);
    f.screen.h.frames(2);
    check(a->expanded, "the closed parent opens");
    check(f.grid->selectedNode() == target && f.grid->isSelected(target) && f.grid->selectedNodes().size() == 1,
            "the node is the only selected one");
    check(signals == 1, "no signal without notify");
    Rect r;
    const bool shown = f.grid->rowRect(target, r);
    check(shown && r.y >= f.rect.y + kHeaderH && r.y + r.h <= f.rect.y + f.rect.h + 0.5f, "the row is in sight");
    f.screen.h.key(Key::Down);
    check(f.grid->selectedNode() == after && last == after, "Down continues from the node selected by the application");
    f.grid->selectNode(b, true);
    check(f.grid->selectedNode() == b && last == b && signals == 3, "with notify selectionChanged is emitted");
    f.grid->selectNode(nullptr);
    check(f.grid->selectedNode() == nullptr && f.grid->selectedNodes().empty(), "nullptr clears the selection");
}

const char* const kPaths[3] = { "/camera/front/image_raw", "/camera/front_left/image_raw", "/camera/front/camera_info" };

// the pixels of row a and row b of a shot that differ, over their first `width` columns
int rowsDiffering(const Shot& s, int left, int width, int ya, int yb, int high)
{
    int n = 0;
    for (int y = 0; y < high; ++y)
        for (int x = left; x < left + width; ++x)
            if (pixel(s, x, ya + y) != pixel(s, x, yb + y)) ++n;
    return n;
}

// about 110 pixels of room for the text: the least that tells the two cameras apart, cut at the start
const float kGridW = 128.0f;
const float kLabelW = 120.0f;

void testColumnElide()
{
    printf("a narrow column cuts its texts where it is told to\n");
    Screen screen(kGridW, 160.0f);
    TreeGrid* grid = screen.h.root()->createChild<TreeGrid>();
    grid->setZebraStripes(false);
    grid->addColumn("Topic", 60.0f);
    grid->setStretchLastColumn(true);
    for (const char* path : kPaths) grid->addRoot({ path });
    grid->rebuild();
    grid->setRect({ 0.0f, 0.0f, kGridW, 160.0f });
    screen.h.frames(2);
    const int top = static_cast<int>(kHeaderH) + 3, high = static_cast<int>(kRowH) - 6, step = static_cast<int>(kRowH);
    auto different = [&](const Shot& s, int a, int b) { return rowsDiffering(s, 2, int(kGridW) - 10, top + a * step, top + b * step, high) > 0; };

    check(grid->columnElide(0) == ElideMode::End, "the end is the default");
    const Shot end = screen.take();
    check(!different(end, 0, 1) && !different(end, 0, 2), "cut at the end the three look the same");

    grid->setColumnElide(0, ElideMode::Start);
    screen.h.frames(1);
    const Shot start = screen.take();
    check(different(start, 0, 1) && different(start, 0, 2) && different(start, 1, 2), "cut at the start the three are different");

    grid->setColumnElide(0, ElideMode::Middle);
    screen.h.frames(1);
    const Shot middle = screen.take();
    check(different(middle, 0, 2) && different(middle, 1, 2), "cut in the middle the ends are seen");
    check(differing(start, middle, 0, 0, int(kGridW), 160) > 0 && differing(end, middle, 0, 0, int(kGridW), 160) > 0, "a memo of one mode is not used in another");

    grid->setColumnElide(0, ElideMode::End);
    screen.h.frames(1);
    check(differing(end, screen.take(), 0, 0, int(kGridW), 160) == 0, "back to the end it draws what it drew");
    grid->setColumnElide(-1, ElideMode::Start);
    grid->setColumnElide(9, ElideMode::Start);
    check(grid->columnElide(0) == ElideMode::End && grid->columnElide(9) == ElideMode::End, "a column that does not exist is ignored");

    const Color mark = Theme::instance().app.gridFilterMatch;
    auto marked = [&]()
    {
        screen.h.frames(2);
        const Shot s = screen.take();
        return countColor(s, 2, top, int(kGridW) - 2, top + high, over(mark, Theme::instance().panelColor), 3);
    };
    grid->setFilter("camera/");
    const int atEnd = marked();
    grid->setColumnElide(0, ElideMode::Start);
    check(atEnd > 0 && marked() == 0, "a match that was cut away is not marked");
}

void testLabelElideMode()
{
    printf("an eliding label cuts its text where it is told to\n");
    Screen screen(kLabelW, 90.0f);
    Label* labels[3];
    for (int i = 0; i < 3; ++i)
    {
        labels[i] = screen.h.root()->createChild<Label>(kPaths[i]);
        labels[i]->setElide(true);
    }
    auto shot = [&](ElideMode mode)
    {
        for (int i = 0; i < 3; ++i) labels[i]->setElideMode(mode);
        screen.h.frames(1);
        for (int i = 0; i < 3; ++i) labels[i]->setRect({ 0.0f, 30.0f * i, kLabelW, 30.0f });
        screen.h.frames(1);
        return screen.take();
    };
    auto different = [](const Shot& s, int a, int b) { return rowsDiffering(s, 0, int(kLabelW), a * 30, b * 30, 30) > 0; };
    const Shot end = shot(ElideMode::End);
    check(!different(end, 0, 1) && !different(end, 0, 2), "cut at the end the three look the same");
    const Shot start = shot(ElideMode::Start);
    check(different(start, 0, 1) && different(start, 0, 2) && different(start, 1, 2), "cut at the start the three are different");
    const Shot middle = shot(ElideMode::Middle);
    check(different(middle, 0, 2) && different(middle, 1, 2), "cut in the middle the ends are seen");
    check(differing(end, shot(ElideMode::End), 0, 0, int(kLabelW), 90) == 0, "back to the end it draws what it drew");
}

void testFitStart()
{
    printf("the start and the middle are cut at whole characters, within the room\n");
    Harness h;
    ig::retained::DrawList list;
    ig::retained::PaintContext ctx(list);
    ctx.buFont = h.font();
    const String text = "/ação/câmara/é/imagem_ção";
    for (float room = 0.0f; room < 260.0f; room += 3.0f)
    {
        for (ElideMode mode : { ElideMode::Middle, ElideMode::Start })
        {
            const String cut = ctx.fitText(text, room, -1.0f, mode);
            const bool fits = ctx.font.GetTextWidth(cut.c_str()) <= room || cut == String("...");
            bool whole = true;
            for (size_t i = 0; i < cut.size(); ++i)
            {
                // a continuation byte follows a lead byte or another continuation (two bytes at most here)
                const bool inside = (static_cast<unsigned char>(cut[i]) & 0xC0) == 0x80;
                const bool lead = i > 0 && (static_cast<unsigned char>(cut[i - 1]) & 0xE0) == 0xC0;
                if (inside != lead) whole = false;
            }
            if (!fits || !whole) check(false, "a cut text fits and has no broken character");
        }
    }
    check(ctx.fitTextStart(text, 1000.0f) == text, "a text that fits is not cut");
}

} // namespace

int main()
{
    testLazyChildren();
    testRowsInSightOnly();
    testNodeColours();
    testValueKinds();
    testPulse();
    testFilter();
    testContextTooltipDrag();
    testSelectNode();
    testColumnElide();
    testLabelElideMode();
    testFitStart();
    if (failures()) printf("%d failure(s)\n", failures());
    else
        printf("all passed\n");
    return failures() ? 1 : 0;
}
