#!/bin/bash
# Source coverage (clang, llvm-cov) of src/ and include/ by the whole ctest, test by test, in an existing build folder.
#
#   tools/coverage.sh <build> <out> [cmake|run|report]...
#
#   cmake   reconfigure <build> with -fprofile-instr-generate -fcoverage-mapping (the old cache values are kept in <out>/cache.orig)
#   run     run every ctest test with a profile file of its own in <out>/prof, merge them in <out>/all.profdata
#   report  <out>/files.txt (lines, branches, functions per file), <out>/uncovered_functions.txt,
#           <out>/classes.txt (every IG_WIDGET_CLASS and the tests that construct it)
#
# The build folder is not put back: restore its cache by hand (cache.orig has CMAKE_BUILD_TYPE and the flags it had).
set -u
build=$(cd "$1" && pwd)
out=$2
shift 2
repo=$(cd "$(dirname "$0")/.." && pwd)
mkdir -p "$out/prof"
out=$(cd "$out" && pwd)
cap=(systemd-run --user --scope -q -p MemoryMax=4G -p MemorySwapMax=0 nice -n 19)

objects()
{
    find "$build" -maxdepth 1 -type f -executable -name 'igui_*'
}

for step in "$@"; do
    case "$step" in
    cmake)
        [ -f "$out/cache.orig" ] || cp "$build/CMakeCache.txt" "$out/cache.orig"
        cf="-fprofile-instr-generate -fcoverage-mapping"
        "${cap[@]}" cmake -S "$repo" -B "$build" -DCMAKE_CXX_FLAGS="$cf" -DCMAKE_C_FLAGS="$cf" \
            -DCMAKE_EXE_LINKER_FLAGS="-fprofile-instr-generate" > "$out/cmake.log" 2>&1 || exit 1
        ;;
    run)
        rm -f "$out"/prof/*
        "${cap[@]}" ctest --test-dir "$build" -N | sed -n 's/^ *Test *#[0-9]*: //p' > "$out/tests.txt"
        while read -r name; do
            LLVM_PROFILE_FILE="$out/prof/$name-%p-%m.profraw" "${cap[@]}" \
                ctest --test-dir "$build" -R "^$name\$" --timeout 600 > "$out/prof/$name.log" 2>&1 || echo "FAIL $name"
            ls "$out/prof/$name"-*.profraw > /dev/null 2>&1 &&
                llvm-profdata merge -sparse "$out/prof/$name"-*.profraw -o "$out/prof/$name.profdata" &&
                rm -f "$out/prof/$name"-*.profraw
        done < "$out/tests.txt"
        llvm-profdata merge -sparse "$out"/prof/*.profdata -o "$out/all.profdata"
        ;;
    report)
        mapfile -t objs < <(objects)
        args=("${objs[0]}")
        for o in "${objs[@]:1}"; do args+=(-object "$o"); done
        llvm-cov export "${args[@]}" -instr-profile="$out/all.profdata" \
            -ignore-filename-regex='third_party|/usr/|tests/|examples/|_deps|containers|adapters' > "$out/all.json" || exit 1
        python3 "$repo/tools/coverage_report.py" "$repo" "$build" "$out"
        ;;
    *) echo "unknown step $step" >&2; exit 2 ;;
    esac
done
