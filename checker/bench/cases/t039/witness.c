/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t039: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* Grow a string buffer towards INT_MAX bytes in 256 MiB pieces. The append that would
   pass INT_MAX must fail and leave the buffer unchanged (about 2.3 GB of memory). */
int main(void)
{
        const int piece = (1 << 28) - 1;
        char *p = malloc((size_t) piece + 1);
        tld_strbuf *b = NULL;
        if(p == NULL || tld_strbuf_alloc(&b, 1024) != OK){
                return 3;
        }
        memset(p, 'a', (size_t) piece);
        p[piece] = 0;
        while(b->len <= INT_MAX - 1 - piece){
                if(tld_append(b, p) != OK){
                        return 3; /* out of memory on this machine: not a verdict */
                }
        }
        int len = b->len;
        int r = tld_append(b, p);
        int bad = r == OK || b->len != len || b->str[len] != 0;
        tld_strbuf_free(b);
        free(p);
        return bad;
}
