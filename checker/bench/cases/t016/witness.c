/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t016: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"

int main(void)
{
        tl_bitfield *a = NULL;
        tl_bitfield *b = NULL;
        tl_bitfield *m = NULL;
        tl_bitfield *full = NULL;
        int32_t dist = -1;
        if(tl_bitfield_alloc(&a, 1024) != OK || tl_bitfield_alloc(&b, 1024) != OK ||
           tl_bitfield_alloc(&m, 64) != OK || tl_bitfield_alloc(&full, 1024) != OK){
                return 3;
        }
        tl_bitfield_set(a, 1000);
        /* a mask shorter than the fields must be refused */
        if(tl_bitfield_hamming(a, b, m, &dist) != FAIL){
                return 1;
        }
        for(int i = 0; i < 1024; i++){
                tl_bitfield_set(full, i);
        }
        if(tl_bitfield_hamming(a, b, full, &dist) != OK || dist != 1){
                return 2;
        }
        tl_bitfield_free(a);
        tl_bitfield_free(b);
        tl_bitfield_free(m);
        tl_bitfield_free(full);
        return 0;
}
