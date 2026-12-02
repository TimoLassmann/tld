#!/bin/sh
# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
# leakcheck.sh [--bench DIR] [--exclude PATH]... CHECKER_TREE
# The one exposure rule (PLAN.md stage 0, item 6). A case is EXPOSED when its definition
# names or its witness text occur in the checker's tree (source, prompts, fixtures, tests):
#   name     a definition name of one of the case's windows (cases/<id>/window.tsv, fifth
#            column) occurs as a whole word in a file of the tree;
#   witness  a line of the case's witness.c (trimmed, at least 30 characters, not a comment
#            or an #include) occurs verbatim in a file of the tree;
#   canary   the dev canary GUID occurs in the tree (reported once, not tied to a case).
# Output, one tab separated line per hit: case<TAB>how<TAB>what<TAB>file. Nothing is written
# anywhere: no temporary file is made.
# Exit status: 0 when every exposed case is listed in exposure.tsv and the canary is absent;
# 1 otherwise. Cases listed in exposure.tsv that are not exposed are printed as "clean" on
# stderr: under this rule they may return to the denominator once the prompts are clean.
# Files under the bench directory itself, and the files named by --exclude, are not part of
# the checker's tree. ctest runs this on the dev bench; heldout.sh applies the same rule to
# the held-out bench with --bench.
set -eu
. "$(dirname "$0")/lib.sh"
B=$BENCH
EXCL=""
while [ $# -gt 0 ]; do
        case $1 in
        --bench) B=$2; shift 2 ;;
        --exclude) EXCL="$EXCL $2"; shift 2 ;;
        -*) die "unknown option $1" ;;
        *) break ;;
        esac
done
[ $# -eq 1 ] || die "usage: leakcheck.sh [--bench DIR] [--exclude PATH]... CHECKER_TREE"
TREE=$1
[ -d "$TREE" ] || { echo "leakcheck: $TREE does not exist: nothing exposed" >&2; exit 0; }
CANARY_ID=$(awk '{ print $2; exit }' "$B/CANARY")
excl_args=""
for e in "$B" $EXCL; do
        excl_args="$excl_args --exclude-dir=$(basename "$e") --exclude=$(basename "$e")"
done

# first_file PATTERN-ARGS...: first file of the tree that matches, or nothing
hit() { # hit MODE PATTERN: MODE is -w (whole word) or -F (fixed string)
        # shellcheck disable=SC2086
        grep -rl$1 $excl_args -e "$2" "$TREE" 2>/dev/null | head -1
}

status=0
exposed=""
for dir in "$B"/cases/*/; do
        c=$(basename "$dir")
        found=0
        if [ -f "$dir/window.tsv" ]; then
                for n in $(awk -F'\t' '$1 == "window" && $5 != "-" { print $5 }' "$dir/window.tsv" | sort -u); do
                        f=$(hit w "$n")
                        if [ -n "$f" ]; then printf '%s\tname\t%s\t%s\n' "$c" "$n" "$f"; found=1; fi
                done
        fi
        w=$(tsv1 "$dir/case.tsv" witness)
        if [ -f "$dir/$w" ]; then
                # read the qualifying lines without a temporary file
                while IFS= read -r line; do
                        f=$(hit F "$line")
                        if [ -n "$f" ]; then printf '%s\twitness\t%s\t%s\n' "$c" "$line" "$f"; found=1; fi
                done <<EOF
$(awk '{ sub(/^[ \t]+/, ""); sub(/[ \t]+$/, "") }
        length($0) >= 30 && $0 !~ /^(\/\/|\/\*|\*|#include)/ { print }' "$dir/$w" | sort -u)
EOF
        fi
        if [ $found = 1 ]; then
                exposed="$exposed $c"
                if ! awk -F'\t' -v c="$c" '!/^#/ && $1 == c { f = 1 } END { exit !f }' "$B/exposure.tsv"; then
                        echo "leakcheck: $c is exposed and not listed in exposure.tsv" >&2
                        status=1
                fi
        fi
done
f=$(hit F "$CANARY_ID")
if [ -n "$f" ]; then
        printf -- '-\tcanary\t%s\t%s\n' "$CANARY_ID" "$f"
        echo "leakcheck: the dev canary is in the checker's tree" >&2
        status=1
fi
for c in $(awk -F'\t' '!/^#/ && $1 != "case" { print $1 }' "$B/exposure.tsv" | sort -u); do
        case " $exposed " in
        *" $c "*) ;;
        *) echo "clean $c (listed in exposure.tsv, not exposed in $TREE)" >&2 ;;
        esac
done
exit $status
