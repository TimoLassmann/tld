#!/bin/sh
# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
# tldcheck.sh TREE FINDINGS_FILE SNAPSHOT_ID: the producer wrapper of tldcheck, with
# heldout.sh's signature (the same one as null.sh, oracle.sh and shotgun.sh).
#   TREE          the project directory made by scripts/project_tree.sh: the files and a
#                 tldcheck.tsv. The wrapper never writes into it.
#   FINDINGS_FILE findings rows in normalise.py's format (producer, run, snapshot, file, line,
#                 kind, witness, message), with a header. The witness column holds the path of
#                 the finding's test.c in the run's output directory, which therefore has to
#                 outlive the scoring.
#   SNAPSHOT_ID   the label of the tree: the snapshot, or <snapshot>+<case> for a fixed tree.
# Environment (all optional but the first):
#   TLDCHECK            the tldcheck program (required)
#   PRODUCER_SEED       the run's sampling seed (default 1): run i of R uses seed i
#   TLDCHECK_OUT        the directory that holds the output directories of this run, one per
#                       SNAPSHOT_ID. Default: ./tldcheck-out in the current directory, which
#                       the caller gave this process (run_checker.sh and heldout.sh start it
#                       in an empty directory of their own and remove that directory).
#   TLDCHECK_CACHE_FROM an ai-cache.jsonl to start from: the fixed-tree runs replay the cache
#                       of the bug tree run, so only the changed function costs model calls.
#                       The run keeps only the records it added, as ai-cache.delta.jsonl.
#   TLDCHECK_ARGS       more options of `tldcheck run`, split at white space (--num-ctx,
#                       --jobs, --llm, --decider, ...)
#   TLD_AI_HOST, TLD_AI_LLM, TLD_AI_DECIDER   the model server and models, read by tldcheck.
# tldcheck's exit status 5 (a finding) is success here. Any other non-zero status is an error.
# tldcheck's own temporary directory is made under $TMPDIR by tldcheck and removed by it.
set -eu
[ $# -eq 3 ] || { echo "usage: tldcheck.sh TREE FINDINGS_FILE SNAPSHOT_ID" >&2; exit 2; }
TREE=$1; OUT=$2; SNAP=$3
[ -n "${TLDCHECK:-}" ] && [ -x "$TLDCHECK" ] || { echo "tldcheck.sh: set TLDCHECK to the tldcheck program" >&2; exit 2; }
[ -f "$TREE/tldcheck.tsv" ] || { echo "tldcheck.sh: no tldcheck.tsv in $TREE" >&2; exit 2; }
BASE=${TLDCHECK_OUT:-$PWD/tldcheck-out}
mkdir -p "$BASE"
BASE=$(cd "$BASE" && pwd -P)
RUN=$BASE/$SNAP
[ ! -e "$RUN" ] || { echo "tldcheck.sh: $RUN exists" >&2; exit 2; }
mkdir "$RUN"
base_lines=""
if [ -n "${TLDCHECK_CACHE_FROM:-}" ] && [ -f "$TLDCHECK_CACHE_FROM" ]; then
        cp "$TLDCHECK_CACHE_FROM" "$RUN/ai-cache.jsonl"
        base_lines=$(wc -l < "$TLDCHECK_CACHE_FROM" | tr -d ' ')
fi
st=0
# shellcheck disable=SC2086
"$TLDCHECK" run --out "$RUN" --project "$TREE/tldcheck.tsv" --seed "${PRODUCER_SEED:-1}" --quiet ${TLDCHECK_ARGS:-} \
        > "$BASE/$SNAP.log" 2>&1 || st=$?
if [ "$st" -ne 0 ] && [ "$st" -ne 5 ]; then
        tail -n 20 "$BASE/$SNAP.log" >&2
        echo "tldcheck.sh: tldcheck exited with status $st on $SNAP" >&2
        exit 1
fi
# A run that started from a cache keeps only the records it added (the cache is append-only, so
# they are the lines after the copied ones): a fixed tree needs a few calls, not a second copy of
# the whole cache. To replay such a run: cat the bug tree's cache and ai-cache.delta.jsonl.
if [ -n "$base_lines" ] && head -n "$base_lines" "$RUN/ai-cache.jsonl" | cmp -s - "$TLDCHECK_CACHE_FROM"; then
        tail -n +"$((base_lines + 1))" "$RUN/ai-cache.jsonl" > "$RUN/ai-cache.delta.jsonl"
        rm -f "$RUN/ai-cache.jsonl"
fi
printf 'producer\trun\tsnapshot\tfile\tline\tkind\twitness\tmessage\n' > "$OUT"
if [ -f "$RUN/findings.tsv" ]; then
        awk -F'\t' -v OFS='\t' -v snap="$SNAP" 'NR > 1 { $3 = snap; print }' "$RUN/findings.tsv" >> "$OUT"
fi
