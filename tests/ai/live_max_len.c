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
 * For each model named (default: the LLM tld would use, TLD_AI_LLM), three requests
 * (one can mislead: gpt-oss:20b obeys maxLength only now and then): a string limited
 * to 40 characters, with a prompt that asks for about 150 words, no retries, the cache
 * skipped, thinking off (a model that thinks spends the token budget there, and reads
 * the maxLength in the schema and writes short on purpose) and num_predict 1000. It prints one line per model, how many requests ended as:
 *
 *   enforced      the server cut the string at the limit while the model wrote it
 *   within        the string fits but is shorter than the limit: the model stopped
 *                 by itself, so this says nothing about the server (the schema, with
 *                 its maxLength, is in the prompt, and models often write short)
 *   NOT enforced  the server let the model write past the limit; tld refused the reply
 *                 (AI_ESCHEMA), as ai_fill would before retrying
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

/* One request; 0 enforced, 1 within, 2 not enforced, 3 error (*msg: the error). */
static int once(const char *model, long *tokens, char *msg, size_t cap) {
    ai_field f[] = {{.name = "essay", .kind = AI_T_str, .max_len = LIMIT,
                     .desc = "An essay of about 150 words"}};
    ai_type t = {.name = "probe", .f = f, .n = 1};
    const ai_opts *o = AI_OPTS(.model = model, .max_retries = AI_I(0), .fresh = 1,
                               .think = "false", .num_predict = AI_I(1000));
    const char *j = ai_fill_dyn_with(o, &t, "Write an essay of about 150 words on the history of Rome.");
    *tokens += ai_last() ? ai_last()->output_tokens : 0;
    int r = 3;
    if (j) {
        tld_json_obj *p = NULL;
        const char *e = NULL;
        if (tld_json_parse(j, &p) == TLD_OK && tld_json_get_str(p, "essay", &e) == TLD_OK && e)
            r = chars(e) == LIMIT ? 0 : 1;
        tld_json_obj_free(p);
    } else if (ai_status() == AI_ESCHEMA && strstr(ai_error(), "characters, at most")) {
        r = 2;
    }
    if (r == 3) snprintf(msg, cap, "%s: %s", status_name(ai_status()), ai_error());
    ai_reset();
    return r;
}

static void probe(const char *model) {
    int n[4] = {0};
    long tokens = 0;
    char msg[300] = "";
    for (int i = 0; i < TRIES; i++) n[once(model, &tokens, msg, sizeof msg)]++;
    printf("%-24s enforced %d, within %d, NOT enforced %d, error %d (%ld tokens)\n",
           model ? model : "(default LLM)", n[0], n[1], n[2], n[3], tokens);
    if (n[3]) printf("%-24s last error: %s\n", "", msg);
}

int main(int argc, char **argv) {
    if (argc > 1 && (!strcmp(argv[1], "-h") || !strcmp(argv[1], "--help"))) {
        puts("usage: ai-live-max-len [MODEL ...]\n"
             "Three short requests per model to a real server (TLD_AI_HOST): does it enforce\n"
             "maxLength on a string? See the comment at the top of tests/ai/live_max_len.c.");
        return 0;
    }
    if (argc < 2) probe(NULL);
    for (int i = 1; i < argc; i++) probe(argv[i]);
    puts("\nmax_len is a workaround for small models that repeat a character (December 2026).\n"
         "When the models you use no longer need it, consider removing it: see the top of\n"
         "tests/ai/live_max_len.c and the CHANGELOG.");
    return 0;
}
