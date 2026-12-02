/* screen: every function gets every question, with the function's text in the state, and
 * a failed call is kept as -1. A fake decision model stands in for the server. */
#include "tc.h"
#include "check.h"

#include <stdatomic.h>

static atomic_int calls;

/* yes for the "overlap" question about a function whose text mentions memcpy; fails for
 * a function named broken */
static double fake(const char *question, const char *state, void *ctx)
{
        (void)ctx;
        atomic_fetch_add(&calls, 1);
        if(strstr(state, "Function: broken") != NULL){
                return -1;
        }
        if(strstr(question, "overlapping memory") != NULL && strstr(state, "memcpy") != NULL){
                return 0.9;
        }
        return 0.1;
}

int main(void)
{
        const char *src =
                "void copy(char *d, const char *s, int n) { memcpy(d, s, n); }\n"
                "int one(void) { return 1; }\n"
                "int broken(void) { return 0; }\n";
        tc_funcs f;
        tc_score *s = NULL;
        int overlap = -1;
        memset(&f, 0, sizeof f);
        CHECK(tc_split("x.c", src, &f) == TLD_OK && f.n == 3);
        CHECK(tc_screen(&f, fake, NULL, 3, &s) == TLD_OK && s != NULL);
        CHECK(atomic_load(&calls) == 3 * tc_n_questions);
        for(int q = 0; q < tc_n_questions; q++){
                if(strcmp(tc_questions[q].key, "overlap") == 0){
                        overlap = q;
                }
        }
        CHECK(overlap >= 0);
        for(int i = 0; s != NULL && i < f.n * tc_n_questions; i++){
                CHECK(s[i].func == i / tc_n_questions && s[i].q == i % tc_n_questions);
                if(s[i].func == 0 && s[i].q == overlap){
                        CHECK(s[i].p == 0.9);
                }else if(s[i].func == 2){
                        CHECK(s[i].p == -1);
                }else{
                        CHECK(s[i].p == 0.1);
                }
        }
        {
                tld_strbuf *b = NULL;
                CHECK(tld_strbuf_alloc(&b, 64) == TLD_OK && tc_state(&f.v[1], b) == TLD_OK);
                CHECK(strcmp(TLD_STR(b), "File: x.c\nFunction: one\n\nint one(void) { return 1; }") == 0);
                tld_strbuf_free(b);
        }
        free(s);
        tc_funcs_free(&f);
        return CHECK_DONE();
}
