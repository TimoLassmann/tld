/* ai-nearest: ai_cosine and ai_nearest against sums done in double, one element at a
 * time, on vectors of many lengths (below, at and above the block the library sums in).
 * No server: the vectors are made here. */
#define TLD_IMPLEMENTATION
#include "tld.h"
#include "test.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* The cosine of a and b (dim floats) summed in double; 0 when one is all zeros. */
static double cosine_ref(const float *a, const float *b, int dim)
{
        double ab = 0.0, aa = 0.0, bb = 0.0;
        for (int i = 0; i < dim; i++) {
                ab += (double)a[i] * b[i];
                aa += (double)a[i] * a[i];
                bb += (double)b[i] * b[i];
        }
        return aa > 0.0 && bb > 0.0 ? ab / sqrt(aa * bb) : 0.0;
}

/* n rows and one query of dim floats: every score of ai_nearest is the ai_cosine of
 * its row, within 1e-6 of the double sum, and the order is the order of the double
 * sums (the rows are made to differ in cosine by far more than that). */
static int check_dim(struct tld_rng *rng, int dim)
{
        enum { N = 40, K = 7 };
        float *m = NULL;
        float *q = NULL;
        float *base = NULL;
        double ref[N];
        int idx[K + 1];
        double score[K + 1];
        int order[N];
        int k = 0;

        m = malloc(sizeof(float) * (size_t)N * (size_t)dim);
        q = malloc(sizeof(float) * (size_t)dim);
        base = malloc(sizeof(float) * (size_t)dim);
        TEST_ASSERT(m && q && base, "no memory");
        for (int j = 0; j < dim; j++) {
                q[j] = (float)tld_rng_gaussian(rng, 0.0, 1.0);
                base[j] = (float)tld_rng_gaussian(rng, 0.0, 1.0);
        }
        /* row i: q mixed with another direction, less of q in each row, so the rows
           are in order of falling similarity before they are shuffled by (i * 17) % N */
        for (int i = 0; i < N; i++) {
                int r = (i * 17) % N;
                double w = 1.0 - (double)i / N;
                for (int j = 0; j < dim; j++) {
                        m[(size_t)r * (size_t)dim + (size_t)j] = (float)(w * q[j] + (1.0 - w) * base[j]) * (float)(1 + r);
                }
        }
        for (int i = 0; i < N; i++) {
                ref[i] = cosine_ref(q, m + (size_t)i * (size_t)dim, dim);
                order[i] = i;
        }
        for (int i = 1; i < N; i++) {
                for (int j = i; j > 0 && ref[order[j - 1]] < ref[order[j]]; j--) {
                        int t = order[j];
                        order[j] = order[j - 1];
                        order[j - 1] = t;
                }
        }
        k = ai_nearest((ai_vec){dim, q}, (ai_vecs){N, dim, m}, K, idx, score);
        TEST_ASSERT(k == K, "dim %d: ai_nearest returned %d, expected %d", dim, k, K);
        for (int i = 0; i < K; i++) {
                double c = ai_cosine((ai_vec){dim, q}, ai_row(((ai_vecs){N, dim, m}), idx[i]));
                TEST_ASSERT(score[i] == c, "dim %d: score %d is %.17g, ai_cosine of that row %.17g", dim, i, score[i], c);
                TEST_ASSERT(fabs(score[i] - ref[idx[i]]) <= 1e-6, "dim %d: score %d is %.9f, the double sum %.9f", dim, i, score[i], ref[idx[i]]);
                TEST_ASSERT(score[i] >= -1.0 && score[i] <= 1.0, "dim %d: score %.17g is outside [-1, 1]", dim, score[i]);
                /* in one dimension every cosine is 1 or -1, so the order is not unique */
                if (dim > 1) {
                        TEST_ASSERT(idx[i] == order[i], "dim %d: place %d is row %d, expected row %d", dim, i, idx[i], order[i]);
                }
        }
        /* a vector with itself, and scaled: exactly 1; reversed: exactly -1 */
        for (int j = 0; j < dim; j++) {
                base[j] = -3.0f * q[j];
        }
        TEST_ASSERT(ai_cosine((ai_vec){dim, q}, (ai_vec){dim, q}) == 1.0, "dim %d: cosine of a vector with itself is not 1", dim);
        TEST_ASSERT(fabs(ai_cosine((ai_vec){dim, q}, (ai_vec){dim, base}) + 1.0) <= 1e-6, "dim %d: cosine of a vector and its reverse is not -1", dim);
        TEST_ASSERT(ai_cosine((ai_vec){dim, q}, (ai_vec){dim, base}) == ai_cosine((ai_vec){dim, base}, (ai_vec){dim, q}), "dim %d: ai_cosine(a, b) differs from ai_cosine(b, a)", dim);
        /* all zeros: 0 */
        for (int j = 0; j < dim; j++) {
                base[j] = 0.0f;
        }
        TEST_ASSERT(ai_cosine((ai_vec){dim, q}, (ai_vec){dim, base}) == 0.0, "dim %d: cosine with a zero vector is not 0", dim);
        TEST_ASSERT(ai_cosine((ai_vec){dim, base}, (ai_vec){dim, q}) == 0.0, "dim %d: cosine of a zero vector is not 0", dim);
        free(m);
        free(q);
        free(base);
        return TLD_OK;
ERROR:
        free(m);
        free(q);
        free(base);
        return TLD_FAIL;
}

int main(void)
{
        static const int dims[] = {1, 2, 3, 8, 31, 32, 33, 63, 64, 65, 100, 384, 768, 1000, 1024, 4096};
        struct tld_rng *rng = NULL;
        float a[4] = {1.0f, 0.0f, 0.0f, 0.0f};
        int idx[2];
        double score[2];

        TEST_RUN(tld_rng_alloc(&rng, 11));
        for (size_t i = 0; i < sizeof dims / sizeof dims[0]; i++) {
                TEST_RUN(check_dim(rng, dims[i]));
        }
        /* bad input */
        TEST_ASSERT(ai_cosine((ai_vec){4, a}, (ai_vec){3, a}) == -2.0, "different dimensions: not -2");
        TEST_ASSERT(ai_cosine((ai_vec){4, NULL}, (ai_vec){4, a}) == -2.0, "NULL vector: not -2");
        TEST_ASSERT(ai_nearest((ai_vec){4, a}, (ai_vecs){1, 3, a}, 1, idx, score) == 0, "different dimensions: ai_nearest not 0");
        TEST_ASSERT(ai_nearest((ai_vec){4, a}, (ai_vecs){1, 4, a}, 0, idx, score) == 0, "k of 0: ai_nearest not 0");
        /* fewer rows than k */
        TEST_ASSERT(ai_nearest((ai_vec){4, a}, (ai_vecs){1, 4, a}, 2, idx, score) == 1 && idx[0] == 0 && score[0] == 1.0, "one row, k of 2: not that row with score 1");
        tld_rng_free(rng);
        printf("ai-nearest: ai_cosine and ai_nearest agree with sums in double on %zu vector lengths\n", sizeof dims / sizeof dims[0]);
        return EXIT_SUCCESS;
ERROR:
        tld_rng_free(rng);
        return EXIT_FAILURE;
}
