# G4: a grid of views with fixed layouts and maximise (PaneGrid)

One agent, branch `g4-grelha` from `main` (after G3 is merged), in this folder. Claude reviews and merges. Asked by
the user on 2026-12-07: a layout that fills its whole space with a fixed arrangement of cells (1, 1x2, 2x2, 3x3,
4x4...), where one cell can take the whole area and then go back to the grid. Think of a CCTV multiview or a 3D
editor's quad view, not a form grid.

## The widget
`PaneGrid` (retained, `include/igui/widgets/LayoutWidgets.hpp` or its own header) and `gui.paneGrid` (immediate).
- **Fixed layouts, no gaps:** every layout tiles the whole rect, the cells share it exactly (no rounding gap, no
  overlap; the last row/column takes the remainder). Built in: `1`, `1x2`, `2x1`, `2x2`, `3x3`, `4x4`, `1+3` (one
  big, three stacked on the side), `1+5` (one big, five around it), `1+7`. A layout is plain data (a list of cell
  rects in grid units), so the user can add their own.
- **Panes, not cells:** the widget holds N panes (any widget) with stable ids; the layout decides where the first K
  are shown. Switching 4x4 to 2x2 hides panes 5 to 16 and keeps them alive with their state; going back shows them
  where they were. An empty cell draws a quiet placeholder.
- **Maximise:** double click on a pane's frame or title, a key (`F11` style, configurable, through the G2 actions), or
  `maximise(id)`: that pane takes the whole rect; the same gesture, `Esc` or `restore()` goes back to the grid. A
  short animation (about 150 ms) between the two, through the `Animator`, which tests and a theme option switch off.
- **Swap:** drag a pane's title onto another cell to swap them; the target cell is highlighted while dragging.
- **Draggable separators (an option, `setResizable(bool)` / a flag in the immediate call, off by default):** the
  inner lines of the current layout can be dragged, with the shared handle code of G1 (`detail/SplitterHandle.hpp`:
  hit test, cursor, keyboard focus from G2), not a new copy. A line moves every cell it borders (in 1+5 the big cell
  and its neighbours); dragging the point where two lines cross moves both at once; each cell keeps a minimum size
  (theme value) and a line stops there. Double click on a line resets it to uniform. The positions are kept per
  layout as fractions, so a resize of the window keeps the proportions and switching 2x2 -> 4x4 -> 2x2 gets the 2x2
  lines back. `separatorsChanged` signal.
- **Focus:** the active pane has a theme border; `Ctrl+1..9` focuses a pane, arrows move between neighbours.
- **Signals:** `layoutChanged`, `maximisedChanged(id, bool)`, `activeChanged(id)`, `panesSwapped(a, b)`.
- **Persistent:** `WidgetSerializer` and the window state save the layout, the pane order, the maximised pane and
  the line positions; the immediate state lives in the Context.
- A small toolbar helper (`PaneGridLayoutPicker`): icons of the layouts drawn by the theme, to switch with one click.

## Tests (`tests/`, both modes)
Every built-in layout covers the rect exactly for odd sizes (1x1 px up to 4000 px, and sizes not divisible by the
cell count); switching layouts keeps every pane alive and in place; maximise and restore return the exact rects;
swap by drag; separators: drag, crossing point, minimum size, reset, proportions after a window resize and after a layout round trip, off means not hittable; keyboard focus; save and load; a pane destroyed while maximised returns to the grid; 0 panes and more
panes than cells; `AllocCounter`: no allocation per frame while idle, dragging or animating; ASan clean; a raster
test of each layout and of the picker in every theme.

## Example
A gallery stage: 16 panes (charts, a `VideoCanvas`, a `Canvas` drawing, labels) with the picker on top; double click
maximises. Later the animator may use it for its views (a separate bump, by Claude).

## Rules
- No `std` in new code: `ct`. No RTTI, no exceptions. Comments: almost none, in English. No Portuguese in code.
- No new build folders, no copies of the repository, no worktrees.
- Builds and tests under `systemd-run --user --scope -q -p MemoryMax=4G -p MemorySwapMax=0 nice -n 19 ...`, `-j4`.
- No Co-Authored-By or any Claude attribution in commits. `git add` by file name only. Push the branch, do not merge.
- Keep `tarefas/G4/log.md`; report in Portuguese in `tarefas/G4/report.md`.
