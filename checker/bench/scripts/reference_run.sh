#!/bin/sh
# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
# reference_run.sh PRODUCER RUN CONTROLS_RUN [R]
# Score a producer on the dev bench's run set (devset.tsv) the way the held-out flow does, for
# the stage 0 reference producers (producers/oracle.sh, null.sh, shotgun.sh) and any producer
# with heldout.sh's signature (PRODUCER TREE FINDINGS_FILE SNAPSHOT_ID). It is the stand-in
# for run_checker.sh, which a later stage writes (it adds the fixed-tree runs, the seeds and
# the history line).
#   RUN           name of the result: results/RUN/ gets summary files only (below).
#   CONTROLS_RUN  an existing results/<run> with the controls (findings/, status/, tools,
#                 kloc.tsv): it fixes which cases the controls miss. It is copied into the work
#                 directory, never changed.
#   R             runs (default 1); run i is made with PRODUCER_SEED=i (a producer that has no
#                 seed ignores it).
# What it does: for each run-set snapshot, materialise the tree, run the producer in an empty
# directory with TLDCHECK_BENCH and BENCH_WORK unset (as heldout.sh does), put its rows next
# to the control rows, run rulea.py, then score.py (per run) and, for R > 1, score.py --multi.
# Writes only results/RUN/: producer.tsv (rows per snapshot), rulea.tsv, rulea.time,
# witnesses.tsv, tables/{cases.tsv,producers.tsv,report.txt} (and tables/multi*.tsv for R > 1),
# meta.tsv. The producer's rows are kept in producer.tsv unless there are more than 2000.
# Everything else (trees, the merged findings, the producer's working directory) lives in
# $BENCH_WORK, a private temporary directory that is removed on exit when BENCH_WORK is unset.
set -eu
. "$(dirname "$0")/lib.sh"
[ $# -ge 3 ] || die "usage: reference_run.sh PRODUCER RUN CONTROLS_RUN [R]"
PRODUCER=$(cd "$(dirname "$1")" && pwd -P)/$(basename "$1")
RUN=$2; CTL="$BENCH/results/$3"; R=${4:-1}
[ -x "$PRODUCER" ] || die "producer $1 is not an executable file"
[ -d "$CTL/findings" ] || die "no controls run $CTL"
OUTR="$BENCH/results/$RUN"
mkdir -p "$OUTR"
SNAPS=$(awk -F'\t' '$1 == "run_set" { print $2 }' "$BENCH/devset.tsv")
[ -n "$SNAPS" ] || die "devset.tsv has no run set (run scripts/devset.py)"
M="$WORK/ref.$RUN.$$"
mkdir -p "$M"
on_exit 'rm -rf "$M"'
runs=""
i=1
t0=$(date +%s)
while [ "$i" -le "$R" ]; do
        D="$M/run$i"
        mkdir -p "$D/findings" "$D/status"
        cp "$CTL/tools" "$CTL/kloc.tsv" "$D/"
        # the controls' rows are the base of every run: copied once, rows appended below
        cp "$CTL"/findings/*.tsv "$D/findings/"
        cp "$CTL"/status/*.tsv "$D/status/"
        : > "$D/producer.tsv"
        for s in $SNAPS; do
                tree=$(tree_for "$s")
                P="$M/p$i-$s"
                mkdir -p "$P"
                st=0
                (cd "$P" && env -u TLDCHECK_BENCH -u BENCH_WORK PRODUCER_SEED="$i" "$PRODUCER" "$tree" "$P/out.tsv" "$s" > /dev/null 2> "$P/err") || st=$?
                [ "$st" -eq 0 ] || { cat "$P/err" >&2; die "the producer exited with status $st on $s"; }
                [ -f "$P/out.tsv" ] || printf 'producer\trun\tsnapshot\tfile\tline\tkind\twitness\tmessage\n' > "$P/out.tsv"
                [ -s "$D/findings/$s.tsv" ] || cp "$P/out.tsv" "$D/findings/$s.tsv"
                awk 'NR > 1' "$P/out.tsv" >> "$D/findings/$s.tsv"
                awk 'NR > 1' "$P/out.tsv" >> "$D/producer.tsv"
        done
        $PY "$BENCH/scripts/rulea.py" "$D"
        runs="$runs $D"
        i=$((i + 1))
done
t1=$(date +%s)
first=$(echo "$runs" | awk '{ print $1 }')
$PY "$BENCH/scripts/score.py" "$first" > /dev/null
mkdir -p "$OUTR/tables"
cp "$first/tables/cases.tsv" "$first/tables/producers.tsv" "$first/tables/report.txt" "$OUTR/tables/"
cp "$first/rulea.time" "$OUTR/"
# the Rule A rows and witness hashes are kept when they are a summary's size; a producer with
# thousands of findings (the shotgun) gets the verdict counts only
rm -f "$OUTR/rulea.tsv" "$OUTR/witnesses.tsv"
if [ "$(wc -l < "$first/rulea.tsv")" -le 5000 ]; then
        cp "$first/rulea.tsv" "$OUTR/"
        [ ! -f "$first/witnesses.tsv" ] || cp "$first/witnesses.tsv" "$OUTR/"
else
        {
                echo "# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d"
                echo "# rulea.tsv had more than 5000 rows: verdict counts only (kept in the work directory, not here)"
                printf 'verdict\tpairs\n'
                awk -F'\t' '!/^#/ && $1 != "finding" { c[$3]++ } END { for (k in c) printf "%s\t%d\n", k, c[k] }' "$first/rulea.tsv" | sort
        } > "$OUTR/rulea.summary.tsv"
fi
n=$(wc -l < "$first/producer.tsv" | tr -d ' ')
if [ "$n" -le 2000 ]; then cp "$first/producer.tsv" "$OUTR/producer.tsv"; fi
{
        echo "# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d"
        printf 'run\t%s\n' "$RUN"
        printf 'producer\t%s\n' "$(basename "$PRODUCER")"
        printf 'controls_run\t%s\n' "$3"
        printf 'runs\t%s\n' "$R"
        printf 'run_set\t%s\n' "$(echo $SNAPS)"
        printf 'producer_rows_run1\t%s\n' "$n"
        printf 'wall_seconds_producer_and_rulea\t%s\n' "$((t1 - t0))"
        printf 'devset_inputs_sha256\t%s\n' "$(awk -F'\t' '$1 == "inputs_sha256" { print $2 }' "$BENCH/devset.tsv")"
} > "$OUTR/meta.tsv"
if [ "$R" -gt 1 ]; then
        $PY "$BENCH/scripts/score.py" --multi $runs --controls "$CTL" --out "$OUTR/tables" > /dev/null
fi
echo "results/$RUN: $(basename "$PRODUCER"), $R run(s), $n rows in run 1, scored against $3"
