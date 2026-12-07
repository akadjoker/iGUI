# G1: collapsible panels with a three-dot grip (like QSplitter's collapsible children)

One agent, branch `g1-recolher` from `main`, in this folder. Claude reviews and merges. Asked by the user on 2026-12-07,
for when there is time (after zenc and zenpy are solid): a side panel closes into its splitter handle and opens again,
the handle shows a grip of three dots, as in Qt and in modern web apps.

## The behaviour (the same in the three splitters)
iGUI has three: the retained `Splitter` (`include/igui/widgets/LayoutWidgets.hpp`), the splits of `DockPanel`
(`DockPanel.hpp`) and the immediate `gui.splitter` (`Gui.hpp`). All three get it, through one shared piece of code
for the hit test, the grip drawing and the collapse rule, not three copies.
- **The grip:** three dots centred on the handle, along its length (stacked for a vertical handle, side by side for a
  horizontal one), theme colours for normal and hover; the handle keeps its thickness when its panel is collapsed, so it
  can always be found.
- **Collapse:** a click on the grip (press and release without moving) collapses the panel set as collapsible; a click
  on a collapsed handle opens it at the size it had. Dragging a panel below half of its minimum size snaps it to
  collapsed (QSplitter's rule); dragging out of a collapsed handle opens it. Double click also toggles.
- **Which side:** `setCollapsible(index, bool)` per child (default: none, so nothing changes for current users); a
  DockPanel node collapses towards its outer edge. The immediate API takes a `bool& collapsed` next to the value.
- A short open/close animation (about 120 ms) that tests and a theme option can switch off.
- `collapsedChanged(index, bool)` signal; the cursor shows resize on the handle and a hand on the grip.
- **Persistent:** `WidgetSerializer` and the DockPanel layout save the state and the size to restore; the immediate
  state lives in the Context like the splitter sizes.

## Tests (`tests/`, both modes where it applies)
Click collapses and reopens at the old size; drag past the threshold collapses; drag out reopens; the handle and grip
stay hittable at 0 px panel; save and load keep it (retained and DockPanel); the immediate state persists between
frames; `AllocCounter`: no allocation per frame while idle or dragging; a raster test of the grip in each theme.

## Example
`examples/`: three panels (tools, canvas, timeline) where tools and timeline collapse. Then the animator uses it for
its side docks (a separate bump in the animator, by Claude).

## Rules
- No `std` in new code: `ct`. No RTTI, no exceptions. Comments: almost none, in English. No Portuguese in code.
- No new build folders, no copies of the repository, no worktrees.
- Builds and tests under `systemd-run --user --scope -q -p MemoryMax=4G -p MemorySwapMax=0 nice -n 19 ...`, `-j4`.
- No Co-Authored-By or any Claude attribution in commits. `git add` by file name only. Push the branch, do not merge.
- Keep `tarefas/G1/log.md`; report in Portuguese in `tarefas/G1/report.md`.
