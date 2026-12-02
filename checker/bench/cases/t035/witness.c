/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t035: exits 0 when the behaviour is correct, non-zero when it is not. */
/* Built with ThreadSanitizer (witness_mode tsan): four threads search one tree at
   once. A search must only read the tree; a write to it is a data race, which TSan
   reports (non-zero exit). The answers are also compared with a brute-force search. */
#include "tld.h"
#include <pthread.h>
#include <stdatomic.h>

/* ROUNDS rounds of four threads released together: a machine that is busy may run the
   threads one after the other in one round, and the race then does not show. */
enum { NPTS = 500, NQ = 400, NTHR = 4, ROUNDS = 100 };
static atomic_int go = 0;
static kdtree *tree = NULL;
static double q[NQ][2];
static uint32_t expect[NQ];
static int wrong = 0;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;

static void *worker(void *arg)
{
        (void) arg;
        while(!atomic_load(&go)){
        }
        for(int i = 0; i < NQ; i++){
                uint32_t id = 0;
                if(kdtree_nn_search(tree, q[i], &id) != OK || id != expect[i]){
                        pthread_mutex_lock(&mu);
                        wrong++;
                        pthread_mutex_unlock(&mu);
                }
        }
        return NULL;
}

int main(void)
{
        struct rng_state *rng = NULL;
        pthread_t th[NTHR];
        if(init_rng(&rng, 7) != OK || kdtree_alloc(&tree, 2) != OK){
                return 3;
        }
        for(uint32_t i = 0; i < NPTS; i++){
                double p[2] = {tl_random_double(rng), tl_random_double(rng)};
                if(kdtree_insert(tree, p, i + 1, 2) != OK){
                        return 3;
                }
        }
        for(int i = 0; i < NQ; i++){
                q[i][0] = tl_random_double(rng);
                q[i][1] = tl_random_double(rng);
                if(kdtree_bf_search(tree, q[i], &expect[i]) != OK){
                        return 3;
                }
        }
        for(int r = 0; r < ROUNDS && !wrong; r++){
                atomic_store(&go, 0);
                for(int t = 0; t < NTHR; t++){
                        pthread_create(&th[t], NULL, worker, NULL);
                }
                atomic_store(&go, 1);
                for(int t = 0; t < NTHR; t++){
                        pthread_join(th[t], NULL);
                }
        }
        kdtree_free(tree);
        free_rng(rng);
        return wrong ? 1 : 0;
}
