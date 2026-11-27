#include "tld.h"
#include "test.h"
#include <stdio.h>
#include <time.h>

/* CPU time on stderr (tld_kv); TLD_START_TIMER/TLD_END_TIMER measure wall-clock time */
#define T_START clock_t t0_ = clock();
#define T_END(WHAT) tld_kv(WHAT, "%.3f s cpu", (double)(clock() - t0_) / CLOCKS_PER_SEC);

int test_search_speed(int n);
int test_random_inserts(void);
int test_build_opt_tree(void);

int rnd_mat_alloc(double ***mat, int dim1, int dim2, int seed);
int rnd_mat_free(double **x, int dim1);

/* unit-kdtree X,Y ... QX,QY: nearest neighbour of the last point among the others. */
static int demo(int n, char **args)
{
        tld_kdtree *kd = NULL;
        double **pts = NULL;
        double q[2];
        uint32_t id_nn = 0;
        uint32_t id_bf = 0;
        int np = n - 1;
        if(np < 1){
                TEST_FAIL("give at least one point and a query point");
        }
        TEST_RUN(tld_galloc(&pts, n, 2));
        for(int i = 0; i < n; i++){
                if(sscanf(args[i], "%lf,%lf", &pts[i][0], &pts[i][1]) != 2){
                        TEST_FAIL("expected X,Y, got %s", args[i]);
                }
        }
        q[0] = pts[np][0];
        q[1] = pts[np][1];
        tld_section("%d points, query (%g, %g)", np, q[0], q[1]);
        TEST_RUN(tld_kdtree_alloc(&kd, 2));
        for(int i = 0; i < np; i++){
                TEST_RUN(tld_kdtree_insert(kd, pts[i], (uint32_t)i));
                tld_debug("insert #%d (%g, %g)", i, pts[i][0], pts[i][1]);
        }
        TEST_RUN(tld_kdtree_rebalance(kd));
        TEST_RUN(tld_kdtree_nn_search(kd, q, &id_nn));
        TEST_RUN(tld_kdtree_bf_search(kd, q, &id_bf));
        fprintf(stdout, "nearest (k-d tree):    #%u (%g, %g)\n", id_nn, pts[id_nn][0], pts[id_nn][1]);
        fprintf(stdout, "nearest (brute force): #%u (%g, %g)\n", id_bf, pts[id_bf][0], pts[id_bf][1]);
        if(id_nn == id_bf){
                tld_success("both searches agree");
        } else {
                tld_warn("searches differ (equal distances?)");
        }
        tld_kdtree_free(kd);
        tld_gfree(pts);
        return TLD_OK;
ERROR:
        if(kd){
                tld_kdtree_free(kd);
        }
        tld_gfree(pts);
        return TLD_FAIL;
}

int main(int argc, char *argv[])
{
        test_init(&argc, argv, "[X,Y ... QX,QY]",
                  "With no arguments: builds a 1032-point tree in 1000 dimensions (build,\n"
                  "reset, insert, rebalance), checks k-d against brute-force search after random\n"
                  "inserts, and times both searches on 1000..100000 points.\n"
                  "With points: inserts every X,Y but the last into a 2-D tree and prints the\n"
                  "nearest neighbour of the last one (QX,QY) by k-d and by brute-force search.\n"
                  "Example: unit-kdtree 0,0 1,1 5,5 0.9,1.2");
        if(argc > 1){
                TEST_RUN(demo(argc - 1, argv + 1));
                return EXIT_SUCCESS;
        }
        tld_section("build an optimal tree");
        TEST_RUN(test_build_opt_tree());
        tld_success("built");

        tld_section("random inserts");
        TEST_RUN(test_random_inserts());
        tld_success("k-d and brute-force search agree");

        tld_section("search speed");
        for(int i = 1000; i < 1000000;i = i *10){
                test_search_speed(i);
        }
        tld_success("1000 searches timed on trees of 1000, 10000 and 100000 points");

        return EXIT_SUCCESS;
ERROR:
        return EXIT_FAILURE;
}

int test_search_speed(int n)
{
        tld_kdtree* kd = NULL;
        struct tld_rng* rng = NULL;
        double* p = NULL;
        int vec_len = 2;

        TEST_RUN(tld_kdtree_alloc(&kd, vec_len));

        TEST_RUN(tld_galloc(&p, vec_len));
        TEST_RUN(tld_rng_alloc(&rng,0));

        for(int i = 0; i < n;i++){
                for(int j = 0; j < vec_len;j++){
                        p[j] = tld_rng_double(rng);
                }
                tld_kdtree_insert(kd, p, i);
        }

        tld_rng_set_seed(rng, 42);
        tld_kv("points", "%d", n);
        {
        T_START
        for(int i = 0; i < 1000;i++){
                for(int j = 0; j < vec_len;j++){
                        p[j] = tld_rng_double(rng);
                }
                uint32_t id_bf;
                tld_kdtree_bf_search(kd,p,&id_bf);
        }
        T_END("brute")
        }
        tld_rng_set_seed(rng, 42);
        {
        T_START
        for(int i = 0; i < 1000;i++){
                for(int j = 0; j < vec_len;j++){
                        p[j] = tld_rng_double(rng);
                }
                uint32_t id_nn;
                tld_kdtree_nn_search(kd,p,&id_nn);
        }
        T_END("k-d tree")
        }

        tld_gfree(p);
        tld_kdtree_free(kd);
        tld_rng_free(rng);
        return TLD_OK;
ERROR:
        if(p){
                tld_gfree(p);
        }

        tld_kdtree_free(kd);
        tld_rng_free(rng);
        return TLD_FAIL;
}

int test_random_inserts(void)
{
        tld_kdtree* kd = NULL;
        struct tld_rng* rng = NULL;
        double* p = NULL;
        int vec_len = 2;

        TEST_RUN(tld_kdtree_alloc(&kd, vec_len));

        TEST_RUN(tld_galloc(&p, vec_len));
        TEST_RUN(tld_rng_alloc(&rng,0));

        for(int i = 0; i < 15;i++){
                for(int j = 0; j < vec_len;j++){
                        p[j] = tld_rng_double(rng);
                }
                tld_kdtree_insert(kd, p, i);
        }
        tld_kdtree_rebalance(kd);

        tld_debug("Insertion done - let's search !");
        for(int i = 0; i < 1;i++){
                for(int j = 0; j < vec_len;j++){
                        p[j] = tld_rng_double(rng);
                }
                uint32_t id_nn;
                uint32_t id_bf;
                tld_kdtree_nn_search(kd,p,&id_nn);
                tld_kdtree_bf_search(kd,p,&id_bf);
                TEST_ASSERT(id_bf == id_nn, "Different ID!!!!");

        }

        tld_gfree(p);
        tld_kdtree_free(kd);
        tld_rng_free(rng);
        return TLD_OK;
ERROR:
        if(p){
                tld_gfree(p);
        }

        tld_kdtree_free(kd);
        tld_rng_free(rng);
        return TLD_FAIL;
}

int test_build_opt_tree(void)
{
        tld_kdtree* kd = NULL;

        double** x = NULL;
        uint32_t* ids = NULL;
        int dim1 = 1032;
        int dim2 = 1000;

        TEST_RUN(tld_kdtree_alloc(&kd, dim2));

        TEST_RUN(rnd_mat_alloc(&x,dim1 , dim2, 0));

        TEST_RUN(tld_galloc(&ids, dim1));
        for(int i = 0;i < dim1;i++){
                ids[i] = i;
        }

        {
        T_START
                tld_kdtree_build(kd, x, ids, dim1);

        T_END("build")
        }

        tld_kdtree_reset(kd);
        tld_kdtree_build(kd, x, ids, dim1);
        tld_kdtree_reset(kd);
        for(int i = 0; i < dim1;i++){
                tld_kdtree_insert(kd, x[i], i);
        }

        tld_kdtree_rebalance(kd);

        rnd_mat_free(x, dim1);
        tld_gfree(ids);
        tld_kdtree_free(kd);
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int rnd_mat_alloc(double ***mat, int dim1, int dim2, int seed)
{
        struct tld_rng* rng = NULL;
        double** x = NULL;

        TEST_RUN(tld_rng_alloc(&rng,seed));

        TEST_ASSERT((x = calloc(dim1, sizeof(double *))) != NULL, "No memory");
        for(int i = 0; i < dim1;i++){
                x[i] = NULL;
                TEST_ASSERT((x[i] = calloc(dim2, sizeof(double))) != NULL, "No memory");
                for(int j = 0; j < dim2;j++){
                        x[i][j] = tld_rng_double(rng);
                }
        }

        *mat = x;
        tld_rng_free(rng);
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int rnd_mat_free(double **x, int dim1)
{
        for(int i = 0; i < dim1;i++){
                TEST_FREE(x[i]);
        }
        TEST_FREE(x);
        return TLD_OK;
}
