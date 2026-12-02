#!/bin/sh
# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
# build.sh TREE SNAPSHOT MODE OUT SOURCE...
# Compile one program (a witness or one of the project's tests) together with the
# snapshot's library, as snapshot.tsv says (tu, impl, include, cflags, libs).
# MODE: plain   -g -O1
#       asan    ASan + UBSan (UBSan recovers: it reports and goes on)
#       ubx     UBSan's checks of defined-but-suspicious behaviour (integer wrap,
#               implicit conversions, float division by zero)
#       tsan    ThreadSanitizer
#       oom     ASan + UBSan with scripts/oomshim.h force-included in every file
#       judge   ASan + UBSan + float-divide-by-zero, no recovery (producer witnesses)
# Relative SOURCE paths are relative to TREE. Compiler output goes to OUT.log.
# LIBDIR=DIR links the objects of DIR (made by buildlib.sh, same MODE) instead of compiling
# the library translation units again (rulea.py builds each tree's library once).
# NOLIB=1 leaves the library out (for a witness that compiles one library file into
# itself to reach static functions; case.tsv: witness_link none).
set -eu
. "$(dirname "$0")/lib.sh"
[ $# -ge 5 ] || die "usage: build.sh TREE SNAPSHOT MODE OUT SOURCE..."
TREE=$(cd "$1" && pwd -P); S=$(snapfile "$2"); MODE=$3; OUT=$4; shift 4

MF=$(mode_flags "$MODE")
# SHIM=1 force-includes oomshim.h in any mode (a witness written for the oom mode)
[ "${SHIM:-0}" != 1 ] || [ "$MODE" = oom ] || MF="$MF -include $BENCH/scripts/oomshim.h"

INC=""
for d in $(tsvall "$S" include); do INC="$INC -I$d"; done
CFLAGS=$(tsv1 "$S" cflags)
LIBS=$(tsv1 "$S" libs)

SRCS=""
for f in "$@"; do SRCS="$SRCS $f"; done
if [ "${NOLIB:-0}" != 1 ] && [ -n "${LIBDIR:-}" ]; then
        for f in "$LIBDIR"/lib*.o; do SRCS="$SRCS $f"; done
elif [ "${NOLIB:-0}" != 1 ]; then
        for f in $(tsvall "$S" tu); do SRCS="$SRCS $f"; done
fi
if [ "${NOLIB:-0}" != 1 ] && [ -z "${LIBDIR:-}" ] && [ -n "$(tsv1 "$S" impl)" ]; then
        tsvall "$S" impl > "$OUT.impl.c"
        SRCS="$SRCS $OUT.impl.c"
fi

# Compile from inside the tree so that file names in diagnostics and sanitizer reports
# are relative to it.
cd "$TREE"
# shellcheck disable=SC2086
$CLANG $CFLAGS $MF $INC -o "$OUT" $SRCS $LIBS > "$OUT.log" 2>&1
