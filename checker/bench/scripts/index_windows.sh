#!/bin/sh
# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
# index_windows.sh (PLAN 5.2): for every window of type `function` of the dev set, `tldcheck
# index` on the scoring snapshot lists the function with the same first and last line. A
# static function is not public and is not listed by design; macro windows (t009 DESC_FUNC,
# t013 SHUFFLE_FUNC, t019 MFREE) are reported apart. See index_windows.py for the row states.
#   TLDCHECK  the tldcheck program (required). No model.
# Rows on stdout, counts on stderr; exit 0 when no window is `lines-differ` or `missing`.
# Writes nothing in the bench; the project copies and the indexes are in $BENCH_WORK (a
# private temporary directory, removed on exit, when it is unset).
set -eu
. "$(dirname "$0")/lib.sh"
TC=${TLDCHECK:-}
[ -n "$TC" ] && [ -x "$TC" ] || die "set TLDCHECK to the tldcheck program"
# these directories are this run's alone (not a cache): started empty and removed on exit
rm -rf "$WORK/iw"
on_exit 'rm -rf "$WORK/iw"'
mkdir -p "$WORK/iw/proj" "$WORK/iw/ix"
for s in $(awk -F'\t' '$1 == "case" && $4 == "yes" { print $3 }' "$BENCH/devset.tsv" | sort -u); do
        sh "$BENCH/scripts/project_tree.sh" "$s" "$(tree_for "$s")" "$WORK/iw/proj/$s"
        "$TC" index "$WORK/iw/ix/$s" --project "$WORK/iw/proj/$s/tldcheck.tsv" > /dev/null
done
$PY "$BENCH/scripts/index_windows.py" "$WORK/iw"
