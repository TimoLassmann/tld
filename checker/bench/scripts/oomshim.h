/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 *
 * oomshim.h: allocation-failure injection by force-include (-include oomshim.h).
 *
 * Every malloc, calloc, realloc, aligned_alloc, posix_memalign, strdup and strndup in a
 * file compiled with this header is counted; the one whose number equals oomshim_fail_at
 * fails (returns NULL, or ENOMEM for posix_memalign). Only that one fails: this is the
 * "every allocation fails in turn" sweep, one run per k.
 *
 * - oomshim_fail_at < 0 (the start value): read OOMSHIM_FAIL_AT from the environment at
 *   the first allocation (unset or 0 = never fail).
 * - At exit the number of counted allocations is written to the file named by
 *   OOMSHIM_COUNT_FILE (if set), so a sweep knows when k has passed the last allocation.
 * - The counters are weak definitions, so all files of one program share them. A witness
 *   compiled with the shim may set oomshim_fail_at = oomshim_count + k itself.
 *
 * No interposer and no dynamic-linker tricks: it works on macOS and Linux and together
 * with ASan. Calls the C library makes internally are not counted. */
#ifndef OOMSHIM_H
#define OOMSHIM_H

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

__attribute__((weak)) long oomshim_count = 0;
__attribute__((weak)) long oomshim_fail_at = -1;

static void oomshim_report(void)
{
        const char *f = getenv("OOMSHIM_COUNT_FILE");
        if(f){
                FILE *o = fopen(f, "w");
                if(o){
                        fprintf(o, "%ld\n", oomshim_count);
                        fclose(o);
                }
        }
}

static int oomshim_fail_now(void)
{
        if(oomshim_fail_at < 0){
                const char *e = getenv("OOMSHIM_FAIL_AT");
                oomshim_fail_at = e ? atol(e) : 0;
                atexit(oomshim_report);
        }
        return ++oomshim_count == oomshim_fail_at;
}

static inline void *oomshim_malloc(size_t n) { return oomshim_fail_now() ? NULL : malloc(n); }
static inline void *oomshim_calloc(size_t a, size_t b) { return oomshim_fail_now() ? NULL : calloc(a, b); }
static inline void *oomshim_realloc(void *p, size_t n) { return oomshim_fail_now() ? NULL : realloc(p, n); }
static inline void *oomshim_aligned_alloc(size_t a, size_t n) { return oomshim_fail_now() ? NULL : aligned_alloc(a, n); }
static inline int oomshim_posix_memalign(void **p, size_t a, size_t n) { return oomshim_fail_now() ? ENOMEM : posix_memalign(p, a, n); }
static inline char *oomshim_strdup(const char *s) { return oomshim_fail_now() ? NULL : strdup(s); }
static inline char *oomshim_strndup(const char *s, size_t n) { return oomshim_fail_now() ? NULL : strndup(s, n); }

#define malloc(n) oomshim_malloc(n)
#define calloc(a, b) oomshim_calloc(a, b)
#define realloc(p, n) oomshim_realloc(p, n)
#define aligned_alloc(a, n) oomshim_aligned_alloc(a, n)
#define posix_memalign(p, a, n) oomshim_posix_memalign(p, a, n)
#define strdup(s) oomshim_strdup(s)
#define strndup(s, n) oomshim_strndup(s, n)

#endif
