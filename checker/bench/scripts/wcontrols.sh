#!/bin/sh
# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
# wcontrols.sh CASE OUT
# The upper-bound runtime controls: the case's truth witness (the input that triggers the
# defect) built against the pre tree under ASan+UBSan (asan-witness, leak checking on),
# UBSan's extra checks (ubx-witness) and, for a case with threads yes, TSan
# (tsan-witness). Raw output in OUT/raw/<control>.txt; then run normalise.py on OUT.
set -eu
. "$(dirname "$0")/lib.sh"
[ $# -eq 2 ] || die "usage: wcontrols.sh CASE OUT"
CASE=$1; OUT=$2
C="$BENCH/cases/$CASE/case.tsv"
PRE=$(tsv1 "$C" pre)
mkdir -p "$OUT/raw"
OUT=$(cd "$OUT" && pwd -P)
echo "$PRE" > "$OUT/label"
echo "$PRE" > "$OUT/snapshot"
echo "$CASE" > "$OUT/case"
(cd "$(tree_for "$PRE")" && pwd -P) > "$OUT/tree"
tool_versions > "$OUT/tools"
modes="asan ubx"
[ "$(tsv1 "$C" threads)" != yes ] || modes="$modes tsan"
for m in $modes; do
        r=$(ASAN_OPTIONS=$ASAN_CTL UBSAN_OPTIONS=$UBSAN_CTL TSAN_OPTIONS=$TSAN_CTL \
                WITNESS_LOG="$OUT/raw/$m-witness.txt" sh "$BENCH/scripts/witness.sh" "$CASE" pre "$m")
        echo "$r" > "$OUT/raw/$m-witness.status"
done
