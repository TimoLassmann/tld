/* single-header test, TU 1 of 2: holds the implementation. Links with single_use.c, so a
 * non-static helper defined in the header half, or a missing implementation, fails here. */
#define TLD_IMPLEMENTATION
#include "tld.h"
#include "test.h"

int single_use(void);

int main(int argc, char *argv[])
{
        tld_strbuf *b = NULL;
        struct tld_rng *rng = NULL;
        test_init(&argc, argv, "[WORD ...]",
                  "Built from the single-header ./tld.h in two translation units (implementation\n"
                  "here, declarations only in single_use.c). With no arguments checks a string\n"
                  "buffer, the rng and a hash lookup across the two units. With WORDs also joins\n"
                  "them with '-' in a tld_strbuf and prints the result.\n"
                  "Example: single-header one two three");
        tld_section("tld.h single header");
        TEST_RUN(tld_strbuf_alloc(&b, 16));
        TEST_RUN(tld_strbuf_append(b, "single"));
        TEST_RUN(tld_strbuf_append(b, "-header"));
        if (strcmp(TLD_STR(b), "single-header") != 0) TEST_FAIL("append gave %s", TLD_STR(b));
        tld_success("strbuf: %s", TLD_STR(b));
        TEST_RUN(tld_rng_alloc(&rng, 42));
        double r = tld_rng_double(rng);
        if (!(r > 0.0 && r < 1.0)) TEST_FAIL("random double %f out of range", r);
        tld_success("rng: %f", r);
        tld_rng_free(rng);
        TEST_RUN(single_use());
        tld_success("hash lookup in the second translation unit");
        if (argc > 1) {
                TEST_RUN(tld_strbuf_clear(b));
                for (int i = 1; i < argc; i++) {
                        if (i > 1) TEST_RUN(tld_strbuf_append_char(b, '-'));
                        TEST_RUN(tld_strbuf_append(b, argv[i]));
                }
                fprintf(stdout, "%s\n", TLD_STR(b));
        }
        tld_strbuf_free(b);
        tld_success("single-header: ok");
        return EXIT_SUCCESS;
ERROR:
        tld_strbuf_free(b);
        return EXIT_FAILURE;
}
