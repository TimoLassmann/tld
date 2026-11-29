#include "tld.h"
#include "test.h"
#include <stdio.h>

static int checks(void)
{
        char test[] = "Hello";
        char test2[] = "GIRAFFE";
        tld_strbuf* b = NULL;
        tld_section("append and prepend");
        TEST_RUN(tld_strbuf_alloc(&b, 10));
        for(int i = 0; i < 5; i++){
                TEST_RUN(tld_strbuf_append(b, test));
                tld_debug("after append %d: len %d", i + 1, b->len);
        }
        TEST_RUN(tld_strbuf_prepend(b, test2));
        TEST_RUN(tld_strbuf_append(b, test2));
        tld_kv("result", "%s", TLD_STR(b));
        tld_kv("length", "%d", TLD_STRLEN(b));
        TEST_ASSERT(TLD_STRLEN(b) == 39, "length %d, expected 39", TLD_STRLEN(b));
        tld_success("buffer grew from 10 to %d bytes", b->alloc_len);
        tld_strbuf_free(b);
        return TLD_OK;
ERROR:
        tld_strbuf_free(b);
        return TLD_FAIL;
}

/* unit-str TEXT: the string functions on the user's text. */
static int demo(const char *text)
{
        tld_strbuf *b = NULL;
        tld_strbuf *c = NULL;
        tld_section("tld_strbuf on '%s'", text);
        TEST_RUN(tld_strbuf_alloc(&b, 4));
        for(const char *p = text; *p; p++){
                TEST_RUN(tld_strbuf_append_char(b, *p));
        }
        tld_debug("appended char by char: len %d, allocated %d", b->len, b->alloc_len);
        tld_kv("length", "%d", TLD_STRLEN(b));
        TEST_RUN(tld_strbuf_alloc(&c, 4));
        TEST_RUN(tld_strbuf_copy(c, b));
        TEST_RUN(tld_strbuf_prepend(c, "<<"));
        TEST_RUN(tld_strbuf_append(c, ">>"));
        fprintf(stdout, "text:      %s\n", TLD_STR(b));
        fprintf(stdout, "length:    %d\n", TLD_STRLEN(b));
        fprintf(stdout, "wrapped:   %s\n", TLD_STR(c));
        tld_success("done");
        tld_strbuf_free(b);
        tld_strbuf_free(c);
        return TLD_OK;
ERROR:
        tld_strbuf_free(b);
        tld_strbuf_free(c);
        return TLD_FAIL;
}

int main(int argc, char *argv[])
{
        test_init(&argc, argv, "[TEXT]",
                  "With no arguments: checks tld_strbuf_append/tld_strbuf_prepend on a growing buffer.\n"
                  "With TEXT: builds a tld_strbuf from it, prints it, its length and a\n"
                  "prepended/appended copy.\n"
                  "Example: unit-str \"hello world\"");
        if(argc > 1){
                TEST_RUN(demo(argv[1]));
        } else {
                TEST_RUN(checks());
        }
        return EXIT_SUCCESS;
ERROR:
        return EXIT_FAILURE;
}
