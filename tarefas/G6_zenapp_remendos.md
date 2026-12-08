# G6: ZenApp on zen_plataform, the loose ends of G2 and G3

One agent, branch `g6-zenapp` from `main`, in this folder. Claude reviews and merges. Asked by the user on 2026-12-08.
Runs **before G5 and G4**. All the user's projects (zenblitz, beats, the animator, the zenc studio) run on `ig::zen::App`
over `../zen_plataform`, so that path comes first: what G2 left compiled and never run, the holes G3 left, all driven
through the real frame loop of the adapter. This is a task of fixes, not of new widgets.

## 1. Input through `window_inject_*`
zen_plataform `0600b90` added the per-window input source (`INPUT_SOURCE_MANUAL`) and `window_inject_mouse_move`,
`_mouse_button`, `_wheel`, `_key`, `_char`, `_text`, `_drop`: the events go through `window_begin_frame` like real ones,
with no X server tricks. iGUI does not use them yet.
- Raise the version check in `CMakeLists.txt` (it asks for `a62dd5c` now) to the one with `window_inject_*` and
  `de50186` (keys lost with ibus while sleeping in `platform_wait_events`), with the same clear message.
- A small test driver, `tests/ZenDriver.hpp`: opens an `ig::zen::App`, sets the window to manual input, and gives
  `move`, `click`, `doubleClick`, `drag`, `wheel`, `key`, `type`, `drop`, `frames(n)`, `find(widget)` (the centre of a
  widget's rect). It runs on the fake backend headless and on the Xvfb of `tools/xvfb-test.sh`, both registered with
  `igui_add_window_test`, never on the user's display.
- Check with it that the zen adapter delivers each event in the right frame: a click is one click, a key with
  `Ctrl` held makes no text, a double click is one, a wheel step scrolls once, a drop of N paths reaches
  `WidgetApp` with the N paths (UTF-8, spaces), text typed between two frames is not lost or doubled.

## 2. What G2 left compiled and not run
- The G2 work through ZenApp, with the driver: the shared `Action` shortcuts (window scope and focus scope, a
  shortcut that is also text in a `TextInput`), Tab and `setTabOrder` with the splitter handles of the three
  splitters, Enter/Space and arrows on a focused handle, grapheme Backspace/Delete/arrows and Ctrl+Z/Ctrl+Shift+Z/Ctrl+Y
  in `TextInput`, `TextEdit` and the immediate `inputText`, the saved layout keeping hidden panels.
- **IME:** `EVENT_TEXT_EDIT` reaches `WidgetApp::feedPreEdit` (retained) and `Event::textEditing` (immediate) through
  ZenApp. The composition is drawn underlined at the cursor in `TextEdit` (multiline, wrapped, scrolled) and in the
  immediate multiline field, as it already is in `TextInput` and `inputText`; committing, cancelling and moving the
  focus during a composition leave no pre-edit behind. There is no `window_inject_*` for `EVENT_TEXT_EDIT`: test the
  ZenApp path by feeding the platform event to the adapter's event handler, and if a clean seam needs a call in
  zen_plataform, **do not change that repo**: write what is needed in the report.
- ZenApp calls `window_text_input_start` once at creation and never `window_set_text_input_rect`: the candidate window
  of the input method must follow the caret (`window_set_text_input_rect` whenever it moves, in every text widget and
  after a scroll), and text input is started when a text widget takes the focus and stopped when none has it.
- The three zen examples (`examples/zen_widgets`, `zen_windows`, `zen_plot`) build and run for a few seconds on the Xvfb
  and the fake backend with no sanitizer report, with a screenshot of each saved in `tarefas/G6/` (GL and software).

## 3. What G3 left uncovered (`tarefas/G3/uncovered_after.txt`)
With the driver, through ZenApp, the paths an application uses:
- File dialogs: open, save, choose folder, choose and close, cancel, a name typed, overwrite asked, on a temporary
  directory made by the test (never the user's home), with names in UTF-8 and with spaces.
- The popups of the date picker (`CalendarPopup_`), the colour picker and the property grid combo: open, choose with
  mouse, wheel and keys, close with `Esc` and by a click outside.
- `DockPanel`: drop a dragged panel on each target (sides, centre, tabs, a floating window when there is more than
  one window), and the layout saved and restored after it.
- The remaining functions of the list that these reach; the rest stays listed in the report with the reason.

## 4. Small ones
- The legacy `IconAtlas` does not draw the 7 icons after `Magnet` (`MarkIn` ... `Eyedropper`): draw them, with a raster
  test.
- The monkey seeds of the last three G3 failures (code editor, timeline, property grid) were not saved: reproduce
  them through the monkey or the driver and save the reduced `tests/monkey_seeds/*.events`.
- raylib has no composition events: out of this task, leave it noted in the report.

## Tests
Everything above in ctest, on the fake backend and on the Xvfb; `AllocCounter`: no allocation per idle frame in the
driver runs; ASan and UBSan clean; the whole suite passes as before (list any test that already failed on `main`).

## Rules
- No `std` in new code: `ct`. No RTTI, no exceptions. Comments: almost none, in English. No Portuguese in code.
- Do not change `../zen_plataform` or any other repository; what it lacks goes in the report.
- Never inject input or open windows on the user's display: fake backend or `tools/xvfb-test.sh` only.
- No new build folders, no copies of the repository, no worktrees.
- Builds and tests under `systemd-run --user --scope -q -p MemoryMax=4G -p MemorySwapMax=0 nice -n 19 ...`, `-j4`.
- No Co-Authored-By or any Claude attribution in commits. `git add` by file name only. Push the branch, do not merge.
- Keep `tarefas/G6/log.md`; report in Portuguese in `tarefas/G6/report.md`.
