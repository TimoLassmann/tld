#include "tld.h"
#include "test.h"
#include <string.h>

#include <pthread.h>
#include <stdio.h>
#include <unistd.h>

/* regress-kdtree: regression tests for the kdtree fixes: the sort comparator is a proper
   three-way compare (many tied coordinates), inserts that trigger the
   periodic rebalance check print nothing to stdout, and the yard grows
   past its initial size. Nearest-neighbour search must agree with brute
   force throughout. */

/* Queries are grid points + 0.25 on each axis, so the nearest neighbour is
   unique and both searches must return the same id. */
static int check_nn(tld_kdtree *kd, struct tld_rng *rng, int vec_len, int grid)
{
        double p[2];
        for(int i = 0; i < 2000; i++){
                uint32_t id_nn = 0;
                uint32_t id_bf = 0;
                for(int j = 0; j < vec_len; j++){
                        p[j] = (double) tld_rng_int(rng, grid) + 0.25;
                }
                TEST_RUN(tld_kdtree_nn_search(kd, p, &id_nn));
                TEST_RUN(tld_kdtree_bf_search(kd, p, &id_bf));
                TEST_ASSERT(id_nn == id_bf, "nn search id %u differs from brute force id %u", id_nn, id_bf);
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

static int test_build_with_ties(void)
{
        tld_kdtree *kd = NULL;
        struct tld_rng *rng = NULL;
        double **x = NULL;
        uint32_t *ids = NULL;
        const int n = 3000;
        const int vec_len = 2;

        TEST_RUN(tld_rng_alloc(&rng, 5));
        TEST_RUN(tld_kdtree_alloc(&kd, vec_len));
        TEST_RUN(tld_galloc(&x, n, vec_len));
        TEST_RUN(tld_galloc(&ids, n));
        /* integer coordinates on a coarse grid: many exact ties per axis,
           but distinct points, so the nearest neighbour of an off-grid
           query (+0.25) is unique */
        for(int i = 0; i < n; i++){
                x[i][0] = (double) (i % 60);
                x[i][1] = (double) (i / 60);
                ids[i] = (uint32_t) i;
        }
        TEST_RUN(tld_kdtree_build(kd, x, ids, n));
        TEST_RUN(check_nn(kd, rng, vec_len, 50));

        tld_kdtree_free(kd);
        tld_gfree(x);
        tld_gfree(ids);
        tld_rng_free(rng);
        return TLD_OK;
ERROR:
        tld_kdtree_free(kd);
        if(x){
                tld_gfree(x);
        }
        if(ids){
                tld_gfree(ids);
        }
        tld_rng_free(rng);
        return TLD_FAIL;
}

static int test_insert_quiet(void)
{
        tld_kdtree *kd = NULL;
        struct tld_rng *rng = NULL;
        double p[2];
        const int vec_len = 2;
        char path[] = "/tmp/tld_kdtree_XXXXXX";
        int fd = -1;
        int saved = -1;
        long n_bytes = 0;
        int status = TLD_OK;

        TEST_RUN(tld_rng_alloc(&rng, 17));
        TEST_RUN(tld_kdtree_alloc(&kd, vec_len));

        fflush(stdout);
        fd = mkstemp(path);
        TEST_ASSERT(fd >= 0, "mkstemp failed");
        unlink(path);
        saved = dup(STDOUT_FILENO);
        TEST_ASSERT(saved >= 0, "dup failed");
        dup2(fd, STDOUT_FILENO);
        /* 12000 inserts: grows the yard past its initial 1024 nodes and runs
           the rebalance check (every 10000 inserts). Sorted input makes a deep
           tree so the rebalance itself is exercised too. */
        for(int i = 0; i < 12000 && status == TLD_OK; i++){
                p[0] = (double) i;
                p[1] = (double) (i % 7);
                status = tld_kdtree_insert(kd, p, (uint32_t) i);
        }
        fflush(stdout);
        dup2(saved, STDOUT_FILENO);
        close(saved);
        n_bytes = (long) lseek(fd, 0, SEEK_END);
        close(fd);
        fd = -1;
        TEST_ASSERT(status == TLD_OK, "tld_kdtree_insert failed");
        TEST_ASSERT(n_bytes == 0, "tld_kdtree_insert wrote %ld bytes to stdout", n_bytes);

        for(int i = 0; i < 2000; i++){
                uint32_t id_nn = 0;
                uint32_t id_bf = 0;
                p[0] = tld_rng_double(rng) * 12000.0;
                p[1] = tld_rng_double(rng) * 7.0;
                TEST_RUN(tld_kdtree_nn_search(kd, p, &id_nn));
                TEST_RUN(tld_kdtree_bf_search(kd, p, &id_bf));
                TEST_ASSERT(id_nn == id_bf, "nn search id %u differs from brute force id %u", id_nn, id_bf);
        }

        tld_kdtree_free(kd);
        tld_rng_free(rng);
        return TLD_OK;
ERROR:
        if(fd >= 0){
                close(fd);
        }
        tld_kdtree_free(kd);
        tld_rng_free(rng);
        return TLD_FAIL;
}

/* Both searches of an empty tree fail; nn_search used to leave *id as it was and
   bf_search to return id 0, both reporting TLD_OK. */
static int test_empty(void)
{
        tld_kdtree *kd = NULL;
        double p[2] = {1.0, 2.0};
        uint32_t id = 77;
        TEST_RUN(tld_kdtree_alloc(&kd, 2));
        TEST_ASSERT(tld_kdtree_nn_search(kd, p, &id) == TLD_FAIL, "nn search of an empty tree returned OK");
        TEST_ASSERT(tld_kdtree_bf_search(kd, p, &id) == TLD_FAIL, "bf search of an empty tree returned OK");
        TEST_ASSERT(id == 77, "a failed search changed *id to %u", id);
        TEST_RUN(tld_kdtree_insert(kd, p, 5));
        TEST_RUN(tld_kdtree_reset(kd));
        TEST_ASSERT(tld_kdtree_nn_search(kd, p, &id) == TLD_FAIL, "nn search after reset returned OK");
        tld_kdtree_free(kd);
        return TLD_OK;
ERROR:
        tld_kdtree_free(kd);
        return TLD_FAIL;
}

/* Searches only read the tree; they kept their recursion depth in the tree, so two
   threads searching one tree corrupted each other's descent. */
struct search_job {
        tld_kdtree *kd;
        const double *q;
        const uint32_t *want;
        int n;
        int n_wrong;
};

static void *search_worker(void *arg)
{
        struct search_job *j = arg;
        for(int round = 0; round < 20; round++){
                for(int i = 0; i < j->n; i++){
                        uint32_t id = 0;
                        if(tld_kdtree_nn_search(j->kd, (double*) (j->q + 3 * i), &id) != TLD_OK || id != j->want[i]){
                                j->n_wrong++;
                        }
                }
        }
        return NULL;
}

static int test_concurrent_search(void)
{
        tld_kdtree *kd = NULL;
        struct tld_rng *rng = NULL;
        double p[3];
        double *q = NULL;
        uint32_t *want = NULL;
        const int n_q = 500;
        pthread_t th[4];
        struct search_job job[4];

        TEST_RUN(tld_rng_alloc(&rng, 23));
        TEST_RUN(tld_kdtree_alloc(&kd, 3));
        for(int i = 0; i < 4000; i++){
                for(int j = 0; j < 3; j++){
                        p[j] = tld_rng_double(rng);
                }
                TEST_RUN(tld_kdtree_insert(kd, p, (uint32_t) i));
        }
        TEST_RUN(tld_galloc(&q, n_q * 3));
        TEST_RUN(tld_galloc(&want, n_q));
        for(int i = 0; i < n_q; i++){
                for(int j = 0; j < 3; j++){
                        q[3 * i + j] = tld_rng_double(rng);
                }
                TEST_RUN(tld_kdtree_bf_search(kd, q + 3 * i, &want[i]));
        }
        for(int t = 0; t < 4; t++){
                job[t] = (struct search_job){kd, q, want, n_q, 0};
                TEST_ASSERT(pthread_create(&th[t], NULL, search_worker, &job[t]) == 0, "pthread_create failed");
        }
        for(int t = 0; t < 4; t++){
                pthread_join(th[t], NULL);
        }
        for(int t = 0; t < 4; t++){
                TEST_ASSERT(job[t].n_wrong == 0, "thread %d: %d of %d searches wrong", t, job[t].n_wrong, 20 * n_q);
        }
        tld_gfree(q);
        tld_gfree(want);
        tld_kdtree_free(kd);
        tld_rng_free(rng);
        return TLD_OK;
ERROR:
        tld_gfree(q);
        tld_gfree(want);
        tld_kdtree_free(kd);
        tld_rng_free(rng);
        return TLD_FAIL;
}

/* Points inserted again after a reset reuse the old nodes; searches must see only the
   new coordinates. */
static int test_reset_reuse(void)
{
        tld_kdtree *kd = NULL;
        struct tld_rng *rng = NULL;
        double p[2];
        TEST_RUN(tld_rng_alloc(&rng, 29));
        TEST_RUN(tld_kdtree_alloc(&kd, 2));
        for(int round = 0; round < 2; round++){
                for(int i = 0; i < 300; i++){
                        p[0] = tld_rng_double(rng);
                        p[1] = tld_rng_double(rng);
                        TEST_RUN(tld_kdtree_insert(kd, p, (uint32_t) i));
                }
                for(int i = 0; i < 2000; i++){
                        uint32_t id_nn = 0;
                        uint32_t id_bf = 0;
                        p[0] = tld_rng_double(rng);
                        p[1] = tld_rng_double(rng);
                        TEST_RUN(tld_kdtree_nn_search(kd, p, &id_nn));
                        TEST_RUN(tld_kdtree_bf_search(kd, p, &id_bf));
                        TEST_ASSERT(id_nn == id_bf, "round %d: nn search id %u differs from brute force id %u",
                               round, id_nn, id_bf);
                }
                TEST_RUN(tld_kdtree_reset(kd));
        }
        tld_kdtree_free(kd);
        tld_rng_free(rng);
        return TLD_OK;
ERROR:
        tld_kdtree_free(kd);
        tld_rng_free(rng);
        return TLD_FAIL;
}

/* tld_kdtree_build adds to the points already in the tree and leaves x and ids alone;
   it used to replace the root, leaving the earlier points unreachable by nn_search
   while bf_search still saw them. */
static int test_build_adds(void)
{
        tld_kdtree *kd = NULL;
        double a[3][2] = {{0, 0}, {10, 0}, {0, 10}};
        double b[2][2] = {{10, 10}, {5, 5}};
        double *xa[3] = {a[0], a[1], a[2]};
        double *xb[2] = {b[0], b[1]};
        uint32_t ia[3] = {1, 2, 3};
        uint32_t ib[2] = {4, 5};
        double q[2] = {0.5, 0.5};
        uint32_t id = 0;
        TEST_RUN(tld_kdtree_alloc(&kd, 2));
        TEST_RUN(tld_kdtree_build(kd, xa, ia, 3));
        TEST_RUN(tld_kdtree_build(kd, xb, ib, 2));
        TEST_ASSERT(xa[0] == a[0] && xa[1] == a[1] && xa[2] == a[2] && ia[0] == 1 && ia[1] == 2 && ia[2] == 3,
               "tld_kdtree_build reordered its input");
        TEST_RUN(tld_kdtree_nn_search(kd, q, &id));
        TEST_ASSERT(id == 1, "nearest to (0.5,0.5) is id %u, want 1", id);
        q[0] = 9.0;
        q[1] = 9.5;
        TEST_RUN(tld_kdtree_nn_search(kd, q, &id));
        TEST_ASSERT(id == 4, "nearest to (9,9.5) is id %u, want 4", id);
        tld_kdtree_free(kd);
        return TLD_OK;
ERROR:
        tld_kdtree_free(kd);
        return TLD_FAIL;
}

/* The checks, in the order a plain run does them; arguments select by name. */
static const struct {
        const char *name;
        int (*fn)(void);
        const char *about;
} checks[] = {
        {"ties", test_build_with_ties, "build with many tied coordinates (three-way compare)"},
        {"insert-quiet", test_insert_quiet, "12000 inserts: no stdout, yard grows, rebalance"},
        {"empty", test_empty, "searching an empty tree fails"},
        {"concurrent", test_concurrent_search, "4 threads search one tree at the same time"},
        {"reset-reuse", test_reset_reuse, "points inserted after a reset reuse the nodes"},
        {"build-adds", test_build_adds, "tld_kdtree_build adds to a tree and keeps its input"},
};

int main(int argc, char *argv[])
{
        const int n_checks = (int) (sizeof checks / sizeof checks[0]);
        test_init(&argc, argv, "[CHECK ...]",
                  "Regression checks for the kdtree fixes; nearest-neighbour search must agree\n"
                  "with brute force throughout.\n"
                  "\n"
                  "CHECK names (default: all, in this order):\n"
                  "  ties          build with many tied coordinates (three-way compare)\n"
                  "  insert-quiet  12000 inserts: no stdout, yard grows, rebalance\n"
                  "  empty         searching an empty tree fails\n"
                  "  concurrent    4 threads search one tree at the same time\n"
                  "  reset-reuse   points inserted after a reset reuse the nodes\n"
                  "  build-adds    tld_kdtree_build adds to a tree and keeps its input\n"
                  "\n"
                  "Example: regress-kdtree ties");
        for(int i = 1; i < argc; i++){
                int k = 0;
                while(k < n_checks && strcmp(argv[i], checks[k].name) != 0){
                        k++;
                }
                if(k == n_checks){
                        fprintf(stderr, "regress-kdtree: no check named '%s' (see -h)\n", argv[i]);
                        return 2;
                }
        }
        for(int k = 0; k < n_checks; k++){
                int want = argc == 1;
                for(int i = 1; i < argc; i++){
                        want |= strcmp(argv[i], checks[k].name) == 0;
                }
                if(!want){
                        continue;
                }
                tld_section("%s: %s", checks[k].name, checks[k].about);
                test_expect_errors();
                TEST_RUN(checks[k].fn());
                test_expect_errors_end();
                tld_success("%s passed", checks[k].name);
        }
        return EXIT_SUCCESS;
ERROR:
        return EXIT_FAILURE;
}
