#!/bin/sh
# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
# judge_truth.sh (PLAN 5.2): every valid truth witness of the dev set, except the cases the
# producer-witness contract cannot express (witness_link none: t009; witness_mode oom: t030),
# goes through `tldcheck judge-test`. The verdict must be `fails` on the bug tree (the case's
# scoring snapshot) and `holds` on the fixed tree (that snapshot + fix.patch). No model.
#   TLDCHECK  the tldcheck program (required)
#   JOBS      judge-test calls at a time (default 4); RUN_LIMIT seconds per test run (default 120)
# Prints one TSV row per verdict: case, tree (bug|fixed), expected, verdict, ok, kind, location
# and then "judge_truth: N of M verdicts as expected" on stderr. Exit 0 when all are, 1 when
# not, 2 on a usage error. Writes nothing in the bench: the project copies and the judge's
# results are in $BENCH_WORK (a private temporary directory, removed on exit, when it is unset).
set -eu
. "$(dirname "$0")/lib.sh"
SELF=$(cd "$(dirname "$0")" && pwd -P)/$(basename "$0")
TC=${TLDCHECK:-}
JOBS=${JOBS:-4}
if [ "${1:-}" = --job ]; then # --job CASE TREE: one judge-test call; the result row goes to $WORK/jt/CASE.TREE
        c=$2; w=$3
        cd "$WORK/jt"
        snap=$(awk -F'\t' -v c="$c" '$1 == "case" && $2 == c { print $3; exit }' "$BENCH/devset.tsv")
        proj=$WORK/jt/proj/$snap
        [ "$w" = bug ] || proj=$WORK/jt/proj/$snap+$c
        st=0
        "$TC" judge-test "$BENCH/cases/$c/$(tsv1 "$BENCH/cases/$c/case.tsv" witness)" --project "$proj/tldcheck.tsv" \
                --limit "$RUN_LIMIT" > "$c.$w.out" 2> "$c.$w.err" || st=$?
        echo "$st" > "$c.$w.status"
        exit 0
fi
[ -n "$TC" ] && [ -x "$TC" ] || die "set TLDCHECK to the tldcheck program"
# this directory is this run's alone (not a cache): started empty and removed on exit
rm -rf "$WORK/jt"
on_exit 'rm -rf "$WORK/jt"'
mkdir -p "$WORK/jt/proj"
cases=""
for c in $(awk -F'\t' '$1 == "case" && $4 == "yes" { print $2 }' "$BENCH/devset.tsv"); do
        C=$BENCH/cases/$c/case.tsv
        [ "$(tsv1 "$C" witness_link)" != none ] || continue
        [ "$(tsv1 "$C" witness_mode)" != oom ] || continue
        cases="$cases $c"
done
# one project directory per bug tree and per fixed tree, made once
for c in $cases; do
        snap=$(awk -F'\t' -v c="$c" '$1 == "case" && $2 == c { print $3; exit }' "$BENCH/devset.tsv")
        if [ ! -d "$WORK/jt/proj/$snap" ]; then
                sh "$BENCH/scripts/project_tree.sh" "$snap" "$(tree_for "$snap")" "$WORK/jt/proj/$snap"
        fi
        sh "$BENCH/scripts/project_tree.sh" "$snap" "$(tree_for "$snap" "$c")" "$WORK/jt/proj/$snap+$c"
done
export TLDCHECK="$TC" BENCH_WORK="$WORK" RUN_LIMIT
for c in $cases; do echo "$c bug"; echo "$c fixed"; done | xargs -P "$JOBS" -L 1 sh "$SELF" --job
total=0; good=0
printf 'case\ttree\texpected\tverdict\tok\tkind\tlocation\n'
for c in $cases; do
        for w in bug fixed; do
                want=fails; [ "$w" = bug ] || want=holds
                # judge-test prints: id verdict kind file:line status [report]
                v=$(awk -F'\t' 'NR == 1 { print $2 }' "$WORK/jt/$c.$w.out")
                kind=$(awk -F'\t' 'NR == 1 { print $3 }' "$WORK/jt/$c.$w.out")
                loc=$(awk -F'\t' 'NR == 1 { print $4 }' "$WORK/jt/$c.$w.out")
                [ -n "$v" ] || v="error($(cat "$WORK/jt/$c.$w.status"))"
                total=$((total + 1))
                ok=no
                if [ "$v" = "$want" ]; then ok=yes; good=$((good + 1)); fi
                printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$c" "$w" "$want" "$v" "$ok" "${kind:--}" "${loc:--}"
                if [ "$ok" = no ]; then
                        { echo "--- $c on the $w tree: $v"; head -n 12 "$WORK/jt/$c.$w.err"; } >&2
                fi
        done
done
echo "judge_truth: $good of $total verdicts as expected ($(echo $cases | wc -w | tr -d ' ') cases; t009 and t030 are outside the contract)" >&2
[ "$good" -eq "$total" ]
