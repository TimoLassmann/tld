#!/bin/sh
# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
# gate.sh [--baseline RUN] [--changed AREA[,AREA...]] [--run NAME] [--producer PATH]
# The regression gate (PLAN 5.4). The reference is the frozen baseline: the one line of
# history.tsv whose status is `baseline` (run_checker.sh with BASELINE=1), never the last accepted
# run. What is checked depends on what changed since the baseline. The changed areas are found
# by comparing the checker's source files with the baseline's srcfiles.tsv, or named with
# --changed (judge build proc record index prompts other model; `other` and `model` act as prompts):
#   judge, build, proc, record   re-judge the stored tests of the baseline run, no model: the
#                                verdicts of every stored candidate must be identical, or the
#                                difference is shown
#   index                        run `tldcheck index` again: if index.jsonl is identical, replay
#                                every stored run from its cache: every call must hit and
#                                findings.tsv must be byte-identical; if it differs, the changed
#                                records are shown and the change is measured like a prompt change
#   prompts, categories, model   R fresh runs (run_checker.sh): accepted only if no case of the
#                                baseline's pass^R set is lost and the reading cost (findings on the
#                                snapshot trees per matched case) stays within the bar, which is
#                                READING_COST_BAR (default 2: the user's bar, PLAN 6.1). Cases
#                                gained and lost are listed.
# The cheap layers run first and stop the gate at the first failure. The fresh layer needs --run
# NAME (the name of its results/NAME and history line, status `gate`).
# Environment: TLDCHECK (required); HISTORY, RESULTS_DIR (as run_checker.sh); CONTROLS (default: the
# baseline's controls run); JOBS (default 4); the producer's TLDCHECK_ARGS, TLD_AI_HOST, TLD_AI_LLM,
# TLD_AI_DECIDER (they must name the baseline's models, or the replay misses); CHECKER_OUT for the fresh
# layer; READING_COST_BAR; RUN_LIMIT.
# The baseline's output directory (history column out_dir, set by CHECKER_OUT when it ran) must
# still exist for the first two layers. Exit 0: pass. 1: fail. 2: usage or missing input.
# Writes only what run_checker.sh writes for the fresh layer; every other file is in $BENCH_WORK
# (a private temporary directory, removed on exit, when it is unset).
set -eu
. "$(dirname "$0")/lib.sh"
SELF=$(cd "$(dirname "$0")" && pwd -P)/$(basename "$0")
JOBS=${JOBS:-4}
RESULTS=${RESULTS_DIR:-$BENCH/results}
HISTORY=${HISTORY:-$BENCH/history.tsv}
CK="$PY $BENCH/scripts/checker_run.py"

if [ "${1:-}" = --job ]; then # --job KIND ...: one unit of a layer; its status goes to a file under $GW
        GW=$WORK/gate
        kind=$2
        case $kind in
        rejudge) # i label
                i=$3; l=$4; src=$BOUT/run$i/$l; dst=$GW/rj/run$i/$l
                mkdir -p "$dst"
                for f in run.json index.jsonl claims.jsonl tests.jsonl retries.jsonl; do
                        if [ -f "$src/$f" ]; then cp "$src/$f" "$dst/"; fi
                done
                if [ -d "$src/c" ]; then cp -R "$src/c" "$dst/c"; fi
                # the stored run belongs to the project path it ran in: point the copy at this gate's project
                sed "s|\"project\": \"[^\"]*\"|\"project\": \"$GW/proj/$l/tldcheck.tsv\"|" "$src/run.json" > "$dst/run.json"
                st=0
                "$TLDCHECK" judge "$dst" --project "$GW/proj/$l/tldcheck.tsv" --limit "$RUN_LIMIT" --quiet > "$dst.log" 2>&1 || st=$?
                if [ "$st" -ne 0 ] && [ "$st" -ne 5 ]; then echo "tldcheck judge exited with status $st" > "$dst.diff"; echo 1 > "$dst.status"; exit 0; fi
                rc=0
                $CK verdicts-diff "$src/verdicts.jsonl" "$dst/verdicts.jsonl" > "$dst.diff" || rc=$?
                echo "$rc" > "$dst.status"
                rm -rf "$dst"
                ;;
        index) # label
                l=$3; dst=$GW/ix/$l
                mkdir -p "$GW/ix"
                st=0
                "$TLDCHECK" index "$dst" --project "$GW/proj/$l/tldcheck.tsv" > "$dst.log" 2>&1 || st=$?
                if [ "$st" -ne 0 ]; then echo "tldcheck index exited with status $st" > "$dst.diff"; echo 1 > "$dst.status"; exit 0; fi
                rc=0
                $CK index-diff "$BOUT/run1/$l/index.jsonl" "$dst/index.jsonl" > "$dst.diff" || rc=$?
                echo "$rc" > "$dst.status"
                rm -rf "$dst"
                ;;
        replay) # i label
                i=$3; l=$4; src=$BOUT/run$i/$l; dst=$GW/rp/run$i/$l
                mkdir -p "$dst"
                s=${l%%+*}
                if [ -f "$src/ai-cache.jsonl" ]; then
                        cp "$src/ai-cache.jsonl" "$dst/ai-cache.jsonl"
                else
                        cat "$BOUT/run$i/$s/ai-cache.jsonl" "$src/ai-cache.delta.jsonl" > "$dst/ai-cache.jsonl"
                fi
                seed=$(awk -F'[:,]' '/"seed"/ { gsub(/ /, "", $2); print $2 }' "$src/run.json")
                nctx=$(awk -F'[:,]' '/"num_ctx"/ { gsub(/ /, "", $2); print $2 }' "$src/run.json")
                st=0
                # shellcheck disable=SC2086
                "$TLDCHECK" run --out "$dst" --project "$GW/proj/$l/tldcheck.tsv" --seed "$seed" --num-ctx "$nctx" --quiet \
                        ${TLDCHECK_ARGS:-} > "$dst.log" 2>&1 || st=$?
                if [ "$st" -ne 0 ] && [ "$st" -ne 5 ]; then
                        { echo "tldcheck run exited with status $st:"; tail -n 5 "$dst.log"; } > "$dst.diff"; echo 1 > "$dst.status"; exit 0
                fi
                rc=0
                { $CK replay-check "$dst/stats.tsv" && $CK findings-same "$src/findings.tsv" "$dst/findings.tsv" "$src" "$dst"; } > "$dst.diff" || rc=$?
                echo "$rc" > "$dst.status"
                rm -rf "$dst"
                ;;
        esac
        exit 0
fi

BASELINE_RUN=""; CHANGED=""; NEWRUN=""; PRODUCER=$BENCH/producers/tldcheck.sh
while [ $# -gt 0 ]; do
        case $1 in
        --baseline) BASELINE_RUN=$2; shift 2 ;;
        --changed) CHANGED=$(echo "$2" | tr ',' ' '); shift 2 ;;
        --run) NEWRUN=$2; shift 2 ;;
        --producer) PRODUCER=$2; shift 2 ;;
        *) die "usage: gate.sh [--baseline RUN] [--changed AREA[,AREA...]] [--run NAME] [--producer PATH]" ;;
        esac
done
TLDCHECK=${TLDCHECK:-}
[ -n "$TLDCHECK" ] && [ -x "$TLDCHECK" ] || die "set TLDCHECK to the tldcheck program"
[ -f "$HISTORY" ] || die "no history file $HISTORY"

GW=$WORK/gate
rm -rf "$GW"
on_exit 'rm -rf "$GW"'
mkdir -p "$GW/proj"
if [ -n "$BASELINE_RUN" ]; then
        $CK baseline --history "$HISTORY" --run "$BASELINE_RUN" > "$GW/baseline.tsv" || exit 2
else
        $CK baseline --history "$HISTORY" > "$GW/baseline.tsv" || exit 2
fi
bget() { awk -F'\t' -v k="$1" '$1 == k { print $2; exit }' "$GW/baseline.tsv"; }
BASE=$(bget run); BR=$(bget R); BOUT=$(bget out_dir); BCTL=$(bget controls_run)
BASEDIR=$RESULTS/$BASE
CTL=${CONTROLS:-$BENCH/results/$BCTL}
BAR=${READING_COST_BAR:-2}
echo "gate: baseline $BASE (R=$BR, controls $BCTL, $(bget checker_commit), sources $(bget checker_src_sha256))"
[ -f "$BASEDIR/srcfiles.tsv" ] || die "no $BASEDIR/srcfiles.tsv (the baseline's results directory)"

# what changed
if [ -z "$CHANGED" ]; then
        CHANGED=$($CK srcdiff "$BASEDIR/srcfiles.tsv" | tr '\n' ' ')
        # the model: its name and digest, as the history line records them
        now=$($PY "$BENCH/scripts/checker_run.py" models)
        if [ "$now" != "$(bget models)" ]; then CHANGED="$CHANGED model"; fi
fi
echo "gate: changed since the baseline: ${CHANGED:-nothing}"
has() { for a in $CHANGED; do if [ "$a" = "$1" ]; then return 0; fi; done; return 1; }
want_rejudge=0; want_index=0; want_fresh=0
for a in judge build proc record; do if has "$a"; then want_rejudge=1; fi; done
if has index; then want_index=1; fi
for a in prompts categories other model; do if has "$a"; then want_fresh=1; fi; done
if [ "$want_rejudge$want_index$want_fresh" = 000 ]; then
        echo "gate: PASS (no source file changed: nothing to check)"
        exit 0
fi

LABELS_ALL=""   # "i label" of every stored candidate directory of the baseline
if [ "$want_rejudge" = 1 ] || [ "$want_index" = 1 ]; then
        [ -n "$BOUT" ] && [ "$BOUT" != - ] && [ -d "$BOUT" ] || die "the baseline's output directory ($BOUT) is not there: re-run it with CHECKER_OUT=DIR"
        # project directories: one per label (snapshot, or snapshot+case for a fixed tree)
        for d in "$BOUT"/run*/*; do
                [ -d "$d" ] || continue
                l=$(basename "$d")
                i=$(basename "$(dirname "$d")" | sed 's/^run//')
                [ -f "$d/run.json" ] || continue
                case $l in
                *+*) tree=$(tree_for "${l%%+*}" "${l#*+}") ;;
                *) tree=$(tree_for "$l") ;;
                esac
                if [ ! -d "$GW/proj/$l" ]; then sh "$BENCH/scripts/project_tree.sh" "${l%%+*}" "$tree" "$GW/proj/$l"; fi
                echo "$i $l"
        done > "$GW/labels"
fi
export TLDCHECK BENCH_WORK="$WORK" BOUT GW RUN_LIMIT PY TLDCHECK_ARGS="${TLDCHECK_ARGS:-}"
fail=0
layer_result() { # DIFF_GLOB_DIR: print every layer unit that failed
        _n=0
        for f in "$@"; do
                [ -f "$f.status" ] || continue
                if [ "$(cat "$f.status")" != 0 ]; then
                        _n=$((_n + 1))
                        if [ "$_n" -le 8 ]; then echo "  differs: $(echo "$f" | sed "s|$GW/[a-z]*/||")"; head -n 12 "$f.diff" | sed 's/^/    /'; fi
                fi
        done
        [ "$_n" -le 8 ] || echo "  ... and $((_n - 8)) more"
        return "$([ "$_n" -eq 0 ] && echo 0 || echo 1)"
}

if [ "$want_rejudge" = 1 ]; then
        mkdir -p "$GW/rj"
        n=$(wc -l < "$GW/labels" | tr -d ' ')
        awk '{ print "rejudge", $1, $2 }' "$GW/labels" | xargs -P "$JOBS" -L 1 sh "$SELF" --job
        rc=0
        files=$(awk -v g="$GW" '{ print g "/rj/run" $1 "/" $2 }' "$GW/labels")
        # shellcheck disable=SC2086
        layer_result $files || rc=$?
        if [ "$rc" -eq 0 ]; then echo "gate: re-judge: PASS ($n stored candidate directories, verdicts identical)"
        else echo "gate: re-judge: FAIL"; fail=1; fi
fi

if [ "$fail" = 0 ] && [ "$want_index" = 1 ]; then
        mkdir -p "$GW/ix"
        awk '$1 == 1 { print "index", $2 }' "$GW/labels" | xargs -P "$JOBS" -L 1 sh "$SELF" --job
        rc=0
        files=$(awk -v g="$GW" '$1 == 1 { print g "/ix/" $2 }' "$GW/labels")
        # shellcheck disable=SC2086
        layer_result $files || rc=$?
        if [ "$rc" -ne 0 ]; then
                echo "gate: index: the index changed (records above): measured like a prompt change"
                want_fresh=1
        else
                echo "gate: index: identical index.jsonl for every label of run 1"
                mkdir -p "$GW/rp"
                awk '{ print "replay", $1, $2 }' "$GW/labels" | xargs -P "$JOBS" -L 1 sh "$SELF" --job
                rc=0
                files=$(awk -v g="$GW" '{ print g "/rp/run" $1 "/" $2 }' "$GW/labels")
                # shellcheck disable=SC2086
                layer_result $files || rc=$?
                n=$(wc -l < "$GW/labels" | tr -d ' ')
                if [ "$rc" -eq 0 ]; then echo "gate: replay: PASS ($n stored runs: every call hit the cache, findings.tsv byte-identical)"
                else echo "gate: replay: FAIL"; fail=1; fi
        fi
fi

if [ "$fail" = 0 ] && [ "$want_fresh" = 1 ]; then
        [ -n "$NEWRUN" ] || die "the fresh-run layer needs --run NAME (a new name for results/NAME)"
        echo "gate: fresh runs: $BR run(s) as $NEWRUN"
        HISTORY_STATUS=gate NOTE="gate against $BASE (changed: ${CHANGED:-index})" CONTROLS="$CTL" HISTORY="$HISTORY" RESULTS_DIR="$RESULTS" \
                sh "$BENCH/scripts/run_checker.sh" "$PRODUCER" "$NEWRUN" "$BR" || fail=1
        if [ "$fail" = 0 ]; then
                rc=0
                $CK compare --controls "$CTL" --bar "$BAR" "$BASEDIR" "$RESULTS/$NEWRUN" || rc=$?
                if [ "$rc" -ne 0 ]; then fail=1; fi
        fi
fi
if [ "$fail" = 0 ]; then echo "gate: PASS"; exit 0; fi
echo "gate: FAIL"
exit 1
