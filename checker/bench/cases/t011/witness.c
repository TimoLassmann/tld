/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t011: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"

int main(void)
{
        double w[3] = {1.0, 2.0, 3.0};
        struct rng_dist *d = NULL;
        if(tl_random_sdist_init(&d, w, 0, 1) != FAIL){
                return 1;
        }
        d = NULL;
        if(tl_random_sdist_init(&d, w, -1, 1) != FAIL){
                return 2;
        }
        d = NULL;
        if(tl_random_sdist_init(&d, w, 3, 1) != OK){
                return 3;
        }
        tl_random_sdist_free(d);
        return 0;
}
