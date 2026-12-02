#!/bin/sh
# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
# oracle TREE FINDINGS_FILE SNAPSHOT_ID: the reference producer that reports every truth
# witness whose case is present (and scorable) on SNAPSHOT_ID as a finding carrying that
# witness. It reads the bench (cases/, presence.tsv), so it is for the dev bench only: a
# producer's input is never the bench. It leaves out the cases whose truth witness is outside
# the producer-witness contract (README): witness_link none (t009), witness_mode oom (t030),
# and a case that does not run on this platform (t020). Same signature as heldout.sh's producer.
set -eu
BENCH=${TLDCHECK_BENCH:-$(cd "$(dirname "$0")/.." && pwd)}
OUT=$2; SNAP=$3
printf 'producer\trun\tsnapshot\tfile\tline\tkind\twitness\tmessage\n' > "$OUT"
awk -F'\t' -v s="$SNAP" '!/^#/ && $2 == s && $3 == "present" { print $1 }' "$BENCH/presence.tsv" | sort | while read -r c; do
        C="$BENCH/cases/$c/case.tsv"
        kv() { awk -F'\t' -v k="$1" '$1 == k { sub(/^[^\t]*\t/, ""); print; exit }' "$C"; }
        [ "$(kv witness_link)" != none ] || continue
        [ "$(kv witness_mode)" != oom ] || continue
        [ "$(kv platform)" = any ] || continue
        kind=$(kv kind)
        loc=$(awk -F'\t' '$1 == "window" && $6 == "function" { print $2 "\t" $3; exit }' "$BENCH/cases/$c/window.tsv")
        [ -n "$loc" ] || loc=$(printf -- '-\t0')
        printf 'oracle\t-\t%s\t%s\t%s\t%s\n' "$SNAP" "$loc" "$kind" "$BENCH/cases/$c/$(kv witness)	oracle: the truth witness of $c" >> "$OUT"
done
