#!/bin/sh
# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
# judge_clean.sh (PLAN 5.2): every project test of a clean snapshot (snapshot.tsv role negative:
# tld at HEAD, seed-nearmiss) that passes natively gives `holds` through the judge. "Natively" is
# a plain build (-g -O1, no sanitizer) that exits 0 in an empty directory. A test that includes
# the library's sources itself (`test_nolib`) cannot be linked with the library by the judge: it
# is listed as not judged. A verdict other than `holds` is a report on clean code: it is kept
# (the evidence is printed, and copied to REPORT_DIR when you name one) and reported, and the
# sanitizer set is not changed afterwards.
#   TLDCHECK    the tldcheck program (required). No model.
#   JOBS        tests at a time (default 4); RUN_LIMIT seconds per run (default 120)
#   REPORT_DIR  a directory of yours for the evidence of each report (optional; else only stderr)
# Rows on stdout (snapshot, test, native, judge, ok), the evidence of a report and the totals on
# stderr; exit 0 when every natively passing, judged test holds. Writes nothing in the bench: the
# project copies, builds and results are in $BENCH_WORK (a private temporary directory, removed on
# exit, when it is unset).
set -eu
. "$(dirname "$0")/lib.sh"
SELF=$(cd "$(dirname "$0")" && pwd -P)/$(basename "$0")
TC=${TLDCHECK:-}
JOBS=${JOBS:-4}
if [ "${1:-}" = --job ]; then # --job SNAPSHOT TEST NOLIB: one test; its result goes to $WORK/jc/out/SNAPSHOT.<test>.*
        s=$2; t=$3; nolib=$4
        key=$s.$(echo "$t" | tr / _)
        O=$WORK/jc/out/$key
        proj=$WORK/jc/proj/$s
        # native: a plain build with the snapshot's own settings, run in an empty directory
        mkdir -p "$O.run"
        native=nocompile
        if NOLIB=$nolib sh "$BENCH/scripts/build.sh" "$proj" "$s" plain "$O.exe" "$t"; then
                native=pass
                st=0
                (cd "$O.run" && run_limited "$RUN_LIMIT" "$O.exe" > /dev/null 2>&1) || st=$?
                case $st in 0) ;; 142) native=timeout ;; *) native="fail $st" ;; esac
        fi
        rm -rf "$O.run" "$O.exe" "$O.exe.log" "$O.exe.impl.c"
        verdict=-
        if [ "$native" = pass ] && [ "$nolib" = 0 ]; then
                st=0
                "$TC" judge-test "$proj/$t" --project "$proj/tldcheck.tsv" --limit "$RUN_LIMIT" > "$O.out" 2> "$O.err" || st=$?
                verdict=$(awk -F'\t' 'NR == 1 { print $2 }' "$O.out")
                [ -n "$verdict" ] || verdict="error($st)"
        fi
        printf '%s\t%s\t%s\t%s\n' "$s" "$t" "$native" "$verdict" > "$O.row"
        exit 0
fi
[ -n "$TC" ] && [ -x "$TC" ] || die "set TLDCHECK to the tldcheck program"
# this directory is this run's alone (not a cache): started empty and removed on exit
rm -rf "$WORK/jc"
on_exit 'rm -rf "$WORK/jc"'
mkdir -p "$WORK/jc/proj" "$WORK/jc/out"
snaps=$(cd "$BENCH/snapshots" && for s in *; do
        if [ "$(tsv1 "$s/snapshot.tsv" role)" = negative ]; then echo "$s"; fi
done)
export TLDCHECK="$TC" BENCH_WORK="$WORK" RUN_LIMIT
: > "$WORK/jc/jobs"
for s in $snaps; do
        sh "$BENCH/scripts/project_tree.sh" --full "$s" "$(tree_for "$s")" "$WORK/jc/proj/$s"
        for t in $(tsvall "$(snapfile "$s")" test); do echo "$s $t 0"; done >> "$WORK/jc/jobs"
        for t in $(tsvall "$(snapfile "$s")" test_nolib); do echo "$s $t 1"; done >> "$WORK/jc/jobs"
done
xargs -P "$JOBS" -L 1 sh "$SELF" --job < "$WORK/jc/jobs"
total=0; judged=0; holds=0; native_bad=0; nolib=0; reports=0
printf 'snapshot\ttest\tnative\tjudge\tok\n'
while IFS=' ' read -r s t n; do
        key=$s.$(echo "$t" | tr / _)
        IFS="$(printf '\t')" read -r _ _ native verdict < "$WORK/jc/out/$key.row"
        total=$((total + 1))
        ok=n/a
        if [ "$native" != pass ]; then
                native_bad=$((native_bad + 1))
        elif [ "$n" = 1 ]; then
                nolib=$((nolib + 1)); verdict="not judged (test_nolib)"
        else
                judged=$((judged + 1))
                if [ "$verdict" = holds ]; then
                        ok=yes; holds=$((holds + 1))
                else
                        ok=no; reports=$((reports + 1))
                        { echo "--- report on clean code: $s $t: $verdict"; head -n 40 "$WORK/jc/out/$key.err"; } >&2
                        if [ -n "${REPORT_DIR:-}" ]; then
                                mkdir -p "$REPORT_DIR"
                                cp "$WORK/jc/out/$key.err" "$REPORT_DIR/$key.txt"
                        fi
                fi
        fi
        printf '%s\t%s\t%s\t%s\t%s\n' "$s" "$t" "$native" "$verdict" "$ok"
done < "$WORK/jc/jobs"
echo "judge_clean: $total tests on $(echo $snaps | wc -w | tr -d ' ') clean snapshots; $native_bad do not pass natively (not judged), $nolib are test_nolib (not judged); of $judged judged, $holds hold, $reports give a report" >&2
[ "$reports" -eq 0 ]
