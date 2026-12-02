/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t020: exits 0 when the behaviour is correct, non-zero when it is not.
 * Linux/glibc only (platform linux): on macOS <error.h> does not exist, so the witness
 * does not compile and the case is "not run". */
#include <error.h>
#include "tld.h"

/* A program that uses glibc's error(3) and links the library must get glibc's
   error. While the library exports its own error(), that one is called instead
   (dynamic link: wrong function, crash on the NULL format; static link: duplicate
   symbol). */
int main(void)
{
        error(0, 0, "%s", "witness: glibc error(3) was called");
        return 0;
}
