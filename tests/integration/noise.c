/* int-noise: Gaussian noise scaled to the variance of uniform data (rng + stats). */
#include "rng/tld-rng.h"
#include "tld.h"
#include "test.h"
#include <math.h>

/* n uniform draws + 10, then noise with half the variance, then with a quarter of the
 * noise's variance. seed 0 picks a seed from the clock. */
static int run(uint64_t seed, int n, int print)
{
        struct tld_rng* rng = NULL;
        double* vec = NULL;
        double* noise = NULL;
        double var = 0.0;
        double mu = 0.0;

        TEST_RUN(tld_rng_alloc(&rng, seed));

        TEST_RUN(tld_galloc(&vec,n));
        TEST_RUN(tld_galloc(&noise,n));

        tld_section("noise on %d uniform draws", n);
        tld_kv("seed", "%llu", (unsigned long long) seed);
        for(int i = 0; i < n;i++){
                vec[i] = tld_rng_double(rng)+10.0;
        }

        TEST_RUN(tld_sample_variance(vec, n, &var));
        tld_kv("data", "variance %f", var);
        if(print){
                fprintf(stdout, "data variance:    %f\n", var);
        }

        mu = sqrt(var*0.5);
        for(int i = 0; i < n;i++){
                noise[i] = tld_rng_gaussian(rng, 0.0 , mu);
        }
        TEST_RUN(tld_sample_variance(noise, n, &var));
        tld_kv("noise", "variance %f (sd %f)", var, mu);
        if(print){
                fprintf(stdout, "noise variance:   %f\n", var);
        }

        mu = sqrt(var);
        for(int i = 0; i < n;i++){
                noise[i] = tld_rng_gaussian(rng, 0.0 ,0.5 *  mu);
        }
        TEST_RUN(tld_sample_variance(noise, n, &var));
        tld_kv("noise/2", "variance %f (sd %f)", var, 0.5 * mu);
        if(print){
                fprintf(stdout, "noise/2 variance: %f\n", var);
        }
        tld_success("done");
        tld_rng_free(rng);
        tld_gfree(noise);
        tld_gfree(vec);
        return TLD_OK;
ERROR:
        if(rng){
                tld_rng_free(rng);
        }
        if(noise){
                tld_gfree(noise);
        }
        if(vec){
                tld_gfree(vec);
        }
        return TLD_FAIL;
}

int main(int argc, char *argv[])
{
        uint64_t seed = 0;
        int n = 1000;
        test_init(&argc, argv, "[SEED [N]]",
                  "Draws N (default 1000) uniform numbers + 10, then Gaussian noise with half\n"
                  "their variance, then noise with a quarter of that; reports the sample\n"
                  "variances. With no arguments the seed comes from the clock and nothing is\n"
                  "printed; with SEED (0 = clock) the variances go to stdout.\n"
                  "Example: int-noise 42 100000");
        if(argc > 3){
                fprintf(stderr, "int-noise: too many arguments (see -h)\n");
                return 2;
        }
        if(argc > 1){
                seed = strtoull(argv[1], NULL, 10);
        }
        if(argc > 2){
                n = atoi(argv[2]);
                if(n < 2){
                        TEST_FAIL("N must be at least 2, got %s", argv[2]);
                }
        }
        TEST_RUN(run(seed, n, argc > 1));
        return EXIT_SUCCESS;
ERROR:
        return EXIT_FAILURE;
}
