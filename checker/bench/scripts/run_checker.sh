#!/bin/sh
# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
# run_checker.sh PRODUCER RUN R
# The only path to a reported dev number (PLAN 5.3). Scores a producer (heldout.sh's signature:
# PRODUCER TREE FINDINGS_FILE SNAPSHOT_ID, normally producers/tldcheck.sh) on the run set of
# devset.tsv, R times.
#   1. every run-set snapshot is copied to a project directory outside the bench by
#      project_tree.sh: only the files the build and the index need, the canary line blanked,
#      and a tldcheck.tsv;
#   2. run i (i = 1..R) runs the producer on each of them with PRODUCER_SEED=i, in an empty
#      directory with TLDCHECK_BENCH and BENCH_WORK unset (as heldout.sh does);
#   3. then it runs the producer on the fixed tree of every gap case (a case the controls miss;
#      the controls run says which) with the cache of the bug tree run of that snapshot
#      (TLDCHECK_CACHE_FROM), so only the patched function costs model calls;
#   4. rulea.py on each run, score.py for the first run and score.py --multi for all of them;
#   5. the judge / Rule A agreement check (checker_run.py agree): the findings the judge calls
#      `fails` whose Rule A first run is not `fail` must be 0, else the script exits 4 (the
#      numbers are written, the history line says so, and they are not to be reported);
#   6. one line is appended to history.tsv.
# Environment:
#   CONTROLS      the controls run (default results/v2-controls): it fixes the gap cases
#   CHECKER_OUT   a directory the user names for the checker's output of this run (records, the
#                 model cache, tests, findings), laid out run<i>/<label>/. Kept. Without it
#                 everything is in the private work directory and removed when the script ends.
#   RESULTS_DIR   where results/RUN is written (default bench/results); HISTORY the history file
#                 (default bench/history.tsv)
#   BASELINE=1    the history line is marked `baseline` (the frozen reference of gate.sh); HISTORY_STATUS
#                 names another status (default `run`; gate.sh uses `gate`)
#   NOTE          free text for the history line; FORCE=1 overwrites an existing results/RUN
#   TLDCHECK, TLDCHECK_ARGS, TLD_AI_HOST, TLD_AI_LLM, TLD_AI_DECIDER: for producers/tldcheck.sh
#   JOBS, RUN_LIMIT: rulea.py (see lib.sh)
# Writes only results/RUN/ (summary files: meta.tsv, tables/, rulea.tsv or its summary,
# witnesses.tsv, producer.tsv when small, agreement.txt, srcfiles.tsv) and one line in
# history.tsv. Trees, project copies, the merged findings and the producer's directories live
# in $BENCH_WORK, a private temporary directory when BENCH_WORK is unset.
set -eu
. "$(dirname "$0")/lib.sh"
[ $# -eq 3 ] || die "usage: run_checker.sh PRODUCER RUN R"
PRODUCER=$(cd "$(dirname "$1")" && pwd -P)/$(basename "$1")
RUN=$2; R=$3
[ -x "$PRODUCER" ] || die "producer $1 is not an executable file"
case $RUN in ""|*[!A-Za-z0-9._-]*) die "RUN must be a name of letters, digits, . _ -" ;; esac
case $R in ""|0|*[!0-9]*) die "R must be a positive integer" ;; esac
CTL=${CONTROLS:-$BENCH/results/v2-controls}
RESULTS=${RESULTS_DIR:-$BENCH/results}
HISTORY=${HISTORY:-$BENCH/history.tsv}
STATUS=${HISTORY_STATUS:-run}
if [ "${BASELINE:-0}" = 1 ]; then STATUS=baseline; fi
[ -d "$CTL/findings" ] || die "no controls run $CTL (set CONTROLS)"
OUTR=$RESULTS/$RUN
if [ -e "$OUTR/meta.tsv" ] && [ "${FORCE:-0}" != 1 ]; then die "$OUTR exists (FORCE=1 overwrites it)"; fi
SNAPS=$(awk -F'\t' '$1 == "run_set" { print $2 }' "$BENCH/devset.tsv")
[ -n "$SNAPS" ] || die "devset.tsv has no run set (run scripts/devset.py)"

M=$WORK/ck.$RUN.$$
mkdir -p "$M"
on_exit 'rm -rf "$M"'
KEEP=no
if [ -n "${CHECKER_OUT:-}" ]; then
        mkdir -p "$CHECKER_OUT"
        OUTBASE=$(cd "$CHECKER_OUT" && pwd -P)
        [ ! -e "$OUTBASE/run1" ] || die "$OUTBASE/run1 exists: name an empty directory in CHECKER_OUT"
        KEEP=yes
else
        OUTBASE=$M/out
        mkdir -p "$OUTBASE"
fi

# project directories: one per run-set snapshot, one per gap case (its fixed tree)
mkdir -p "$M/proj"
for s in $SNAPS; do
        sh "$BENCH/scripts/project_tree.sh" "$s" "$(tree_for "$s")" "$M/proj/$s"
done
$PY "$BENCH/scripts/checker_run.py" gap "$CTL" > "$M/gap.tsv"
mkdir -p "$M/projfix"
nfix=0
while IFS="$(printf '\t')" read -r c s real; do
        if t=$(tree_for "$s" "$c") && [ -n "$t" ]; then
                sh "$BENCH/scripts/project_tree.sh" "$s" "$t" "$M/projfix/$s+$c"
                nfix=$((nfix + 1))
        else
                echo "run_checker.sh: the fix of $c does not apply to $s: no fixed-tree run" >&2
                rm -f "$M/projfix/$s+$c"
        fi
done < "$M/gap.tsv"

t0=$(date +%s)
runs=""
i=1
while [ "$i" -le "$R" ]; do
        D="$M/run$i"
        mkdir -p "$D/findings" "$D/status" "$OUTBASE/run$i"
        cp "$CTL/tools" "$CTL/kloc.tsv" "$D/"
        # the controls' rows are the base of every run: copied once, the producer's rows appended below
        cp "$CTL"/findings/*.tsv "$D/findings/"
        cp "$CTL"/status/*.tsv "$D/status/"
        : > "$D/producer.tsv"
        # one producer call: label, project directory, cache to start from (or empty)
        call() {
                _label=$1; _proj=$2; _cache=$3
                P="$M/p$i-$_label"
                mkdir -p "$P"
                _st=0
                run_group_in "$P" env -u TLDCHECK_BENCH -u BENCH_WORK PRODUCER_SEED="$i" TLDCHECK_OUT="$OUTBASE/run$i" \
                        TLDCHECK_CACHE_FROM="$_cache" "$PRODUCER" "$_proj" "$P/out.tsv" "$_label" > "$P/log" 2>&1 || _st=$?
                [ "$_st" -eq 0 ] || { cat "$P/log" >&2; die "the producer exited with status $_st on $_label"; }
                [ -f "$P/out.tsv" ] || printf 'producer\trun\tsnapshot\tfile\tline\tkind\twitness\tmessage\n' > "$P/out.tsv"
                [ -s "$D/findings/$_label.tsv" ] || cp "$P/out.tsv" "$D/findings/$_label.tsv"
                awk 'NR > 1' "$P/out.tsv" >> "$D/findings/$_label.tsv"
                awk 'NR > 1' "$P/out.tsv" >> "$D/producer.tsv"
                # $P stays until the script ends: a producer may keep its witnesses there, and rulea.py reads them
        }
        for s in $SNAPS; do call "$s" "$M/proj/$s" ""; done
        while IFS="$(printf '\t')" read -r c s real; do
                [ -d "$M/projfix/$s+$c" ] || continue
                cache=""
                [ ! -f "$OUTBASE/run$i/$s/ai-cache.jsonl" ] || cache="$OUTBASE/run$i/$s/ai-cache.jsonl"
                call "$s+$c" "$M/projfix/$s+$c" "$cache"
        done < "$M/gap.tsv"
        run_group $PY "$BENCH/scripts/rulea.py" "$D" > /dev/null
        runs="$runs $D"
        i=$((i + 1))
done
t1=$(date +%s)

first=$(echo "$runs" | awk '{ print $1 }')
mkdir -p "$OUTR/tables"
$PY "$BENCH/scripts/score.py" "$first" > /dev/null
cp "$first/tables/cases.tsv" "$first/tables/producers.tsv" "$first/tables/report.txt" "$OUTR/tables/"
# shellcheck disable=SC2086
$PY "$BENCH/scripts/score.py" --multi $runs --controls "$CTL" --out "$OUTR/tables" > /dev/null
cp "$first/rulea.time" "$OUTR/"
rm -f "$OUTR/rulea.tsv" "$OUTR/rulea.summary.tsv" "$OUTR/witnesses.tsv" "$OUTR/producer.tsv"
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

agree=0
# shellcheck disable=SC2086
$PY "$BENCH/scripts/checker_run.py" agree $runs > "$OUTR/agreement.txt" || agree=$?
$PY "$BENCH/scripts/checker_run.py" srcfiles "$OUTR/srcfiles.tsv" > /dev/null
{
        echo "# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d"
        printf 'run\t%s\n' "$RUN"
        printf 'producer\t%s\n' "$(basename "$PRODUCER")"
        printf 'controls_run\t%s\n' "$(basename "$CTL")"
        printf 'runs\t%s\n' "$R"
        printf 'run_set\t%s\n' "$(echo $SNAPS)"
        printf 'fixed_tree_runs_per_run\t%s\n' "$nfix"
        printf 'producer_rows_run1\t%s\n' "$n"
        printf 'wall_seconds_producer_and_rulea\t%s\n' "$((t1 - t0))"
        printf 'devset_inputs_sha256\t%s\n' "$(awk -F'\t' '$1 == "inputs_sha256" { print $2 }' "$BENCH/devset.tsv")"
        printf 'clang\t%s\n' "$($CLANG --version | head -1)"
        printf 'agreement_check_exit\t%s\n' "$agree"
} > "$OUTR/meta.tsv"
$PY "$BENCH/scripts/checker_run.py" history --run "$RUN" --results "$RESULTS" --controls "$CTL" \
        --producer "$(basename "$PRODUCER")" --status "$STATUS" --history "$HISTORY" --wall "$((t1 - t0))" \
        --outbase "$OUTBASE" --keep_out "$KEEP" --note "${NOTE:--}" $runs
echo "$OUTR: $(basename "$PRODUCER"), $R run(s), $nfix fixed-tree runs each, $n rows in run 1, scored against $(basename "$CTL")"
cat "$OUTR/agreement.txt"
if [ "$agree" -ne 0 ]; then
        echo "run_checker.sh: the judge and Rule A disagree: these numbers are not to be reported" >&2
        exit 4
fi
