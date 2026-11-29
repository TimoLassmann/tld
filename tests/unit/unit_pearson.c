#include "tld.h"
#include "test.h"
#include <stdio.h>

int test_pearson(void);

/* Parse "1,2,3" into a new array; returns the count or -1. */
static int parse_list(const char *s, double **out)
{
        double *v = NULL;
        int n = 1;
        for(const char *p = s; *p; p++){
                if(*p == ','){
                        n++;
                }
        }
        TEST_RUN(tld_galloc(&v, n));
        for(int i = 0; i < n; i++){
                char *end = NULL;
                v[i] = strtod(s, &end);
                if(end == s){
                        TEST_FAIL("not a number list: %s", s);
                }
                s = (*end == ',') ? end + 1 : end;
        }
        *out = v;
        return n;
ERROR:
        tld_gfree(v);
        return -1;
}

/* unit-pearson X1,X2,... Y1,Y2,...: correlation and covariances of two vectors. */
static int demo(char *xs, char *ys)
{
        double *a = NULL;
        double *b = NULL;
        double cor = 0.0;
        double cov = 0.0;
        int n = parse_list(xs, &a);
        int m = parse_list(ys, &b);
        if(n < 0 || m < 0){
                goto ERROR;
        }
        TEST_ASSERT(n == m, "X has %d values, Y has %d", n, m);
        tld_section("Pearson correlation of %d pairs", n);
        tld_kv("x", "%s", xs);
        tld_kv("y", "%s", ys);
        TEST_RUN(tld_pearson_corr(a, b, n, &cor));
        fprintf(stdout, "pearson r:         %f\n", cor);
        TEST_RUN(tld_sample_covariance(a, b, n, &cov));
        fprintf(stdout, "sample covariance: %f\n", cov);
        TEST_RUN(tld_pop_covariance(a, b, n, &cov));
        fprintf(stdout, "pop covariance:    %f\n", cov);
        tld_success("done");
        tld_gfree(a);
        tld_gfree(b);
        return TLD_OK;
ERROR:
        tld_gfree(a);
        tld_gfree(b);
        return TLD_FAIL;
}

int main(int argc, char *argv[])
{
        test_init(&argc, argv, "[X1,X2,... Y1,Y2,...]",
                  "With no arguments: tld_pearson_corr on a linear, a sine and a constant pair\n"
                  "of vectors.\n"
                  "With X and Y (comma-separated numbers, same count): prints Pearson's r and\n"
                  "the sample and population covariance.\n"
                  "Example: unit-pearson 1,2,3,4 2,4,5,9");
        if(argc == 3){
                TEST_RUN(demo(argv[1], argv[2]));
                return EXIT_SUCCESS;
        }
        if(argc != 1){
                fprintf(stderr, "unit-pearson takes two lists X Y (see -h)\n");
                return 2;
        }
        TEST_RUN(test_pearson());
        return EXIT_SUCCESS;
ERROR:
        return EXIT_FAILURE;

}

int test_pearson(void)
{
        double* a = NULL;
        double* b = NULL;
        int n;

        double cor = 0.0;
        n = 10;
        TEST_RUN(tld_galloc(&a,n));
        TEST_RUN(tld_galloc(&b,n));

        tld_section("linear: b = 2a");
        for(int i = 0; i < n;i++){
                a[i] = i+1;
                b[i] = (i+1) * 2;
        }

        TEST_RUN(tld_pearson_corr(a, b, n, &cor));
        tld_kv("corr", "%f", cor);

        tld_section("b = sin(a)");
        for(int i = 0; i < n;i++){
                a[i] = i+1;
                b[i] = sin( (double)(i+1));
        }
        TEST_RUN(tld_pearson_corr(a, b, n, &cor));
        tld_kv("corr", "%f", cor);

        tld_section("constant vectors");
        for(int i = 0; i < n;i++){
                a[i] = 42.0;
                b[i] = 42.0;
        }
        TEST_RUN(tld_pearson_corr(a, b, n, &cor));
        tld_kv("corr", "%f", cor);
        tld_success("three correlations computed");
        tld_gfree(a);
        tld_gfree(b);
        return TLD_OK;
ERROR:
        return TLD_FAIL;

}
