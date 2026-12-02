#!/bin/sh
# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
# windows.sh [CASE...]: write cases/<id>/window.tsv for the given cases (default: all)
# with scripts/window.py. Generated once, then committed and reviewed.
set -eu
. "$(dirname "$0")/lib.sh"
[ $# -gt 0 ] || set -- $(cd "$BENCH/cases" && ls)
for c in "$@"; do
        pre=$(tsv1 "$BENCH/cases/$c/case.tsv" pre)
        tree=$(tree_for "$pre")
        CLANG=$CLANG $PY "$BENCH/scripts/window.py" "$c" "$tree" > "$BENCH/cases/$c/window.tsv.tmp"
        mv "$BENCH/cases/$c/window.tsv.tmp" "$BENCH/cases/$c/window.tsv"
        echo "$c: $(grep -c '^window' "$BENCH/cases/$c/window.tsv") window(s)"
done
