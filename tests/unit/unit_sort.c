#include "tld.h"
#include "test.h"
#include <stdio.h>

/* unit-sort X ...: the numbers sorted ascending and descending. */
static int demo(int n, char **args)
{
        double *x = NULL;
        TEST_RUN(tld_galloc(&x, n));
        for(int i = 0; i < n; i++){
                char *end = NULL;
                x[i] = strtod(args[i], &end);
                TEST_ASSERT(end != args[i] && *end == 0, "not a number: %s", args[i]);
        }
        tld_section("sorting %d number%s", n, n == 1 ? "" : "s");
        TEST_RUN(TLD_SORT_ASC(x, n));
        fprintf(stdout, "ascending: ");
        for(int i = 0; i < n; i++){
                fprintf(stdout, " %g", x[i]);
        }
        fprintf(stdout, "\n");
        TEST_RUN(TLD_SORT_DESC(x, n));
        fprintf(stdout, "descending:");
        for(int i = 0; i < n; i++){
                fprintf(stdout, " %g", x[i]);
        }
        fprintf(stdout, "\n");
        tld_success("done");
        tld_gfree(x);
        return TLD_OK;
ERROR:
        tld_gfree(x);
        return TLD_FAIL;
}

int main(int argc, char *argv[])
{
        struct tld_rng* rng = NULL;
        char line[256];
        int o;

        test_init(&argc, argv, "[X ...]",
                  "With no arguments: TLD_SORT_DESC and TLD_SORT_ASC on 10 random floats and\n"
                  "10 random letters (the arrays are shown with -v).\n"
                  "With numbers: prints them sorted ascending and descending.\n"
                  "Negative numbers need -- first. Example: unit-sort -- 5 -3 9 0.5");
        if(argc > 1){
                TEST_RUN(demo(argc - 1, argv + 1));
                return EXIT_SUCCESS;
        }
        TEST_RUN(tld_rng_alloc(&rng,0));

        float* x_flt = NULL;
        TEST_RUN(tld_galloc(&x_flt, 10));

        for(int i = 0; i < 10;i++){
                x_flt[i] = (float) tld_rng_double(rng);
        }

        tld_section("floats");
        TLD_SORT_DESC(x_flt,10);
        o = 0;
        for(int i = 0; i < 10;i++){
                o += snprintf(line + o, sizeof line - o, "%s%f", i ? " " : "", x_flt[i]);
        }
        tld_kv("desc", "%s", line);

        TLD_SORT_ASC(x_flt,10);
        o = 0;
        for(int i = 0; i < 10;i++){
                o += snprintf(line + o, sizeof line - o, "%s%f", i ? " " : "", x_flt[i]);
        }
        tld_kv("asc", "%s", line);

        tld_gfree(x_flt);

        char* x_char = NULL;
        TEST_RUN(tld_galloc(&x_char, 10));

        for(int i = 0; i < 10;i++){
                x_char[i] = (char) tld_rng_int(rng, 26) + 65;
        }

        tld_section("chars");
        TLD_SORT_DESC(x_char,10);
        tld_kv("desc", "%.10s", x_char);

        TLD_SORT_ASC(x_char,10);
        tld_kv("asc", "%.10s", x_char);

        tld_gfree(x_char);

        tld_rng_free(rng);
        tld_success("sorted");

        return EXIT_SUCCESS;
ERROR:
        return EXIT_FAILURE;
}
