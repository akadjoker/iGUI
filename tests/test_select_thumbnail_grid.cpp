// ThumbnailGrid with several items selected: clicks, ranges, the box and its scrolling, the keys, renaming in place, handlers
// that take the grid away, and the single selection left as it was.
#include "RetainedHarness.hpp"

#include <igui/widgets/ThumbnailGrid.hpp>
#include <igui/widgets/WidgetSerializer.hpp>

#include <stdio.h>

using namespace rh;

namespace
{

// 80 x 80 thumbs, 8 apart, labels of 16: four columns, cells of 88 x 104
float cx(int i)
{
    return 48.0f + static_cast<float>(i % 4) * 88.0f;
}
float cy(int i)
{
    return 48.0f + static_cast<float>(i / 4) * 104.0f;
}
constexpr float kEmptyX = 375.0f; // right of the last column

struct Stage
{
    Harness h;
    ThumbnailGrid* g = nullptr;
    int changes = 0, current = -2, clicked = 0, twice = 0, activated = -1, renamed = 0, menu = -2;
    String name;

    explicit Stage(bool multi = true, int items = 10, float height = 400.0f)
            : h(800.0f, 600.0f)
    {
        g = h.root()->createChild<ThumbnailGrid>();
        h.frames(2);
        g->setRect({ 0, 0, 400, height });
        g->setMultiSelect(multi);
        for (int i = 0; i < items; ++i)
        {
            char label[16];
            snprintf(label, sizeof label, "item%d", i);
            g->addItem(String(label));
        }
        g->selectionSetChanged.connect([this]() { ++changes; });
        g->selectionChanged.connect([this](int i) { current = i; });
        g->onItemClicked.connect([this](int) { ++clicked; });
        g->onItemDoubleClicked.connect([this](int) { ++twice; });
        g->onItemContextMenu.connect([this](int i, float, float) { menu = i; });
        g->itemRenamed.connect(
                [this](int, const String& text)
                {
                    ++renamed;
                    name = text;
                });
        h.frames(2);
    }
    void wait()
    {
        h.frames(40); // (so that the next press is not a double click)
    }
    void mods(bool ctrl, bool shift)
    {
        h.io().keyCtrl = ctrl;
        h.io().keyShift = shift;
    }
    void click(int i, bool ctrl = false, bool shift = false)
    {
        wait();
        mods(ctrl, shift);
        h.click(cx(i), cy(i));
        mods(false, false);
        h.frame();
    }
    void press(float x, float y, int button = 0)
    {
        wait();
        h.moveTo(x, y);
        h.down(button);
    }
    void drag(float x0, float y0, float x1, float y1, bool ctrl = false, bool shift = false)
    {
        mods(ctrl, shift);
        press(x0, y0);
        h.moveTo(x1, y1);
        h.up();
        mods(false, false);
        h.frame();
    }
    // the set as a string of 0 and 1
    bool is(const char* mask) const
    {
        for (int i = 0; i < g->itemCount(); ++i)
        {
            const bool want = *mask ? *mask++ == '1' : false;
            if (g->isItemSelected(i) != want) return false;
        }
        return true;
    }
};

void testClicks()
{
    printf("-- clicks\n");
    Stage s;
    s.click(1);
    check(s.is("01") && s.changes == 1 && s.current == 1 && s.clicked == 1, "a plain click");
    s.click(3, true);
    check(s.is("0101") && s.g->selected() == 3, "Ctrl adds");
    s.click(3, true);
    check(s.is("01") && s.changes == 3 && s.g->selected() == 3, "Ctrl takes away; it stays the current one");
    s.click(6, false, true);
    check(s.is("0001111"), "Shift takes the range from the anchor");
    s.click(1, false, true);
    check(s.is("0111"), "the range turns round the anchor");
    s.click(8, true);
    s.click(9, false, true);
    check(s.is("0000000011"), "Ctrl moves the anchor, Shift alone replaces");
    s.click(1, true);
    s.click(2, true, true);
    check(s.is("0110000011"), "Ctrl+Shift adds a range");
    const int before = s.changes;
    s.press(cx(2), cy(2));
    check(s.is("0110000011") && s.changes == before, "a press on a selected one keeps the set");
    s.h.up();
    check(s.is("001") && s.changes == before + 1, "and the release without a drag reduces to it");
    s.click(5, true);
    s.press(cx(5), cy(5));
    s.h.moveTo(cx(5) + 40, cy(5) + 10);
    s.h.up();
    check(s.is("001001"), "a drag keeps the set");
    s.wait();
    s.h.click(cx(5), cy(5), 1);
    check(s.is("001001") && s.menu == 5 && s.g->selected() == 5, "a right click on a selected one keeps the set");
    s.h.click(cx(7), cy(7), 1);
    check(s.is("00000001") && s.menu == 7, "on another one it selects it");
    s.wait();
    s.h.click(cx(4), cy(4));
    s.h.click(cx(4), cy(4));
    check(s.twice == 1, "a double click");
    s.wait();
    s.h.click(kEmptyX, 40);
    check(s.is("") && s.g->selected() == -1 && s.current == -1, "a click on the empty space clears");
}

void testBox()
{
    printf("-- the box\n");
    Stage s;
    s.drag(kEmptyX, 20, cx(2), cy(4));
    check(s.is("0011001100") && s.changes == 1, "the box takes what it touches, one signal");
    check(s.g->selected() == 2, "the current item is in the set");
    s.drag(kEmptyX, 230, cx(1), 250, true);
    check(s.is("0011001101") && s.changes == 2, "Ctrl adds");
    s.press(kEmptyX, 20);
    s.h.moveTo(cx(0), cy(8));
    check(s.is("1111111111"), "all under the box");
    s.h.moveTo(cx(3), cy(4));
    check(s.is("00010001"), "it lets go of what it leaves");
    s.h.moveTo(cx(1), cy(0));
    check(s.is("0111"), "and follows columns and rows");
    s.h.moveTo(cx(2), cy(8));
    check(s.is("0011001100"), "a row with no item");
    s.h.key(Key::Escape);
    check(s.is("0011001101"), "Escape puts the set back");
    s.h.up();
    check(s.changes == 2, "no signal");

    s.press(kEmptyX, 20);
    s.h.moveTo(cx(0), cy(8));
    s.g->removeItem(0);
    s.h.moveTo(cx(0), cy(8) + 1);
    check(s.g->itemCount() == 9 && s.is("111111111"), "an item removed under the box");
    s.g->addItem("new");
    s.h.moveTo(cx(3), cy(1));
    check(s.is("0001"), "and one added");
    s.h.up();

    s.press(kEmptyX, 20);
    s.h.moveTo(cx(0), cy(1));
    s.g->clearItems();
    s.h.moveTo(cx(0), cy(2));
    s.h.up();
    check(s.g->itemCount() == 0, "cleared under the box");
}

void testScroll()
{
    printf("-- the box past the edge\n");
    Stage s(true, 40, 300.0f);
    s.press(kEmptyX, 20);
    s.h.moveTo(cx(0), 330);
    const float first = s.g->scrollY();
    s.h.frames(30);
    check(s.g->scrollY() > first + 20.0f, "it goes on scrolling while the pointer rests below");
    s.h.frames(400);
    check(s.g->isItemSelected(36) && s.g->isItemSelected(0) && s.g->isItemSelected(3), "down to the last row, the corner stays");
    s.h.moveTo(cx(0), -30);
    s.h.frames(400);
    check(s.g->scrollY() == 0.0f && !s.g->isItemSelected(36) && s.g->isItemSelected(3), "and back up");
    s.h.up();
    check(s.changes == 1, "one signal");
    s.press(kEmptyX, 20);
    s.h.moveTo(cx(3), 40);
    s.h.wheel(-2);
    check(s.g->scrollY() > 0.0f && s.g->isItemSelected(7), "the wheel moves the box over the items");
    s.h.up();
}

void testKeys()
{
    printf("-- keys\n");
    Stage s;
    s.click(1);
    s.h.key(Key::Right, true);
    s.h.key(Key::Down, true);
    check(s.is("0111111") && s.g->selected() == 6, "Shift+arrows extend");
    s.h.key(Key::Left, true);
    check(s.is("011111"), "and shrink");
    s.h.key(Key::End, true);
    check(s.is("0111111111"), "Shift+End");
    s.h.key(Key::Home, true);
    check(s.is("11") && s.g->selected() == 0, "Shift+Home");
    s.h.key(Key::PageDown, true);
    check(s.g->isItemSelected(1) && s.g->isItemSelected(8), "Shift+PageDown");
    s.h.key(Key::Right);
    check(s.g->selected() == 9 && s.is("0000000001"), "without Shift one");
    s.h.key(Key::A, false, true);
    check(s.is("1111111111"), "Ctrl+A");
    s.h.key(Key::End);
    check(s.is("0000000001"), "End on the current one collapses the set");
    s.h.key(Key::Escape);
    check(s.is("") && s.g->selected() == -1, "Escape clears");

    s.click(2);
    s.h.key(Key::Return);
    check(s.activated == -1, "Enter with nothing listening");
    s.g->itemActivated.connect([&s](int i) { s.activated = i; });
    s.h.key(Key::Return);
    check(s.activated == 2, "Enter activates");

    s.click(5, false, true);
    s.g->removeItem(3);
    s.click(6, false, true);
    check(s.is("0011111"), "removeItem keeps the set and the anchor");
}

void testRename()
{
    printf("-- renaming\n");
    Stage s(false);
    s.click(1);
    s.h.key(Key::F2);
    check(!s.g->isRenaming(), "F2 is off by default");
    s.g->setRenameEnabled(true);
    s.h.key(Key::F2);
    check(s.g->isRenaming(), "F2");
    s.h.type("sky");
    s.h.key(Key::Return);
    check(!s.g->isRenaming() && s.g->item(1).label == String("sky") && s.renamed == 1 && s.name == String("sky"), "Enter accepts");
    s.h.key(Key::Right);
    check(s.g->selected() == 2, "and the grid has the keyboard again");
    s.g->beginRename(2);
    s.h.type("no");
    s.h.key(Key::Escape);
    check(!s.g->isRenaming() && s.g->item(2).label == String("item2") && s.renamed == 1, "Escape cancels");
    s.g->beginRename(2);
    s.h.key(Key::Return);
    check(s.renamed == 1, "unchanged: no signal");
    s.g->beginRename(2);
    s.h.key(Key::Delete);
    s.h.key(Key::Return);
    check(s.renamed == 1 && s.g->item(2).label == String("item2"), "empty: no change");
    s.g->beginRename(3);
    s.h.type("sea");
    s.click(5);
    check(!s.g->isRenaming() && s.g->item(3).label == String("sea") && s.renamed == 2 && s.g->selected() == 5, "loss of focus accepts");
    s.g->beginRename(3);
    s.h.type("x");
    s.g->removeItem(0);
    check(s.g->isRenaming(), "another item removed");
    s.h.key(Key::Return);
    check(s.g->item(2).label == String("x"), "the field stays with its item");
    s.g->beginRename(2);
    s.h.type("gone");
    s.g->removeItem(2);
    check(!s.g->isRenaming() && s.renamed == 3, "removing the item closes the field");
    s.h.key(Key::Home);
    check(s.g->selected() == 0, "and the keyboard comes back");
    s.g->beginRename(1);
    s.g->cancelRename();
    check(!s.g->isRenaming(), "cancelRename");
    s.g->beginRename(-1);
    s.g->beginRename(99);
    check(!s.g->isRenaming(), "bad index");

    Stage t(false, 40, 300.0f);
    t.g->beginRename(1);
    t.h.wheel(-1);
    t.g->setScrollY(400);
    t.h.frames(2);
    t.h.type("far");
    t.h.key(Key::Return);
    check(t.g->item(1).label == String("far"), "scrolled out of view the field stays open");
}

void testApi()
{
    printf("-- setters\n");
    Stage s;
    ct::Vector<int> ids;
    ids.push_back(-1);
    ids.push_back(4);
    ids.push_back(40);
    ids.push_back(2);
    s.g->setSelectedItems(ids);
    ct::Vector<int> out;
    out.push_back(9);
    s.g->selectedItems(out);
    check(out.size() == 2 && out[0] == 2 && out[1] == 4 && s.changes == 0 && s.g->selected() == 2, "bad ids ignored, ascending, silent");
    check(!s.g->isItemSelected(-1) && !s.g->isItemSelected(100), "bad index");
    s.g->selectAll();
    s.g->setMultiSelect(false);
    check(s.is("001"), "turning it off keeps the current one");
    s.g->selectAll();
    check(s.is("001"), "selectAll needs multi selection");
    s.g->setMultiSelect(true);
    s.g->setSelected(99);
    check(s.is("") && s.g->selected() == -1, "setSelected with a bad index");
    s.g->setRenameEnabled(true);
    const auto file = WidgetSerializer::save(s.g);
    Widget* host = s.h.root()->createChild<Widget>();
    Widget* copy = WidgetSerializer::load(file, host);
    check(copy && static_cast<ThumbnailGrid*>(copy)->multiSelect() && static_cast<ThumbnailGrid*>(copy)->renameEnabled(),
            "the options are kept in a file");
}

void testOff()
{
    printf("-- off\n");
    Stage s(false);
    s.click(1);
    s.click(3, true);
    check(s.is("0001") && s.changes == 0, "one at a time");
    s.click(5, false, true);
    check(s.is("000001"), "no ranges");
    s.drag(kEmptyX, 20, cx(0), cy(8));
    check(s.is("000001") && s.g->selected() == 5, "no box, the empty space changes nothing");
    s.h.key(Key::A, false, true);
    s.h.key(Key::Escape);
    check(s.is("000001"), "no Ctrl+A, no Escape");
}

void testRemoval()
{
    printf("-- handlers that take the grid away\n");
    for (int way = 0; way < 9; ++way)
    {
        Stage s;
        ThumbnailGrid* g = s.g;
        Widget* root = s.h.root();
        bool gone = false;
        auto drop = [&]()
        {
            if (gone) return;
            gone = true;
            root->removeChild(g);
        };
        if (way <= 2) g->selectionSetChanged.connect([&]() { drop(); });
        if (way == 3) g->selectionChanged.connect([&](int) { drop(); });
        if (way == 4) g->onItemClicked.connect([&](int) { drop(); });
        if (way == 5) g->itemActivated.connect([&](int) { drop(); });
        if (way >= 6) g->itemRenamed.connect([&](int, const String&) { drop(); });
        if (way == 0) s.click(1);
        if (way == 1) s.drag(kEmptyX, 20, cx(0), cy(8));
        if (way == 2)
        {
            s.wait();
            s.h.click(cx(1), cy(1), 1);
        }
        if (way == 3) s.drag(kEmptyX, 20, cx(0), cy(8));
        if (way == 4) s.click(1);
        if (way == 5)
        {
            s.click(1);
            s.h.key(Key::Return);
        }
        if (way == 6)
        {
            g->beginRename(1);
            s.h.type("a");
            s.h.key(Key::Return);
        }
        if (way == 7)
        {
            g->beginRename(1);
            s.h.type("a");
            s.click(2);
        }
        if (way == 8)
        {
            g->beginRename(1);
            s.h.type("a");
            g->beginRename(2);
        }
        s.h.frames(3);
        check(gone, "the grid went away in the handler and nothing broke");
    }
}

} // namespace

int main()
{
    testClicks();
    testBox();
    testScroll();
    testKeys();
    testRename();
    testApi();
    testOff();
    testRemoval();
    shutdown();
    if (failures()) printf("%d checks failed\n", failures());
    else
        printf("ok\n");
    return failures() ? 1 : 0;
}
