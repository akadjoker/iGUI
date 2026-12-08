# G6, round 2: fixes from the review of 24baddf

Same branch `g6-zenapp`, same rules as `G6_zenapp_remendos.md`. Each fix comes with a test that fails before it.
Append to `tarefas/G6/log.md` and `report.md`.

## Must fix
1. **Text typed right after a focus change is lost.** Windows are created with `window_text_input_stop`
   (ZenApp.cpp ~437, ~500) and input is only started in `updateTextInput` after `paint()`. zen_plataform drops
   `EVENT_CHAR` while text input is off (`core_push_char`), so the characters in the same batch as the Tab, click,
   Ctrl+F or Enter that moved the focus are gone (fast typing, slow Debug/ASan frames, several events after
   `platform_wait_events`). Keep text input on by default and only move the rect, or start it in the same event batch
   as the focus change. Test: focus change and `type("abc")` with no `frames()` between them, on fake and Xvfb.
2. **`wantsTextInput()` defaults to false** (Widget.hpp ~855): a widget that overrides `onTextInput` without it, an
   app reading `EVENT_CHAR` through `setEventHook`/`setInputHook`, or an immediate Context without
   `bindImmediateInput` no longer gets text. Text must keep reaching them (item 1 fixes most of it); test each.
3. **CodeEditor find/goto bar:** read-only editor with Ctrl+F gets no text (`wantsTextInput` is `!readOnly_`; make it
   `!readOnly_ || bar_ != Bar::None`); with the bar open the pre-edit is drawn in the document and the candidate rect
   is the document caret: send both to the bar. Single-key shortcuts must not fire while the bar has the keys.
4. **Retained and immediate typing into both** (`bindImmediateInput`, ZenApp.cpp ~717): a retained TextInput keeps the
   focus when the click goes to an immediate field, so each key lands in both. One owner of the keyboard at a time.
   The immediate `textInputRect()` must be offset by the host view's position.
5. **Immediate `codeEditor` and FileDialog fields:** no `textInputRect_`, `preEdit_` not drawn. Do both.
6. **Texture callbacks outlive the App** (ZenApp.cpp ~213-224, ~427-434): clear the upload/update/destroy callbacks
   in `~App`. ASan test: a `ColorPicker` held outside the tree, deleted after `~zen::App`.

## Smaller
- `pump(skipBlocked)` skips `updateTextInput` for windows under a modal: text input stays on there.
- KEY_INSERT missing from the immediate key map (Shift+Insert, Ctrl+Insert).
- Escape clears the pre-edit in the widget while the IME may still be composing: check with the next `EVENT_TEXT_EDIT`.
- `ZenDriver.hpp`: injection and `pump` calls inside `assert`; call them outside and check the result.
- Tests that do not check what the report says: the composition underline (TextEdit, immediate, TextInput), the
  Ctrl test (`window_inject_key` never makes text: go through the adapter's char path), the colour picker wheel and
  keys, the calendar by keys (add day selection with the arrows and Enter if it has none), `AllocCounter` with a
  focused text field and in the dialogs test, the icon raster test checking no pixel spills into the next cell.
- The three monkey seeds are hand-built with fixture stages 20-22 the generator never picks: say so in the report, or
  reduce real ones.
- Report: list the gaps the review found that the report did not (items 3 and 5).
