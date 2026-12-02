/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d */
#include "sampler.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct sampler {
        double *v;
        size_t cap;
        size_t n;
        size_t next;
        char *log;
        size_t log_len;
        size_t log_alloc;
};

int sampler_alloc(struct sampler **out, size_t cap)
{
        if (cap == 0 || (cap & (cap - 1)) != 0) {
                return SAMPLER_FAIL;
        }
        struct sampler *s = calloc(1, sizeof *s);
        if (s == NULL) {
                return SAMPLER_FAIL;
        }
        s->v = malloc(cap * sizeof *s->v);
        s->log = malloc(64);
        if (s->v == NULL || s->log == NULL) {
                free(s->v);
                free(s->log);
                free(s);
                return SAMPLER_FAIL;
        }
        s->cap = cap;
        s->log[0] = '\0';
        s->log_alloc = 64;
        *out = s;
        return SAMPLER_OK;
}

static int log_append(struct sampler *s, const char *text, size_t n)
{
        if (s->log_len + n + 1 > s->log_alloc) {
                /* text may lie inside the log: keep its offset, not the pointer */
                int inside = text >= s->log && text < s->log + s->log_alloc;
                size_t off = inside ? (size_t)(text - s->log) : 0;
                size_t a = (s->log_len + n + 1) * 2;
                char *t = realloc(s->log, a);
                if (t == NULL) {
                        return SAMPLER_FAIL;
                }
                s->log = t;
                s->log_alloc = a;
                if (inside) {
                        text = s->log + off;
                }
        }
        memmove(s->log + s->log_len, text, n);
        s->log_len += n;
        s->log[s->log_len] = '\0';
        return SAMPLER_OK;
}

int sampler_note(struct sampler *s, const char *text)
{
        return log_append(s, text, strlen(text));
}

int sampler_add(struct sampler *s, double x)
{
        char line[64];
        if (!isfinite(x)) {
                return SAMPLER_FAIL;
        }
        int k = snprintf(line, sizeof line, "%.17g\n", x);
        if (k < 0 || (size_t)k >= sizeof line || log_append(s, line, (size_t)k) != SAMPLER_OK) {
                return SAMPLER_FAIL;
        }
        s->v[s->next] = x;
        s->next = (s->next + 1) & (s->cap - 1);
        if (s->n < s->cap) {
                s->n++;
        }
        return SAMPLER_OK;
}

size_t sampler_count(const struct sampler *s)
{
        return s->n;
}

int sampler_mean(const struct sampler *s, double *mean)
{
        if (s->n == 0) {
                *mean = NAN;
                return SAMPLER_FAIL;
        }
        double m = 0.0;
        for (size_t i = 0; i < s->n; i++) {
                m += (s->v[i] - m) / (double)(i + 1);
        }
        *mean = m;
        return SAMPLER_OK;
}

int sampler_variance(const struct sampler *s, double *var)
{
        if (s->n < 2) {
                *var = NAN;
                return SAMPLER_FAIL;
        }
        double m = 0.0, q = 0.0;
        for (size_t i = 0; i < s->n; i++) {
                double d = s->v[i] - m;
                m += d / (double)(i + 1);
                q += d * (s->v[i] - m);
        }
        *var = q / (double)(s->n - 1);
        return SAMPLER_OK;
}

static int cmp_double(const void *a, const void *b)
{
        double x = *(const double *)a;
        double y = *(const double *)b;
        return (x > y) - (x < y);
}

int sampler_median(const struct sampler *s, double *median)
{
        if (s->n == 0) {
                return SAMPLER_FAIL;
        }
        double *t = malloc(s->n * sizeof *t);
        if (t == NULL) {
                return SAMPLER_FAIL;
        }
        memcpy(t, s->v, s->n * sizeof *t);
        qsort(t, s->n, sizeof *t, cmp_double);
        size_t h = s->n / 2;
        *median = s->n % 2 ? t[h] : (t[h - 1] + t[h]) / 2.0;
        free(t);
        return SAMPLER_OK;
}

const char *sampler_log(const struct sampler *s)
{
        return s->log;
}

void sampler_free(struct sampler *s)
{
        if (s == NULL) {
                return;
        }
        free(s->v);
        free(s->log);
        free(s);
}
