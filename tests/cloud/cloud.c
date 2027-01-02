/* tests/cloud/cloud.c [GROUP...] - tld_cloud.h: requests, replies and streams of the Anthropic
 * provider, HTTP, keys, prices and batches (batch.h).
 *
 * The groups of the first list call the layers directly and need no server. The others need
 * tests/cloud/mock_anthropic.py, which checks each request as strictly as the documentation
 * says the real API does: CLOUD_MOCK is its URL, CLOUD_LOG its log (run.sh sets both).
 * Nothing here contacts a provider: the key is a fake, set by this program, and every request
 * goes to CLOUD_MOCK. Each group runs in a child process of its own, since the environment is
 * read once and the totals are of the process. */
#define TLD_IMPLEMENTATION
#include "tld_cloud.h"
#include <curl/curl.h>
#include <fcntl.h>
#include <time.h>
#include <unistd.h>
/* Die at the n-th third of a write to the batch file: before it, after half of it, after all of it; or at the
 * n-th half of a request: before it, after its reply. Or let writes fail from the n-th on. */
static int kill_writes, kill_requests, fail_writes;
static ssize_t half_write(int fd, const void *p, size_t n) {
    if (kill_writes && (kill_writes -= 3) <= 0) {
        if (kill_writes > -2 && write(fd, p, kill_writes ? n / 2 : n) < 0) _exit(8);
        _exit(7);
    }
    if (fail_writes && !--fail_writes) {
        fail_writes = 1;
        ssize_t part = write(fd, p, n / 2); /* as on a disk that is full */
        if (part > 0 && n > 1) return part;
        errno = ENOSPC;
        return -1;
    }
    return write(fd, p, n);
}
/* A clock that is wrong by so many seconds. */
static long clock_off;
static time_t off_time(time_t *t) {
    time_t now = time(NULL) + clock_off;
    if (t) *t = now;
    return now;
}
static atomic_int performed; /* attempts of a request */
/* CLOUD_CA: a file of certificates to trust, which the library has no setting for. */
static CURLcode perform(CURL *h) {
    const char *ca = getenv("CLOUD_CA");
    if (ca) curl_easy_setopt(h, CURLOPT_CAINFO, ca);
    atomic_fetch_add(&performed, 1);
    if (kill_requests && (kill_requests -= 2) <= 0) {
        if (!kill_requests) curl_easy_perform(h);
        _exit(7);
    }
    return curl_easy_perform(h);
}
#define curl_easy_perform(h) perform(h)
#define write(fd, p, n) half_write(fd, p, n)
#define time(t) off_time(t)
#define TLD_CLOUD_IMPLEMENTATION
#include "tld_cloud.h"
#undef curl_easy_perform
#undef write
#undef time
#include "test.h"
#include "../ai/status_name.h"
#include <sys/stat.h>

#define KEY "sk-test-THIS-IS-NOT-A-KEY-0123456789"

#define FIX(X) X(str, title, "One-line summary", 0, 0, 80) X(num, risk, "Risk 0 to 1")
AI_STRUCT(fix, FIX)
#define ISSUE(X) X(str, title, "One-line summary", 0, 0, 120) X(opt(int), line, "Line number")
AI_STRUCT(issue, ISSUE)
#define NOTES(X) X(strs, facts, "One fact per entry", 1, 10, 200) X(list(issue), issues, "Problems", 2, 5) X(opt(bool), ok, "Fine?")
AI_STRUCT(notes, NOTES)
#define WEATHER(X) X(str, city, "The city name") X(opt(int), n, "How many days") X(opt(num), x, "A factor") X(opt(str), note, "A note")
AI_STRUCT(weather, WEATHER)
#define CLOCK(X) X(opt(str), zone, "The time zone")
AI_STRUCT(clock_args, CLOCK)
#define TEAM(X) X(bug, "A software defect") X(billing, "Payments and refunds")
AI_CHOICE(team, "Which team should handle this ticket?", TEAM)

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
#define expect(cond, ...) expect(!!(cond), __VA_ARGS__)
static int eq(const char *a, const char *b) { return a == b || (a && b && !strcmp(a, b)); }
static int has(const char *s, const char *want) { return s && strstr(s, want) != NULL; }
static int near(double a, double b) { return fabs(a - b) < 1e-9 * (1 + fabs(b)); }
static int failed(const void *r, int status, const char *want) { return !r && ai_status() == status && has(ai_error(), want); }

static char *text_of(const tld_json_obj *o) { /* compact JSON; the caller frees it */
    tld_strbuf *b = NULL;
    if (tld_strbuf_alloc(&b, 256) != TLD_OK || (o && tld_json_dump((tld_json_obj *)o, b, TLD_JSON_COMPACT) != TLD_OK)) exit(9);
    char *s = strdup(TLD_STR(b));
    tld_strbuf_free(b);
    return s;
}
static tld_json_obj *parse(const char *s) {
    tld_json_obj *o = NULL;
    if (tld_json_parse(s, &o) != TLD_OK) {
        printf("BAD   not JSON: %s\n", s);
        exit(9);
    }
    return o;
}

/* ---- prices -------------------------------------------------------------------------- */

static ai_f price(const char *model, ai__used u) { return ai__price(ai__an_prices, ai__anthropic.nprices, model, &u); }

static void g_prices(void) {
    static const struct { const char *m; double in, out, read, w5, w1; } rows[] = { /* docs/en/about-claude/pricing */
        {"fable-5-2", 8, 40, .20, 10, 16}, {"mythos-5-2", 8, 40, .20, 10, 16}, {"fable-5-1", 10, 50, .25, 12.5, 20},
        {"mythos-5-1", 10, 50, .25, 12.5, 20}, {"fable-5", 10, 50, 1, 12.5, 20}, {"mythos-5", 10, 50, 1, 12.5, 20},
        {"opus-5-6", 4, 20, .20, 5, 8}, {"opus-5-5", 4, 20, .20, 5, 8}, {"opus-5", 5, 25, .5, 6.25, 10},
        {"opus-4-8", 5, 25, .5, 6.25, 10}, {"opus-4-7", 5, 25, .5, 6.25, 10}, {"opus-4-6", 5, 25, .5, 6.25, 10},
        {"opus-4-5", 5, 25, .5, 6.25, 10}, {"sonnet-5-6", 2, 10, .10, 2.5, 4}, {"sonnet-5-5", 2, 10, .10, 2.5, 4},
        {"sonnet-5", 2, 10, .20, 2.5, 4}, {"sonnet-4-6", 3, 15, .30, 3.75, 6}, {"haiku-4-5", 1, 5, .10, 1.25, 2}};
    for (size_t i = 0; i < sizeof rows / sizeof *rows; i++) {
        char m[64];
        snprintf(m, sizeof m, "anthropic/claude-%s", rows[i].m);
        int ok = near(price(m, (ai__used){.input = 1000000}).v, rows[i].in) && near(price(m, (ai__used){.output = 1000000}).v, rows[i].out) &&
                 near(price(m, (ai__used){.cache_read = 1000000}).v, rows[i].read) &&
                 near(price(m, (ai__used){.cache_write = 1000000}).v, rows[i].w5) &&
                 near(price(m, (ai__used){.cache_write_long = 1000000}).v, rows[i].w1) &&
                 near(price(m, (ai__used){.input = 1000000, .output = 1000000, .batch = 1}).v, (rows[i].in + rows[i].out) / 2);
        expect(ok, "%s: input, output, cache reads and writes, batch", m);
    }
    const char *haiku = "anthropic/claude-haiku-5-5", *opus = "anthropic/claude-opus-5-6";
    ai_f a = price(haiku, (ai__used){.input = 40000, .cache_read = 30000, .cache_write = 20000, .cache_write_long = 10000, .output = 1000});
    ai_f b = price(haiku, (ai__used){.input = 40001, .cache_read = 30000, .cache_write = 20000, .cache_write_long = 10000, .output = 1000});
    expect(near(a.v, (40000 * .10 + 30000 * .01 + 20000 * .125 + 10000 * .20 + 1000 * .50) / 1e6), "Haiku 5.5 at 100000 prompt tokens: %.9f", a.v);
    expect(near(b.v, (40001 * .50 + 30000 * .05 + 20000 * .625 + 10000 * 1.0 + 1000 * 2.50) / 1e6), "Haiku 5.5 at 100001, cached ones counted: %.9f", b.v);
    expect(near(price("anthropic/claude-opus-4-5-20251101", (ai__used){.input = 1000000}).v, 5), "a name with a date");
    expect(near(price("anthropic/claude-opus-4-5-2025-11-01", (ai__used){.input = 1000000}).v, 5), "a date in another style");
    expect(!price("anthropic/claude-opus-4-5-2025-1101", (ai__used){.input = 1}).set && !price("anthropic/claude-opus-4-5-25-11-01", (ai__used){.input = 1}).set &&
               !price("2025-11-01", (ai__used){.input = 1}).set && !price("-2025-11-01", (ai__used){.input = 1}).set, "what only looks like one");
    expect(!price("anthropic/claude-opus-4-5-2025110", (ai__used){.input = 1}).set && !price("anthropic/claude-opus-4-50", (ai__used){.input = 1}).set &&
               !price("anthropic/claude-opus", (ai__used){.input = 1}).set && !price("", (ai__used){.input = 1}).set,
           "another name has no price, which is not 0");
    expect(near(price(opus, (ai__used){.input = 1000000, .factor = 1.1}).v, 4.4), "a surcharge");
    expect(near(price(opus, (ai__used){.input = 1000000, .cost = AI_F(0.5)}).v, 0.5), "a cost the provider reports wins");
    expect(price(opus, (ai__used){0}).set && price(opus, (ai__used){0}).v == 0, "nothing used costs 0");

    ai_price mine[] = {{.model = opus, .input = 1, .batch = 0}, {.model = "anthropic/claude-new-1", .above = 10, .input = 7}};
    expect(ai_price_set(mine, 2) == TLD_OK && near(price(opus, (ai__used){.input = 1000000, .output = 5}).v, 1), "ai_price_set replaces a row");
    expect(!price(opus, (ai__used){.input = 1, .batch = 1}).set, "without a batch price the cost of a batch is unknown");
    expect(!price("anthropic/claude-new-1", (ai__used){.input = 10}).set && price("anthropic/claude-new-1", (ai__used){.input = 11}).set,
           "a row holds above .above only");
    expect(near(price("anthropic/claude-sonnet-5-6", (ai__used){.input = 1000000}).v, 2), "other models keep theirs");
    mine[0].input = 3;
    expect(ai_price_set(mine, 1) == TLD_OK && near(price(opus, (ai__used){.input = 1000000}).v, 3) && price("anthropic/claude-new-1", (ai__used){.input = 11}).set,
           "a second ai_price_set replaces the rows of its models only");
    ai_price wrong[] = {{.model = NULL}, {.model = ""}, {.model = "x", .input = -1}, {.model = "x", .output = NAN}, {.model = "x", .above = -1}};
    for (size_t i = 0; i < sizeof wrong / sizeof *wrong; i++)
        expect(ai_price_set(&wrong[i], 1) == TLD_FAIL && ai_status() == AI_EARG, "ai_price_set refuses a bad row (%zu): %s", i, ai_error());
    expect(ai_price_set(NULL, 1) == TLD_FAIL && ai_status() == AI_EARG && ai_price_set(mine, 0) == TLD_FAIL && ai_status() == AI_EARG, "ai_price_set without rows");
    expect(near(price(opus, (ai__used){.input = 1000000}).v, 3), "a refused ai_price_set changes nothing");
}

/* ---- lines and events ---------------------------------------------------------------- */

static char events[4096];
static int note_event(void *arg, const char *event, const char *data) {
    size_t n = strlen(events);
    snprintf(events + n, sizeof events - n, "<%s|%s>", event, data);
    return arg && !strcmp(data, arg) ? 1 : 0;
}
/* Feed s in pieces of n bytes, the first one of `first`, through lines and events. */
static int feed(const char *s, size_t len, size_t first, size_t n, const char *last) {
    ai__sse sse = {.fn = note_event, .arg = (void *)last};
    ai__http_req q = {.line = ai__sse_line, .arg = &sse};
    ai__http_res r = {0};
    ai__http_io io = {.q = &q, .r = &r};
    events[0] = 0;
    for (size_t at = 0, k = first; at < len && !io.end; at += k, k = n) {
        k = TLD_MIN(k, len - at);
        char *copy = malloc(k + 1); /* so that a read past the piece is found */
        memcpy(copy, s + at, k);
        ai__http_feed(&io, copy, k);
        free(copy);
    }
    tld_strbuf_free(io.part);
    ai__sse_free(&sse);
    return io.end;
}
static void g_sse(void) {
    static const struct { const char *in, *out; } c[] = {
        {"event: a\ndata: 1\n\n", "<a|1>"},
        {"event: a\r\ndata: 1\r\n\r\nevent:b\r\ndata:2\r\n\r\n", "<a|1><b|2>"},
        {": comment\n\nevent: a\n: another\ndata: x\n\n", "<a|x>"},
        {"data: one\ndata: two\ndata:\ndata:  three\n\n", "<|one\ntwo\n\n three>"},
        {"event: none\n\ndata: 1\n\n", "<|1>"},
        {"id: 7\nretry: 10\nnonsense\ndata: {\"a\":\"b: c\"}\n\n", "<|{\"a\":\"b: c\"}>"},
        {"data\n\n", "<|>"},
        {"\xef\xbb\xbf" "data: 1\n\n", "<|1>"},
        {"data: caf\xc3\xa9 \xf0\x9f\x98\x80\n\n", "<|caf\xc3\xa9 \xf0\x9f\x98\x80>"},
        {"data: 1\n\ndata: unfinished\n", "<|1>"},
        {"", ""},
    };
    for (size_t i = 0; i < sizeof c / sizeof *c; i++) {
        size_t n = strlen(c[i].in);
        int ok = 1;
        for (size_t first = 1; first <= n + 1; first++)
            for (size_t step = 1; step <= n + 1; step += 1 + n / 4) ok &= feed(c[i].in, n, first, step, NULL) == 0 && eq(events, c[i].out);
        feed(c[i].in, n, n, n, NULL);
        expect(ok, "events %zu, cut at every byte", i);
        if (!ok) printf("      got  %s\n      want %s\n", events, c[i].out);
    }
    expect(feed("data: 1\n\ndata: end\n\ndata: 2\n\n", 29, 3, 3, "end") == 1 && eq(events, "<|1><|end>"), "nothing is read after the last event");
}

static void g_urls(void) {
    static const char *const yes[] = {"http://127.0.0.1", "http://127.0.0.1:8080", "https://127.0.0.1:1", "http://127.255.0.3:65535/v1/x", "http://[::1]:80", "https://[::1]/a"};
    static const char *const no[] = {"", "127.0.0.1", "http://localhost", "http://localhost:80", "http://127.0.0.1.evil.com", "http://127.0.0.1@evil.com",
                                     "http://127.0.0.1:80@evil.com/", "http://evil.com/127.0.0.1", "http://127.1", "http://127.0.0.256", "http://0127.0.0.1", "http://128.0.0.1",
                                     "ftp://127.0.0.1", "http://[::1", "http://[::2]", "http://[::1].evil.com", "http://127.0.0.1:", "http://127.0.0.1:123456", "HTTP://127.0.0.1",
                                     "http:// 127.0.0.1", "http://127.0.0.1\\@evil.com", "http://127.0.0.1?x", "http://127.0.0.1#x", "https://api.anthropic.com"};
    for (size_t i = 0; i < sizeof yes / sizeof *yes; i++) expect(ai__loopback(yes[i]), "on this machine: %s", yes[i]);
    for (size_t i = 0; i < sizeof no / sizeof *no; i++) {
        expect(!ai__loopback(no[i]) && ai_cloud_use("anthropic", &(ai_cloud_config){.base_url = no[i]}) == TLD_FAIL && ai_status() == AI_EARG,
               "not a base_url: \"%s\"", no[i]);
    }
    expect(ai_cloud_use("anthropic", &(ai_cloud_config){.base_url = "http://127.0.0.1:80/v1"}) == TLD_FAIL, "nor one with a path");
    expect(ai_cloud_use("openai", NULL) == TLD_FAIL && ai_status() == AI_EARG && ai_cloud_use(NULL, NULL) == TLD_FAIL && ai_status() == AI_EARG, "a provider that is not there");
    /* the HTTP layer holds to it whatever it is given; .invalid never resolves */
    ai__http_res r;
    ai__secret key = {(char *)KEY, strlen(KEY)};
    ai__http_once(&(ai__http_req){.method = "POST", .url = "http://tld.invalid/", .body = "{}", .nbody = 2, .auth_header = "x-api-key", .auth_prefix = "",
                                  .key = &key, .deadline = ai__cloud_now() + 5}, &r);
    expect(!r.status && !r.sent && r.hopeless && has(r.why, "this machine"), "no request over http to another host: %s", r.why);
}

/* ---- the anthropic translators ------------------------------------------------------- */

/* The native request of a neutral one without its "model", or NULL with e. */
static const char *native_model = "claude-x";
static char *native(const char *neutral, ai__err *e) {
    tld_json_obj *in = parse(neutral), *out = NULL;
    *e = (ai__err){0};
    int rc = ai__an_request(in, &(ai__ask_info){.model = native_model}, 0, &out, e);
    char *s = rc == TLD_OK ? text_of(out) : NULL;
    tld_json_obj_free(in);
    tld_json_obj_free(out);
    return s;
}
#define HI "\"messages\":[{\"role\":\"user\",\"content\":\"Hi\"}]"
#define HI_OUT "\"messages\":[{\"role\":\"user\",\"content\":[{\"type\":\"text\",\"text\":\"Hi\"}]}]"
#define HEAD "{\"model\":\"claude-x\",\"max_tokens\":16000,"

static void g_request(void) {
    static const struct { const char *what, *in, *out; } c[] = {
        {"the least", "{\"model\":\"m\"," HI ",\"stream\":false}", HEAD HI_OUT "}"},
        {"system", "{\"messages\":[{\"role\":\"system\",\"content\":\"Be brief\"},{\"role\":\"user\",\"content\":\"Hi\"}]}",
         HEAD "\"system\":[{\"type\":\"text\",\"text\":\"Be brief\"}]," HI_OUT "}"},
        {"num_predict and stop", "{" HI ",\"options\":{\"num_predict\":7,\"stop\":[\"END\"]}}",
         "{\"model\":\"claude-x\",\"max_tokens\":7," HI_OUT ",\"stop_sequences\":[\"END\"]}"},
        {"think, a level", "{" HI ",\"think\":\"xhigh\"}", HEAD HI_OUT ",\"thinking\":{\"type\":\"adaptive\",\"display\":\"summarized\"},\"output_config\":{\"effort\":\"xhigh\"}}"},
        {"think, true", "{" HI ",\"think\":true}", HEAD HI_OUT ",\"thinking\":{\"type\":\"adaptive\",\"display\":\"summarized\"}}"},
        {"think, false", "{" HI ",\"think\":false}", HEAD HI_OUT ",\"thinking\":{\"type\":\"disabled\"}}"},
        {"prompt_cache to the end", "{\"messages\":[{\"role\":\"system\",\"content\":\"S\"},{\"role\":\"user\",\"content\":\"Hi\"}],\"prompt_cache\":{\"ttl\":\"5m\",\"upto\":\"end\"}}",
         HEAD "\"system\":[{\"type\":\"text\",\"text\":\"S\",\"cache_control\":{\"type\":\"ephemeral\"}}]," HI_OUT ",\"cache_control\":{\"type\":\"ephemeral\"}}"},
        {"prompt_cache, the system prompt for an hour",
         "{\"messages\":[{\"role\":\"system\",\"content\":\"S\"},{\"role\":\"user\",\"content\":\"Hi\"}],\"prompt_cache\":{\"ttl\":\"1h\",\"upto\":\"system\"}}",
         HEAD "\"system\":[{\"type\":\"text\",\"text\":\"S\",\"cache_control\":{\"type\":\"ephemeral\",\"ttl\":\"1h\"}}]," HI_OUT "}"},
        {"a schema", "{" HI ",\"format\":{\"type\":\"object\",\"properties\":{\"maxLength\":{\"type\":\"string\",\"maxLength\":80},\"l\":{\"type\":\"array\",\"items\":{\"type\":\"object\","
         "\"properties\":{\"s\":{\"type\":\"string\",\"maxLength\":3}}},\"minItems\":2,\"maxItems\":5,\"description\":\"d\"},\"k\":{\"type\":\"array\",\"items\":{\"type\":\"integer\"},\"minItems\":1}},"
         "\"required\":[\"l\"]}}",
         HEAD HI_OUT ",\"output_config\":{\"format\":{\"type\":\"json_schema\",\"schema\":{\"type\":\"object\",\"properties\":{\"maxLength\":{\"type\":\"string\"},\"l\":{\"type\":\"array\",\"items\":"
         "{\"type\":\"object\",\"properties\":{\"s\":{\"type\":\"string\"}},\"additionalProperties\":false},\"minItems\":1,\"description\":\"d\"},\"k\":{\"type\":\"array\",\"items\":{\"type\":\"integer\"},"
         "\"minItems\":1}},\"required\":[\"l\"],\"additionalProperties\":false}}}}"},
        {"a tool, its schema unchanged", "{" HI ",\"tools\":[{\"type\":\"function\",\"function\":{\"name\":\"t\",\"description\":\"d\",\"parameters\":{\"type\":\"object\",\"properties\":{\"a\":{\"type\":"
         "\"string\",\"maxLength\":9}}}}}]}",
         HEAD HI_OUT ",\"tools\":[{\"name\":\"t\",\"description\":\"d\",\"input_schema\":{\"type\":\"object\",\"properties\":{\"a\":{\"type\":\"string\",\"maxLength\":9}}}}]}"},
        {"images before the text", "{\"messages\":[{\"role\":\"user\",\"content\":\"What?\",\"images\":[\"iVBORw0KGgoAAAA=\",\"/9j/4AAQ\",\"R0lGODlh\",\"UklGRgAAAABXRUJQVlA4\"]}]}",
         HEAD "\"messages\":[{\"role\":\"user\",\"content\":[{\"type\":\"image\",\"source\":{\"type\":\"base64\",\"media_type\":\"image/png\",\"data\":\"iVBORw0KGgoAAAA=\"}},"
         "{\"type\":\"image\",\"source\":{\"type\":\"base64\",\"media_type\":\"image/jpeg\",\"data\":\"/9j/4AAQ\"}},{\"type\":\"image\",\"source\":{\"type\":\"base64\",\"media_type\":\"image/gif\","
         "\"data\":\"R0lGODlh\"}},{\"type\":\"image\",\"source\":{\"type\":\"base64\",\"media_type\":\"image/webp\",\"data\":\"UklGRgAAAABXRUJQVlA4\"}},{\"type\":\"text\",\"text\":\"What?\"}]}]}"},
        {"calls without a carry get ids, results are one message",
         "{\"messages\":[{\"role\":\"user\",\"content\":\"Hi\"},{\"role\":\"assistant\",\"content\":\"\",\"tool_calls\":[{\"function\":{\"name\":\"t\",\"arguments\":{\"a\":1}}},"
         "{\"function\":{\"name\":\"u\",\"arguments\":{}}}]},{\"role\":\"tool\",\"tool_name\":\"t\",\"content\":\"one\"},{\"role\":\"tool\",\"tool_name\":\"u\",\"content\":\"\"},{\"role\":\"user\",\"content\":\"So?\"}]}",
         HEAD "\"messages\":[{\"role\":\"user\",\"content\":[{\"type\":\"text\",\"text\":\"Hi\"}]},{\"role\":\"assistant\",\"content\":[{\"type\":\"tool_use\",\"id\":\"call_1_0\",\"name\":\"t\",\"input\":{\"a\":1}},"
         "{\"type\":\"tool_use\",\"id\":\"call_1_1\",\"name\":\"u\",\"input\":{}}]},{\"role\":\"user\",\"content\":[{\"type\":\"tool_result\",\"tool_use_id\":\"call_1_0\",\"content\":\"one\"},"
         "{\"type\":\"tool_result\",\"tool_use_id\":\"call_1_1\"}]},{\"role\":\"user\",\"content\":[{\"type\":\"text\",\"text\":\"So?\"}]}]}"},
        {"a carry goes back as it came; another provider's is not read",
         "{\"messages\":[{\"role\":\"user\",\"content\":\"Hi\"},{\"role\":\"assistant\",\"content\":\"x\",\"carry\":{\"by\":\"anthropic\",\"data\":[{\"type\":\"thinking\",\"thinking\":\"\",\"signature\":\"s\"},"
         "{\"type\":\"odd\",\"a\":{},\"b\":[],\"c\":null},{\"type\":\"tool_use\",\"id\":\"toolu_9\",\"name\":\"t\",\"input\":{}}]},\"tool_calls\":[{\"function\":{\"name\":\"t\",\"arguments\":{}}}]},"
         "{\"role\":\"tool\",\"content\":\"r\"},{\"role\":\"assistant\",\"content\":\"y\",\"carry\":{\"by\":\"other\",\"data\":[1]}},{\"role\":\"user\",\"content\":\"Go\"}]}",
         HEAD "\"messages\":[{\"role\":\"user\",\"content\":[{\"type\":\"text\",\"text\":\"Hi\"}]},{\"role\":\"assistant\",\"content\":[{\"type\":\"thinking\",\"thinking\":\"\",\"signature\":\"s\"},"
         "{\"type\":\"odd\",\"a\":{},\"b\":[],\"c\":null},{\"type\":\"tool_use\",\"id\":\"toolu_9\",\"name\":\"t\",\"input\":{}}]},{\"role\":\"user\",\"content\":[{\"type\":\"tool_result\",\"tool_use_id\":\"toolu_9\","
         "\"content\":\"r\"}]},{\"role\":\"assistant\",\"content\":[{\"type\":\"text\",\"text\":\"y\"}]},{\"role\":\"user\",\"content\":[{\"type\":\"text\",\"text\":\"Go\"}]}]}"},
        {"an empty reply is left out",
         "{\"messages\":[{\"role\":\"user\",\"content\":\"Hi\"},{\"role\":\"assistant\",\"content\":\"\",\"carry\":{\"by\":\"anthropic\",\"data\":[]}},{\"role\":\"user\",\"content\":\"Go on\"}]}",
         HEAD "\"messages\":[{\"role\":\"user\",\"content\":[{\"type\":\"text\",\"text\":\"Hi\"}]},{\"role\":\"user\",\"content\":[{\"type\":\"text\",\"text\":\"Go on\"}]}]}"},
    };
    ai__err e;
    for (size_t i = 0; i < sizeof c / sizeof *c; i++) {
        char *s = native(c[i].in, &e);
        expect(eq(s, c[i].out), "request: %s", c[i].what);
        if (!eq(s, c[i].out)) printf("      got  %s %s\n      want %s\n", s ? s : "NULL", e.msg, c[i].out);
        free(s);
    }
    native_model = "claude-opus-4-5-20251101"; /* it has the effort and no adaptive thinking */
    char *old = native("{" HI ",\"think\":\"low\"}", &e);
    expect(has(old, "\"output_config\":{\"effort\":\"low\"}") && !has(old, "\"thinking\""), "a level for Opus 4.5 is its effort alone");
    free(old);
    native_model = "claude-x";
    static const struct { const char *in, *why; } no[] = {
        {"{" HI ",\"options\":{\"temperature\":1}}", "temperature"}, {"{" HI ",\"options\":{\"top_p\":1}}", "top_p"},
        {"{" HI ",\"options\":{\"top_k\":1}}", "top_k"}, {"{" HI ",\"options\":{\"min_p\":0}}", "min_p"},
        {"{" HI ",\"options\":{\"seed\":7}}", "seed"}, {"{" HI ",\"options\":{\"num_ctx\":4096}}", "num_ctx"},
        {"{" HI ",\"options\":{\"repeat_penalty\":1.1}}", "repeat_penalty"}, {"{" HI ",\"options\":{\"num_predict\":0}}", "num_predict"},
        {"{" HI ",\"options\":{\"num_predict\":-1}}", "num_predict"}, {"{" HI ",\"options\":{\"stop\":\"x\"}}", "stop"},
        {"{" HI ",\"keep_alive\":\"5m\"}", "keep_alive"}, {"{" HI ",\"prompt_cache\":{\"ttl\":\"2h\",\"upto\":\"end\"}}", "2h"},
        {"{" HI ",\"novel\":1}", "novel"}, {"{\"messages\":[]}", "no messages"}, {"{}", "no messages"},
        {"{\"messages\":[{\"role\":\"user\",\"content\":\"\"}]}", "empty"}, {"{\"messages\":[{\"content\":\"\"}]}", "no role"},
        {"{\"messages\":[{\"role\":\"user\",\"content\":\"x\",\"images\":[\"AAAA\"]}]}", "image 1"},
        {"{\"messages\":[{\"role\":\"tool\",\"content\":\"x\"}]}", "without a call"},
        {"{\"messages\":[{\"role\":\"assistant\",\"content\":\"\",\"tool_calls\":[{\"function\":{\"name\":\"t\",\"arguments\":{}}}]}]}", "no result"},
        {"{\"messages\":[{\"role\":\"assistant\",\"content\":\"\",\"tool_calls\":[{\"function\":{\"name\":\"t\",\"arguments\":{}}}]},{\"role\":\"user\",\"content\":\"x\"}]}", "before the results"},
        {"{\"messages\":[{\"role\":\"wizard\",\"content\":\"x\"}]}", "wizard"},
        {"{\"messages\":[{\"role\":\"user\",\"content\":\"x\"},{\"role\":\"system\",\"content\":\"x\"}]}", "system prompt"},
    };
    for (size_t i = 0; i < sizeof no / sizeof *no; i++) {
        char *s = native(no[i].in, &e);
        expect(!s && e.status == AI_EARG && has(e.msg, no[i].why), "refused: %s", s ? no[i].in : e.msg);
        free(s);
    }
}

#define BLOCKS "[{\"type\":\"thinking\",\"thinking\":\"one\",\"signature\":\"s1\"},{\"type\":\"thinking\",\"thinking\":\"two\",\"signature\":\"s2\"},{\"type\":\"thinking\",\"thinking\":\"\",\"signature\":\"s3\"}," \
               "{\"type\":\"redacted_thinking\",\"data\":\"zz\"},{\"type\":\"text\",\"text\":\"Hel\"},{\"type\":\"odd\",\"x\":{}},{\"type\":\"text\",\"text\":\"lo\"}," \
               "{\"type\":\"tool_use\",\"id\":\"t1\",\"name\":\"w\",\"input\":{\"city\":\"Perth\",\"deep\":{},\"l\":[],\"z\":null,\"big\":9007199254740991}}]"

static int read_reply(const char *native_text, int format, ai__answer *a, ai__err *e) {
    tld_json_obj *o = parse(native_text);
    *a = (ai__answer){0};
    *e = (ai__err){0};
    int rc = ai__an_reply(o, &(ai__ask_info){.model = "claude-x", .has_format = format}, a, e);
    tld_json_obj_free(o);
    return rc;
}
static void g_reply(void) {
    ai__answer a;
    ai__err e;
    int rc = read_reply("{\"content\":" BLOCKS ",\"stop_reason\":\"tool_use\",\"usage\":{\"input_tokens\":1,\"output_tokens\":2,\"cache_read_input_tokens\":30,\"cache_creation_input_tokens\":500,"
                        "\"cache_creation\":{\"ephemeral_5m_input_tokens\":100,\"ephemeral_1h_input_tokens\":400},\"inference_geo\":\"us\"}}", 0, &a, &e);
    char *s = text_of(a.message);
    expect(rc == TLD_OK && eq(s, "{\"role\":\"assistant\",\"content\":\"Hello\",\"thinking\":\"one\\n\\ntwo\",\"tool_calls\":[{\"function\":{\"name\":\"w\",\"arguments\":{\"city\":\"Perth\",\"deep\":{},"
                                 "\"l\":[],\"z\":null,\"big\":9007199254740991}}}],\"carry\":{\"by\":\"anthropic\",\"data\":" BLOCKS "}}"), "a reply, its blocks carried unchanged");
    free(s);
    expect(a.has_usage && a.usage.input == 1 && a.usage.output == 2 && a.usage.cache_read == 30 && a.usage.cache_write == 100 && a.usage.cache_write_long == 400 && a.usage.factor == 1.1, "its usage");
    tld_json_obj_free(a.message);
    rc = read_reply("{\"content\":[],\"stop_reason\":\"end_turn\",\"usage\":{\"input_tokens\":1,\"output_tokens\":2,\"cache_read_input_tokens\":null,\"cache_creation_input_tokens\":9}}", 0, &a, &e);
    expect(rc == TLD_OK && a.usage.cache_write == 9 && !a.usage.cache_write_long && a.usage.factor == 1 && a.usage.cache_read == 0, "an empty reply; cache writes without a split are for 5 minutes");
    tld_json_obj_free(a.message);

#define STOPPED(reason, more) "{\"content\":[],\"stop_reason\":\"" reason "\",\"usage\":{\"input_tokens\":10,\"output_tokens\":1}" more "}"
#define PARTLY(reason, more) "{\"content\":[{\"type\":\"text\",\"text\":\"x\"}],\"stop_reason\":\"" reason "\",\"usage\":{\"input_tokens\":10,\"output_tokens\":1}" more "}"
    static const struct { const char *in; int format, status, free; const char *why; } c[] = {
        {PARTLY("max_tokens", ""), 0, AI_ELENGTH, 0, ".num_predict"}, {PARTLY("model_context_window_exceeded", ""), 0, AI_ELENGTH, 0, "context"},
        {STOPPED("refusal", ""), 0, AI_EREFUSED, 1, "declined"},
        {STOPPED("refusal", ",\"stop_details\":{\"type\":\"refusal\",\"category\":null,\"explanation\":null}"), 0, AI_EREFUSED, 1, "declined"},
        {STOPPED("refusal", ",\"stop_details\":{\"category\":\"cyber\",\"explanation\":\"No.\"}"), 0, AI_EREFUSED, 1, "(cyber): No."},
        {STOPPED("refusal", ",\"stop_details\":{\"category\":\"cryptanalysis\"}"), 0, AI_EREFUSED, 1, "(cryptanalysis)"},
        {STOPPED("refusal", ",\"stop_details\":{\"category\":\"general_harms\"}"), 0, AI_EREFUSED, 1, "(general_harms)"},
        {STOPPED("refusal", ",\"stop_details\":{\"category\":\"bio\"}"), 0, AI_EREFUSED, 0, "(bio)"},
        {STOPPED("refusal", ",\"stop_details\":{\"category\":\"reasoning_extraction\"}"), 0, AI_EREFUSED, 0, "(reasoning_extraction)"},
        {PARTLY("refusal", ",\"stop_details\":{\"category\":\"cyber\"}"), 0, AI_EREFUSED, 0, "(cyber)"},
        {STOPPED("schema_enforcement_failed", ""), 0, AI_EHTTP, 0, "schema_enforcement_failed"}, {STOPPED("schema_enforcement_failed", ""), 1, AI_OK, 0, ""},
        {STOPPED("pause_turn", ""), 0, AI_EHTTP, 0, "pause_turn"}, {"{\"content\":[],\"usage\":{\"input_tokens\":1,\"output_tokens\":1}}", 0, AI_EHTTP, 0, "no stop_reason"},
        {"{\"stop_reason\":\"end_turn\",\"usage\":{\"input_tokens\":1,\"output_tokens\":1}}", 0, AI_EHTTP, 0, "no content"},
    };
    for (size_t i = 0; i < sizeof c / sizeof *c; i++) {
        rc = read_reply(c[i].in, c[i].format, &a, &e);
        expect((rc == TLD_OK) == !c[i].status && e.status == c[i].status && has(e.msg, c[i].why) && a.has_usage && (!rc) == (a.message != NULL) && a.usage.cost.set == c[i].free,
               "stop: %s %s", status_name(e.status), e.msg);
        tld_json_obj_free(a.message);
    }
}

static int cancel_at; /* the piece that joins cancels */
static char joined[4096];
static int join(void *arg, const char *piece) {
    (void)arg;
    if (!*piece) bad = 1;
    strncat(joined, piece, sizeof joined - strlen(joined) - 1);
    return cancel_at && --cancel_at == 0;
}
struct ev { const char *event, *data; };
static int run_events(const struct ev *ev, tld_json_obj **native_out, ai__err *e) {
    int rc = 0;
    *native_out = NULL;
    *e = (ai__err){0};
    joined[0] = 0;
    for (; ev->event && !rc; ev++) rc = ai__an_event(native_out, ev->event, ev->data, join, NULL, e);
    return rc;
}
#define START {"message_start", "{\"type\":\"message_start\",\"message\":{\"content\":[],\"stop_reason\":null,\"usage\":{\"input_tokens\":5,\"output_tokens\":1}}}"}
#define BLOCK(i, b) {"content_block_start", "{\"index\":" #i ",\"content_block\":" b "}"}
#define DELTA(i, d) {"content_block_delta", "{\"index\":" #i ",\"delta\":" d "}"}
#define END {"message_stop", "{}"}
static void g_events(void) {
    static const struct ev all[] = {START, {"ping", "{}"}, BLOCK(0, "{\"type\":\"thinking\",\"thinking\":\"\",\"signature\":\"\"}"), DELTA(0, "{\"type\":\"thinking_delta\",\"thinking\":\"\"}"),
        DELTA(0, "{\"type\":\"thinking_delta\",\"thinking\":\"hm\"}"), DELTA(0, "{\"type\":\"signature_delta\",\"signature\":\"sig\"}"), {"content_block_stop", "{\"index\":0}"},
        BLOCK(1, "{\"type\":\"odd\",\"text\":\"zz\"}"), BLOCK(2, "{\"type\":\"text\",\"text\":\"\"}"), DELTA(2, "{\"type\":\"text_delta\",\"text\":\"Hel\"}"),
        DELTA(2, "{\"type\":\"text_delta\",\"text\":\"\"}"), DELTA(2, "{\"type\":\"text_delta\",\"text\":\"lo\"}"), {"novel_event", "not even JSON"},
        BLOCK(3, "{\"type\":\"tool_use\",\"id\":\"t\",\"name\":\"w\",\"input\":{}}"), DELTA(3, "{\"type\":\"input_json_delta\",\"partial_json\":\"\"}"),
        DELTA(3, "{\"type\":\"input_json_delta\",\"partial_json\":\"{\\\"a.b\\\":\"}"), DELTA(3, "{\"type\":\"input_json_delta\",\"partial_json\":\"[1,{}]}\"}"),
        BLOCK(4, "{\"type\":\"tool_use\",\"id\":\"u\",\"name\":\"w\",\"input\":{}}"), DELTA(4, "{\"type\":\"input_json_delta\",\"partial_json\":\"\"}"),
        BLOCK(5, "{\"type\":\"tool_use\",\"id\":\"v\",\"name\":\"w\",\"input\":{}}"), DELTA(5, "{\"type\":\"input_json_delta\",\"partial_json\":\"{\\\"a\"}"),
        {"message_delta", "{\"delta\":{\"stop_reason\":\"tool_use\",\"stop_sequence\":null},\"usage\":{\"output_tokens\":9,\"input_tokens\":null}}"},
        {"message_delta", "{\"delta\":{\"content\":[]},\"usage\":{\"output_tokens\":12}}"}, END, {NULL, NULL}};
    tld_json_obj *n = NULL;
    ai__err e;
    int rc = run_events(all, &n, &e);
    char *s = text_of(n);
    const char *want = "{\"content\":[{\"type\":\"thinking\",\"thinking\":\"hm\",\"signature\":\"sig\"},{\"type\":\"odd\",\"text\":\"zz\"},{\"type\":\"text\",\"text\":\"Hello\"},"
                       "{\"type\":\"tool_use\",\"id\":\"t\",\"name\":\"w\",\"input\":{\"a.b\":[1,{}]}},{\"type\":\"tool_use\",\"id\":\"u\",\"name\":\"w\",\"input\":{}},"
                       "{\"type\":\"tool_use\",\"id\":\"v\",\"name\":\"w\",\"input\":\"{\\\"a\"}],\"stop_reason\":\"tool_use\",\"usage\":{\"input_tokens\":5,\"output_tokens\":12},\"stop_sequence\":null}";
    expect(rc == 1 && eq(s, want) && eq(joined, "Hello"), "a stream is the reply it would have been");
    if (!eq(s, want)) printf("      got  %s\n      want %s\n", s, want);
    free(s);
    tld_json_obj_free(n);
    static const struct { const char *what; struct ev ev[6]; int status; const char *why; } c[] = {
        {"an error event", {START, {"error", "{\"error\":{\"type\":\"overloaded_error\",\"message\":\"Busy\"}}"}}, AI_ELIMIT, "overloaded_error: Busy"},
        {"an api_error event", {{"error", "{\"error\":{\"type\":\"api_error\",\"message\":\"Oh\"}}"}}, AI_EHTTP, "api_error"},
        {"no JSON", {START, {"message_delta", "{\"delta\""}}, AI_EHTTP, "not JSON"},
        {"U+0000", {START, BLOCK(0, "{\"type\":\"text\",\"text\":\"\"}"), DELTA(0, "{\"type\":\"text_delta\",\"text\":\"a\\u0000b\"}")}, AI_EHTTP, "not JSON"},
        {"two starts", {START, START}, AI_EHTTP, "start"}, {"no start", {BLOCK(0, "{}")}, AI_EHTTP, "starts with"},
        {"a start with content", {{"message_start", "{\"message\":{\"content\":[1]}}"}}, AI_EHTTP, "start"}, {"an empty start", {{"message_start", "{}"}}, AI_EHTTP, "start"},
        {"a block out of place", {START, BLOCK(1, "{}")}, AI_EHTTP, "out of place"}, {"a block that is none", {START, BLOCK(0, "7")}, AI_EHTTP, "out of place"},
        {"a delta without a block", {START, DELTA(0, "{\"type\":\"text_delta\",\"text\":\"x\"}")}, AI_EHTTP, "text_delta"},
        {"a delta of another type", {START, BLOCK(0, "{\"type\":\"text\",\"text\":\"\"}"), DELTA(0, "{\"type\":\"novel_delta\"}")}, AI_EHTTP, "novel_delta"},
        {"a delta without its text", {START, BLOCK(0, "{\"type\":\"text\",\"text\":\"\"}"), DELTA(0, "{\"type\":\"text_delta\",\"text\":1}")}, AI_EHTTP, "text_delta"},
    };
    test_expect_errors();
    for (size_t i = 0; i < sizeof c / sizeof *c; i++) {
        rc = run_events(c[i].ev, &n, &e);
        expect(rc == -1 && e.status == c[i].status && has(e.msg, c[i].why), "%s: %s", c[i].what, e.msg);
        tld_json_obj_free(n);
    }
    test_expect_errors_end();
}

static void g_errors(void) {
    static const struct { int http; const char *body; int st, retry; const char *why; } c[] = {
        {400, "{\"error\":{\"type\":\"invalid_request_error\",\"message\":\"Bad\"},\"request_id\":\"req_1\"}", AI_EARG, 0, "HTTP 400 invalid_request_error: Bad (request req_1)"},
        {429, "{\"error\":{\"type\":\"rate_limit_error\",\"message\":\"M\",\"details\":{\"error_code\":\"enforced_spend_limit_reached\"}}}", AI_ELIMIT, -1, "HTTP 429 rate_limit_error, enforced_spend_limit_reached: M"},
        {429, "{\"error\":{\"type\":\"rate_limit_error\",\"message\":\"M\",\"details\":null}}", AI_ELIMIT, 0, "HTTP 429 rate_limit_error: M"},
        {500, "{\"error\":{\"type\":\"timeout_error\",\"message\":\"M\"}}", AI_EHTTP, -1, "HTTP 500 timeout_error"}, {401, "", AI_EAUTH, 0, "HTTP 401: "},
        {402, "{}", AI_EAUTH, 0, "HTTP 402"}, {403, "x", AI_EAUTH, 0, "HTTP 403: x"}, {404, "{\"error\":7}", AI_ENOMODEL, 0, "HTTP 404"}, {413, "<html>", AI_EARG, 0, "HTTP 413: <html>"},
        {529, "{\"error\":{\"type\":\"overloaded_error\",\"message\":\"M\"}}", AI_ELIMIT, 0, "HTTP 529 overloaded_error: M"}, {302, "", AI_EHTTP, 0, "HTTP 302"},
        {400, "{\"error\":{\"type\":\"invalid_request_error\",\"message\":\"You have reached your specified API usage limits. You will regain access on 2027-02-01 at 00:00 UTC.\"}}", AI_ELIMIT, -1, "2027-02-01"},
        {0, "{\"error\":{\"type\":\"invalid_request_error\",\"message\":\"You have reached your specified workspace API usage limits. X\"}}", AI_ELIMIT, -1, "workspace API usage limits"},
        {400, "{\"error\":{\"type\":\"invalid_request_error\",\"message\":\"You have reached your specified end\"}}", AI_EARG, 0, "specified end"},
        {400, "{\"error\":{\"type\":\"invalid_request_error\",\"message\":\"anthropic-workspace-id header must be a valid workspace ID.\"}}", AI_EAUTH, 0, "ANTHROPIC_WORKSPACE_ID"},
        {404, "{\"error\":{\"type\":\"not_found_error\",\"message\":\"Workspace `1-2` not found.\"}}", AI_EAUTH, 0, "ANTHROPIC_WORKSPACE_ID"},
        {0, "{\"error\":{\"type\":\"rate_limit_error\",\"message\":\"M\"}}", AI_ELIMIT, 0, "rate_limit_error: M"}, {0, "", AI_EHTTP, 0, ": "}};
    for (size_t i = 0; i < sizeof c / sizeof *c; i++) {
        ai__err e = {0};
        ai__an_error(c[i].http, c[i].body, &e);
        expect(e.status == c[i].st && e.retry == c[i].retry && has(e.msg, c[i].why), "error: %s %s", status_name(e.status), e.msg);
    }
}

/* ---- keys ---------------------------------------------------------------------------- */

/* Not the key of the other groups: here it is in the text of commands, so in the list of processes, where
 * cloud-secret looks for that one, maybe at the same time. */
#define OWN_KEY "sk-test-NOR-IS-THIS-ONE-A-KEY-9876543210"

static int key_is(const char *want, const char *why) {
    ai__secret k = {0};
    ai__err e = {0};
    int rc = ai__key_get("anthropic", "ANTHROPIC_API_KEY", ai__cloud_now() + 30, &k, &e);
    int ok = want ? rc == TLD_OK && eq(k.s, want) && k.n == strlen(want) : rc == TLD_FAIL && !k.s && e.status == AI_EAUTH && has(e.msg, why) && !has(e.msg, OWN_KEY);
    if (!ok) printf("      rc %d key %s: %s\n", rc, k.s ? k.s : "NULL", e.msg);
    ai__secret_wipe(&k);
    return ok;
}
static void key_env(const char *key, const char *cmd) {
    ai_cloud_forget_keys();
    if (key) setenv("ANTHROPIC_API_KEY", key, 1);
    else unsetenv("ANTHROPIC_API_KEY");
    if (cmd) setenv("TLD_AI_KEY_CMD", cmd, 1);
    else unsetenv("TLD_AI_KEY_CMD");
}
static atomic_int key_fails;
static void key_thread(int i, void *ctx) {
    (void)i, (void)ctx;
    ai__secret k = {0};
    ai__err e = {0};
    if (ai__key_get("anthropic", "ANTHROPIC_API_KEY", ai__cloud_now() + 30, &k, &e) != TLD_OK && has(e.msg, "status 3")) atomic_fetch_add(&key_fails, 1);
}
static void g_keys(void) {
    char big[4096 + 2], cmd[600], count[300];
    const char *tmp = getenv("TMPDIR");
    snprintf(count, sizeof count, "%s/tld-cloud-key.%ld", tmp && *tmp ? tmp : "/tmp", (long)getpid());
    key_env(OWN_KEY, "echo other");
    expect(key_is(OWN_KEY, NULL), "the variable comes first");
    unsetenv("ANTHROPIC_API_KEY");
    expect(key_is(OWN_KEY, NULL), "the key is kept");
    key_env("", "echo '" OWN_KEY "'");
    expect(key_is(OWN_KEY, NULL), "an empty variable is none: the command's output, without its line end");
    key_env(NULL, "printf %s \"$TLD_AI_KEY_FOR-key\"");
    setenv("TLD_AI_KEY_FOR", "stale", 1);
    expect(key_is("anthropic-key", NULL), "the command knows whose key it is asked for");
    key_env(NULL, NULL);
    expect(key_is(NULL, "ANTHROPIC_API_KEY") && key_is(NULL, "TLD_AI_KEY_CMD"), "no key: the message names both ways");
    key_env(NULL, "echo " OWN_KEY "; echo " OWN_KEY " >&2; exit 44");
    fflush(stderr);
    int saved = dup(2), null = open("/dev/null", O_WRONLY);
    dup2(null, 2);
    expect(key_is(NULL, "exit status 44"), "a command that fails, without its output");
    key_env(NULL, "tld-no-such-command");
    expect(key_is(NULL, "exit status 127"), "a command that is not there");
    dup2(saved, 2);
    key_env(NULL, "kill -9 $$");
    expect(key_is(NULL, "signal 9"), "a command that is killed");
    key_env(NULL, "true");
    expect(key_is(NULL, "printed nothing"), "a command without output");
    key_env(NULL, "echo " OWN_KEY "; echo second line");
    expect(key_is(NULL, "TLD_AI_KEY_CMD is not a key"), "two lines are not a key");
    key_env(OWN_KEY " ", NULL);
    expect(key_is(NULL, "ANTHROPIC_API_KEY is not a key"), "nor is one with a space");
    key_env(OWN_KEY "\r\nx-other: 1", NULL);
    expect(key_is(NULL, "is not a key"), "nor one that would add a header");
    key_env(NULL, "yes " OWN_KEY);
    expect(key_is(NULL, "more than a key"), "endless output is stopped");
    key_env(NULL, "cat");
    expect(key_is(NULL, "printed nothing"), "the command gets no input");
    memset(big, 'k', sizeof big);
    big[4096] = 0;
    key_env(NULL, "head -c 4096 /dev/zero | tr '\\0' k; echo");
    expect(key_is(big, NULL), "4096 bytes are a key");

    key_env(NULL, "sleep 20; echo " OWN_KEY);
    ai__secret k = {0};
    ai__err e = {0};
    double t0 = ai__cloud_now();
    int rc = ai__key_get("anthropic", "ANTHROPIC_API_KEY", t0 + 0.5, &k, &e);
    expect(rc == TLD_FAIL && e.status == AI_EAUTH && has(e.msg, "too long") && ai__cloud_now() - t0 < 5, "a command that hangs is stopped: %s", e.msg);
    key_env(NULL, "exec >&-; sleep 20"); /* it ends its output but not itself */
    t0 = ai__cloud_now();
    rc = ai__key_get("anthropic", "ANTHROPIC_API_KEY", t0 + 0.5, &k, &e);
    expect(rc == TLD_FAIL && has(e.msg, "too long") && ai__cloud_now() - t0 < 5, "also when its output ended");

    snprintf(cmd, sizeof cmd, "echo x >>'%s'; sleep 0.5; exit 3", count);
    key_env(NULL, cmd);
    ai_parallel(8, 8, key_thread, NULL);
    struct stat st = {0};
    stat(count, &st);
    unlink(count);
    expect(key_fails == 8 && st.st_size >= 2 && st.st_size <= 4, "8 threads share one failure: %ld runs", (long)st.st_size / 2);

    key_env(OWN_KEY, NULL);
    expect(key_is(OWN_KEY, NULL), "after a failure the key is read again");
    ai__secret used = {(char *)OWN_KEY, strlen(OWN_KEY)}, other = {"other", 5};
    unsetenv("ANTHROPIC_API_KEY");
    ai__key_drop("anthropic", &other);
    expect(key_is(OWN_KEY, NULL), "a refusal of an older key keeps the newer one");
    ai__key_drop("anthropic", &used);
    expect(key_is(NULL, "no key"), "a refused key is forgotten");

    char echo[] = "a " OWN_KEY " b " OWN_KEY, none[] = "nothing";
    expect(ai__http_redact(echo, strlen(echo), &used) == 15 && eq(echo, "a [key] b [key]") && ai__http_redact(none, 7, &used) == 7 && eq(none, "nothing"), "the key is taken out of a text");
}

/* The program ends while a thread waits for the command: it does not wait for it too, nor does a child process
 * that was forked meanwhile, and neither does ai_cloud_forget_keys. */
static void *late_key(void *ctx) {
    ai__secret k = {0};
    ai__err e = {0};
    *(int *)ctx = ai__key_get("anthropic", "ANTHROPIC_API_KEY", ai__cloud_now() + 30, &k, &e) == TLD_OK && eq(k.s, OWN_KEY);
    ai__secret_wipe(&k);
    return NULL;
}
static void g_key_exit(void) {
    int st = -1, got = 0;
    pthread_t t;
    key_env(NULL, "sleep 4; echo " OWN_KEY);
    fflush(stdout);
    double t0 = ai__cloud_now();
    pid_t p = fork();
    if (!p) {
        pthread_create(&t, NULL, late_key, &got);
        ai__cloud_sleep(0.3);
        exit(0);
    }
    waitpid(p, &st, 0);
    expect(st == 0 && ai__cloud_now() - t0 < 3, "a program ends while the command runs: after %.1f s", ai__cloud_now() - t0);
    pthread_create(&t, NULL, late_key, &got);
    ai__cloud_sleep(0.3);
    t0 = ai__cloud_now();
    p = fork();
    if (!p) {
        alarm(8);
        exit(0);
    }
    st = -1;
    waitpid(p, &st, 0);
    expect(st == 0 && ai__cloud_now() - t0 < 3, "so does a child process: status %d after %.1f s", st, ai__cloud_now() - t0);
    p = fork();
    if (!p) { /* the one that reads the key is not in this process */
        alarm(8);
        setenv("ANTHROPIC_API_KEY", "mine", 1);
        _exit(key_is("mine", NULL) ? 0 : 1);
    }
    waitpid(p, &st, 0);
    expect(st == 0, "which can read a key of its own");
    t0 = ai__cloud_now();
    ai_cloud_forget_keys();
    expect(ai__cloud_now() - t0 < 1, "ai_cloud_forget_keys does not wait");
    pthread_join(t, NULL);
    key_env(NULL, NULL);
    expect(got, "the request under way gets its key");
    pthread_create(&t, NULL, late_key, &got);
    pthread_join(t, NULL);
    expect(!got, "which is not kept");
}

/* ---- against the mock ---------------------------------------------------------------- */

static const char *mock, *log_path;
static long log_at; /* where the log of this group starts */

static char *log_read(void) { /* the log since log_at; the caller frees it */
    FILE *f = fopen(log_path, "r");
    if (!f) return strdup("");
    fseek(f, 0, SEEK_END);
    long n = ftell(f) - log_at;
    char *s = calloc(1, (size_t)n + 1);
    fseek(f, log_at, SEEK_SET);
    if (fread(s, 1, (size_t)n, f) != (size_t)n) exit(9);
    fclose(f);
    return s;
}
static void log_mark(void) {
    FILE *f = fopen(log_path, "r");
    log_at = 0;
    if (!f) return;
    fseek(f, 0, SEEK_END);
    log_at = ftell(f);
    fclose(f);
}
static int log_count(const char *what) {
    char *s = log_read();
    int n = 0;
    for (char *p = s; (p = strstr(p, what)); p++) n++;
    free(s);
    return n;
}
/* The body of request i since log_at, parsed; the caller frees it. */
static tld_json_obj *log_body(int i) {
    char *s = log_read(), *line = s;
    while (i-- && line) line = strchr(line, '\n') ? strchr(line, '\n') + 1 : NULL;
    if (!line || !*line) exit(9);
    *strchr(line, '\n') = 0;
    tld_json_obj *o = parse(line), *b = NULL;
    const char *t = NULL;
    if (tld_json_get_str(o, "body", &t) != TLD_OK) exit(9);
    b = parse(t);
    tld_json_obj_free(o);
    free(s);
    return b;
}
#define REQUESTS() log_count("\"method\"")

static int setup(void) {
    setenv("ANTHROPIC_API_KEY", KEY, 1);
    log_mark();
    return ai_cloud_use("anthropic", &(ai_cloud_config){.base_url = mock}) == TLD_OK;
}
#define OPUS .model = "anthropic/claude-opus-5-6"
#define ASK(...) ai_text_with(AI_OPTS(OPUS), __VA_ARGS__)

static void g_text(void) {
    expect(setup(), "ai_cloud_use");
    const char *r = ASK("Hi [usage 100 20 30 40 50]");
    const ai_info *l = ai_last();
    expect(eq(r, "Hello from Claude.") && l->prompt_tokens == 220 && l->output_tokens == 20 && l->cache_read_tokens == 30 && l->cache_write_tokens == 90 && eq(l->host, "anthropic") &&
               eq(l->model, "anthropic/claude-opus-5-6") && !l->from_cache && l->cost.set && near(l->cost.v, (100 * 4 + 20 * 20 + 30 * .2 + 40 * 5 + 50 * 8) / 1e6),
           "text, its tokens and its cost: $%.6f", l->cost.v);
    expect(ASK("Hi [usage 1000000 0 0 0 0] [geo us]") && near(ai_last()->cost.v, 4.4), "a surcharge for where it ran");
    expect(ai_text_with(AI_OPTS(.model = "anthropic/claude-unpriced-9"), "Hi") && !ai_last()->cost.set && ai_last()->output_tokens > 0, "no price: the cost is not set");
    expect(ai_text_with(AI_OPTS(.model = "anthropic/claude-haiku-4-5-20251001"), "Hi") && ai_last()->cost.set, "a model with a date");
    ai_totals t = ai_total();
    expect(t.requests == 4 && t.unpriced == 1 && t.failed == 0 && t.cache_read_tokens == 30, "ai_total()");
    r = ai_text_with(AI_OPTS(OPUS, .system = "Be brief.", .num_predict = AI_I(50), .stop = (const char *const[]){"END", NULL}, .think = "high", .prompt_cache = "1h"), "Hi [say \303\251t\303\251 \360\237\230\200]");
    expect(eq(r, "\303\251t\303\251 \360\237\230\200") && eq(ai_last()->thinking, "Step 1: consider \"it\"."), "every option, a thinking summary");
    tld_json_obj *b = log_body(4);
    char *s = text_of(b);
    expect(eq(s, "{\"model\":\"claude-opus-5-6\",\"max_tokens\":50,\"stream\":true,\"system\":[{\"type\":\"text\",\"text\":\"Be brief.\",\"cache_control\":{\"type\":\"ephemeral\",\"ttl\":\"1h\"}}],"
                 "\"messages\":[{\"role\":\"user\",\"content\":[{\"type\":\"text\",\"text\":\"Hi [say \303\251t\303\251 \360\237\230\200]\"}]}],\"thinking\":{\"type\":\"adaptive\",\"display\":\"summarized\"},"
                 "\"output_config\":{\"effort\":\"high\"},\"stop_sequences\":[\"END\"]}"), "the request as sent");
    free(s);
    tld_json_obj_free(b);
    expect(ai_last()->cache_write_tokens > 0, "the system prompt is stored");
    expect(ai_text_with(AI_OPTS(OPUS, .system = "Be brief.", .prompt_cache = "1h"), "Another question") && ai_last()->cache_read_tokens > 0 && ai_last()->cache_write_tokens == 0,
           "and read by a call with another question");

    char png[300];
    const char *tmp = getenv("TMPDIR");
    snprintf(png, sizeof png, "%s/tld-cloud-img.%ld", tmp && *tmp ? tmp : "/tmp", (long)getpid());
    FILE *f = fopen(png, "wb");
    fwrite("\x89PNG\r\n\x1a\n\0\0\0\rIHDR", 1, 16, f);
    fclose(f);
    expect(ai_text_with(AI_OPTS(OPUS, .images = (const char *const[]){png, NULL}), "What is this?"), "an image");
    f = fopen(png, "wb");
    fwrite("plain text, no image", 1, 20, f);
    fclose(f);
    expect(failed(ai_text_with(AI_OPTS(OPUS, .images = (const char *const[]){png, NULL}), "And this?"), AI_EARG, "image 1"), "a file that is no image");
    unlink(png);

    int before = REQUESTS();
    expect(failed(ai_text_with(AI_OPTS(OPUS, .temperature = AI_F(0.2)), "Hi"), AI_EARG, "temperature"), "temperature is refused: %s", ai_error());
    expect(failed(ai_text_with(AI_OPTS(OPUS, .num_ctx = AI_I(1)), "Hi"), AI_EARG, "num_ctx"), "num_ctx too");
    expect(failed(ai_text_with(AI_OPTS(OPUS, .prompt_cache = "1d"), "Hi"), AI_EARG, "1d"), "a prompt_cache that is not there");
    expect(!ai_embed_with(AI_OPTS(OPUS), "x").x && ai_status() == AI_EARG && has(ai_error(), "TLD_AI_EMBEDDER"), "embeddings: %s", ai_error());
    expect(ai_yesno_with(AI_OPTS(OPUS), "Is it?", "x") == -1 && ai_status() == AI_EARG && has(ai_error(), "TLD_AI_DECIDER"), "decisions: %s", ai_error());
    expect(!ai_choose_with(AI_OPTS(OPUS), team, "x").ok && ai_status() == AI_EARG, "a choice");
    expect(failed(ai_text_with(AI_OPTS(.model = "anthropic/"), "Hi"), AI_ENOMODEL, "no model"), "a prefix without a model");
    expect(REQUESTS() == before, "none of these was sent");
    expect(failed(ai_text_with(AI_OPTS(.model = "anthropic/claude-nope"), "Hi"), AI_ENOMODEL, "claude-nope"), "a model that is not there: %s", ai_error());
    expect(failed(ai_text_with(AI_OPTS(OPUS, .think = "false"), "Hi"), AI_EARG, "disabled"), "what a model lacks is the provider's error: %s", ai_error());
    expect(ai_text_with(AI_OPTS(.model = "anthropic/claude-sonnet-4-6", .think = "false"), "Hi"), "and another model has it");
    expect(ai_text_with(AI_OPTS(.model = "anthropic/claude-opus-4-5", .think = "low"), "Hi") && !ai_last()->thinking, "a level for Opus 4.5");
    expect(failed(ai_text_with(AI_OPTS(OPUS, .think = "ultra"), "Hi"), AI_EARG, "effort"), "an effort that is not there");
}

static void g_struct(void) {
    expect(setup(), "ai_cloud_use");
    struct fix f;
    expect(ai_fill_with(AI_OPTS(OPUS), &f, fix, "Propose a fix") == TLD_OK && eq(f.title, "text") && f.risk == 0.5, "a struct");
    struct notes s;
    expect(ai_fill_with(AI_OPTS(OPUS), &s, notes, "Read it") == TLD_FAIL && ai_status() == AI_ESCHEMA && ai_total().requests == 4, "tld.h checks the limits that the provider does not: %s", ai_error());
    ai_total_reset();
    expect(ai_fill_with(AI_OPTS(OPUS), &f, fix, "Propose a fix [misfit 2] [usage 1000000 0 0 0 0]") == TLD_OK && ai_total().requests == 3 && near(ai_total().cost, 12) && near(ai_last()->cost.v, 4),
           "a reply that does not fit is asked for again, and each one counts: $%.2f", ai_total().cost);
    ai_total_reset();
    expect(ai_fill_with(AI_OPTS(OPUS), &f, fix, "Propose a fix [stop schema_enforcement_failed]") == TLD_FAIL && ai_status() == AI_EPARSE && ai_total().requests == 3, "a schema the provider could not enforce is tried again");
    ai_total_reset();
    expect(ai_fill_with(AI_OPTS(OPUS), &f, fix, "Propose a fix [stop refusal]") == TLD_FAIL && ai_status() == AI_EREFUSED && ai_total().requests == 1, "a refusal is not");
    expect(ai_fill_with(AI_OPTS(OPUS), &f, fix, "Propose a fix [stop max_tokens]") == TLD_FAIL && ai_status() == AI_ELENGTH && ai_total().requests == 2, "nor a reply that was cut off");
}

/* A conversation of four turns with two tools, two parallel calls each time. on: streamed. */
static void chat(const char *marks, int on, int db) {
    ai_chat *c = ai_chat_new(AI_OPTS(OPUS, .system = "Use the tools.", .think = "high", .on_text = on ? join : NULL));
    int ok = c && ai_chat_tool(c, "weather", "The weather", weather) == TLD_OK && ai_chat_tool(c, "clock", "The time", clock_args) == TLD_OK;
    ok = ok && ai_chat_user(c, "Weather and time? [calls 2] [think] [redacted] [blocks] %s", marks) == TLD_OK;
    int first = REQUESTS();
    joined[0] = 0;
    const char *r = ok ? ai_chat_run(c) : NULL;
    expect(eq(r, "Let me look.") && ai_chat_calls(c) == 4 && (!on || eq(joined, r)), "turn 1: four calls %s", marks);
    struct weather a;
    ok = ai_chat_args(c, 0, &a, weather) == TLD_OK && eq(a.city, "Perth") && a.n.v == 42 && a.x.v == 0.1 && eq(a.note.v, "caf\303\251 \"q\" \\ \360\237\230\200");
    expect(ok, "their arguments");
    for (int i = 0; i < ai_chat_calls(c); i++) ok = ok && ai_chat_result(c, i, "r%d", i) == TLD_OK;
    r = ai_chat_run(c);
    expect(ok && eq(r, "Results: r0; r1; r2; r3") && ai_chat_calls(c) == 0 && (db || ai_last()->cache_read_tokens > 0), "turn 2: the results arrived in order, the prompt was read from the cache");
    ok = ai_chat_user(c, "And tomorrow? %s", marks) == TLD_OK && ai_chat_run(c) && ai_chat_calls(c) == 2 && ai_chat_result(c, 0, "%s", "") == TLD_OK && ai_chat_result(c, 1, "late") == TLD_OK;
    r = ok ? ai_chat_run(c) : NULL;
    expect(eq(r, "Results: (none); late"), "turns 3 and 4, an empty result");
    if (db) {
        expect(REQUESTS() == first, "nothing was sent");
    } else {
        int prefix = 1;
        for (int i = first; i + 1 < REQUESTS(); i++) {
            tld_json_obj *x = log_body(i), *y = log_body(i + 1);
            tld_json_arr *m = ai__cj_arr(x, "messages"), *n = ai__cj_arr(y, "messages");
            for (int k = 0; k < m->n; k++) {
                char *s = text_of(m->v[k]->value.obj), *t = k < n->n ? text_of(n->v[k]->value.obj) : NULL;
                prefix &= eq(s, t);
                free(s);
                free(t);
            }
            tld_json_obj_free(x);
            tld_json_obj_free(y);
        }
        expect(prefix && REQUESTS() == first + 4, "each request starts with the one before");
    }
    ai_chat_free(c);
}
static void g_chat(void) {
    expect(setup(), "ai_cloud_use");
    chat("", 0, 0);
    chat("[split 1]", 1, 0);
    ai_chat *c = ai_chat_new(AI_OPTS(OPUS, .max_retries = AI_I(0)));
    ai_chat_user(c, "%s", "Hi [empty]");
    const char *r = ai_chat_run(c);
    expect(eq(r, "") && ai_chat_user(c, "%s", "Go on") == TLD_OK && eq(ai_chat_run(c), "Hello from Claude."), "an empty reply does not spoil the next turn");
    tld_json_obj *b = log_body(REQUESTS() - 1);
    expect(ai__cj_obj(b, "cache_control") != NULL, "a conversation asks for the prompt cache by itself");
    tld_json_obj_free(b);
    expect(ai_chat_user(c, "%s", "Hm [think]") == TLD_OK && ai_chat_run(c) && ai_chat_tool(c, "clock", "The time", clock_args) == TLD_OK && ai_chat_user(c, "%s", "And now?") == TLD_OK &&
               failed(ai_chat_run(c), AI_EARG, "different conversation"), "a tool added after thinking is the provider's error");
    ai_chat *d = ai_chat_new(AI_OPTS(OPUS));
    int ok = ai_chat_tool(d, "clock", "The time", clock_args) == TLD_OK;
    for (int i = 0; ok && i < ai_chat_len(c); i++) {
        ai_msg m = ai_chat_msg(c, i);
        ok = !strcmp(m.role, "user") ? ai_chat_user(d, "%s", m.text) == TLD_OK : ai_chat_assistant(d, m.calls, "%s", m.text) == TLD_OK;
    }
    expect(ok && ai_chat_run(d) && ai_chat_calls(d) == 1, "a conversation made again of its messages goes on");
    ai_chat_free(d);
    ai_chat_free(c);
    c = ai_chat_new(AI_OPTS(OPUS));
    ai_chat_tool(c, "weather", "The weather", weather);
    ai_chat_user(c, "%s", "Weather? [badjson]");
    ai_total_reset();
    expect(failed(ai_chat_run(c), AI_ESCHEMA, "not a JSON object") && ai_total().requests == 3, "arguments that are no JSON do not fit, and are asked for again: %s", ai_error());
    ai_chat_free(c);
    c = ai_chat_new(AI_OPTS(OPUS));
    ai_chat_tool(c, "weather", "The weather", weather);
    ai_chat_user(c, "%s", "Weather? [stop max_tokens]");
    expect(failed(ai_chat_run(c), AI_ELENGTH, "num_predict") && ai_chat_calls(c) == 0, "no tool runs on a reply that was cut off");
    ai_chat_free(c);
}

static void g_stream(void) {
    expect(setup(), "ai_cloud_use");
    static const char *const how[] = {"", "[split 1]", "[split 2]", "[split 3]", "[split 5]", "[split 1000]", "[crlf]", "[crlf] [split 1]", "[pings]", "[pings] [crlf] [split 7]", "[think] [redacted] [blocks] [split 11]"};
    for (size_t i = 0; i < sizeof how / sizeof *how; i++) {
        joined[0] = 0;
        const char *r = ai_text_with(AI_OPTS(OPUS, .on_text = join), "Hi [say One, \303\251\360\237\230\200 two. Three] %s", how[i]);
        expect(eq(r, "One, \303\251\360\237\230\200 two. Three") && eq(joined, r), "streamed %s", how[i]);
    }
    double t0 = ai__cloud_now();
    expect(ASK("Hi [linger]") && ai__cloud_now() - t0 < 6, "a server that does not end the stream is not waited for");
    joined[0] = 0;
    cancel_at = 2;
    ai_total_reset();
    expect(failed(ai_text_with(AI_OPTS(OPUS, .on_text = join), "Hi [words 500] [usage 77 9 0 0 0]"), AI_ECANCEL, "") && strlen(joined) == 14, "cancelled");
    ai_totals t = ai_total();
    expect(t.requests == 1 && t.failed == 1 && t.prompt_tokens == 77 && t.unpriced == 1 && t.cost == 0, "what it used so far counts, its cost is not known");
    expect(ASK("Hi"), "and the next request works");
    ai_total_reset();
    joined[0] = 0;
    expect(failed(ai_text_with(AI_OPTS(OPUS, .on_text = join), "Hi [error overloaded_error]"), AI_ELIMIT, "Overloaded") && eq(joined, "Hello from Claude.") && ai_total().requests == 1, "an error after the text: %s", ai_error());
    expect(failed(ASK("Hi [error-early overloaded_error]"), AI_ELIMIT, "Overloaded"), "an error before it");
    expect(failed(ASK("Hi [error api_error]"), AI_EHTTP, "api_error"), "another one");
    expect(failed(ASK("Hi [nostop]"), AI_EHTTP, "ended before"), "no last event: %s", ai_error());
    expect(failed(ASK("Hi [delta]"), AI_EHTTP, "novel_delta"), "a piece of an unknown kind");
    int before = REQUESTS(), ok = 1;
    for (int n = 1; n < 1200; n += 97) ok &= failed(ASK("Hi [cut %d]", n), AI_EHTTP, "may be charged");
    expect(ok && REQUESTS() == before + 13, "a connection that breaks anywhere in the stream: no retry: %s", ai_error());
}

static void g_http(void) {
    setenv("TLD_AI_TIMEOUT", "6", 1);
    expect(setup(), "ai_cloud_use");
    static const struct { const char *marks; int status, requests; const char *why; } c[] = {
        {"[fail 429 1] [retry-after 0]", 0, 2, ""}, {"[fail 529 2] [retry-after 0]", 0, 3, ""}, {"[fail 500 1] [retry-after 0]", 0, 2, ""},
        {"[fail 502 1] [retry-after 0]", 0, 2, ""}, {"[fail 503 1] [retry-after 0]", 0, 2, ""}, {"[fail 429] [retry-after 0]", AI_ELIMIT, 3, "HTTP 429"},
        {"[fail 429] [retry-after 60]", AI_ELIMIT, 1, "try again after 60 s"}, {"[fail 529 1]", 0, 2, ""},
        {"[fail 429] [retry-after 0] [code enforced_spend_limit_reached]", AI_ELIMIT, 1, "enforced_spend_limit_reached"},
        {"[fail 500] [retry-after 0] [should-retry false]", AI_EHTTP, 1, "HTTP 500"}, {"[fail 409 1] [retry-after 0] [should-retry true]", 0, 2, ""},
        {"[fail 504] [retry-after 0] [should-retry true]", AI_EHTTP, 1, "timeout_error"}, {"[fail 408] [retry-after 0] [should-retry true]", AI_EHTTP, 1, "HTTP 408"},
        {"[fail 500] [retry-after 0] [type timeout_error]", AI_EHTTP, 1, "timeout_error"},
        {"[fail 400] [retry-after 0]", AI_EARG, 1, "HTTP 400"}, {"[fail 403]", AI_EAUTH, 1, "permission_error"}, {"[fail 402]", AI_EAUTH, 1, "billing_error"},
        {"[fail 413]", AI_EARG, 1, "request_too_large"}, {"[redirect]", AI_EHTTP, 1, "HTTP 302"}, {"[html]", AI_EHTTP, 3, "Bad gateway"},
        {"[spent]", AI_ELIMIT, 1, "regain access on 2027-02-01"}, {"[spent workspace]", AI_ELIMIT, 1, "workspace API usage limits"},
        {"[fail 400] [retry-after soon]", AI_EARG, 1, "HTTP 400"},
    };
    for (size_t i = 0; i < sizeof c / sizeof *c; i++) {
        ai_total_reset();
        int before = REQUESTS();
        const char *r = ASK("Hi %s", c[i].marks);
        int n = REQUESTS() - before;
        expect(ai_status() == c[i].status && (r != NULL) == !c[i].status && n == c[i].requests && has(ai_error(), c[i].why) && ai_total().requests == 1,
               "%s: %d request(s), %s %s", c[i].marks, n, status_name(ai_status()), ai_error());
    }
    expect(log_count("/elsewhere") == 0, "the redirect was not followed");
    ai_totals t = ai_total();
    expect(t.cost == 0 && t.unpriced == 0, "an error reply costs nothing");

    expect(failed(ASK("Hi [org-key]"), AI_EAUTH, "ANTHROPIC_WORKSPACE_ID") && log_count("\"workspace\"") == 0, "a key of no workspace: %s", ai_error());
    setenv("ANTHROPIC_WORKSPACE_ID", "wrkspc_01Ab", 1);
    expect(ASK("Hi [org-key]") && log_count("\"workspace\": \"wrkspc_01Ab\"") == 1, "ANTHROPIC_WORKSPACE_ID names one");
    setenv("ANTHROPIC_WORKSPACE_ID", "wrkspc_elsewhere", 1);
    expect(failed(ASK("Hi"), AI_EAUTH, "not found"), "one that is not there: %s", ai_error());
    int sent = REQUESTS();
    setenv("ANTHROPIC_WORKSPACE_ID", "a\r\nx-other: 1", 1);
    expect(failed(ASK("Hi"), AI_EARG, "ANTHROPIC_WORKSPACE_ID") && REQUESTS() == sent, "nothing that would add a header is sent: %s", ai_error());
    setenv("ANTHROPIC_WORKSPACE_ID", "", 1);
    expect(ASK("Hi") != NULL, "an empty one is none");
    unsetenv("ANTHROPIC_WORKSPACE_ID");

    static const char *const slow[] = {"[hang]", "[stall]"};
    for (int i = 0; i < 2; i++) {
        int before = REQUESTS();
        double t0 = ai__cloud_now();
        expect(failed(ASK("Hi %s", slow[i]), AI_EHTTP, "TLD_AI_TIMEOUT") && has(ai_error(), "may be charged") && ai__cloud_now() - t0 > 5 && ai__cloud_now() - t0 < 12 && REQUESTS() == before + 1,
               "%s: %s", slow[i], ai_error());
    }
    signal(SIGPIPE, SIG_DFL);
    expect(ASK("Hi"), "and the next request works");
    char closed[64];
    snprintf(closed, sizeof closed, "http://127.0.0.1:%s", getenv("CLOUD_CLOSED") ? getenv("CLOUD_CLOSED") : "9");
    ai_cloud_use("anthropic", &(ai_cloud_config){.base_url = closed});
    ai_total_reset();
    expect(failed(ASK("Hi"), AI_ENOSERVER, "no connection"), "nobody there: %s", ai_error());
    setenv("http_proxy", closed, 1); /* for a server on this machine no proxy is asked */
    expect(setup() && ASK("Hi"), "no proxy on the way to this machine");
}

static void g_tls(void) { /* CLOUD_TLS: the mock with a certificate that nobody signed */
    setenv("ANTHROPIC_API_KEY", KEY, 1);
    const char *url = getenv("CLOUD_TLS");
    if (!url) {
        printf("SKIP  no CLOUD_TLS\n");
        return;
    }
    expect(ai_cloud_use("anthropic", &(ai_cloud_config){.base_url = url}) == TLD_OK, "https on this machine");
    expect(failed(ASK("Hi"), AI_ENOSERVER, "") && has(ai_error(), "no connection"), "a certificate that nobody vouches for: %s", ai_error());
    expect(performed == 1, "is not tried again");
}

static void g_tls_known(void) {
    setenv("ANTHROPIC_API_KEY", KEY, 1);
    expect(getenv("CLOUD_CA") && ai_cloud_use("anthropic", &(ai_cloud_config){.base_url = mock}) == TLD_OK && ASK("Hi") && ASK("Hi again") && ai_last()->cost.set, "requests over https");
}

/* The key in no output, error or file: run.sh greps what this prints, the log and the cache. */
static void g_secret(void) {
    expect(setup(), "ai_cloud_use");
    expect(failed(ASK("Hi [echo-key]"), AI_EARG, "[key]") && !has(ai_error(), KEY), "a server that repeats the key: %s", ai_error());
    printf("error: %s\n", ai_error());
    expect(failed(ASK("Hi [error api_error] [tell-key]"), AI_EHTTP, "x-api-key: [key]") && !has(ai_error(), KEY), "also in the middle of a reply: %s", ai_error());
    printf("error: %s\n", ai_error());
    expect(ASK("Hi") && !has(ai_last()->host, KEY), "text");
    fprintf(stderr, "stderr: %s\n", ai_error());
    setenv("ANTHROPIC_API_KEY", KEY "-wrong", 1);
    ai_cloud_forget_keys();
    expect(failed(ASK("Hi again"), AI_EAUTH, "invalid x-api-key"), "a wrong key: %s", ai_error());
    setenv("ANTHROPIC_API_KEY", KEY, 1);
    expect(ASK("Hi again"), "after a refusal the key is read again");
    setenv("ANTHROPIC_API_KEY", KEY " ", 1);
    ai_cloud_forget_keys();
    expect(failed(ASK("Hi once more"), AI_EAUTH, "is not a key"), "%s", ai_error());
    key_env(NULL, NULL);
    int before = REQUESTS();
    expect(failed(ASK("Hi once more"), AI_EAUTH, "no key") && REQUESTS() == before, "without a key nothing is sent: %s", ai_error());
}

/* The key from a command, and the argument lists of all processes while the command runs and while the
 * reply arrives, for run.sh to look through. */
#define PS "{ ps -A -ww -o args 2>/dev/null || ps -o args; } >>\"$CLOUD_PS\""
static int list_processes(void *arg, const char *piece) {
    (void)piece;
    if (!(*(int *)arg)++ && system(PS)) bad = 1;
    return 0;
}
static void g_argv(void) {
    int pieces = 0;
    expect(setup(), "ai_cloud_use");
    key_env(NULL, "cat \"$CLOUD_KEYFILE\"; " PS);
    expect(ai_text_with(AI_OPTS(OPUS, .on_text = list_processes, .on_text_arg = &pieces), "Hi with a command") && pieces > 1 && !ai_last()->from_cache, "a request with the key of a command");
}

/* A second run of these, with the same TLD_AI_DB, needs no key and no server. */
static void g_cache_first(void) {
    expect(setup(), "ai_cloud_use");
    struct fix f;
    expect(ASK("Hi") && ai_last()->cost.v > 0 && ai_fill_with(AI_OPTS(OPUS), &f, fix, "Propose a fix") == TLD_OK, "text and a struct");
    chat("", 0, 0);
}
static void g_cache_again(void) {
    expect(setup(), "ai_cloud_use");
    key_env(NULL, NULL);
    struct fix f;
    expect(ASK("Hi") && ai_last()->from_cache && ai_last()->cost.set && ai_last()->cost.v == 0 && ai_last()->output_tokens > 0 && ai_fill_with(AI_OPTS(OPUS), &f, fix, "Propose a fix") == TLD_OK, "replayed for nothing");
    chat("", 0, 1);
    expect(ai_total().requests == 0 && ai_total().replays == 6 && REQUESTS() == 0, "no request, no key");
}

static int local(void *arg, const char *method, const char *path, const char *body, double timeout, ai_text_fn emit, void *emit_arg, int *status, char **reply) {
    (void)arg, (void)body, (void)timeout, (void)emit, (void)emit_arg, (void)path;
    *status = 200;
    *reply = strdup(*method == 'G' ? "{\"models\":[{\"name\":\"m:latest\",\"digest\":\"sha256:1\"}]}" : "{\"message\":{\"role\":\"assistant\",\"content\":\"local\"}}");
    return !*reply;
}
static atomic_int mixed;
static void mix(int i, void *ctx) {
    (void)ctx;
    struct fix f;
    if (i % 4 == 0 && eq(ai_text("Hi %d", i), "local") && !ai_last()->cost.set) atomic_fetch_add(&mixed, 1);
    if (i % 4 == 1 && eq(ASK("Hi %d [say c%d]", i, i), ai_fmt("c%d", i)) && ai_last()->cost.set) atomic_fetch_add(&mixed, 1);
    if (i % 4 == 2 && ai_fill_with(AI_OPTS(OPUS), &f, fix, "Fix %d", i) == TLD_FAIL) return;
    if (i % 4 == 2 && eq(f.title, "text")) atomic_fetch_add(&mixed, 1);
    if (i % 4 == 3 && failed(ASK("Hi %d [stop refusal] [category bio]", i), AI_EREFUSED, "bio") && ai_last()->cost.v > 0) atomic_fetch_add(&mixed, 1);
}
static void g_threads(void) { /* both kinds of model at once; a base_url that changes meanwhile */
    expect(setup() && ai_defaults(AI_CONFIG(.llm = "m", .send = local)) == TLD_OK, "both kinds");
    ai_parallel(64, 8, mix, NULL);
    ai_totals t = ai_total();
    expect(mixed == 64 && t.requests == 64 && t.failed == 16 && t.unpriced == 0 && REQUESTS() == 48, "64 calls on 8 threads: %d right, %ld requests, $%.4f", mixed, t.requests, t.cost);
}
static void use_again(int i, void *ctx) {
    (void)ctx;
    if (i % 3 == 0) ai_cloud_use("anthropic", &(ai_cloud_config){.base_url = mock});
    else if (i % 3 == 1) ai_cloud_forget_keys(), ai_price_set(&(ai_price){.model = "anthropic/claude-opus-5-6", .input = i}, 1);
    else if (ASK("Hi %d", i) && ai_last()->cost.set) atomic_fetch_add(&mixed, 1);
}
static void g_changes(void) {
    expect(setup(), "ai_cloud_use");
    ai_parallel(60, 8, use_again, NULL);
    expect(mixed == 20, "settings, keys and prices that change while requests run: %d of 20", mixed);
}

#include "batch.h"

static const struct { const char *name; void (*fn)(void); int mock, db; } groups[] = {
    {"prices", g_prices, 0, 0}, {"sse", g_sse, 0, 0}, {"urls", g_urls, 0, 0}, {"request", g_request, 0, 0}, {"reply", g_reply, 0, 0}, {"events", g_events, 0, 0},
    {"errors", g_errors, 0, 0}, {"keys", g_keys, 0, 0}, {"key-exit", g_key_exit, 0, 0}, {"text", g_text, 1, 0}, {"struct", g_struct, 1, 0}, {"chat", g_chat, 1, 0}, {"stream", g_stream, 1, 0}, {"http", g_http, 1, 0},
    {"tls", g_tls, 1, 0}, {"tls-known", g_tls_known, 1, 0}, {"secret", g_secret, 1, 1}, {"argv", g_argv, 1, 1},
    {"cache-first", g_cache_first, 1, 1}, {"cache-again", g_cache_again, 1, 1}, {"threads", g_threads, 1, 0}, {"changes", g_changes, 1, 0},
    {"batch-file", g_batch_file, 0, 0}, {"batch-args", g_batch_args, 0, 0}, {"batch", g_batch, 1, 0}, {"batch-mixed", g_batch_mixed, 1, 0}, {"batch-cancel", g_batch_cancel, 1, 0},
    {"batch-lost", g_batch_lost, 1, 0}, {"batch-killed", g_batch_killed, 1, 0}, {"batch-race", g_batch_race, 1, 0}, {"batch-threads", g_batch_threads, 1, 0},
    {"batch-io", g_batch_io, 1, 0}, {"batch-clock", g_batch_clock, 1, 0}, {"batch-secret", g_batch_secret, 1, 0}, {"batch-workspace", g_batch_workspace, 1, 0}, {"batch-split", g_batch_split, 1, 0}};
#define NGROUPS (int)(sizeof groups / sizeof *groups)

int main(int argc, char **argv) {
    test_init_keep(&argc, argv, "[GROUP...]",
                   "tld_cloud.h with fake keys: the layers directly (prices sse urls request reply events\n"
                   "errors keys key-exit batch-file batch-args, the default), and against tests/cloud/mock_anthropic.py at CLOUD_MOCK\n"
                   "(text struct chat stream http tls tls-known secret argv cache-first cache-again\n"
                   "threads changes, and batch batch-mixed -cancel -lost -killed -race -threads -io\n"
                   "-clock -secret -workspace -split; run.sh starts it).\n"
                   "Example: cloud-test prices keys");
    mock = getenv("CLOUD_MOCK");
    log_path = getenv("CLOUD_LOG") ? getenv("CLOUD_LOG") : "/dev/null";
    int fail = 0;
    for (int i = 1; i < argc; i++) {
        int k = 0;
        while (k < NGROUPS && strcmp(groups[k].name, argv[i])) k++;
        if (k == NGROUPS) return fprintf(stderr, "cloud: no group %s\n", argv[i]), 2;
        if (groups[k].mock && !mock) return fprintf(stderr, "cloud: %s needs CLOUD_MOCK (see -h)\n", argv[i]), 2;
    }
    for (int k = 0; k < NGROUPS; k++) {
        int want = argc < 2 && !groups[k].mock, st = 0;
        for (int i = 1; i < argc; i++) want |= !strcmp(groups[k].name, argv[i]);
        if (!want) continue;
        printf("%s:\n", groups[k].name);
        fflush(stdout);
        pid_t p = fork();
        if (p == 0) {
            if (!groups[k].db) setenv("TLD_AI_DB", "off", 1);
            setenv("TLD_AI_HOST", "http://127.0.0.1:9", 1); /* nothing here asks a local server */
            static const char *const other[] = {"TLD_AI_LLM", "TLD_AI_TIMEOUT", "TLD_AI_FRESH", "TLD_AI_NUM_CTX", "TLD_AI_KEY_CMD", "ANTHROPIC_API_KEY", "ANTHROPIC_WORKSPACE_ID",
                                                "http_proxy", "https_proxy", "HTTPS_PROXY", "all_proxy", "ALL_PROXY"};
            for (size_t i = 0; i < sizeof other / sizeof *other; i++) unsetenv(other[i]);
            alarm(280);
            groups[k].fn();
            exit(bad);
        }
        if (p < 0 || waitpid(p, &st, 0) != p || st != 0) {
            printf("BAD   group %s failed (status %d)\n", groups[k].name, st);
            fail = 1;
        }
    }
    return fail;
}
