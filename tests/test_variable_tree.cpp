// The VariableTree: members asked for once and by path, what is open and selected kept over a refresh,
// the values that changed, edits, the keyboard and a long array.
// VARIABLES_SHOT=<file.ppm> writes a picture.
#include "RasterScreen.hpp"

#include <igui/widgets/VariableTree.hpp>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace ig::retained;
using namespace rh;

namespace
{

using Variable = VariableTree::Variable;

Variable variable(const char* name, const String& value, const char* type, bool members = false, bool editable = false)
{
    Variable v;
    v.name = name;
    v.value = value;
    v.type = type;
    v.members = members;
    v.editable = editable;
    return v;
}

// A stopped program: what the provider answers follows these.
struct Program
{
    int health = 100;
    int x = 1;
    bool enemy = true;
    bool extraFirst = false;
    int items = 3;
    ct::Vector<String> asked;

    void members(const String& path, ct::Vector<Variable>& out)
    {
        asked.push_back(path);
        if (path.empty())
        {
            if (extraFirst) out.push_back(variable("extra", "0", "int"));
            out.push_back(variable("this", "{Player}", "Player", true));
            out.push_back(variable("text", "one\ntwo", "string"));
            if (enemy) out.push_back(variable("enemy", "{Enemy}", "Enemy", true));
            out.push_back(variable("items", String("int[") + String::number(items) + "]", "int[]", true));
        }
        else if (path == "this")
        {
            out.push_back(variable("health", String::number(health), "int", false, true));
            out.push_back(variable("position", "(1, 2)", "Vector2", true));
        }
        else if (path == "this.position")
        {
            out.push_back(variable("x", String::number(x), "float", false, true));
            out.push_back(variable("y", "2", "float", false, true));
        }
        else if (path == "enemy")
            out.push_back(variable("health", "5", "int"));
        else if (path == "items")
            for (int i = 0; i < items; ++i)
                out.push_back(variable((String("[") + String::number(i) + "]").c_str(), String::number(i * 2), "int"));
    }
    int timesAsked(const char* path) const
    {
        int n = 0;
        for (const String& p: asked) n += p == path ? 1 : 0;
        return n;
    }
};

VariableTree* makeTree(Harness& h, Program& program)
{
    VariableTree* tree = h.root()->createChild<VariableTree>();
    tree->setRect({ 0.0f, 0.0f, 560.0f, 340.0f });
    tree->setProvider([&program](const String& path, ct::Vector<Variable>& out) { program.members(path, out); });
    h.relayout();
    return tree;
}

constexpr float kHeader = 28.0f;
constexpr float kRow = 24.0f;

float rowY(int row)
{
    return kHeader + (static_cast<float>(row) + 0.5f) * kRow;
}

void savePicture(const Shot& shot)
{
    const char* path = getenv("VARIABLES_SHOT");
    FILE* f = path ? fopen(path, "wb") : nullptr;
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", shot.w, shot.h);
    for (uint32_t p: shot.px)
    {
        const unsigned char rgb[3] = { static_cast<unsigned char>(p >> 16), static_cast<unsigned char>(p >> 8),
            static_cast<unsigned char>(p) };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

void testLazy()
{
    Harness h(600.0f, 400.0f);
    Program program;
    VariableTree* tree = makeTree(h, program);
    check(program.asked.empty(), "nothing is asked before refresh()");
    tree->refresh();
    h.frames(2);
    check(program.asked.size() == 1 && tree->roots().size() == 4, "refresh() asks for the first level alone");

    h.click(6.0f, rowY(0));
    check(program.timesAsked("this") == 1 && tree->find("this.health") && tree->isOpen("this"),
            "a click on the arrow asks for the members");
    h.click(6.0f, rowY(0));
    check(!tree->isOpen("this"), "and another one closes them");
    h.click(6.0f, rowY(0));
    check(program.timesAsked("this") == 1 && tree->isOpen("this"), "opened again, they are not asked again");

    h.click(60.0f, rowY(3));
    check(tree->selectedPath() == "text", "a click selects by path");
    h.key(Key::C, false, true);
    check(clipboardText() == "one\ntwo", "Ctrl+C copies the whole value");
    check(tree->find("text")->cells[1] == "one\\ntwo", "that shows on one line");

    h.key(Key::Home);
    h.key(Key::Right);
    h.key(Key::Down);
    h.key(Key::Right);
    check(tree->selectedPath() == "this.position" && program.timesAsked("this.position") == 1,
            "Right goes in and opens");
    h.key(Key::Right);
    check(tree->selectedPath() == "this.position.x", "and then goes to the first member");
    check(tree->copyPath() && clipboardText() == "this.position.x", "the path can be copied");
    h.key(Key::Left);
    check(tree->selectedPath() == "this.position", "Left goes to the parent");
    h.key(Key::Left);
    check(!tree->isOpen("this.position"), "and closes it");
    tree->setSelectedPath("items");
    h.key(Key::Right);
    h.key(Key::Down);
    check(tree->selectedPath() == "items[0]", "the path of an element of an array has no dot");
}

void testRefresh()
{
    Screen s(600.0f, 400.0f);
    Harness& h = s.h;
    Program program;
    VariableTree* tree = makeTree(h, program);
    tree->setOpen("this", true);
    tree->setOpen("this.position", true);
    tree->setOpen("enemy", true);
    tree->refresh();
    check(tree->find("this.position.x") && tree->find("enemy.health"), "what was set open opens when it comes");
    check(!tree->changed("this.health"), "the first refresh has nothing to compare with");
    tree->setSelectedPath("this.position.x");
    TreeGrid::Node* const node = tree->selectedNode();

    program.health = 90;
    program.extraFirst = true;
    program.asked.clear();
    tree->refresh();
    h.frames(2);
    check(program.timesAsked("this") == 1 && program.timesAsked("items") == 0, "a refresh asks for what is open and no more");
    check(tree->changed("this.health") && !tree->changed("this.position.x") && !tree->changed("extra"),
            "a value that is another is marked, a new variable is not");
    check(tree->selectedNode() == node && node && node->key == "this.position.x", "the selection stays with a row added before it");
    const Shot marked = s.take();
    savePicture(marked);
    tree->refresh();
    h.frames(2);
    check(!tree->changed("this.health"), "and the mark goes when the next refresh finds the same");
    // extra, this, health: the value column of the third row
    check(differing(marked, s.take(), 160, static_cast<int>(kHeader + 2 * kRow) + 1, 380, static_cast<int>(kHeader + 3 * kRow)) > 0,
            "a marked value is drawn in another colour");

    tree->setSelectedPath("enemy.health");
    program.enemy = false;
    tree->refresh();
    h.frames(2);
    check(!tree->selectedNode() && tree->selectedPath() == "enemy.health", "a variable that is gone is not selected");
    program.enemy = true;
    tree->refresh();
    check(tree->selectedNode() && tree->selectedNode()->key == "enemy.health", "and is again when it is back, open as it was");

    tree->setOpen("this", false);
    program.x = 7;
    tree->refresh();
    tree->setOpen("this", true);
    check(tree->find("this.position.x") && tree->find("this.position.x")->cells[1] == "7",
            "a closed variable is asked again when it opens, with what was open in it");
    tree->clearVariables();
    check(tree->roots().empty() && !tree->selectedNode(), "the rows can be taken away");
    tree->refresh();
    check(tree->find("this.position.x") && !tree->changed("this.position.x"), "and come back open, unmarked");
    tree->forgetState();
    tree->refresh();
    check(!tree->find("this.health"), "forgetState() closes everything");
}

void testEdit()
{
    Harness h(600.0f, 400.0f);
    Program program;
    VariableTree* tree = makeTree(h, program);
    tree->setOpen("this", true);
    tree->refresh();
    h.frames(2);
    String path, text;
    int edits = 0;
    tree->valueEdited.connect(
            [&](const String& p, const String& t)
            {
                path = p;
                text = t;
                ++edits;
                program.health = 42;
                tree->refresh();
            });
    tree->setSelectedPath("this.health");
    h.app.setFocused(tree);
    h.key(Key::Return);
    check(tree->wantsTextInput(), "Return edits the value");
    h.key(Key::Return);
    check(edits == 0, "the same value is no edit");
    h.key(Key::Return);
    for (int i = 0; i < 3; ++i) h.key(Key::Backspace);
    h.type("42");
    tree->refresh();
    check(tree->wantsTextInput(), "a refresh leaves the edit under way");
    h.key(Key::Return);
    check(edits == 1 && path == "this.health" && text == "42" && tree->changed("this.health"),
            "Return again hands the text over, and the refresh brings the value");

    tree->valueEdited.disconnectAll();
    h.key(Key::Return);
    h.type("0");
    h.key(Key::Return);
    check(tree->find("this.health")->cells[1] == "42", "a value nobody took stays as it was");
    h.key(Key::Return);
    h.type("0");
    h.key(Key::Escape);
    check(!tree->wantsTextInput(), "Escape gives up");
    tree->setSelectedPath("text");
    h.key(Key::Return);
    check(!tree->wantsTextInput(), "a value that is not editable is not edited");

    // The row under edit goes away.
    tree->setSelectedPath("this.health");
    h.key(Key::Return);
    check(tree->wantsTextInput(), "editing again");
    tree->clearVariables();
    check(!tree->wantsTextInput(), "an edit ends with its row");
    h.frames(2);
}

void testArrayAndColumns()
{
    Harness h(600.0f, 400.0f);
    Program program;
    program.items = 20000;
    VariableTree* tree = makeTree(h, program);
    tree->refresh();
    h.frames(2);
    tree->setOpen("items", true);
    h.frames(2);
    const size_t vertices = GetDrawList().vertices().size();
    check(tree->nodeCount() == 20004 && vertices < 20000, "of a long array only the rows in sight are drawn");
    tree->setSelectedPath("items[15000]");
    h.frames(2);
    h.click(60.0f, rowY(5));
    const String near = tree->selectedPath();
    check(near.size() == 12 && memcmp(near.c_str(), "items[1", 7) == 0, "a path is scrolled to");
    program.items = 10;
    tree->refresh();
    h.frames(2);
    check(tree->nodeCount() == 14, "and it can be short the next time");

    const float before = tree->columnWidth(VariableTree::NameColumn);
    h.moveTo(before, 10.0f);
    h.down();
    h.moveTo(before + 40.0f, 10.0f);
    h.up();
    check(tree->columnWidth(VariableTree::NameColumn) > before + 30.0f, "a column is resized by its edge");

    // A provider whose paths go round.
    tree->setProvider(
            [](const String&, ct::Vector<Variable>& out)
            {
                Variable v = variable("me", "me", "Me", true);
                v.path = "me";
                out.push_back(v);
            });
    tree->setOpen("me", true);
    tree->refresh();
    h.frames(2);
    check(tree->nodeCount() > 1, "paths that go round end somewhere");
}

} // namespace

int main()
{
    testLazy();
    testRefresh();
    testEdit();
    testArrayAndColumns();
    shutdown();
    if (failures()) printf("%d failure(s)\n", failures());
    else
        printf("variable tree: all checks passed\n");
    return failures() == 0 ? 0 : 1;
}
