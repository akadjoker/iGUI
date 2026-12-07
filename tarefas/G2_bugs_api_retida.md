# G2: the bugs the G1 review found in the retained API

One agent, branch `g2-retida` from `main` (G1 is merged, 5102a99 or newer), in this folder. Claude reviews and merges.
The overview after G1 found real bugs by running the widgets. Each one is fixed here, in this order, and **each starts
as a failing test** in `tests/` that shows it (the test goes in the same commit as the fix). The animator, coco and
the other consumers use these widgets: a wrong row edited or a shortcut that does nothing is a bug in all of them.

## 1. Models and views keep the right item (wrong data in silence: first)
- `DataGrid`: select B, delete A, and the selection jumps to C. Selection and the cell being edited follow the item,
  not the row number, across insert, remove, move and sort.
- `TreeView` on a `TreeModel`: a renamed node keeps the old name and a new node is not shown. The view updates on
  every model change notification.
- `SortFilterProxyModel`: a row that stops matching the filter after a change stays visible. Re-filter and re-sort
  the changed rows.
- Stable item identity through the model (an id or a persistent index, as Qt's `QPersistentModelIndex`), and change
  notifications (inserted, removed, moved, data changed, reset) that every view handles the same way.

## 2. Shortcuts that run
- `MenuAction::setShortcut("Ctrl+S")` shows the shortcut in the menu but the key does nothing. Make it run.
- An `Action` (the shape of `QAction`): text, icon, shortcut, enabled, checkable and checked, a `triggered` signal,
  added to menus, toolbars and buttons that all follow its state. Shortcut context: window, or only when a given
  widget has focus. One action, one place. Two actions with the same shortcut in the same context is an error
  reported once.

## 3. Keyboard focus
- The G1 splitter handles take focus with Tab: Enter or Space collapses and reopens, the arrows resize. The focused
  handle is drawn as focused.
- A focus order that can be set (`setTabOrder(a, b)`), with the default following the layout.
- Screen readers are out of this task.

## 4. Text editing
- Backspace and Delete remove one whole grapheme cluster: `e` + combining acute (`é` written as two code points), an
  emoji with modifiers, and a flag each go in one key. The cursor also moves by graphemes.
- `Ctrl+Z` and `Ctrl+Shift+Z`/`Ctrl+Y` undo and redo typing in `TextInput` (typing in a row merges into one step, as
  in Qt), with the same history type shared by every text field.
- IME composition: if `zen_plataform` delivers composition (pre-edit) events, show the pre-edit text underlined at the
  cursor. If it does not, write what is missing in the report.

## 5. The saved workspace keeps visibility
- `hidePanel()`, save the layout, restore it: the panel comes back visible. The layout also saves visibility.
- Panels are saved by an id that does not change with the displayed name (renaming a panel or translating the UI
  must not lose its place). Old layout files still load.

## Rules
- No `std` in new code: `ct`. No RTTI, no exceptions. Comments: almost none, in English. No Portuguese in code.
- No new build folders, no copies of the repository, no worktrees.
- Builds and tests under `systemd-run --user --scope -q -p MemoryMax=4G -p MemorySwapMax=0 nice -n 19 ...`, `-j4`.
  Before asking for the merge: all tests in Release, the new tests under ASan and UBSan, and the SDL2 gallery opened
  and closed under Xvfb with no leak.
- No Co-Authored-By or any AI attribution in commits. `git add` by file name only. Push after every commit; do not merge.
- Keep `tarefas/G2/log.md`; report in Portuguese in `tarefas/G2/report.md`: each bug, its test, the fix.
