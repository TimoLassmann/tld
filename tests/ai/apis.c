/* tests/ai/apis.c EXPECTED [MAX_SECONDS] - calls every API that needs the server and
 * checks that each returns its failure value with ai_status() == EXPECTED (a name such
 * as AI_ENOSERVER), and that the whole run takes at most MAX_SECONDS (default 3). */
#define _POSIX_C_SOURCE 200809L
#define TLD_IMPLEMENTATION
#include "tld.h"
#include "test.h"
#include "status_name.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

#define T2(X) X(alpha, "First") X(beta, "Second")
AI_CHOICE(pick, "Which one?", T2)
#define L6(X) X(l0, "None") X(l1, "Very low") X(l2, "Low") X(l3, "Mid") X(l4, "High") \
              X(l5, "Very high")
AI_SCALE(level, "How much?", L6)
#define F(X) X(str, title, "Title") X(int, n, "Count")
AI_STRUCT(rec, F)

static int bad;
static const char *want;

static void check(const char *api, int failed) {
    const char *got = status_name(ai_status());
    int ok = failed && !strcmp(got, want) && ai_error()[0];
    printf("%s  %-18s %s: %s\n", ok ? "ok  " : "BAD ", api, got, ai_error());
    if (ok) tld_success("%s fails with %s", api, got);
    else tld_kv("unexpected", "%s: %s (wanted %s)", api, got, want);
    if (!ok) bad = 1;
}

int main(int argc, char **argv) {
    test_init_keep(&argc, argv, "EXPECTED_STATUS [MAX_SECONDS]",
                   "Calls every ai_ function that needs a server and checks that each fails with\n"
                   "ai_status() == EXPECTED_STATUS (a name such as AI_ENOSERVER) within MAX_SECONDS\n"
                   "(default 3). Driven by tests/ai/run.sh against a closed port or an https host.\n"
                   "Example: TLD_AI_HOST=http://127.0.0.1:9 ai-apis AI_ENOSERVER 3");
    if (argc < 2) {
        fprintf(stderr, "usage: apis EXPECTED_STATUS [MAX_SECONDS]\n");
        return 2;
    }
    want = argv[1];
    tld_section("every API must fail with %s", want);
    double max = argc > 2 ? atof(argv[2]) : 3.0;
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    const ai_opts *o = AI_OPTS(.temperature = AI_F(0));
    const char *texts[] = {"a", "b"};
    struct rec r;
    ai_field df[] = {{.name = "title", .kind = AI_T_str, .desc = "Title"}};
    ai_type dt = {.name = "rec", .f = df, .n = 1};
    ai_label dl[] = {{"alpha", "First"}, {"beta", "Second"}};
    ai_labels dc = {.name = "pick", .question = "Which one?", .labels = dl, .n = 2};
    ai_label sl[] = {{"l0", "None"}, {"l1", "Very low"}, {"l2", "Low"}, {"l3", "Mid"},
                     {"l4", "High"}, {"l5", "Very high"}};
    ai_labels ds = {.name = "level", .question = "How much?", .labels = sl, .n = 6};

    check("ai_text", ai_text("hello %d", 1) == NULL);
    check("ai_text_with", ai_text_with(o, "hello") == NULL);
    check("ai_yesno", ai_yesno("Yes?", "state") == -1);
    check("ai_yesno_with", ai_yesno_with(o, "Yes?", "state") == -1);
    check("ai_fill", ai_fill(&r, rec, "Make %s", "one") == TLD_FAIL && !r.title && !r.n);
    check("ai_fill_with", ai_fill_with(AI_OPTS(.max_retries = AI_I(0)), &r, rec, "x") == TLD_FAIL);
    check("ai_choose", !ai_choose(pick, "state").ok);
    check("ai_choose_with", !ai_choose_with(o, pick, "state").ok);
    check("ai_rate", !ai_rate(level, "state").ok);
    check("ai_rate_with", !ai_rate_with(o, level, "state").ok);
    check("ai_fill_dyn", ai_fill_dyn(&dt, "Make %s", "one") == NULL);
    check("ai_fill_dyn_with", ai_fill_dyn_with(o, &dt, "x") == NULL);
    check("ai_choose_dyn", !ai_choose_dyn(&dc, "state").ok);
    check("ai_choose_dyn_with", !ai_choose_dyn_with(o, &dc, "state").ok);
    check("ai_rate_dyn", !ai_rate_dyn(&ds, "state").ok);
    check("ai_rate_dyn_with", !ai_rate_dyn_with(o, &ds, "state").ok);
    check("ai_embed", ai_embed("text").x == NULL);
    check("ai_embed_with", ai_embed_with(o, "text").x == NULL);
    check("ai_embed_all", ai_embed_all(texts, 2).x == NULL);
    check("ai_embed_all_with", ai_embed_all_with(o, texts, 2).x == NULL);
    ai_chat *ch = ai_chat_new(o);
    ai_chat_tool(ch, "rec", "Make a record", rec);
    ai_chat_user(ch, "hello");
    check("ai_chat_run", ai_chat_run(ch) == NULL && ai_chat_calls(ch) == 0);
    ai_chat_free(ch);

    clock_gettime(CLOCK_MONOTONIC, &t1);
    double s = (double)(t1.tv_sec - t0.tv_sec) + (double)(t1.tv_nsec - t0.tv_nsec) / 1e9;
    printf("%s  all calls took %.2f s (limit %.1f)\n", s <= max ? "ok  " : "BAD ", s, max);
    return bad || s > max;
}
