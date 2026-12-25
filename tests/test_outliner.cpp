// Outliner as a scene tree: the keys, several nodes selected, renaming in the row, the filter, the context menu, and nodes removed by the
// application while the outliner still knows them. OUTLINER_SHOT=<file.ppm> writes a picture.
#include "RasterScreen.hpp"

#include <igui/widgets/AppWidgets.hpp>
#include <igui/widgets/TreePropertyColorWidgets.hpp>
#include <igui/widgets/WidgetSerializer.hpp>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

using namespace rh;

namespace
{

constexpr float kX = 20.0f, kY = 10.0f, kRow = 22.0f;

// Rows, all open: 0 scene, 1 camera, 2 light, 3 mesh, 4 body, 5 wheel, 6 audio
struct Stage
{
    Screen s;
    Outliner* o = nullptr;
    TreeNode *scene, *camera, *light, *mesh, *body, *wheel, *audio;
    int changes = 0, sets = 0, activated = 0, menus = 0, renamed = 0, drops = 0;
    TreeNode* menuNode = nullptr;
    TreeNode* dropped = nullptr;
    int droppedWith = 0;
    String was;

    Stage()
            : s(600.0f, 340.0f)
    {
        o = s.h.root()->createChild<Outliner>();
        scene = o->addRoot("scene");
        camera = scene->addChild("camera");
        light = scene->addChild("light");
        mesh = scene->addChild("mesh");
        body = mesh->addChild("body");
        wheel = mesh->addChild("wheel");
        audio = o->addRoot("audio");
        s.h.frames(2);
        o->setRect({ kX, kY, 300.0f, 300.0f });
        s.h.frames(2);
    }
    void listen()
    {
        o->selectionChanged.connect([this](TreeNode*) { ++changes; });
        o->selectionSetChanged.connect([this]() { ++sets; });
        o->nodeActivated.connect([this](TreeNode*) { ++activated; });
        o->nodeContextMenu.connect([this](TreeNode* n, float, float) { ++menus; menuNode = n; });
        o->nodeRenamed.connect([this](TreeNode*, const String& before) { ++renamed; was = before; });
        o->nodeDropped.connect([this](TreeNode* n, TreeNode*, Outliner::DropZone)
                {
                    ++drops;
                    dropped = n;
                    ct::Vector<TreeNode*> set;
                    o->selectedNodes(set);
                    droppedWith = static_cast<int>(set.size());
                });
    }
    float rowY(int row) const
    {
        return kY + row * kRow + kRow * 0.5f;
    }
    void click(int row, int button = 0, float x = 120.0f)
    {
        s.h.frames(40); // (no double click)
        s.h.click(kX + x, rowY(row), button);
    }
    void clickWith(int row, bool ctrl, bool shift)
    {
        s.h.io().keyCtrl = ctrl;
        s.h.io().keyShift = shift;
        click(row);
        s.h.io().keyCtrl = s.h.io().keyShift = false;
        s.h.frames(1);
    }
    void drag(int from, int to)
    {
        s.h.frames(40);
        s.h.moveTo(kX + 120, rowY(from));
        s.h.down();
        s.h.moveTo(kX + 140, rowY(from) + 8);
        s.h.moveTo(kX + 120, rowY(to));
        s.h.up();
    }
    ct::Vector<TreeNode*> set() const
    {
        ct::Vector<TreeNode*> out;
        o->selectedNodes(out);
        return out;
    }
    bool is(const ct::Vector<TreeNode*>& want) const
    {
        const ct::Vector<TreeNode*> have = set();
        if (have.size() != want.size()) return false;
        for (size_t i = 0; i < want.size(); ++i)
            if (have[i] != want[i]) return false;
        return true;
    }
};

void testKeys()
{
    Stage st;
    st.listen();
    Outliner* o = st.o;
    st.click(1);
    check(o->selectedNode() == st.camera && o->isFocused(), "a click selects and focuses");
    st.s.h.key(Key::Down);
    check(o->selectedNode() == st.light, "down");
    st.s.h.key(Key::Up);
    st.s.h.key(Key::Up);
    check(o->selectedNode() == st.scene, "up");
    st.s.h.key(Key::End);
    check(o->selectedNode() == st.audio, "end");
    st.s.h.key(Key::Home);
    check(o->selectedNode() == st.scene, "home");
    st.s.h.key(Key::PageDown);
    check(o->selectedNode() == st.audio, "page down");
    st.s.h.key(Key::PageUp);
    check(o->selectedNode() == st.scene, "page up");

    st.s.h.key(Key::Right);
    check(o->selectedNode() == st.camera, "right on an open node goes to the first child");
    st.s.h.key(Key::Left);
    check(o->selectedNode() == st.scene, "left on a leaf goes to the parent");
    st.s.h.key(Key::Left);
    check(!st.scene->isExpanded() && o->selectedNode() == st.scene, "left closes");
    st.s.h.key(Key::Down);
    check(o->selectedNode() == st.audio, "the closed rows are skipped");
    st.s.h.key(Key::Up);
    st.s.h.key(Key::Right);
    check(st.scene->isExpanded() && o->selectedNode() == st.scene, "right opens");

    st.s.h.key(Key::Return);
    check(st.activated == 1, "enter activates");
    const int before = st.changes;
    st.s.h.key(Key::Home);
    check(st.changes == before, "a key that moves nothing says nothing");

    // off: no set, Escape and Ctrl+A do nothing, F2 does nothing
    st.s.h.key(Key::A, false, true);
    st.s.h.key(Key::Escape);
    st.s.h.key(Key::F2);
    check(st.is({ st.scene }) && !o->isRenaming() && st.sets == 0, "the options are off");
    st.clickWith(2, true, false);
    check(st.is({ st.light }), "ctrl click selects one when multi selection is off");
}

void testMouseAsBefore()
{
    Stage st;
    st.listen();
    st.click(2, 1);
    check(st.o->selectedNode() == st.light && st.menus == 1 && st.menuNode == st.light, "a right press selects and asks for the menu");
    st.click(9, 1);
    check(st.o->selectedNode() == st.light && st.menus == 2 && st.menuNode == nullptr, "empty space: null, the selection stays");
    st.click(1, 1, 300.0f - 36.0f);
    check(!st.o->isNodeVisible(st.camera) && st.o->selectedNode() == st.light && st.menus == 2, "a right press on the eye still toggles");
    st.click(9);
    check(st.o->selectedNode() == st.light, "a click on empty space keeps the selection");
    st.s.h.frames(40);
    st.s.h.click(kX + 120, st.rowY(1));
    st.s.h.click(kX + 120, st.rowY(1));
    check(st.activated == 1, "double click activates");
}

void testMulti()
{
    Stage st;
    st.listen();
    Outliner* o = st.o;
    o->setMultiSelect(true);
    st.click(1);
    check(st.sets == 0 && st.changes == 1, "a plain click: only selectionChanged");
    st.clickWith(3, true, false);
    check(o->selectedNode() == st.camera && st.is({ st.camera, st.mesh }) && st.sets == 1, "ctrl adds");
    st.clickWith(3, true, false);
    check(st.is({ st.camera }) && st.sets == 2, "ctrl takes away");
    st.clickWith(3, false, true);
    check(st.is({ st.camera, st.light, st.mesh }), "shift takes the range");
    st.clickWith(1, true, false);
    check(o->selectedNode() == st.light && st.is({ st.light, st.mesh }), "ctrl on the current one hands over");
    check(o->isNodeSelected(st.mesh) && !o->isNodeSelected(st.camera), "isNodeSelected");

    st.s.h.key(Key::Escape);
    check(st.set().empty() && o->selectedNode() == nullptr, "escape selects none");
    st.s.h.key(Key::A, false, true);
    check(st.set().size() == 7 && o->selectedNode() == st.scene, "ctrl+a");

    st.click(1);
    st.s.h.key(Key::Down, true);
    st.s.h.key(Key::Down, true);
    check(st.is({ st.camera, st.light, st.mesh }) && o->selectedNode() == st.camera, "shift with the keys stretches");
    st.s.h.key(Key::Up, true);
    check(st.is({ st.camera, st.light }), "and shrinks");
    st.s.h.key(Key::Down);
    check(st.is({ st.light }), "a plain key goes back to one");

    // a press on a selected row keeps the set until the release
    o->setSelectedNodes({ st.camera, st.light, st.mesh });
    st.sets = 0;
    st.s.h.frames(40);
    st.s.h.moveTo(kX + 120, st.rowY(2));
    st.s.h.down();
    check(st.set().size() == 3 && o->selectedNode() == st.light, "the set stays while the button is down");
    st.s.h.up();
    check(st.is({ st.light }) && st.sets == 1, "the release without a drag selects only it");

    // a drag reports the pressed node, the set stays
    o->setDragEnabled(true);
    o->setSelectedNodes({ st.camera, st.light });
    st.drag(2, 6);
    check(st.drops == 1 && st.dropped == st.light && st.droppedWith == 2, "a drag of a selected row: one node, the set kept");
    check(st.set().size() == 2, "the set is still there after the drop");

    // a right press on a selected row keeps the set
    st.click(1, 1);
    check(st.set().size() == 2 && st.menuNode == st.camera, "right press on a selected row");
    st.click(3, 1);
    check(st.is({ st.mesh }), "right press on another row selects it alone");

    o->setSelectedNodes({ st.camera, st.light });
    o->setMultiSelect(false);
    check(st.is({ st.camera }), "off keeps the current one");
    o->setSelectedNodes({ st.light, st.mesh });
    check(st.is({ st.light }), "without multi only the first");
}

void testSetters()
{
    Stage st;
    st.listen();
    Outliner* o = st.o;
    o->setSelectedNode(st.wheel);
    check(o->selectedNode() == st.wheel && st.changes == 0, "setSelectedNode says nothing");
    o->setSelectedNode(nullptr);
    check(o->selectedNode() == nullptr, "null clears");
    TreeNode* foreign = st.s.h.root()->createChild<Outliner>()->addRoot("foreign");
    o->setSelectedNode(foreign);
    o->setNodeLocked(foreign, true);
    o->setNodeVisible(nullptr, false);
    o->revealNode(foreign);
    o->revealNode(nullptr);
    check(o->selectedNode() == nullptr && !o->isNodeLocked(foreign) && !o->beginRename(foreign) && !o->beginRename(nullptr),
            "nodes of another outliner and null are ignored");
}

void testRevealAndFilter()
{
    Stage st;
    Outliner* o = st.o;
    st.mesh->setExpanded(false);
    st.scene->setExpanded(false);
    o->setRect({ kX, kY, 300.0f, 66.0f });
    st.s.h.frames(2);
    o->revealNode(st.wheel);
    st.s.h.frames(2);
    check(st.scene->isExpanded() && st.mesh->isExpanded(), "reveal opens the parents");
    st.s.h.frames(40);
    st.s.h.click(kX + 120, kY + 66 - 11);
    check(o->selectedNode() == st.wheel, "and scrolls to the row");

    o->setRect({ kX, kY, 300.0f, 300.0f });
    o->setFilter("EE");
    st.s.h.frames(2);
    check(o->filterMatchCount() == 1, "one match, any case");
    st.click(0);
    check(o->selectedNode() == st.scene, "the parents stay");
    st.s.h.key(Key::Down);
    st.s.h.key(Key::Down);
    check(o->selectedNode() == st.wheel, "only the way to the match");
    st.s.h.key(Key::Down);
    check(o->selectedNode() == st.wheel, "nothing after it");
    st.wheel->setText("tyre");
    st.s.h.frames(2);
    check(o->filterMatchCount() == 0, "a new text is filtered again");
    o->setFilter("");
    st.s.h.frames(2);
    st.click(6);
    check(o->selectedNode() == st.audio, "all rows again");
}

void testRename()
{
    Stage st;
    st.listen();
    Outliner* o = st.o;
    o->setRenameEnabled(true);
    st.click(2);
    st.s.h.key(Key::F2);
    check(o->isRenaming() && o->renamingNode() == st.light, "F2 opens the field");
    st.s.h.type("sun");
    st.s.h.key(Key::Return);
    check(!o->isRenaming() && st.light->text() == "sun" && st.renamed == 1 && st.was == "light" && o->isFocused(),
            "enter keeps the text");
    st.s.h.key(Key::F2);
    st.s.h.type("x");
    st.s.h.key(Key::Escape);
    check(st.light->text() == "sun" && st.renamed == 1, "escape does not");
    st.s.h.key(Key::F2);
    st.s.h.type("lamp");
    st.click(4);
    check(st.light->text() == "lamp" && st.renamed == 2 && o->selectedNode() == st.body, "a click elsewhere keeps it");
    check(o->beginRename(st.wheel), "from code");
    o->cancelRename();
    check(!o->isRenaming(), "cancelRename");
    o->beginRename(st.wheel);
    st.mesh->removeChild(1);
    st.s.h.frames(2);
    check(!o->isRenaming() && o->isFocused(), "the node being named is removed");
    o->beginRename(st.body);
    o->clear();
    st.s.h.frames(2);
    check(!o->isRenaming(), "clear closes the field");
}

void testRemovedByApp()
{
    {
        Stage st;
        st.listen();
        Outliner* o = st.o;
        o->setMultiSelect(true);
        o->setNodeLocked(st.wheel, true);
        o->setNodeVisible(st.body, false);
        o->setSelectedNodes({ st.wheel, st.body, st.camera });
        st.mesh->clear();
        check(o->selectedNode() == nullptr && st.changes == 1, "the selected node removed: told once, no pointer kept");
        check(st.is({ st.camera }), "the removed ones leave the set");
        TreeNode* fresh = st.mesh->addChild("fresh"); // (likely at a recycled address)
        TreeNode* fresh2 = st.mesh->addChild("fresh2");
        check(!o->isNodeLocked(fresh) && !o->isNodeLocked(fresh2) && o->isNodeVisible(fresh) && o->isNodeVisible(fresh2) &&
                        !o->isNodeSelected(fresh),
                "a new node inherits nothing");
        st.s.h.frames(2);
        st.click(4);
        check(o->selectedNode() == fresh, "a node added by the app gets its row");
        st.scene->removeChild(2);
        st.s.h.frames(2);
        st.s.h.key(Key::Down);
        check(o->selectedNode() != nullptr, "keys after a removal");
    }
    {
        // removed in the middle of a drag
        Stage st;
        st.listen();
        st.o->setDragEnabled(true);
        st.s.h.moveTo(kX + 120, st.rowY(4));
        st.s.h.down();
        st.s.h.moveTo(kX + 140, st.rowY(4) + 8);
        st.s.h.moveTo(kX + 120, st.rowY(5));
        st.scene->removeChild(2);
        st.s.h.frames(2);
        st.s.h.moveTo(kX + 122, st.rowY(1));
        st.s.h.up();
        check(st.drops == 0, "a dragged node that is gone is not reported");
    }
}

void testClearInHandlers()
{
    const char* names[] = { "selectionChanged", "selectionSetChanged", "visibilityChanged", "lockChanged", "nodeActivated", "nodeDropped",
        "nodeContextMenu", "nodeRenamed" };
    for (int gone = 0; gone < 2; ++gone)
        for (int k = 0; k < 8; ++k)
        {
            Stage st;
            Outliner* o = st.o;
            o->setMultiSelect(true);
            o->setRenameEnabled(true);
            o->setDragEnabled(true);
            int ran = 0;
            auto act = [&st, &ran, o, gone]()
            {
                ++ran;
                if (gone) st.s.h.root()->removeChild(o);
                else
                    o->clear();
            };
            if (k == 0) o->selectionChanged.connect([act](TreeNode*) { act(); });
            if (k == 1) o->selectionSetChanged.connect(act);
            if (k == 2) o->visibilityChanged.connect([act](TreeNode*, bool) { act(); });
            if (k == 3) o->lockChanged.connect([act](TreeNode*, bool) { act(); });
            if (k == 4) o->nodeActivated.connect([act](TreeNode*) { act(); });
            if (k == 5) o->nodeDropped.connect([act](TreeNode*, TreeNode*, Outliner::DropZone) { act(); });
            if (k == 6) o->nodeContextMenu.connect([act](TreeNode*, float, float) { act(); });
            if (k == 7) o->nodeRenamed.connect([act](TreeNode*, const String&) { act(); });
            if (k == 0) st.click(1);
            if (k == 1) st.clickWith(1, false, false), st.clickWith(3, true, false);
            if (k == 2) st.click(1, 0, 300.0f - 36.0f);
            if (k == 3) st.click(1, 0, 300.0f - 16.0f);
            if (k == 4)
            {
                st.click(1);
                st.s.h.key(Key::Return);
            }
            if (k == 5) st.drag(1, 6);
            if (k == 6) st.click(1, 1);
            if (k == 7)
            {
                st.click(1);
                st.s.h.key(Key::F2);
                st.s.h.type("z");
                st.s.h.key(Key::Return);
            }
            st.s.h.frames(3);
            char what[96];
            snprintf(what, sizeof what, "%s from %s", gone ? "outliner removed" : "clear()", names[k]);
            check(ran == 1, what);
        }
}

void testSerializer()
{
    Stage st;
    WidgetSerializer::registerBuiltinTypes();
    Widget* holder = st.s.h.root()->createChild<Widget>();
    Outliner* o = holder->createChild<Outliner>();
    o->setMultiSelect(true);
    o->setRenameEnabled(true);
    o->addRoot("a");
    o->beginRename(nullptr);
    Widget* target = st.s.h.root()->createChild<Widget>();
    Widget* back = WidgetSerializer::load(WidgetSerializer::save(holder), target);
    Outliner* got = back && !back->children().empty() ? widget_cast<Outliner>(back->children()[0]) : nullptr;
    check(got && got->multiSelect() && got->renameEnabled() && got->children().empty(), "the options are saved");
}

void picture()
{
    const char* path = getenv("OUTLINER_SHOT");
    if (!path) return;
    Stage st;
    Outliner* o = st.o;
    o->setMultiSelect(true);
    o->setRenameEnabled(true);
    o->setSelectedNodes({ st.camera, st.mesh });
    o->setNodeVisible(st.light, false);
    o->setNodeLocked(st.wheel, true);
    o->beginRename(st.body);
    st.s.h.frames(3);
    const Shot shot = st.s.take();
    FILE* f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", shot.w, shot.h);
    for (size_t i = 0; i < shot.px.size(); ++i)
    {
        const unsigned char rgb[3] = { static_cast<unsigned char>(shot.px[i] >> 16), static_cast<unsigned char>(shot.px[i] >> 8),
            static_cast<unsigned char>(shot.px[i]) };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

} // namespace

int main()
{
    testKeys();
    testMouseAsBefore();
    testMulti();
    testSetters();
    testRevealAndFilter();
    testRename();
    testRemovedByApp();
    testClearInHandlers();
    testSerializer();
    picture();
    shutdown();
    printf(failures() ? "outliner: %d FAILED\n" : "outliner: ok\n", failures());
    return failures() ? 1 : 0;
}
