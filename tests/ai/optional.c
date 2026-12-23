/* tests/ai/optional.c [given|left-out] - optional members: opt(kind) in AI_STRUCT, .opt
 * in a run-time description.
 *
 * With no argument, no server is needed. For each kind (str, num, int, bool, a list of
 * each, a list of records): the member given, given as zero or empty, left out, null, and
 * of a wrong type, unpacked into a struct and into JSON; then bounds, the schema, records
 * in a list, a record with only optional members, and the calls of a conversation. The
 * replies are given as text to the functions that check a server's reply.
 *
 * With "given" and "left-out", ai_fill, ai_fill_dyn and a conversation run against
 * tests/ai/mock_ollama.py (TLD_AI_HOST), which gives every member, or, started with
 * --required-only, only the required ones. run.sh checks the requests. */
#define TLD_IMPLEMENTATION
#include "tld.h"
#include "test.h"
#include "show.h"
#include <stdbool.h> /* bool is a macro here: opt(bool) must not expand it */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REC(X) X(int, id, "ID") X(opt(str), note, "Note") X(opt(ints), refs, "Refs")
AI_STRUCT(rec, REC)
#define ALL(X) X(str, path, "Path") X(opt(str), s, "S", 0, 0, 9) X(opt(num), x, "X") X(opt(int), i, "I") \
               X(opt(bool), b, "B") X(opt(strs), ss, "SS", 0, 2, 11) X(opt(nums), xs, "XS")              \
               X(opt(ints), is, "IS") X(opt(bools), bs, "BS") X(opt(list(rec)), recs, "RECS")
AI_STRUCT(all, ALL)
#define NONE(X) X(opt(int), n, "N") X(opt(str), tag, "T")
AI_STRUCT(none, NONE)
/* bounds with a minimum; optional members first and between required ones */
#define MIN(X) X(opt(strs), l, "L", 2, 3) X(int, a, "A") X(opt(list(none)), r, "R", 1, 1) X(bool, z, "Z")
AI_STRUCT(min, MIN)

/* struct all described at run time */
static const ai_field rec_f[] = {{.name = "id", .kind = AI_T_int, .desc = "ID"},
                                 {.name = "note", .kind = AI_T_str, .opt = 1, .desc = "Note"},
                                 {.name = "refs", .kind = AI_T_int, .list = 1, .opt = 1, .desc = "Refs"}};
static const ai_type rec_t = {.name = "rec", .f = rec_f, .n = 3};
static const ai_field all_f[] = {{.name = "path", .kind = AI_T_str, .desc = "Path"},
                                 {.name = "s", .kind = AI_T_str, .max_len = 9, .opt = 1, .desc = "S"},
                                 {.name = "x", .kind = AI_T_num, .opt = 1, .desc = "X"},
                                 {.name = "i", .kind = AI_T_int, .opt = 1, .desc = "I"},
                                 {.name = "b", .kind = AI_T_bool, .opt = 1, .desc = "B"},
                                 {.name = "ss", .kind = AI_T_str, .list = 1, .max = 2, .max_len = 11, .opt = 1, .desc = "SS"},
                                 {.name = "xs", .kind = AI_T_num, .list = 1, .opt = 1, .desc = "XS"},
                                 {.name = "is", .kind = AI_T_int, .list = 1, .opt = 1, .desc = "IS"},
                                 {.name = "bs", .kind = AI_T_bool, .list = 1, .opt = 1, .desc = "BS"},
                                 {.name = "recs", .kind = AI_T_rec, .list = 1, .of = &rec_t, .opt = 1, .desc = "RECS"}};
static const ai_type all_t = {.name = "all", .f = all_f, .n = 10};

static int bad;

static void expect(const char *what, int ok, const char *detail) {
    if (ok) {
        tld_success("%s", what);
    } else {
        fprintf(stderr, "optional: %s: %s\n", what, detail ? detail : ai_error());
        bad = 1;
    }
}

static int same(const char *a, const char *b) { return a && b && !strcmp(a, b); }

/* text checked against t as JSON: the compact result (library memory), NULL when it does
 * not fit */
static const char *as_json(const ai_type *t, const char *text) {
    tld_json_obj *jo = NULL;
    tld_strbuf *b = NULL;
    const char *s = NULL;
    ai__begin();
    if (!ai__unpack(NULL, &jo, t, text, NULL) && !ai__dump(jo, &b, 0)) s = ai__kdup(TLD_STR(b));
    tld_json_obj_free(jo);
    tld_strbuf_free(b);
    return s;
}

static void expect_json(const char *what, const ai_type *t, const char *text, const char *want) {
    const char *s = as_json(t, text);
    expect(what, same(s, want), s);
}

static int fill(struct all *a, const char *text, ai__bag *bag) {
    ai__begin();
    return ai__unpack(a, NULL, all__type(), text, bag);
}

/* text must not fit t, as a struct or as JSON: AI_ESCHEMA with want */
static void expect_misfit(const char *what, const ai_type *t, const char *text, const char *want) {
    union { struct all a; struct none n; struct min m; } u;
    ai__bag bag = {0};
    ai__begin();
    int rc = ai__unpack(&u, NULL, t, text, &bag);
    expect(what, rc && ai_status() == AI_ESCHEMA && strstr(ai_error(), want), rc ? ai_error() : "it fits");
    ai__bag_free(&bag);
    expect(what, !as_json(t, text) && ai_status() == AI_ESCHEMA && strstr(ai_error(), want), ai_error());
}

/* The number of optional members of a that are set; -1 when the value of one that is not
 * set is not zero. */
static int nset(const struct all *a) {
    if ((!a->s.set && a->s.v) || (!a->x.set && a->x.v != 0) || (!a->i.set && a->i.v) || (!a->b.set && a->b.v) ||
        (!a->ss.set && (a->ss.v.n || a->ss.v.v)) || (!a->xs.set && (a->xs.v.n || a->xs.v.v)) ||
        (!a->is.set && (a->is.v.n || a->is.v.v)) || (!a->bs.set && (a->bs.v.n || a->bs.v.v)) ||
        (!a->recs.set && (a->recs.v.n || a->recs.v.v)))
        return -1;
    return a->s.set + a->x.set + a->i.set + a->b.set + a->ss.set + a->xs.set + a->is.set + a->bs.set + a->recs.set;
}

/* each optional member of struct all: a value, the zero or empty value, a wrong type */
static const struct { const char *name, *value, *empty, *wrong; } M[] = {
    {"s", "\"text\"", "\"\"", "5"},
    {"x", "-2.5", "0", "\"1\""},
    {"i", "4294967296", "0", "1.5"},
    {"b", "true", "false", "1"},
    {"ss", "[\"a\",\"b\"]", "[]", "\"a\""},
    {"xs", "[1,0.5]", "[]", "{}"},
    {"is", "[1,2,-3]", "[]", "3"},
    {"bs", "[true,false]", "[]", "true"},
    {"recs", "[{\"id\":7},{\"id\":8,\"note\":\"n\",\"refs\":[1,2]}]", "[]", "{\"id\":7}"},
};
#define NM ((int)(sizeof M / sizeof M[0]))

/* whether member k of M is set in a and has M's value or, with empty, M's empty */
static int has(const struct all *a, int k, int empty) {
    switch (k) {
    case 0: return a->s.set == 1 && same(a->s.v, empty ? "" : "text");
    case 1: return a->x.set == 1 && a->x.v == (empty ? 0 : -2.5);
    case 2: return a->i.set == 1 && a->i.v == (empty ? 0 : 4294967296L);
    case 3: return a->b.set == 1 && a->b.v == !empty;
    case 4: return a->ss.set == 1 && (empty ? !a->ss.v.n && !a->ss.v.v : a->ss.v.n == 2 && same(a->ss.v.v[1], "b"));
    case 5: return a->xs.set == 1 && (empty ? !a->xs.v.n && !a->xs.v.v : a->xs.v.n == 2 && a->xs.v.v[1] == 0.5);
    case 6: return a->is.set == 1 && (empty ? !a->is.v.n && !a->is.v.v : a->is.v.n == 3 && a->is.v.v[2] == -3);
    case 7:
        return a->bs.set == 1 &&
               (empty ? !a->bs.v.n && !a->bs.v.v : a->bs.v.n == 2 && a->bs.v.v[0] == 1 && a->bs.v.v[1] == 0);
    case 8: {
        if (empty) return a->recs.set == 1 && !a->recs.v.n && !a->recs.v.v;
        if (a->recs.set != 1 || a->recs.v.n != 2) return 0;
        const struct rec *r = a->recs.v.v;
        return r[0].id == 7 && !r[0].note.set && !r[0].note.v && !r[0].refs.set && !r[0].refs.v.v && r[1].id == 8 &&
               r[1].note.set && same(r[1].note.v, "n") && r[1].refs.set && r[1].refs.v.n == 2 && r[1].refs.v.v[1] == 2;
    }
    default: return 0;
    }
}

/* {"path":"p", ...} with member k as value */
static const char *reply(int k, const char *value) {
    return ai_fmt("{\"path\":\"p\",\"%s\":%s}", M[k].name, value);
}

/* {"path":"p", ...} with the value of every member but skip (-1: none) */
static const char *reply_all(int skip) {
    const char *s = "{\"path\":\"p\"";
    for (int i = 0; i < NM; i++)
        if (i != skip) s = ai_fmt("%s,\"%s\":%s", s, M[i].name, M[i].value);
    return ai_fmt("%s}", s);
}

static const char *schema_of(const ai_type *t) {
    tld_json_obj *o = ai__schema(t);
    tld_strbuf *b = NULL;
    const char *s = o && !ai__dump(o, &b, 0) ? ai__kdup(TLD_STR(b)) : NULL;
    tld_json_obj_free(o);
    tld_strbuf_free(b);
    return s;
}

static void schemas(void) {
    tld_section("the schema");
    static const char *want =
        "{\"type\":\"object\",\"properties\":{"
        "\"path\":{\"type\":\"string\",\"description\":\"Path\"},"
        "\"s\":{\"type\":\"string\",\"maxLength\":9,\"description\":\"S\"},"
        "\"x\":{\"type\":\"number\",\"description\":\"X\"},"
        "\"i\":{\"type\":\"integer\",\"description\":\"I\"},"
        "\"b\":{\"type\":\"boolean\",\"description\":\"B\"},"
        "\"ss\":{\"type\":\"array\",\"items\":{\"type\":\"string\",\"maxLength\":11},\"maxItems\":2,\"description\":\"SS\"},"
        "\"xs\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"description\":\"XS\"},"
        "\"is\":{\"type\":\"array\",\"items\":{\"type\":\"integer\"},\"description\":\"IS\"},"
        "\"bs\":{\"type\":\"array\",\"items\":{\"type\":\"boolean\"},\"description\":\"BS\"},"
        "\"recs\":{\"type\":\"array\",\"items\":{\"type\":\"object\",\"properties\":{"
        "\"id\":{\"type\":\"integer\",\"description\":\"ID\"},\"note\":{\"type\":\"string\",\"description\":\"Note\"},"
        "\"refs\":{\"type\":\"array\",\"items\":{\"type\":\"integer\"},\"description\":\"Refs\"}},\"required\":[\"id\"]},"
        "\"description\":\"RECS\"}},\"required\":[\"path\"]}";
    const char *s = schema_of(all__type());
    expect("only the other members are required, also in the record of a list", same(s, want), s);
    s = schema_of(&all_t);
    expect("a run-time description with .opt gives the same schema", same(s, want), s);
    s = schema_of(none__type());
    expect("no \"required\" when every member is optional",
           same(s, "{\"type\":\"object\",\"properties\":{\"n\":{\"type\":\"integer\",\"description\":\"N\"},"
                   "\"tag\":{\"type\":\"string\",\"description\":\"T\"}}}"), s);
    s = schema_of(min__type());
    expect("required members keep their order between optional ones", s && strstr(s, "},\"required\":[\"a\",\"z\"]}"), s);
    ai__begin();
    expect("the run-time description is accepted", ai__check_type(&all_t, NULL) == 0, NULL);
}

static void members(void) {
    struct all a;
    ai__bag bag = {0};
    tld_section("no optional member given");
    memset(&a, 0xAA, sizeof a);
    expect("it fits, and all are unset and zero", !fill(&a, "{\"path\":\"p\"}", &bag) && same(a.path, "p") && nset(&a) == 0, NULL);
    ai__bag_free(&bag);
    expect_json("they are not in the JSON", all__type(), "{\"path\":\"p\",\"extra\":1}", "{\"path\":\"p\"}");

    for (int k = 0; k < NM; k++) {
        tld_section("opt: %s", M[k].name);
        const char *t = reply(k, M[k].value);
        expect("given: set, with its value; no other is set", !fill(&a, t, &bag) && nset(&a) == 1 && has(&a, k, 0), NULL);
        ai__bag_free(&bag);
        expect_json("given: in the JSON", all__type(), t, t);
        expect_json("given: in the JSON of a run-time description", &all_t, t, t);

        t = reply(k, M[k].empty);
        expect("zero or empty is a value: set", !fill(&a, t, &bag) && nset(&a) == 1 && has(&a, k, 1), NULL);
        ai__bag_free(&bag);
        expect_json("zero or empty: in the JSON", all__type(), t, t);

        t = reply(k, "null");
        expect("null counts as left out", !fill(&a, t, &bag) && nset(&a) == 0, NULL);
        ai__bag_free(&bag);
        expect_json("null: not in the JSON", all__type(), t, "{\"path\":\"p\"}");

        expect_misfit("a wrong type does not fit", all__type(), reply(k, M[k].wrong),
                      ai_fmt("all.%s has the wrong type", M[k].name));
    }

    tld_section("every optional member given, and all but one");
    const char *t = reply_all(-1);
    int ok = !fill(&a, t, &bag) && nset(&a) == NM;
    for (int k = 0; k < NM; k++) ok = ok && has(&a, k, 0);
    expect("all set, each with its value", ok, NULL);
    ai__bag_free(&bag);
    expect_json("the JSON is the reply", all__type(), t, t);
    for (int skip = 0; skip < NM; skip++) {
        ok = !fill(&a, reply_all(skip), &bag) && nset(&a) == NM - 1;
        for (int k = 0; k < NM; k++) ok = ok && has(&a, k, 0) == (k != skip);
        expect(ai_fmt("all but %s", M[skip].name), ok, NULL);
        ai__bag_free(&bag);
    }
}

static void misfits(void) {
    tld_section("what stays required");
    expect_misfit("a required member missing", all__type(), "{\"i\":1}", "all.path missing or wrong type");
    expect_misfit("a required member null", all__type(), "{\"path\":null}", "all.path missing or wrong type");
    expect_misfit("a required member missing in a record of an optional list", all__type(),
                  "{\"path\":\"p\",\"recs\":[{\"id\":1},{\"note\":\"n\"}]}", "all.recs[1].id missing or wrong type");
    expect_misfit("a wrong optional member in a record of a list", all__type(),
                  "{\"path\":\"p\",\"recs\":[{\"id\":1,\"note\":2}]}", "all.recs[0].note has the wrong type");
    expect_misfit("null as an entry of an optional list", all__type(), "{\"path\":\"p\",\"is\":[1,null]}",
                  "all.is[1] has the wrong type");

    tld_section("bounds hold when the member is given");
#define MIN_J(l, r) "{" l "\"a\":1," r "\"z\":false}"
    struct min m;
    ai__bag bag = {0};
    ai__begin();
    expect("lists with a minimum left out",
           !ai__unpack(&m, NULL, min__type(), MIN_J("", ""), &bag) && !m.l.set && !m.r.set && m.a == 1 && m.z == 0, NULL);
    ai__bag_free(&bag);
    ai__begin();
    expect("inside the bounds",
           !ai__unpack(&m, NULL, min__type(), MIN_J("\"l\":[\"a\",\"b\"],", "\"r\":[{}],"), &bag) && m.l.set &&
               m.l.v.n == 2 && m.r.set && m.r.v.n == 1 && !m.r.v.v[0].n.set, NULL);
    ai__bag_free(&bag);
    expect_json("a record with nothing in it stays an entry", min__type(), MIN_J("", "\"r\":[{\"n\":null}],"),
                "{\"a\":1,\"r\":[{}],\"z\":false}");
    expect_misfit("an empty list below its minimum", min__type(), MIN_J("\"l\":[],", ""), "min.l: 0 entries, at least 2 needed");
    expect_misfit("a list over its maximum", min__type(), MIN_J("", "\"r\":[{},{}],"), "min.r: 2 entries, at most 1 allowed");
    expect_misfit("a string over max_len", all__type(), reply(0, "\"0123456789\""), "all.s: 10 characters, at most 9 allowed");
    expect_misfit("an entry over max_len", all__type(), reply(4, "[\"012345678901\"]"),
                  "all.ss[0]: 12 characters, at most 11 allowed");
#undef MIN_J

    tld_section("only optional members");
    struct none n;
    memset(&n, 0xAA, sizeof n);
    ai__begin();
    expect("{} fits", !ai__unpack(&n, NULL, none__type(), "{}", &bag) && !n.n.set && !n.n.v && !n.tag.set && !n.tag.v, NULL);
    ai__bag_free(&bag);
    expect_json("{} stays {}", none__type(), "{}", "{}");
    expect_json("unknown members alone give {}", none__type(), "{\"x\":1}", "{}");
    static const char *const no_object[] = {"[1]", "[]", "[{\"n\":1}]", "3", "null", "\"n\"", ""};
    for (size_t i = 0; i < sizeof no_object / sizeof no_object[0]; i++)
        expect(ai_fmt("a reply that is not an object: %s", no_object[i]), !as_json(none__type(), no_object[i]), "it fits");

    tld_section("run-time descriptions are checked as before");
    ai_field f1[] = {{.name = "n", .kind = AI_T_int, .max = 3, .opt = 1}};
    ai_field f2[] = {{.name = "r", .kind = AI_T_rec, .of = &rec_t, .opt = 1}};
    ai_type t1 = {.name = "t", .f = f1, .n = 1}, t2 = {.name = "t", .f = f2, .n = 1};
    expect("bounds on an optional number",
           !ai_fill_dyn(&t1, "x") && ai_status() == AI_EARG && strstr(ai_error(), "min and max are for lists"), NULL);
    expect("an optional record that is not a list",
           !ai_fill_dyn(&t2, "x") && ai_status() == AI_EARG && strstr(ai_error(), "needs .list = 1 and .of"), NULL);
}

static void calls(void) {
    tld_section("a tool's arguments");
    ai_chat *c = ai_chat_new(NULL);
    expect("tools", ai_chat_tool(c, "read", "Read", all) == TLD_OK && ai_chat_tool(c, "list", "List", none) == TLD_OK, NULL);
    tld_json_obj *r = NULL;
    ai__begin();
    const char *t = ai__parse("{\"message\":{\"role\":\"assistant\",\"content\":\"\",\"tool_calls\":["
                              "{\"function\":{\"name\":\"read\",\"arguments\":{\"i\":0,\"path\":\"a.c\",\"b\":null}}},"
                              "{\"function\":{\"name\":\"list\",\"arguments\":{}}}]}}", &r)
                        ? NULL : ai__chat_accept(c, r);
    tld_json_obj_free(r);
    expect("a reply that leaves arguments out fits", t && ai_chat_calls(c) == 2, NULL);
    const char *args = ai_chat_call(c, 0).args;
    expect("ai_call.args holds what was given", same(args, "{\"path\":\"a.c\",\"i\":0}"), args);
    args = ai_chat_call(c, 1).args;
    expect("ai_call.args of no arguments is {}", same(args, "{}"), args);
    struct all a;
    struct none n;
    memset(&a, 0xAA, sizeof a);
    memset(&n, 0xAA, sizeof n);
    expect("ai_chat_args: 0 is set, null and missing are not",
           ai_chat_args(c, 0, &a, all) == TLD_OK && a.i.set && !a.i.v && nset(&a) == 1, NULL);
    expect("ai_chat_args: nothing set",
           ai_chat_args(c, 1, &n, none) == TLD_OK && !n.n.set && !n.tag.set && !n.tag.v, NULL);
    ai_msg m = ai_chat_msg(c, 0);
    static const char *want = "[{\"name\":\"read\",\"args\":{\"path\":\"a.c\",\"i\":0}},{\"name\":\"list\",\"args\":{}}]";
    expect("ai_chat_msg gives the calls", same(m.calls, want), m.calls);
    ai_chat *d = ai_chat_new(NULL);
    ai_chat_tool(d, "read", "Read", all);
    ai_chat_tool_dyn(d, "list", "List", none__type());
    expect("ai_chat_assistant restores them",
           ai_chat_assistant(d, m.calls, "%s", "") == TLD_OK && same(ai_chat_msg(d, 0).calls, want), NULL);
    ai_chat_free(d);
    ai_chat_free(c);
}

static int local(void) {
    schemas();
    members();
    misfits();
    calls();
    ai_reset();
    return bad;
}

/* The mock gives every member (given = 1), or only path (given = 0). */
static int mock(int given) {
#define MOCK_REC "{\"id\":1,\"note\":\"mock note\",\"refs\":[1,1]}"
    static const char *all_json =
        "{\"path\":\"mock path\",\"s\":\"mock s\",\"x\":0.1,\"i\":1,\"b\":true,\"ss\":[\"mock ss 1\",\"mock ss 2\"],"
        "\"xs\":[0.1,0.1],\"is\":[1,1],\"bs\":[true,true],\"recs\":[" MOCK_REC "," MOCK_REC "]}";
    struct all a;
    int rc = ai_fill_with(AI_OPTS(.max_retries = AI_I(0)), &a, all, "Read: %s", "x");
    show_call("ai_fill_with", rc == TLD_OK);
    expect("ai_fill", rc == TLD_OK && same(a.path, "mock path") && nset(&a) == (given ? NM : 0), NULL);
    if (given && !bad)
        expect("the values", same(a.s.v, "mock s") && a.x.v == 0.5 && a.i.v == 1 && a.b.v == 1 && a.ss.v.n == 2 &&
                                 same(a.ss.v.v[1], "mock ss 2") && a.recs.v.n == 2 &&
                                 same(a.recs.v.v[1].note.v, "mock note") && a.recs.v.v[1].refs.v.n == 2, NULL);
    const char *j = ai_fill_dyn_with(AI_OPTS(.max_retries = AI_I(0)), &all_t, "Read: %s", "x");
    expect("ai_fill_dyn", same(j, given ? all_json : "{\"path\":\"mock path\"}"), j);

    ai_chat *c = ai_chat_new(AI_OPTS(.max_retries = AI_I(0)));
    struct none n;
    expect("a conversation", ai_chat_tool(c, "read", "Read", all) == TLD_OK && ai_chat_tool(c, "list", "List", none) == TLD_OK &&
                                 ai_chat_user(c, "%s", "Go") == TLD_OK && ai_chat_run(c) && ai_chat_calls(c) == 2, NULL);
    expect("the arguments", ai_chat_args(c, 0, &a, all) == TLD_OK && nset(&a) == (given ? NM : 0) &&
                                ai_chat_args(c, 1, &n, none) == TLD_OK && n.n.set == given && n.tag.set == given, NULL);
    const char *r = NULL;
    if (ai_chat_result(c, 0, "%s", "one") == TLD_OK && ai_chat_result(c, 1, "%s", "two") == TLD_OK) r = ai_chat_run(c);
    expect("the answer", same(r, "Mock answer from tools: read=one; list=two"), r);
    ai_chat_free(c);
    ai_reset();
    return bad;
}

int main(int argc, char **argv) {
    test_init(&argc, argv, "[given|left-out]",
              "With no argument checks optional members, opt(kind), of every kind without a\n"
              "server. With given and left-out, runs ai_fill, ai_fill_dyn and a conversation\n"
              "against tests/ai/mock_ollama.py (needs TLD_AI_HOST); left-out expects a mock\n"
              "started with --required-only.\n"
              "Example: ai-optional");
    const char *m = argc > 1 ? argv[1] : "";
    int r = !strcmp(m, "given") ? mock(1) : !strcmp(m, "left-out") ? mock(0) : local();
    puts(r ? "optional: FAILED" : "optional: ok");
    return r;
}
