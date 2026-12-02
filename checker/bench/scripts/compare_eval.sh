#!/bin/sh
# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
# compare_eval.sh TLDCHECK OUT [CACHE]
# Ask the decision model and the LLM about the same functions: every valid case's buggy
# functions, the same functions after the fix, and a sample of clean functions. Then print
# the tally and write OUT/compare.md (see compare.py).
#   CACHE  an earlier ai-cache.jsonl to start from (e.g. screen_eval.sh's), so answers that
#          are already known cost no model call
# Trees are materialised in BENCH_WORK (a private temp directory, removed at exit, when
# BENCH_WORK is unset). Nothing is written into the bench.
set -eu
. "$(dirname "$0")/lib.sh"
[ $# -ge 2 ] || die "usage: compare_eval.sh TLDCHECK OUT [CACHE]"
TC=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
[ -x "$TC" ] || die "$1 is not executable"
OUT=$2
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
CACHE="$OUT/ai-cache.jsonl"
if [ -n "${3:-}" ] && [ ! -e "$CACHE" ]; then
        cp "$3" "$CACHE"
fi

# ccjson SNAPSHOT TREE (as in screen_eval.sh)
ccjson() {
        _s=$(snapfile "$1")
        _inc=""
        for d in $(tsvall "$_s" include); do _inc="$_inc, \"-I$d\""; done
        _tus=$(tsvall "$_s" tu)
        if [ -z "$_tus" ]; then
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

tree() {
        if [ -n "${2:-}" ]; then tree_for "$1" "$2"; else tree_for "$1"; fi
}

# 1. the function listings of the clean snapshots (no model calls), then the lists
for s in $(awk -F'\t' '$1 == "run_set" && $3 == "negative" { print $2 }' "$BENCH/devset.tsv"); do
        t=$(tree "$s")
        ccjson "$s" "$t"
        run_group "$TC" -q --out "$OUT/split-$s" --project "$t/compile_commands.json" --explain off --functions /dev/null
done
$PY "$BENCH/scripts/compare.py" lists "$BENCH" "$OUT"

# 2. both models on each tree's list
for list in "$OUT"/lists/*.tsv; do
        label=$(basename "$list" .tsv)
        case $label in
        fixed-*)
                c=${label#fixed-}
                snap=$(awk -F'\t' -v c="$c" '$1 == "case" && $2 == c { print $3 }' "$BENCH/devset.tsv")
                t=$(tree "$snap" "$c") || { echo "skip $label: the fix does not apply" >&2; continue; }
                ;;
        *)
                snap=$label
                t=$(tree "$snap")
                ;;
        esac
        ccjson "$snap" "$t"
        run_group "$TC" --out "$OUT/$label" --project "$t/compile_commands.json" --explain all --functions "$list" \
                --cache "$CACHE" --threads "${THREADS:-4}"
done
$PY "$BENCH/scripts/compare.py" score "$BENCH" "$OUT"
