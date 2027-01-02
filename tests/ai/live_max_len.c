/* tests/ai/live_max_len.c [live, by hand] - which models enforce maxLength?
 *
 * ai_field.max_len (AI_STRUCT: the third number of a str or strs entry) is a guard
 * added in December 2026 because small local models now and then write one character
 * over and over until the reply runs out. It writes "maxLength" into the schema, and
 * tld refuses (and retries) a reply whose string is longer. It is a workaround for
 * today's models, not part of tld's design: run this now and then, and when the models
 * you use no longer run away, consider removing max_len again (tld.h: ai_field,
 * AI__FIELD, AI__BOUND, ai__schema_field, ai__too_long, ai__check_type; tests:
 * ai-list, misuse err_ai_maxlen_*).
 *
 * For each model named (default: the LLM tld would use, TLD_AI_LLM), two kinds of
 * request, three of each (one can mislead: gpt-oss:20b keeps to maxLength only now and
 * then): a string limited to 40 characters, a prompt that asks for about 150 words, no
 * retries, the cache skipped, thinking off (a model that thinks spends the token budget
 * there) and num_predict 1000.
 *
 *   via tld, limit in prompt  ai_fill_dyn, as a program calls it. tld appends the schema,
 *                             maxLength included, to the prompt, so a model can keep to
 *                             the limit because it read it: this shows what tld's calls
 *                             get, not whether the server enforces anything.
 *   server, limit hidden      the same schema only in the request's "format"; the prompt
 *                             names no limit, so a string that stops at 40 is the
 *                             server's doing. This is the test of the server.
 *
 * Each line counts how many requests ended as:
 *
 *   enforced      the server cut the string at the limit while the model wrote it
 *   within        the string fits but is shorter than the limit: the model stopped
 *                 by itself, so this says nothing about the server
 *   NOT enforced  the server let the model write past the limit (via tld: tld refused
 *                 the reply, AI_ESCHEMA, as ai_fill would before retrying)
 *   error         anything else (the message from ai_error())
 *
 * Talks to a real server (TLD_AI_HOST), so ctest never runs it. On a local Ollama the
 * model is loaded: unload it after (ollama stop MODEL).
 *
 *   build/tests/ai-live-max-len
 *   build/tests/ai-live-max-len inkling-2-mini inkling-2-small:cloud */
#define TLD_IMPLEMENTATION
#include "tld.h"
#include "status_name.h"
#include <stdio.h>
#include <string.h>

#define LIMIT 40
#define TRIES 3

static long chars(const char *s) {
    long n = 0;
    for (; *s; s++) n += ((unsigned char)*s & 0xC0) != 0x80;
    return n;
}

enum { ENFORCED, WITHIN, NOT_ENFORCED, ERROR };

/* What a reply's essay says: its length against LIMIT. ERROR for no reply (NULL), with
 * msg left empty for the caller to fill from ai_error(). */
static int judge(const char *reply, char *msg, size_t cap) {
    tld_json_obj *p = NULL;
    const char *e = NULL;
    int r = ERROR;
    if (!reply) return ERROR;
    if (tld_json_parse(reply, &p) == TLD_OK && tld_json_get_str(p, "essay", &e) == TLD_OK && e) {
        long n = chars(e);
        r = n == LIMIT ? ENFORCED : n < LIMIT ? WITHIN : NOT_ENFORCED;
    } else {
        snprintf(msg, cap, "reply is not {\"essay\": string}: %.80s", reply);
    }
    tld_json_obj_free(p);
    return r;
}

/* One request. hidden 0: through ai_fill_dyn, the schema in the prompt as in every tld
 * call; tld's own check refuses a string over LIMIT. hidden 1: the same schema sent
 * only as the format of the request (ai__chat, the call ai_fill_dyn makes), the prompt
 * naming no limit, so only the server can keep the string to LIMIT. */
static int once(const char *model, int hidden, long *tokens, char *msg, size_t cap) {
    ai_field f[] = {{.name = "essay", .kind = AI_T_str, .max_len = LIMIT,
                     .desc = "An essay of about 150 words"}};
    ai_type t = {.name = "probe", .f = f, .n = 1};
    const ai_opts *o = AI_OPTS(.model = model, .max_retries = AI_I(0), .fresh = 1,
                               .think = "false", .num_predict = AI_I(1000));
    int r = ERROR;
    if (!hidden) {
        const char *j = ai_fill_dyn_with(o, &t, "Write an essay of about 150 words on the history of Rome.");
        r = judge(j, msg, cap);
        if (!j && ai_status() == AI_ESCHEMA && strstr(ai_error(), "characters, at most")) r = NOT_ENFORCED;
    } else {
        ai__begin();
        if (!ai__enter()) {
            tld_json_obj *format = ai__schema(&t);
            ai_opts m;
            ai__backend be;
            const char *name = ai__llm(o, NULL, &m, &be);
            char *c = format ? ai__chat(&m, name, &be, "Write an essay of about 150 words on the history of Rome. "
                                           "Answer as JSON: {\"essay\": \"<the essay>\"}", format)
                             : NULL;
            ai__leave();
            r = judge(c, msg, cap);
            free(c);
        }
    }
    if (r == ERROR && !*msg) snprintf(msg, cap, "%s: %s", status_name(ai_status()), ai_error());
    *tokens += ai_last() ? ai_last()->output_tokens : 0;
    ai_reset();
    return r;
}

static void probe(const char *model) {
    static const char *how[] = {"via tld, limit in prompt", "server, limit hidden"};
    for (int hidden = 0; hidden < 2; hidden++) {
        int n[4] = {0};
        long tokens = 0;
        char msg[1024] = ""; /* room for a status name and all of ai_error() (511) */
        for (int i = 0; i < TRIES; i++) n[once(model, hidden, &tokens, msg, sizeof msg)]++;
        printf("%-24s %-25s enforced %d, within %d, NOT enforced %d, error %d (%ld tokens)\n",
               model ? model : "(default LLM)", how[hidden], n[ENFORCED], n[WITHIN],
               n[NOT_ENFORCED], n[ERROR], tokens);
        if (n[ERROR]) printf("%-24s %-25s last error: %s\n", "", "", msg);
    }
}

int main(int argc, char **argv) {
    if (argc > 1 && (!strcmp(argv[1], "-h") || !strcmp(argv[1], "--help"))) {
        puts("usage: ai-live-max-len [MODEL ...]\n"
             "Six short requests per model to a real server (TLD_AI_HOST): does it enforce\n"
             "maxLength on a string, with the limit in the prompt (via tld) and hidden from it?\n"
             "See the comment at the top of tests/ai/live_max_len.c.");
        return 0;
    }
    if (argc < 2) probe(NULL);
    for (int i = 1; i < argc; i++) probe(argv[i]);
    puts("\nmax_len is a workaround for small models that repeat a character (December 2026).\n"
         "When the models you use no longer need it, consider removing it: see the top of\n"
         "tests/ai/live_max_len.c and the CHANGELOG.");
    return 0;
}
