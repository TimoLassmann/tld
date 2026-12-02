# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
# Shared definitions for the bench runners (POSIX sh). Sourced, never run.
#
# Tools: one fixed path per tool, so every run names the same binaries. Override with the
# environment variable of the same name if your machine has them elsewhere.

# TLDCHECK_BENCH points the scripts at another bench directory of the same layout (heldout.sh
# uses it for the decrypted held-out bench).
BENCH=${TLDCHECK_BENCH:-$(cd "$(dirname "$0")/.." && pwd)}
REPO=$(git -C "$(dirname "$0")" rev-parse --show-toplevel 2> /dev/null || true)   # empty outside a git work tree (a decrypted held-out bench)

# Exit handling. A script that makes a temporary file or directory registers its removal
# with on_exit; the commands run once, on a normal exit, on an error exit and on SIGINT or
# SIGTERM (a shell runs them when the foreground child ends). Never call "trap" directly in a
# script that sources this file: it would replace this handler.
_exit_cmds=""
on_exit() { _exit_cmds="${_exit_cmds}${_exit_cmds:+; }$1"; }
_bench_exit() { _st=$?; trap - EXIT INT TERM; eval "$_exit_cmds" || true; exit "$_st"; }
trap _bench_exit EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

# run_group CMD...: run CMD in a process group of its own and wait for it. A script that is stopped
# (SIGINT, SIGTERM, or an error under set -e) first sends SIGTERM to that group and waits for it, so a
# long child (a checker run, rulea.py) cleans up its own temporary files before this script removes
# the directories they are in. Without it a shell that gets SIGTERM waits for its foreground child to
# end first. Registered before any directory is, so it runs first at exit.
_group_pid=""
_stop_group() {
        if [ -n "$_group_pid" ]; then
                kill -TERM -- "-$_group_pid" 2> /dev/null || kill -TERM "$_group_pid" 2> /dev/null || true
                wait "$_group_pid" 2> /dev/null || true
                _group_pid=""
        fi
}
on_exit '_stop_group'
# run_group_in DIR CMD...: the same, with DIR as the working directory (a subshell with cd would hide
# the child from the script's own exit handler).
run_group_in() {
        _gdir=$1; shift
        perl -MPOSIX -e 'POSIX::setsid(); chdir shift or exit 126; exec @ARGV or exit 127' "$_gdir" "$@" &
        _group_pid=$!
        _gst=0
        wait "$_group_pid" || _gst=$?
        _group_pid=""
        return "$_gst"
}
run_group() { run_group_in . "$@"; }

# WORK: scratch space for materialised trees, raw tool output and per-job temp dirs.
# Hygiene: with BENCH_WORK set, that directory is the user's and nothing in it is removed
# (it is also the only persistent cache). With BENCH_WORK unset, the script makes a private
# mktemp directory under $TMPDIR (else /tmp), exports it to the scripts it starts, and
# removes it when it exits.
if [ -n "${BENCH_WORK:-}" ]; then
        WORK=$BENCH_WORK
        mkdir -p "$WORK"
else
        WORK=$(mktemp -d "${TMPDIR:-/tmp}/tldcheck-bench.XXXXXX") || exit 2
        BENCH_WORK=$WORK
        export BENCH_WORK
        on_exit 'rm -rf "$WORK"'
fi
# a materialisation of this process that a signal interrupted
on_exit 'rm -rf "$WORK"/trees/*.tmp.$$'
# TMPDIR for everything this script starts (compilers leave their temporary objects there when
# a signal kills them): a private directory of this process, removed on every exit.
TMPDIR=$WORK/tmp.$$
mkdir -p "$TMPDIR"
export TMPDIR
on_exit 'rm -rf "$TMPDIR"'

LLVM=${LLVM:-/opt/homebrew/opt/llvm/bin}
CLANG_APPLE=${CLANG_APPLE:-/usr/bin/clang}
CLANG=${CLANG:-$LLVM/clang}
TIDY=${TIDY:-$LLVM/clang-tidy}
GCC=${GCC:-/opt/homebrew/bin/gcc-16}
PY=${PY:-uv run python -I}
LLVM_COV=${LLVM_COV:-$LLVM/llvm-cov}
LLVM_PROFDATA=${LLVM_PROFDATA:-$LLVM/llvm-profdata}

# Resource limit per program run, in seconds. A limit, not a tuned threshold: a run that
# reaches it is recorded as "timeout", never as a pass or a miss.
RUN_LIMIT=${RUN_LIMIT:-120}

# tsv1 FILE KEY: first value of KEY.  tsvall FILE KEY: every value, one per line.
# Format: one "key<TAB>value" per line; lines starting with # are comments.
tsv1() { awk -F'\t' -v k="$2" '$1 == k { sub(/^[^\t]*\t/, ""); print; exit }' "$1"; }
tsvall() { awk -F'\t' -v k="$2" '$1 == k { sub(/^[^\t]*\t/, ""); print }' "$1"; }

die() { echo "$0: $*" >&2; exit 2; }

# run_limited SECONDS CMD...: run CMD with an alarm; exit status 142 means the limit hit.
run_limited() {
        _secs=$1; shift
        perl -e 'alarm shift; exec @ARGV or exit 127' "$_secs" "$@"
}

snapfile() {
        [ -f "$BENCH/snapshots/$1/snapshot.tsv" ] || die "no snapshot $1"
        echo "$BENCH/snapshots/$1/snapshot.tsv"
}

# tool_versions: the line written into every controls.tsv.
tool_versions() {
        printf '%s; %s; %s; %s; %s %s' \
                "$($CLANG_APPLE --version | head -1)" \
                "$($CLANG --version | head -1)" \
                "$($TIDY --version | grep -i version | head -1 | sed 's/^ *//')" \
                "$($GCC --version | head -1)" \
                "$(uname -s)" "$(uname -r) $(uname -m)"
}

# tree_for SNAPSHOT [CASE]: path of a materialised copy of SNAPSHOT (with CASE's
# fix.patch applied when CASE is given), made once per work directory and then reused.
# Programs never run inside it, so it stays as materialised. When CASE's fix.patch does
# not apply to SNAPSHOT, it prints nothing and returns 1 (no half-patched tree is kept).
tree_for() {
        if [ -n "${2:-}" ]; then
                _key="$1+$2-$(shasum -a 256 "$BENCH/cases/$2/fix.patch" | cut -c1-12)"
        else
                _key=$1
        fi
        _t="$WORK/trees/$_key"
        if [ ! -d "$_t" ]; then
                mkdir -p "$WORK/trees"
                rm -rf "$_t.tmp.$$"
                if [ -n "${2:-}" ]; then
                        _ok=0; sh "$BENCH/scripts/materialise.sh" "$1" "$_t.tmp.$$" "$BENCH/cases/$2/fix.patch" >&2 || _ok=1
                else
                        _ok=0; sh "$BENCH/scripts/materialise.sh" "$1" "$_t.tmp.$$" >&2 || _ok=1
                fi
                if [ "$_ok" != 0 ]; then
                        rm -rf "$_t.tmp.$$"
                        return 1
                fi
                mv "$_t.tmp.$$" "$_t" 2>/dev/null || rm -rf "$_t.tmp.$$"
        fi
        echo "$_t"
}

# mode_flags MODE: compiler flags of a build mode (see scripts/build.sh).
mode_flags() {
        case $1 in
        plain) echo "-g -O1" ;;
        asan)  echo "-g -O1 -fno-omit-frame-pointer -fsanitize=address,undefined" ;;
        ubx)   echo "-g -O1 -fno-omit-frame-pointer -fsanitize=integer,float-divide-by-zero,implicit-conversion" ;;
        tsan)  echo "-g -O1 -fno-omit-frame-pointer -fsanitize=thread" ;;
        oom)   echo "-g -O1 -fno-omit-frame-pointer -fsanitize=address,undefined -include $BENCH/scripts/oomshim.h" ;;
        # judge: the producer-witness contract (README). Every report stops the program,
        # so a witness that trips only UBSan exits non-zero. Used by rulea.py.
        judge) echo "-g -O1 -fno-omit-frame-pointer -fsanitize=address,undefined,float-divide-by-zero -fno-sanitize-recover=all" ;;
        *) die "unknown mode $1" ;;
        esac
}

# Sanitizer run-time options. Leak checking is on for the controls (as on Linux by
# default); the truth witnesses run with it off (scripts/witness.sh), because a leak is
# not what most witnesses test.
ASAN_CTL="detect_leaks=1:abort_on_error=0:symbolize=1"
UBSAN_CTL="print_stacktrace=1:symbolize=1"
TSAN_CTL="symbolize=1"
