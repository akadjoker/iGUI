// TreeView and PropertyGrid: the filter, the rename in the row, reveal, the keys of a selection of several rows; the reset button, the
// sections, and rows (or the whole grid) taken out from the callback of a row or while a popup of the grid is open.
#include "RasterScreen.hpp"

#include <igui/widgets/ItemModel.hpp>
#include <igui/widgets/TextInputWidgets.hpp>
#include <igui/widgets/TreePropertyColorWidgets.hpp>
#include <igui/widgets/WidgetSerializer.hpp>

#include <math.h>
#include <stdio.h>

using namespace rh;

namespace
{

void empty(Harness& h)
{
    const ct::Vector<Widget*> all = h.root()->children();
    for (Widget* w: all) h.root()->removeChild(w);
}

struct Tree
{
    Screen s;
    TreeView* t = nullptr;
    TreeNode* scene = nullptr;
    TreeNode* lamp = nullptr;
    TreeNode* mesh = nullptr;
    TreeNode* wheel = nullptr;
    TreeNode* sound = nullptr;
    int renames = 0, sets = 0, selections = 0;
    TreeNode* renamed = nullptr;
    String before;
    // scene { lamp, mesh { wheel } }, sound
    Tree()
            : s(500.0f, 400.0f)
    {
        s.useDynamicPage();
        t = s.h.root()->createChild<TreeView>();
        s.h.frames(2);
        t->setRect({ 20, 10, 300, 240 });
        scene = t->addRoot("Scene");
        lamp = scene->addChild("Lamp");
        mesh = scene->addChild("Car mesh");
        wheel = mesh->addChild("Wheel lamp");
        sound = t->addRoot("Sound");
        t->nodeRenamed.connect(
                [this](TreeNode* n, const String& old)
                {
                    ++renames;
                    renamed = n;
                    before = old;
                });
        t->selectionSetChanged.connect([this] { ++sets; });
        t->selectionChanged.connect([this](TreeNode*) { ++selections; });
        s.h.frames(2);
    }
    size_t count() const
    {
        ct::Vector<TreeNode*> all;
        t->selectedNodes(all);
        return all.size();
    }
    bool shown(TreeNode* n)
    {
        Rect r;
        return t->rowRect(n, r);
    }
    void clickRow(TreeNode* n)
    {
        Rect r;
        if (!t->rowRect(n, r))
        {
            check(false, "the row to click is shown");
            return;
        }
        s.h.click(r.x + 120.0f, r.y + r.h * 0.5f);
    }
};

void testTreeFilter()
{
    printf("-- TreeView: the filter\n");
    Tree x;
    x.t->collapseAll();
    x.s.h.frames(1);
    check(!x.shown(x.lamp) && x.shown(x.sound), "collapseAll closes every node");
    x.t->setFilter("LAMP");
    x.s.h.frames(1);
    check(x.t->filterMatchCount() == 2, "two nodes match, whatever the case");
    check(x.shown(x.scene) && x.shown(x.lamp) && x.shown(x.mesh) && x.shown(x.wheel) && !x.shown(x.sound), "the matches and their parents are shown");
    check(!x.scene->isExpanded() && !x.mesh->isExpanded(), "the nodes keep their own state");
    x.t->setFilter("wheel");
    x.s.h.frames(1);
    check(!x.shown(x.lamp) && x.shown(x.wheel) && x.t->filterMatchCount() == 1, "another text, other rows");
    x.wheel->setText("Tyre");
    x.s.h.frames(1);
    check(x.t->filterMatchCount() == 0 && !x.shown(x.scene), "a text that changes is looked at again");
    x.scene->addChild("Wheel 2");
    x.s.h.frames(1);
    check(x.t->filterMatchCount() == 1, "and so is a node added");
    x.t->setFilter("");
    x.s.h.frames(1);
    check(!x.shown(x.lamp) && x.shown(x.sound), "without the filter the rows are as they were");
    x.t->reveal(x.wheel);
    x.s.h.frames(1);
    check(x.shown(x.wheel) && x.scene->isExpanded() && x.mesh->isExpanded(), "reveal opens the parents");
    x.t->collapseAll();
    x.t->expandAll();
    x.s.h.frames(1);
    check(x.shown(x.wheel), "expandAll opens every node");

    // a long tree: reveal scrolls
    TreeNode* last = nullptr;
    for (int i = 0; i < 60; ++i) last = x.sound->addChild("Clip");
    x.t->reveal(last);
    x.s.h.frames(1);
    Rect r;
    check(x.t->rowRect(last, r) && r.y + r.h <= 250.5f && r.y >= 10.0f, "reveal scrolls the row into sight");
    x.t->setFilter("lamp");
    x.s.h.frames(1);
    check(x.t->rowRect(x.scene, r) && r.y < 40.0f, "a filter that leaves few rows does not leave the view past them");
}

void testRename()
{
    printf("-- TreeView: the rename in the row\n");
    Tree x;
    Harness& h = x.s.h;
    x.t->expandAll();
    x.clickRow(x.lamp);
    h.key(Key::F2);
    check(!x.t->isRenaming(), "off by default");
    x.t->setRenameEnabled(true);
    const Shot plain = x.s.take();
    h.key(Key::F2);
    h.frames(1);
    check(x.t->renamingNode() == x.lamp && h.app.focused() != x.t, "F2 opens the field, with the keys");
    Rect r;
    x.t->rowRect(x.lamp, r);
    const Shot field = x.s.take();
    check(differing(plain, field, static_cast<int>(r.x), static_cast<int>(r.y), static_cast<int>(r.x + r.w), static_cast<int>(r.y + r.h)) > 100, "the field is drawn over the row");
    h.type("Spot");
    h.key(Key::Return);
    h.frames(1);
    check(x.lamp->text() == "Spot" && x.renames == 1 && x.renamed == x.lamp && x.before == "Lamp", "Return takes the name: the signal has the old one");
    check(!x.t->isRenaming() && h.app.focused() == x.t, "the keys go back to the tree");

    h.key(Key::F2);
    h.type("No");
    h.key(Key::Escape);
    check(x.lamp->text() == "Spot" && x.renames == 1 && !x.t->isRenaming(), "Escape leaves the old name");
    h.key(Key::F2);
    h.key(Key::Return);
    check(x.renames == 1, "the same name is no rename");
    h.key(Key::F2);
    h.key(Key::Backspace);
    h.key(Key::Return);
    check(x.lamp->text() == "Spot" && x.renames == 1, "nor is an empty one");

    check(x.t->beginRename(x.lamp), "beginRename from the application");
    h.type("Sun");
    x.clickRow(x.sound);
    check(x.lamp->text() == "Sun" && x.renames == 2 && !x.t->isRenaming(), "a click elsewhere takes the name");
    check(x.t->selectedNode() == x.sound, "and selects what was clicked");

    x.t->beginRename(x.wheel);
    h.type("x");
    x.scene->clear();
    h.frames(2);
    check(!x.t->isRenaming() && x.renames == 2, "a node taken out ends its rename without a signal");
    check(h.app.focused() == x.t, "and the tree has the keys");

    x.t->beginRename(x.sound);
    h.type("Music");
    x.t->nodeRenamed.connect([&](TreeNode*, const String&) { x.t->clear(); });
    h.key(Key::Return);
    h.frames(2);
    check(x.t->roots().empty(), "a handler may take every node out");

    TreeNode* a = x.t->addRoot("a");
    h.frames(1);
    x.t->nodeRenamed.connect([&](TreeNode*, const String&) { empty(h); });
    x.t->beginRename(a);
    h.type("b");
    h.key(Key::Return);
    h.frames(2);
    check(h.root()->children().empty(), "or the tree itself");
}

void testRenameModel()
{
    printf("-- TreeView: a rename with a model\n");
    Screen s(500.0f, 400.0f);
    s.useDynamicPage();
    auto* t = s.h.root()->createChild<TreeView>();
    s.h.frames(2);
    t->setRect({ 20, 10, 300, 240 });
    TreeModel model(1);
    ct::Vector<String> cells;
    cells.push_back("one");
    model.addRoot(cells);
    cells[0] = "two";
    model.addRoot(cells);
    t->setModel(&model);
    s.h.frames(2);
    t->setRenameEnabled(true);
    TreeNode* node = t->roots()[1];
    check(t->beginRename(node), "a node of a model can be renamed");
    s.h.type("three");
    s.h.key(Key::Return);
    s.h.frames(2);
    check(model.data(model.index(1, 0)) == "three" && t->roots()[1]->text() == "three", "the model has the name, and the row shows it");
    t->setModel(nullptr);
}

void testTreeKeys()
{
    printf("-- TreeView: the keys of a selection of several rows\n");
    Tree x;
    Harness& h = x.s.h;
    x.t->expandAll();
    x.clickRow(x.scene);
    h.key(Key::Down, true);
    check(x.t->selectedNode() == x.lamp && x.count() == 1 && x.sets == 0, "with one row at a time Shift is nothing");
    x.t->setMultiSelect(true);
    x.clickRow(x.scene);
    h.key(Key::Down, true);
    h.key(Key::Down, true);
    check(x.t->selectedNode() == x.scene && x.count() == 3 && x.sets == 2, "Shift+Down stretches the rows");
    h.key(Key::Up, true);
    check(x.count() == 2, "Shift+Up takes one back");
    h.key(Key::End, true);
    check(x.count() == 5, "Shift+End goes to the last one");
    const int sets = x.sets;
    h.key(Key::Down);
    check(x.t->selectedNode() == x.lamp && x.count() == 1 && x.sets == sets + 1, "an arrow alone goes back to one row, and says so");
    h.key(Key::A, false, true);
    check(x.count() == 5, "Ctrl+A takes every row");
}

struct Grid
{
    Screen s;
    PropertyGrid* g = nullptr;
    int changes = 0;
    int section = -1, name = -1, mass = -1, on = -1, tint = -1, look = -1, mode = -1, pos = -1, range = -1;
    explicit Grid()
            : s(600.0f, 640.0f)
    {
        s.useDynamicPage();
        g = s.h.root()->createChild<PropertyGrid>();
        s.h.frames(2);
        g->setRect({ 20, 10, 360, 400 });
        g->propertyChanged.connect([this](int) { ++changes; });
        fill();
        s.h.frames(2);
    }
    void fill()
    {
        section = g->addSection("Body");
        name = g->addString("Name", "car");
        mass = g->addFloat("Mass", 1.0f, 0.0f, 10.0f, [this](float) { ran(); });
        on = g->addBool("Active", false, [this](bool) { ran(); });
        look = g->addSection("Look");
        tint = g->addColor("Tint", Color(200, 80, 80, 255), [this](const Color&) { ran(); });
        ct::Vector<String> modes;
        modes.push_back("Matte");
        modes.push_back("Gloss");
        mode = g->addCombo("Finish", modes, 0, [this](int) { ran(); });
        pos = g->addVec3("Position", 1.0f, 2.0f, 3.0f, -100.0f, 100.0f, [this](float, float, float) { ran(); });
        range = g->addRange("Fade", 0.2f, 0.8f, 0.0f, 1.0f, [this](float, float) { ran(); });
    }
    ct::Function<void()> then;
    int calls = 0;
    void ran()
    {
        ++calls;
        if (then) then();
    }
    bool shown(int row)
    {
        Rect r;
        return g->rowRect(row, r);
    }
    // a point of the value side of a row
    void at(int row, float along, float& px, float& py)
    {
        Rect r;
        if (!g->rowRect(row, r)) check(false, "the row is in sight");
        px = r.x + r.w * 0.5f + r.w * 0.5f * along;
        py = r.y + r.h * 0.5f;
    }
    void click(int row, float along = 0.5f)
    {
        float px = 0, py = 0;
        at(row, along, px, py);
        s.h.click(px, py);
    }
    void clickPopup(float along, float down)
    {
        Widget* p = s.h.app.popup();
        if (!p)
        {
            check(false, "a popup is open");
            return;
        }
        const Rect r = p->absoluteRect();
        s.h.click(r.x + r.w * along, r.y + r.h * down);
    }
};

void testGridFilter()
{
    printf("-- PropertyGrid: the filter and the sections\n");
    Grid x;
    int toggles = 0, lastRow = -1;
    bool lastOpen = true;
    x.g->sectionToggled.connect(
            [&](int row, bool open)
            {
                ++toggles;
                lastRow = row;
                lastOpen = open;
            });
    x.click(x.look);
    check(toggles == 1 && lastRow == x.look && !lastOpen && !x.g->sectionExpanded(x.look) && !x.shown(x.tint), "a click closes a section and says so");
    x.g->setFilter("TIN");
    x.s.h.frames(1);
    check(x.shown(x.look) && x.shown(x.tint) && !x.shown(x.mode) && !x.shown(x.section) && !x.shown(x.mass), "the row that matches, under its section");
    x.click(x.look);
    check(toggles == 1 && x.shown(x.tint), "the filter says what is open");
    x.g->setFilter("body");
    x.s.h.frames(1);
    check(x.shown(x.section) && x.shown(x.name) && x.shown(x.mass) && x.shown(x.on) && !x.shown(x.look), "a section that matches shows all of its rows");
    x.g->setFilter("");
    x.s.h.frames(1);
    check(x.shown(x.mass) && !x.shown(x.tint), "without it the sections are as they were");
    check(x.g->revealRow(x.tint) && x.g->sectionExpanded(x.look) && toggles == 1, "revealRow opens the section, without the signal");
    x.g->setRect({ 20, 10, 360, 90 });
    x.s.h.frames(1);
    check(x.g->revealRow(x.range) && x.shown(x.range), "and scrolls");
    x.g->setSectionExpanded(x.look, false);
    x.s.h.frames(1);
    check(x.shown(x.on) || x.shown(x.look), "a section that closes does not leave the view past the rows");

    Grid y;
    y.g->setRect({ 20, 10, 360, 90 });
    y.s.h.frames(1);
    y.click(y.name, -0.6f);
    for (int i = 0; i < 6; ++i) y.s.h.key(Key::Down);
    check(y.g->selectedRow() > y.on && y.shown(y.g->selectedRow()), "the arrows keep the selected row in sight");
}

void testReset()
{
    printf("-- PropertyGrid: the reset button\n");
    Grid x;
    int asked = -1;
    x.g->resetRequested.connect([&](int row) { asked = row; });
    x.g->setRowMarked(x.mass, true);
    x.s.h.frames(1);
    Rect r;
    check(!x.g->resetRect(x.mass, r), "none by default");
    const Shot plain = x.s.take();
    x.g->setResetButtons(true);
    x.s.h.frames(1);
    check(x.g->resetRect(x.mass, r) && !x.g->resetRect(x.on, r), "on the marked rows only");
    x.g->resetRect(x.mass, r);
    const Shot button = x.s.take();
    check(differing(plain, button, static_cast<int>(r.x), static_cast<int>(r.y), static_cast<int>(r.x + r.w), static_cast<int>(r.y + r.h)) > 5, "it is drawn");
    x.s.h.click(r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    check(asked == x.mass && x.changes == 0, "a click asks for the default, and changes nothing by itself");
    asked = -1;
    x.s.h.click(r.x - 20.0f, r.y + r.h * 0.5f);
    check(asked == -1, "a click on the name does not");
}

// Every kind of row whose callback fills the grid again, or takes it out of the tree.
void testCallbacks()
{
    printf("-- PropertyGrid: rows and grids taken out by a callback\n");
    for (int out = 0; out < 2; ++out)
        for (int kind = 0; kind < 6; ++kind)
        {
            Grid x;
            Harness& h = x.s.h;
            x.then = [&]
            {
                x.then = ct::Function<void()>();
                if (out) empty(h);
                else
                {
                    x.g->clearRows();
                    x.fill();
                }
            };
            float px = 0, py = 0;
            if (kind == 0) x.click(x.on);
            else if (kind == 1)
            {
                x.click(x.mode);
                h.frames(1);
                x.clickPopup(0.5f, 0.75f);
            }
            else if (kind == 2)
            {
                x.click(x.tint);
                h.frames(1);
                x.clickPopup(0.3f, 0.3f);
            }
            else if (kind == 3 || kind == 4)
            {
                x.at(kind == 3 ? x.pos : x.range, kind == 3 ? 0.15f : 0.4f, px, py);
                h.moveTo(px, py);
                h.down();
                h.moveTo(px + 12.0f, py);
                h.moveTo(px + 24.0f, py);
                h.up();
            }
            else
            {
                x.at(x.mass, 0.4f, px, py);
                h.moveTo(px, py);
                h.down();
                h.moveTo(px + 20.0f, py);
                h.moveTo(px + 40.0f, py);
                h.up();
            }
            h.frames(3);
            char text[120];
            snprintf(text, sizeof text, "kind %d, %s: the callback ran (%d)", kind, out ? "the grid out" : "the rows again", x.calls);
            check(x.calls >= 1, text);
            snprintf(text, sizeof text, "kind %d, %s: what is left is whole", kind, out ? "the grid out" : "the rows again");
            check(out ? h.root()->children().empty() : x.g->rowCount() == 9 && !x.g->isEditing(), text);
        }

    Grid x;
    x.g->setFilter("mass");
    x.g->clearRows();
    x.s.h.frames(2);
    check(x.g->rowCount() == 0 && x.g->selectedRow() == -1 && x.g->filter() == "mass", "clearRows empties the grid, the filter stays");
    x.fill();
    x.s.h.frames(2);
    check(x.g->rowCount() == 9 && x.shown(x.mass) && !x.shown(x.on), "and holds for the rows added after");
}

// The grid goes while a popup it opened is on the screen.
void testGridKeys()
{
    printf("-- PropertyGrid: every row from the keys\n");
    Grid x;
    Harness& h = x.s.h;
    float mass = 0.0f, px = 0.0f, py = 0.0f, pz = 0.0f;
    int pressed = 0;
    x.g->clearRows();
    x.section = x.g->addSection("Body");
    x.mass = x.g->addFloat("Mass", 1.0f, 0.0f, 10.0f, [&](float v) { mass = v; });
    x.g->addSeparator();
    x.pos = x.g->addVec3("Position", 1.0f, 2.0f, 3.0f, -100.0f, 100.0f, [&](float a, float b, float c) { px = a; py = b; pz = c; });
    ct::Vector<String> modes;
    modes.push_back("Matte");
    modes.push_back("Gloss");
    x.mode = x.g->addCombo("Finish", modes, 0, [&](int) { x.ran(); });
    x.tint = x.g->addColor("Tint", Color(200, 80, 80, 255));
    x.g->addButton("Bake", [&]() { ++pressed; });
    h.frames(2);
    h.app.setFocused(x.g);

    h.key(Key::Home);
    h.key(Key::Left);
    check(!x.g->sectionExpanded(x.section), "Left closes the section");
    h.key(Key::Left);
    h.key(Key::Right);
    check(x.g->sectionExpanded(x.section), "Right opens it");
    h.frames(2);

    h.key(Key::Down);
    h.key(Key::Return);
    h.frames(2);
    check(x.g->isEditing(), "Enter types the number of a float");
    h.key(Key::Backspace);
    h.type("7.5");
    h.key(Key::Return);
    h.frames(2);
    check(mass == 7.5f, "and Enter takes it");
    check(!x.g->isEditing() && h.app.focused() == x.g, "the keys are the grid's again");

    h.key(Key::Down); // over the line
    h.key(Key::Return);
    check(x.g->isEditing(), "Enter types a vector");
    for (int i = 0; i < 4; ++i) h.key(Key::Backspace);
    h.type("4");
    h.key(Key::Tab);
    check(px == 4.0f && x.g->isEditing(), "Tab takes the first and opens the second");
    h.key(Key::Backspace);
    h.type("5");
    h.key(Key::Tab);
    h.key(Key::Backspace);
    h.type("6");
    h.key(Key::Tab);
    check(!x.g->isEditing(),
            "Tab in the last component takes it and, with no editable row after, ends");
    check(px == 4.0f && py == 5.0f && pz == 6.0f, "the three numbers");
    h.app.setFocused(x.g);

    h.key(Key::Down);
    h.key(Key::Return);
    h.frames(1);
    check(h.app.popup() != nullptr, "Enter opens a combo");
    h.key(Key::Down);
    h.key(Key::Return);
    h.frames(2);
    check(!h.app.popup() && x.calls == 1, "chosen with the keys");
    check(h.app.focused() == x.g, "the combo gives the keys back");

    h.key(Key::Down);
    h.key(Key::Return);
    h.frames(1);
    check(h.app.popup() != nullptr, "Enter opens a colour");
    h.key(Key::Escape);
    h.frames(2);
    check(!h.app.popup(), "Escape closes it");

    h.app.setFocused(x.g);
    h.key(Key::End);
    h.key(Key::Return);
    check(pressed == 1, "Enter presses a button");

    // a number far below: Enter brings it into view first
    for (int i = 0; i < 60; ++i) x.g->addInt("n", i, 0, 100, [&](int) { empty(h); });
    h.frames(2);
    h.key(Key::End);
    h.key(Key::Return);
    h.frames(2);
    check(x.g->isEditing(), "a row that was out of view");
    h.key(Key::Backspace);
    h.type("3");
    h.key(Key::Return); // the callback takes the grid away
    h.frames(2);
}

// Tab goes on to the next editable row, through vectors, numbers and text, and back with Shift.
void testTabChain()
{
    printf("-- PropertyGrid: Tab from row to row\n");
    Screen s(600.0f, 640.0f);
    s.useDynamicPage();
    Harness& h = s.h;
    PropertyGrid* g = h.root()->createChild<PropertyGrid>();
    h.frames(2);
    g->setRect({ 20, 10, 360, 400 });
    String a, b, c;
    float f = 0.0f, vx = 0.0f, vy = 0.0f, vz = 0.0f;
    int n = 0;
    const int first = g->addString("A", "a", [&](const String& t) { a = t; });
    g->addBool("Flag", false);
    g->addString("B", "b", [&](const String& t) { b = t; });
    g->addFloat("F", 1.0f, 0.0f, 100.0f, [&](float v) { f = v; });
    g->addSeparator();
    g->addInt("N", 1, 0, 100, [&](int v) { n = v; });
    g->addVec3("V", 1.0f, 2.0f, 3.0f, -100.0f, 100.0f,
            [&](float x, float y, float z)
            {
                vx = x;
                vy = y;
                vz = z;
            });
    const int last = g->addString("C", "c", [&](const String& t) { c = t; });
    g->addButton("Bake", []() {});
    h.frames(2);
    h.app.setFocused(g);
    h.key(Key::Home);
    h.key(Key::Return);
    const auto next = [&](const char* text, bool back = false)
    {
        h.type(text);
        h.key(Key::Tab, back);
        h.frames(2);
    };
    next("x");
    check(a == "x" && g->isEditing() && g->selectedRow() == first + 2,
            "Tab from a text takes it and opens the next, past a check box");
    next("y");
    check(b == "y" && h.app.focused() != g && g->selectedRow() == first + 3,
            "into a number: its field has the keys");
    next("3");
    check(f == 3.0f, "Tab takes a number and goes on to the next number");
    next("4");
    check(n == 4 && g->isEditing(), "from a number into the first component of a vector");
    next("5");
    next("6");
    next("7");
    check(vx == 5.0f && vy == 6.0f && vz == 7.0f && g->isEditing() && g->selectedRow() == last,
            "through the vector and out of it");
    next("z");
    check(c == "z" && !g->isEditing(), "the last editable row takes its value");

    h.app.setFocused(g);
    h.key(Key::End);
    h.key(Key::Up);
    h.key(Key::Return);
    check(g->isEditing() && g->selectedRow() == last, "editing the last row again");
    next("w", true);
    check(c == "w" && g->isEditing(), "Shift+Tab goes back into the vector");
    next("8", true);
    check(vz == 8.0f, "starting at its last component");
    next("9", true);
    next("10", true);
    check(vx == 10.0f && vy == 9.0f, "and through it");
    next("11", true);
    check(n == 11, "back through a number");
    next("12", true);
    check(f == 12.0f && g->isEditing(), "and the other, into the text before it");
    next("q", true);
    next("r", true);
    check(b == "q" && a == "r", "to the first row");

    // a callback that takes the grid away ends the chain
    g->clearRows();
    g->addString("A", "a", [&](const String&) { empty(h); });
    g->addString("B", "b");
    h.frames(2);
    h.app.setFocused(g);
    h.key(Key::Home);
    h.key(Key::Return);
    next("x");
    check(h.root()->children().empty(), "the grid is gone, and nothing of it was touched");
}

// Tab out of the last row of a grid goes to what comes after it, another grid opened at its end.
void testTabAcross()
{
    printf("-- PropertyGrid: Tab out of the grid\n");
    Screen s(600.0f, 640.0f);
    s.useDynamicPage();
    Harness& h = s.h;
    PropertyGrid* one = h.root()->createChild<PropertyGrid>();
    PropertyGrid* two = h.root()->createChild<PropertyGrid>();
    TextInput* after = h.root()->createChild<TextInput>("");
    h.frames(2);
    one->setRect({ 20, 10, 360, 100 });
    two->setRect({ 20, 120, 360, 100 });
    after->setRect({ 20, 240, 200, 24 });
    String name, note;
    float size = 0.0f, px = 0.0f;
    one->addString("Name", "a", [&](const String& t) { name = t; });
    one->addInt("Layer", 0, 0, 100, [&](int v) { size = static_cast<float>(v); });
    two->addVec3("Position", 1.0f, 2.0f, 3.0f, -100.0f, 100.0f,
            [&](float x, float, float) { px = x; });
    two->addString("Note", "n", [&](const String& t) { note = t; });
    h.frames(2);
    h.app.setFocused(one);
    h.key(Key::Home);
    h.key(Key::Return);
    const auto next = [&](const char* text, bool back = false)
    {
        h.type(text);
        h.key(Key::Tab, back);
        h.frames(3);
    };
    next("x");
    next("2");
    check(name == "x" && size == 2.0f && two->isEditing(),
            "Tab from the last number opens the grid after");
    next("5", true);
    check(px == 5.0f && !two->isEditing(), "Shift+Tab goes back to the grid before");
    next("6");
    check(size == 6.0f && two->isEditing(), "its last number was open");
    next("7");
    next("8");
    next("9");
    next("m");
    check(note == "m" && h.app.focused() == after,
            "Tab out of the last grid moves on to the next widget");

    // back into a grid whose last editable row comes after its last number
    two->clearRows();
    one->addString("Tail", "t", [&](const String& t) { note = t; });
    two->addString("Head", "h");
    h.frames(2);
    h.app.setFocused(two);
    h.key(Key::Home);
    h.key(Key::Return);
    h.key(Key::Tab, true);
    h.frames(3);
    check(one->isEditing(), "Shift+Tab opens the last row of the grid before, not its last number");
    next("end");
    check(note == "end", "and what is typed goes to it");
}

// A press in the box of the component being edited places the cursor and selects, without a scrub.
void testVectorBoxPress()
{
    printf("-- PropertyGrid: the mouse in the box of a component\n");
    Screen s(600.0f, 640.0f);
    s.useDynamicPage();
    Harness& h = s.h;
    PropertyGrid* g = h.root()->createChild<PropertyGrid>();
    h.frames(2);
    g->setRect({ 20, 10, 360, 200 });
    float v[3] = {};
    const int row = g->addVec3("V", 1.0f, 2.0f, 3.0f, -1000.0f, 1000.0f,
            [&](float x, float y, float z)
            {
                v[0] = x;
                v[1] = y;
                v[2] = z;
            });
    h.frames(2);
    Rect r;
    check(g->rowRect(row, r), "the row is in sight");
    const float from = r.x + r.w * g->labelRatio() + 4.0f;
    const float width = (r.w * (1.0f - g->labelRatio()) - 8.0f - 4.0f) / 3.0f;
    const float left = from + width + 2.0f, right = left + width - 2.0f, y = r.y + r.h * 0.5f;
    const auto open = [&]()
    {
        h.app.setFocused(g);
        h.click(left + width * 0.5f, y);
        h.frames(40);
    };
    const auto take = [&]()
    {
        h.key(Key::Return);
        h.frames(40);
    };

    open();
    check(g->isEditing(), "a click types the component");
    h.click(left + 4.0f, y);
    h.frames(40);
    check(g->isEditing(), "a press in the box keeps it open");
    h.type("4");
    take();
    check(v[1] == 42.0f, "the cursor went where the press was");

    open();
    h.click(right, y);
    h.frames(40);
    h.type("5");
    take();
    check(v[1] == 425.0f, "at the end of the text");

    open();
    h.moveTo(left + 4.0f, y);
    h.down();
    h.moveTo(right, y);
    h.up();
    check(g->isEditing() && v[1] == 425.0f, "a drag changes no value");
    h.frames(40);
    h.type("8");
    take();
    check(v[1] == 8.0f, "it selected the text");

    open();
    h.type("12");
    h.click(left + 4.0f, y);
    h.click(left + 4.0f, y);
    check(g->isEditing() && v[1] == 8.0f, "a double click takes no value");
    h.type("9");
    take();
    check(v[1] == 9.0f, "a double click selects all of it");

    open();
    h.type("5");
    h.click(left + 4.0f, y, 1);
    h.frames(40);
    check(g->isEditing() && v[1] == 9.0f, "the right button keeps it open");
    h.key(Key::Escape);

    open();
    h.type("77");
    h.click(from + width * 0.5f, y);
    h.frames(2);
    check(v[1] == 77.0f, "a press on another component takes the value, as before");
}

void testStringBoxPress()
{
    printf("-- PropertyGrid: the mouse in the text being edited\n");
    Screen s(600.0f, 640.0f);
    s.useDynamicPage();
    Harness& h = s.h;
    PropertyGrid* g = h.root()->createChild<PropertyGrid>();
    h.frames(2);
    g->setRect({ 20, 10, 360, 200 });
    String value;
    const int row = g->addString("S", "abc", [&](const String& v) { value = v; });
    h.frames(2);
    Rect r;
    check(g->rowRect(row, r), "the row is in sight");
    const float left = r.x + r.w * g->labelRatio() + 4.0f, right = r.x + r.w - 8.0f, y = r.y + r.h * 0.5f;
    const auto open = [&]()
    {
        h.app.setFocused(g);
        h.click(right, y);
        h.frames(40);
    };
    const auto take = [&]()
    {
        h.key(Key::Return);
        h.frames(40);
    };

    open();
    h.click(left + 1.0f, y);
    h.frames(40);
    h.type("4");
    take();
    check(value == String("4abc"), "the cursor went where the press was");

    open();
    h.moveTo(left + 1.0f, y);
    h.down();
    h.moveTo(right, y);
    h.up();
    h.frames(40);
    h.type("8");
    take();
    check(value == String("8"), "a drag selects");

    open();
    h.click(right, y);
    h.frames(40);
    h.click(left + 1.0f, y);
    h.click(left + 1.0f, y);
    h.type("9");
    take();
    check(value == String("9"), "a double click selects all of it");
}

class SaveKeys : public Widget
{
public:
    void onKeyPress(KeyEvent& e) override
    {
        if (!e.ctrl || e.key != Key::S) return;
        e.consumed = true;
        seen = value ? *value : -1.0f;
        ++saves;
    }
    const float* value = nullptr;
    float seen = 0.0f;
    int saves = 0;
};

void testShortcutWhileTyping()
{
    printf("-- PropertyGrid: a shortcut takes the value being typed\n");
    Screen s(600.0f, 640.0f);
    Harness& h = s.h;
    SaveKeys* parent = h.root()->createChild<SaveKeys>();
    parent->setRect({ 0, 0, 600, 640 });
    PropertyGrid* g = parent->createChild<PropertyGrid>();
    h.frames(2);
    g->setRect({ 20, 10, 360, 200 });
    float value = 1.0f;
    int changes = 0;
    parent->value = &value;
    g->addVec2("V", 1.0f, 2.0f, -1000.0f, 1000.0f,
            [&](float x, float)
            {
                value = x;
                ++changes;
            });
    h.frames(2);
    h.app.setFocused(g);
    h.key(Key::Down);
    h.key(Key::Return);
    h.type("42");
    h.key(Key::Z, false, true);
    check(changes == 0, "undo takes nothing");
    h.key(Key::S, false, true);
    check(parent->saves == 1 && parent->seen == 42.0f && changes == 1, "the save sees the typed value, told once");
}

void testCommandWhileTyping()
{
    printf("-- PropertyGrid: a command takes the value being typed, Escape drops it\n");
    Screen s(600.0f, 640.0f);
    Harness& h = s.h;
    PropertyGrid* g = h.root()->createChild<PropertyGrid>();
    h.frames(2);
    g->setRect({ 20, 10, 360, 200 });
    float value = 1.0f;
    g->addFloat("F", 1.0f, -1000.0f, 1000.0f, [&](float v) { value = v; });
    h.frames(2);
    h.app.setFocused(g);
    h.key(Key::Down);
    h.key(Key::Return);
    h.frames(2);
    h.type("42");
    h.key(Key::Escape);
    h.frames(2);
    check(value == 1.0f, "Escape leaves the number as it was");
    h.app.setFocused(g);
    h.key(Key::Return);
    h.frames(2);
    h.type("42");
    h.app.takeTyped();
    check(value == 42.0f, "a command sees the typed number");
}

// Left and Right on the selected range row.
void testRangeKeys()
{
    printf("-- PropertyGrid: a range from the keys\n");
    Grid x;
    Harness& h = x.s.h;
    int told = 0;
    float lo = -1.0f, hi = -1.0f;
    x.g->clearRows();
    const int plain = x.g->addBool("Active", false);
    const int fade = x.g->addRange("Fade", 20.0f, 80.0f, 0.0f, 100.0f, [&](float a, float b) { lo = a, hi = b, ++told; });
    h.frames(2);
    h.app.setFocused(x.g);
    const auto is = [&](float a, float b) { return fabsf(lo - a) < 0.01f && fabsf(hi - b) < 0.01f; };

    h.key(Key::Right);
    check(told == 0 && x.changes == 0, "nothing without a selected row");
    h.key(Key::Home);
    h.key(Key::Right);
    check(x.g->selectedRow() == plain && told == 0 && x.changes == 0, "nothing on another kind of row");
    h.key(Key::Down);
    check(x.g->selectedRow() == fade, "the range row");
    h.key(Key::Right);
    check(is(21, 80) && told == 1 && x.changes == 1, "a hundredth of the range, both signals");
    h.key(Key::Left);
    h.key(Key::Left, true);
    check(is(10, 80) && told == 3 && x.changes == 3, "Shift: ten times");
    h.key(Key::Left, true);
    h.key(Key::Left, true);
    check(is(0, 80) && told == 4 && x.changes == 4, "clamped, and silent when nothing changes");
    h.key(Key::Right, false, true);
    check(is(0, 81) && told == 5, "Ctrl: the other end");

    x.g->setDragStep(fade, 2.5f);
    h.key(Key::Right);
    check(is(2.5f, 81), "the step of the row");
    x.g->setRange(fade, 80.0f, 81.0f);
    h.key(Key::Right, true);
    h.key(Key::Right, true);
    check(is(81, 81), "the ends do not cross");

    // the end taken with the mouse is the one the keys move
    x.g->setDragStep(fade, 0.0f);
    x.g->setRange(fade, 20.0f, 80.0f);
    x.click(fade, 0.5f);
    const float grabbed = hi;
    const int before = told;
    h.key(Key::Left);
    check(is(20, grabbed - 1.0f) && told == before + 1, "the upper end after a press by it");
    h.key(Key::Up);
    h.key(Key::Down);
    h.key(Key::Right);
    check(is(21, grabbed - 1.0f), "reached by the keys: the lower one");

    // no range, no number: nothing
    const int before2 = told;
    const int same = x.g->addRange("Flat", 5.0f, 5.0f, 5.0f, 5.0f, [&](float, float) { ++told; });
    h.frames(2);
    h.key(Key::End);
    check(x.g->selectedRow() == same, "the flat one");
    h.key(Key::Right);
    h.key(Key::Left);
    check(told == before2, "nothing to move");

    // the callback takes the grid away
    const int changes = x.changes;
    x.g->addRange("Gone", 0.2f, 0.8f, 0.0f, 1.0f, [&](float, float) { empty(h); });
    h.frames(2);
    h.key(Key::End);
    h.key(Key::Right);
    h.frames(2);
    check(x.changes == changes, "no propertyChanged from a grid that is gone");
}

void testPopupOutlives()
{
    printf("-- PropertyGrid: a popup and a grid that goes\n");
    for (int combo = 0; combo < 2; ++combo)
        for (int way = 0; way < 2; ++way)
        {
            Grid x;
            Harness& h = x.s.h;
            x.click(combo ? x.mode : x.tint);
            h.frames(1);
            check(h.app.popup() != nullptr, "the popup is open");
            if (way == 0) empty(h);
            else
                x.g->clearRows();
            h.frames(1);
            if (h.app.popup()) x.clickPopup(0.4f, 0.4f);
            h.moveTo(300.0f, 200.0f);
            h.key(Key::Down);
            h.key(Key::Return);
            h.frames(2);
            check(x.calls == 0 && x.changes == 0, "nothing is changed through it");
        }
}

void testTabTakenAway()
{
    printf("-- PropertyGrid: a Tab that takes the grid away\n");
    for (int kind = 0; kind < 3; ++kind)
        for (int way = 0; way < 2; ++way)
        {
            Screen s(600.0f, 400.0f);
            s.useDynamicPage();
            Harness& h = s.h;
            PropertyGrid* g = h.root()->createChild<PropertyGrid>();
            h.frames(2);
            g->setRect({ 20, 10, 360, 300 });
            int calls = 0;
            const auto gone = [&]()
            {
                ++calls;
                if (way == 0) empty(h);
                else
                    g->clearRows();
            };
            if (kind == 0) g->addString("A", "a", [&](const String&) { gone(); });
            else if (kind == 1)
                g->addFloat("F", 1.0f, 0.0f, 100.0f, [&](float) { gone(); });
            else
                g->addVec3("V", 1.0f, 2.0f, 3.0f, -100.0f, 100.0f,
                        [&](float, float, float) { gone(); });
            g->addString("B", "b");
            h.frames(2);
            h.app.setFocused(g);
            h.key(Key::Home);
            h.key(Key::Return);
            h.frames(2);
            h.type("7");
            h.key(Key::Tab);
            h.frames(2);
            h.type("8");
            h.key(Key::Return);
            h.frames(2);
            check(calls == 1, "the change is told once and the chain stops");
        }
}

void testSaved()
{
    printf("-- the new options in a file\n");
    Screen s(500.0f, 400.0f);
    WidgetSerializer::registerBuiltinTypes();
    auto* box = s.h.root()->createChild<Widget>();
    TreeView t;
    t.setRenameEnabled(true);
    PropertyGrid g;
    g.setResetButtons(true);
    auto* t2 = static_cast<TreeView*>(WidgetSerializer::load(WidgetSerializer::save(&t), box));
    auto* g2 = static_cast<PropertyGrid*>(WidgetSerializer::load(WidgetSerializer::save(&g), box));
    check(t2 && t2->renameEnabled(), "the rename of a TreeView");
    check(g2 && g2->resetButtons(), "the reset buttons of a PropertyGrid");
}

} // namespace

int main()
{
    testTreeFilter();
    testRename();
    testRenameModel();
    testTreeKeys();
    testGridFilter();
    testReset();
    testCallbacks();
    testGridKeys();
    testTabChain();
    testTabAcross();
    testVectorBoxPress();
    testStringBoxPress();
    testShortcutWhileTyping();
    testCommandWhileTyping();
    testRangeKeys();
    testPopupOutlives();
    testTabTakenAway();
    testSaved();
    shutdown();
    if (failures() == 0) printf("PASS\n");
    return failures() == 0 ? 0 : 1;
}
