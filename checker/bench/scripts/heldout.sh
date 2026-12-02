#!/bin/sh
# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
# heldout.sh ARCHIVE PRODUCER CHECKER_TREE [R]
# Score a producer on the held-out split (03-bench-design section 8). Run by the user only.
#   ARCHIVE       the encrypted held-out bench (openssl enc -aes-256-cbc -pbkdf2 of a tar of
#                 a bench directory with this layout). Its SHA-256 must equal heldout.sha256.
#                 openssl asks for the key; it is never stored. (HELDOUT_PASSFILE: read
#                 the key from that file instead, for unattended runs.)
#   PRODUCER      a program run as: PRODUCER TREE FINDINGS_FILE SNAPSHOT_ID. It writes
#                 findings rows (normalise.py's format, producer column = its own name).
#                 TREE is the project directory of project_tree.sh (the files the build and the
#                 index need, the canary blanked, a tldcheck.tsv), the same one run_checker.sh
#                 gives it, in an empty working directory, with TLDCHECK_BENCH and BENCH_WORK
#                 unset.
#   CHECKER_TREE  the checker's tree (source, cards, prompt templates, cache), searched
#                 for held-out content before anything is scored.
#   R             producer runs inside this one evaluation (default 1; run i is made with
#                 PRODUCER_SEED=i). R runs are one evaluation: one ledger line.
# Prints aggregate metrics only (no per-case rows, no names), appends one line to ledger.tsv and
# deletes everything it decrypted. If the producer exits non-zero on any snapshot, it stops
# with status 3 before scoring and writes no ledger line.
# The name check (every held-out definition name against CHECKER_TREE) prints the names it
# finds and refuses to score, unless you list them in HELDOUT_ALLOW_NAMES (comma or white space
# separated): a common name such as `parse` then neither blocks the run nor switches the check off.
# Hygiene: the decrypted bench, the producer's output directories and its model cache
# (TLDCHECK_OUT, one directory per run) are all inside one temporary directory, removed on every
# exit (success, error, SIGINT, SIGTERM). Nothing else is written, except the ledger line.
# ENV: LEDGER_NOTE (free text: checker commit, model digests), JOBS, OOM_BUDGET, RUN_LIMIT as for
# run_controls.sh; TLDCHECK, TLDCHECK_ARGS, TLD_AI_* are passed on to the producer.
set -eu
USER_WORK=${BENCH_WORK:-}   # lib.sh makes a private work directory when this is empty, and removes it on exit
. "$(dirname "$0")/lib.sh"
[ $# -ge 3 ] && [ $# -le 4 ] || die "usage: heldout.sh ARCHIVE PRODUCER CHECKER_TREE [R]"
ARCHIVE=$1; CHECKER=$3; NRUNS=${4:-1}
case $NRUNS in ""|0|*[!0-9]*) die "R must be a positive integer" ;; esac
PRODUCER=$(cd "$(dirname "$2")" && pwd -P)/$(basename "$2")
[ -x "$PRODUCER" ] || die "producer $2 is not an executable file"
DEV_BENCH=$BENCH
want=$(awk '!/^#/ && NF { print $1; exit }' "$DEV_BENCH/heldout.sha256")
have=$(shasum -a 256 "$ARCHIVE" | cut -d' ' -f1)
[ "$want" = "$have" ] || die "archive SHA-256 $have is not the one in heldout.sha256"

T=$(mktemp -d "${TMPDIR:-/tmp}/tldcheck-heldout.XXXXXX")
on_exit 'rm -rf "$T"'
if [ -n "${HELDOUT_PASSFILE:-}" ]; then
        openssl enc -d -aes-256-cbc -pbkdf2 -pass "file:$HELDOUT_PASSFILE" -in "$ARCHIVE" | tar -x -C "$T"
else
        openssl enc -d -aes-256-cbc -pbkdf2 -in "$ARCHIVE" | tar -x -C "$T"
fi
HB=$(find "$T" -name CANARY -maxdepth 3 | head -1 | xargs dirname)
[ -n "$HB" ] || die "no bench (CANARY file) in the archive"
# The held-out bench is data: if the archive carries scripts they are not run; the user's own are.
rm -rf "$HB/scripts"
cp -R "$DEV_BENCH/scripts" "$HB/scripts"
CANARY_ID=$(awk '{ print $2 }' "$HB/CANARY")
case $CANARY_ID in 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d) die "the archive carries the dev canary" ;; esac

# Leak check: the held-out canary, and every held-out definition name and file hash,
# must be absent from the checker's tree. A name that occurs is printed; the run is refused
# unless the user lists it in HELDOUT_ALLOW_NAMES.
leak=0
if grep -rqs "$CANARY_ID" "$CHECKER"; then echo "leak: the held-out canary is in $CHECKER"; leak=1; fi
allow=$(echo "${HELDOUT_ALLOW_NAMES:-}" | tr ',' ' ')
names=$(cat "$HB"/cases/*/window.tsv 2>/dev/null | awk -F'\t' '$1 == "window" && $5 != "-" { print $5 }' | sort -u)
found=""
for n in $names; do
        if grep -rqsw -- "$n" "$CHECKER"; then found="$found $n"; fi
done
refused=""
for n in $found; do
        okname=no
        for a in $allow; do if [ "$a" = "$n" ]; then okname=yes; fi; done
        if [ "$okname" = no ]; then refused="$refused $n"; fi
done
if [ -n "$refused" ]; then
        echo "leak: $(echo $refused | wc -w | tr -d ' ') held-out definition name(s) occur in $CHECKER:"
        for n in $refused; do echo "  $n"; done
        echo "  (list the ones that are only common names in HELDOUT_ALLOW_NAMES to score anyway)"
        leak=1
fi
if [ -n "$found" ] && [ -z "$refused" ]; then
        echo "name check: $(echo $found | wc -w | tr -d ' ') held-out definition name(s) occur in $CHECKER, all listed in HELDOUT_ALLOW_NAMES"
fi
find "$HB/snapshots" -type f \( -name '*.c' -o -name '*.h' \) -exec shasum -a 256 {} + | cut -d' ' -f1 | sort -u > "$T/held.sha"
find "$CHECKER" -type f -exec shasum -a 256 {} + 2>/dev/null | cut -d' ' -f1 | sort -u > "$T/checker.sha"
if [ -n "$(comm -12 "$T/held.sha" "$T/checker.sha")" ]; then
        echo "leak: a held-out source file is in $CHECKER"; leak=1
fi
[ $leak -eq 0 ] || die "held-out content found in the checker's tree: nothing scored (move the exposed cases to dev)"

RUN="heldout-$(date -u +%Y%m%dT%H%M%SZ)"
export TLDCHECK_BENCH="$HB" BENCH_WORK="$T/work"
# tree_for below works in the decrypted copy. lib.sh's own work directory (when it made one) is no longer
# $WORK from here on, so its removal is registered under its own name.
if [ -z "$USER_WORK" ]; then
        LIB_WORK=$WORK
        on_exit 'rm -rf "$LIB_WORK"'
fi
BENCH=$HB; WORK=$BENCH_WORK
sh "$DEV_BENCH/scripts/run_controls.sh" "$RUN" > "$T/controls.log" 2>&1
R="$HB/results/$RUN"
# The producer runs in an empty directory, without the bench's environment variables, so
# that it is not pointed at the decrypted cases. A producer that fails stops the run before
# anything is scored: no metrics are printed and no ledger line is written. Its output and its
# model cache are in $T/out/run<i>/, which goes with $T.
for s in $(cd "$HB/snapshots" && ls); do
        sh "$DEV_BENCH/scripts/project_tree.sh" "$s" "$(tree_for "$s")" "$T/proj/$s"
done
runs=""
i=1
while [ "$i" -le "$NRUNS" ]; do
        D="$T/pr$i"
        mkdir -p "$D/findings" "$D/status" "$T/out/run$i"
        cp "$R/tools" "$R/kloc.tsv" "$D/"
        cp "$R"/findings/*.tsv "$D/findings/"
        cp "$R"/status/*.tsv "$D/status/"
        for s in $(cd "$HB/snapshots" && ls); do
                mkdir "$T/producer-run-$i-$s"
                st=0
                run_group_in "$T/producer-run-$i-$s" env -u TLDCHECK_BENCH -u BENCH_WORK PRODUCER_SEED="$i" \
                        TLDCHECK_OUT="$T/out/run$i" "$PRODUCER" "$T/proj/$s" "$T/producer-$i-$s.tsv" "$s" > /dev/null 2>&1 || st=$?
                if [ "$st" -ne 0 ]; then
                        echo "heldout.sh: the producer exited with status $st on one snapshot; nothing scored, no ledger line" >&2
                        exit 3
                fi
                if [ -f "$T/producer-$i-$s.tsv" ]; then
                        # append the producer's rows to that tree's findings (header kept once)
                        awk 'NR > 1' "$T/producer-$i-$s.tsv" >> "$D/findings/$s.tsv"
                fi
        done
        run_group $PY "$DEV_BENCH/scripts/rulea.py" "$D" > /dev/null
        runs="$runs $D"
        i=$((i + 1))
done
first=$(echo "$runs" | awk '{ print $1 }')
$PY "$DEV_BENCH/scripts/score.py" "$first" --aggregate > "$T/report.txt"
if [ "$NRUNS" -gt 1 ]; then
        # shellcheck disable=SC2086
        $PY "$DEV_BENCH/scripts/score.py" --multi $runs --controls "$R" --out "$T/multi" --aggregate > "$T/multi.txt"
        { echo "Run 1 of $NRUNS (the first run's full report; the next lines are all $NRUNS runs)"; cat "$T/report.txt"; echo; cat "$T/multi.txt"; } > "$T/final.txt"
else
        cp "$T/report.txt" "$T/final.txt"
fi
cat "$T/final.txt"
n=$(awk -F'\t' -v h="$have" '!/^#/ && $2 == h' "$DEV_BENCH/ledger.tsv" | wc -l | tr -d ' ')
n=$((n + 1))
summary=$(awk '/^Recall/,0' "$T/final.txt" | awk 'NF' | tr '\t\n' '  ')
printf '%s\t%s\t%s\t%s\t%s\t%s\n' "$(date -u +%Y-%m-%dT%H:%M:%SZ)" "$have" "$n" "$(basename "$PRODUCER")" \
        "R=$NRUNS ${LEDGER_NOTE:--}" "$summary" >> "$DEV_BENCH/ledger.tsv"
echo "ledger.tsv: evaluation $n of this held-out batch recorded ($NRUNS run(s))"
