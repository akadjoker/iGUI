#include "RetainedHarness.hpp"
#include <igui/widgets/DataWidgets.hpp>
#include <igui/widgets/TreePropertyColorWidgets.hpp>

using namespace rh;

static void gridTracksRows()
{
    ListModel model(1);
    model.addRow({"A"});
    model.addRow({"B"});
    model.addRow({"C"});

    Harness h(320, 200);
    auto* grid = h.root()->addChild(new DataGrid());
    grid->setRect({0, 0, 320, 200});
    grid->setModel(&model);
    h.relayout();
    h.click(50, 64);
    check(grid->selectedRow() == 1, "click selects B");
    h.key(Key::Return);
    h.type("!");
    model.removeRow(0);
    check(grid->selectedRow() == 0, "selection follows B when A is deleted");
    h.key(Key::Return);
    check(model.data(model.index(0, 0)) == "B!", "editing follows B when A is deleted");
    check(model.data(model.index(1, 0)) == "C", "the other row is untouched");

    h.key(Key::Return);
    h.type("?");
    model.sort(0, false);
    check(grid->selectedRow() == 1, "selection follows B through sort");
    h.key(Key::Return);
    check(model.data(model.index(1, 0)) == "B!?", "editing follows B through sort");

    const auto id = model.itemId(model.index(1, 0));
    h.key(Key::Return);
    h.type("#");
    model.insertRow(0, {"A"});
    check(grid->selectedRow() == 2, "selection follows B through insert");
    model.moveRow(2, 0);
    check(grid->selectedRows() == ct::Vector<int>{0}, "selection follows B through move");
    check(model.indexForId(id).row() == 0, "the same model ID resolves the moved item");
    h.key(Key::Return);
    check(model.data(model.indexForId(id)) == "B!?#", "editing follows B through insert and move");

    h.key(Key::Return);
    h.type("cancelled");
    model.removeRow(0);
    check(grid->selectedRow() == -1, "removed selection clears");
    check(!model.indexForId(id).isValid(), "removed IDs no longer resolve");
    h.key(Key::Return);
    check(model.data(model.index(0, 0)) == "A", "editing a removed item is cancelled");

}

static void treeTracksChanges()
{
    TreeModel model(1);
    auto* first = model.addRoot({"First"});
    TreeView view;
    int resets = 0;
    model.modelReset.connect([&] { ++resets; });
    view.setModel(&model);
    check(resets == 0, "attaching a view does not reset the model");
    auto* row = view.roots()[0];
    view.setSelectedNode(row);
    model.setData(model.indexFromNode(first), "Renamed");
    check(view.roots()[0]->text() == "Renamed", "model rename updates the label");
    model.addRoot({"Second"});
    check(view.roots().size() == 2, "model insertion adds a visible root");
    check(view.selectedNode() == row, "an unchanged row keeps its selection");
    first->addChild({"Child"});
    check(view.roots()[0]->children().size() == 1, "node insertion adds a visible child");
    auto* child = first->children[0];
    auto* childRow = row->children()[0];
    const auto childId = model.itemId(model.indexFromNode(child));
    view.setSelectedNode(childRow);
    model.moveNode(child, nullptr, 1);
    check(view.roots()[1] == childRow && view.selectedNode() == childRow,
            "moving a node preserves the view item and its selection");
    check(model.indexForId(childId).row() == 1, "tree identity survives reparenting");
    model.removeNode(child);
    check(view.selectedNode() == nullptr && view.roots().size() == 2, "tree removal clears the selection");
    model.clear();
    check(view.roots().empty(), "tree reset clears the view");

}

static void proxyTracksChanges()
{
    ListModel model(2);
    model.addRow({"match", "A"});
    model.addRow({"match", "B"});
    SortFilterProxyModel proxy(&model);
    proxy.setFilterColumn(0);
    proxy.setFilterText("match");
    proxy.sort(1);
    check(proxy.rowCount() == 2, "both rows initially match");
    model.setData(model.index(0, 0), "other");
    check(proxy.rowCount() == 1, "a changed row that fails the filter disappears");
    model.setData(model.index(0, 0), "match");
    check(proxy.rowCount() == 2, "a changed row that passes the filter appears");
    model.setData(model.index(0, 1), "Z");
    check(proxy.data(proxy.index(0, 1)) == "B", "a changed sort key reorders the rows");

    Harness h(320, 200);
    auto* grid = h.root()->addChild(new DataGrid);
    grid->setModel(&proxy);
    grid->setSelectedRow(0);
    const auto id = proxy.itemId(proxy.index(0, 0));
    model.setData(model.index(1, 1), "ZZ");
    check(grid->selectedRow() == 1 && proxy.indexForId(id).row() == 1,
            "selection and identity follow the proxy reorder");
    model.setData(model.index(1, 0), "other");
    check(grid->selectedRow() == -1 && !proxy.indexForId(id).isValid(),
            "a filtered-out row is no longer selected or resolvable");

}

int main()
{
    gridTracksRows();
    treeTracksChanges();
    proxyTracksChanges();
    shutdown();
    return failures() != 0;
}
