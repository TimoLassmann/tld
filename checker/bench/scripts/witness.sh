#!/bin/sh
# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
# witness.sh CASE WHERE [MODE]
# Build CASE's witness against a tree and run it; print one word: pass, fail <status>,
# timeout, or nocompile. Only the exit status is read, never the printed text.
#   WHERE: pre (the case's snapshot), post (pre + fix.patch), or any snapshot id.
#   MODE:  the build mode (scripts/build.sh). Default: the case's witness_mode, else asan.
# The run's stderr is kept in $WITNESS_LOG when that is set (used by the witness controls).
# The witness runs in an empty temporary directory, never inside the tree.
set -eu
. "$(dirname "$0")/lib.sh"
[ $# -ge 2 ] || die "usage: witness.sh CASE WHERE [MODE]"
CASE=$1; WHERE=$2
C="$BENCH/cases/$CASE/case.tsv"
[ -f "$C" ] || die "no case $CASE"
PRE=$(tsv1 "$C" pre)
DEFMODE=$(tsv1 "$C" witness_mode); DEFMODE=${DEFMODE:-asan}
MODE=${3:-$DEFMODE}
case $WHERE in
pre)  SNAP=$PRE; TREE=$(tree_for "$PRE") ;;
post) SNAP=$PRE; TREE=$(tree_for "$PRE" "$CASE") ;;
*)    SNAP=$WHERE; TREE=$(tree_for "$WHERE") ;;
esac
D=$(mktemp -d "$WORK/w.XXXXXX")
on_exit 'rm -rf "$D"'
NOLIB=0
[ "$(tsv1 "$C" witness_link)" != none ] || NOLIB=1
SHIM=0
[ "$DEFMODE" != oom ] || SHIM=1
if ! NOLIB=$NOLIB SHIM=$SHIM sh "$BENCH/scripts/build.sh" "$TREE" "$SNAP" "$MODE" "$D/witness" "$BENCH/cases/$CASE/$(tsv1 "$C" witness)"; then
        [ -z "${WITNESS_LOG:-}" ] || cp "$D/witness.log" "$WITNESS_LOG"
        echo nocompile
        exit 0
fi
mkdir "$D/run"
set +e
(cd "$D/run" && ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=0} UBSAN_OPTIONS=${UBSAN_OPTIONS:-print_stacktrace=1} \
        run_limited "$RUN_LIMIT" "$D/witness" > "$D/out" 2> "$D/err")
st=$?
set -e
[ -z "${WITNESS_LOG:-}" ] || cp "$D/err" "$WITNESS_LOG"
case $st in
0) echo pass ;;
142) echo timeout ;;
*) echo "fail $st" ;;
esac
