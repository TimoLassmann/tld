/* tests/ai/backend.c [GROUP...] - models answered by a function of the program beside the local
 * ones (ai_backend), and what ai_last() and ai_total() say about tokens and cost.
 *
 * Everything runs in process: "mine/..." and "other/..." are answered by backend() below, and
 * the local models by local(), an ai_config.send. Only `mix` needs a server, the mock at
 * TLD_AI_HOST (run.sh backend). Each group runs in a child process of its own, since the
 * environment is read once, the cache is opened once and the totals are of the process. */
#define TLD_IMPLEMENTATION
#include "tld.h"
#include "test.h"
#include "status_name.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#define TEAM(X) X(bug, "A software defect") X(billing, "Payments and refunds")
AI_CHOICE(team, "Which team should handle this ticket?", TEAM)
#define URG(X) X(low, "Can wait") X(high, "Now")
AI_SCALE(urgency, "How urgent?", URG)
#define FIX(X) X(str, title, "One-line summary", 0, 0, 80) X(num, risk, "Risk 0 to 1")
AI_STRUCT(fix, FIX)
#define WEATHER(X) X(str, city, "The city name")
AI_STRUCT(weather, WEATHER)

static int bad;

static void expect(int cond, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void expect(int cond, const char *fmt, ...) {
    va_list ap;
    printf("%s  ", cond ? "ok  " : "BAD ");
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    if (!cond) printf("  [status %s: %s]", status_name(ai_status()), ai_error());
    printf("\n");
    fflush(stdout);
    if (!cond) bad = 1;
}
static int eq(const char *a, const char *b) { return a == b || (a && b && !strcmp(a, b)); }
static int has(const char *s, const char *want) { return s && strstr(s, want) != NULL; }
static int near(double a, double b) { return fabs(a - b) < 1e-9; }

/* ---- the backend --------------------------------------------------------------------- */

/* One answer of it. No reply: it returns non-zero. */
struct answer { int status; const char *reply; const char *const *pieces; };
#define MSG(text) "{\"message\":{\"role\":\"assistant\",\"content\":\"" text "\"}"
#define USED ",\"prompt_eval_count\":100,\"eval_count\":20,\"usage\":{\"cache_read_tokens\":60,\"cache_write_tokens\":30,\"cost_usd\":0.25}}"
#define UNPRICED ",\"prompt_eval_count\":100,\"eval_count\":20}"
#define FAILED(reason) "{\"error\":\"it went wrong\",\"reason\":\"" reason "\"}"

struct fake {
    pthread_mutex_t mu;
    struct answer q[16];   /* the answers to come; then `always` */
    struct answer always;
    int head, tail, calls, odd, cancelled; /* odd: requests that no backend may get */
    char *body[64];
    double timeout;
};
static struct fake A = {.mu = PTHREAD_MUTEX_INITIALIZER, .always = {200, MSG("Hello") USED, NULL}},
                   B = {.mu = PTHREAD_MUTEX_INITIALIZER, .always = {200, MSG("Other") USED, NULL}};

static int backend(void *arg, const char *method, const char *path, const char *body, double timeout, ai_text_fn emit,
                   void *emit_arg, int *status, char **reply) {
    struct fake *f = arg;
    pthread_mutex_lock(&f->mu);
    struct answer a = f->head < f->tail ? f->q[f->head++] : f->always;
    if (strcmp(method, "POST") || !body || strncmp(path, "/", 1) || *status || *reply) f->odd++;
    if (f->calls < 64) f->body[f->calls] = strdup(body ? body : "");
    f->calls++;
    f->timeout = timeout;
    pthread_mutex_unlock(&f->mu);
    for (const char *const *p = a.pieces; emit && p && *p; p++)
        if (emit(emit_arg, *p)) {
            f->cancelled++;
            a.status = 499;
            break;
        }
    *status = a.status;
    if (a.reply) *reply = strdup(a.reply);
    return !*reply;
}
static void next(struct fake *f, int status, const char *reply) { f->q[f->tail++] = (struct answer){status, reply, NULL}; }
static const char *sent(const struct fake *f, int i) { return i < f->calls && i < 64 && f->body[i] ? f->body[i] : ""; }
static void forget(struct fake *f) {
    for (int i = 0; i < 64; i++) {
        free(f->body[i]);
        f->body[i] = NULL;
    }
    f->head = f->tail = f->calls = 0;
}
static int both(void) { return ai_backend("mine", backend, &A) == TLD_OK && ai_backend("other", backend, &B) == TLD_OK; }

/* ---- the local models ---------------------------------------------------------------- */

static atomic_int local_posts;
static int local(void *arg, const char *method, const char *path, const char *body, double timeout, ai_text_fn emit,
                 void *emit_arg, int *status, char **reply) {
    (void)arg, (void)timeout, (void)emit, (void)emit_arg;
    if (*method == 'P') atomic_fetch_add(&local_posts, 1);
    *status = 200;
    *reply = strdup(*method == 'G' ? "{\"models\":[{\"name\":\"m:latest\",\"digest\":\"sha256:1\"}]}"
                    : !strcmp(path, "/api/embed") ? "{\"embeddings\":[[1,0],[0.6,0.8]],\"prompt_eval_count\":10}"
                    : strstr(body, "\"noul\"") ? "{\"answers\":{\"q\":{\"noul\":0.9}},\"usage\":{\"input_tokens\":9,\"output_tokens\":1}}"
                    : strstr(body, "\"choice\"") ? "{\"answers\":{\"team\":{\"choice\":\"billing\",\"confidence\":0.9,\"probabilities\":{\"bug\":0.1,\"billing\":0.9}}}}"
                    : strstr(body, "\"score\"") ? "{\"answers\":{\"urgency\":{\"score\":0.8,\"confidence\":0.7}}}"
                    : strstr(body, "\"format\"") ? "{\"message\":{\"role\":\"assistant\",\"content\":\"{\\\"title\\\":\\\"t\\\",\\\"risk\\\":0.5}\"}}"
                    : strstr(body, "\"role\":\"tool\"") || !strstr(body, "\"tools\"")
                        ? "{\"message\":{\"role\":\"assistant\",\"content\":\"Hello\"},\"prompt_eval_count\":40,\"eval_count\":12}"
                        : "{\"message\":{\"role\":\"assistant\",\"content\":\"\",\"thinking\":\"hm\",\"tool_calls\":[{\"function\":"
                          "{\"name\":\"weather\",\"arguments\":{\"city\":\"Perth\"}}}]}}");
    return !*reply;
}
/* One call of every kind to local models; the keys in g_keys are from before ai_backend. */
static int old_calls(void) {
    struct fix f;
    const char *stop[] = {"END", NULL}, *texts[] = {"one", "two"};
    int ok = ai_defaults(AI_CONFIG(.llm = "m", .decider = "m", .embedder = "m", .send = local, .num_ctx = AI_I(4096),
                                   .opts = AI_OPTS(.keep_alive = "10m", .temperature = AI_F(0.25)))) == TLD_OK;
    ok = ok && ai_text("Hi") && ai_text("Hi") &&
         ai_text_with(AI_OPTS(.system = "Be brief.", .seed = AI_I(7), .top_p = AI_F(0.5), .num_ctx = AI_I(99), .stop = stop,
                              .think = "high", .extra_options = "{\"repeat_penalty\":1.1}"), "Hi");
    ok = ok && ai_fill(&f, fix, "Propose a fix") == TLD_OK && ai_yesno("Refund?", "{\"n\": 2}") == 0.9 &&
         ai_choose(team, "Refund me").ok && ai_rate(urgency, "Refund me").ok &&
         ai_embed_all_with(AI_OPTS(.dimensions = AI_I(2), .keep_alive = "1m"), texts, 2).x;
    ai_chat *c = ai_chat_new(AI_OPTS(.system = "Use the tools."));
    ok = ok && c && ai_chat_tool(c, "weather", "The weather now", weather) == TLD_OK && ai_chat_user(c, "%s", "Weather?") == TLD_OK &&
         ai_chat_run(c) && ai_chat_calls(c) == 1 && ai_chat_result(c, 0, "%s", "24 C") == TLD_OK && ai_chat_run(c);
    ai_chat_free(c);
    return ok;
}

static int use_local(void) { return ai_defaults(AI_CONFIG(.llm = "m", .decider = "m", .embedder = "m", .send = local)) == TLD_OK; }
#define MINE AI_OPTS(.model = "mine/a")

/* ---- groups -------------------------------------------------------------------------- */

static void g_names(void) {
    static const char *const wrong[] = {NULL, "", "a/b", "Mine", "a b", "a.b", "12345678901234567890123456789012"};
    for (size_t i = 0; i < sizeof wrong / sizeof *wrong; i++)
        expect(ai_backend(wrong[i], backend, &A) == TLD_FAIL && ai_status() == AI_EARG, "bad name %s", wrong[i] ? wrong[i] : "NULL");
    expect(ai_backend("1234567890123456789012345678_-a", backend, &A) == TLD_OK && ai_status() == AI_OK, "a name of 31 characters");
    expect(eq(ai_text_with(AI_OPTS(.model = "1234567890123456789012345678_-a/x"), "Hi"), "Hello"), "it answers");
    expect(ai_backend("1234567890123456789012345678_-a", NULL, NULL) == TLD_OK, "removed");
    expect(ai_backend("never", NULL, NULL) == TLD_OK, "removing one that is not there is no error");
    char n[16];
    int ok = 1;
    for (int i = 0; i < 16; i++) {
        snprintf(n, sizeof n, "b%d", i);
        ok = ok && ai_backend(n, backend, &A) == TLD_OK;
    }
    expect(ok, "16 backends");
    expect(ai_backend("more", backend, &A) == TLD_FAIL && ai_status() == AI_EARG, "a 17th is refused");
    expect(ai_backend("b3", backend, &B) == TLD_OK && eq(ai_text_with(AI_OPTS(.model = "b3/x"), "Hi"), "Other"),
           "one that is there can still be replaced");
    expect(ai_backend("b0", NULL, NULL) == TLD_OK && ai_backend("more", backend, &B) == TLD_OK, "one removed makes room");
    ok = eq(ai_text_with(AI_OPTS(.model = "more/x"), "Hi"), "Other");
    for (int i = 1; i < 16; i++) {
        char m[24];
        snprintf(m, sizeof m, "b%d/x", i);
        ok = ok && eq(ai_text_with(AI_OPTS(.model = m), "Hi"), i == 3 ? "Other" : "Hello");
    }
    expect(ok, "the others are as they were");
}

static void g_route(void) {
    expect(use_local() && both(), "registered");
    expect(eq(ai_text("Hi"), "Hello") && local_posts == 1 && !A.calls && eq(ai_last()->host, "in-process"), "a local model");
    expect(eq(ai_text_with(AI_OPTS(.model = "other/a"), "Hi"), "Other") && B.calls == 1 && local_posts == 1 && !A.calls,
           "a prefix wins over .send");
    expect(eq(ai_last()->host, "other") && eq(ai_last()->model, "other/a"), "ai_last: host and model");
    expect(ai_text_with(AI_OPTS(.model = "mine/x/y:z"), "Hi") && has(sent(&A, 0), "\"model\":\"mine/x/y:z\""),
           "split at the first '/', the whole name is sent");
    static const char *const local_names[] = {"mine", "nobody/a", "min/a", "mines/a", "/a", "xmine/a", ""};
    int calls = A.calls + B.calls;
    for (size_t i = 0; i < sizeof local_names / sizeof *local_names; i++)
        expect(!ai_text_with(AI_OPTS(.model = local_names[i]), "Hi") && ai_status() == AI_ENOMODEL && A.calls + B.calls == calls,
               "'%s' is no model of a backend", local_names[i]);
    expect(ai_defaults(AI_CONFIG(.llm = "mine/d", .decider = "mine/e", .embedder = "mine/f", .send = local)) == TLD_OK, "ai_defaults");
    forget(&A);
    next(&A, 200, MSG("Hello") USED);
    next(&A, 200, "{\"answers\":{\"q\":{\"noul\":0.25}},\"usage\":{\"input_tokens\":9,\"output_tokens\":1,\"cost_usd\":0.5}}");
    next(&A, 200, "{\"embeddings\":[[1,0,2]],\"prompt_eval_count\":7}");
    expect(ai_text("Hi") && ai_yesno("Refund?", "x") == 0.25, "the defaults name its models: text, decision");
    expect(ai_last()->prompt_tokens == 9 && ai_last()->output_tokens == 1 && near(ai_last()->cost.v, 0.5), "its usage");
    expect(ai_embed("x").dim == 3 && ai_last()->prompt_tokens == 7 && !ai_last()->cost.set, "an embedding");
    expect(has(sent(&A, 0), "mine/d") && has(sent(&A, 1), "mine/e") && has(sent(&A, 2), "mine/f") && local_posts == 1 && !A.odd,
           "each got its own model");
    expect(ai_text("Hi") && A.calls == 4 && ai_defaults(NULL) == TLD_OK &&
               ai_text_with(MINE, "Hi") && A.calls == 5, "ai_defaults(NULL) keeps the backends");
    expect(ai_backend("mine", backend, &B) == TLD_OK && eq(ai_text_with(MINE, "Hi"), "Other"), "replaced");
    expect(use_local() && ai_backend("mine", NULL, NULL) == TLD_OK && !ai_text_with(MINE, "Hi") && ai_status() == AI_ENOMODEL,
           "removed: a local name again");
}

/* A socket that only listens stands for the server: a connection would wait in its queue. */
static void g_noserver(void) {
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    socklen_t n = sizeof a;
    char host[64];
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0 || bind(fd, (struct sockaddr *)&a, sizeof a) || listen(fd, 8) || getsockname(fd, (struct sockaddr *)&a, &n)) exit(9);
    snprintf(host, sizeof host, "http://127.0.0.1:%d", ntohs(a.sin_port));
    setenv("TLD_AI_HOST", host, 1);
    struct fix f;
    struct pollfd p = {fd, POLLIN, 0};
    expect(both() && ai_text_with(MINE, "Hi"), "text");
    next(&A, 200, MSG("{\\\"title\\\":\\\"t\\\",\\\"risk\\\":1}") "}");
    expect(ai_fill_with(MINE, &f, fix, "Hi") == TLD_OK && eq(f.title, "t"), "a struct");
    ai_chat *c = ai_chat_new(MINE);
    expect(ai_chat_user(c, "Hi") == TLD_OK && ai_chat_run(c), "a conversation");
    ai_chat_free(c);
    expect(poll(&p, 1, 0) == 0, "no connection was made to the server");
    close(fd);
    expect(ai_text_with(MINE, "Hi") && !ai_text("Hi") && ai_status() == AI_ENOSERVER && ai_text_with(MINE, "Hi"),
           "with no server only the local model fails");
    expect(ai_defaults(AI_CONFIG(.host = "http://[bad")) == TLD_OK && ai_text_with(MINE, "Hi"), "TLD_AI_HOST does not matter");
}

static int cache_lines(char *out[], int max) {
    FILE *f = fopen(getenv("TLD_AI_DB"), "r");
    static char line[32][8192];
    int n = 0;
    while (f && n < max && n < 32 && fgets(line[n], sizeof line[n], f)) out[n] = line[n], n++;
    if (f) fclose(f);
    return n;
}

static void g_keys(void) {
    static const char *const keys[] = {"c06527156734f1fe#1", "c06527156734f1fe#2", "4539be8ab8e42505#1", "ec6d11c7490ae1a3#1",
                                       "1836f733b18df2d6#1", "226ab0c7e287f9ba#1", "2422d1fd85bf8f81#1", "a13b40324072bee7#1",
                                       "cdf33370a54bb3ef#1", "d939233072149aa0#1"};
    char *l[32], want[64];
    expect(both() && old_calls(), "every kind of call to local models");
    int n = cache_lines(l, 32);
    expect(n == 10, "10 entries (%d)", n);
    for (int i = 0; i < n && i < 10; i++) {
        snprintf(want, sizeof want, "{\"key\":\"%s\",", keys[i]);
        expect(!strncmp(l[i], want, strlen(want)) && !has(l[i], "prompt_cache"), "the key of request %d is as before", i);
    }
}

static void g_body(void) {
    char *l[32];
    expect(both() && ai_defaults(AI_CONFIG(.llm = "mine/a", .embedder = "mine/e", .num_ctx = AI_I(4096),
                                           .opts = AI_OPTS(.keep_alive = "10m", .num_ctx = AI_I(5), .seed = AI_I(3)))) == TLD_OK, "defaults");
    setenv("TLD_AI_NUM_CTX", "77", 1); /* read already: no effect, and not below either */
    expect(ai_text("Hi") && eq(sent(&A, 0), "{\"model\":\"mine/a\",\"messages\":[{\"role\":\"user\",\"content\":\"Hi\"}],\"stream\":false,"
                                           "\"options\":{\"seed\":3}}"),
           "the program's num_ctx and keep_alive are left out: %s", sent(&A, 0));
    expect(ai_text_with(AI_OPTS(.num_ctx = AI_I(9), .keep_alive = "1m", .prompt_cache = "off"), "Hi") &&
               eq(sent(&A, 1), "{\"model\":\"mine/a\",\"messages\":[{\"role\":\"user\",\"content\":\"Hi\"}],\"stream\":false,"
                               "\"options\":{\"seed\":3,\"num_ctx\":9},\"keep_alive\":\"1m\"}"),
           "the call's own are sent: %s", sent(&A, 1));
    expect(ai_text_with(AI_OPTS(.prompt_cache = "1h"), "Hi") && has(sent(&A, 2), ",\"prompt_cache\":{\"ttl\":\"1h\",\"upto\":\"end\"}}"),
           "prompt_cache in a text call: %s", sent(&A, 2));
    expect(ai_text_with(AI_OPTS(.prompt_cache = "5m", .system = "S"), "Hi") &&
               has(sent(&A, 3), ",\"prompt_cache\":{\"ttl\":\"5m\",\"upto\":\"system\"}}"), "with a system prompt: %s", sent(&A, 3));
    int n = cache_lines(l, 32);
    char k0[20] = "", k2[20] = "";
    if (n == 4) memcpy(k0, l[0] + 8, 16), memcpy(k2, l[2] + 8, 16);
    expect(n == 4 && eq(k0, k2) && l[0][25] == '1' && l[2][25] == '2' && has(l[0], "\"digest\":\"backend:mine\""),
           "prompt_cache is not in the key, the digest is the backend's name");
    expect(n == 4 && !has(l[2], "prompt_cache") && !has(l[3], "prompt_cache"), "nor in the entry");
    /* FNV-1a 64, computed here from the documented parts */
    uint64_t h = 1469598103934665603ULL;
    const char *part[] = {"/api/chat", "backend:mine", sent(&A, 0)};
    for (int i = 0; i < 3; i++) {
        for (const char *p = part[i]; *p; p++) h = (h ^ (unsigned char)*p) * 1099511628211ULL;
        h *= 1099511628211ULL;
    }
    char want[20];
    snprintf(want, sizeof want, "%016llx", (unsigned long long)h);
    expect(eq(k0, want), "the key is the hash of endpoint, digest and body");

    forget(&A);
    for (int i = 0; i < 4; i++) {
        static const char *const pc[] = {NULL, "1h", "off", NULL};
        if (i == 3) ai_defaults(AI_CONFIG(.llm = "mine/a", .opts = AI_OPTS(.prompt_cache = "off")));
        ai_chat *c = ai_chat_new(AI_OPTS(.system = "S", .prompt_cache = pc[i]));
        expect(ai_chat_user(c, "Hi") == TLD_OK && ai_chat_run(c), "a conversation");
        ai_chat_free(c);
    }
    expect(has(sent(&A, 0), ",\"prompt_cache\":{\"ttl\":\"5m\",\"upto\":\"end\"}}") && has(sent(&A, 1), "{\"ttl\":\"1h\",\"upto\":\"end\"}}") &&
               !has(sent(&A, 2), "prompt_cache") && !has(sent(&A, 3), "prompt_cache"),
           "conversations: \"5m\", unless the call or the defaults say otherwise");
    next(&A, 200, "{\"embeddings\":[[1]]}");
    expect(ai_defaults(AI_CONFIG(.num_ctx = AI_I(4096))) == TLD_OK && ai_embed_with(AI_OPTS(.model = "mine/e", .prompt_cache = "5m"), "x").x &&
               eq(sent(&A, 4), "{\"model\":\"mine/e\",\"input\":[\"x\"]}"), "an embedding: %s", sent(&A, 4));
    expect(ai_defaults(AI_CONFIG(.llm = "mine/a", .timeout = AI_I(12))) == TLD_OK && ai_text("Hi") && A.timeout == 12, "the timeout");
}

static void g_reasons(void) {
    static const struct { int status; const char *reply; int st; const char *msg; } t[] = {
        {400, FAILED("argument"), AI_EARG, "mine: it went wrong"},
        {404, FAILED("no_model"), AI_ENOMODEL, "mine: it went wrong"},
        {503, FAILED("unreachable"), AI_ENOSERVER, "mine: it went wrong"},
        {401, FAILED("auth"), AI_EAUTH, "mine: it went wrong"},
        {429, FAILED("limit"), AI_ELIMIT, "mine: it went wrong"},
        {422, FAILED("refused"), AI_EREFUSED, "mine: it went wrong"},
        {422, FAILED("length"), AI_ELENGTH, "mine: it went wrong"},
        {500, FAILED("cancelled"), AI_ECANCEL, "mine: it went wrong"},
        {500, FAILED("other"), AI_EHTTP, "mine: it went wrong"},
        {404, "{\"error\":\"model not found\"}", AI_EHTTP, "mine: model not found"},
        {500, "{\"error\":7,\"reason\":7}", AI_EHTTP, "mine: HTTP 500: {\"error\":7,\"reason\":7}"},
        {502, "<html>", AI_EHTTP, "mine: HTTP 502: <html>"},
        {500, "", AI_EHTTP, "mine: HTTP 500: "},
        {200, NULL, AI_EHTTP, "mine: the backend gave no answer"},
        {200, "<html>", AI_EPARSE, "POST /api/chat: reply is not a JSON object"},
        {200, "{}", AI_EPARSE, "/api/chat: no message content in the reply"},
    };
    expect(both(), "registered");
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) {
        next(&A, t[i].status, t[i].reply);
        expect(!ai_text_with(MINE, "Hi") && ai_status() == t[i].st && eq(ai_error(), t[i].msg), "%s: %s",
               status_name(t[i].st), t[i].msg);
        A.head = A.tail = 0;
    }
    ai_send_fn fn = backend;
    struct answer local_answer = {429, FAILED("limit"), NULL};
    A.always = local_answer;
    expect(ai_defaults(AI_CONFIG(.llm = "m", .send = fn, .send_arg = &A)) == TLD_OK && !ai_text("Hi") && ai_status() == AI_EHTTP &&
               has(ai_error(), "HTTP 429"), "for .send a reason means nothing");
    expect(ai__set_error(AI_EAUTH, "no key %d", 1) == -1 && ai_status() == AI_EAUTH && eq(ai_error(), "no key 1") &&
               ai__set_error(AI_OK, "%s", "") == -1 && ai_status() == AI_OK && !*ai_error(), "ai__set_error");
}

static void g_retries(void) {
    struct fix f;
    ai_field one[] = {{.name = "n", .kind = AI_T_int, .desc = "N"}};
    ai_type t = {.name = "t", .f = one, .n = 1};
    const char *fit = MSG("{\\\"title\\\":\\\"t\\\",\\\"risk\\\":1}") USED, *misfit = MSG("{\\\"title\\\":7}") USED;
    expect(both(), "registered");
    next(&A, 429, FAILED("limit"));
    expect(ai_fill_with(MINE, &f, fix, "Hi") == TLD_FAIL && ai_status() == AI_ELIMIT && A.calls == 1, "ai_fill: a failed request is not made again");
    forget(&A);
    next(&A, 200, "no JSON");
    expect(!ai_fill_dyn_with(MINE, &t, "Hi") && ai_status() == AI_EPARSE && A.calls == 1, "ai_fill_dyn: nor is one without a JSON reply");
    forget(&A);
    next(&A, 200, misfit);
    next(&A, 200, MSG("prose") USED);
    next(&A, 200, fit);
    expect(ai_fill_with(MINE, &f, fix, "Hi") == TLD_OK && A.calls == 3 && eq(f.title, "t"), "a reply that does not fit is asked for again");
    forget(&A);
    next(&A, 200, misfit);
    next(&A, 500, FAILED("x"));
    expect(ai_fill_with(MINE, &f, fix, "Hi") == TLD_FAIL && ai_status() == AI_EHTTP && A.calls == 2, "a failure ends the attempts");

    forget(&A);
    ai_chat *c = ai_chat_new(MINE);
    ai_chat_tool(c, "weather", "The weather", weather);
    ai_chat_user(c, "Hi");
    next(&A, 401, FAILED("auth"));
    expect(!ai_chat_run(c) && ai_status() == AI_EAUTH && A.calls == 1 && ai_chat_len(c) == 1, "ai_chat_run: a failed request is not made again");
    next(&A, 200, "{\"message\":{\"role\":\"assistant\",\"content\":\"\",\"tool_calls\":[{\"function\":{\"name\":\"none\",\"arguments\":{}}}]}}");
    next(&A, 200, MSG("Hello") USED);
    expect(eq(ai_chat_run(c), "Hello") && A.calls == 3, "a reply that does not fit is asked for again");
    ai_chat_free(c);

    A.always = (struct answer){500, FAILED("x"), NULL};
    forget(&A);
    expect(ai_defaults(AI_CONFIG(.llm = "m", .send = local)) == TLD_OK, "local");
    local_posts = 0;
    expect(ai_fill_dyn(&t, "Hi") == NULL && local_posts == 3, "a local model still gets three attempts");
}

static int totals(long requests, long failed, long replays, int64_t prompt, int64_t output, double cost, long unpriced) {
    ai_totals t = ai_total();
    int ok = t.requests == requests && t.failed == failed && t.replays == replays && t.prompt_tokens == prompt &&
             t.output_tokens == output && near(t.cost, cost) && t.unpriced == unpriced;
    if (!ok)
        printf("totals: requests %ld failed %ld replays %ld prompt %lld output %lld cost %g unpriced %ld\n", t.requests, t.failed,
               t.replays, (long long)t.prompt_tokens, (long long)t.output_tokens, t.cost, t.unpriced);
    return ok;
}

static int stop_now(void *arg, const char *piece) { return (void)piece, ++*(int *)arg == 1; }

static void g_usage(void) {
    struct fix f;
    expect(use_local() && both() && totals(0, 0, 0, 0, 0, 0, 0), "nothing yet");
    expect(ai_text_with(MINE, "Hi") != NULL, "a call");
    const ai_info *l = ai_last();
    expect(l->prompt_tokens == 100 && l->output_tokens == 20 && l->cache_read_tokens == 60 && l->cache_write_tokens == 30 &&
               l->cost.set && near(l->cost.v, 0.25) && !l->from_cache, "ai_last: tokens, cached tokens, cost");
    expect(totals(1, 0, 0, 100, 20, 0.25, 0) && ai_total().cache_read_tokens == 60 && ai_total().cache_write_tokens == 30, "ai_total");
    next(&A, 200, MSG("Hi") UNPRICED);
    expect(ai_text_with(MINE, "Hi") && !l->cost.set && l->prompt_tokens == 100 && totals(2, 0, 0, 200, 40, 0.25, 1), "a cost that is not known");
    static const char *const odd[] = {"-1", "\"1\"", "null"};
    for (int i = 0; i < 3; i++) {
        char r[256];
        snprintf(r, sizeof r, MSG("Hi") ",\"usage\":{\"cost_usd\":%s}}", odd[i]);
        next(&A, 200, r);
        const char *s = ai_text_with(MINE, "Hi");
        expect(s && !l->cost.set, "cost_usd %s is no cost", odd[i]);
    }
    ai_total_reset();
    next(&A, 200, MSG("Hi") ",\"usage\":{\"cost_usd\":0}}");
    expect(ai_text_with(MINE, "Hi") && l->cost.set && l->cost.v == 0 && totals(1, 0, 0, 0, 0, 0, 0), "a cost of 0 is known");

    ai_total_reset();
    next(&A, 200, MSG("{}") USED);
    next(&A, 200, MSG("{}") USED);
    next(&A, 200, MSG("{\\\"title\\\":\\\"t\\\",\\\"risk\\\":1}") USED);
    expect(ai_fill_with(MINE, &f, fix, "Hi") == TLD_OK && near(l->cost.v, 0.25) && totals(3, 0, 0, 300, 60, 0.75, 0),
           "three attempts of ai_fill: ai_last has the last, ai_total all");
    next(&A, 429, FAILED("limit"));
    expect(!ai_text_with(MINE, "Hi") && !l->cost.set && !l->prompt_tokens && totals(4, 1, 0, 300, 60, 0.75, 0), "a failure that used nothing");
    next(&A, 422, "{\"error\":\"no\",\"reason\":\"refused\"" USED);
    expect(!ai_text_with(MINE, "Hi") && ai_status() == AI_EREFUSED && l->prompt_tokens == 100 && near(l->cost.v, 0.25) &&
               totals(5, 2, 0, 400, 80, 1, 0), "a failure that was paid for");
    next(&A, 422, "{\"error\":\"no\"" UNPRICED);
    expect(!ai_text_with(MINE, "Hi") && !l->cost.set && totals(6, 3, 0, 500, 100, 1, 1), "one that used tokens at a price not known");

    ai_total_reset();
    static const char *const pieces[] = {"Hel", "lo", NULL};
    int n = 0;
    A.q[A.tail++] = (struct answer){200, MSG("Hel") UNPRICED, pieces};
    expect(!ai_text_with(AI_OPTS(.model = "mine/a", .on_text = stop_now, .on_text_arg = &n), "Hi") && ai_status() == AI_ECANCEL && n == 1 &&
               A.cancelled == 1 && l->prompt_tokens == 100 && totals(1, 1, 0, 100, 20, 0, 1), "cancelled: what it used counts");
    n = 0;
    expect(!ai_text_with(AI_OPTS(.model = "mine/a", .on_text = stop_now, .on_text_arg = &n), "Hi") && ai_status() == AI_ECANCEL &&
               near(l->cost.v, 0.25) && totals(2, 2, 0, 200, 40, 0.25, 1), "cancelled at the whole reply");

    ai_total_reset();
    expect(ai_text("Hi") && l->prompt_tokens == 40 && !l->cost.set && !l->cache_read_tokens && totals(1, 0, 0, 40, 12, 0, 0),
           "a local model: tokens, no cost, and that is not a price unknown");
    expect(!ai_text_with(AI_OPTS(.model = "absent"), "Hi") && totals(1, 0, 0, 40, 12, 0, 0), "a call that made no request does not count");
}

#define CALL(name, args) "{\"function\":{\"name\":\"" name "\",\"arguments\":" args "}}"
#define CARRY ",\"carry\":{\"by\":\"mine\",\"data\":[{\"type\":\"t\",\"sig\":\"a\\\\u00e9/==\",\"e\":{},\"n\":null,\"l\":[]}]}"
static void g_carry(void) {
    static const char *const carried = "\"carry\":{\"by\":\"mine\",\"data\":[{\"type\":\"t\",\"sig\":\"a\\\\u00e9/==\",\"e\":{},\"n\":null,\"l\":[]}]}";
    expect(use_local() && both(), "registered");
    ai_chat *c = ai_chat_new(NULL);
    ai_chat_tool(c, "weather", "The weather", weather);
    ai_chat_user(c, "Hi");
    /* the model comes from the defaults, so that it can change in the middle */
    ai_defaults(AI_CONFIG(.llm = "mine/a", .send = local));
    next(&A, 200, "{\"message\":{\"role\":\"assistant\",\"content\":\"\",\"thinking\":\"hm\",\"tool_calls\":[" CALL("weather", "{\"city\":\"A\"}") "," CALL("weather", "{\"city\":\"B\"}") "]" CARRY "}" USED);
    expect(ai_chat_run(c) && ai_chat_calls(c) == 2 && ai_chat_result(c, 0, "1") == TLD_OK && ai_chat_result(c, 1, "2") == TLD_OK, "a reply with a carry");
    expect(eq(ai_chat_run(c), "Hello") && has(sent(&A, 1), carried), "it comes back unchanged: %s", sent(&A, 1));
    const char *first = sent(&A, 0), *second = sent(&A, 1);
    size_t upto = (size_t)(strstr(first, "],\"stream\"") - first);
    expect(!strncmp(first, second, upto), "the history only grows");
    ai_msg m = ai_chat_msg(c, 1);
    expect(m.calls && !has(m.calls, "carry") && !has(m.text, "carry"), "ai_chat_msg does not show it");
    ai_defaults(AI_CONFIG(.llm = "other/a", .send = local));
    ai_chat_user(c, "More");
    expect(eq(ai_chat_run(c), "Other") && !has(sent(&B, 0), "carry") && has(sent(&B, 0), "\"city\":\"B\"") && has(sent(&B, 0), "\"thinking\":\"hm\""),
           "another backend does not get it: %s", sent(&B, 0));
    ai_defaults(AI_CONFIG(.llm = "m", .send = backend, .send_arg = &B));
    next(&B, 200, "{\"models\":[{\"name\":\"m\"}]}");
    forget(&B);
    next(&B, 200, "{\"models\":[{\"name\":\"m\"}]}");
    ai_chat_user(c, "More");
    expect(ai_chat_run(c) && !has(sent(&B, 1), "carry") && has(sent(&B, 1), "\"city\":\"B\""), "nor does a local model");
    ai_defaults(AI_CONFIG(.llm = "mine/a"));
    ai_chat_user(c, "More");
    expect(ai_chat_run(c) && has(sent(&A, 2), carried), "the first backend still does");
    ai_chat_free(c);
}

/* the same program twice with one cache: run 0 asks, run 1 replays */
static void replay_run(int run) {
    expect(both(), "run %d", run);
    next(&A, 200, MSG("{}") USED);
    next(&A, 200, MSG("{\\\"title\\\":\\\"t\\\",\\\"risk\\\":1}") USED);
    next(&A, 200, "{\"message\":{\"role\":\"assistant\",\"content\":\"One\"" CARRY "}" USED);
    next(&A, 200, MSG("Two") USED);
    if (run) A.head = A.tail = 0, A.always = (struct answer){500, FAILED("x"), NULL};
    struct fix f;
    const ai_info *l = ai_last();
    expect(ai_fill_with(MINE, &f, fix, "Hi") == TLD_OK && l->from_cache == run && l->prompt_tokens == 100 && l->cost.set &&
               near(l->cost.v, run ? 0 : 0.25), "ai_fill, second attempt: tokens as stored, cost %g", l->cost.v);
    ai_chat *c = ai_chat_new(AI_OPTS(.model = "mine/a", .prompt_cache = run ? "1h" : NULL));
    ai_chat_user(c, "Hi");
    expect(eq(ai_chat_run(c), "One") && ai_chat_user(c, "More") == TLD_OK && eq(ai_chat_run(c), "Two"), "a conversation with a carry");
    ai_chat_free(c);
    expect(run ? totals(0, 0, 4, 0, 0, 0, 0) && A.calls == 0 : totals(4, 0, 0, 400, 80, 1, 0) && has(sent(&A, 3), "\"carry\""),
           run ? "nothing was asked, nothing was paid" : "four requests");
    ai_total_reset();
    A.always = (struct answer){200, MSG("New") USED, NULL};
    expect(!run || (eq(ai_text_with(AI_OPTS(.model = "mine/a", .fresh = 1), "x"), "New") && totals(1, 0, 0, 100, 20, 0.25, 0)), ".fresh asks");
}
static void g_replay(void) {
    fflush(stdout);
    for (int run = 0; run < 2; run++) {
        pid_t p = fork();
        int st = 0;
        if (p == 0) {
            replay_run(run);
            exit(bad);
        }
        expect(p > 0 && waitpid(p, &st, 0) == p && st == 0, "run %d ended well", run);
    }
}

struct text { char s[256]; int n; };
static int collect(void *arg, const char *piece) {
    struct text *t = arg;
    strncat(t->s, piece, sizeof t->s - strlen(t->s) - 1);
    t->n++;
    return 0;
}
static void g_stream(void) {
    static const char *const pieces[] = {"Hel", "", "lo", NULL};
    struct text t = {"", 0};
    const ai_opts *o = AI_OPTS(.model = "mine/a", .on_text = collect, .on_text_arg = &t);
    expect(both(), "registered");
    A.q[A.tail++] = (struct answer){200, MSG("Hello") USED, pieces};
    expect(eq(ai_text_with(o, "Hi"), "Hello") && eq(t.s, "Hello") && t.n == 2 && near(ai_last()->cost.v, 0.25), "pieces as the backend emits them");
    expect(has(sent(&A, 0), "\"stream\":false"), "the body still says \"stream\": false");
    t = (struct text){"", 0};
    expect(eq(ai_text_with(o, "Hi"), "Hello") && eq(t.s, "Hello") && t.n == 1, "a backend that emits nothing: one piece");
    t = (struct text){"", 0};
    A.q[A.tail++] = (struct answer){500, FAILED("x"), pieces};
    ai_chat *c = ai_chat_new(o);
    ai_chat_user(c, "Hi");
    expect(!ai_chat_run(c) && ai_status() == AI_EHTTP && t.n == 2 && A.calls == 3 && ai_chat_len(c) == 1, "a failure after pieces");
    t = (struct text){"", 0};
    A.q[A.tail++] = (struct answer){200, MSG("Hello") USED, pieces};
    expect(eq(ai_chat_run(c), "Hello") && eq(t.s, "Hello"), "a conversation");
    ai_chat_free(c);
}

static atomic_int job_bad;
static void job(int i, void *ctx) {
    (void)ctx;
    int mine = i % 2;
    const char *s = mine ? ai_text_with(MINE, "job %d", i) : ai_text("job %d", i);
    const ai_info *l = ai_last();
    if (!s || l->cost.set != mine || !eq(l->host, mine ? "mine" : "in-process")) atomic_store(&job_bad, 1);
    if (i % 50 == 0 && ai_backend("other", i % 100 ? NULL : backend, &B) != TLD_OK) atomic_store(&job_bad, 1);
    if (i % 10 == 9 && !ai_text_with(AI_OPTS(.model = "mine/a", .fresh = 1), "x")) atomic_store(&job_bad, 1);
}
static void g_threads(void) {
    expect(use_local() && both(), "registered");
    ai_parallel(400, 8, job, NULL);
    expect(!job_bad, "400 jobs on 8 threads, half local and half not, while another backend comes and goes");
    expect(totals(440, 0, 0, 200 * 40 + 240 * 100, 200 * 12 + 240 * 20, 60, 0) && !A.odd && local_posts == 200, "the totals of all threads");
}

static void g_ask(void) {
    struct fix f;
    ai__ask a, b;
    char *r = NULL, *none = NULL;
    const char *s = NULL;
    const ai_opts *o = AI_OPTS(.model = "mine/a", .system = "S", .prompt_cache = "1h");
    expect(use_local() && both(), "registered");
    expect(ai__ask_make(NULL, NULL, "Hi", &a) == TLD_FAIL && ai_status() == AI_EARG && !a.body, "a local model: AI_EARG");
    expect(ai__ask_make(o, NULL, NULL, &a) == TLD_FAIL && ai_status() == AI_EARG, "no prompt: AI_EARG");
    expect(ai__ask_make(o, NULL, "Hi", &a) == TLD_OK && ai__ask_make(o, fix__type(), "Hi", &b) == TLD_OK, "text and struct");
    expect(eq(a.endpoint, "/api/chat") && eq(a.model, "mine/a") && eq(a.digest, "backend:mine") && !a.fresh &&
               eq(a.prompt_cache, "{\"ttl\":\"1h\",\"upto\":\"system\"}") && !has(a.body, "prompt_cache") && !A.calls, "its parts, and nothing is sent");
    expect(ai__ask_cached(&a, 1, &r) == 0 && !r && ai_status() == AI_OK, "not in the cache yet");
    expect(ai__ask_store(&a, 1, MSG("Batch") USED) == TLD_OK && ai__ask_store(&b, 1, MSG("{\\\"title\\\":\\\"b\\\",\\\"risk\\\":1}") USED) == TLD_OK,
           "stored");
    expect(ai__ask_cached(&a, 1, &r) == 1 && has(r, "Batch") && ai__ask_cached(&a, 2, &none) == 0 && !none, "found again, as #1 only");
    free(r);
    expect(eq(ai_text_with(o, "Hi"), "Batch") && ai_last()->from_cache && !A.calls, "ai_text_with replays it in the same process");
    expect(ai_fill_with(o, &f, fix, "Hi") == TLD_OK && eq(f.title, "b") && !A.calls, "and ai_fill_with");
    expect(ai_text_with(o, "Hi") && A.calls == 1 && !strncmp(sent(&A, 0), a.body, strlen(a.body) - 1), "the next asks, with the same body");
    char *l[32];
    int n = cache_lines(l, 32);
    expect(n == 3 && !strncmp(l[0] + 8, a.base, 16) && !strncmp(l[2] + 8, a.base, 16) && l[2][25] == '2', "one key for both ways");
    expect(ai__ask_store(&a, 3, "no") == TLD_FAIL && ai_status() == AI_EPARSE, "a reply that is no JSON is not stored");

    ai_total_reset();
    expect(ai__ask_read(&a, MSG("Batch") USED, 0, NULL, NULL, &s) == TLD_OK && eq(s, "Batch") && near(ai_last()->cost.v, 0.25) &&
               eq(ai_last()->host, "mine") && eq(ai_last()->model, "mine/a") && ai_last()->cache_read_tokens == 60, "read a text");
    expect(ai__ask_read(&a, MSG("Batch") USED, 1, NULL, NULL, &s) == TLD_OK && ai_last()->cost.v == 0 && ai_last()->from_cache, "a replay costs nothing");
    expect(ai__ask_read(&b, MSG("{\\\"title\\\":\\\"b\\\",\\\"risk\\\":1}") USED, 0, fix__type(), &f, NULL) == TLD_OK && eq(f.title, "b"), "read a struct");
    expect(ai__ask_read(&b, MSG("{\\\"title\\\":7}") USED, 0, fix__type(), &f, NULL) == TLD_FAIL && ai_status() == AI_ESCHEMA && !f.title, "a misfit");
    expect(ai__ask_read(&a, FAILED("refused"), 0, NULL, NULL, &s) == TLD_FAIL && ai_status() == AI_EREFUSED && !s &&
               eq(ai_error(), "mine: it went wrong"), "a failure");
    expect(ai__ask_read(&a, "{}", 0, NULL, NULL, &s) == TLD_FAIL && ai_status() == AI_EPARSE && ai__ask_read(&a, "no", 0, NULL, NULL, &s) == TLD_FAIL &&
               ai_status() == AI_EPARSE, "no reply at all");
    expect(totals(0, 0, 0, 0, 0, 0, 0), "reading counts nothing");
    expect(ai__ask_count(MSG("Batch") USED) == TLD_OK && ai__ask_count(FAILED("refused")) == TLD_OK && ai__ask_count("no") == TLD_FAIL &&
               totals(2, 1, 0, 100, 20, 0.25, 0), "counted");
    ai__ask_free(&a);
    ai__ask_free(&a);
    ai__ask_free(&b);
    ai__ask_free(NULL);
    expect(ai__ask_timeout() == 300, "the timeout of a request: %g s", ai__ask_timeout());
    expect(ai__ask_make(AI_OPTS(.model = "mine/a", .fresh = 1), NULL, "Hi", &a) == TLD_OK && a.fresh && !a.prompt_cache, ".fresh, no prompt_cache");
    ai__ask_free(&a);
}

/* run.sh backend: with the mock at TLD_AI_HOST; the second run replays all but the .fresh ones */
static void mix_job(int i, void *ctx) {
    (void)ctx;
    const char *s = ai_text("local %d", i), *m = s ? ai_text_with(MINE, "Improve: %s", s) : NULL;
    if (!has(s, "Mock reply to: local") || !eq(m, "Hello") || !eq(ai_last()->host, "mine")) atomic_store(&job_bad, 1);
}
static int mode_mix(int replay) {
    struct fix f;
    expect(both(), "registered");
    expect(has(ai_text("Hi"), "Mock reply to: Hi") && has(ai_last()->host, "http://127.0.0.1:"), "the server");
    expect(eq(ai_text_with(MINE, "Hi"), "Hello") && eq(ai_last()->host, "mine") && has(sent(&A, 0), "mine/a") != replay, "the backend");
    expect(ai_choose(team, "I want a refund").ok && ai_embed("x").x && ai_fill(&f, fix, "Hi") == TLD_OK, "the server: a decision, an embedding, a struct");
    ai_parallel(40, 8, mix_job, NULL);
    expect(!job_bad, "both, 40 times on 8 threads");
    ai_totals t = ai_total();
    expect(replay ? t.requests == 0 && t.replays == 85 && t.cost == 0 && !A.calls
                  : t.requests == 85 && t.replays == 0 && near(t.cost, 41 * 0.25) && !t.unpriced && A.calls == 41,
           "the totals: requests %ld, replays %ld, cost %g", t.requests, t.replays, t.cost);
    return bad;
}

static const struct { const char *name; void (*fn)(void); int cache; } groups[] = {
    {"names", g_names, 0}, {"route", g_route, 0}, {"noserver", g_noserver, 0}, {"keys", g_keys, 1}, {"body", g_body, 1},
    {"reasons", g_reasons, 0}, {"retries", g_retries, 0}, {"usage", g_usage, 0}, {"carry", g_carry, 0}, {"replay", g_replay, 1},
    {"stream", g_stream, 0}, {"threads", g_threads, 0}, {"threads-cache", g_threads, 1}, {"ask", g_ask, 1},
};
#define NGROUPS (int)(sizeof groups / sizeof *groups)

int main(int argc, char **argv) {
    test_init_keep(&argc, argv, "[GROUP...] | mix first|replay",
                   "ai_backend, ai_last and ai_total, with backends and local models in process.\n"
                   "Groups: names route noserver keys body reasons retries usage carry replay stream\n"
                   "threads threads-cache ask (default: all). mix needs the mock at TLD_AI_HOST (run.sh backend).\n"
                   "Example: ai-backend usage carry");
    if (argc == 3 && !strcmp(argv[1], "mix")) return mode_mix(!strcmp(argv[2], "replay"));
    int fail = 0;
    for (int i = 1; i < argc; i++) {
        int k = 0;
        while (k < NGROUPS && strcmp(groups[k].name, argv[i])) k++;
        if (k == NGROUPS) return fprintf(stderr, "backend: no group %s\n", argv[i]), 2;
    }
    for (int k = 0; k < NGROUPS; k++) {
        int want = argc < 2, st = 0;
        for (int i = 1; i < argc; i++) want |= !strcmp(groups[k].name, argv[i]);
        if (!want) continue;
        printf("%s:\n", groups[k].name);
        fflush(stdout);
        pid_t p = fork();
        if (p == 0) {
            const char *tmp = getenv("TMPDIR");
            char db[512];
            snprintf(db, sizeof db, "%s/tld-backend.XXXXXX", tmp && *tmp ? tmp : "/tmp");
            int fd = mkstemp(db);
            if (fd < 0) _exit(9);
            close(fd);
            setenv("TLD_AI_DB", groups[k].cache ? db : "off", 1);
            setenv("TLD_AI_HOST", "http://127.0.0.1:9", 1); /* nothing here asks a server */
            const char *const other[] = {"LLM", "DECIDER", "EMBEDDER", "NUM_CTX", "TIMEOUT", "FRESH"};
            for (int i = 0; i < 6; i++) {
                char v[32];
                snprintf(v, sizeof v, "TLD_AI_%s", other[i]);
                unsetenv(v);
            }
            alarm(240);
            groups[k].fn();
            unlink(db);
            forget(&A);
            forget(&B);
            exit(bad);
        }
        if (p < 0 || waitpid(p, &st, 0) != p || st != 0) {
            printf("BAD   group %s failed (status %d)\n", groups[k].name, st);
            fail = 1;
        }
    }
    return fail;
}
