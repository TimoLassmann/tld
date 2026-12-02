/* split: function definitions are found with the right names, lines and doc comments,
 * and nothing in comments, literals, macros, structs or initializers is taken for one. */
#include "tc.h"
#include "check.h"

static const tc_func *find(const tc_funcs *f, const char *name)
{
        for(int i = 0; i < f->n; i++){
                if(strcmp(f->v[i].name, name) == 0){
                        return &f->v[i];
                }
        }
        return NULL;
}

static const char *src =
        "#include <stdio.h>\n"                                  /* 1 */
        "#define MAX(a, b) ((a) > (b) ? (a) : (b))\n"           /* 2 */
        "#define BODY(n) int n(void) { \\\n"                    /* 3 */
        "        return 1; }\n"                                 /* 4 */
        "struct point { int x; int y; };\n"                     /* 5 */
        "static const int table[] = { 1, 2, 3 };\n"             /* 6 */
        "typedef int (*cmp_fn)(const void *, const void *);\n"  /* 7 */
        "\n"                                                    /* 8 */
        "/* Sum of a and b.\n"                                  /* 9 */
        "   Never fails. */\n"                                  /* 10 */
        "int sum(int a, int b)\n"                               /* 11 */
        "{\n"                                                   /* 12 */
        "        const char *s = \"} not the end {\";\n"        /* 13 */
        "        char c = '}';\n"                               /* 14 */
        "        /* } */ // }\n"                                /* 15 */
        "        (void)s; (void)c;\n"                           /* 16 */
        "        if(a){ return a + b; }\n"                      /* 17 */
        "        return b;\n"                                   /* 18 */
        "}\n"                                                   /* 19 */
        "\n"                                                    /* 20 */
        "// Compare two ints.\n"                                /* 21 */
        "// For qsort.\n"                                       /* 22 */
        "static int cmp(const void *a, const void *b) {\n"      /* 23 */
        "        return *(const int *)a - *(const int *)b;\n"   /* 24 */
        "}\n"                                                   /* 25 */
        "#ifdef __cplusplus\n"                                  /* 26 */
        "extern \"C\" {\n"                                      /* 27 */
        "#endif\n"                                              /* 28 */
        "void noreturn_fn(void) __attribute__((noreturn));\n"   /* 29 */
        "void attr_fn(int x) __attribute__((unused))\n"         /* 30 */
        "{\n"                                                   /* 31 */
        "        (void)x;\n"                                    /* 32 */
        "}\n"                                                   /* 33 */
        "int (*pick(int i))(int)\n"                             /* 34 */
        "{\n"                                                   /* 35 */
        "        (void)i; return 0;\n"                          /* 36 */
        "}\n"                                                   /* 37 */
        "#ifdef __cplusplus\n"                                  /* 38 */
        "}\n"                                                   /* 39 */
        "#endif\n";                                             /* 40 */

int main(void)
{
        tc_funcs f;
        const tc_func *x;
        memset(&f, 0, sizeof f);
        CHECK(tc_split("a.c", src, &f) == TLD_OK);
        for(int i = 0; i < f.n; i++){
                fprintf(stderr, "found %s %d-%d static=%d\n", f.v[i].name, f.v[i].first, f.v[i].last, f.v[i].is_static);
        }
        CHECK(f.n == 4);
        x = find(&f, "sum");
        CHECK(x != NULL);
        if(x != NULL){
                CHECK(x->first == 9);
                CHECK(x->last == 19);
                CHECK(!x->is_static);
                CHECK(strncmp(x->text, "/* Sum of a and b.", 18) == 0);
                CHECK(strcmp(x->file, "a.c") == 0);
        }
        x = find(&f, "cmp");
        CHECK(x != NULL);
        if(x != NULL){
                CHECK(x->first == 21);
                CHECK(x->last == 25);
                CHECK(x->is_static);
        }
        x = find(&f, "attr_fn");
        CHECK(x != NULL && x->first == 30 && x->last == 33);
        /* a function returning a function pointer: the name is the outer declarator's */
        x = find(&f, "pick");
        CHECK(x != NULL && x->first == 34 && x->last == 37);
        CHECK(find(&f, "BODY") == NULL);
        CHECK(find(&f, "noreturn_fn") == NULL);
        tc_funcs_free(&f);

        /* empty and declaration-only text */
        memset(&f, 0, sizeof f);
        CHECK(tc_split("b.c", "", &f) == TLD_OK && f.n == 0);
        CHECK(tc_split("b.c", "int f(void);\nextern int g;\n", &f) == TLD_OK && f.n == 0);
        tc_funcs_free(&f);
        return CHECK_DONE();
}
