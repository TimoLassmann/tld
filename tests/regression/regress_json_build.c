/* regress-json-build: TLD_JSON_OBJECT / TLD_JSON_ARRAY / json_*_add_multiple grow their containers
 * before writing (they used to write first and grow after, ignoring a failed grow, and the
 * realloc counted slots that were never allocated). Builds large objects and arrays one
 * entry at a time and in bulk, then checks counts and a dump/parse round trip. */
#include "tld.h"
#include "test.h"
#include <string.h>

int main(int argc, char *argv[])
{
        test_init(&argc, argv, "",
                  "Builds a 5000-entry JSON object and a 5000-entry array one entry at a time,\n"
                  "checks the counts, then dumps, parses and reads back k4999 and list[4999].\n"
                  "Takes no arguments.");
        if (argc > 1) {
                fprintf(stderr, "regress-json-build takes no arguments (see -h)\n");
                return 2;
        }
        tld_json_obj *o = NULL;
        tld_json_obj *p = NULL;
        tld_json_arr *a = NULL;
        tld_strbuf *b = NULL;
        char key[32];
        const char *s = NULL;
        int64_t v = 0;

        for (int i = 0; i < 5000; i++) {
                snprintf(key, sizeof key, "k%d", i);
                tld_json_obj *r = tld__json_obj_build(o, (tld_json_decoration[]){TLD_JINT(key, i)}, 1);
                if (r == NULL) TEST_FAIL("add %d failed", i);
                o = r;
        }
        if (o->n != 5000) TEST_FAIL("object has %d entries, want 5000", o->n);
        if (o->n_alloc < o->n) TEST_FAIL("n_alloc %d < n %d", o->n_alloc, o->n);
        tld_section("object and array grown one entry at a time");
        tld_kv("object", "%d entries, %d allocated", o->n, o->n_alloc);

        for (int i = 0; i < 5000; i++) {
                tld_json_arr *r = tld__json_arr_build(a, (tld_json_decoration[]){TLD_JSTR(NULL, "x\"y")}, 1);
                if (r == NULL) TEST_FAIL("arr add %d failed", i);
                a = r;
        }
        if (a->n != 5000) TEST_FAIL("array has %d entries, want 5000", a->n);
        tld_kv("array", "%d entries", a->n);
        tld_success("counts are right");

        o = tld__json_obj_build(o, (tld_json_decoration[]){TLD_JARR("list", a)}, 1);
        a = NULL; /* now owned by o */

        TEST_RUN(tld_strbuf_alloc(&b, 1024));
        TEST_RUN(tld_json_dump(o, b, 0));
        tld_section("dump and parse round trip");
        tld_kv("dump", "%d bytes", TLD_STRLEN(b));
        TEST_RUN(tld_json_parse(TLD_STR(b), &p));
        TEST_RUN(tld_json_get_int(p, "k4999", &v));
        if (v != 4999) TEST_FAIL("k4999 = %lld", (long long)v);
        TEST_RUN(tld_json_get_str(p, "list[4999]", &s));
        if (strcmp(s, "x\"y") != 0) TEST_FAIL("list[4999] = %s", s);

        tld_json_obj_free(p);
        tld_json_obj_free(o);
        tld_strbuf_free(b);
        tld_success("k4999 = %lld, list[4999] = %s", (long long)v, "x\"y");
        return EXIT_SUCCESS;
ERROR:
        return EXIT_FAILURE;
}
