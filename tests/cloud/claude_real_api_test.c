/* tests/cloud/claude_real_api_test.c [by hand, costs money] - does tld_cloud.h work with the real Claude API?
 *
 * The other tests ask a mock that was written from the provider's documentation: what was misread
 * there is wrong in both. This asks the real one, a few cents' worth, so ctest never does:
 * it only runs this program against the mock, to see that the program itself works.
 *
 *   export TLD_AI_KEY_CMD='security find-generic-password -s "$TLD_AI_KEY_FOR" -w'   # see tld_cloud.h
 *   build/tests/claude-real-api-test                     # Haiku 5.5, then Opus 5.6: about 20 requests
 *   build/tests/claude-real-api-test claude-sonnet-5-6   # other models
 *   build/tests/claude-real-api-test -b live.batch            # two requests in a batch: sends them and ends
 *   build/tests/claude-real-api-test -b live.batch            # the same, later: fetches and checks the answers
 *
 * For each model: text in pieces; a struct with lists; a conversation of two questions that needs
 * tools, one after the other, where the model's thinking has to go back unchanged and the prompt is
 * read from the provider's cache; several tool calls in one reply, one of which fails; the cost, worked
 * out here a second time; a model that does not exist.
 * For a batch: answers fetched by another process, half the price, a replay that sends nothing.
 * FILE.cache, next to the batch file, is its TLD_AI_DB. The user's own TLD_AI_DB is not touched.
 *
 * Each check is "ok", "FAIL", or "open": the model did not do what was to be tested (it did not
 * think, say), which says nothing about the library: run it again. A model can also give a wrong
 * answer; the line shows what it said.
 * -u URL: a mock on this machine in place of the provider; what the answers say is then not checked.
 * Exit codes: 0 all ok, 1 a failure, 2 usage, 3 something open, or a batch that is not done. */
#define TLD_IMPLEMENTATION
#define TLD_CLOUD_IMPLEMENTATION
#include "tld_cloud.h"
#include <getopt.h>

static int n_fail, n_open, mock;

static int ok(int good, const char *what, const char *detail) {
    printf("%s  %s%s%s\n", good ? "ok  " : "FAIL", what, detail && *detail ? ": " : "", detail ? detail : "");
    fflush(stdout);
    n_fail += !good;
    return good;
}
static void open_end(const char *what) {
    printf("open  %s\n", what);
    n_open++;
}
/* what an answer says, which a mock cannot know */
static void says(int good, const char *what, const char *detail) {
    if (!mock) ok(good, what, detail);
}

/* ---- the cost, from prices of this file's own (dollars per million tokens, 2027-01-02) ---- */

static const struct { const char *model; double in, out, read, write; } PRICE[] = {
    {"anthropic/claude-haiku-5-5", 0.10, 0.50, 0.01, 0.125}, /* prompts up to 100,000 tokens */
    {"anthropic/claude-sonnet-5-6", 2, 10, 0.10, 2.5},
    {"anthropic/claude-opus-5-6", 4, 20, 0.20, 5},
};

static void cost(const char *what, double factor) {
    const ai_info *l = ai_last();
    char d[200];
    for (size_t i = 0; i < sizeof PRICE / sizeof PRICE[0]; i++)
        if (!strcmp(PRICE[i].model, l->model)) {
            long plain = l->prompt_tokens - l->cache_read_tokens - l->cache_write_tokens;
            double c = factor * 1e-6 * ((double)plain * PRICE[i].in + (double)l->cache_read_tokens * PRICE[i].read +
                                        (double)l->cache_write_tokens * PRICE[i].write + (double)l->output_tokens * PRICE[i].out);
            snprintf(d, sizeof d, "$%.6f; %ld tokens in (%ld stored, %ld read from the cache), %ld out", l->cost.v,
                     l->prompt_tokens, l->cache_write_tokens, l->cache_read_tokens, l->output_tokens);
            ok(l->cost.set && l->prompt_tokens > 0 && l->output_tokens > 0 && plain >= 0 && fabs(l->cost.v - c) < 1e-9, what, d);
            return;
        }
    open_end("the cost: this program has no price for the model");
}

/* ---- text and structs --------------------------------------------------------------------- */

typedef struct { tld_strbuf *all; int pieces; } heard;
static int hear(void *arg, const char *piece) {
    heard *h = arg;
    h->pieces++;
    return tld_strbuf_append(h->all, piece) != TLD_OK;
}

static void test_text(const char *model) {
    heard h = {0};
    char d[100];
    if (tld_strbuf_alloc(&h.all, 256) != TLD_OK) return;
    const char *s = ai_text_with(AI_OPTS(.model = model, .num_predict = AI_I(4000), .on_text = hear, .on_text_arg = &h),
                                 "Write the numbers from one to sixty as English words, separated by spaces, and nothing else.");
    if (ok(s != NULL, "text", s ? NULL : ai_error())) {
        snprintf(d, sizeof d, "%d pieces", h.pieces);
        ok(!strcmp(s, TLD_STR(h.all)), "the pieces are the reply", d);
        if (h.pieces < 2) open_end("text in pieces: it came as one");
        says(strstr(s, "fifty") != NULL, "it says what was asked for", s);
        cost("cost of the text", 1);
    }
    tld_strbuf_free(h.all);
}

#define PERSON(X)                             \
    X(str,      name, "The first name", 0, 0, 40) \
    X(opt(int), age,  "The age in years, left out when the text does not give it")
AI_STRUCT(person, PERSON)
#define TRIP(X)                                                  \
    X(str,          place,  "Where they went", 0, 0, 60)         \
    X(list(person), people, "Everyone who went", 1, 10)          \
    X(strs,         things, "What they saw, one thing per entry", 1, 8, 60) \
    X(num,          km,     "The distance in km")                \
    X(bool,         rain,   "Did it rain?")
AI_STRUCT(trip, TRIP)

static const ai_opts *plain(const char *model) { /* library memory, until ai_reset() */
    static ai_opts o;
    o = (ai_opts){.model = model, .num_predict = AI_I(8000)};
    return &o;
}
#define TRIP_ASK "Read this note: %s"
#define TRIP_NOTE "Ada, who is 36, walked 12.5 km to Cape Naturaliste with Ben. They saw two whales and a lighthouse. It stayed dry."

static void trip_says(const struct trip *t) {
    char d[300];
    snprintf(d, sizeof d, "%s, %d people, %d things, %g km, rain %d", t->place, t->people.n, t->things.n, t->km, t->rain);
    says(strstr(t->place, "Naturaliste") && t->people.n == 2 && t->km == 12.5 && !t->rain, "its members", d);
    if (t->people.n == 2)
        says(t->people.v[0].age.set && t->people.v[0].age.v == 36 && !t->people.v[1].age.set, "an optional member, given and left out", NULL);
}

static void test_struct(const char *model) {
    struct trip t;
    long before = ai_total().requests;
    int rc = ai_fill_with(plain(model), &t, trip, TRIP_ASK, TRIP_NOTE);
    char d[100];
    snprintf(d, sizeof d, "%ld request(s)", ai_total().requests - before);
    if (!ok(rc == TLD_OK, "a struct with lists", rc == TLD_OK ? d : ai_error())) return;
    trip_says(&t);
    cost("cost of the struct", 1);
}

/* ---- a conversation ------------------------------------------------------------------------ */

#define FIND(X) X(str, name, "The name of the product")
AI_STRUCT(find, FIND)
#define STOCK(X) X(int, number, "The product number, from the tool find")
AI_STRUCT(stock, STOCK)

/* Thinking blocks with their signatures in the messages of c: what has to go back as it came. */
static int thoughts(const ai_chat *c) {
    int n = 0;
    for (int i = 0; c->msgs && i < c->msgs->n; i++) {
        const tld_json_arr *a = ai__cj_arr(ai__cj_obj(c->msgs->v[i]->value.obj, "carry"), "data");
        for (int k = 0; a && k < a->n; k++) {
            const char *type = a->v[k]->type == TLD_JSON_OBJ ? ai__cj_str(a->v[k]->value.obj, "type") : NULL;
            n += type && (!strcmp(type, "thinking") || !strcmp(type, "redacted_thinking"));
        }
    }
    return n;
}

static int answer_call(ai_chat *c, int i) {
    ai_call k = ai_chat_call(c, i);
    struct find f;
    struct stock s;
    if (k.name && !strcmp(k.name, "find") && ai_chat_args(c, i, &f, find) == TLD_OK) {
        if (strstr(f.name, "hinge")) return ai_chat_result(c, i, "product number 4471");
        if (strstr(f.name, "hook")) return ai_chat_result(c, i, "product number 5082");
        return ai_chat_result(c, i, "error: no such product");
    }
    if (k.name && !strcmp(k.name, "stock") && ai_chat_args(c, i, &s, stock) == TLD_OK) {
        if (s.number == 4471) return ai_chat_result(c, i, "37 crates");
        if (s.number == 5082) return ai_chat_result(c, i, "18 crates");
        return ai_chat_result(c, i, "error: no such number");
    }
    return ai_chat_result(c, i, "error: %s", ai_error());
}

/* What happened in a conversation. */
typedef struct {
    int sent;           /* requests whose history held thinking */
    int most;           /* the most calls in one reply */
    long nread, stored; /* tokens read from the provider's cache, and written to it */
} seen;

/* One question, with as many replies as it takes. */
static const char *ask(ai_chat *c, const char *q, seen *w) {
    if (ai_chat_user(c, "%s", q) != TLD_OK) return NULL;
    for (int turn = 0; turn < 8; turn++) {
        int held = thoughts(c);
        const char *s = ai_chat_run(c);
        if (!s) return NULL;
        w->sent += held > 0;
        w->most = TLD_MAX(w->most, ai_chat_calls(c));
        w->nread += ai_last()->cache_read_tokens;
        w->stored += ai_last()->cache_write_tokens;
        cost("  a reply", 1);
        if (ai_chat_calls(c) == 0) return s;
        for (int i = 0; i < ai_chat_calls(c); i++) {
            ai_call k = ai_chat_call(c, i);
            printf("        calls %s %s\n", k.name, k.args);
            if (answer_call(c, i) != TLD_OK) return NULL;
        }
    }
    return NULL;
}

static void test_chat(const char *model) {
    /* long enough for the provider's cache, and new in each run, so that it is stored first */
    tld_strbuf *sys = NULL;
    if (tld_strbuf_alloc(&sys, 8192) != TLD_OK) return;
    char line[200];
    snprintf(line, sizeof line, "You are the assistant of warehouse %ld-%ld. Use the tools for every fact about products.\n", (long)time(NULL), (long)getpid());
    int rc = tld_strbuf_append(sys, line);
    for (int i = 1; i <= 60 && rc == TLD_OK; i++) {
        snprintf(line, sizeof line, "Rule %d: aisle %d is swept on day %d of the month and holds at most %d crates.\n", i, i, i % 28 + 1, 100 + 7 * i);
        rc = tld_strbuf_append(sys, line);
    }
    ai_chat *c = rc == TLD_OK ? ai_chat_new(AI_OPTS(.model = model, .system = TLD_STR(sys), .think = "medium", .num_predict = AI_I(8000))) : NULL;
    tld_strbuf_free(sys);
    if (!c || ai_chat_tool(c, "find", "The number of a product, by its name", find) != TLD_OK ||
        ai_chat_tool(c, "stock", "How many crates of a product there are, by its number", stock) != TLD_OK) {
        ok(0, "a conversation", ai_error());
        ai_chat_free(c);
        return;
    }
    seen w = {0};
    const char *s = ask(c, "How many crates of cobalt hinges are there? A van takes 5 crates, and one van has left with 4 of them. "
                           "How many more vans do the rest need? Think it through, then answer in one sentence.", &w);
    if (ok(s != NULL, "a conversation with tools", s ? s : ai_error())) {
        says(strstr(s, "7") || strstr(s, "seven"), "the answer is 7 vans", NULL);
        s = ask(c, "And for brass hooks, when no van has left yet?", &w);
        if (ok(s != NULL, "a second question in it", s ? s : ai_error()))
            says(strstr(s, "4") || strstr(s, "four"), "the answer is 4 vans", NULL);
    }
    if (w.sent) ok(s != NULL, "earlier thinking went back and was accepted", NULL);
    else open_end("thinking that goes back: the model did not think");
    char d[100];
    snprintf(d, sizeof d, "%ld tokens stored, %ld read", w.stored, w.nread);
    ok(w.stored > 0 && w.nread > 0, "the provider's cache was used", d);
    ai_chat_free(c);
}

/* Several calls in one reply: their results go back together, each to its own call, and one of them
 * is an error. The form of the answer shows a result that went to the wrong call. */
static void test_calls_at_once(const char *model) {
    ai_chat *c = ai_chat_new(AI_OPTS(.model = model, .num_predict = AI_I(8000)));
    if (!c || ai_chat_tool(c, "find", "The number of a product, by its name", find) != TLD_OK) {
        ok(0, "several calls at once", ai_error());
        ai_chat_free(c);
        return;
    }
    seen w = {0};
    char q[400], d[60];
    snprintf(q, sizeof q, "Find the numbers of three products: cobalt hinges, brass hooks and velvet ropes. Make all three calls at once, "
             "in one reply, and make none of them again. Then answer in exactly this form, with none for a product that does not "
             "exist: hinges=NUMBER hooks=NUMBER ropes=NUMBER%s", mock ? " [calls 3]" : "");
    const char *s = ask(c, q, &w);
    snprintf(d, sizeof d, "%d calls in one reply", w.most);
    if (ok(s != NULL, "a conversation with several calls at once, one of them failing", s ? s : ai_error())) {
        if (w.most > 1) ok(1, "their results went back together and were accepted", d);
        else open_end("several calls at once: the model made them one by one");
        says(strstr(s, "hinges=4471") && strstr(s, "hooks=5082"), "each result went to its own call", NULL);
        says(strstr(s, "ropes=none") != NULL, "the model was told of the failed call", NULL);
    }
    ai_chat_free(c);
}

static void test_model(const char *name) {
    printf("\n%s\n", name);
    const char *model = ai_fmt("anthropic/%s", name);
    if (!model) return;
    test_text(model);
    if (ai_status() == AI_EAUTH) return; /* each further request would fail in the same way */
    test_struct(model);
    test_chat(model);
    test_calls_at_once(model);
}

/* ---- a batch --------------------------------------------------------------------------------- */

static int test_batch(const char *path) {
    int again = tld_path_exists(path);
    const ai_opts *o = plain("anthropic/claude-haiku-5-5");
    ai_batch *b = ai_batch_open(path);
    if (!b) return ok(0, "open the batch file", ai_error()), 1;
    int id = ai_batch_text(b, o, "Name the capital of Australia, in one word.");
    int idt = ai_batch_fill(b, o, trip, TRIP_ASK, TRIP_NOTE);
    ai_batch_counts n = {0};
    int rc = 1;
    if (!ok(id >= 0 && idt >= 0, "two requests for the batch", id >= 0 && idt >= 0 ? NULL : ai_error())) goto done;
    if (ai_batch_submit(b) != TLD_OK) {
        ok(0, "send the batch", ai_error());
        goto done;
    }
    if (!again) {
        ok(1, "the batch is sent", NULL);
        printf("\nRun the same command again later: most batches are done within an hour, all within 24.\n");
        rc = 3;
        goto done;
    }
    if (!ok(ai_batch_collect(b, &n) == TLD_OK, "ask for the answers", ai_status() == AI_OK ? NULL : ai_error())) goto done;
    ok(n.total == 2, "no request was added when it ran again", NULL);
    if (n.queued + n.sent + n.unknown) {
        printf("\nNot done yet: %d of %d. Run the same command again later.\n", n.done + n.failed, n.total);
        rc = n_fail ? 1 : 3;
        goto done;
    }
    const char *s = ai_batch_get(b, id);
    if (ok(s != NULL, "a text from the batch", s ? s : ai_error())) {
        says(strstr(s, "Canberra") != NULL, "the answer is Canberra", NULL);
        cost("it costs half", 0.5);
    }
    struct trip t;
    if (ok(ai_batch_get_fill(b, idt, &t, trip) == TLD_OK, "a struct from the batch", ai_status() == AI_OK ? NULL : ai_error())) {
        trip_says(&t);
        cost("it costs half", 0.5);
    }
    long before = ai_total().requests;
    s = ai_text_with(o, "Name the capital of Australia, in one word.");
    ok(s && ai_last()->from_cache && ai_last()->cost.set && ai_last()->cost.v == 0 && ai_total().requests == before,
       "the ordinary call replays it, and nothing is sent", s ? NULL : ai_error());
    printf("\ncost of the batch: $%.6f\n", n.cost.v);
    rc = n_fail ? 1 : n_open ? 3 : 0;
done:
    ai_batch_close(b);
    return rc;
}

int main(int argc, char **argv) {
    static const char usage[] = "usage: claude-real-api-test [-u URL] [MODEL...]\n       claude-real-api-test [-u URL] -b BATCH_FILE\n";
    const char *batch = NULL;
    ai_cloud_config config = {0};
    int c;
    while ((c = getopt(argc, argv, "b:u:h")) != -1) {
        if (c == 'b') batch = optarg;
        else if (c == 'u') config.base_url = optarg, mock = 1;
        else return fputs(usage, c == 'h' ? stdout : stderr), c == 'h' ? 0 : 2;
    }
    if (batch && optind < argc) return fputs(usage, stderr), 2;
    char db[1024] = "off"; /* never the user's own cache: a replay would test nothing */
    if (batch && snprintf(db, sizeof db, "%s.cache", batch) >= (int)sizeof db) return fputs(usage, stderr), 2;
    if (setenv("TLD_AI_DB", db, 1) || unsetenv("TLD_AI_FRESH")) return 1;
    if (ai_cloud_use("anthropic", &config) != TLD_OK) return ok(0, "ai_cloud_use", ai_error()), 1;
    if (batch) return test_batch(batch);

    if (optind == argc) {
        test_model("claude-haiku-5-5");
        if (ai_status() != AI_EAUTH) test_model("claude-opus-5-6");
    }
    for (int i = optind; i < argc; i++) test_model(argv[i]);
    if (ai_status() != AI_EAUTH) {
        printf("\na model that does not exist\n");
        ok(!ai_text_with(AI_OPTS(.model = "anthropic/claude-none-0"), "Hi") && ai_status() == AI_ENOMODEL, "it is AI_ENOMODEL", ai_error());
    }
    ai_totals t = ai_total();
    printf("\n%d failed, %d open; %ld requests, $%.4f%s\n", n_fail, n_open, t.requests, t.cost, t.unpriced ? " and what has no known price" : "");
    return n_fail ? 1 : n_open ? 3 : 0;
}
