#!/bin/sh
# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
# project_tree.sh [--full] SNAPSHOT TREE DEST
# Make the project directory a checker is given for SNAPSHOT: a copy of the materialised
# TREE outside the bench, with only what the build and the index need, and a tldcheck.tsv.
# It is the one place that turns a snapshot.tsv into a tldcheck.tsv, so run_checker.sh,
# heldout.sh, judge_truth.sh, index_windows.sh and judge_clean.sh show the checker the same
# project.
#   kept          the files named by `tu`, by `libfile` (the library's own sources and
#                 headers) and the files an `impl` line includes; the headers among them
#                 are the project's `header` keys. Nothing else: no tests, no COPYING, no
#                 tools. --full keeps the whole tree and every `include` directory instead
#                 (judge_clean.sh needs the project's own tests).
#   canary        a line that holds the benchmark's canary is blanked (the line stays, so line
#                 numbers do not change).
#   tldcheck.tsv  tu, impl, include (only the directories that exist in DEST), header,
#                 cflags, libs.
# DEST must not exist. It is the caller's: this script removes it only when it fails.
# snapshot.tsv has no `header` key: the `libfile` entries that end in .h are the headers.
set -eu
. "$(dirname "$0")/lib.sh"
FULL=0
if [ "${1:-}" = --full ]; then FULL=1; shift; fi
[ $# -eq 3 ] || die "usage: project_tree.sh [--full] SNAPSHOT TREE DEST"
SNAP=$1; S=$(snapfile "$1"); TREE=$(cd "$2" && pwd -P) || die "no tree $2"; DEST=$3
[ ! -e "$DEST" ] || die "$DEST exists"
mkdir -p "$DEST"
DEST=$(cd "$DEST" && pwd -P)
_failed=1
on_exit 'if [ -n "$_failed" ]; then rm -rf "$DEST"; fi'

if [ "$FULL" = 1 ]; then
        (cd "$TREE" && tar -cf - --exclude .git .) | (cd "$DEST" && tar -xf -)
else
        # tu, libfile (globs), and what the impl lines include
        files=$( (cd "$TREE" || exit 1
                for g in $(tsvall "$S" tu) $(tsvall "$S" libfile); do
                        for f in $g; do if [ -f "$f" ]; then echo "$f"; fi; done
                done
                tsvall "$S" impl | sed -n 's/^[[:space:]]*#[[:space:]]*include[[:space:]]*"\([^"]*\)".*/\1/p' | while read -r h; do
                        if [ -f "$h" ]; then echo "$h"; continue; fi
                        for d in $(tsvall "$S" include); do
                                if [ -f "$d/$h" ]; then echo "$d/$h"; break; fi
                        done
                done) | sed 's|^\./||' | sort -u)
        [ -n "$files" ] || die "snapshot $SNAP names no file"
        for f in $files; do
                mkdir -p "$DEST/$(dirname "$f")"
                cp "$TREE/$f" "$DEST/$f"
        done
fi

# blank the canary line of every C file (the line stays: line numbers do not change)
(cd "$DEST" && find . -type f \( -name '*.c' -o -name '*.h' \) -print | while read -r f; do
        if grep -q 'TLDCHECK-BENCH' "$f"; then
                sed 's/.*TLDCHECK-BENCH.*//' "$f" > "$f.blank.$$"
                cat "$f.blank.$$" > "$f"
                rm -f "$f.blank.$$"
        fi
done)

{
        for f in $(tsvall "$S" tu); do printf 'tu\t%s\n' "$f"; done
        tsvall "$S" impl | while IFS= read -r l; do printf 'impl\t%s\n' "$l"; done
        for d in $(tsvall "$S" include); do
                if [ -d "$DEST/$d" ]; then printf 'include\t%s\n' "$d"; fi
        done
        (cd "$DEST" && for g in $(tsvall "$S" libfile); do
                for f in $g; do
                        case $f in *.h) if [ -f "$f" ]; then echo "$f"; fi ;; esac
                done
        done) | sort -u | while read -r h; do printf 'header\t%s\n' "$h"; done
        c=$(tsv1 "$S" cflags); if [ -n "$c" ]; then printf 'cflags\t%s\n' "$c"; fi
        l=$(tsv1 "$S" libs); if [ -n "$l" ]; then printf 'libs\t%s\n' "$l"; fi
} > "$DEST/tldcheck.tsv"
_failed=
