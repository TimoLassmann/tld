/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t013: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"

/* A Fisher-Yates shuffle gives each of the 6 permutations of 3 elements probability
   1/6. Seeded, so the outcome is fixed. The chi-square bound is the 1e-5 upper tail of
   chi-square with 5 degrees of freedom (about 30); the shuffle that picks j over the
   whole array gives values in the thousands. */
static int perm_index(const int32_t *a)
{
        static const int p[6][3] = {{0,1,2},{0,2,1},{1,0,2},{1,2,0},{2,0,1},{2,1,0}};
        for(int k = 0; k < 6; k++){
                if(a[0] == p[k][0] && a[1] == p[k][1] && a[2] == p[k][2]){
                        return k;
                }
        }
        return -1;
}

int main(void)
{
        struct rng_state *rng = NULL;
        const int n_trials = 120000;
        const double expect = n_trials / 6.0;
        int count[6] = {0};
        double chi2 = 0.0;
        if(init_rng(&rng, 42) != OK){
                return 3;
        }
        for(int t = 0; t < n_trials; t++){
                int32_t a[3] = {0, 1, 2};
                if(tld_shuffle_int32_t(a, 3, rng) != OK){
                        return 3;
                }
                int k = perm_index(a);
                if(k < 0){
                        return 2;
                }
                count[k]++;
        }
        for(int k = 0; k < 6; k++){
                double d = count[k] - expect;
                chi2 += d * d / expect;
        }
        free_rng(rng);
        return chi2 < 30.0 ? 0 : 1;
}
