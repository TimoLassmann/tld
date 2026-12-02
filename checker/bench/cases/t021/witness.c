/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t021: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"
#include <pthread.h>

/* tld_thread_pool_wait returns when all added jobs have run. Whether a wait that checks
   only the running count returns early depends on the moment it looks, so the scenario is
   repeated; one early return is a failure. */
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static int done = 0;

static void job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        (void) p; (void) data; (void) start; (void) end; (void) thread_id;
        pthread_mutex_lock(&mu);
        done++;
        pthread_mutex_unlock(&mu);
}

int main(void)
{
        const int n = 1000;
        for(int round = 0; round < 100; round++){
                tld_thread_pool *pool = NULL;
                int seen;
                done = 0;
                if(tld_thread_pool_create(&pool, 0.0, 2) != OK){
                        return 3;
                }
                for(int i = 0; i < n; i++){
                        if(tld_thread_pool_add(pool, job, NULL, i, i + 1) != OK){
                                return 3;
                        }
                }
                tld_thread_pool_wait(pool);
                pthread_mutex_lock(&mu);
                seen = done;
                pthread_mutex_unlock(&mu);
                tld_thread_pool_free(pool);
                if(seen != n){
                        return 1;
                }
        }
        return 0;
}
