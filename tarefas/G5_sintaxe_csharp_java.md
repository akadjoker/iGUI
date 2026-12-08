# G5: C# and Java syntax in the CodeEditor

One agent, branch `g5-sintaxe` from `main` (after G3 is merged), in this folder. Claude reviews and merges. Asked by
the user on 2026-12-07. zenc is C#, so the editors that open `.cs` files (the zenc studio later, the animator) need
C# coloured as well as C++ is. Java exists (`JavaHighlighter`, `src/Syntax.cpp`) but only as a keyword list. Code
completion is **not** this task: it is G7 (the editor side), and the zenc compiler plugs in later.

## C# (`CSharpHighlighter`, a dedicated class like `CppHighlighter`, extensions `.cs`, `.csx`)
- Keywords and contextual keywords coloured only where they are keywords (`var`, `value`, `get`, `set`, `init`,
  `record`, `when`, `where`, `and`, `or`, `not`, `with`, `nameof`, `async`/`await`...: `var` as a type in
  `var x = 1`, a plain name in `int var = 1`).
- Built-in types (`int`, `uint`, `nint`, `decimal`, `string`, `object`, `dynamic`...), `true`/`false`/`null`.
- Strings: regular, `'c'` chars with escapes, verbatim `@"..."` over several lines (`""` inside), interpolated
  `$"..."` and `$@"..."`/`@$"..."` where the code inside `{...}` is coloured as code (nested braces, `{{` escapes,
  format after `:`), raw string literals `"""..."""` (and `$$"""` with `{{...}}` holes), over several lines.
- Numbers: `0x`, `0b`, `_` separators, suffixes `u`, `l`, `ul`, `f`, `d`, `m`.
- Comments `//`, `/* */`, and `///` doc comments with their XML tags in a softer colour.
- Preprocessor lines (`#region`, `#endregion`, `#if`, `#else`, `#define`, `#nullable`, `#pragma`) coloured; `#region`
  folds to its `#endregion` and shows its name when folded.
- Attributes `[Serializable]`, `[NoAlloc]`, `[MethodImpl(...)]` coloured as attributes (not as an index), generics
  `List<Dictionary<string, int>>` with `<` `>` not taken as operators, `@if` verbatim identifiers as names.
- Outline (`Symbols.hpp`): namespaces (block and file scoped), classes, structs, records, interfaces, enums, methods,
  properties, constructors, operators, local functions; expression-bodied members (`=> ...;`).

## Java (upgrade the existing one)
- Text blocks `"""..."""` over several lines, `@Override` and other annotations, `record`, `sealed`, `permits`,
  `non-sealed`, `var`, `yield`, the `switch` arrow, numbers with `_`, `L`, `f`, `d`, `0b`, Javadoc `/** */` with its
  `@param` tags.
- Outline: records, interfaces, enums, nested classes, constructors, methods with generics and annotations.

## Tests (`tests/`)
One file of each language that holds every form above (take real code: zenc's `tests/` programs for C#) with the
expected token kind per span, checked line by line; multi-line states (a verbatim or raw string or a comment over
lines, an interpolation that opens a verbatim string inside its hole) survive edits in the middle; a line of 100000
characters and a file of 50000 lines highlight with no quadratic slowdown (measure it); a broken file (unclosed
string, `$"{` at the end) never hangs or crashes; `AllocCounter`: no allocation per line in the steady state;
outline of both test files against the expected tree; ASan clean.

## Example
The gallery's code editor stage opens a C# and a Java file next to the C++ one.

## Rules
- No `std` in new code: `ct`. No RTTI, no exceptions. Comments: almost none, in English. No Portuguese in code.
- No new build folders, no copies of the repository, no worktrees.
- Builds and tests under `systemd-run --user --scope -q -p MemoryMax=4G -p MemorySwapMax=0 nice -n 19 ...`, `-j4`.
- No Co-Authored-By or any Claude attribution in commits. `git add` by file name only. Push the branch, do not merge.
- Keep `tarefas/G5/log.md`; report in Portuguese in `tarefas/G5/report.md`.
