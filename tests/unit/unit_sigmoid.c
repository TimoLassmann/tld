#include "tld.h"
#include "test.h"
#include <math.h>
#include <stdio.h>

static int test_edge_values(void);

/* unit-sigmoid X ...: tld_sigmoid of each X. */
static int demo(int n, char **args)
{
        tld_section("sigmoid of %d value%s", n, n == 1 ? "" : "s");
        for(int i = 0; i < n; i++){
                char *end = NULL;
                double x = strtod(args[i], &end);
                double y = 0.0;
                TEST_ASSERT(end != args[i] && *end == 0, "not a number: %s", args[i]);
                TEST_RUN(tld_sigmoid(x, &y));
                fprintf(stdout, "x %g\tsigmoid %.10f\n", x, y);
        }
        tld_success("done");
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int main(int argc, char *argv[])
{
        double y = 0.0;

        struct tld_rng* rng = NULL;

        test_init(&argc, argv, "[X ...]",
                  "With no arguments: tld_sigmoid on 10000 random values in [-1e6, 1e6] (each\n"
                  "in [0, 1]), then on 20, 1000, -1000, nan, inf and -inf.\n"
                  "With X values: prints tld_sigmoid of each.\n"
                  "Negative numbers need -- first. Example: unit-sigmoid -- -2 0 0.5 40 inf");
        if(argc > 1){
                TEST_RUN(demo(argc - 1, argv + 1));
                return EXIT_SUCCESS;
        }

        TEST_RUN(tld_rng_alloc(&rng, 0));

        tld_section("tld_sigmoid on 10000 random values");
        for(int i = 0; i < 10000;i++){
                double x = tld_rng_double(rng)* 2000000.0  - 1000000.0;
                TEST_RUN(tld_sigmoid(x, &y));
                TEST_ASSERT(y >= 0.0 && y <= 1.0, "sigmoid(%g) = %g", x, y);
                tld_debug("%d %f %f", i, y, x);
                tld_progress(i + 1, 10000, "sigmoid");
        }

        tld_rng_free(rng);
        rng = NULL;

        tld_section("tld_sigmoid on edge values");
        TEST_RUN(test_edge_values());
        tld_success("all values computed");
        return EXIT_SUCCESS;
ERROR:
        if(rng){
                tld_rng_free(rng);
        }
        return EXIT_FAILURE;
}

static int test_edge_values(void)
{
        double test_values[] = {20.0, 1000.0, -1000.0, NAN, INFINITY, -INFINITY};
        int num_tests = sizeof(test_values) / sizeof(test_values[0]);

        for(int i = 0; i < num_tests; i++) {
                double val = test_values[i];
                double result = 0.5;
                char key[32];
                TEST_RUN(tld_sigmoid(val,&result));
                if(isnan(val)){
                        TEST_ASSERT(isnan(result), "sigmoid(nan) = %g", result);
                }else if(isinf(val)){
                        TEST_ASSERT(result == (val > 0 ? 1.0 : 0.0), "sigmoid(%g) = %g", val, result);
                }
                snprintf(key, sizeof key, "x = %g", val);
                tld_kv(key, "sigmoid %.10f", result);
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}
