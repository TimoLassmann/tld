/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t018: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"

/* A buffer the caller hands in stays the caller's when the call fails. */
int main(void)
{
        tld_strbuf *mine = NULL;
        if(tld_strbuf_alloc(&mine, 64) != OK){
                return 3;
        }
        if(tld_get_full_path(&mine, "/no/such/file/anywhere/at/all") != FAIL){
                return 2;
        }
        /* the caller still owns mine: use it and free it */
        if(tld_append(mine, "still mine") != OK){
                return 1;
        }
        tld_strbuf_free(mine);
        return 0;
}
