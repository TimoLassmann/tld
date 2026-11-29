/* Regression tests for the core / alloc macro fixes.
 *
 * - TEST_RUN, TEST_ASSERT, TLD__MMALLOC, TLD__MMALLOC_ALIGNED and TLD__MFREE are single statements
 *   (do { } while (0)), so they work as the body of an unbraced if/else.
 *   Before the fix this file did not compile.
 * - TLD__MFREE(NULL) is silent (free(NULL) is legal) and leaves the pointer NULL.
 * - 2D tld_galloc: the row loop no longer captures a caller variable named i
 *   (before: rows 1.. were never set, writing m[1][0] crashed), the size is
 *   computed in size_t and checked, and a failed allocation is reported
 *   instead of dereferencing NULL.
 * - Library log messages go to stderr, not stdout.
 * - The library no longer exports a global error(): defining one here used to
 *   be a duplicate-symbol link error.
 */
#include "tld.h"
#include "test.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>

#if defined(__SANITIZE_ADDRESS__)
#define TLD_FIX_HAVE_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define TLD_FIX_HAVE_ASAN 1
#endif
#endif
#ifndef TLD_FIX_HAVE_ASAN
#define TLD_FIX_HAVE_ASAN 0
#endif

/* Large allocations must fail fast (NULL) instead of aborting under ASan. */
const char *__asan_default_options(void);
const char *__asan_default_options(void)
{
        return "allocator_may_return_null=1:max_allocation_size_mb=2048";
}

/* Must not clash with the library (it used to define a global error()). */
int error(const char *format, ...);
int error(const char *format, ...)
{
        (void)format;
        return 0;
}

static int returns(int v)
{
        return v;
}

static int test_statement_macros(int flag)
{
        char *p = NULL;
        char *q = NULL;

        if (flag)
                TEST_RUN(returns(TLD_OK));
        else
                TEST_RUN(returns(TLD_OK));

        if (flag)
                TEST_ASSERT(flag == 1, "flag is %d", flag);
        else
                TEST_ASSERT(flag == 0, "flag is %d", flag);

        if (flag)
                TLD__MMALLOC(p, 16);
        else
                TLD__MMALLOC(q, 16);

        if (flag)
                TLD__MFREE(p);
        else
                TLD__MFREE(q);

        if (flag)
                TLD__MMALLOC_ALIGNED(p, 100, 64);
        else
                TLD__MMALLOC_ALIGNED(q, 100, 64);

        if (((uintptr_t)(flag ? p : q)) % 64 != 0) {
                TEST_FAIL("TLD__MMALLOC_ALIGNED returned a misaligned block");
        }
        if (flag)
                TLD__MFREE(p);
        else
                TLD__MFREE(q);

        if (p != NULL || q != NULL) {
                TEST_FAIL("TLD__MFREE did not reset the pointer");
        }
        return TLD_OK;
ERROR:
        free(p);
        free(q);
        return TLD_FAIL;
}

/* Run fn with stdout and stderr redirected to temp files; return how many
 * bytes landed on each. */
static int capture(void (*fn)(void), long *n_out, long *n_err)
{
        char out_name[] = "/tmp/tld_fix_out_XXXXXX";
        char err_name[] = "/tmp/tld_fix_err_XXXXXX";
        int fo = mkstemp(out_name);
        int fe = mkstemp(err_name);
        int save_out = dup(STDOUT_FILENO);
        int save_err = dup(STDERR_FILENO);

        TEST_ASSERT(fo >= 0 && fe >= 0 && save_out >= 0 && save_err >= 0, "could not set up capture");
        fflush(stdout);
        fflush(stderr);
        dup2(fo, STDOUT_FILENO);
        dup2(fe, STDERR_FILENO);

        fn();

        fflush(stdout);
        fflush(stderr);
        dup2(save_out, STDOUT_FILENO);
        dup2(save_err, STDERR_FILENO);
        close(save_out);
        close(save_err);

        *n_out = lseek(fo, 0, SEEK_END);
        *n_err = lseek(fe, 0, SEEK_END);
        close(fo);
        close(fe);
        unlink(out_name);
        unlink(err_name);
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

static int emit_error(void)
{
        TEST_FAIL("an error");
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

static void emit_messages(void)
{
        tld_log("a log message");
        tld_warn("a warning");
        (void) emit_error();
}

static void free_null(void)
{
        char *p = NULL;
        TLD__MFREE(p);
        TLD__MFREE(p);
}

static int test_messages_on_stderr(void)
{
        long n_out = -1;
        long n_err = -1;
        TEST_RUN(capture(emit_messages, &n_out, &n_err));
        TEST_ASSERT(n_out == 0, "library messages wrote %ld bytes to stdout", n_out);
        TEST_ASSERT(n_err > 0, "library messages wrote nothing to stderr");

        TEST_RUN(capture(free_null, &n_out, &n_err));
        TEST_ASSERT(n_out == 0 && n_err == 0, "TLD__MFREE(NULL) printed something (%ld/%ld bytes)", n_out, n_err);
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

static int galloc_2d(double ***m, int i, int j)
{
        /* the row-count argument is literally the identifier i */
        TEST_RUN(tld_galloc(m, i, j));
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

#if TLD_FIX_HAVE_ASAN
static int galloc_2d_char(char ***m, int a, int b)
{
        TEST_RUN(tld_galloc(m, a, b));
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}
#endif

static int test_galloc_2d(void)
{
        double **m = NULL;
        int i = 7;
        int j = 5;
        uint32_t d1 = 0;
        uint32_t d2 = 0;

        TEST_RUN(galloc_2d(&m, i, j));
        TEST_RUN(tld_galloc_dim1(m, &d1));
        TEST_RUN(tld_galloc_dim2(m, &d2));
        TEST_ASSERT(d1 == 7 && d2 == 5, "dims are %u x %u", d1, d2);
        for (int r = 0; r < i; r++) {
                TEST_ASSERT(m[r] == m[0] + (size_t)r * j, "row %d points to the wrong place", r);
                for (int k = 0; k < j; k++) {
                        m[r][k] = r * 100 + k;
                }
        }
        TEST_ASSERT(m[6][4] == 604.0, "wrong value");
        tld_gfree(m);
        m = NULL;

        /* dim1 < 1: tld__galloc returns NULL; the macro must fail, not crash */
        TEST_ASSERT(galloc_2d(&m, 0, 5) == TLD_FAIL, "2D tld_galloc with 0 rows succeeded");
        TEST_ASSERT(m == NULL, "m was set on failure");

        /* byte count does not fit in size_t (2^31 x 2^31 doubles = 2^65 bytes): rejected
           before allocating anything. (A char matrix of 2^30 x 2^31 fits a 64-bit size_t,
           so it allocated 8 GB of row pointers first, which a MemorySanitizer runner
           could not survive.) */
        TEST_ASSERT(galloc_2d(&m, 2147483647, 2147483647) == TLD_FAIL, "overflowing 2D tld_galloc succeeded");
        TEST_ASSERT(m == NULL, "m was set on failure");

#if TLD_FIX_HAVE_ASAN
        {
        char **c = NULL;
        /* dim1 * dim2 overflows int (2^32; UB before the fix) but not size_t; the
           data block is above max_allocation_size_mb, so the data allocation fails
           and the call must fail cleanly. Only under ASan: elsewhere the system
           might really hand out 32 GB. */
        TEST_ASSERT(galloc_2d_char(&c, 65536, 65536) == TLD_FAIL, "huge 2D tld_galloc succeeded");
        TEST_ASSERT(c == NULL, "c was set on failure");
        }
#endif

        /* tld_gfree of a NULL pointer is a no-op, like free(NULL); tld_gfree clears its
           argument, so a second tld_gfree of the same pointer is harmless too */
        {
                double *z = NULL;
                tld_gfree(z);
                TEST_RUN(tld_galloc(&z, 8));
                tld_gfree(z);
                TEST_ASSERT(z == NULL, "tld_gfree did not clear the pointer");
                tld_gfree(z);
        }
        return TLD_OK;
ERROR:
        if (m) {
                tld_gfree(m);
        }
        return TLD_FAIL;
}

/* tld_galloc takes any element type malloc can align: structs, pointers and
   long double, in 1D and 2D (it only took a fixed list of number types). */
struct galloc_pt {
        double x;
        long double y;
        char tag;
};

static int test_galloc_any(void)
{
        struct galloc_pt *v = NULL;
        struct galloc_pt **m = NULL;
        const char **names = NULL;
        uint32_t d1 = 0;
        uint32_t d2 = 0;
        TEST_RUN(tld_galloc(&v, 5));
        for(int i = 0; i < 5; i++){
                TEST_ASSERT(v[i].x == 0.0 && v[i].tag == 0, "1D element %d not zeroed", i);
                TEST_ASSERT(((uintptr_t) &v[i]) % _Alignof(struct galloc_pt) == 0, "element %d misaligned", i);
                v[i].y = (long double) i;
        }
        TEST_RUN(tld_galloc(&m, 3, 4));
        TEST_RUN(tld_galloc_dim1(m, &d1));
        TEST_RUN(tld_galloc_dim2(m, &d2));
        TEST_ASSERT(d1 == 3 && d2 == 4, "dims are %u x %u", d1, d2);
        for(int r = 0; r < 3; r++){
                TEST_ASSERT(((uintptr_t) m[r]) % _Alignof(struct galloc_pt) == 0, "row %d misaligned", r);
                for(int c = 0; c < 4; c++){
                        m[r][c].tag = (char) ('a' + r * 4 + c);
                }
        }
        TEST_ASSERT(m[2][3].tag == 'l', "2D struct matrix holds '%c'", m[2][3].tag);
        TEST_RUN(tld_galloc(&names, 2));
        names[0] = "x";
        TEST_ASSERT(names[1] == NULL, "pointer array not zeroed");
        tld_gfree(v);
        tld_gfree(m);
        tld_gfree(names);
        return TLD_OK;
ERROR:
        tld_gfree(v);
        tld_gfree(m);
        tld_gfree(names);
        return TLD_FAIL;
}

static int test_macros(void)
{
        TEST_RUN(test_statement_macros(1));
        TEST_RUN(test_statement_macros(0));
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* Library messages must print here, so run at TLD_VERBOSE=1 whatever -v says. */
static int test_messages(void)
{
        char level[8];
        int r;
        snprintf(level, sizeof level, "%d", tld_verbosity());
        setenv("TLD_VERBOSE", "1", 1);
        r = test_messages_on_stderr();
        setenv("TLD_VERBOSE", level, 1);
        return r;
}

static int test_error_symbol(void)
{
        TEST_ASSERT(error("x") == 0, "wrong error()");
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* TLD_MIN / TLD_MAX evaluate each argument once (they used to evaluate the
 * chosen one twice), keep the usual arithmetic conversions, and nest. */
static int test_minmax(void)
{
        int i = 0;
        int n = 5;
        int m = TLD_MAX(i++, n);
        TEST_ASSERT(i == 1 && m == 5, "TLD_MAX(i++, n): i = %d, result %d", i, m);
        m = TLD_MIN(n--, 10);
        TEST_ASSERT(n == 4 && m == 5, "TLD_MIN(n--, 10): n = %d, result %d", n, m);
        double d = TLD_MAX(1, 2.5);           /* int and double: double */
        TEST_ASSERT(d == 2.5, "mixed types gave %g", d);
        m = TLD_MAX(TLD_MIN(i, 3), TLD_MAX(n, 2));
        TEST_ASSERT(m == 4, "nested gave %d", m);
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* The checks, in the order a plain run does them; arguments select by name. */
static const struct {
        const char *name;
        int (*fn)(void);
        const char *about;
} checks[] = {
        {"macros", test_macros, "TEST_RUN/TEST_ASSERT/TLD__MMALLOC/TLD__MFREE are single statements (if/else)"},
        {"messages", test_messages, "library messages go to stderr, TLD__MFREE(NULL) is silent"},
        {"galloc-2d", test_galloc_2d, "2D tld_galloc sets every row and checks its size"},
        {"galloc-any", test_galloc_any, "tld_galloc takes structs, pointers and long double"},
        {"error-symbol", test_error_symbol, "a program may define its own error()"},
        {"minmax", test_minmax, "TLD_MIN/TLD_MAX evaluate each argument once"},
};

int main(int argc, char *argv[])
{
        const int n_checks = (int) (sizeof checks / sizeof checks[0]);
        test_init(&argc, argv, "[CHECK ...]",
                  "Regression checks for the core/alloc macro fixes: statement macros, messages\n"
                  "on stderr, 2D tld_galloc, and no global error() symbol.\n"
                  "\n"
                  "CHECK names (default: all, in this order):\n"
                  "  macros        TEST_RUN/TEST_ASSERT/TLD__MMALLOC/TLD__MFREE are single statements (if/else)\n"
                  "  messages      library messages go to stderr, TLD__MFREE(NULL) is silent\n"
                  "  galloc-2d     2D tld_galloc sets every row and checks its size\n"
                  "  galloc-any    tld_galloc takes structs, pointers and long double\n"
                  "  error-symbol  a program may define its own error()\n"
                  "  minmax        TLD_MIN/TLD_MAX evaluate each argument once\n"
                  "\n"
                  "Example: regress-alloc galloc-2d");
        for(int i = 1; i < argc; i++){
                int k = 0;
                while(k < n_checks && strcmp(argv[i], checks[k].name) != 0){
                        k++;
                }
                if(k == n_checks){
                        fprintf(stderr, "regress-alloc: no check named '%s' (see -h)\n", argv[i]);
                        return 2;
                }
        }
        for(int k = 0; k < n_checks; k++){
                int want = argc == 1;
                for(int i = 1; i < argc; i++){
                        want |= strcmp(argv[i], checks[k].name) == 0;
                }
                if(!want){
                        continue;
                }
                tld_section("%s: %s", checks[k].name, checks[k].about);
                test_expect_errors();
                TEST_RUN(checks[k].fn());
                test_expect_errors_end();
                tld_success("%s passed", checks[k].name);
        }
        return EXIT_SUCCESS;
ERROR:
        return EXIT_FAILURE;
}
