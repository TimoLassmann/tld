/* tests/ai/compile_use.c - TU 2 of 2: declarations only, every macro expanded. */
#include "tld.h"

#define TEAM(X) X(red, "Red team") X(blue, "Blue team")
AI_CHOICE(team, "Which team?", TEAM)
#define SIZE(X) X(small, "Small") X(large, "Large")
AI_SCALE(size, "How big?", SIZE)
#define FIX(X) X(str, title, "Title") X(num, risk, "Risk") X(int, n, "N") X(bool, b, "B")
AI_STRUCT(fix, FIX)
#define NOTES(X) X(strs, facts, "Facts", 1, 3, 100) X(str, t, "T", 0, 0, 20) X(nums, xs, "X", 2) X(ints, ns, "N", 0, 4) X(bools, bs, "B") \
                 X(list(fix), fixes, "Fixes", 0, 2)
AI_STRUCT(notes, NOTES)
#define OPTS(X) X(opt(str), s, "S", 0, 0, 9) X(opt(num), x, "X") X(opt(int), i, "I") X(opt(bool), b, "B")       \
                X(opt(strs), ss, "SS", 1, 3, 9) X(opt(nums), xs, "XS") X(opt(ints), is, "IS") X(opt(bools), bs, "BS") \
                X(opt(list(fix)), fixes, "Fixes", 0, 2)
AI_STRUCT(opts, OPTS)

static int on_text(void *arg, const char *piece) { return arg == NULL || !*piece; }

int compile_use(void) {
    float a[3] = {1, 0, 0}, b[6] = {1, 0, 0, 0, 1, 0};
    ai_vec q = {3, a};
    ai_vecs m = {2, 3, b};
    int idx[2];
    double sc[2];
    if (ai_nearest(q, m, 2, idx, sc) != 2 || idx[0] != 0) return 1;
    if (ai_cosine(q, ai_row(m, 1)) != 0) return 1;
    struct fix f;
    ai_chat *ch = ai_chat_new(AI_OPTS(.max_retries = AI_I(0)));
    if (ai_chat_tool(ch, "fix", "Propose a fix", fix) != TLD_OK || ai_chat_user(ch, "%s", "x") != TLD_OK ||
        ai_chat_run(ch) || ai_status() != AI_ENOSERVER || ai_chat_calls(ch) || ai_chat_call(ch, 0).name ||
        ai_chat_args(ch, 0, &f, fix) == TLD_OK || ai_chat_result(ch, 0, "%s", "r") == TLD_OK ||
        ai_chat_assistant(ch, NULL, "%s", "a") != TLD_OK || ai_chat_len(ch) != 2 || !ai_chat_msg(ch, 1).role ||
        ai_chat_msg(ch, 1).calls)
        return 1;
    ai_chat_free(ch);
    ai_text_fn piece = on_text;
    if (ai_text_with(AI_OPTS(.on_text = piece, .on_text_arg = &f), "%s", "x") || ai_status() == AI_ECANCEL) return 1;
    struct team_answer t = ai_choose_with(AI_OPTS(.seed = AI_I(1)), team, "s");
    struct size_answer z = ai_rate(size, "s");
    int r = ai_fill_with(AI_OPTS(.max_retries = AI_I(0)), &f, fix, "%s", "x");
    struct notes nt;
    struct fix_list fl = {0};
    if (ai_fill(&nt, notes, "%s", "x") == TLD_OK || nt.facts.n || nt.facts.v || nt.xs.v || nt.ns.v ||
        nt.bs.v || nt.fixes.n || nt.fixes.v || fl.n)
        return 1;
    struct opts op;
    if (ai_fill(&op, opts, "%s", "x") == TLD_OK || op.s.set || op.x.set || op.i.set || op.b.set || op.ss.set ||
        op.xs.set || op.is.set || op.bs.set || op.fixes.set || op.fixes.v.v)
        return 1;
    ai_i whole = op.i; /* the types a program can name */
    ai_f real = op.x;
    ai_s text = op.s;
    ai_b flag = op.b;
    if (whole.set || real.set || text.v || flag.v) return 1;
    const ai_info *li = ai_last();
    if (team_count != 2 || strcmp(team_name(blue), "blue") || team_name(2)[0] || team_name(-1)[0]) return 1;
    if (size_count != 2 || strcmp(size_name(z.level), "small")) return 1;
    return (t.ok || z.ok || r == TLD_OK || !li || ai_status() != AI_ENOSERVER) ? 1 : 0;
}
