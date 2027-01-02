#!/bin/sh
# tests/ci/job.sh JOB [BUILD_DIR]: configure, build and test one CI job, from any directory.
# The workflows in .github/workflows and tests/ci/local.sh both run the jobs through this
# script, so what runs before a push is what GitHub runs. The compiler of `test` is $CC. Tests whose
# name matches the regex $SKIP are left out; the workflows never set it.
#
#   test   warnings are errors, the whole suite
#   asan   the suite under AddressSanitizer and UndefinedBehaviorSanitizer
#   msan   the suite under MemorySanitizer (uninitialised reads), clang
#   tsan   the suite under ThreadSanitizer (data races), clang
#   fuzz   each fuzz target for 60 s, clang
set -eu
usage() { sed -n '2,/^set/s/^# \{0,1\}//p' "$0"; }
case ${1:-} in -h | --help) usage; exit 0 ;; '') usage >&2; exit 2 ;; esac
JOB=$1
B=${2:-build}
SRC=$(cd "$(dirname "$0")/../.." && pwd)

suite() { # SECONDS: build everything, run every test, each for at most that long
    cmake --build "$B" --parallel 4
    ctest --test-dir "$B" --output-on-failure --timeout "$1" ${SKIP:+-E "$SKIP"}
}

case $JOB in
test)
    cmake -S "$SRC" -B "$B" -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER="${CC:-cc}" -DCMAKE_C_FLAGS="-Wall -Wextra -Werror"
    suite 60
    ;;
asan)
    cmake -S "$SRC" -B "$B" -DCMAKE_BUILD_TYPE=ASAN \
        -DCMAKE_C_FLAGS="-fsanitize=undefined -fno-sanitize-recover=undefined"
    suite 300
    ;;
msan)
    # the alloc tests ask for impossible sizes on purpose: get NULL, as from malloc
    export MSAN_OPTIONS=allocator_may_return_null=1
    cmake -S "$SRC" -B "$B" -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=clang \
        -DCMAKE_C_FLAGS="-fsanitize=memory -fsanitize-memory-track-origins=2 -fno-omit-frame-pointer -O1" \
        -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=memory"
    suite 300
    ;;
tsan)
    export TSAN_OPTIONS=allocator_may_return_null=1
    cmake -S "$SRC" -B "$B" -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=clang \
        -DCMAKE_C_FLAGS="-fsanitize=thread -O1" -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=thread"
    suite 300
    ;;
fuzz)
    cmake -S "$SRC" -B "$B" -DTLD_FUZZ=ON -DCMAKE_C_COMPILER=clang
    cmake --build "$B" --parallel 4 --target fuzz-json fuzz-template fuzz-ai fuzz-http fuzz-stream fuzz-cloud
    sh "$SRC/tests/fuzz/run.sh" 60 "$B"
    ;;
*)
    echo "job.sh: no job '$JOB'" >&2
    usage >&2
    exit 2
    ;;
esac
