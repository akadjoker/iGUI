# G3 log

- Branch g3-cantos from main at 2d57636.
- build/ was Release, empty CMAKE_CXX_FLAGS / C_FLAGS / linker flags, IGUI_FAIL_ON_SANITIZER_REPORT=ON, clang 18. Original cache kept to restore.
- Coverage tooling: tools/coverage.sh + tools/coverage_report.py (clang source coverage, one profile per ctest test, merged; per file table, uncovered functions, class -> tests). Baseline (Release, 60 ctest tests, src/ and include/igui): lines 77.55% (58713/75708), branches 65.18% (26347/40420), functions 75.66% (4181/5526). Tables in tarefas/G3/coverage_before_files.txt, uncovered_before.txt, classes_before.txt.
- Classes no test constructs (before): ConfirmDialog, HistogramWidget, InfoTile, PlotWidget, StateMachineEditor, Range (abstract). Files at 0%: BuImage.cpp, ChartWidgets.hpp, StateMachineEditor.hpp; IconAtlas.cpp 0.3%.
