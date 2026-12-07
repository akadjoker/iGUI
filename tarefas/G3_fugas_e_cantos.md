# G3: no leak and no crash in any corner of iGUI

One agent, branch `g3-cantos` from `main` after G2 is merged, in this folder. Claude reviews and merges. The user,
2026-12-07: iGUI has to be perfect; a leak at exit was found by hand (the Animator, the video stage) and not by the
tests. The tests must find the next one. iGUI already has `test_retained_fuzz`, `test_retained_hostile`,
`test_retained_lifetime`, `test_fuzz`, `AllocCounter.hpp` and the sanitizer stage of `tools/check.sh`: measure what
they miss and close it. Every bug found is fixed here, with its test.

## 1. Measure what is never touched
- Line and branch coverage (llvm-cov or gcov) of `src/` by the whole ctest, in the existing `build/` folder with the
  option on and put back after, no new build folder. A table per file in the report: before and after this task.
- Every retained widget class (`IG_WIDGET_CLASS`) and every immediate widget call is listed with the tests that reach
  it. A class or call no test reaches is a hole; this task closes all of them.

## 2. Leaks: every lifetime, counted
- Per widget class: create, show, lay out, paint, use with input, hide, destroy, 1000 times. The allocation count
  (`AllocCounter`) and the live bytes go back to the baseline after each round; LeakSanitizer is clean.
- The lifetimes that leak in real programs: widgets deleted inside their own signal handler (a button that deletes its
  dialog on click), re-parented while hovered or dragged, a window closed during a drag or a popup, a stage switched
  mid-transition and mid-animation, signals connected to an object that is gone, animations, timers and tooltips
  alive at exit, models changed while a view edits a cell, the app shut down with every kind of popup open. Each one a
  test under ASan and LSan, no leak, no use after free.
- `IGUI_FAIL_ON_SANITIZER_REPORT` on for every test in the sanitizer stage, and the SDL2 gallery opened on each stage
  under Xvfb, driven for a few seconds and closed: no report.

## 3. Edge cases, every widget
- Sizes: 0x0, 1x1, negative, huge (100000 px), a parent smaller than its children, a window resized to 0 and back.
- Content: empty text, 1 MB of text in one line, 100000 lines, every Unicode edge (combining marks, emoji sequences,
  right-to-left text, invalid UTF-8, NUL in the middle), empty models, models with 1 million rows (virtualised:
  memory and frame time stay flat), values at the int and float limits, NaN and infinity in sliders, charts and
  numeric inputs.
- Input: events with no widget under the pointer, press in one widget and release in another, two buttons at once,
  key repeat at 1000 Hz, focus moved to a widget being deleted, the DPI scale changed mid-drag, a text paste of 10 MB.
- Themes: every widget drawn in every theme (the raster tests), nothing drawn outside its clip.

## 4. The monkey: many frames, like a user
A test that builds the gallery stages and drives them with random seeded input (clicks, drags, keys, text, wheel,
resizes, stage switches, panel collapses, popups) for 100000 frames per seed, 20 seeds, checking after each frame:
no sanitizer report, the widget tree is consistent (parents and children agree, focus and hover point at live
widgets), allocation count flat while idle, frame time stable. A failing seed is reduced to the shortest event list
that still fails and kept as a test. Runs in the sanitizer stage of `tools/check.sh` with fewer frames, and in full
with an option.

## Rules
- No `std` in new code: `ct`. No RTTI, no exceptions. Comments: almost none, in English. No Portuguese in code.
- No new build folders, no copies of the repository, no worktrees.
- Builds and tests under `systemd-run --user --scope -q -p MemoryMax=4G -p MemorySwapMax=0 nice -n 19 ...`, `-j4`.
- No Co-Authored-By or any AI attribution in commits. `git add` by file name only. Push after every commit; do not merge.
- Keep `tarefas/G3/log.md`; report in Portuguese in `tarefas/G3/report.md`: the coverage before and after, every bug
  found with its test and fix, the monkey's seeds and frames.
