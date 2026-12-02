#!/bin/sh
# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
# run_controls.sh RUN: run every control on every tree of the bench and collect what
# score.py reads into results/RUN/:
#   findings/<label>.tsv  normalised findings (normalise.py)
#   status/<label>.tsv    control<TAB>unit<TAB>status: test programs that timed out or did
#                         not build, how far each OOM sweep got, each witness run's result
#   tools, kloc.tsv, meta.tsv
# Trees (labels): every snapshot; every case's post tree (<pre>+<case>); every case's
# witness controls (witness+<case>). The raw tool output stays in $WORK/raw/RUN.
# JOBS: parallel trees (default 8). OOM_BUDGET, FUZZ_SECONDS, RUN_LIMIT: see controls.sh and lib.sh.
# Writes only results/RUN (findings/ and status/ are git-ignored scorer inputs). With BENCH_WORK unset
# the raw output and the trees are in a private temp directory that is removed when the script ends.
# Then: uv run python -I scripts/score.py results/RUN --write-controls
set -eu
. "$(dirname "$0")/lib.sh"
[ $# -eq 1 ] || die "usage: run_controls.sh RUN"
RUN=$1
JOBS=${JOBS:-8}
OOM_BUDGET=${OOM_BUDGET:-120}
FUZZ_SECONDS=${FUZZ_SECONDS:-20}
export OOM_BUDGET RUN_LIMIT FUZZ_SECONDS
R="$BENCH/results/$RUN"
RAW="$WORK/raw/$RUN"
mkdir -p "$R/findings" "$R/status" "$RAW"

snaps=$(cd "$BENCH/snapshots" && ls)
cases=$(cd "$BENCH/cases" && ls)
for s in $snaps; do tree_for "$s" > /dev/null; done
for c in $cases; do tree_for "$(tsv1 "$BENCH/cases/$c/case.tsv" pre)" "$c" > /dev/null; done

tool_versions > "$R/tools"
{
        echo "# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d"
        printf 'run\t%s\n' "$RUN"
        printf 'date\t%s\n' "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
        printf 'bench_commit\t%s\n' "$(git -C "${REPO:-/nonexistent}" rev-parse HEAD 2> /dev/null || echo -)"
        printf 'run_limit_seconds\t%s\n' "$RUN_LIMIT"
        printf 'oom_budget_seconds\t%s\n' "$OOM_BUDGET"
        printf 'fuzz_seconds\t%s\n' "$FUZZ_SECONDS"
        printf 'jobs\t%s\n' "$JOBS"
} > "$R/meta.tsv"

# KLOC: non-blank lines of each snapshot's library files, each distinct content once.
{
        printf 'snapshot\tlines\tfiles\n'
        for s in $snaps; do
                t=$(tree_for "$s")
                files=$(cd "$t" && for g in $(tsvall "$(snapfile "$s")" libfile); do ls $g 2>/dev/null; done | sort -u)
                n=$(cd "$t" && for f in $files; do shasum -a 256 "$f"; done | sort -u -k1,1 | awk '{print $2}' |
                        while read -r f; do grep -c '[^[:space:]]' "$f"; done | awk '{s += $1} END {print s + 0}')
                printf '%s\t%s\t%s\n' "$s" "$n" "$(echo "$files" | wc -l | tr -d ' ')"
        done
} > "$R/kloc.tsv"

# one job per tree: "tree SNAP [CASE]" or "witness CASE"
{
        for s in $snaps; do echo "tree $s"; done
        for c in $cases; do echo "witness $c"; done
        for c in $cases; do echo "tree $(tsv1 "$BENCH/cases/$c/case.tsv" pre) $c"; done
} > "$RAW/jobs"
export BENCH_WORK="$WORK"
xargs -P "$JOBS" -L 1 sh "$BENCH/scripts/run_one.sh" "$RUN" < "$RAW/jobs"
echo "results/$RUN: $(ls "$R/findings" | wc -l | tr -d ' ') trees"
