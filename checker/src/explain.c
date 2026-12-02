/* explain: one LLM call per function, asking whether it has a silent bug and, if so, which
 * input shows it and a small C test for the user's own suite. Nothing is compiled or run. */
#include "tc.h"

#include <pthread.h>
#include <time.h>

#define ANSWER(X)                                                                                         \
        X(bool, bug, "true only if some valid input makes this function return a wrong value or a "     \
                     "wrong status without crashing")                                                    \
        X(str, kind, "one of: edge, property, standard, overlap, status, side-effect; none when bug is false") \
        X(str, input, "the input that shows the bug")                                                    \
        X(str, expected, "what the function should return or do for that input")                         \
        X(str, actual, "what it returns or does instead")                                                \
        X(str, why, "one or two sentences: the line or reasoning that shows it")                         \
        X(str, test, "a small C test with main() that includes the project's header and returns 0 when " \
                     "the function behaves correctly and 1 when the bug is present; empty when bug is false")
AI_STRUCT(tc_answer, ANSWER)

static const char *prompt =
        "Review one C function for silent bugs: valid inputs for which it returns a wrong value or a "
        "wrong status without crashing. Assume the project already runs compiler warnings, static "
        "analysers, sanitizers and its own tests, so crashes, leaks and memory errors are out of scope. "
        "Judge the function from its name, its documentation comment, its code and any standard or "
        "contract it implements. Report a bug only when you can name the input that shows it; "
        "otherwise set bug to false.";

static char *dup_or_empty(const char *s)
{
        return strdup(s != NULL ? s : "");
}

static int fill_one(const tc_func *fn, tc_llm *out)
{
        tld_strbuf *b = NULL;
        struct tc_answer a;
        struct timespec t0;
        struct timespec t1;
        int rc;
        memset(out, 0, sizeof *out);
        out->bug = -1;
        if(tld_strbuf_alloc(&b, 2048) != TLD_OK || tc_state(fn, b) != TLD_OK){
                tld_strbuf_free(b);
                return TLD_FAIL;
        }
        clock_gettime(CLOCK_MONOTONIC, &t0);
        rc = ai_fill(&a, tc_answer, "%s\n\n%s", prompt, TLD_STR(b));
        clock_gettime(CLOCK_MONOTONIC, &t1);
        tld_strbuf_free(b);
        out->seconds = (double)(t1.tv_sec - t0.tv_sec) + (double)(t1.tv_nsec - t0.tv_nsec) / 1e9;
        if(rc != TLD_OK){
                out->why = dup_or_empty(ai_error());
                out->kind = dup_or_empty("");
                out->input = dup_or_empty("");
                out->expected = dup_or_empty("");
                out->actual = dup_or_empty("");
                out->test = dup_or_empty("");
                return TLD_OK;
        }
        out->bug = a.bug ? 1 : 0;
        out->kind = dup_or_empty(a.kind);
        out->input = dup_or_empty(a.input);
        out->expected = dup_or_empty(a.expected);
        out->actual = dup_or_empty(a.actual);
        out->why = dup_or_empty(a.why);
        out->test = dup_or_empty(a.test);
        return TLD_OK;
}

typedef struct {
        const tc_funcs *f;
        const int *which;
        tc_llm *out;
        int n;
        int done;
        pthread_mutex_t lock;
} job;

static void one(int i, void *arg)
{
        job *j = arg;
        const tc_func *fn = &j->f->v[j->which[i]];
        tc_llm *r = &j->out[i];
        fill_one(fn, r);
        r->func = j->which[i];
        pthread_mutex_lock(&j->lock);
        j->done++;
        tld_debug("llm %s:%s bug=%d kind=%s (%.1f s)", fn->file, fn->name, r->bug, r->kind ? r->kind : "", r->seconds);
        tld_progress(j->done, j->n, "llm");
        pthread_mutex_unlock(&j->lock);
}

int tc_explain(const tc_funcs *f, const int *which, int n, int threads, tc_llm **out)
{
        job j;
        *out = NULL;
        if(n == 0){
                return TLD_OK;
        }
        memset(&j, 0, sizeof j);
        j.f = f;
        j.which = which;
        j.n = n;
        j.out = calloc((size_t)n, sizeof *j.out);
        if(j.out == NULL || pthread_mutex_init(&j.lock, NULL) != 0){
                free(j.out);
                return TLD_FAIL;
        }
        ai_parallel(n, threads > 0 ? threads : 1, one, &j);
        pthread_mutex_destroy(&j.lock);
        ai_reset();
        *out = j.out;
        return TLD_OK;
}

void tc_llm_free(tc_llm *v, int n)
{
        for(int i = 0; v != NULL && i < n; i++){
                free(v[i].kind);
                free(v[i].input);
                free(v[i].expected);
                free(v[i].actual);
                free(v[i].why);
                free(v[i].test);
        }
        free(v);
}
