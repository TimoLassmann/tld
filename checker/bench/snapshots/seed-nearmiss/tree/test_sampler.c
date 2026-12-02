/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d */
/* Normal use of sampler, including the edges its header documents. */
#include "sampler.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

int main(void)
{
        struct sampler *s = NULL;
        double m, v, md;
        CHECK(sampler_alloc(&s, 6) == SAMPLER_FAIL);
        CHECK(sampler_alloc(&s, 4) == SAMPLER_OK);
        CHECK(sampler_mean(s, &m) == SAMPLER_FAIL && isnan(m));
        CHECK(sampler_add(s, 2.0) == SAMPLER_OK);
        CHECK(sampler_variance(s, &v) == SAMPLER_FAIL && isnan(v));
        CHECK(sampler_add(s, NAN) == SAMPLER_FAIL && sampler_count(s) == 1);
        for (int i = 0; i < 5; i++) CHECK(sampler_add(s, (double)i) == SAMPLER_OK);
        CHECK(sampler_count(s) == 4);                   /* holds 1 2 3 4 */
        CHECK(sampler_mean(s, &m) == SAMPLER_OK && fabs(m - 2.5) < 1e-12);
        CHECK(sampler_variance(s, &v) == SAMPLER_OK && fabs(v - 5.0 / 3.0) < 1e-12);
        CHECK(sampler_median(s, &md) == SAMPLER_OK && md == 2.5);
        CHECK(sampler_add(s, 3.0) == SAMPLER_OK);       /* holds 3 2 3 4: ties */
        CHECK(sampler_median(s, &md) == SAMPLER_OK && md == 3.0);
        CHECK(strncmp(sampler_log(s), "2\n0\n1\n", 6) == 0);
        size_t before = strlen(sampler_log(s));
        CHECK(sampler_note(s, sampler_log(s)) == SAMPLER_OK);   /* log of the log */
        CHECK(strlen(sampler_log(s)) == 2 * before);
        CHECK(strncmp(sampler_log(s) + before, "2\n0\n1\n", 6) == 0);
        sampler_free(s);
        sampler_free(NULL);
        return 0;
}
