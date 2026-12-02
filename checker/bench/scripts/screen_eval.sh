#!/bin/sh
# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
# screen_eval.sh TLDCHECK OUT
# Run the light tldcheck screen (checker/PLAN.md, step 1) on every snapshot of the dev run set
# and on the fixed tree of every case, then score it with screen_score.py.
#   TLDCHECK  the tldcheck binary
#   OUT       directory for the per-tree tldcheck outputs and the score (created; the
#             model cache OUT/ai-cache.jsonl is shared by every tree, so a fixed tree costs
#             model calls only for the functions its patch changed)
# Trees are materialised in BENCH_WORK (a private temp directory, removed at exit, when
# BENCH_WORK is unset). Nothing is written into the bench.
set -eu
. "$(dirname "$0")/lib.sh"
[ $# -eq 2 ] || die "usage: screen_eval.sh TLDCHECK OUT"
TC=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
[ -x "$TC" ] || die "$1 is not executable"
OUT=$2
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)

# ccjson SNAPSHOT TREE: write TREE/compile_commands.json for the snapshot's translation units
ccjson() {
        _s=$(snapfile "$1")
        _inc=""
        for d in $(tsvall "$_s" include); do _inc="$_inc, \"-I$d\""; done
        _tus=$(tsvall "$_s" tu)
        if [ -z "$_tus" ]; then
                # a single-header library: a generated file holds its implementation lines
                tsvall "$_s" impl > "$2/tldcheck_impl.c"
                _tus=tldcheck_impl.c
        fi
        {
                echo "["
                _sep=""
                for tu in $_tus; do
                        printf '%s  {"directory": ".", "file": "%s", "arguments": ["cc"%s, "-c", "%s"]}\n' "$_sep" "$tu" "$_inc" "$tu"
                        _sep=","
                done
                echo "]"
        } > "$2/compile_commands.json"
}

# run LABEL SNAPSHOT [CASE]
run() {
        if [ -n "${3:-}" ]; then
                _t=$(tree_for "$2" "$3") || { echo "skip $1: the fix does not apply to $2" >&2; return 0; }
        else
                _t=$(tree_for "$2")
        fi
        ccjson "$2" "$_t"
        echo "== $1" >&2
        run_group "$TC" --out "$OUT/$1" --project "$_t/compile_commands.json" --explain off \
                --cache "$OUT/ai-cache.jsonl" --threads "${THREADS:-4}"
}

for s in $(awk -F'\t' '$1 == "run_set" { print $2 }' "$BENCH/devset.tsv"); do
        run "$s" "$s"
done
for c in $(awk -F'\t' '$1 == "case" && $4 == "yes" { print $2 }' "$BENCH/devset.tsv"); do
        snap=$(awk -F'\t' -v c="$c" '$1 == "case" && $2 == c { print $3 }' "$BENCH/devset.tsv")
        run "fixed-$c" "$snap" "$c"
done
$PY "$BENCH/scripts/screen_score.py" "$BENCH" "$OUT" | tee "$OUT/score.txt"
