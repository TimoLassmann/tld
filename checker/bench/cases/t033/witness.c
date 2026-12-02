/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t033: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"
#include <string.h>

/* Storing back the value just read for the same key keeps it. */
int main(void)
{
        tld_hash *h = NULL;
        char *v = NULL;
        if(tld_hash_add(&h, "k", "value") != OK || tld_hash_get(h, "k", &v) != OK){
                return 3;
        }
        if(tld_hash_add(&h, "k", v) != OK){
                return 2;
        }
        v = NULL;
        if(tld_hash_get(h, "k", &v) != OK || v == NULL){
                return 2;
        }
        int bad = strcmp(v, "value") != 0;
        tld_hash_free(h);
        return bad;
}
