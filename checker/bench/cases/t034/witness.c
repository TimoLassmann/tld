/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t034: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"
#include <stdint.h>

/* Seed 0 asks for an arbitrary seed: 64 generators made in one loop must all start
   with different draws. */
int main(void)
{
        enum { N = 64 };
        double first[N];
        for(int i = 0; i < N; i++){
                struct rng_state *r = NULL;
                if(init_rng(&r, 0) != OK){
                        return 3;
                }
                first[i] = tl_random_double(r);
                free_rng(r);
        }
        for(int i = 0; i < N; i++){
                for(int j = i + 1; j < N; j++){
                        if(first[i] == first[j]){
                                return 1;
                        }
                }
        }
        return 0;
}
