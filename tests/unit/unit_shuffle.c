#include "tld.h"
#include "test.h"
#include <stdio.h>

/* unit-shuffle SEED ITEM ...: the items in TLD_SHUFFLE order. */
static int demo(int n, char **args)
{
        struct tld_rng *rng = NULL;
        char *end = NULL;
        uint64_t seed = strtoull(args[0], &end, 10);
        int32_t *idx = NULL;
        TEST_ASSERT(end != args[0] && *end == 0, "seed must be a number: %s", args[0]);
        n--;
        args++;
        TEST_RUN(tld_rng_alloc(&rng, seed));
        TEST_RUN(tld_galloc(&idx, n));
        for(int i = 0; i < n; i++){
                idx[i] = i;
        }
        tld_section("shuffle %d items with seed %llu", n, (unsigned long long)seed);
        TEST_RUN(TLD_SHUFFLE(idx, n, rng));
        for(int i = 0; i < n; i++){
                fprintf(stdout, "%s%s", i ? " " : "", args[idx[i]]);
        }
        fprintf(stdout, "\n");
        tld_success("done");
        tld_gfree(idx);
        tld_rng_free(rng);
        return TLD_OK;
ERROR:
        tld_gfree(idx);
        if(rng){
                tld_rng_free(rng);
        }
        return TLD_FAIL;
}

int main(int argc, char *argv[])
{
        struct tld_rng* rng = NULL;
        int len = 15;
        double* d_arr = NULL;
        uint8_t* small_arr = NULL;

        test_init(&argc, argv, "[SEED ITEM ...]",
                  "With no arguments: shuffles 15 random doubles ten times with TLD_SHUFFLE.\n"
                  "With SEED and ITEMs: prints the items in shuffled order (same SEED, same order).\n"
                  "Example: unit-shuffle 42 ace king queen jack ten");
        if(argc > 2){
                TEST_RUN(demo(argc - 1, argv + 1));
                return EXIT_SUCCESS;
        }
        if(argc == 2){
                fprintf(stderr, "unit-shuffle needs a SEED and at least one ITEM (see -h)\n");
                return 2;
        }
        TEST_RUN(tld_rng_alloc(&rng, 42));

        TEST_RUN(tld_galloc(&d_arr,len));
        TEST_RUN(tld_galloc(&small_arr,len));
        for(int i = 0;i < len;i++){
                d_arr[i] = tld_rng_double(rng)*10.0;
        }

        tld_section("10 rounds of TLD_SHUFFLE on %d doubles", len);
        for(int i = 0;i < 10;i++){
                char line[1024];
                int o = 0;
                for(int j = 0; j < len;j++){
                        o += snprintf(line + o, sizeof line - o, "%f ", d_arr[j]);
                }
                tld_debug("ORG    : %s", line);

                TLD_SHUFFLE(d_arr,len, rng);
                o = 0;
                for(int j = 0; j < len;j++){
                        o += snprintf(line + o, sizeof line - o, "%f ", d_arr[j]);
                }
                tld_debug("SHUFFLE: %s", line);
        }
        tld_success("10 shuffles");

        tld_gfree(d_arr);
        tld_gfree(small_arr);

        tld_rng_free(rng);
        return EXIT_SUCCESS;
ERROR:
        return EXIT_FAILURE;
}
