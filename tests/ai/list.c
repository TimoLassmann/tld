/* tests/ai/list.c [mock] - list members of AI_STRUCT and of run-time descriptions.
 *
 * With no argument, no server is needed: the schema sent for lists, replies unpacked
 * into a struct and into JSON (lists of each kind, empty lists, records with lists of
 * their own), every way a reply can fail to fit (AI_ESCHEMA with the member named), and
 * descriptions that are refused (AI_EARG), the bounds on a list's length (min, max) and
 * on a string's (max_len).
 * The replies are given as text to the function that checks a server's reply.
 *
 * With "mock", ai_fill and ai_fill_dyn run against tests/ai/mock_ollama.py (TLD_AI_HOST)
 * and must give the same lists; run.sh compares the two requests and runs it again,
 * when the cache must answer.
 *
 * With "retry", the mock was started with --misfit-first 2: its first two replies have
 * empty lists and strings one character over their maxLength. A list with a minimum, and
 * a string with a maximum length, then fail without retries and succeed with them. */
#define TLD_IMPLEMENTATION
#include "tld.h"
#include "test.h"
#include "show.h"
#include <stdio.h>
#include <string.h>

#define TAG(X) X(str, name, "N")
AI_STRUCT(tag, TAG)
#define SMALL(X) X(ints, ids, "IDs") X(list(tag), tags, "Tags")
AI_STRUCT(small, SMALL)

#define ISSUE(X) X(str, title, "One-line summary") X(num, risk, "Risk 0 to 1") \
                 X(strs, tags, "Short tags")
AI_STRUCT(issue, ISSUE)
#define NOTES(X) X(str, summary, "Summary") X(strs, facts, "One fact per entry")      \
                 X(nums, scores, "Scores") X(ints, counts, "Counts")                  \
                 X(bools, flags, "Flags") X(list(issue), issues, "One entry per problem")
AI_STRUCT(notes, NOTES)

#define BOUNDED(X) X(strs, facts, "F", 2, 3) X(ints, ids, "I", 1) X(nums, xs, "X", 0, 2) \
                   X(list(tag), tags, "T", 1, 2) X(bools, any, "A")
AI_STRUCT(bounded, BOUNDED)

#define CARD(X) X(str, title, "T", 0, 0, 5) X(strs, tags, "G", 0, 2, 3) X(num, x, "X")
AI_STRUCT(card, CARD)

static int bad;

static void expect(const char *what, int ok, const char *detail) {
    if (ok) {
        tld_success("%s", what);
    } else {
        fprintf(stderr, "list: %s: %s\n", what, detail ? detail : ai_error());
        bad = 1;
    }
}

/* text must not fit the record t, as a struct or as JSON: AI_ESCHEMA and a message
 * with want; the allocations made for the struct are all in the bag */
static void expect_misfit_of(const ai_type *t, const char *what, const char *text, const char *want) {
    union { struct notes n; struct bounded b; struct card c; } u;
    ai__bag bag = {0};
    ai__begin();
    int rc = ai__unpack(&u, NULL, t, text, &bag);
    expect(what, rc && ai_status() == AI_ESCHEMA && strstr(ai_error(), want) != NULL, ai_error());
    ai__bag_free(&bag);
    tld_json_obj *jo = NULL;
    ai__begin();
    rc = ai__unpack(NULL, &jo, t, text, NULL);
    expect(what, rc && !jo && ai_status() == AI_ESCHEMA && strstr(ai_error(), want) != NULL,
           ai_error());
}

static void expect_misfit(const char *what, const char *text, const char *want) {
    expect_misfit_of(notes__type(), what, text, want);
}

/* text must fit struct bounded, as a struct and as JSON */
static void expect_fit(const char *what, const char *text, int facts, int ids, int xs, int tags) {
    struct bounded b;
    ai__bag bag = {0};
    ai__begin();
    int rc = ai__unpack(&b, NULL, bounded__type(), text, &bag);
    expect(what, !rc && b.facts.n == facts && b.ids.n == ids && b.xs.n == xs && b.tags.n == tags, NULL);
    ai__bag_free(&bag);
    tld_json_obj *jo = NULL;
    ai__begin();
    rc = ai__unpack(NULL, &jo, bounded__type(), text, NULL);
    expect(what, !rc && jo, NULL);
    tld_json_obj_free(jo);
}

/* text must fit struct card, as a struct and as JSON, with title */
static void expect_card(const char *what, const char *text, const char *title) {
    struct card c;
    ai__bag bag = {0};
    ai__begin();
    int rc = ai__unpack(&c, NULL, card__type(), text, &bag);
    expect(what, !rc && !strcmp(c.title, title), rc ? ai_error() : c.title);
    ai__bag_free(&bag);
    tld_json_obj *jo = NULL;
    ai__begin();
    rc = ai__unpack(NULL, &jo, card__type(), text, NULL);
    expect(what, !rc && jo, ai_error());
    tld_json_obj_free(jo);
}

static void expect_earg(const char *what, const ai_type *t, const char *want) {
    const char *j = ai_fill_dyn(t, "x");
    expect(what, !j && ai_status() == AI_EARG && strstr(ai_error(), want) != NULL, ai_error());
}

#define VALID                                                                             \
    "{\"extra\":1,\"issues\":[{\"title\":\"crash\",\"risk\":0.9,\"tags\":[\"a\",\"b\"]}," \
    "{\"tags\":[],\"risk\":1,\"title\":\"currency\",\"more\":[1]}],"                      \
    "\"flags\":[true,false,true],\"counts\":[1,-2,4294967296],\"scores\":[0.5,2],"        \
    "\"facts\":[\"one\",\"two\",\"three\"],\"summary\":\"s\"}"

static int local(void) {
    tld_section("the schema of list members");
    tld_json_obj *sch = ai__schema(small__type());
    tld_strbuf *txt = NULL;
    int rc = !sch || ai__dump(sch, &txt, 0);
    static const char *want_schema =
        "{\"type\":\"object\",\"properties\":{"
        "\"ids\":{\"type\":\"array\",\"items\":{\"type\":\"integer\"},\"description\":\"IDs\"},"
        "\"tags\":{\"type\":\"array\",\"items\":{\"type\":\"object\",\"properties\":{"
        "\"name\":{\"type\":\"string\",\"description\":\"N\"}},\"required\":[\"name\"]},"
        "\"description\":\"Tags\"}},\"required\":[\"ids\",\"tags\"]}";
    expect("AI_STRUCT lists: array schemas with items", !rc && !strcmp(TLD_STR(txt), want_schema),
           rc ? "no schema" : TLD_STR(txt));
    ai_field tf[] = {{.name = "name", .kind = AI_T_str, .desc = "N"}};
    ai_type tt = {.name = "tag", .f = tf, .n = 1};
    ai_field sf[] = {{.name = "ids", .kind = AI_T_int, .list = 1, .desc = "IDs"},
                     {.name = "tags", .kind = AI_T_rec, .list = 1, .of = &tt, .desc = "Tags"}};
    ai_type st = {.name = "small", .f = sf, .n = 2};
    tld_json_obj *dsch = ai__schema(&st);
    tld_strbuf *dtxt = NULL;
    rc = !dsch || ai__dump(dsch, &dtxt, 0);
    expect("a run-time description gives the same schema",
           !rc && !strcmp(TLD_STR(dtxt), want_schema), rc ? "no schema" : TLD_STR(dtxt));
    tld_json_obj_free(sch);
    tld_json_obj_free(dsch);
    tld_strbuf_free(txt);
    tld_strbuf_free(dtxt);

    tld_section("a reply that fits");
    struct notes n;
    ai__bag bag = {0};
    ai__begin();
    rc = ai__unpack(&n, NULL, notes__type(), VALID, &bag);
    expect("unpacks into the struct", rc == 0, NULL);
    if (!rc) {
        expect("strs", n.facts.n == 3 && !strcmp(n.facts.v[0], "one") && !strcmp(n.facts.v[2], "three"), "values differ");
        expect("nums (an integer is a number)", n.scores.n == 2 && n.scores.v[0] == 0.5 && n.scores.v[1] == 2, "values differ");
        expect("ints (also beyond 32 bits)",
               n.counts.n == 3 && n.counts.v[0] == 1 && n.counts.v[1] == -2 && n.counts.v[2] == 4294967296L, "values differ");
        expect("bools", n.flags.n == 3 && n.flags.v[0] == 1 && n.flags.v[1] == 0 && n.flags.v[2] == 1, "values differ");
        expect("list of records",
               n.issues.n == 2 && !strcmp(n.issues.v[0].title, "crash") && n.issues.v[0].risk == 0.9 &&
                   !strcmp(n.issues.v[1].title, "currency") && n.issues.v[1].risk == 1, "values differ");
        expect("a list inside a record of a list",
               n.issues.v[0].tags.n == 2 && !strcmp(n.issues.v[0].tags.v[1], "b"), "values differ");
        expect("an empty list is n 0 and v NULL", n.issues.v[1].tags.n == 0 && n.issues.v[1].tags.v == NULL, "not empty");
        expect("a scalar next to lists", n.summary && !strcmp(n.summary, "s"), "values differ");
    }
    ai__bag_free(&bag);

    tld_json_obj *jo = NULL;
    tld_strbuf *jt = NULL;
    ai__begin();
    rc = ai__unpack(NULL, &jo, notes__type(), VALID, NULL) || ai__dump(jo, &jt, 0);
    static const char *want_json =
        "{\"summary\":\"s\",\"facts\":[\"one\",\"two\",\"three\"],\"scores\":[0.5,2],"
        "\"counts\":[1,-2,4294967296],\"flags\":[true,false,true],"
        "\"issues\":[{\"title\":\"crash\",\"risk\":0.9,\"tags\":[\"a\",\"b\"]},"
        "{\"title\":\"currency\",\"risk\":1,\"tags\":[]}]}";
    expect("as JSON: the described members only, in the described order",
           !rc && !strcmp(TLD_STR(jt), want_json), rc ? ai_error() : TLD_STR(jt));
    tld_json_obj_free(jo);
    tld_strbuf_free(jt);

    ai__begin();
    rc = ai__unpack(&n, NULL, notes__type(),
                    "{\"summary\":\"\",\"facts\":[],\"scores\":[],\"counts\":[],\"flags\":[],\"issues\":[]}", &bag);
    expect("every list empty", !rc && !n.facts.n && !n.facts.v && !n.scores.n && !n.counts.n &&
                                   !n.flags.n && !n.issues.n && !n.issues.v, NULL);
    ai__bag_free(&bag);

    tld_section("replies that do not fit name the member");
#define REST "\"scores\":[],\"counts\":[],\"flags\":[],\"issues\":[]}"
    expect_misfit("a list is missing", "{\"summary\":\"s\"," REST, "notes.facts missing or wrong type");
    expect_misfit("a list is a string", "{\"summary\":\"s\",\"facts\":\"one\"," REST, "notes.facts missing or wrong type");
    expect_misfit("a list is null", "{\"summary\":\"s\",\"facts\":null," REST, "notes.facts missing or wrong type");
    expect_misfit("a list is an object", "{\"summary\":\"s\",\"facts\":{\"a\":1}," REST, "notes.facts missing or wrong type");
    expect_misfit("a number in a list of strings", "{\"summary\":\"s\",\"facts\":[\"a\",\"b\",3]," REST, "notes.facts[2] has the wrong type");
    expect_misfit("null in a list of strings", "{\"summary\":\"s\",\"facts\":[null]," REST, "notes.facts[0] has the wrong type");
    expect_misfit("a list in a list of strings", "{\"summary\":\"s\",\"facts\":[[\"a\"]]," REST, "notes.facts[0] has the wrong type");
#undef REST
#define HEAD "{\"summary\":\"s\",\"facts\":[\"a\"],"
    expect_misfit("a string in a list of numbers", HEAD "\"scores\":[1,\"x\"],\"counts\":[],\"flags\":[],\"issues\":[]}", "notes.scores[1] has the wrong type");
    expect_misfit("a fraction in a list of integers", HEAD "\"scores\":[],\"counts\":[1.5],\"flags\":[],\"issues\":[]}", "notes.counts[0] has the wrong type");
    expect_misfit("a number in a list of booleans", HEAD "\"scores\":[],\"counts\":[],\"flags\":[true,1],\"issues\":[]}", "notes.flags[1] has the wrong type");
    expect_misfit("a string in a list of records", HEAD "\"scores\":[],\"counts\":[],\"flags\":[],\"issues\":[\"x\"]}", "notes.issues[0] is not an object");
    expect_misfit("a record in a list lacks a member",
                  HEAD "\"scores\":[],\"counts\":[],\"flags\":[],\"issues\":[{\"title\":\"a\",\"risk\":1,\"tags\":[]},{\"title\":\"b\",\"tags\":[]}]}",
                  "notes.issues[1].risk missing or wrong type");
    expect_misfit("a wrong value in a list inside a record of a list",
                  HEAD "\"scores\":[],\"counts\":[],\"flags\":[],\"issues\":[{\"title\":\"a\",\"risk\":1,\"tags\":[\"t\",7]}]}",
                  "notes.issues[0].tags[1] has the wrong type");
#undef HEAD

    tld_section("descriptions that are refused");
    ai_field no_list[] = {{.name = "r", .kind = AI_T_rec, .of = &tt}};
    ai_field no_of[] = {{.name = "r", .kind = AI_T_rec, .list = 1}};
    ai_type t_no_list = {.name = "t", .f = no_list, .n = 1}, t_no_of = {.name = "t", .f = no_of, .n = 1};
    expect_earg("a record member that is not a list", &t_no_list, "needs .list = 1 and .of");
    expect_earg("a list of records without .of", &t_no_of, "needs .list = 1 and .of");
    ai_field self_f[1];
    ai_type self = {.name = "self", .f = self_f, .n = 1};
    self_f[0] = (ai_field){.name = "kids", .kind = AI_T_rec, .list = 1, .of = &self};
    expect_earg("a record that contains itself", &self, "cannot contain itself");
    ai_field a_f[1], b_f[1];
    ai_type ta = {.name = "a", .f = a_f, .n = 1}, tb = {.name = "b", .f = b_f, .n = 1};
    a_f[0] = (ai_field){.name = "bs", .kind = AI_T_rec, .list = 1, .of = &tb};
    b_f[0] = (ai_field){.name = "as", .kind = AI_T_rec, .list = 1, .of = &ta};
    expect_earg("two records that contain each other", &ta, "cannot contain itself");
    ai_field dot[] = {{.name = "a.b", .kind = AI_T_str}};
    ai_type t_dot = {.name = "inner", .f = dot, .n = 1}, t_empty = {.name = "inner", .f = dot, .n = 0};
    ai_field of_dot[] = {{.name = "l", .kind = AI_T_rec, .list = 1, .of = &t_dot}};
    ai_field of_empty[] = {{.name = "l", .kind = AI_T_rec, .list = 1, .of = &t_empty}};
    ai_type t_of_dot = {.name = "t", .f = of_dot, .n = 1}, t_of_empty = {.name = "t", .f = of_empty, .n = 1};
    expect_earg("a bad member name in the record of a list", &t_of_dot, "bad member name");
    expect_earg("a record of a list without members", &t_of_empty, "no members");
    ai_field twice[] = {{.name = "x", .kind = AI_T_rec, .list = 1, .of = &tt},
                        {.name = "y", .kind = AI_T_rec, .list = 1, .of = &tt}};
    ai_type t_twice = {.name = "t", .f = twice, .n = 2};
    ai__begin();
    expect("one record used by two lists is accepted", ai__check_type(&t_twice, NULL) == 0, NULL);

    tld_section("bounds on the length of a list");
    sch = ai__schema(bounded__type());
    txt = NULL;
    rc = !sch || ai__dump(sch, &txt, 0);
    static const char *want_bounded =
        "{\"type\":\"object\",\"properties\":{"
        "\"facts\":{\"type\":\"array\",\"items\":{\"type\":\"string\"},\"minItems\":2,\"maxItems\":3,\"description\":\"F\"},"
        "\"ids\":{\"type\":\"array\",\"items\":{\"type\":\"integer\"},\"minItems\":1,\"description\":\"I\"},"
        "\"xs\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"maxItems\":2,\"description\":\"X\"},"
        "\"tags\":{\"type\":\"array\",\"items\":{\"type\":\"object\",\"properties\":{"
        "\"name\":{\"type\":\"string\",\"description\":\"N\"}},\"required\":[\"name\"]},"
        "\"minItems\":1,\"maxItems\":2,\"description\":\"T\"},"
        "\"any\":{\"type\":\"array\",\"items\":{\"type\":\"boolean\"},\"description\":\"A\"}},"
        "\"required\":[\"facts\",\"ids\",\"xs\",\"tags\",\"any\"]}";
    expect("the schema carries minItems and maxItems, only where set",
           !rc && !strcmp(TLD_STR(txt), want_bounded), rc ? "no schema" : TLD_STR(txt));
    ai_field bf[] = {{.name = "facts", .kind = AI_T_str, .list = 1, .min = 2, .max = 3, .desc = "F"},
                     {.name = "ids", .kind = AI_T_int, .list = 1, .min = 1, .desc = "I"},
                     {.name = "xs", .kind = AI_T_num, .list = 1, .max = 2, .desc = "X"},
                     {.name = "tags", .kind = AI_T_rec, .list = 1, .of = &tt, .min = 1, .max = 2, .desc = "T"},
                     {.name = "any", .kind = AI_T_bool, .list = 1, .desc = "A"}};
    ai_type bt = {.name = "bounded", .f = bf, .n = 5};
    dsch = ai__schema(&bt);
    dtxt = NULL;
    rc = !dsch || ai__dump(dsch, &dtxt, 0);
    expect("a run-time description with .min and .max gives the same schema",
           !rc && !strcmp(TLD_STR(dtxt), want_bounded), rc ? "no schema" : TLD_STR(dtxt));
    ai__begin();
    expect("the run-time description is accepted", ai__check_type(&bt, NULL) == 0, NULL);
    tld_json_obj_free(sch);
    tld_json_obj_free(dsch);
    tld_strbuf_free(txt);
    tld_strbuf_free(dtxt);

#define T1 "[{\"name\":\"a\"}]"
#define T2 "[{\"name\":\"a\"},{\"name\":\"b\"}]"
#define T3 "[{\"name\":\"a\"},{\"name\":\"b\"},{\"name\":\"c\"}]"
#define BJ(facts, ids, xs, tags) \
    "{\"facts\":" facts ",\"ids\":" ids ",\"xs\":" xs ",\"tags\":" tags ",\"any\":[]}"
    expect_fit("every list at its minimum", BJ("[\"a\",\"b\"]", "[1]", "[]", T1), 2, 1, 0, 1);
    expect_fit("every list at its maximum", BJ("[\"a\",\"b\",\"c\"]", "[1,2,3,4,5,6,7]", "[1,2]", T2), 3, 7, 2, 2);
    expect_misfit_of(bounded__type(), "one entry short of min", BJ("[\"a\"]", "[1]", "[]", T1), "bounded.facts: 1 entries, at least 2 needed");
    expect_misfit_of(bounded__type(), "one entry over max", BJ("[\"a\",\"b\",\"c\",\"d\"]", "[1]", "[]", T1), "bounded.facts: 4 entries, at most 3 allowed");
    expect_misfit_of(bounded__type(), "empty where min is 1", BJ("[\"a\",\"b\"]", "[]", "[]", T1), "bounded.ids: 0 entries, at least 1 needed");
    expect_misfit_of(bounded__type(), "over a max without a min", BJ("[\"a\",\"b\"]", "[1]", "[1,2,3]", T1), "bounded.xs: 3 entries, at most 2 allowed");
    expect_misfit_of(bounded__type(), "a list of records below min", BJ("[\"a\",\"b\"]", "[1]", "[]", "[]"), "bounded.tags: 0 entries, at least 1 needed");
    expect_misfit_of(bounded__type(), "a list of records over max", BJ("[\"a\",\"b\"]", "[1]", "[]", T3), "bounded.tags: 3 entries, at most 2 allowed");
#undef BJ
#undef T1
#undef T2
#undef T3

    ai_field neg_min[] = {{.name = "l", .kind = AI_T_str, .list = 1, .min = -1}};
    ai_field neg_max[] = {{.name = "l", .kind = AI_T_str, .list = 1, .max = -1}};
    ai_field min_gt[] = {{.name = "l", .kind = AI_T_str, .list = 1, .min = 3, .max = 2}};
    ai_field on_scalar[] = {{.name = "s", .kind = AI_T_str, .max = 2}};
    ai_field on_scalar2[] = {{.name = "s", .kind = AI_T_num, .min = 1}};
    ai_type t_neg_min = {.name = "t", .f = neg_min, .n = 1}, t_neg_max = {.name = "t", .f = neg_max, .n = 1},
            t_min_gt = {.name = "t", .f = min_gt, .n = 1}, t_on_scalar = {.name = "t", .f = on_scalar, .n = 1},
            t_on_scalar2 = {.name = "inner", .f = on_scalar2, .n = 1};
    ai_field of_scalar2[] = {{.name = "l", .kind = AI_T_rec, .list = 1, .of = &t_on_scalar2}};
    ai_type t_of_scalar2 = {.name = "t", .f = of_scalar2, .n = 1};
    expect_earg("a negative min", &t_neg_min, "0 <= min <= max");
    expect_earg("a negative max", &t_neg_max, "0 <= min <= max");
    expect_earg("min above max", &t_min_gt, "0 <= min <= max");
    expect_earg("max on a member that is not a list", &t_on_scalar, "min and max are for lists");
    expect_earg("min on a member that is not a list, in the record of a list", &t_of_scalar2, "min and max are for lists");
    ai_field eq[] = {{.name = "l", .kind = AI_T_str, .list = 1, .min = 2, .max = 2}};
    ai_type t_eq = {.name = "t", .f = eq, .n = 1};
    ai__begin();
    expect("min equal to max is accepted", ai__check_type(&t_eq, NULL) == 0, NULL);

    tld_section("the length of a string (max_len)");
    sch = ai__schema(card__type());
    txt = NULL;
    rc = !sch || ai__dump(sch, &txt, 0);
    static const char *want_card =
        "{\"type\":\"object\",\"properties\":{"
        "\"title\":{\"type\":\"string\",\"maxLength\":5,\"description\":\"T\"},"
        "\"tags\":{\"type\":\"array\",\"items\":{\"type\":\"string\",\"maxLength\":3},"
        "\"maxItems\":2,\"description\":\"G\"},"
        "\"x\":{\"type\":\"number\",\"description\":\"X\"}},"
        "\"required\":[\"title\",\"tags\",\"x\"]}";
    expect("the schema carries maxLength on a string and in the items of a list of strings",
           !rc && !strcmp(TLD_STR(txt), want_card), rc ? "no schema" : TLD_STR(txt));
    ai_field cf[] = {{.name = "title", .kind = AI_T_str, .max_len = 5, .desc = "T"},
                     {.name = "tags", .kind = AI_T_str, .list = 1, .max = 2, .max_len = 3, .desc = "G"},
                     {.name = "x", .kind = AI_T_num, .desc = "X"}};
    ai_type ct = {.name = "card", .f = cf, .n = 3};
    dsch = ai__schema(&ct);
    dtxt = NULL;
    rc = !dsch || ai__dump(dsch, &dtxt, 0);
    expect("a run-time description with .max_len gives the same schema",
           !rc && !strcmp(TLD_STR(dtxt), want_card), rc ? "no schema" : TLD_STR(dtxt));
    ai__begin();
    expect("the run-time description is accepted", ai__check_type(&ct, NULL) == 0, NULL);
    tld_json_obj_free(sch);
    tld_json_obj_free(dsch);
    tld_strbuf_free(txt);
    tld_strbuf_free(dtxt);

#define CJ(title, tags) "{\"title\":" title ",\"tags\":" tags ",\"x\":1}"
#define E5 "\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9"
    expect_card("a string at max_len", CJ("\"abcde\"", "[\"abc\"]"), "abcde");
    expect_card("characters, not bytes: 5 of two bytes each", CJ("\"" E5 "\"", "[]"), E5);
    expect_card("an escape is one character: \\u00e9 and \\n",
                CJ("\"\\u00e9\\u00e9\\n\\u00e9\\u00e9\"", "[]"), "\xc3\xa9\xc3\xa9\n\xc3\xa9\xc3\xa9");
    expect_card("an empty string", CJ("\"\"", "[\"\"]"), "");
    expect_misfit_of(card__type(), "one character over max_len", CJ("\"abcdef\"", "[]"),
                     "card.title: 6 characters, at most 5 allowed");
    expect_misfit_of(card__type(), "one two-byte character over max_len", CJ("\"" E5 "\xc3\xa9\"", "[]"),
                     "card.title: 6 characters, at most 5 allowed");
    expect_misfit_of(card__type(), "an entry of a list of strings over max_len",
                     CJ("\"a\"", "[\"abc\",\"abcd\"]"), "card.tags[1]: 4 characters, at most 3 allowed");
    expect_misfit_of(card__type(), "a number where a bounded string belongs", CJ("7", "[]"),
                     "card.title missing or wrong type");
#undef E5
#undef CJ

    ai_field len_neg[] = {{.name = "s", .kind = AI_T_str, .max_len = -1}};
    ai_field len_num[] = {{.name = "s", .kind = AI_T_num, .max_len = 3}};
    ai_field len_ints[] = {{.name = "l", .kind = AI_T_int, .list = 1, .max_len = 3}};
    ai_field len_rec[] = {{.name = "l", .kind = AI_T_rec, .list = 1, .of = &tt, .max_len = 3}};
    ai_type t_len_neg = {.name = "t", .f = len_neg, .n = 1}, t_len_num = {.name = "t", .f = len_num, .n = 1},
            t_len_ints = {.name = "t", .f = len_ints, .n = 1}, t_len_rec = {.name = "t", .f = len_rec, .n = 1},
            t_len_inner = {.name = "inner", .f = len_num, .n = 1};
    ai_field of_len[] = {{.name = "l", .kind = AI_T_rec, .list = 1, .of = &t_len_inner}};
    ai_type t_of_len = {.name = "t", .f = of_len, .n = 1};
    expect_earg("a negative max_len", &t_len_neg, "0 <= max_len");
    expect_earg("max_len on a number", &t_len_num, "max_len is for strings");
    expect_earg("max_len on a list of integers", &t_len_ints, "max_len is for strings");
    expect_earg("max_len on a list of records", &t_len_rec, "max_len is for strings");
    expect_earg("max_len on a number, in the record of a list", &t_of_len, "max_len is for strings");
    return bad;
}

static int mock(void) {
    static const char *TICKET = "The app crashes on start and the invoice shows the wrong currency.";
    tld_section("ai_fill with list members");
    struct notes n;
    int rc = ai_fill(&n, notes, "Read this ticket:\n%s", TICKET);
    show_call("ai_fill", rc == TLD_OK);
    expect("ai_fill fills the lists",
           rc == TLD_OK && n.facts.n == 2 && !strcmp(n.facts.v[0], "mock facts 1") &&
               !strcmp(n.facts.v[1], "mock facts 2") && n.scores.n == 2 && n.counts.n == 2 &&
               n.counts.v[1] == 1 && n.flags.n == 2 && n.flags.v[0] == 1 && n.issues.n == 2 &&
               !strcmp(n.issues.v[1].title, "mock title") && n.issues.v[0].tags.n == 2 &&
               !strcmp(n.issues.v[0].tags.v[1], "mock tags 2"),
           NULL);

    ai_field isf[] = {{.name = "title", .kind = AI_T_str, .desc = "One-line summary"},
                      {.name = "risk", .kind = AI_T_num, .desc = "Risk 0 to 1"},
                      {.name = "tags", .kind = AI_T_str, .list = 1, .desc = "Short tags"}};
    ai_type ist = {.name = "issue", .f = isf, .n = 3};
    ai_field nf[] = {{.name = "summary", .kind = AI_T_str, .desc = "Summary"},
                     {.name = "facts", .kind = AI_T_str, .list = 1, .desc = "One fact per entry"},
                     {.name = "scores", .kind = AI_T_num, .list = 1, .desc = "Scores"},
                     {.name = "counts", .kind = AI_T_int, .list = 1, .desc = "Counts"},
                     {.name = "flags", .kind = AI_T_bool, .list = 1, .desc = "Flags"},
                     {.name = "issues", .kind = AI_T_rec, .list = 1, .of = &ist, .desc = "One entry per problem"}};
    ai_type nt = {.name = "notes", .f = nf, .n = 6};
    const char *j = ai_fill_dyn(&nt, "Read this ticket:\n%s", TICKET);
    show_call("ai_fill_dyn", j != NULL);
    expect("ai_fill_dyn returns the lists as JSON",
           j && !strcmp(j, "{\"summary\":\"mock summary\",\"facts\":[\"mock facts 1\",\"mock facts 2\"],"
                           "\"scores\":[0.1,0.1],\"counts\":[1,1],\"flags\":[true,true],"
                           "\"issues\":[{\"title\":\"mock title\",\"risk\":0.1,\"tags\":[\"mock tags 1\",\"mock tags 2\"]},"
                           "{\"title\":\"mock title\",\"risk\":0.1,\"tags\":[\"mock tags 1\",\"mock tags 2\"]}]}"),
           j);
    double p = j ? ai_yesno("Is a crash reported?", j) : -1;
    expect("the JSON is accepted as the state of a decision", p >= 0, NULL);
    ai_reset();
    return bad;
}

/* The mock's first two replies have empty lists (--misfit-first 2). */
static int retry(void) {
    tld_section("a list below its minimum is retried");
    struct bounded b;
    int rc = ai_fill_with(AI_OPTS(.max_retries = AI_I(0)), &b, bounded, "Read: %s", "x");
    show_call("ai_fill_with, no retries", rc == TLD_OK);
    expect("without retries the short list fails with AI_ESCHEMA and a zeroed struct",
           rc == TLD_FAIL && ai_status() == AI_ESCHEMA && strstr(ai_error(), "bounded.facts: 0 entries, at least 2 needed") &&
               !b.facts.n && !b.facts.v && !b.tags.v,
           ai_error());
    rc = ai_fill(&b, bounded, "Read: %s", "x");
    show_call("ai_fill", rc == TLD_OK);
    expect("with retries the second reply fits: lists inside their bounds",
           rc == TLD_OK && b.facts.n == 2 && b.ids.n == 2 && b.xs.n == 2 && b.tags.n == 2 && b.any.n == 2, NULL);
    ai_reset();
    return bad;
}

/* The mock's first two replies have strings one character over maxLength
 * (--misfit-first 2), as a model that repeats a character would write them. */
static int retry_len(void) {
    tld_section("a string over max_len is retried");
    struct card c;
    int rc = ai_fill_with(AI_OPTS(.max_retries = AI_I(0)), &c, card, "Read: %s", "x");
    show_call("ai_fill_with, no retries", rc == TLD_OK);
    expect("without retries the long string fails with AI_ESCHEMA and a zeroed struct",
           rc == TLD_FAIL && ai_status() == AI_ESCHEMA &&
               strstr(ai_error(), "card.title: 6 characters, at most 5 allowed") && !c.title,
           ai_error());
    rc = ai_fill(&c, card, "Read: %s", "x");
    show_call("ai_fill", rc == TLD_OK);
    expect("with retries the second reply fits: strings cut to max_len",
           rc == TLD_OK && !strcmp(c.title, "mock ") && c.tags.n == 2 && !strcmp(c.tags.v[0], "moc"), NULL);
    ai_reset();
    return bad;
}

int main(int argc, char **argv) {
    test_init(&argc, argv, "[mock|retry|retry-len]",
              "With no argument checks list members without a server: schemas, replies that fit\n"
              "and replies that do not, refused descriptions. With mock, runs ai_fill and\n"
              "ai_fill_dyn with lists against tests/ai/mock_ollama.py (needs TLD_AI_HOST); with\n"
              "retry and retry-len, expects a mock started with --misfit-first 2.\n"
              "Example: ai-list");
    const char *m = argc > 1 ? argv[1] : "";
    int r = !strcmp(m, "mock") ? mock() : !strcmp(m, "retry") ? retry() : !strcmp(m, "retry-len") ? retry_len() : local();
    puts(r ? "list: FAILED" : "list: ok");
    return r;
}
