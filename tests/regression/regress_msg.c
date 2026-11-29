/* regress-msg: the rich output macros write plain text to stderr when it is not a
 * terminal, honour TLD_VERBOSE, TEST_FAIL reports the caller's file and line, and no
 * message changes errno (isatty on a non-terminal stderr set it to ENOTTY). */
#define _POSIX_C_SOURCE 200809L
#include "tld.h"
#include "test.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static char buf[8192];
static int err_line;

static int fails(void)
{
        err_line = __LINE__ + 1;
        TEST_FAIL("boom %d", 7);
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

static int has(const char *needle)
{
        if (strstr(buf, needle)) return 1;
        fprintf(stdout, "missing: [%s]\n", needle);
        return 0;
}

int main(int argc, char *argv[])
{
        test_init(&argc, argv, "",
                  "Checks that tld_section, tld_kv, tld_success, tld_debug, tld_progress, tld_warn\n"
                  "and tld_error write plain text to stderr when it is not a terminal, honour\n"
                  "TLD_VERBOSE (0, 1, 2), that tld_error names the caller's file and line, and\n"
                  "that no message changes errno.\n"
                  "Takes no arguments; with -v it shows the captured output.");
        if (argc > 1) {
                fprintf(stderr, "regress-msg takes no arguments (see -h)\n");
                return 2;
        }
        FILE *f = tmpfile();
        int ok = 1;
        int n_errno_kept = 0;
        char where[256];
        char level[8];
        const char *base = strrchr(__FILE__, '/');
        if (!f) return EXIT_FAILURE;
        snprintf(level, sizeof level, "%d", tld_verbosity());
        tld_section("capturing stderr at TLD_VERBOSE 1, 2 and 0");

        setenv("TLD_VERBOSE", "1", 1);
        fflush(stderr);
        int saved = dup(fileno(stderr));
        dup2(fileno(f), fileno(stderr));

        tld_section("Stage %d", 1);
        tld_kv("model", "%s", "m1");
        tld_success("done in %.1f s", 1.5);
        tld_debug("hidden at level 1");
        for (long i = 1; i <= 50; i++) tld_progress(i, 50, "work");
        tld_warn("careful");
        fails();
        /* every message leaves errno as it was, so a caller can log and then report it */
        errno = EDOM; tld_log("errno %d", 1);         n_errno_kept += errno == EDOM;
        errno = EDOM; tld_warn("errno %d", 2);     n_errno_kept += errno == EDOM;
        errno = EDOM; fails();                        n_errno_kept += errno == EDOM;
        errno = EDOM; tld_section("errno %d", 4);     n_errno_kept += errno == EDOM;
        errno = EDOM; tld_kv("errno", "%d", 5);       n_errno_kept += errno == EDOM;
        errno = EDOM; tld_success("errno %d", 6);          n_errno_kept += errno == EDOM;
        errno = EDOM; tld_progress(7, 7, "errno");    n_errno_kept += errno == EDOM;
        setenv("TLD_VERBOSE", "2", 1);
        tld_debug("shown at level 2");
        setenv("TLD_VERBOSE", "0", 1);
        tld_log("hidden at level 0");
        tld_kv("hidden", "%s", "x");
        fails();

        fflush(stderr);
        dup2(saved, fileno(stderr));
        rewind(f);
        size_t n = fread(buf, 1, sizeof buf - 1, f);
        buf[n] = 0;
        fclose(f);
        setenv("TLD_VERBOSE", level, 1);
        tld_debug("captured %zu bytes:\n%s", n, buf);

        snprintf(where, sizeof where, "%s line %d)", base ? base + 1 : __FILE__, err_line);
        ok &= has("== Stage 1 ==\n");
        ok &= has("   model     m1\n");
        ok &= has(" OK done in 1.5 s\n");
        ok &= has("   work 50/50 done\n");
        ok &= has("careful");
        ok &= has("boom 7");
        ok &= has(where);
        ok &= has(" . shown at level 2\n");
        ok &= !strstr(buf, "hidden");
        ok &= !strstr(buf, "\033[");
        /* the TEST_FAIL at level 0 is still printed: two "boom" lines */
        ok &= strstr(strstr(buf, "boom 7") + 1, "boom 7") != NULL;
        if (n_errno_kept != 7) {
                fprintf(stdout, "%d of 7 messages changed errno\n", 7 - n_errno_kept);
                ok = 0;
        }
        if (!ok) {
                fprintf(stdout, "---- captured ----\n%s", buf);
                return EXIT_FAILURE;
        }
        tld_success("all %d checks on the captured output and errno passed", 12);
        return EXIT_SUCCESS;
}
