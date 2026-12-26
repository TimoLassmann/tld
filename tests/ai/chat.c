/* tests/ai/chat.c [mock|mock-stream|misfit|unknown] - conversations with tools (ai_chat_*).
 *
 * With no argument, no server is needed (TLD_AI_HOST is pointed at a closed port as a
 * safety net): every AI_EARG case, the tools array a conversation sends, and replies
 * that fit or do not, given as text to the function that applies a server's reply.
 *
 * With "mock", a whole conversation runs against tests/ai/mock_ollama.py (TLD_AI_HOST):
 * three tool calls in one reply, results, a final answer, a second turn, ai_reset()
 * between, and a plain conversation. run.sh checks the requests and the replay. With
 * "mock-stream" it is the same conversation with on_text, whose pieces must join to the
 * text of each reply; run.sh compares its requests with those of "mock".
 *
 * With "misfit", the mock was started with --tool-misfit 2: calls with empty arguments
 * fail with AI_ESCHEMA, are retried, and leave the conversation as it was. With
 * "unknown", it was started with --tool-unknown 1: a call of a tool that was not
 * offered fails the same way. */
#define TLD_IMPLEMENTATION
#include "tld.h"
#include "test.h"
#include "show.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WEATHER_ARGS(X) X(str, city, "The city name", 0, 0, 40)
AI_STRUCT(weather_args, WEATHER_ARGS)
#define CALC_ARGS(X) X(num, a, "The first number") X(str, op, "One of + - * /") X(num, b, "The second number")
AI_STRUCT(calc_args, CALC_ARGS)

/* run time: lookup { name: str (max_len 20), tags: list of str, at most 3 } */
static ai_field lookup_f[] = {{.name = "name", .kind = AI_T_str, .max_len = 20},
                              {.name = "tags", .kind = AI_T_str, .list = 1, .max = 3, .max_len = 20}};
static ai_type lookup_t = {.name = "lookup", .f = lookup_f, .n = 2};

static int bad;

static void expect(const char *what, int ok, const char *detail) {
    if (ok) {
        tld_success("%s", what);
    } else {
        fprintf(stderr, "chat: %s: %s\n", what, detail ? detail : ai_error());
        bad = 1;
    }
}

static void expect_earg(const char *what, int failed) {
    expect(what, failed && ai_status() == AI_EARG && ai_error()[0], ai_error());
}

static int has(const char *s, const char *want) { return s && strstr(s, want) != NULL; }

/* Apply the reply text to c, as ai_chat_run does with a server's reply. */
static const char *take_reply(ai_chat *c, const char *text) {
    tld_json_obj *r = NULL;
    ai__begin();
    if (ai__parse(text, &r)) return NULL;
    const char *t = ai__chat_accept(c, r);
    tld_json_obj_free(r);
    return t;
}

static int nmsgs(const ai_chat *c) { return c->msgs ? c->msgs->n : 0; }

/* the reply must not fit: NULL, AI_ESCHEMA with want, and c as it was */
static void expect_misfit(ai_chat *c, const char *what, const char *text, const char *want) {
    int m = nmsgs(c), k = ai_chat_calls(c);
    const char *t = take_reply(c, text);
    expect(what, !t && ai_status() == AI_ESCHEMA && has(ai_error(), want) && nmsgs(c) == m &&
                     ai_chat_calls(c) == k, ai_error());
}

static int same(const char *a, const char *b) { return a == b || (a && b && !strcmp(a, b)); }

/* message i of c is role, text, calls and tool */
static void expect_msg(const ai_chat *c, int i, const char *role, const char *text, const char *calls, const char *tool) {
    ai_msg m = ai_chat_msg(c, i);
    char what[64];
    snprintf(what, sizeof what, "message %d: %s", i, role);
    expect(what, same(m.role, role) && same(m.text, text) && same(m.calls, calls) && same(m.tool, tool),
           m.role ? ai_fmt("%s | %s | %s | %s", m.role, m.text, m.calls ? m.calls : "(no calls)",
                           m.tool ? m.tool : "(no tool)")
                  : ai_error());
}

/* the arguments message i of c sends for its call j, as compact JSON */
static const char *sent_args(const ai_chat *c, int i, int j) {
    tld_json_val *tc = ai__jfind(c->msgs->v[i]->value.obj, "tool_calls");
    tld_json_val *fn = ai__jfind(tc->value.arr->v[j]->value.obj, "function");
    tld_json_val *av = ai__jfind(fn->value.obj, "arguments");
    tld_strbuf *b = NULL;
    if (ai__dump(av->value.obj, &b, 0)) return NULL;
    const char *s = ai_fmt("%s", TLD_STR(b));
    tld_strbuf_free(b);
    return s;
}

/* Add the messages of src to dst, as a program restores a saved conversation: replies
 * with ai_chat_assistant, results in order with ai_chat_result. TLD_OK or TLD_FAIL. */
static int restore(const ai_chat *src, ai_chat *dst) {
    int next = 0; /* the call of the last reply that gets the next result */
    for (int i = 0; i < ai_chat_len(src); i++) {
        ai_msg m = ai_chat_msg(src, i);
        int rc = !m.role                            ? TLD_FAIL
                 : !strcmp(m.role, "user")          ? ai_chat_user(dst, "%s", m.text)
                 : !strcmp(m.role, "assistant")     ? (next = 0, ai_chat_assistant(dst, m.calls, "%s", m.text))
                                                    : ai_chat_result(dst, next++, "%s", m.text);
        if (rc != TLD_OK) return TLD_FAIL;
    }
    return TLD_OK;
}

/* c: user, a reply calling weather and calc, two results, user, a reply in text */
static void history(ai_chat *c) {
    tld_section("reading the messages back");
    static const char *calls2 = "[{\"name\":\"weather\",\"args\":{\"city\":\"Perth\"}},"
                                "{\"name\":\"calc\",\"args\":{\"a\":2,\"op\":\"+\",\"b\":3}}]";
    expect("ai_chat_len", ai_chat_len(c) == 6 && ai_chat_len(NULL) == 0, NULL);
    expect_msg(c, 0, "user", "Weather in Perth, and 2 + 3?", NULL, NULL);
    expect_msg(c, 1, "assistant", "", calls2, NULL);
    expect_msg(c, 2, "tool", "Perth: 24 C", NULL, "weather");
    expect_msg(c, 3, "tool", "5", NULL, "calc");
    expect_msg(c, 4, "user", "Thanks", NULL, NULL);
    expect_msg(c, 5, "assistant", "It is sunny.", NULL, NULL);
    ai_msg none = ai_chat_msg(c, 6);
    expect_earg("message past the end", !none.role && !none.text && !none.calls);
    expect_earg("message -1", !ai_chat_msg(c, -1).role);
    expect_earg("message of NULL", !ai_chat_msg(NULL, 0).role);

    tld_section("replies the program adds");
    int (*assistant)(ai_chat *, const char *, const char *, ...) = (ai_chat_assistant);
    expect_earg("assistant of NULL conversation", ai_chat_assistant(NULL, NULL, "%s", "x") == TLD_FAIL);
    expect_earg("assistant with NULL format", assistant(c, NULL, NULL) == TLD_FAIL);
    static const struct { const char *what, *calls, *why; } refused[] = {
        {"calls not JSON", "x", "JSON array"},
        {"calls an object", "{\"name\":\"weather\",\"args\":{\"city\":\"a\"}}", "JSON array"},
        {"calls with trailing text", "[] x", "JSON array"},
        {"a call not an object", "[1]", "(call 0)"},
        {"a call without args", "[{\"name\":\"weather\"}]", "(call 0)"},
        {"a call without name", "[{\"args\":{\"city\":\"a\"}}]", "(call 0)"},
        {"a call with an extra key", "[{\"name\":\"weather\",\"args\":{\"city\":\"a\"},\"id\":1}]", "(call 0)"},
        {"arguments not an object", "[{\"name\":\"weather\",\"args\":\"city\"}]", "(call 0)"},
        {"the second call bad", "[{\"name\":\"weather\",\"args\":{\"city\":\"a\"}},{\"name\":\"calc\"}]", "(call 1)"},
        {"a tool c does not have", "[{\"name\":\"nope\",\"args\":{}}]", "unknown tool 'nope'"},
        {"arguments that do not fit", "[{\"name\":\"weather\",\"args\":{}}]", "weather.city missing or wrong type"},
    };
    for (size_t i = 0; i < sizeof refused / sizeof refused[0]; i++)
        expect(refused[i].what,
               ai_chat_assistant(c, refused[i].calls, "%s", "t") == TLD_FAIL && ai_status() == AI_EARG &&
                   has(ai_error(), refused[i].why) && has(ai_error(), "ai_chat_assistant") && ai_chat_len(c) == 6 &&
                   ai_chat_calls(c) == 0,
               ai_error());
    expect("a reply without calls", ai_chat_assistant(c, NULL, "%s", "Noted.") == TLD_OK && ai_chat_len(c) == 7 &&
                                        ai_chat_calls(c) == 0, ai_error());
    expect_earg("run after a reply", ai_chat_run(c) == NULL);
    expect("an empty array is no calls", ai_chat_assistant(c, "[]", "%s", "Also noted.") == TLD_OK &&
                                             ai_chat_calls(c) == 0, ai_error());
    expect_msg(c, 7, "assistant", "Also noted.", NULL, NULL);
    expect("a reply with two calls", ai_chat_assistant(c, calls2, "%s", "") == TLD_OK && ai_chat_len(c) == 9 &&
                                         ai_chat_calls(c) == 2, ai_error());
    expect_msg(c, 8, "assistant", "", calls2, NULL);
    ai_call k1 = ai_chat_call(c, 1);
    expect("its calls are the last reply's", k1.name && !strcmp(k1.name, "calc") && same(k1.args, "{\"a\":2,\"op\":\"+\",\"b\":3}"),
           k1.args);
    struct weather_args w;
    expect("ai_chat_args reads them", ai_chat_args(c, 0, &w, weather_args) == TLD_OK && !strcmp(w.city, "Perth"), ai_error());
    expect_earg("assistant while a call has no result", ai_chat_assistant(c, NULL, "%s", "x") == TLD_FAIL);
    expect_earg("user while a call has no result", ai_chat_user(c, "%s", "x") == TLD_FAIL);
    expect_earg("run while a call has no result", ai_chat_run(c) == NULL);
    expect("results", ai_chat_result(c, 0, "%s", "Perth: 25 C") == TLD_OK && ai_chat_result(c, 1, "%s", "5") == TLD_OK,
           ai_error());
    expect_msg(c, 9, "tool", "Perth: 25 C", NULL, "weather");
    expect_msg(c, 10, "tool", "5", NULL, "calc");
    expect("extra members are dropped, as for the model's calls",
           ai_chat_assistant(c, "[{\"name\":\"weather\",\"args\":{\"city\":\"Oslo\",\"unit\":\"C\"}}]", "%s", "") == TLD_OK &&
               ai_chat_result(c, 0, "%s", "Oslo: 2 C") == TLD_OK,
           ai_error());
    expect_msg(c, 11, "assistant", "", "[{\"name\":\"weather\",\"args\":{\"city\":\"Oslo\"}}]", NULL);
    const char *sent = sent_args(c, 11, 0);
    expect("what is sent is what ai_chat_msg shows", same(sent, "{\"city\":\"Oslo\"}"), sent);
    sent = sent_args(c, 1, 0);
    expect("a reply of the model is sent as it came", same(sent, "{\"city\":\"Perth\",\"extra\":1}"), sent);
    expect("printf-style text", ai_chat_assistant(c, NULL, "%d C in %s", 2, "Oslo") == TLD_OK, ai_error());
    expect_msg(c, 13, "assistant", "2 C in Oslo", NULL, NULL);

    tld_section("a saved conversation restored");
    ai_chat *r = ai_chat_new(NULL);
    ai_chat_tool(r, "weather", "Current weather", weather_args);
    ai_chat_tool(r, "calc", "Arithmetic", calc_args);
    expect("restore", restore(c, r) == TLD_OK && ai_chat_len(r) == ai_chat_len(c), ai_error());
    int differ = -1;
    for (int i = 0; i < ai_chat_len(c) && differ < 0; i++) {
        ai_msg a = ai_chat_msg(c, i), b = ai_chat_msg(r, i);
        if (!same(a.role, b.role) || !same(a.text, b.text) || !same(a.calls, b.calls) || !same(a.tool, b.tool)) differ = i;
    }
    expect("every message the same", differ < 0, ai_fmt("message %d differs", differ));
    expect("the restored conversation goes on", ai_chat_user(r, "%s", "And Tokyo?") == TLD_OK, ai_error());
    ai_chat *n = ai_chat_new(NULL);
    ai_chat_tool(n, "weather", "Current weather", weather_args);
    expect("a tool the new conversation lacks is refused", restore(c, n) == TLD_FAIL && ai_status() == AI_EARG &&
                                                             has(ai_error(), "unknown tool 'calc'"), ai_error());
    ai_chat_free(n);
    ai_chat_free(r);
}

#define REPLY(content, calls) "{\"model\":\"m\",\"message\":{\"role\":\"assistant\",\"content\":\"" content "\"" calls "},\"done\":true}"
#define CALLS(...) ",\"tool_calls\":[" __VA_ARGS__ "]"
#define CALL(name, args) "{\"type\":\"function\",\"function\":{\"name\":\"" name "\",\"arguments\":" args ",\"index\":0}}"

static int local(void) {
    tld_section("arguments that are refused");
    const char *imgs[] = {"a.png", NULL};
    expect_earg("images in a conversation", ai_chat_new(AI_OPTS(.images = imgs)) == NULL);
    ai_chat *c = ai_chat_new(NULL);
    expect("ai_chat_new", c != NULL && ai_status() == AI_OK, NULL);
    expect_earg("tool of NULL conversation", ai_chat_tool(NULL, "a", "d", weather_args) == TLD_FAIL);
    expect_earg("tool name empty", ai_chat_tool(c, "", "d", weather_args) == TLD_FAIL);
    expect_earg("tool name NULL", ai_chat_tool(c, NULL, "d", weather_args) == TLD_FAIL);
    expect_earg("tool name with a space", ai_chat_tool(c, "a b", "d", weather_args) == TLD_FAIL);
    expect_earg("tool name with a dot", ai_chat_tool(c, "a.b", "d", weather_args) == TLD_FAIL);
    expect_earg("tool desc NULL", ai_chat_tool(c, "weather", NULL, weather_args) == TLD_FAIL);
    expect_earg("tool type NULL", ai_chat_tool_dyn(c, "x", "d", NULL) == TLD_FAIL);
    ai_type none = {.name = "none", .f = lookup_f, .n = 0};
    expect_earg("tool type without members", ai_chat_tool_dyn(c, "x", "d", &none) == TLD_FAIL);
    ai_field kf[] = {{.name = "k", .kind = (ai_kind)99}};
    ai_type kt = {.name = "kt", .f = kf, .n = 1};
    expect_earg("tool type with a bad kind", ai_chat_tool_dyn(c, "x", "d", &kt) == TLD_FAIL);
    expect("a refused tool changes nothing", c->ntool == 0 && c->tools == NULL, NULL);
    expect("weather tool", ai_chat_tool(c, "weather", "Current weather", weather_args) == TLD_OK, NULL);
    expect_earg("tool offered twice", ai_chat_tool(c, "weather", "again", calc_args) == TLD_FAIL);
    expect("calc tool", ai_chat_tool(c, "calc", "Arithmetic", calc_args) == TLD_OK, NULL);

    int (*user)(ai_chat *, const char *, ...) = (ai_chat_user);
    expect_earg("user of NULL conversation", ai_chat_user(NULL, "%s", "x") == TLD_FAIL);
    expect_earg("user with NULL format", user(c, NULL) == TLD_FAIL);
    expect_earg("run of NULL conversation", ai_chat_run(NULL) == NULL);
    expect_earg("run with no message", ai_chat_run(c) == NULL);
    expect("ai_chat_calls(NULL)", ai_chat_calls(NULL) == 0, NULL);
    expect("ai_chat_calls: none yet", ai_chat_calls(c) == 0, NULL);
    ai_call k0 = ai_chat_call(c, 0), km = ai_chat_call(c, -1);
    expect("call 0 of no reply", !k0.name && !k0.args && ai_status() == AI_EARG, NULL);
    expect("call -1", !km.name && !km.args && ai_status() == AI_EARG, NULL);
    struct weather_args w;
    memset(&w, 0xAA, sizeof w);
    expect_earg("args of no reply", ai_chat_args(c, 0, &w, weather_args) == TLD_FAIL && w.city == NULL);
    expect_earg("result of no reply", ai_chat_result(c, 0, "%s", "x") == TLD_FAIL);
    ai_chat_free(NULL);
    expect("ai_chat_free(NULL)", 1, NULL);

    tld_section("the tools a conversation sends");
    ai_chat *c2 = ai_chat_new(NULL);
    ai_chat_tool(c2, "weather", "Current weather", weather_args);
    ai_chat_tool_dyn(c2, "lookup", "Find a record", &lookup_t);
    tld_json_arr *tc = NULL;
    tld_json_obj *wrap = NULL;
    tld_strbuf *txt = NULL;
    int rc = !c2->tools || tld_json_arr_copy(&tc, c2->tools) != TLD_OK || ai__put(&wrap, TLD_JARR("tools", tc)) ||
             ai__dump(wrap, &txt, 0);
    static const char *want_tools =
        "{\"tools\":[{\"type\":\"function\",\"function\":{\"name\":\"weather\",\"description\":\"Current weather\","
        "\"parameters\":{\"type\":\"object\",\"properties\":{\"city\":{\"type\":\"string\",\"maxLength\":40,"
        "\"description\":\"The city name\"}},\"required\":[\"city\"]}}},"
        "{\"type\":\"function\",\"function\":{\"name\":\"lookup\",\"description\":\"Find a record\","
        "\"parameters\":{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\",\"maxLength\":20,"
        "\"description\":\"\"},\"tags\":{\"type\":\"array\",\"items\":{\"type\":\"string\",\"maxLength\":20},"
        "\"maxItems\":3,\"description\":\"\"}},\"required\":[\"name\",\"tags\"]}}}]}";
    expect("tools array: type, function, name, description, parameters", !rc && !strcmp(TLD_STR(txt), want_tools),
           rc ? "no tools" : TLD_STR(txt));
    tld_strbuf_free(txt);
    tld_json_obj_free(wrap);
    ai_chat_free(c2);

    tld_section("replies that fit");
    expect("user message", ai_chat_user(c, "%s", "Weather in Perth, and 2 + 3?") == TLD_OK && nmsgs(c) == 1, NULL);
    const char *t = take_reply(c, REPLY("", CALLS(CALL("weather", "{\"city\":\"Perth\",\"extra\":1}") ","
                                              CALL("calc", "{\"a\":2,\"op\":\"+\",\"b\":3}"))));
    expect("two calls: empty text", t && !*t && ai_chat_calls(c) == 2 && nmsgs(c) == 2, ai_error());
    ai_call c0 = ai_chat_call(c, 0), c1 = ai_chat_call(c, 1);
    expect("call names", c0.name && !strcmp(c0.name, "weather") && c1.name && !strcmp(c1.name, "calc"), NULL);
    expect("an extra argument member is dropped", c0.args && !strcmp(c0.args, "{\"city\":\"Perth\"}"), c0.args);
    expect("calc arguments, in order", c1.args && has(c1.args, "\"op\":\"+\""), c1.args);
    struct calc_args kk;
    expect("args: weather", ai_chat_args(c, 0, &w, weather_args) == TLD_OK && !strcmp(w.city, "Perth"), NULL);
    expect("args: calc", ai_chat_args(c, 1, &kk, calc_args) == TLD_OK && kk.a == 2 && kk.b == 3 && !strcmp(kk.op, "+"), NULL);
    memset(&kk, 0xAA, sizeof kk);
    expect_earg("args: another struct", ai_chat_args(c, 0, &kk, calc_args) == TLD_FAIL && kk.op == NULL && kk.a == 0);
    expect_earg("args: call out of range", ai_chat_args(c, 2, &w, weather_args) == TLD_FAIL);

    tld_section("results");
    expect_earg("run before results", ai_chat_run(c) == NULL);
    expect_earg("user before results", ai_chat_user(c, "%s", "x") == TLD_FAIL);
    expect_earg("result 1 before result 0", ai_chat_result(c, 1, "%d", 5) == TLD_FAIL && nmsgs(c) == 2);
    expect("result 0", ai_chat_result(c, 0, "%s", "Perth: 24 C") == TLD_OK && nmsgs(c) == 3, NULL);
    expect_earg("result 0 again", ai_chat_result(c, 0, "%s", "twice") == TLD_FAIL);
    expect_earg("result out of range", ai_chat_result(c, 2, "%s", "x") == TLD_FAIL);
    expect_earg("user with a call left", ai_chat_user(c, "%s", "x") == TLD_FAIL);
    expect("result 1", ai_chat_result(c, 1, "%d", 5) == TLD_OK && nmsgs(c) == 4, NULL);
    expect("user after all results", ai_chat_user(c, "%s", "Thanks") == TLD_OK && nmsgs(c) == 5, NULL);

    tld_section("replies that do not fit");
    expect_misfit(c, "unknown tool", REPLY("", CALLS(CALL("weather", "{\"city\":\"a\"}") "," CALL("nope", "{}"))),
                  "unknown tool 'nope'");
    expect_misfit(c, "member missing", REPLY("", CALLS(CALL("weather", "{}"))), "weather.city missing or wrong type");
    expect_misfit(c, "arguments as a JSON string", REPLY("", CALLS(CALL("weather", "\"{\\\"city\\\":\\\"a\\\"}\""))),
                  "arguments are not a JSON object");
    expect_misfit(c, "string over max_len",
                  REPLY("", CALLS(CALL("weather", "{\"city\":\"0123456789012345678901234567890123456789X\"}"))),
                  "weather.city: 41 characters, at most 40 allowed");
    expect_misfit(c, "tool_calls not an array", "{\"message\":{\"role\":\"assistant\",\"content\":\"\",\"tool_calls\":{}}}",
                  "tool_calls is not an array");
    expect_misfit(c, "call without function", REPLY("", CALLS("{\"type\":\"function\"}")), "no function");

    tld_section("replies without calls");
    t = take_reply(c, REPLY("It is sunny.", ""));
    expect("content only", t && !strcmp(t, "It is sunny.") && ai_chat_calls(c) == 0 && nmsgs(c) == 6, ai_error());
    t = take_reply(c, "{\"message\":{\"role\":\"assistant\"}}");
    expect("no content and no calls", !t && ai_status() == AI_EPARSE && nmsgs(c) == 6, ai_error());
    t = take_reply(c, "{\"done\":true}");
    expect("no message", !t && ai_status() == AI_EPARSE && nmsgs(c) == 6, ai_error());

    history(c);
    ai_chat_free(c);
    return bad;
}

static ai_text_fn on_text; /* piece() with mock-stream, else NULL */
static char joined[1024];
static int piece(void *arg, const char *s) {
    (void)arg;
    size_t n = strlen(joined);
    snprintf(joined + n, sizeof joined - n, "%s", s);
    return 0;
}

static const char *run(ai_chat *c) {
    joined[0] = 0;
    const char *r = ai_chat_run(c);
    if (on_text) expect("the pieces join to the reply", r && !strcmp(joined, r), joined);
    return r;
}

static int mock(void) {
    ai_chat *c = ai_chat_new(AI_OPTS(.system = "Use the tools.", .temperature = AI_F(0), .on_text = on_text));
    expect("ai_chat_new", c != NULL, NULL);
    expect("tools offered", ai_chat_tool(c, "weather", "Current weather", weather_args) == TLD_OK &&
                                ai_chat_tool(c, "calc", "Arithmetic", calc_args) == TLD_OK &&
                                ai_chat_tool_dyn(c, "lookup", "Find a record", &lookup_t) == TLD_OK, NULL);
    expect("user", ai_chat_user(c, "%s", "What is the weather in Perth, and 2 + 3?") == TLD_OK, NULL);
    const char *r = run(c);
    expect("run 1: empty text, 3 calls", r && !*r && ai_chat_calls(c) == 3, ai_error());
    const ai_info *li = ai_last();
    expect("run 1: thinking in ai_last", li->thinking && !strcmp(li->thinking, "Mock thinking: calling 3 tools"), NULL);
    ai_call a0 = ai_chat_call(c, 0), a1 = ai_chat_call(c, 1), a2 = ai_chat_call(c, 2);
    expect("call names", a0.name && a1.name && a2.name && !strcmp(a0.name, "weather") && !strcmp(a1.name, "calc") &&
                             !strcmp(a2.name, "lookup"), NULL);
    expect("lookup arguments", a2.args && !strcmp(a2.args, "{\"name\":\"mock name\",\"tags\":[\"mock tags 1\",\"mock tags 2\"]}"),
           a2.args);
    struct weather_args w;
    struct calc_args k;
    expect("args", ai_chat_args(c, 0, &w, weather_args) == TLD_OK && !strcmp(w.city, "mock city") &&
                       ai_chat_args(c, 1, &k, calc_args) == TLD_OK && k.a == 0.5 && !strcmp(k.op, "mock op"), ai_error());
    expect_earg("run before results", ai_chat_run(c) == NULL);
    ai_reset(); /* the conversation survives it */
    expect("results", ai_chat_result(c, 0, "%s", "Perth: 24 C, sunny") == TLD_OK && ai_chat_result(c, 1, "%s", "5") == TLD_OK &&
                          ai_chat_result(c, 2, "%s", "found") == TLD_OK, ai_error());
    r = run(c);
    expect("run 2: the final answer", r && !strcmp(r, "Mock answer from tools: weather=Perth: 24 C, sunny; calc=5; lookup=found") &&
                                          ai_chat_calls(c) == 0, r ? r : ai_error());
    expect_earg("run again", ai_chat_run(c) == NULL);
    expect("second turn", ai_chat_user(c, "%s", "And in London?") == TLD_OK, NULL);
    r = run(c);
    expect("run 3: 3 calls", r && ai_chat_calls(c) == 3, ai_error());
    expect("results", ai_chat_result(c, 0, "%s", "London: 9 C") == TLD_OK && ai_chat_result(c, 1, "%s", "5") == TLD_OK &&
                          ai_chat_result(c, 2, "%s", "found") == TLD_OK, ai_error());
    r = run(c);
    expect("run 4: the final answer", r && has(r, "weather=London: 9 C") && ai_chat_calls(c) == 0, r ? r : ai_error());

    ai_chat *p = ai_chat_new(AI_OPTS(.on_text = on_text));
    expect("plain conversation", ai_chat_user(p, "hi") == TLD_OK && (r = run(p)) && !strcmp(r, "Mock reply to: hi") &&
                                     ai_chat_calls(p) == 0, ai_error());
    ai_chat_free(p);

    /* the conversation restored into a new one, which goes on: run.sh checks the request */
    ai_chat *s = ai_chat_new(AI_OPTS(.system = "Use the tools.", .temperature = AI_F(0), .on_text = on_text));
    ai_chat_tool(s, "weather", "Current weather", weather_args);
    ai_chat_tool(s, "calc", "Arithmetic", calc_args);
    ai_chat_tool_dyn(s, "lookup", "Find a record", &lookup_t);
    expect("restored", restore(c, s) == TLD_OK && ai_chat_len(s) == ai_chat_len(c), ai_error());
    expect("it goes on", ai_chat_user(s, "%s", "And in Tokyo?") == TLD_OK && (r = run(s)) && ai_chat_calls(s) == 3,
           ai_error());
    ai_chat_free(s);
    ai_chat_free(c);
    return bad;
}

/* a chat with one tool, weather, and one user message; the mock answers with a call */
static ai_chat *one_tool(const ai_opts *o) {
    ai_chat *c = ai_chat_new(o);
    if (!c || ai_chat_tool(c, "weather", "Current weather", weather_args) != TLD_OK ||
        ai_chat_user(c, "%s", "Weather in Perth?") != TLD_OK) {
        fprintf(stderr, "chat: setup failed: %s\n", ai_error());
        exit(1);
    }
    return c;
}

static int misfit(void) {
    ai_chat *a = one_tool(AI_OPTS(.max_retries = AI_I(0)));
    const char *r = ai_chat_run(a);
    expect("A: arguments {} fail with AI_ESCHEMA", !r && ai_status() == AI_ESCHEMA &&
               has(ai_error(), "weather.city missing or wrong type") && ai_chat_calls(a) == 0 && nmsgs(a) == 1, ai_error());
    ai_chat *b = one_tool(NULL);
    r = ai_chat_run(b);
    expect("B: retried, then it fits", r && ai_chat_calls(b) == 1 && nmsgs(b) == 2, ai_error());
    r = ai_chat_run(a);
    expect("A again: it fits, the failed run changed nothing", r && ai_chat_calls(a) == 1 && nmsgs(a) == 2, ai_error());
    ai_chat_free(a);
    ai_chat_free(b);
    return bad;
}

static int unknown(void) {
    ai_chat *a = one_tool(AI_OPTS(.max_retries = AI_I(0)));
    const char *r = ai_chat_run(a);
    expect("A: a tool that was not offered is AI_ESCHEMA", !r && ai_status() == AI_ESCHEMA &&
               has(ai_error(), "'no_such_tool'") && ai_chat_calls(a) == 0 && nmsgs(a) == 1, ai_error());
    r = ai_chat_run(a);
    expect("A again", r && ai_chat_calls(a) == 1 && nmsgs(a) == 2, ai_error());
    ai_chat_free(a);
    return bad;
}

int main(int argc, char **argv) {
    test_init(&argc, argv, "[mock|mock-stream|misfit|unknown]",
              "With no argument checks conversations with tools without a server: refused\n"
              "arguments, the tools sent, replies that fit and replies that do not. With mock,\n"
              "mock-stream (the same with on_text), misfit and unknown, runs against\n"
              "tests/ai/mock_ollama.py (needs TLD_AI_HOST); misfit\n"
              "expects a mock started with --tool-misfit 2, unknown one with --tool-unknown 1.\n"
              "Example: ai-chat");
    const char *m = argc > 1 ? argv[1] : "";
    if (!*m) setenv("TLD_AI_HOST", "http://127.0.0.1:9", 1);
    if (!strcmp(m, "mock-stream")) on_text = piece, m = "mock";
    int r = !strcmp(m, "mock") ? mock() : !strcmp(m, "misfit") ? misfit() : !strcmp(m, "unknown") ? unknown() : local();
    puts(r ? "chat: FAILED" : "chat: ok");
    return r;
}
