# iGUI

A C++14 GUI toolkit built around a single backend-agnostic drawing engine, with two independent widget APIs on top of it:

- **Immediate mode** (`ig::Context`): widgets are function calls made every frame, and no widget objects outlive the frame.
- **Retained mode** (`ig::retained`): widgets are long-lived objects in a tree, driven by events and signals.

The library never talks to a window system or a GPU directly. It produces a list of draw commands per frame (`ig::DrawData`), and a small `ig::Backend` implementation renders them. Adapters for **SDL2** and **Raylib** are included.

## Features

- **Backend-agnostic rendering.** Widgets emit clipped, textured triangle lists; a backend only has to measure text and render `DrawData`.
- **Anti-aliased rounded clips (retained `DrawList`).** `pushClipRoundedRect(rect, radii)` / `popClip()` clip what follows to a rounded rectangle (radii top-left, top-right, bottom-right, bottom-left; nesting keeps up to `DrawCmd::MaxRoundClips` shapes). Each `DrawCmd` carries its scissor plus `roundClips`; the zen adapter's GL rasteriser (desktop 3.3 and ES 3.0) evaluates the rounded-rect distance in the fragment shader and `SoftRaster` per sample, so the curve is anti-aliased. A backend that cannot do that calls `ClipToRoundClips` to cut the triangles on the CPU (aliased, UVs and colours interpolated), as the SDL2 retained bridge does. `addConvexPolyFilledMultiColor` fills a convex polygon with one colour per vertex (gradient quads). The immediate-mode backends (SDL2, Raylib, OpenGL) do not use the retained `DrawList` and are unchanged.
- **Two widget APIs, one engine.** Pick immediate mode, retained mode, or link both in the same program.
- **Layout that behaves like ImGui's.** `beginGroup`/`endGroup` make a block of widgets one item (the next `sameLine` jumps the whole column, the margin inside is the group's), a line is as tall as its tallest item, and `setNextItemWidth`/`pushItemWidth` size the next item or a block of them.
- **ImGui's label convention.** `"Gravar##ficheiro"` draws `Gravar` but keeps the whole string as the widget id, and `"##so-id"` draws nothing - so two widgets can share their visible text and still own their state, and a numeric field can take no room for a label (which is how the demo writes most of its inputs).
- **Item status after any widget.** `isItemHovered()`, `isItemActive()`, `isItemClicked()`, `isItemEdited()`, `isItemFocused()`, `isItemDisabled()`, `itemRect()` and `itemId()` describe the widget just submitted - the immediate-mode equivalent of `IsItemHovered`/`GetItemRectSize`, so `ui.button("Save"); if (ui.isItemHovered()) ui.tooltip("writes the file");` works.
- **Large retained widget set:** layouts, scroll areas, text inputs, combo boxes, menus, dialogs, tree/property/color widgets, data views, charts, node editor, timeline, audio widgets (e.g. piano roll), thumbnail grid, file dialog, console, dock panels, a side tab bar (the icon rail of an editor and the page it opens, folding to the rail), asset browser, gizmos, automotive-style gauges, and a widget serializer.
- **Built-in code editor** with lexical syntax highlighting (`ig::syntax`), available in both modes. The retained `CodeEditor` also has a completion popup (the language's words, the words of the text, plus whatever the host adds with `setCompletionProvider`: an engine's API, a form's widgets), `symbols()` (classes, methods, functions, imports, found by a scan per language family: braces for C/C++/Java/JavaScript/GLSL, indentation for Python, `function ... end` for Lua, `Function ... End Function` for Blitz, see `Symbols.hpp`), `gotoSymbol`/`reveal`, and a `SymbolOutline` tree that navigates the editor and follows its cursor. The keyboard of a working editor is built in (`CodeEditor::shortcuts()` lists it for a help page): undo/redo with grouped steps, multi-cursor (Ctrl+D, Ctrl+Shift+L, Ctrl+Alt+Up/Down, Alt+click), inline bars for find-as-you-type with case/word/regex flags, replace one or all, go to line and a fuzzy go-to-symbol, go to definition and a jump list (Alt+Left/Right), bookmarks, select line, join lines, matching bracket, case change, block indent, occurrence highlight, minimap, folding, a document formatter (indentation by block levels for Python, by brace depth for C-like languages), signature help while the cursor is inside a call (the host's provider for its API, the text's own functions otherwise, the active parameter marked) and a line of documentation per completion item. Symbols carry the parameter list of a function as written. `ConsoleWidget::entryActivated` reports the line pressed, for a host to turn `file:line:` messages into a jump. A row shows the first lines of its message (`setRowLines`); `setShowDetails` adds an area below the list with the whole text, to select, copy, and activate line by line (`detailActivated`: a frame of a stack trace). `VariableTree` shows the variables of a stopped program in columns: members asked of the host by path when a row opens, the values that changed since the last `refresh()` marked, values copied and edited in place.
- **Charts** in the retained mode: `PlotWidget` and `HistogramWidget` for series over time, and `Chart` (`ChartWidget.hpp`): pie, donut and grouped bars from labels and values (`pie`, `donut`, `bars`, `addSeries`), lines and scatter over an x axis (`plot`, `scatter`, each call one more series; numeric xs or the categories as x; markers on a line up to 60 points), histograms (`hist(samples, bins)`, every series counted over shared equal bins, the edges under the axis), with a title, a legend whose entries hide a category or a series on press, percent and value labels (outside thin slices, with leader lines, kept inside the plot), a 1-2-5 value axis with grid for bars, a tooltip and a highlight for the slice or bar under the mouse, and a colour-blind-safe default palette. The geometry of the last paint is queryable (`hitTest`, `barRect`, `pieCenter`, `legendEntryRect`) so a host or a test can ask what is where. The gallery's "Pie & Bars" and "Lines & Points" tabs show them.
- **Immediate-mode core without the STL.** `igui_core` and the immediate-mode library use the bundled `ct` containers; a build-time check (`cmake/CheckNoStd.cmake`) fails the build if `std::` or STL container headers appear in that code.
- **UTF-8 text**, DPI scaling, and clipboard hooks.
- **Windows and widget state are released on request**: a window the application stops submitting keeps where it was left (so a closed panel comes back where it belongs), which is why `Context::removeWindow` exists for windows opened with generated titles, and `Context::clearWidgetState` for screens whose labels change with the data - per-widget state is kept by id, and those ids are hashes of the labels.
- **Window state saved to an `.ini`** (`Context::setWindowStatePath` / `WidgetApp::setWindowStatePath`), the way ImGui does it: position, size and minimized/maximized state per window, plus the dock layout - which panel sits in which dock region, the region sizes and the tab on top, and the retained dock panels' arrangement - restored on the next run. Desktop targets only: the web and Android builds neither read nor write the file.
- **Embedded default font** (Roboto, or any TTF/OTF you provide), several faces
  in one atlas (different typefaces or the same one at other baked sizes) picked
  with `pushFont`/`popFont`.

## Requirements

| Component | Requirement |
| --- | --- |
| Compiler | C++14 (GCC, Clang, or MSVC) |
| Build system | CMake 3.14 or newer (Ninja recommended) |
| Submodule | [`containers`](https://github.com/akadjoker/containers) in `third_party/containers` |
| zen adapter (optional) | [`zen_plataform`](https://github.com/akadjoker/zen_plataform) a62dd5c or newer, a checkout found by `IGUI_ZEN_PLATFORM_DIR` (default `../zen_plataform`; it is not a submodule, and CMake says so if it is older: `platform_wait_events`, `clipboard_get_primary`) |
| SDL2 backend (optional) | SDL2 development files, found through the `SDL2::SDL2` target or `pkg-config` |
| Raylib backend (optional) | A system-installed Raylib (header and static library) |

The embedded font is fetched at configure time when `IGUI_BUILD_FONT` is on and no `IGUI_FONT_INPUT` is given, so that configuration needs network access.

## Getting the source

The `containers` dependency is a git submodule, so clone recursively:

```sh
git clone --recurse-submodules https://github.com/akadjoker/iGUI.git
```

If you already cloned without it:

```sh
git submodule update --init --recursive
```

The submodule tracks the `main` branch of `containers`. To move it to the latest `main`:

```sh
git submodule update --init --remote --recursive
```

CI always builds against the latest `containers` `main`, and Dependabot opens a pull request daily when the recorded submodule commit falls behind.

CMake stops with a clear error if `third_party/containers` is empty.

Tested against `containers` 63793ca (the submodule pointer) and `zen_plataform` a62dd5c (docs/ROUND11.md). One rule from `containers` 63793ca on: every file of a program has to agree on `NDEBUG`, because that decides whether `ct::HashMap` and `ct::HashSet` keep a table version for their checked iterators (`CT_DEBUG_ITERATORS`): a program that builds the library in Release and one of its own files without `NDEBUG` (to keep `assert`) crashes. The tests that keep `assert` do it through `tests/KeepAsserts.hpp`, which is the way to do it.

## Building

Immediate-mode library, retained widget toolkit, legacy layer, and tests (the defaults):

```sh
cmake -S . -B build -G Ninja -DIGUI_BUILD_RAYLIB_BACKEND=OFF
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

With the SDL2 demos:

```sh
cmake -S . -B build -G Ninja -DIGUI_BUILD_SDL2_DEMO=ON -DIGUI_BUILD_RAYLIB_BACKEND=OFF
cmake --build build --parallel
./build/igui_sdl2_demo
```

### CMake options

| Option | Default | Description |
| --- | --- | --- |
| `IGUI_BUILD_IMMEDIATE` | `ON` | Build the immediate-mode library (`igui::igui`) |
| `IGUI_BUILD_RETAINED` | `ON` | Build the retained widget toolkit (`igui::widgets`) |
| `IGUI_BUILD_LEGACY` | `ON` | Build the older retained compatibility layer (`igui::legacy`) |
| `IGUI_NO_RTTI` | `ON` | Compile every iGUI target with `-fno-rtti` (ignored on MSVC). An application that runs UBSan must build its own code the same way, or turn the check off (`-fno-sanitize=vptr`): mixing iGUI built without RTTI and application code built with it makes the `vptr` check report false "invalid vptr" errors on classes with inline virtual functions |
| `IGUI_BUILD_TESTS` | `ON` | Build and register the test executables |
| `IGUI_BUILD_FONT` | `OFF` | Build the embedded font atlas module (`igui::font`); forced on when a backend is built |
| `IGUI_FONT_INPUT` | empty | TTF/OTF file to embed as the default font (defaults to Roboto Regular) |
| `IGUI_BUILD_SDL2_DEMO` | `OFF` | Build the SDL2 backend (`igui::sdl2`), its demos, and its tests |
| `IGUI_BUILD_RAYLIB_BACKEND` | `ON` | Build the Raylib backend (`igui::raylib`) if Raylib is found |
| `IGUI_BUILD_RAYLIB_DEMO` | `OFF` | Build the Raylib demos |
| `IGUI_BUILD_CODE_EDITOR_DEMO` | `OFF` | Build the immediate-mode code editor demo (requires Raylib) |
| `IGUI_BUILD_BENCH` | `OFF` | Build the headless iGUI-vs-ImGui benchmark (`igui_bench`; needs `IGUI_BUILD_IMMEDIATE`) |
| `IGUI_BUILD_OPENGL_BACKEND` | `OFF` | Build the OpenGL 3.3 core backend (`igui::opengl`; needs `IGUI_BUILD_FONT`) |
| `IGUI_BUILD_COMPARE_GALLERY` | `OFF` | Build the SDL2+OpenGL side-by-side gallery, iGUI against the ImGui demo window |
| `IGUI_BENCH_IMGUI_DIR` | empty | ImGui source tree the benchmark compares against; without it `igui_bench` measures iGUI alone |

## Using iGUI in your project

Add the repository as a subdirectory and link the targets you need:

```cmake
add_subdirectory(iGUI)

target_link_libraries(app PRIVATE igui::igui)                 # immediate mode
target_link_libraries(app PRIVATE igui::widgets)              # retained mode
target_link_libraries(app PRIVATE igui::igui igui::widgets)   # both
```

| Target | Purpose |
| --- | --- |
| `igui::core` | Shared drawing engine: `DrawList`, `DrawData`, `Backend`, colors, math, syntax highlighting |
| `igui::igui` | Immediate-mode `ig::Context` |
| `igui::widgets` | Retained-mode widget toolkit (`ig::retained`) |
| `igui::legacy` | Older retained GUI API, kept for compatibility |
| `igui::font` | Embedded default font and font atlas |
| `igui::sdl2` | SDL2 backend and event translation |
| `igui::raylib` | Raylib backend |

Linking `igui::igui` or `igui::widgets` defines the matching mode switch for you, so you can simply include the umbrella header:

```cpp
#include <igui/All.hpp>
```

### Choosing a mode

The switches `IGUI_IMMEDIATEMODE` and `IGUI_RETAINEDMODE` (each `0` or `1`) control which API `<igui/All.hpp>` exposes. Defining neither exposes everything that was built.

When both are enabled, `IGUI_BOTH_MODES` is set. The types `Theme`, `GradientStop`, and `TimelineTrack` exist in both APIs with different meanings, so the retained API stays inside `ig::retained` instead of being hoisted into `ig::`:

```cpp
ig::Context ctx;                 // immediate
ig::retained::Button button;     // retained
```

See [include/igui/Modes.hpp](include/igui/Modes.hpp) for the full rules.

## Quick start (immediate mode with SDL2)

```cpp
#include <SDL.h>
#include <igui/Gui.hpp>
#include <igui_sdl2/SdlBackend.hpp>

int main(int, char **)
{
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window *window = SDL_CreateWindow("iGUI", SDL_WINDOWPOS_CENTERED,
                                          SDL_WINDOWPOS_CENTERED, 960, 640,
                                          SDL_WINDOW_RESIZABLE);
    SDL_Renderer *renderer = SDL_CreateRenderer(
        window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);

    ig::sdl2::Backend backend(renderer);
    backend.prepareFontAtlas();
    ig::Context ui(backend, &backend.fontAtlas());

    bool running = true, enabled = false;
    float volume = 0.5f;
    uint64_t previous = SDL_GetPerformanceCounter();

    while (running)
    {
        uint64_t now = SDL_GetPerformanceCounter();
        float dt = float(now - previous) / float(SDL_GetPerformanceFrequency());
        previous = now;

        SDL_Event native;
        while (SDL_PollEvent(&native))
        {
            if (native.type == SDL_QUIT)
                running = false;
            ig::Event event;
            if (ig::sdl2::translateEvent(native, event))
                ui.pushEvent(event);
        }

        ui.beginFrame(ig::sdl2::frameInfo(window, dt));
        if (ui.beginWindow("Hello", ig::Rect(80, 60, 320, 200)))
        {
            if (ui.button("Toggle"))
                enabled = !enabled;
            ui.sameLine();
            ui.checkbox("Enabled", enabled);
            ui.sliderFloat("Volume", volume, 0.0f, 1.0f);
            ui.endWindow();
        }
        const ig::DrawData &draw = ui.endFrame();

        SDL_SetRenderDrawColor(renderer, 32, 34, 40, 255);
        SDL_RenderClear(renderer);
        backend.render(draw);
        SDL_RenderPresent(renderer);
    }

    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
}
```

A complete version that exercises almost every immediate-mode widget is in [examples/web/immediate_gallery.cpp](examples/web/immediate_gallery.cpp) - built for the browser by `IGUI_BUILD_WEB` as `igui_web_immediate`, and mirrored for a native window by [examples/raylib_demo/main.cpp](examples/raylib_demo/main.cpp) (`igui_raylib_demo`, needs Raylib). For the retained toolkit, widget by widget, see the staged showcase in [examples/sdl2_original_widgets](examples/sdl2_original_widgets) (`igui_sdl2_original_widgets_demo`, `IGUI_BUILD_SDL2_DEMO=ON`).

## Writing a backend

A backend implements `ig::Backend` ([include/igui/Backend.hpp](include/igui/Backend.hpp)):

```cpp
class Backend
{
public:
    virtual TextMetrics measureText(FontId font, StringView text,
                                    float logicalSize, float dpiScale) = 0;
    virtual bool render(const DrawData &data) = 0;          // must honour each command's clip rect
    virtual String clipboardText();                         // optional
    virtual bool setClipboardText(StringView);              // optional
};
```

The SDL2 ([adapters/sdl2](adapters/sdl2)) and Raylib ([adapters/raylib](adapters/raylib)) adapters are working references.

## Examples

| Example | Target | Description |
| --- | --- | --- |
| [examples/sdl2_demo](examples/sdl2_demo) | `igui_sdl2_demo` | Immediate-mode widget gallery |
| [examples/sdl2_original_widgets](examples/sdl2_original_widgets) | `igui_sdl2_original_widgets_demo` | Retained-mode showcase, organized in stages (basic, controls, scroll, inputs, menus, dialogs, dock, properties) |
| [examples/sdl2_legacy_gui_demo](examples/sdl2_legacy_gui_demo) | `igui_sdl2_legacy_gui_demo` | Legacy compatibility layer (supports `--smoke` for headless checks) |
| [examples/raylib_demo](examples/raylib_demo) | `igui_raylib_demo` | Immediate-mode demo on Raylib |
| [examples/raylib_dock_demo](examples/raylib_dock_demo) | `igui_raylib_dock_demo` | Docking layout on Raylib |
| [examples/code_editor_demo](examples/code_editor_demo) | `igui_code_editor_demo` | Immediate-mode code editor |

The retained SDL2 demo is built with AddressSanitizer enabled on GCC and Clang.

### Web gallery

Both widget APIs also build to WebAssembly with Emscripten. The galleries run in the browser on SDL2's Emscripten port and are published to GitHub Pages by `.github/workflows/pages.yml` on every push to `main`.

| Page | Target | Content |
| --- | --- | --- |
| `immediate.html` | `igui_web_immediate` | Immediate-mode widgets in ten sections: basic, inputs, lists and tables, layout, windows and dialogs, menus and submenus, icon buttons, a synth voice with knobs and a mixer desk of faders, a 3D transform gizmo that draws the object it moves, code editor |
| `retained.html` | `igui_web_retained` | The retained-mode stages - basic widgets, controls, gadgets, galleries, gizmos (2D and the same 3D modes), toolbars, dock panels, node editor, timeline and file dialog |
| `index.html` | | Page with a tab for each gallery (`web/index.html`) |

To build locally, activate an Emscripten SDK and run:

```sh
emcmake cmake -S . -B build-web -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DIGUI_BUILD_WEB=ON -DIGUI_BUILD_TESTS=OFF -DIGUI_BUILD_LEGACY=OFF -DIGUI_BUILD_RAYLIB_BACKEND=OFF
cmake --build build-web --target igui_web_immediate igui_web_retained
cp web/index.html build-web/
python3 -m http.server -d build-web 8000
```

The file dialog in the retained gallery browses the in-browser virtual filesystem, not the visitor's disk.

## Project layout

```
include/igui/            Public headers (core, immediate mode, legacy)
include/igui/widgets/    Retained widget toolkit headers
src/                     Core, immediate-mode, and legacy sources
src/widgets/             Retained widget toolkit sources
adapters/sdl2/           SDL2 backend
adapters/raylib/         Raylib backend
examples/                Demo applications
tests/                   Test executables (run through CTest)
bench/                   Headless iGUI-vs-ImGui benchmark (opt-in)
third_party/             containers (submodule) and stb headers
cmake/                   Build helper scripts
```

## Testing

```sh
ctest --test-dir build --output-on-failure
```

Registered tests: `igui_core`, `igui_widget_gallery`, `igui_both_modes`, `igui_original_widgets`, plus `igui_font` and `igui_sdl2` when those modules are built. Continuous integration builds and tests both the immediate-mode and retained configurations on every push and pull request.

## Benchmark

`bench/` measures the same widget scenes through the immediate-mode `Context` and
through ImGui, headless, and reports microseconds per frame, emitted geometry and
draw calls for both. It is opt-in:

```sh
cmake -S . -B build -G Ninja -DIGUI_BUILD_BENCH=ON -DIGUI_BENCH_IMGUI_DIR=/path/to/imgui
cmake --build build --target igui_bench
./build/igui_bench --scene=gallery --blocks=10 --frames=800
```

See [bench/README.md](bench/README.md) for the scenes, the measured results,
where iGUI's time goes, and the widget-by-widget parity notes.

## Side-by-side gallery (iGUI vs the ImGui demo window)

`examples/compare_gallery/` puts the real ImGui demo (`ShowDemoWindow()`) in one
panel and the same demo rewritten with iGUI in the other, in one SDL2 + OpenGL 3.3
window, and shows each side's submit/render/GPU time as it runs:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DIGUI_BUILD_COMPARE_GALLERY=ON -DIGUI_BUILD_SDL2_DEMO=ON \
  -DIGUI_BUILD_OPENGL_BACKEND=ON -DIGUI_BUILD_FONT=ON \
  -DIGUI_BENCH_IMGUI_DIR=/path/to/imgui
cmake --build build --target igui_compare_gallery
./build/examples/compare_gallery/igui_compare_gallery            # window
./build/examples/compare_gallery/igui_compare_gallery --hidden --frames=200
./build/examples/compare_gallery/igui_compare_gallery --open-all  # everything expanded
```

Both panels draw the same UI: the iGUI side builds its theme from the ImGui
default style (13px font, 19px items, 4px spacing, the same header colour, and
the same window layout - a numbers strip on top, a titled, scrollable demo window
below), so a row on the left lines up with the same row on the right and the two
timings measure the same work. Both sides also draw with the same font: the
gallery loads `misc/fonts/ProggyClean.ttf` from the ImGui tree with
`ig::FontAtlas(fontData, ...)` (change it with `-DIGUI_GALLERY_FONT=...`, or pass
`--font=FILE`), because a vector font asked for the same size comes out smaller
and lighter than the pixel font the demo uses, and the comparison would then be
of glyphs instead of libraries. The demo's "Fonts" section also shows more faces
than the panel's: `-DIGUI_GALLERY_FONT_DIR=...` (or `--fonts-dir=DIR`) points at
`misc/fonts` in the ImGui tree, and both sides load the same list - the iGUI all
in one atlas (`ig::FontAtlas::loadFont`, switched with `pushFont`), the ImGui one
per `AddFontFromFileTTF`.

[iGUI vs the ImGui demo](examples/compare_gallery/GAPS.md) surveys what the demo
has and the immediate-mode API does not (with a TODO for each gap), and the same
file documents what iGUI has that ImGui's core does not.

## Third-party components

- [containers](https://github.com/akadjoker/containers) (`ct`): container library used by the core and immediate-mode code (git submodule).
- [stb](https://github.com/nothings/stb): `stb_image`, `stb_image_write`, `stb_image_resize2`, `stb_rect_pack`, `stb_truetype`, bundled in `third_party/stb`.
- Roboto Regular: default embedded font, or your own via `IGUI_FONT_INPUT`.

## License

Released under the [MIT License](LICENSE).
