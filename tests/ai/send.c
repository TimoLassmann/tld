/* tests/ai/send.c - ai_config.send: a C function answers in place of the server.
 *
 *   send calls send|http [LOG]   ai_text, ai_fill, ai_yesno, ai_choose, ai_embed_all and a
 *                                conversation with a tool call, answered by the function
 *                                below (its requests go to LOG) or by the server at
 *                                TLD_AI_HOST, tests/ai/mock_ollama.py; run.sh compares
 *                                the bodies the two get
 *   send errors                  statuses, failures and replies that are no answer
 *   send switch                  server, function, other function, ai_defaults(NULL), with
 *                                TLD_AI_HOST at the mock; run.sh checks the digests in the cache
 *   send cache DIGEST NEW        one call with DIGEST for the model; NEW (0 or 1) requests
 *                                must reach the function, the others come from the cache
 *   send parallel                ai_parallel on 8 threads: calls overlap in the function
 *
 * Except in "calls http" and "switch", run.sh points TLD_AI_HOST where nothing answers. */
#define TLD_IMPLEMENTATION
#include "tld.h"
#include "test.h"
#include "status_name.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define TEAM(X) X(bug, "A software defect") X(billing, "Payments and refunds")
AI_CHOICE(team, "Which team should handle this ticket?", TEAM)
#define FIX(X) X(str, title, "One-line summary") X(num, risk, "Risk 0 to 1")
AI_STRUCT(fix, FIX)
#define WEATHER(X) X(str, city, "The city name")
AI_STRUCT(weather, WEATHER)

static int bad;

static void expect(int cond, const char *what) {
    printf("%s  %s", cond ? "ok  " : "BAD ", what);
    if (!cond) printf("  [status %s: %s]", status_name(ai_status()), ai_error());
    printf("\n");
    if (!cond) bad = 1;
}

/* The program's side: what one function answers with, and what it was asked. */
struct program {
    const char *digest;             /* of every model it lists */
    int canned, canned_get;         /* POSTs, and GETs too, are answered with the next three */
    int rc, status;
    const char *reply;
    FILE *log;                      /* one line per POST: path, body */
    atomic_int gets, posts, others; /* requests by kind; others must stay 0 */
    int meet;                       /* a POST waits until another one runs too */
    atomic_int inside, together;    /* POSTs running now; two have run at once */
    atomic_int hold, held;          /* a GET waits while hold is set; held: one has come */
};

static int give(char **reply, const char *s) {
    if (!s) return 0;
    *reply = strdup(s);
    return *reply ? 0 : 1;
}

static void nap(void) { nanosleep(&(struct timespec){0, 1000000}, NULL); }

/* An ai_send_fn. The replies are the mock server's, so that a conversation goes on alike. */
static int answer(void *arg, const char *method, const char *path, const char *body, double timeout,
                  ai_text_fn emit, void *emit_arg, int *status, char **reply) {
    struct program *p = arg;
    char out[1024];
    int get = !strcmp(method, "GET");
    (void)emit_arg;
    if (emit) /* no call here streams (tests/ai/stream.c has those) */
        atomic_fetch_add(&p->others, 1);
    else if (get && !strcmp(path, "/api/tags") && !body && timeout > 0 && timeout <= 30)
        atomic_fetch_add(&p->gets, 1);
    else if (!strcmp(method, "POST") && body && timeout > 0)
        atomic_fetch_add(&p->posts, 1);
    else
        atomic_fetch_add(&p->others, 1);
    if (p->canned && (!get || p->canned_get)) {
        *status = p->status;
        int rc = give(reply, p->reply);
        return p->rc ? p->rc : rc;
    }
    *status = 200;
    if (get) {
        atomic_store(&p->held, 1);
        while (atomic_load(&p->hold)) nap();
        snprintf(out, sizeof out,
                 "{\"models\":[{\"name\":\"inkling-2-mini:latest\",\"digest\":\"%s\"},"
                 "{\"name\":\"autotrust-jev:latest\",\"digest\":\"%s\"},"
                 "{\"name\":\"embeddinggemma-2:latest\",\"digest\":\"%s\"}]}",
                 p->digest, p->digest, p->digest);
        return give(reply, out);
    }
    if (p->log) fprintf(p->log, "%s %s\n", path, body);
    if (atomic_fetch_add(&p->inside, 1) > 0) atomic_store(&p->together, 1);
    for (int i = 0; p->meet && i < 10000 && !atomic_load(&p->together); i++) nap();
    atomic_fetch_sub(&p->inside, 1);
    if (!strcmp(path, "/v1/systemone"))
        return give(reply, strstr(body, "\"noul\"")
                               ? "{\"answers\":{\"q\":{\"type\":\"noul\",\"noul\":0.9}}}"
                               : "{\"answers\":{\"team\":{\"type\":\"choice\",\"choice\":\"billing\","
                                 "\"confidence\":0.93,\"probabilities\":{\"bug\":0.07,\"billing\":0.93}}}}");
    if (!strcmp(path, "/api/embed"))
        return give(reply, "{\"embeddings\":[[1,0],[0.6,0.8]],\"prompt_eval_count\":10}");
    if (strcmp(path, "/api/chat")) {
        *status = 404;
        return give(reply, "{\"error\":\"unknown endpoint\"}");
    }
    if (strstr(body, "\"format\""))
        return give(reply, "{\"message\":{\"role\":\"assistant\",\"content\":"
                           "\"{\\\"title\\\": \\\"mock title\\\", \\\"risk\\\": 0.5}\"}}");
    if (strstr(body, "\"role\":\"tool\""))
        return give(reply, "{\"message\":{\"role\":\"assistant\",\"content\":\"Mock answer from tools\"}}");
    if (strstr(body, "\"tools\""))
        return give(reply, "{\"message\":{\"role\":\"assistant\",\"content\":\"\","
                           "\"thinking\":\"Mock thinking: calling 1 tools\",\"tool_calls\":[{\"type\":"
                           "\"function\",\"function\":{\"name\":\"weather\",\"arguments\":"
                           "{\"city\":\"mock city\"},\"index\":0}}]}}");
    tld_json_obj *o = NULL, *m = NULL, *r = NULL;
    tld_strbuf *b = NULL;
    const char *text = NULL;
    int rc = 1;
    if (tld_json_parse(body, &o) == TLD_OK && tld_json_get_str(o, "messages[0].content", &text) == TLD_OK) {
        snprintf(out, sizeof out, "Mock reply to: %.200s", text);
        if (tld_json_obj_add(&m, TLD_JSTR("content", out)) == TLD_OK &&
            tld_json_obj_add(&r, TLD_JOBJ("message", m)) == TLD_OK &&
            tld_json_obj_add(&r, TLD_JINT("prompt_eval_count", 40)) == TLD_OK &&
            tld_json_obj_add(&r, TLD_JINT("eval_count", 12)) == TLD_OK && tld_strbuf_alloc(&b, 256) == TLD_OK &&
            tld_json_dump(r, b, TLD_JSON_COMPACT) == TLD_OK)
            rc = give(reply, TLD_STR(b));
    }
    tld_json_obj_free(o);
    tld_json_obj_free(r);
    tld_strbuf_free(b);
    return rc;
}

static int use(struct program *p) { return ai_defaults(AI_CONFIG(.send = answer, .send_arg = p)); }

static int has(const char *s, const char *want) { return s && strstr(s, want) != NULL; }

static int mode_calls(const char *how, const char *log) {
    struct program p = {.digest = "sha256:p"};
    int in_process = !strcmp(how, "send");
    if (in_process) {
        if (log && !(p.log = fopen(log, "w"))) return 1;
        expect(use(&p) == TLD_OK, "ai_defaults with .send");
    }
    const char *s = ai_text("Say \"h\xc3\xa9llo\" to %s", "you\n\tand me \\");
    expect(s && !strcmp(s, "Mock reply to: Say \"h\xc3\xa9llo\" to you\n\tand me \\"), "ai_text");
    expect(ai_last()->prompt_tokens == 40 && ai_last()->output_tokens == 12, "ai_last: the tokens");
    expect(in_process ? !strcmp(ai_last()->host, "in-process") : has(ai_last()->host, "http://"),
           "ai_last: the host");
    struct fix f;
    expect(ai_fill(&f, fix, "Propose a fix for: %s", "a crash") == TLD_OK && f.risk == 0.5 &&
               !strcmp(f.title, "mock title"),
           "ai_fill");
    expect(ai_yesno("Is a refund requested?", "{\"ticket\": \"refund please\", \"n\": 2}") == 0.9, "ai_yesno");
    struct team_answer t = ai_choose(team, "I want a refund");
    expect(t.ok && t.value == billing && t.confidence == 0.93, "ai_choose");
    const char *texts[] = {"first text", "second text"};
    ai_vecs v = ai_embed_all_with(AI_OPTS(.dimensions = AI_I(2)), texts, 2);
    expect(v.x && v.n == 2 && v.dim >= 2, "ai_embed_all");

    ai_chat *c = ai_chat_new(AI_OPTS(.system = "Use the tools.", .temperature = AI_F(0), .seed = AI_I(7)));
    struct weather w;
    expect(ai_chat_tool(c, "weather", "The weather now", weather) == TLD_OK &&
               ai_chat_user(c, "%s", "What is the weather?") == TLD_OK && ai_chat_run(c) && ai_chat_calls(c) == 1,
           "ai_chat_run: a tool call");
    expect(ai_chat_args(c, 0, &w, weather) == TLD_OK && !strcmp(w.city, "mock city"), "ai_chat_args");
    expect(ai_chat_result(c, 0, "%s", "24 C") == TLD_OK && has(ai_chat_run(c), "Mock answer from tools") &&
               ai_chat_calls(c) == 0,
           "ai_chat_run: the final answer");
    ai_chat_free(c);
    if (in_process) {
        expect(p.posts == 7 && p.gets == 7 && p.others == 0, "7 POSTs, a GET /api/tags before each, nothing else");
        if (p.log && fclose(p.log)) bad = 1;
    }
    return bad;
}

/* ai_text with the canned answer in p must fail with status st and a message that holds
 * want and does not send the user to a server */
static void expect_error(struct program *p, const char *what, int st, const char *want) {
    const char *s = ai_text("hi");
    const char *e = ai_error();
    expect(!s && ai_status() == st && has(e, want) && !has(e, "llama") && !has(e, "TLD_AI_HOST") && p->others == 0,
           what);
}

static int mode_errors(void) {
    static const struct {
        const char *what;
        int rc, status;
        const char *reply;
        int st;
        const char *want;
    } cases[] = {
        {"status 404, not found", 0, 404, "{\"error\":\"model 'x' not found\"}", AI_ENOMODEL, "model 'x' not found"},
        {"status 500 with an error", 0, 500, "{\"error\":\"no memory left\"}", AI_EHTTP, "HTTP 500: no memory left"},
        {"status 500 with text", 0, 500, "plain text", AI_EHTTP, "HTTP 500: plain text"},
        {"status 500, NULL reply", 0, 500, NULL, AI_EHTTP, "HTTP 500"},
        {"non-zero return with a message", 1, 0, "cannot load weights", AI_EHTTP, "cannot load weights"},
        {"non-zero return with status 200", -1, 200, "{\"message\":{\"content\":\"x\"}}", AI_EHTTP, "content"},
        {"non-zero return, NULL reply", 1, 0, NULL, AI_EHTTP, "gave no answer"},
        {"status 200, NULL reply", 0, 200, NULL, AI_EHTTP, "without a reply"},
        {"status 200, empty reply", 0, 200, "", AI_EPARSE, "not a JSON object"},
        {"status 200, not JSON", 0, 200, "<html>", AI_EPARSE, "not a JSON object"},
    };
    struct program p = {.digest = "sha256:p", .canned = 1};
    expect(use(&p) == TLD_OK, "ai_defaults with .send");
    for (p.canned_get = 0; p.canned_get < 2; p.canned_get++) {
        printf("%s\n", p.canned_get ? "GET /api/tags:" : "POST /api/chat:");
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            p.rc = cases[i].rc;
            p.status = cases[i].status;
            p.reply = cases[i].reply;
            expect_error(&p, cases[i].what, cases[i].st, cases[i].want);
        }
    }
    p.canned = 0;
    int posts = p.posts;
    expect(!ai_text_with(AI_OPTS(.model = "absent"), "hi") && ai_status() == AI_ENOMODEL && has(ai_error(), "absent") &&
               !has(ai_error(), "llama") && p.posts == posts,
           "a model that GET /api/tags does not list: AI_ENOMODEL, no POST");
    expect(ai_text("hi") != NULL, "the next call works");
    return bad;
}

/* one thread's call waits in a's GET while the other thread changes the defaults to b */
struct flight {
    struct program *a, *b;
    const char *text;
    int rc;
};

static void flight_job(int i, void *ctx) {
    struct flight *f = ctx;
    if (i == 0) {
        f->text = ai_text("in flight");
    } else {
        while (!atomic_load(&f->a->held)) nap();
        f->rc = use(f->b);
        atomic_store(&f->a->hold, 0);
    }
}

static int mode_switch(void) {
    struct program a = {.digest = "sha256:a"}, b = {.digest = "sha256:b"};
    const char *h = getenv("TLD_AI_HOST");
    if (!h || strncmp(h, "http://127.0.0.1:", 17) || !strcmp(h + 17, "11434")) {
        fprintf(stderr, "send: refusing to run against %s\n", h ? h : "(none)");
        return 1;
    }
    expect(ai_text("same") && !strcmp(ai_last()->host, h), "the server");
    expect(use(&a) == TLD_OK && ai_text("same") && a.gets == 1 && a.posts == 1, "a function");
    expect(ai_text("same") && a.gets == 2, "it is asked for its digests at every call");
    expect(use(&b) == TLD_OK && ai_text("same") && b.gets == 1 && b.posts == 1 && a.posts == 2, "another function");
    expect(ai_defaults(AI_CONFIG(.llm = "inkling-2-mini:latest")) == TLD_OK && ai_text("same") &&
               !strcmp(ai_last()->host, h) && b.posts == 1,
           "an ai_defaults without .send: the server");
    expect(use(&b) == TLD_OK && ai_text("same") && b.posts == 2, "the function again");
    expect(ai_defaults(NULL) == TLD_OK && ai_text("same") && !strcmp(ai_last()->host, h) && b.posts == 2,
           "ai_defaults(NULL): the server");

    struct flight f = {&a, &b, NULL, TLD_FAIL};
    a.gets = a.posts = b.gets = b.posts = 0;
    a.held = 0;
    a.hold = 1;
    expect(use(&a) == TLD_OK, "ai_defaults with .send");
    ai_parallel(2, 2, flight_job, &f);
    expect(f.rc == TLD_OK && f.text && a.gets == 1 && a.posts == 1 && b.gets == 0 && b.posts == 0,
           "a call in flight keeps the function it started with");
    expect(ai_text("later") && b.posts == 1, "the next call uses the new one");
    return bad;
}

static int mode_cache(const char *digest, int posts) {
    struct program p = {.digest = digest};
    expect(use(&p) == TLD_OK, "ai_defaults with .send");
    expect(ai_text("cached") && p.posts == posts && p.gets == 1, "ai_text, the requests that reach the function");
    expect(ai_last()->from_cache == !posts && !strcmp(ai_last()->host, "in-process"), "ai_last");
    return bad;
}

static atomic_int job_fail;

static void job(int i, void *ctx) {
    char want[64];
    (void)ctx;
    snprintf(want, sizeof want, "Mock reply to: job %d", i);
    const char *s = ai_text("job %d", i);
    if (!s || strcmp(s, want) || !ai_choose(team, "I want a refund").ok) atomic_store(&job_fail, 1);
}

static int mode_parallel(void) {
    struct program p = {.digest = "sha256:p", .meet = 1};
    expect(use(&p) == TLD_OK, "ai_defaults with .send");
    ai_parallel(64, 8, job, NULL);
    expect(!job_fail && p.posts == 128 && p.others == 0, "64 jobs on 8 threads, each with its own reply");
    expect(p.together, "calls run at the same time: no lock is held");
    return bad;
}

int main(int argc, char **argv) {
    test_init_keep(&argc, argv, "MODE ARGS...",
                   "ai_config.send checks, driven by tests/ai/run.sh:\n"
                   "  calls send|http [LOG]   each kind of call, answered in process or by the mock\n"
                   "  errors                  failures and replies that are no answer\n"
                   "  switch                  server, function, other function, NULL (needs the mock)\n"
                   "  cache DIGEST NEW        one call; NEW (0 or 1) requests must reach the function\n"
                   "  parallel                64 jobs on 8 threads\n"
                   "Example: TLD_AI_HOST=http://127.0.0.1:9 ai-send errors");
    if (argc >= 3 && !strcmp(argv[1], "calls")) return mode_calls(argv[2], argc > 3 ? argv[3] : NULL);
    if (argc >= 2 && !strcmp(argv[1], "errors")) return mode_errors();
    if (argc >= 2 && !strcmp(argv[1], "switch")) return mode_switch();
    if (argc >= 4 && !strcmp(argv[1], "cache")) return mode_cache(argv[2], atoi(argv[3]));
    if (argc >= 2 && !strcmp(argv[1], "parallel")) return mode_parallel();
    fprintf(stderr, "usage: send calls send|http [LOG] | errors | switch | cache DIGEST NEW | parallel\n");
    return 2;
}
