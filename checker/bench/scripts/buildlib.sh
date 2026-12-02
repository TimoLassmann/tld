#!/bin/sh
# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
# buildlib.sh TREE SNAPSHOT MODE LIBDIR
# Compile the snapshot's library translation units (snapshot.tsv: tu, impl, include, cflags)
# once, in build mode MODE (see build.sh), into LIBDIR/lib<N>.o. A program is then built
# against them with `LIBDIR=LIBDIR build.sh TREE SNAPSHOT MODE OUT SOURCE...`, which links the
# objects instead of compiling the library again. LIBDIR is the caller's: it must be under a
# directory the caller removes (rulea.py makes it in its own temporary directory).
set -eu
. "$(dirname "$0")/lib.sh"
[ $# -eq 4 ] || die "usage: buildlib.sh TREE SNAPSHOT MODE LIBDIR"
TREE=$(cd "$1" && pwd -P); S=$(snapfile "$2"); MODE=$3
mkdir -p "$4"
LIBDIR=$(cd "$4" && pwd -P)
MF=$(mode_flags "$MODE")
INC=""
for d in $(tsvall "$S" include); do INC="$INC -I$d"; done
CFLAGS=$(tsv1 "$S" cflags)
TUS=$(tsvall "$S" tu)
if [ -n "$(tsv1 "$S" impl)" ]; then
        tsvall "$S" impl > "$LIBDIR/impl.c"
        TUS="$TUS $LIBDIR/impl.c"
fi
cd "$TREE"
i=0
for tu in $TUS; do
        i=$((i + 1))
        # shellcheck disable=SC2086
        $CLANG $CFLAGS $MF $INC -c -o "$LIBDIR/lib$i.o" "$tu" >> "$LIBDIR/lib.log" 2>&1
done
