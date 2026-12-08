# G7: code completion and a better CodeEditor

One agent, branch `g7-editor` from `main` **after G5 is merged** (it needs the C# and Java highlighters and outlines),
in this folder. Claude reviews and merges. Asked by the user on 2026-12-08. The zenc compiler will later be a library
that answers completion, hover, diagnostics and definitions for C#; this task builds everything on the editor's side so
that plugging it in is writing one class, and makes the editor good without it.

## What exists (do not rewrite it)
`CodeEditor` (retained, `include/igui/widgets/CodeEditor.hpp`, `src/widgets/CodeEditor*.cpp`) already has a completion
popup (`CompletionItem` text/detail/doc, `CompletionProvider`, words of the language and of the text, opens after two
letters, `.` or `Ctrl+Space`), `SignatureProvider`, `HoverProvider`, go to definition and to symbol by the outline,
folding, multi-cursor, find/replace with regex, gutter markers (`TextEdit::setMarker`, by line only). The immediate
`Context::codeEditor()` has a keyword-only popup (`CodeEditorCompletion`). The old setters keep working.

## 1. `LanguageService`
One interface per document, `include/igui/LanguageService.hpp`, plain virtual calls, every one optional: completion,
resolve (the documentation of an item asked only when it is selected), signature help, hover, diagnostics, definition,
references, rename, document symbols, formatting. `CodeEditor::setLanguageService(LanguageService*)`; the old provider
setters become a built-in service wrapping them. A request carries an id and the document version; an answer may come
later, from another thread, through the `WidgetApp` post queue, and an answer for an old version or a cancelled request
is dropped. While an answer is pending the popup keeps filtering what it has. A `WordsLanguageService` (the built-in
words, keywords and outline symbols, no compiler) is the default and the example of how to write one.

## 2. Completion
- Item kinds (keyword, type, class, struct, interface, enum, enum member, function, method, constructor, field, property,
  variable, parameter, constant, namespace, module, snippet, file, folder) with icons drawn by the theme.
- `filterText`, `sortText`, `insertText`, a replace range (the whole word around the cursor, also the part after it) and
  additional edits (an `using` added at the top). Commit characters per item (`(`, `.`, `;`): typed while the popup is
  open they accept and are typed.
- Fuzzy match: subsequence, word starts in camelCase, `snake_case` and dots score higher, exact case higher, recently
  accepted items higher; the matched letters drawn bold. `isIncomplete` asks again as the user types.
- Trigger characters per language: `.` for all, `::` and `->` for C++, `@` for Java annotations, `#` for preprocessor
  lines, `<` after a type name in C#, `"` inside `#include`/`using static`.
- The popup: a side panel with the documentation of the selected item (several lines, code blocks and bold kept,
  wrapped), opens above the cursor when there is no room below, never outside the window, width fitted to the items
  up to a theme maximum, scroll bar, mouse click and wheel. Configurable: delay, minimum letters, auto open on or off.
- Without a compiler, the built-in service also gives: the members of the enclosing class after `this.`, the names of
  the outline with their kinds, the words of the other open editors (a shared word index), file paths inside
  `#include "..."`.

## 3. Snippets
`${1:name}`, `$1`, `$0`, the same number in several places edited together, choices `${1|a,b,c|}`, nested placeholders;
`Tab`/`Shift+Tab` move between them, `Esc` or leaving the range ends the snippet; one undo step for the insertion.
Built-in snippets per language (C#: `class`, `prop`, `ctor`, `for`, `foreach`, `if`, `switch`, `try`; C++ and Java the
same set) and snippets added by the host; they are completion items of kind snippet.

## 4. Signature help and hover
Overloads (`1 of 3`, `Up`/`Down` while the popup is open), the active parameter bold, named arguments in C#, nested
calls follow the innermost one. Hover: diagnostics at the point shown first, then the service's documentation.

## 5. Diagnostics
`setDiagnostics(list)`: range, severity (error, warning, info, hint), message, code, source. Wavy underlines, gutter
icons (the current markers kept for the rest), marks on the vertical scroll bar and the minimap, `F8`/`Shift+F8` to the
next/previous, hint drawn as faded text. The ranges follow the edits (`onLinesChanged`) until the next list arrives.
A `DiagnosticsList` view (retained) that lists them for one or more editors and jumps on click.

## 6. Navigation and refactor
`Ctrl+click` and `F12` go to the definition (underline under the pointer while `Ctrl` is held), `Alt+F12` peeks it in
an inline box; `Shift+F12` lists the references; `F2` renames in an inline field, the edits of the service applied as
one undo step, or the occurrences of the word in the file when no service answers.

## 7. Editing
- Auto closing pairs `()`, `[]`, `{}`, `""`, `''` per language (not inside a string or comment for the brackets),
  typing over the closing one, Backspace between an empty pair removes both, a selection is surrounded instead.
- Column selection: `Alt`+drag and `Alt+Shift`+arrows, one cursor per line, typing and pasting on all of them.
- Sticky scroll: the lines of the enclosing namespace, class and method stay at the top while their body scrolls;
  clicking one goes there.
- Bracket pair colours by depth (theme colours, on by an option) and the scope line of the cursor's pair stronger.
- The immediate `codeEditor()` gets the same `LanguageService` for completion (kinds, fuzzy match, documentation), so
  both modes use one popup logic, not two copies.

## Tests (`tests/`)
Each part above with its own cases: late, stale and cancelled answers; a service answering from a thread; fuzzy
ranking on a fixed list; commit characters; replace range and additional edits in one undo; snippets with linked and
nested placeholders and undo; overloads; diagnostics moving with edits above, inside and below them; rename undo;
column selection typing and paste; auto pairs in strings and comments; sticky scroll lines at fixed scroll positions;
raster tests of the popup with documentation, the underlines and sticky scroll in every theme. A 50000-line file:
completion, diagnostics (5000 of them) and sticky scroll with no frame over the current budget (measure it, before and
after). `AllocCounter`: no allocation per idle frame with the popup open and with diagnostics shown. ASan and UBSan
clean. Driven through ZenApp with the G6 driver (`tests/ZenDriver.hpp`) where the keyboard matters.

## Example
The gallery's code editor stage: the C#, Java and C++ files of G5 with the built-in service, a fake service that
answers after 300 ms from a thread with kinds, documentation, overloads and diagnostics, the `DiagnosticsList` under it.

## Rules
- No `std` in new code: `ct`. No RTTI, no exceptions. Comments: almost none, in English. No Portuguese in code.
- No new build folders, no copies of the repository, no worktrees.
- Builds and tests under `systemd-run --user --scope -q -p MemoryMax=4G -p MemorySwapMax=0 nice -n 19 ...`, `-j4`.
- No Co-Authored-By or any Claude attribution in commits. `git add` by file name only. Push the branch, do not merge.
- Keep `tarefas/G7/log.md`; report in Portuguese in `tarefas/G7/report.md`.
