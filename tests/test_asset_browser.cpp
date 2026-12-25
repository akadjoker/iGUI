// AssetBrowser as a project panel: the keys, several items selected, renaming in place, the filter, the context menu, dragging an item
// out, real thumbnails, and items or the browser removed inside its signals. ASSET_SHOT=<file.ppm> writes a picture.
#include "RasterScreen.hpp"

#include <igui/widgets/AssetBrowser.hpp>
#include <igui/widgets/WidgetSerializer.hpp>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

using namespace rh;

namespace
{
size_t gAllocs = 0;
}

extern "C" void* __real_malloc(size_t);
extern "C" void* __real_calloc(size_t, size_t);
extern "C" void* __real_realloc(void*, size_t);
extern "C" void* __wrap_malloc(size_t n)
{
    ++gAllocs;
    return __real_malloc(n);
}
extern "C" void* __wrap_calloc(size_t a, size_t b)
{
    ++gAllocs;
    return __real_calloc(a, b);
}
extern "C" void* __wrap_realloc(void* p, size_t n)
{
    ++gAllocs;
    return __real_realloc(p, n);
}

namespace
{

constexpr float kX = 20.0f, kY = 10.0f;

class Target : public Widget
{
public:
    int got = 0;
    String what; // (the payload names the item in its type)
    bool acceptsDrop(const DragPayload& p) override
    {
        return !p.type.empty();
    }
    void onDropReceive(const DragPayload& p) override
    {
        ++got;
        what = p.type;
    }
};

// 400 x 300 at (20, 10), thumbnails of 64: five columns, cells of 72 x 86
struct Stage
{
    Screen s;
    AssetBrowser* o = nullptr;
    int selects = 0, opens = 0, sets = 0, menus = 0, renames = 0, parents = 0;
    int menuIdx = -2;
    String picked, opened, named;

    explicit Stage(int count = 12)
            : s(600.0f, 340.0f)
    {
        o = s.h.root()->createChild<AssetBrowser>();
        for (int i = 0; i < count; ++i)
        {
            char name[32];
            snprintf(name, sizeof name, "%s%02d", i % 3 == 0 ? "rock" : "tree", i);
            o->addItem({ name, i == 0 ? AssetType::Folder : AssetType::Image });
        }
        s.h.frames(2);
        o->setRect({ kX, kY, 400.0f, 300.0f });
        s.h.frames(2);
    }
    void listen()
    {
        o->onSelect.connect([this](AssetItem it) { ++selects; picked = it.name; });
        o->onOpen.connect([this](AssetItem it) { ++opens; opened = it.name; });
        o->selectionSetChanged.connect([this]() { ++sets; });
        o->onContextMenu.connect([this](int i, float, float) { ++menus; menuIdx = i; });
        o->itemRenamed.connect([this](int, const String& n) { ++renames; named = n; });
        o->parentRequested.connect([this]() { ++parents; });
    }
    static float gridX(int i)
    {
        return kX + 8 + (i % 5) * 78 + 36;
    }
    static float gridY(int i)
    {
        return kY + 28 + (i / 5) * 92 + 32;
    }
    static float listY(int i)
    {
        return kY + 28 + i * 22 + 11;
    }
    void click(int i, bool ctrl = false, bool shift = false, int button = 0)
    {
        s.h.frames(40); // (no double click)
        s.h.io().keyCtrl = ctrl;
        s.h.io().keyShift = shift;
        s.h.click(listMode ? kX + 100 : gridX(i), listMode ? listY(i) : gridY(i), button);
        s.h.io().keyCtrl = s.h.io().keyShift = false;
        s.h.frames(1);
    }
    bool listMode = false;
    void list()
    {
        o->setViewMode(AssetBrowser::ViewMode::List);
        listMode = true;
        s.h.frames(1);
    }
    bool is(const ct::Vector<int>& want) const
    {
        ct::Vector<int> have;
        o->selectedItems(have);
        if (have.size() != want.size()) return false;
        for (size_t i = 0; i < want.size(); ++i)
            if (have[i] != want[i]) return false;
        return true;
    }
};

void testAsBefore()
{
    Stage st;
    AssetBrowser* o = st.o;
    int selects = 0, opens = 0;
    o->onSelect.connect([&](AssetItem) { ++selects; });
    o->onOpen.connect([&](AssetItem) { ++opens; });
    st.click(1);
    check(o->selected() == 1 && selects == 1 && opens == 0, "a click selects");
    st.s.h.click(Stage::gridX(1), Stage::gridY(1));
    check(selects == 2 && opens == 1, "a second click opens");
    st.click(2, true);
    check(o->selected() == 2 && st.is({ 2 }), "ctrl selects one without multi");
    st.s.h.frames(40);
    st.s.h.click(Stage::gridX(13), Stage::gridY(13));
    check(o->selected() == 2 && selects == 3, "empty space keeps the selection");
    st.click(5, false, false, 1);
    check(o->selected() == 2 && selects == 3, "a right press with nothing listening does nothing");
    st.s.h.key(Key::F2);
    check(!o->isRenaming(), "no renaming unless enabled");
}

void testKeys()
{
    Stage st;
    AssetBrowser* o = st.o;
    st.s.h.key(Key::Right);
    st.listen();
    st.click(0);
    st.s.h.key(Key::Right);
    check(o->selected() == 1 && st.picked == "tree01", "right");
    st.s.h.key(Key::Down);
    check(o->selected() == 6, "down a row");
    st.s.h.key(Key::Left);
    st.s.h.key(Key::Up);
    check(o->selected() == 0, "left, up");
    st.s.h.key(Key::End);
    check(o->selected() == 11, "end");
    st.s.h.key(Key::Home);
    check(o->selected() == 0, "home");
    st.s.h.key(Key::PageDown);
    check(o->selected() == 10, "page down stays in the column");
    st.s.h.key(Key::PageUp);
    check(o->selected() == 0, "page up");
    const int selects = st.selects;
    st.s.h.key(Key::Up);
    check(o->selected() == 0 && st.selects == selects, "no signal when nothing moves");
    st.s.h.key(Key::Return);
    check(st.opens == 1 && st.opened == "rock00", "enter opens");
    st.s.h.key(Key::Backspace);
    check(st.parents == 1, "backspace asks for the parent");

    st.list();
    st.s.h.key(Key::Down);
    check(o->selected() == 1, "list down");
    st.s.h.key(Key::Right);
    check(o->selected() == 1, "list has no columns");
    st.s.h.key(Key::End);
    st.s.h.key(Key::Up);
    check(o->selected() == 10, "list end, up");
}

void testSetters()
{
    Stage st(100);
    AssetBrowser* o = st.o;
    st.listen();
    o->setSelected(3);
    check(o->selected() == 3 && st.selects == 0 && o->isItemSelected(3), "setSelected, no signal");
    o->setSelected(999);
    check(o->selected() == -1 && st.is({}), "a bad index selects none");
    check(o->item(-1) == nullptr && o->item(100) == nullptr && o->item(2)->name == "tree02", "item");
    o->setSelected(5);
    o->setItem(5, { "new", AssetType::Mesh });
    check(o->item(5)->name == "new" && o->item(5)->selected, "setItem keeps the selection");
    o->setItem(-4, { "x" });
    o->removeItem(500);
    o->removeItem(2);
    check(o->itemCount() == 99 && o->selected() == 4, "removing before moves the selection");
    o->removeItem(4);
    check(o->selected() == -1 && st.is({}), "removing the selected one");
    const float nan = NAN, inf = INFINITY;
    o->setItemTexture(0, handle(7), { nan, 0, inf, 1 }, nan, inf);
    check(o->item(0)->thumbAspect == 1.0f && o->item(0)->thumbUv.w == 1.0f, "bad texture rect");
    o->setItemTexture(0, handle(7), { 0, 0, 1, 1 }, 200, 100);
    check(o->item(0)->thumbAspect == 2.0f, "aspect from the size");
    o->setItemTexture(-1, handle(7));
    o->setThumbSize(nan);
    st.s.h.frames(1);
    o->setThumbSize(inf);
    st.s.h.frames(1);
    o->setThumbSize(64);
    o->scrollToItem(97);
    st.s.h.frames(1);
    // the last row is at the bottom: a click there hits it
    st.s.h.frames(40);
    st.s.h.click(Stage::gridX(95), kY + 300 - 8 - 6 - 40);
    check(o->selected() == 95, "scrollToItem shows the last row");
    o->scrollToItem(0);
    o->scrollToItem(-1);
    st.click(0);
    check(o->selected() == 0, "scrollToItem back to the first");
    st.s.h.key(Key::End);
    st.s.h.frames(40);
    st.s.h.click(Stage::gridX(95), kY + 300 - 8 - 6 - 40);
    check(o->selected() == 95, "the keys scroll");
    o->setSelectedItems({ 7, 3 });
    check(st.is({ 7 }), "one item without multi");
    o->selectAll();
    check(st.is({ 7 }), "selectAll needs multi");
    o->clearItems();
    check(o->itemCount() == 0 && o->selected() == -1, "clear");
    st.s.h.key(Key::Down);
    st.s.h.frames(1);
}

void testMulti()
{
    Stage st;
    AssetBrowser* o = st.o;
    o->setMultiSelect(true);
    st.listen();
    st.click(1);
    check(st.is({ 1 }) && st.sets == 1 && st.selects == 1, "one");
    st.click(3, true);
    check(st.is({ 1, 3 }) && st.sets == 2, "ctrl adds");
    st.click(3, true);
    check(st.is({ 1 }), "ctrl takes away");
    st.click(6, false, true);
    check(st.is({ 3, 4, 5, 6 }), "shift from the last ctrl click");
    st.s.h.key(Key::Right, true);
    check(st.is({ 3, 4, 5, 6, 7 }), "shift with a key");
    st.s.h.key(Key::Escape);
    check(st.is({}) && o->selected() == -1, "escape");
    st.s.h.key(Key::A, false, true);
    check(st.is({ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 }), "ctrl+a");

    o->setSelectedItems({ 2, 4 });
    const int sets = st.sets;
    st.s.h.frames(40);
    st.s.h.moveTo(Stage::gridX(2), Stage::gridY(2));
    st.s.h.down();
    check(st.is({ 2, 4 }), "a press on a selected item keeps the set");
    st.s.h.up();
    check(st.is({ 2 }) && st.sets == sets + 1, "its release selects only it");

    // a box from the empty space over items 7, 8 (row 1)
    st.s.h.frames(40);
    st.s.h.moveTo(Stage::gridX(13), Stage::gridY(13));
    st.s.h.down();
    st.s.h.moveTo(Stage::gridX(7), Stage::gridY(7));
    check(o->isItemSelected(7) && o->isItemSelected(8), "box");
    st.s.h.up();
    check(o->isItemSelected(7) && !o->isItemSelected(2) && !o->isItemSelected(6), "box replaces the set");
    st.s.h.frames(40);
    st.s.h.click(Stage::gridX(13), Stage::gridY(13));
    check(st.is({}), "a click on the empty space selects none");

    o->setSelectedItems({ 1 });
    st.s.h.moveTo(Stage::gridX(13), Stage::gridY(13));
    st.s.h.down();
    st.s.h.moveTo(Stage::gridX(7), Stage::gridY(7));
    st.s.h.key(Key::Escape);
    st.s.h.up();
    check(st.is({ 1 }), "escape gives the box up");

    o->setMultiSelect(false);
    ct::Vector<int> set;
    o->selectedItems(set);
    check(set.size() <= 1, "off leaves one");
}

void testFilterAndRename()
{
    Stage st;
    AssetBrowser* o = st.o;
    o->setMultiSelect(true);
    st.listen();
    o->setFilter("ROCK"); // 0 3 6 9
    st.s.h.frames(1);
    st.click(1);
    check(o->selected() == 3 && st.picked == "rock03", "indices stay those of the items");
    st.s.h.key(Key::Right);
    check(o->selected() == 6, "keys walk what is shown");
    st.s.h.key(Key::A, false, true);
    check(st.is({ 0, 3, 6, 9 }), "ctrl+a takes what is shown");
    st.s.h.key(Key::F2);
    check(!o->isRenaming(), "F2 off");
    o->setRenameEnabled(true);
    st.s.h.key(Key::F2);
    check(o->isRenaming(), "F2");
    st.s.h.type("stone");
    st.s.h.key(Key::Return);
    check(!o->isRenaming() && st.renames == 1 && st.named == "stone" && o->item(6)->name == "stone", "renamed");
    st.s.h.frames(1);
    st.s.h.key(Key::End);
    check(o->selected() == 9, "the renamed item left the filter, the keys go on");
    o->beginRename(9);
    st.s.h.type("x");
    st.s.h.key(Key::Escape);
    check(!o->isRenaming() && st.renames == 1 && o->item(9)->name == "rock09", "escape");
    o->beginRename(9);
    st.s.h.type("boulder");
    st.click(0);
    check(!o->isRenaming() && st.renames == 2 && o->item(9)->name == "boulder", "a click elsewhere keeps the name");
    o->beginRename(6); // hidden by the filter
    check(!o->isRenaming(), "a hidden item is not renamed");
    o->beginRename(99);
    o->beginRename(-1);
    o->beginRename(0);
    o->removeItem(0);
    check(!o->isRenaming() && st.renames == 2, "removing the item closes the field");
    o->setFilter("");
    o->beginRename(2);
    o->clearItems();
    st.s.h.frames(2);
    check(!o->isRenaming() && st.renames == 2, "clear closes the field");
}

void testContextAndDrag()
{
    Stage st;
    AssetBrowser* o = st.o;
    st.listen();
    st.click(2, false, false, 1);
    check(st.menus == 1 && st.menuIdx == 2 && o->selected() == 2 && st.selects == 1, "right press selects then asks");
    st.click(13, false, false, 1);
    check(st.menus == 2 && st.menuIdx == -1 && o->selected() == -1, "empty space");
    o->setMultiSelect(true);
    o->setSelectedItems({ 1, 3 });
    st.click(3, false, false, 1);
    check(st.menuIdx == 3 && st.is({ 1, 3 }), "a right press on a selected item keeps the set");

    Target* t = st.s.h.root()->createChild<Target>();
    st.s.h.frames(1);
    t->setRect({ 440.0f, 10.0f, 150.0f, 150.0f });
    o->setDragPayload([](int i)
            {
                DragPayload p;
                char type[32];
                snprintf(type, sizeof type, "asset%d", i);
                p.type = type;
                return p;
            });
    st.s.h.frames(40);
    st.s.h.moveTo(Stage::gridX(3), Stage::gridY(3));
    st.s.h.down();
    st.s.h.moveTo(Stage::gridX(3) + 20, Stage::gridY(3));
    st.s.h.moveTo(500, 80);
    st.s.h.up();
    check(t->got == 1 && t->what == "asset3", "an item is dropped on another widget");
    check(st.is({ 1, 3 }), "dragging keeps the set");
}

void testRemovedInHandlers()
{
    const char* names[] = { "onSelect", "onOpen", "selectionSetChanged", "onContextMenu", "itemRenamed", "parentRequested", "onSelect by a key",
        "onSelect by a right press" };
    for (int multi = 0; multi < 2; ++multi)
        for (int gone = 0; gone < 2; ++gone)
            for (int k = 0; k < 8; ++k)
            {
                if (k == 2 && !multi) continue;
                Stage st;
                AssetBrowser* o = st.o;
                o->setMultiSelect(multi != 0);
                o->setRenameEnabled(true);
                int ran = 0;
                auto act = [&st, &ran, o, gone]()
                {
                    if (ran++) return;
                    if (gone) st.s.h.root()->removeChild(o);
                    else
                        o->clearItems();
                };
                if (k == 6) st.click(1);
                if (k == 0 || k == 6 || k == 7) o->onSelect.connect([act](AssetItem) { act(); });
                if (k == 1) o->onOpen.connect([act](AssetItem) { act(); });
                if (k == 2) o->selectionSetChanged.connect(act);
                if (k == 3 || k == 7) o->onContextMenu.connect([act](int, float, float) { act(); });
                if (k == 4) o->itemRenamed.connect([act](int, const String&) { act(); });
                if (k == 5) o->parentRequested.connect(act);
                if (k == 0 || k == 2) st.click(1);
                if (k == 1) st.click(1), st.s.h.click(Stage::gridX(1), Stage::gridY(1));
                if (k == 3 || k == 7) st.click(1, false, false, 1);
                if (k == 4)
                {
                    st.click(1);
                    st.s.h.key(Key::F2);
                    st.s.h.type("z");
                    st.s.h.key(Key::Return);
                }
                if (k == 5) st.click(1), st.s.h.key(Key::Backspace);
                if (k == 6) st.s.h.key(Key::Right);
                st.s.h.frames(3);
                char what[96];
                snprintf(what, sizeof what, "%s%s from %s", multi ? "multi, " : "", gone ? "browser removed" : "clearItems()", names[k]);
                check(ran >= 1, what);
            }
}

void testSerializer()
{
    Stage st;
    WidgetSerializer::registerBuiltinTypes();
    Widget* holder = st.s.h.root()->createChild<Widget>();
    AssetBrowser* o = holder->createChild<AssetBrowser>();
    o->setMultiSelect(true);
    o->setRenameEnabled(true);
    Widget* target = st.s.h.root()->createChild<Widget>();
    Widget* back = WidgetSerializer::load(WidgetSerializer::save(holder), target);
    AssetBrowser* got = back && !back->children().empty() ? widget_cast<AssetBrowser>(back->children()[0]) : nullptr;
    check(got && got->multiSelect() && got->renameEnabled() && got->children().empty(), "the options are saved");
}

void testNoAllocationPerFrame()
{
    for (int mode = 0; mode < 4; ++mode)
    {
        Stage st(10000);
        AssetBrowser* o = st.o;
        if (mode & 1) st.list();
        o->setMultiSelect(true);
        if (mode & 2) o->setFilter("tree");
        o->setSelectedItems({ 1, 2, 4 });
        st.s.h.moveTo(100, 100);
        st.s.h.frames(20);
        const size_t before = gAllocs;
        st.s.h.frames(20);
        char what[96];
        snprintf(what, sizeof what, "no allocation per frame, mode %d (%zu)", mode, gAllocs - before);
        check(gAllocs == before, what);
    }
}

void picture()
{
    const char* path = getenv("ASSET_SHOT");
    if (!path) return;
    {
        Stage st;
        AssetBrowser* o = st.o;
        o->setPath("res://props");
        o->setMultiSelect(true);
        o->setRenameEnabled(true);
        st.s.useDynamicPage();
        static unsigned char px[64 * 64 * 4];
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x)
            {
                unsigned char* p = px + (y * 64 + x) * 4;
                p[0] = static_cast<unsigned char>(x * 4);
                p[1] = static_cast<unsigned char>(y * 4);
                p[2] = ((x / 8 + y / 8) & 1) ? 220 : 60;
                p[3] = 255;
            }
        const TextureHandle tex = st.s.h.app.uploadTexture(px, 64, 64);
        o->setItemTexture(1, tex, { 0, 0, 1, 1 }, 200, 100);
        o->setItemTexture(2, tex, { 0, 0, 1, 1 }, 100, 200);
        o->setSelectedItems({ 1, 2, 7 });
        o->beginRename(7);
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
}

} // namespace

int main()
{
    testAsBefore();
    testKeys();
    testSetters();
    testMulti();
    testFilterAndRename();
    testContextAndDrag();
    testRemovedInHandlers();
    testSerializer();
    testNoAllocationPerFrame();
    picture();
    shutdown();
    printf(failures() ? "asset browser: %d FAILED\n" : "asset browser: ok\n", failures());
    return failures() ? 1 : 0;
}
