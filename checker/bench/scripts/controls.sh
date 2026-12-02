#!/bin/sh
# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
# controls.sh SNAPSHOT [CASE] OUT
# Run every control tool on one tree and keep the raw output in OUT/raw:
#   SNAPSHOT alone        the snapshot's tree
#   SNAPSHOT CASE         the snapshot with CASE's fix.patch applied (the case's post side)
# Static controls (on the library translation units of snapshot.tsv):
#   clang-W   Apple clang, curated warnings (02-controls.md)
#   gcc-W     gcc -O2, curated warnings
#   gcc-An    gcc -fanalyzer
#   clang-An  clang --analyze, headers analysed, security.ArrayBound on
#   tidy      clang-tidy bugprone-*, cert-*, clang-analyzer-*, all headers
#   clang-An-max  clang --analyze as clang-An, plus every alpha.* and optin.* checker
#   tidy-max  clang-tidy as tidy, plus concurrency-*, misc-*, performance-*, portability-*
#             (every group that is not style, naming or a coding guideline of one project)
#   The two -max controls are each tool in its widest bug-finding configuration, so that
#   no case is credited to the checker because a tool was run narrowly.
# Runtime controls (the project's own tests at this snapshot, snapshot.tsv "test"):
#   asan-tests ubx-tests tsan-tests   each test built and run under the sanitizer
#   oom-tests  each test under ASan with allocation k failing, k = 1, 2, ... (oomshim.h)
#   fuzz-tests libFuzzer, on the targets a snapshot lists (snapshot.tsv "fuzz", files under
#              snapshots/<id>/fuzz/; back-ported from tld's tests/fuzz, README "libFuzzer"). Each
#              target runs FUZZ_SECONDS (a recorded limit, default 20) from the seeds, seed 1,
#              under ASan and UBSan with Homebrew clang. Leak checking is off for the fuzzer, as libFuzzer
#              advises (a leak in the seeds would end the run before it explores); leaks are the
#              business of the *-tests controls. A corpus replay under source coverage
#              says which windows the fuzzer executed (raw/fuzz-tests/reach.tsv).
# CONTROLS (environment) limits the set, e.g. CONTROLS="clang-W tidy". OOM_BUDGET is the
# time limit in seconds for one test's OOM sweep (a resource limit: how far each sweep
# got is written to OUT/raw/oom-tests/<test>.coverage). Then run normalise.py on OUT.
set -eu
. "$(dirname "$0")/lib.sh"
case $# in
2) SNAP=$1; CASE=""; OUT=$2 ;;
3) SNAP=$1; CASE=$2; OUT=$3 ;;
*) die "usage: controls.sh SNAPSHOT [CASE] OUT" ;;
esac
S=$(snapfile "$SNAP")
TREE=$(cd "$(tree_for "$SNAP" "$CASE")" && pwd -P)
mkdir -p "$OUT/raw" "$OUT/bin"
OUT=$(cd "$OUT" && pwd -P)
# compiled programs and the per-run directories never outlive the script, however it ends
on_exit 'rm -rf "$OUT/bin" "$OUT"/run.*'
CONTROLS=${CONTROLS:-"clang-W gcc-W gcc-An clang-An tidy clang-An-max tidy-max asan-tests ubx-tests tsan-tests oom-tests fuzz-tests"}
FUZZ_SECONDS=${FUZZ_SECONDS:-20}
OOM_BUDGET=${OOM_BUDGET:-120}
if [ -n "$CASE" ]; then echo "$SNAP+$CASE" > "$OUT/label"; else echo "$SNAP" > "$OUT/label"; fi
echo "$SNAP" > "$OUT/snapshot"
echo "$TREE" > "$OUT/tree"
tool_versions > "$OUT/tools"
echo "$CONTROLS" > "$OUT/controls"

INC=""
for d in $(tsvall "$S" include); do INC="$INC -I$d"; done
CFLAGS=$(tsv1 "$S" cflags)
LIBS=$(tsv1 "$S" libs)
TUS=$(tsvall "$S" tu)
if [ -n "$(tsv1 "$S" impl)" ]; then
        tsvall "$S" impl > "$OUT/impl.c"
        TUS="$TUS $OUT/impl.c"
fi

CW="-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wfloat-equal -Wcast-align -Wcast-qual -Wformat=2 -Wnull-dereference -Wmissing-prototypes -Wmissing-variable-declarations -Wstrict-prototypes -Wcomma -Wunreachable-code-aggressive -Wimplicit-fallthrough -Wdouble-promotion"
GW="-O2 -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wfloat-equal -Wnull-dereference -Wformat=2 -Wformat-overflow=2 -Wformat-truncation=2 -Wstringop-overflow=4 -Wuse-after-free=3 -Warray-bounds=2 -Wmissing-declarations -Wduplicated-cond -Wlogical-op -Walloc-zero -Wcast-qual"
TIDY_CHECKS='-*,bugprone-*,cert-*,clang-analyzer-*'
TIDY_MAX_CHECKS='-*,bugprone-*,cert-*,clang-analyzer-*,concurrency-*,misc-*,performance-*,portability-*'

has() { case " $CONTROLS " in *" $1 "*) return 0 ;; *) return 1 ;; esac; }
timed() { # timed NAME CMD...: append CMD's output to raw/NAME.txt, its time to raw/NAME.time
        _n=$1; shift
        _t0=$(date +%s)
        "$@" >> "$OUT/raw/$_n.txt" 2>&1 || true
        echo "$(( $(date +%s) - _t0 ))" >> "$OUT/raw/$_n.time"
}

cd "$TREE"
for tu in $TUS; do
        # shellcheck disable=SC2086
        { has clang-W && timed clang-W $CLANG_APPLE $CFLAGS $INC $CW -fsyntax-only "$tu"; } || true
        { has gcc-W && timed gcc-W $GCC $CFLAGS $INC $GW -fdiagnostics-plain-output -c -o /dev/null "$tu"; } || true
        { has gcc-An && timed gcc-An $GCC $CFLAGS $INC -fanalyzer -fdiagnostics-plain-output -c -o /dev/null "$tu"; } || true
        { has clang-An && timed clang-An $CLANG --analyze --analyzer-output text $CFLAGS $INC \
                -Xanalyzer -analyzer-opt-analyze-headers -Xanalyzer -analyzer-checker=security.ArrayBound \
                -o /dev/null "$tu"; } || true
        { has tidy && timed tidy $TIDY -checks="$TIDY_CHECKS" -header-filter='.*' "$tu" -- $CFLAGS $INC \
                -Xclang -analyzer-opt-analyze-headers; } || true
        { has clang-An-max && timed clang-An-max $CLANG --analyze --analyzer-output text $CFLAGS $INC \
                -Xanalyzer -analyzer-opt-analyze-headers -Xanalyzer -analyzer-checker=security.ArrayBound \
                -Xanalyzer -analyzer-checker=alpha -Xanalyzer -analyzer-checker=optin \
                -o /dev/null "$tu"; } || true
        { has tidy-max && timed tidy-max $TIDY -checks="$TIDY_MAX_CHECKS" -header-filter='.*' "$tu" -- $CFLAGS $INC \
                -Xclang -analyzer-opt-analyze-headers; } || true
done

# libFuzzer: every target the snapshot lists, then a coverage replay of the corpus it found
if has fuzz-tests; then
        mkdir -p "$OUT/raw/fuzz-tests" "$OUT/bin/fuzz"
        if [ -z "$(tsvall "$S" fuzz)" ]; then
                echo "no fuzz targets in $SNAP" > "$OUT/raw/fuzz-tests/NO_TARGETS"
        fi
        for t in $(tsvall "$S" fuzz); do
                fsrc="$BENCH/snapshots/$SNAP/fuzz/fuzz_$t.c"
                exe="$OUT/bin/fuzz/$t"
                corpus="$OUT/bin/fuzz/corpus-$t"
                mkdir -p "$corpus" "$OUT/bin/fuzz/crash-$t"
                cp "$BENCH/snapshots/$SNAP/fuzz/seeds/$t/"* "$corpus/"
                # shellcheck disable=SC2086
                if ! $CLANG $CFLAGS -g -O1 -fno-omit-frame-pointer \
                        -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined \
                        -fprofile-instr-generate -fcoverage-mapping $INC -o "$exe" "$fsrc" $TUS $LIBS \
                        > "$exe.log" 2>&1; then
                        echo "fuzz_$t.c" >> "$OUT/raw/fuzz-tests/NOT_BUILT"
                        continue
                fi
                # The target may log every rejected input to stderr: only the last 2 MB are kept
                # (a sanitizer report ends the run, so it is in them); stdout is discarded.
                set +e
                (cd "$OUT/bin/fuzz" && env ASAN_OPTIONS="$ASAN_CTL:detect_leaks=0" UBSAN_OPTIONS="$UBSAN_CTL" \
                        LLVM_PROFILE_FILE=/dev/null \
                        perl -e 'alarm shift; exec @ARGV or exit 127' "$((FUZZ_SECONDS + 60))" "$exe" "$corpus" \
                        -max_total_time="$FUZZ_SECONDS" -seed=1 -detect_leaks=0 -timeout=10 -rss_limit_mb=2048 -close_fd_mask=1 \
                        -artifact_prefix="$OUT/bin/fuzz/crash-$t/" 2>&1 > /dev/null
                        echo $? > "$OUT/raw/fuzz-tests/$t.txt.status") | tail -c 2000000 > "$OUT/raw/fuzz-tests/$t.txt"
                set -e
                # coverage: replay the corpus once (a crashing input is not in it)
                set +e
                (cd "$OUT/bin/fuzz" && env LLVM_PROFILE_FILE="$OUT/bin/fuzz/$t.profraw" ASAN_OPTIONS=detect_leaks=0 \
                        "$exe" "$corpus" -runs=0 -close_fd_mask=3 > /dev/null 2>&1)
                set -e
                if [ -f "$OUT/bin/fuzz/$t.profraw" ]; then
                        "$LLVM_PROFDATA" merge -o "$OUT/bin/fuzz/$t.profdata" "$OUT/bin/fuzz/$t.profraw"
                        "$LLVM_COV" export -format=lcov -instr-profile="$OUT/bin/fuzz/$t.profdata" "$exe" \
                                > "$OUT/raw/fuzz-tests/$t.lcov" 2> /dev/null || true
                fi
        done
        echo "$FUZZ_SECONDS" > "$OUT/raw/fuzz-tests/LIMIT"
        # which case windows did the targets execute? (only for a snapshot's own tree, not a post tree)
        if [ -z "$CASE" ] && [ -n "$(tsvall "$S" fuzz)" ]; then
                $PY "$BENCH/scripts/fuzzreach.py" "$SNAP" "$TREE" "$OUT"/raw/fuzz-tests/*.lcov > "$OUT/raw/fuzz-tests/reach.tsv"
        fi
fi

# Runtime controls: the library is compiled once per mode, then each test is linked to it.
runtime_modes=""
for m in asan ubx tsan oom; do has "$m-tests" && runtime_modes="$runtime_modes $m"; done
[ -n "$runtime_modes" ] || exit 0

build_lib() { # build_lib MODE: OUT/bin/MODE/lib*.o
        mkdir -p "$OUT/bin/$1"
        _i=0
        for tu in $TUS; do
                _i=$((_i + 1))
                # shellcheck disable=SC2086
                $CLANG $CFLAGS $(mode_flags "$1") $INC -c -o "$OUT/bin/$1/lib$_i.o" "$tu" \
                        >> "$OUT/bin/$1/lib.log" 2>&1 || return 1
        done
}
build_test() { # build_test MODE TEST NOLIB -> path of the program, or nothing
        _b="$OUT/bin/$1/$(echo "$2" | tr '/' '_' | sed 's/\.c$//')"
        _objs=""
        [ "$3" = 1 ] || _objs=$(ls "$OUT/bin/$1"/lib*.o)
        # shellcheck disable=SC2086
        if $CLANG $CFLAGS $(mode_flags "$1") $INC -o "$_b" "$2" $_objs $LIBS > "$_b.log" 2>&1; then
                echo "$_b"
        fi
}
run_test() { # run_test MODE PROGRAM RAWFILE [env...]: stderr to RAWFILE, status to RAWFILE.status
        _m=$1; _p=$2; _r=$3; shift 3
        _d=$(mktemp -d "$OUT/run.XXXXXX")
        set +e
        (cd "$_d" && env ASAN_OPTIONS=$ASAN_CTL UBSAN_OPTIONS=$UBSAN_CTL TSAN_OPTIONS=$TSAN_CTL "$@" \
                perl -e 'alarm shift; exec @ARGV or exit 127' "$RUN_LIMIT" "$_p" > /dev/null 2> "$_r")
        _st=$?
        set -e
        echo "$_st" > "$_r.status"
        rm -rf "$_d"
        return 0
}
tests_list() { # "path nolib" per line
        tsvall "$S" test | sed 's/$/ 0/'
        tsvall "$S" test_nolib | sed 's/$/ 1/'
}

for m in $runtime_modes; do
        mkdir -p "$OUT/raw/$m-tests"
        if ! build_lib "$m"; then
                echo "library does not build in mode $m" > "$OUT/raw/$m-tests/BUILD_FAILED"
                continue
        fi
        tests_list | while read -r t nolib; do
                name=$(echo "$t" | tr '/' '_' | sed 's/\.c$//')
                prog=$(build_test "$m" "$t" "$nolib")
                if [ -z "$prog" ]; then
                        echo "$t" >> "$OUT/raw/$m-tests/NOT_BUILT"
                        continue
                fi
                if [ "$m" != oom ]; then
                        run_test "$m" "$prog" "$OUT/raw/$m-tests/$name.txt"
                        continue
                fi
                # OOM sweep: run 0 counts the allocations, run k fails allocation k.
                cf="$OUT/raw/oom-tests/$name.count"
                run_test oom "$prog" "$OUT/raw/oom-tests/$name.k0.txt" OOMSHIM_FAIL_AT=0 OOMSHIM_COUNT_FILE="$cf"
                total=$(cat "$cf" 2>/dev/null || echo 0)
                t0=$(date +%s)
                k=1
                while [ "$k" -le "$total" ] && [ $(( $(date +%s) - t0 )) -lt "$OOM_BUDGET" ]; do
                        r="$OUT/raw/oom-tests/$name.k$k.txt"
                        run_test oom "$prog" "$r" OOMSHIM_FAIL_AT=$k
                        # keep only runs with a sanitizer report or a time-out
                        if ! grep -q "Sanitizer\|runtime error" "$r" && [ "$(cat "$r.status")" != 142 ]; then
                                rm -f "$r" "$r.status"
                        fi
                        k=$((k + 1))
                done
                echo "$((k - 1)) $total" > "$OUT/raw/oom-tests/$name.coverage"
        done
done
