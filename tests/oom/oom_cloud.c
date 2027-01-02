/* oom-cloud: allocation-failure sweep over tld_cloud.h (see oom.h), against the strict mock of
 * the Messages API: run it through tests/cloud/run.sh oom. What libcurl allocates itself is
 * not counted and does not fail. */
#include "oom.h"
#include <unistd.h>
#define TLD_IMPLEMENTATION
#define TLD_CLOUD_IMPLEMENTATION
#include "tld_cloud.h"

#define ISSUE(X) X(str, title, "One-line summary", 0, 0, 60) X(strs, tags, "Short tags", 2, 3, 20)
AI_STRUCT(issue, ISSUE)
#define WEATHER(X) X(str, city, "The city name")
AI_STRUCT(weather, WEATHER)

#define OPUS .model = "anthropic/claude-opus-5-6"

static int done(int ok)
{
        ai_cloud_forget_keys();
        ai_reset();
        return ok ? 0 : 1;
}
static int sc_text(void)
{
        static const char *const stop[] = {"END", NULL};
        const char *s = ai_text_with(AI_OPTS(OPUS, .system = "Be brief.", .stop = stop, .think = "high", .prompt_cache = "1h",
                                             .num_predict = AI_I(99)), "Hi [think] [redacted] [blocks]");
        return done(s && !strcmp(s, "Hello from Claude.") && ai_last()->thinking && ai_last()->cost.set);
}
static int sc_fill(void)
{
        struct issue s;
        int rc = ai_fill_with(AI_OPTS(OPUS, .max_retries = AI_I(0)), &s, issue, "Read it");
        /* one tag where two are asked for: tld.h refuses it, as the provider does not */
        return done(rc == TLD_FAIL && ai_status() == AI_ESCHEMA);
}
static int sc_chat(void)
{
        ai_chat *c = ai_chat_new(AI_OPTS(OPUS, .think = "high"));
        int ok = c && ai_chat_tool(c, "weather", "The weather", weather) == TLD_OK &&
                 ai_chat_user(c, "%s", "Weather? [calls 2]") == TLD_OK && ai_chat_run(c) && ai_chat_calls(c) == 2 &&
                 ai_chat_result(c, 0, "%s", "24 C") == TLD_OK && ai_chat_result(c, 1, "%s", "25 C") == TLD_OK && ai_chat_run(c);
        ai_chat_free(c);
        return done(ok);
}
static int sc_history(void)     /* calls made by another model: blocks are built, not carried */
{
        static const char calls[] = "[{\"name\":\"weather\",\"args\":{\"city\":\"Perth\"}}]";
        ai_chat *c = ai_chat_new(AI_OPTS(OPUS));
        int ok = c && ai_chat_tool(c, "weather", "The weather", weather) == TLD_OK && ai_chat_user(c, "%s", "Weather?") == TLD_OK &&
                 ai_chat_assistant(c, calls, "%s", "I look.") == TLD_OK && ai_chat_result(c, 0, "%s", "24 C") == TLD_OK &&
                 ai_chat_run(c);
        ai_chat_free(c);
        return done(ok);
}
static int piece(void *arg, const char *text)
{
        (void) text;
        return ++*(int *) arg == 3;
}
static int sc_stream(void)
{
        int n = 0;
        const char *s = ai_text_with(AI_OPTS(OPUS, .on_text = piece, .on_text_arg = &n), "Hi [say One two three four] [split 3]");
        return done(!s && n == 3 && ai_status() == AI_ECANCEL && ai_last()->output_tokens > 0);
}
static int sc_error(void)
{
        const char *s = ai_text_with(AI_OPTS(OPUS), "Hi [fail 529 1000000] [should-retry false] [code busy]");
        return done(!s && ai_status() == AI_ELIMIT && strstr(ai_error(), "HTTP 529 overloaded_error, busy: It went wrong (request req_mock529)"));
}
static int sc_tell_key(void) /* the key is taken out of a line of the reply */
{
        const char *s = ai_text_with(AI_OPTS(OPUS), "Hi [error api_error] [tell-key]");
        return done(!s && ai_status() == AI_EHTTP && strstr(ai_error(), "x-api-key: [key]"));
}
static int sc_refusal(void)
{
        const char *s = ai_text_with(AI_OPTS(OPUS), "Hi [stop refusal] [category bio]");
        return done(!s && ai_status() == AI_EREFUSED && strstr(ai_error(), "(bio): Not this.") && ai_last()->cost.set);
}
static int sc_key(void)
{
        setenv("TLD_AI_KEY_CMD", "printf '%s\\n' \"$ANTHROPIC_KEY_FOR_CMD\"", 1);
        char *key = getenv("ANTHROPIC_API_KEY"), keep[128];
        snprintf(keep, sizeof keep, "%s", key ? key : "");
        setenv("ANTHROPIC_KEY_FOR_CMD", keep, 1);
        unsetenv("ANTHROPIC_API_KEY");
        int ok = ai_text_with(AI_OPTS(OPUS), "Hi") != NULL;
        setenv("ANTHROPIC_API_KEY", keep, 1);
        unsetenv("TLD_AI_KEY_CMD");
        return done(ok);
}
static int sc_settings(void)
{
        ai_price p[] = {{.model = "anthropic/a", .input = 1}, {.model = "anthropic/b", .input = 2}};
        int ok = ai_price_set(p, 2) == TLD_OK && ai_price_set(p + 1, 1) == TLD_OK && ai__price_nown == 2;
        ok = ok && ai_cloud_use("anthropic", &(ai_cloud_config){.base_url = "http://127.0.0.1:1"}) == TLD_OK;
        ai__price_shutdown();
        ai__cloud_shutdown();
        if(ai_cloud_use("anthropic", &(ai_cloud_config){.base_url = getenv("CLOUD_MOCK")}) != TLD_OK) ok = 0;
        ai__cloud_shutdown();
        return done(ok);
}

static char batch_path[300];
static int ended(ai_batch *b, int queued, int sent, int over) /* without waiting */
{
        ai_batch_counts c = {0};
        return ai_batch_collect(b, &c) == TLD_OK && c.queued == queued && c.sent + c.unknown == sent && c.done + c.failed == over;
}
static int sc_batch(void)
{
        struct issue s;
        unlink(batch_path);
        ai_batch *b = ai_batch_open(batch_path);
        int ok = ai_batch_text(b, AI_OPTS(OPUS, .system = "Be brief.", .think = "high", .prompt_cache = "1h"), "Hi [think] [usage 9 9 9 9 9]") == 0 &&
                 ai_batch_fill(b, AI_OPTS(OPUS), issue, "Read it") == 1 && ai_batch_text(b, AI_OPTS(OPUS), "Hi [expired]") == 2 &&
                 ai_batch_text(b, AI_OPTS(OPUS), "Hi [errored api_error]") == 3 && ai_batch_submit(b) == TLD_OK && ended(b, 0, 0, 4) &&
                 ai_batch_get(b, 0) && ai_last()->thinking && ai_batch_get_fill(b, 1, &s, issue) == TLD_FAIL && ai_status() == AI_ESCHEMA;
        ai_batch_close(b);
        /* and from the file */
        b = ok ? ai_batch_open(batch_path) : NULL;
        ok = b && ai_batch_text(b, AI_OPTS(OPUS), "Hi [expired]") == 2 && ai_batch_again(b, 2) == TLD_OK && ai_batch_again(b, 0) == TLD_OK &&
             ai_batch_submit(b) == TLD_OK && ai_batch_cancel(b) == TLD_OK && ended(b, 0, 0, 4) && ai_batch_get(b, 0);
        ai_batch_close(b);
        return done(ok);
}
static int sc_batch_lost(void) /* the connection ends after the batch was made: it is looked for */
{
        unlink(batch_path);
        ai_batch *b = ai_batch_open(batch_path);
        int ok = b != NULL;
        for (int i = 0; i < 5; i++) ok = ok && ai_batch_text(b, AI_OPTS(OPUS), "Lost %d [drop]", i) == i;
        ok = ok && ai_batch_submit(b) == TLD_FAIL && ai_status() == AI_EHTTP && ended(b, 0, 0, 5) && ai_batch_get(b, 4);
        ai_batch_close(b);
        return done(ok);
}

static const struct oom_scenario scenarios[] = {
        {"text", sc_text, "text, with every option and every kind of block", NULL, 0},
        {"fill", sc_fill, "a struct", NULL, 0},
        {"chat", sc_chat, "a conversation: two calls, results, the answer", NULL, 0},
        {"history", sc_history, "a conversation with a reply of another model", NULL, 0},
        {"stream", sc_stream, "a streamed reply, cancelled at its third piece", NULL, 0},
        {"error", sc_error, "an error reply", NULL, 0},
        {"tell-key", sc_tell_key, "an error that repeats the key", NULL, 0},
        {"refusal", sc_refusal, "a refusal", NULL, 0},
        {"key", sc_key, "a key from a command", NULL, 0},
        {"batch", sc_batch, "a batch: results of every kind, read again, sent again", NULL, 17},
        {"batch-lost", sc_batch_lost, "a batch whose submission was interrupted", NULL, 17},
        {"settings", sc_settings, "ai_price_set and ai_cloud_use", NULL, 0},
};

int main(int argc, char *argv[])
{
        const char *base = getenv("CLOUD_MOCK");
        if(!base){
                fprintf(stderr, "oom-cloud: run through tests/cloud/run.sh oom (needs the mock server)\n");
                return 2;
        }
        const char *tmp = getenv("TMPDIR");
        snprintf(batch_path, sizeof batch_path, "%s/oom-cloud-%d.batch", tmp && *tmp ? tmp : "/tmp", (int) getpid());
        setenv("ANTHROPIC_API_KEY", "sk-test-THIS-IS-NOT-A-KEY-0123456789", 1);
        if(ai_cloud_use("anthropic", &(ai_cloud_config){.base_url = base}) != TLD_OK) return 2;
        int rc = oom_main(argc, argv, scenarios, (int) (sizeof scenarios / sizeof scenarios[0]), "tld_cloud.h");
        unlink(batch_path);
        return rc;
}
