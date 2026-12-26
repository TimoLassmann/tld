#!/bin/sh
# tests/ci/local.sh [-j N] [-o DIR] [JOB...]: run the CI jobs on this machine, before a push.
# Without JOB: all of them. Needs podman or docker ($CONTAINER chooses) for the Linux jobs.
#
#   gcc clang     Ubuntu 26.04, the suite with warnings as errors
#   gcc-24.04     Ubuntu 24.04, the same
#   alpine        Alpine 3.22 (musl), the same
#   asan msan tsan fuzz   Ubuntu 26.04, the sanitizers and fuzzing
#   native        this machine, without a container
#
#   -j N    jobs at the same time (default 3; each has 4 CPUs and 4 GB, as much as it needs)
#   -o DIR  where the logs go, DIR/JOB.log (default: build/ci in the repository)
#
# The images are built on the first run. $BUILD_ARGS is added to that `build` command: when
# Alpine's says "temporary error", the container's DNS server fails on IPv6 lookups, which
# musl does not forgive, and BUILD_ARGS="--dns 1.1.1.1" (or another server) gets past it.
#
# The jobs get the files git tracks or would add, as they are now, committed or not. They are
# the steps of tests/ci/job.sh, which the workflows run too. What differs from GitHub: the
# containers have this machine's processor. ThreadSanitizer sees the buffers of send() and
# recv() on Linux but not on macOS, so `native` on a Mac does not replace `tsan`. On an arm
# machine `gcc` leaves out ai-tsan and says so: any program that waits on a condition
# variable crashes in the ThreadSanitizer library of Ubuntu 26.04's gcc 15 there (an illegal
# instruction in __sigsetjmp). `gcc-24.04`, `clang` and `tsan` have that test.
set -eu
usage() { sed -n '2,/^set/s/^# \{0,1\}//p' "$0"; }
SRC=$(cd "$(dirname "$0")/../.." && pwd)
SELF=$SRC/tests/ci/local.sh

base_of() {
    case $1 in
    gcc | clang | asan | msan | tsan | fuzz) echo ubuntu:26.04 ;;
    gcc-24.04) echo ubuntu:24.04 ;;
    alpine) echo alpine:3.22 ;;
    native) ;;
    *) echo "local.sh: no job '$1' (see -h)" >&2; return 1 ;;
    esac
}
image_of() { echo "localhost/tld-ci:$(echo "$1" | tr ':' '-')"; }

# --one JOB: a single job, called below through xargs; CI_TMP has the files, CI_OUT gets the log
if [ "${1:-}" = --one ]; then
    job=$2
    t0=$(date +%s)
    case $job in
    gcc | gcc-24.04) step=test cc=gcc ;;
    clang) step=test cc=clang ;;
    alpine | native) step=test cc=cc ;;
    *) step=$job cc=cc ;;
    esac
    skip=
    case $job-$(uname -m) in gcc-arm64 | gcc-aarch64) skip='^ai-tsan$' ;; esac
    run='mkdir "$W/src" && tar -xf "$TAR" -C "$W/src" && cd "$W/src" && sh tests/ci/job.sh "$STEP" build'
    rc=0
    if [ "$job" = native ]; then
        mkdir "$CI_TMP/native"
        W=$CI_TMP/native TAR=$CI_TMP/src.tar STEP=$step CC=$cc SKIP=$skip sh -c "$run" >"$CI_OUT/$job.log" 2>&1 || rc=$?
    else
        # as a user without rights, like GitHub's runners; their Alpine job runs as root
        user=1000:1000
        [ "$job" = alpine ] && user=0:0
        "$CONTAINER" run --rm --cpus 4 --memory 4g --user $user -e HOME=/tmp -e W=/tmp -e TAR=/src.tar -e STEP=$step \
            -e CC=$cc -e SKIP="$skip" -v "$CI_TMP/src.tar:/src.tar:ro" "$(image_of "$(base_of "$job")")" sh -c "$run" \
            >"$CI_OUT/$job.log" 2>&1 || rc=$?
    fi
    t=$(($(date +%s) - t0))
    if [ $rc = 0 ]; then
        echo "ok    $job ($t s)${skip:+, without $skip (see -h)}"
    else
        echo "FAIL  $job ($t s): $CI_OUT/$job.log"
        grep -E '\*\*\*(Failed|Timeout|Exception)|SUMMARY: |error:|^FAIL |^BAD ' "$CI_OUT/$job.log" | grep -v '^ok ' | sort -u | head -20 | sed 's/^/        /'
        exit 1
    fi
    exit 0
fi

N=3
CI_OUT=$SRC/build/ci
while getopts j:o:h o; do
    case $o in
    j) N=$OPTARG ;;
    o) CI_OUT=$OPTARG ;;
    h) usage; exit 0 ;;
    *) usage >&2; exit 2 ;;
    esac
done
shift $((OPTIND - 1))
[ $# -gt 0 ] || set -- tsan asan msan fuzz gcc clang gcc-24.04 alpine native

bases=
for job; do bases="$bases $(base_of "$job")"; done
if [ -n "$(echo $bases)" ] && [ -z "${CONTAINER:-}" ]; then
    CONTAINER=$(command -v podman || command -v docker) || { echo "local.sh: needs podman or docker" >&2; exit 2; }
fi
export CONTAINER="${CONTAINER:-}"
mkdir -p "$CI_OUT"
CI_OUT=$(cd "$CI_OUT" && pwd)
for job; do rm -f "$CI_OUT/$job.log"; done # a log is always of the last run
CI_TMP=$(mktemp -d "${TMPDIR:-/tmp}/tld-ci.XXXXXX")
trap 'rm -rf "$CI_TMP"' EXIT
trap 'exit 130' INT TERM
export CI_OUT CI_TMP

for base in $(printf '%s\n' $bases | sort -u); do
    echo "image $(image_of "$base")"
    # shellcheck disable=SC2086 # several arguments
    "$CONTAINER" build -q ${BUILD_ARGS:-} --build-arg BASE="docker.io/library/$base" -t "$(image_of "$base")" \
        -f "$SRC/tests/ci/Containerfile" "$SRC/tests/ci" >"$CI_OUT/image.log" 2>&1 || { cat "$CI_OUT/image.log"; exit 1; }
done

cd "$SRC"
git ls-files -co --exclude-standard | while IFS= read -r f; do
    if [ -e "$f" ]; then printf '%s\n' "$f"; fi # not what is deleted but still tracked
done >"$CI_TMP/files"
COPYFILE_DISABLE=1 tar -cf "$CI_TMP/src.tar" -T "$CI_TMP/files"

if printf '%s\n' "$@" | xargs -P "$N" -I{} sh "$SELF" --one {}; then
    echo "all jobs passed"
else
    echo "some jobs failed"
    exit 1
fi
