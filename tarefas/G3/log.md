# G3 log

- Branch g3-cantos from main at 2d57636.
- build/ was Release, empty CMAKE_CXX_FLAGS / C_FLAGS / linker flags, IGUI_FAIL_ON_SANITIZER_REPORT=ON, clang 18. Original cache kept to restore.
- Coverage tooling: tools/coverage.sh + tools/coverage_report.py (clang source coverage, one profile per ctest test, merged; per file table, uncovered functions, class -> tests). Baseline (Release, 60 ctest tests, src/ and include/igui): lines 77.55% (58713/75708), branches 65.18% (26347/40420), functions 75.66% (4181/5526). Tables in tarefas/G3/coverage_before_files.txt, uncovered_before.txt, classes_before.txt.
- Classes no test constructs (before): ConfirmDialog, HistogramWidget, InfoTile, PlotWidget, StateMachineEditor, Range (abstract). Files at 0%: BuImage.cpp, ChartWidgets.hpp, StateMachineEditor.hpp; IconAtlas.cpp 0.3%.
- Bug 1 (found by tests/test_g3_lifetimes.cpp, testSignalClosures, failed before the fix, LSan too): Signal's move assignment (`= default`) overwrote the destination's slot vector without destroying its closures (leak of every closure of the destination); the move constructor shared state. Fixed in include/igui/widgets/Signal.hpp (assignment disconnects first, slots are taken and the source emptied; a signal that is emitting is not moved from).
- New: tests/LeakRounds.hpp (rounds with the live heap block count from tests/AllocCounter.hpp, now with IGUI_ALLOC_COUNTER_LIVE and --wrap=free, and heapInUseBytes()), tests/test_g3_sweep.cpp (100 widget classes, create/fill/layout/paint/input/disable/hide/destroy per round), tests/test_g3_lifetimes.cpp (13 scenarios incl. everything alive at exit).
- The existing 60 tests are clean in the ASan+UBSan+LSan Debug configuration of build/ (ctest 61/61 with the sweep).
