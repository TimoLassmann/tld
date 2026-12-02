#!/bin/sh
# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
# run_one.sh RUN tree SNAP [CASE] | RUN witness CASE: one job of run_controls.sh.
set -eu
. "$(dirname "$0")/lib.sh"
RUN=$1; what=$2; shift 2
R="$BENCH/results/$RUN"
RAW="$WORK/raw/$RUN"
case $what in
tree)
        S=$1; C=${2:-}
        label=$S; [ -z "$C" ] || label="$S+$C"
        O="$RAW/$label"
        rm -rf "$O"
        if [ -n "$C" ]; then sh "$BENCH/scripts/controls.sh" "$S" "$C" "$O"; else sh "$BENCH/scripts/controls.sh" "$S" "$O"; fi
        ;;
witness)
        C=$1; label="witness+$C"
        O="$RAW/$label"
        rm -rf "$O"
        plat=$(tsv1 "$BENCH/cases/$C/case.tsv" platform)
        mkdir -p "$O/raw"
        if [ "$plat" != any ] && { [ "$plat" != linux ] || [ "$(uname -s)" != Linux ]; }; then
                # the platform the case needs is not this one: nothing runs
                pre=$(tsv1 "$BENCH/cases/$C/case.tsv" pre)
                echo "$pre" > "$O/label"; (cd "$(tree_for "$pre")" && pwd -P) > "$O/tree"
                for m in asan ubx; do echo "not-run (platform $plat)" > "$O/raw/$m-witness.status"; done
        else
                sh "$BENCH/scripts/wcontrols.sh" "$C" "$O"
        fi
        ;;
*) die "unknown job $what" ;;
esac
$PY "$BENCH/scripts/normalise.py" "$RUN" "$O" > /dev/null
cp "$O/findings.tsv" "$R/findings/$label.tsv"
# status: everything that is not an ordinary completed run
{
        echo "# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d"
        # every control that ran on this tree (so that "no finding" reads as a miss)
        if [ -f "$O/controls" ]; then
                for ctl in $(cat "$O/controls"); do printf '%s\tcontrol\tran\n' "$ctl"; done
        fi
        for st in "$O"/raw/*-witness.status; do
                [ -f "$st" ] || continue
                printf '%s\twitness\t%s\n' "$(basename "$st" .status)" "$(cat "$st")"
        done
        for d in "$O"/raw/*-tests; do
                [ -d "$d" ] || continue
                ctl=$(basename "$d")
                [ ! -f "$d/BUILD_FAILED" ] || printf '%s\tlibrary\tbuild-failed\n' "$ctl"
                [ ! -f "$d/NOT_BUILT" ] || while read -r t; do printf '%s\t%s\tnot-built\n' "$ctl" "$t"; done < "$d/NOT_BUILT"
                for s in "$d"/*.status; do
                        [ -f "$s" ] || continue
                        v=$(cat "$s")
                        n=$(basename "$s" .txt.status)
                        case $v in
                        142) printf '%s\t%s\ttimeout\n' "$ctl" "$n" ;;
                        0) ;;
                        *) printf '%s\t%s\texit %s\n' "$ctl" "$n" "$v" ;;
                        esac
                done
                [ ! -f "$d/NO_TARGETS" ] || printf '%s\ttargets\tnone\n' "$ctl"
                [ ! -f "$d/LIMIT" ] || printf '%s\tlimit\t%s\n' "$ctl" "$(cat "$d/LIMIT")"
                if [ -f "$d/reach.tsv" ]; then
                        while IFS="$(printf '\t')" read -r rc rv; do printf '%s\treach %s\t%s\n' "$ctl" "$rc" "$rv"; done < "$d/reach.tsv"
                fi
                for cv in "$d"/*.coverage; do
                        [ -f "$cv" ] || continue
                        set -- $(cat "$cv")
                        printf '%s\t%s\toom-sweep %s of %s\n' "$ctl" "$(basename "$cv" .coverage)" "$1" "$2"
                done
        done
        for t in "$O"/raw/*.time; do
                [ -f "$t" ] || continue
                printf '%s\tseconds\t%s\n' "$(basename "$t" .time)" "$(awk '{s += $1} END {print s}' "$t")"
        done
} > "$R/status/$label.tsv"
echo "$label done"
