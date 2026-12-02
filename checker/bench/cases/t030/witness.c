/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t030: exits 0 when the behaviour is correct, non-zero when it is not. */
/* Built with scripts/oomshim.h (witness_mode oom): oomshim_count and oomshim_fail_at
   come from there. Each allocation tld_hash_add makes for a new key fails in turn; every
   call must then return FAIL (or OK) without touching invalid memory. */
#include "tld.h"

int main(void)
{
        tld_hash *h = NULL;
        if(tld_hash_alloc(&h, 64) != OK){
                return 3;
        }
        for(long k = 1; ; k++){
                oomshim_fail_at = oomshim_count + k;
                int r = tld_hash_add(&h, "key", "value");
                oomshim_fail_at = 0;
                if(r == OK){
                        break;
                }
        }
        char *v = NULL;
        if(tld_hash_get(h, "key", &v) != OK || v == NULL){
                return 2;
        }
        tld_hash_free(h);
        return 0;
}
