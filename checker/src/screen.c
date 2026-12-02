/* screen: ask the decision model a few yes/no questions about every function.
 *
 * One question per kind of silent bug: the function runs cleanly and returns a wrong
 * value or status. Bugs that crash, leak or trip a sanitizer are left to the tools the
 * project already runs. */
#include "tc.h"

#include <pthread.h>

const tc_question tc_questions[] = {
        {"edge",
         "Does this C function return a wrong result, or report success, for some valid input at the "
         "edge of its domain, such as an empty input, a single element, zero, a negative number, the "
         "largest value or NaN?"},
        {"property",
         "Does this C function compute a statistic, a random sample, a shuffle, a comparison or an "
         "ordering in a subtly wrong way, for example biased, not uniform, not symmetric, or not "
         "returning 0 for equal elements?"},
        {"standard",
         "Does this C function break a standard, format or contract that it implements, such as a "
         "data format (JSON, CSV), printf formats, the qsort comparator contract or its own "
         "documentation?"},
        {"overlap",
         "Does this C function give a wrong result when two of its arguments refer to the same or "
         "overlapping memory, for example when a buffer is passed as both source and destination?"},
        {"status",
         "Does this C function report success after something went wrong, or return an error while "
         "leaving its output changed or half written?"},
        {"side-effect",
         "Does this C function have an unintended side effect, such as changing errno, a global "
         "variable or memory of the caller that it should not touch?"},
};
const int tc_n_questions = (int)(sizeof tc_questions / sizeof tc_questions[0]);

double tc_ask_model(const char *question, const char *state, void *ctx)
{
        (void)ctx;
        return ai_yesno(question, state);
}

int tc_state(const tc_func *fn, tld_strbuf *out)
{
        char head[512];
        snprintf(head, sizeof head, "File: %s\nFunction: %s\n\n", fn->file, fn->name);
        if(tld_strbuf_append(out, head) != TLD_OK || tld_strbuf_append(out, fn->text) != TLD_OK){
                return TLD_FAIL;
        }
        return TLD_OK;
}

typedef struct {
        const tc_funcs *f;
        tc_ask_fn ask;
        void *ctx;
        tc_score *s;
        int n;
        int done;
        pthread_mutex_t lock;   /* tld_progress and the debug lines are not thread-safe */
} job;

static void ask_one(int i, void *arg)
{
        job *j = arg;
        tc_score *s = &j->s[i];
        const tc_func *fn = &j->f->v[i / tc_n_questions];
        tld_strbuf *b = NULL;
        s->func = i / tc_n_questions;
        s->q = i % tc_n_questions;
        s->p = -1;
        if(tld_strbuf_alloc(&b, 1024) == TLD_OK && tc_state(fn, b) == TLD_OK){
                s->p = j->ask(tc_questions[s->q].question, TLD_STR(b), j->ctx);
        }
        tld_strbuf_free(b);
        pthread_mutex_lock(&j->lock);
        j->done++;
        tld_debug("screen %s:%s %s p=%.3f", fn->file, fn->name, tc_questions[s->q].key, s->p);
        tld_progress(j->done, j->n, "screen");
        pthread_mutex_unlock(&j->lock);
}

int tc_screen(const tc_funcs *f, tc_ask_fn ask, void *ctx, int threads, tc_score **scores)
{
        int n = f->n * tc_n_questions;
        job j;
        *scores = NULL;
        if(n == 0){
                return TLD_OK;
        }
        memset(&j, 0, sizeof j);
        j.f = f;
        j.ask = ask;
        j.ctx = ctx;
        j.n = n;
        j.s = calloc((size_t)n, sizeof *j.s);
        if(j.s == NULL || pthread_mutex_init(&j.lock, NULL) != 0){
                free(j.s);
                return TLD_FAIL;
        }
        ai_parallel(n, threads > 0 ? threads : 1, ask_one, &j);
        pthread_mutex_destroy(&j.lock);
        *scores = j.s;
        return TLD_OK;
}
