/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d */
#ifndef SAMPLER_H
#define SAMPLER_H

#include <stddef.h>

/* A window of the most recent observations of a measurement, with summary
   statistics and a text log of what was added.

   A sampler keeps the last cap values (cap a power of two, so the position wraps with
   a mask). The summaries follow the usual definitions: the mean of n >= 1 values,
   the sample variance (divisor n - 1) of n >= 2 values. */

#define SAMPLER_OK 0
#define SAMPLER_FAIL 1

struct sampler;

/* A sampler that keeps the last cap values. SAMPLER_FAIL when cap is not a power of
   two (1, 2, 4, ...) or memory runs out. */
int sampler_alloc(struct sampler **out, size_t cap);

/* Add one value; the oldest is dropped once cap values are held. SAMPLER_FAIL for a
   value that is not finite (NaN or infinite); the sampler is then unchanged. */
int sampler_add(struct sampler *s, double x);

/* Number of values held (at most cap). */
size_t sampler_count(const struct sampler *s);

/* Mean of the values held. With no values, *mean is NaN and the result is
   SAMPLER_FAIL. */
int sampler_mean(const struct sampler *s, double *mean);

/* Sample variance of the values held. SAMPLER_FAIL (and *var NaN) with fewer than two
   values. */
int sampler_variance(const struct sampler *s, double *var);

/* Median of the values held. SAMPLER_FAIL with no values. */
int sampler_median(const struct sampler *s, double *median);

/* The log: one line per added value. Valid until the next call that changes s. */
const char *sampler_log(const struct sampler *s);

/* Append text to the log. text may point into the log itself (for example the result
   of sampler_log), which is copied before the log grows. */
int sampler_note(struct sampler *s, const char *text);

/* Free the sampler. Accepts NULL. */
void sampler_free(struct sampler *s);

#endif
