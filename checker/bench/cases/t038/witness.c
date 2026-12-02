/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t038: exits 0 when the behaviour is correct, non-zero when it is not. */
#include <errno.h>
#include "tld.h"

/* A caller that logs and then reports strerror(errno) must see its own errno: the
   message functions must leave errno as they found it. stdout and stderr go to files
   here (not a terminal), as in a batch job. */
int main(void)
{
        int bad = 0;
        errno = EDOM;
        LOG_MSG("witness: %s", "a log message");
        if(errno != EDOM){
                bad |= 1;
        }
        errno = EDOM;
        WARNING_MSG("witness: %s", "a warning");
        if(errno != EDOM){
                bad |= 2;
        }
        errno = EDOM;
        tld_message(MESSAGE_TYPE_ERROR, "witness: %s", "an error message");
        if(errno != EDOM){
                bad |= 4;
        }
        return bad;
}
