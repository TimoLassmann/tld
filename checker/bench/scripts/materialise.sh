#!/bin/sh
# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
# materialise.sh SNAPSHOT DEST [PATCH]
# Write the source tree of SNAPSHOT into DEST (which must not exist), then apply PATCH
# (a case's fix.patch) if given. tld snapshots come from git (git archive, never .git);
# vendored and seeded snapshots are copied from snapshots/<id>/tree.
set -eu
. "$(dirname "$0")/lib.sh"
[ $# -ge 2 ] || die "usage: materialise.sh SNAPSHOT DEST [PATCH]"
S=$(snapfile "$1")
DEST=$2
PATCH=${3:-}
[ ! -e "$DEST" ] || die "$DEST exists"
mkdir -p "$DEST"
src=$(tsv1 "$S" source)
case $src in
git\ *)
        git -C "$REPO" archive "${src#git }" | tar -x -C "$DEST"
        ;;
tree)
        cp -R "$BENCH/snapshots/$1/tree/." "$DEST/"
        ;;
*)
        die "snapshot $1: unknown source '$src'"
        ;;
esac
# drop: files removed from the tree (a generated copy of the library, named in snapshot.tsv)
for f in $(tsvall "$S" drop); do rm -f "$DEST/$f"; done
if [ -n "$PATCH" ]; then
        patch -s -p1 -d "$DEST" < "$PATCH" || die "patch $PATCH does not apply to $1"
fi
