/* tests/cloud/batch.h - the groups of cloud-test about batches, included by cloud.c.
 *
 * A "step" is a process of its own, as a program that is run again, which finds only the batch file and
 * the cache of the one before. Steps can be killed in the middle of a write or of a request. What the
 * mock counts is the point of most of this: it must never have made two batches for one. */
#ifndef CLOUD_BATCH_H
#define CLOUD_BATCH_H

#define MADE() log_count("\"made\"")
#define CREATIONS() log_count("\"path\": \"/v1/messages/batches\", \"key\": true, \"version\": \"2026-10-21\", \"body\": \"{")
#define HAIKU .model = "anthropic/claude-haiku-4-5"

static char bdir[300], bpath[340];

/* A new directory for the files of this group, and its own cache. */
static void batch_dir(void) {
    const char *tmp = getenv("CLOUD_DIR") ? getenv("CLOUD_DIR") : getenv("TMPDIR");
    char db[340];
    snprintf(bdir, sizeof bdir, "%s/tld-batch.XXXXXX", tmp && *tmp ? tmp : "/tmp");
    if (!mkdtemp(bdir)) exit(9);
    snprintf(bpath, sizeof bpath, "%s/a.batch", bdir);
    snprintf(db, sizeof db, "%s/cache", bdir);
    setenv("TLD_AI_DB", db, 1);
}
static void batch_clean(void) {
    char cmd[400];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", bdir);
    if (!bad && system(cmd)) bad = 1;
}
/* Run fn as a process of its own. Returns its wait status; a check that failed there fails here. */
static int step(void (*fn)(void)) {
    int st = 0;
    fflush(stdout);
    pid_t p = fork();
    if (!p) {
        alarm(120);
        fn();
        fflush(stdout);
        _exit(bad);
    }
    if (p < 0 || waitpid(p, &st, 0) != p) exit(9);
    if (WIFSIGNALED(st) || WEXITSTATUS(st) == 1) bad = 1;
    if (WIFSIGNALED(st)) printf("BAD   a step was ended by signal %d\n", WTERMSIG(st));
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
static char *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) exit(9);
    fseek(f, 0, SEEK_END);
    *n = (size_t)ftell(f);
    char *s = calloc(1, *n + 1);
    rewind(f);
    if (fread(s, 1, *n, f) != *n) exit(9);
    fclose(f);
    return s;
}
static void spit(const char *path, const char *s, size_t n) {
    FILE *f = fopen(path, "wb");
    if (!f || fwrite(s, 1, n, f) != n || fclose(f)) exit(9);
}
/* Make the submissions in the batch file so many seconds older. */
static void age(long seconds) {
    size_t n;
    char *s = slurp(bpath, &n), num[32];
    static const char *const names[] = {"\"at\":", "\"until\":"};
    for (int k = 0; k < 2; k++)
        for (char *p = s; (p = strstr(p, names[k]));) {
            p += strlen(names[k]);
            snprintf(num, sizeof num, "%010ld", strtol(p, NULL, 10) - seconds);
            memcpy(p, num, 10);
        }
    spit(bpath, s, n);
    free(s);
}
static int counts_are(const ai_batch_counts *c, int queued, int sent, int unknown, int done, int fail) {
    int ok = c->queued == queued && c->sent == sent && c->unknown == unknown && c->done == done && c->failed == fail &&
             c->total == queued + sent + unknown + done + fail;
    if (!ok) printf("      queued %d sent %d unknown %d done %d failed %d total %d\n", c->queued, c->sent, c->unknown, c->done, c->failed, c->total);
    return ok;
}
static ai_batch_counts counts(ai_batch *b) { return ai__batch_count(b); }

/* ---- without a server ---- */

#define OPENED "{\"t\":\"open\",\"v\":1}\n"
#define ADD(i, key, more) "{\"t\":\"add\",\"i\":" #i ",\"key\":\"" key "\",\"digest\":\"backend:anthropic\",\"model\":\"anthropic/claude-opus-5-6\",\"endpoint\":\"/api/chat\"" more ",\"request\":{\"model\":\"m\"}}\n"
#define SENDING(c, i) "{\"t\":\"sending\",\"chunk\":\"" c "\",\"provider\":\"anthropic\",\"base\":\"https://x\",\"at\":1798912345,\"until\":1798912645,\"i\":" i "}\n"
#define C1 "00000000000000c1"
#define C2 "00000000000000c2"
static void g_batch_file(void) {
    static const char whole[] = OPENED ADD(0, "00000000000000aa#1", "") ADD(1, "00000000000000aa#2", ",\"type\":\"fix\"")
        ADD(2, "00000000000000ab#1", ",\"reply\":{\"message\":{\"content\":\"old\"},\"usage\":{\"cost_usd\":5}}") ADD(3, "00000000000000ac#1", "")
        SENDING(C1, "[0,1]") "{\"t\":\"sent\",\"chunk\":\"" C1 "\",\"id\":\"b_1\"}\n" SENDING(C2, "[3]") "{\"t\":\"notsent\",\"chunk\":\"" C2 "\",\"why\":\"HTTP 400\"}\n"
        "{\"t\":\"result\",\"i\":1,\"reply\":{\"error\":\"no\"}}\n"
        "{\"t\":\"result\",\"i\":0,\"reply\":{\"message\":{\"content\":\"caf\303\251\"},\"prompt_eval_count\":9,\"eval_count\":3,\"usage\":{\"cost_usd\":0.25}}}\n"
        "{\"t\":\"ended\",\"chunk\":\"" C1 "\"}\n{\"t\":\"again\",\"i\":0,\"key\":\"00000000000000aa#3\"}\n" SENDING("00000000000000c3", "[0,3]");
    size_t n = sizeof whole - 1;
    batch_dir();
    spit(bpath, whole, n);
    ai_batch *b = ai_batch_open(bpath);
    ai_batch_counts c = counts(b);
    expect(b && counts_are(&c, 0, 0, 2, 1, 1) && c.cost.set && near(c.cost.v, 0.25), "a file with every kind of line");
    expect(eq(ai_batch_get(b, 2), "old") && ai_last()->from_cache && ai_last()->cost.v == 0, "an answer that was in the cache cost nothing");
    expect(failed(ai_batch_get(b, 1), AI_EHTTP, "anthropic: no"), "a failure: %s", ai_error());
    expect(failed(ai_batch_get(b, 0), AI_EARG, "no answer yet"), "%s", ai_error());
    expect(!ai_batch_open(bpath) && ai_status() == AI_EIO && has(ai_error(), "open already"), "a second handle: %s", ai_error());
    ai_batch_close(b);
    b = ai_batch_open(bpath);
    expect(b != NULL, "closing unlocks it");
    ai_batch_close(b);

    int opened = 0, cut = 0;
    for (size_t k = 0; k <= n; k++) {
        size_t got = 0;
        spit(bpath, whole, k);
        ai_batch *x = ai_batch_open(bpath);
        char *now = slurp(bpath, &got);
        opened += x != NULL;
        /* what is left is the whole lines, or a new file */
        cut += x && (got == sizeof OPENED - 1 ? !strcmp(now, OPENED) : got <= k && !memcmp(now, whole, got) && now[got - 1] == '\n' && k - got < 400);
        ai_batch_close(x);
        free(now);
    }
    expect(opened == (int)n + 1 && cut == (int)n + 1, "cut off at any of its %zu bytes, the lines before count", n);

    int refused = 0, lines = 0, same = 0;
    for (size_t at = sizeof OPENED - 1; at < n;) { /* each line but the first: gone wrong */
        size_t len = (size_t)((const char *)memchr(whole + at, '\n', n - at) - whole) + 1 - at, got = 0;
        static const char *const wrong[] = {"{\"t\":\"novel\"}", "{\"t\":\"add\",\"i\":0", "", "7"};
        for (int w = 0; w < 4; w++, lines++) {
            char *s = malloc(n + 64), *now;
            memcpy(s, whole, at);
            size_t m = at + (size_t)snprintf(s + at, 64, "%s\n", wrong[w]);
            memcpy(s + m, whole + at + len, n - at - len);
            m += n - at - len;
            spit(bpath, s, m);
            test_expect_errors();
            refused += !ai_batch_open(bpath) && ai_status() == AI_EPARSE && has(ai_error(), "damaged");
            test_expect_errors_end();
            now = slurp(bpath, &got);
            same += got == m && !memcmp(now, s, m);
            free(now);
            free(s);
        }
        at += len;
    }
    expect(refused == lines && same == lines, "a damaged line: AI_EPARSE, and the file is left alone (%d of %d): %s", refused, lines, ai_error());
    static const char *const senseless[] = {
        ADD(1, "00000000000000aa#1", ""), ADD(0, "aa#1", ""), ADD(0, "00000000000000aa#0", ""), ADD(0, "00000000000000aa", ""), ADD(0, "00000000000000aa#99999999999", ""),
        SENDING(C1, "[0]"), ADD(0, "00000000000000aa#1", "") SENDING(C1, "[]"), ADD(0, "00000000000000aa#1", "") SENDING(C1, "[0,0]"), ADD(0, "00000000000000aa#1", "") SENDING("c1", "[0]"),
        ADD(0, "00000000000000aa#1", "") "{\"t\":\"result\",\"i\":0,\"reply\":{}}\n", ADD(0, "00000000000000aa#1", "") "{\"t\":\"again\",\"i\":0,\"key\":\"00000000000000aa#2\"}\n",
        ADD(0, "00000000000000aa#1", "") SENDING(C1, "[0]") "{\"t\":\"sent\",\"chunk\":\"" C1 "\",\"id\":\"../../x\"}\n",
        ADD(0, "00000000000000aa#1", "") SENDING(C1, "[0]") "{\"t\":\"sent\",\"chunk\":\"" C2 "\",\"id\":\"b\"}\n",
        ADD(0, "00000000000000aa#1", "") SENDING(C1, "[0]") "{\"t\":\"ended\",\"chunk\":\"" C1 "\"}\n",
        ADD(0, "00000000000000aa#1", "") SENDING(C1, "[0]") "{\"t\":\"sent\",\"chunk\":\"" C1 "\",\"id\":\"b\"}\n{\"t\":\"notsent\",\"chunk\":\"" C1 "\"}\n"};
    for (size_t i = 0; i < sizeof senseless / sizeof *senseless; i++) {
        char *s = malloc(strlen(senseless[i]) + 64);
        size_t m = (size_t)sprintf(s, OPENED "%s", senseless[i]);
        spit(bpath, s, m);
        expect(!ai_batch_open(bpath) && ai_status() == AI_EPARSE, "lines that make no sense (%zu): %s", i, ai_error());
        free(s);
    }
    static const char *const other[] = {"not a batch file\n", "{\"t\":\"open\",\"v\":2}\n", "{}", "{\"key\":\"00\"}\n{\"t\":\"open\",\"v\":1}\n"};
    for (size_t i = 0; i < sizeof other / sizeof *other; i++) {
        size_t got;
        spit(bpath, other[i], strlen(other[i]));
        expect(!ai_batch_open(bpath) && ai_status() == AI_EARG, "another kind of file: %s", ai_error());
        char *now = slurp(bpath, &got);
        expect(eq(now, other[i]), "is left alone");
        free(now);
    }
    unlink(bpath);
    umask(0);
    struct stat st;
    b = ai_batch_open(bpath);
    expect(b && !stat(bpath, &st) && (st.st_mode & 0777) == 0600, "a new file is for its owner only");
    fflush(stdout);
    pid_t p = fork();
    if (!p) _exit(ai_batch_submit(b) == TLD_FAIL && ai_status() == AI_EARG && has(ai_error(), "parent") ? (ai_batch_close(b), 0) : 1);
    int ws = 1;
    waitpid(p, &ws, 0);
    expect(ws == 0 && !ai_batch_open(bpath), "a child process cannot use it, nor unlock it");
    ai_batch_close(b);
    expect(!ai_batch_open(NULL) && ai_status() == AI_EARG && !ai_batch_open("") && ai_status() == AI_EARG && !ai_batch_open(bdir) && ai_status() == AI_EIO &&
               !ai_batch_open("/no/such/dir/x") && ai_status() == AI_EIO, "no path, a directory, a directory that is not there: %s", ai_error());
    ai_batch_close(NULL);

    /* the clock of the provider */
    static const struct { const char *s; int64_t t; } times[] = {{"1970-01-01T00:00:00Z", 0}, {"2024-02-29T12:34:56.789Z", 1709210096}, {"2024-09-24T18:37:24.100435Z", 1727203044},
        {"2027-01-02T00:00:00Z", 1798848000}, {"2000-03-01T00:00:00Z", 951868800}, {"yesterday", -1}, {"2024-13-01T00:00:00Z", -1}, {NULL, -1}};
    for (size_t i = 0; i < sizeof times / sizeof *times; i++) expect(ai__an_time(times[i].s) == times[i].t, "time %s", times[i].s ? times[i].s : "NULL");
    batch_clean();
}

static void g_batch_args(void) { /* what is refused before anything is sent */
    batch_dir();
    ai_batch *b = ai_batch_open(bpath);
    expect(ai_batch_text(b, AI_OPTS(OPUS), "Hi") == -1 && ai_status() == AI_EARG && has(ai_error(), "backend"), "before ai_cloud_use: %s", ai_error());
    expect(ai_cloud_use("anthropic", NULL) == TLD_OK, "ai_cloud_use");
    expect(ai_batch_text(b, AI_OPTS(.model = "llama"), "Hi") == -1 && ai_status() == AI_EARG, "a local model: %s", ai_error());
    expect(ai_backend("mine", ai__cloud_send, NULL) == TLD_OK && ai_batch_text(b, AI_OPTS(.model = "mine/a"), "Hi") == -1 && ai_status() == AI_EARG && has(ai_error(), "no batches"), "a backend without batches: %s", ai_error());
    expect(ai_batch_text(b, AI_OPTS(OPUS, .temperature = AI_F(0)), "Hi") == -1 && ai_status() == AI_EARG && has(ai_error(), "anthropic: ") && has(ai_error(), "temperature"), "%s", ai_error());
    expect(ai_batch_text(b, AI_OPTS(OPUS, .num_predict = AI_I(0)), "Hi") == -1 && ai_status() == AI_EARG, "%s", ai_error());
    expect(ai_batch_text(b, AI_OPTS(OPUS, .on_text = join), "Hi") == -1 && ai_status() == AI_EARG && has(ai_error(), "on_text"), "%s", ai_error());
    expect(ai_batch_text(b, AI_OPTS(.model = "anthropic/"), "Hi") == -1 && ai_status() == AI_ENOMODEL, "%s", ai_error());
    expect((ai_batch_text)(b, AI_OPTS(OPUS), NULL) == -1 && ai_status() == AI_EARG && ai_batch_text(NULL, AI_OPTS(OPUS), "Hi") == -1 && ai_status() == AI_EARG &&
               ai__batch_fill(b, AI_OPTS(OPUS), NULL, "Hi") == -1 && ai_status() == AI_EARG, "NULL");
    ai_batch_counts c = {0};
    expect(ai_batch_collect(b, &c) == TLD_OK && counts_are(&c, 0, 0, 0, 0, 0) && c.cost.v == 0 && ai_batch_submit(b) == TLD_OK && ai_batch_wait(b, 9, NULL) == TLD_OK, "none of these is in the file");
    int i = ai_batch_text(b, AI_OPTS(OPUS), "Hi"), j = ai_batch_fill(b, AI_OPTS(OPUS), fix, "Hi");
    struct fix f = {.risk = 3};
    expect(i == 0 && j == 1 && ai_batch_text(b, AI_OPTS(OPUS), "Hi") == 2, "numbers from 0, also for the same request again");
    expect(!ai_batch_get(b, 0) && ai_status() == AI_EARG && has(ai_error(), "queued"), "%s", ai_error());
    expect(!ai_batch_get(b, 3) && ai_status() == AI_EARG && !ai_batch_get(b, -1) && ai_status() == AI_EARG && !ai_batch_get(NULL, 0) && ai_status() == AI_EARG, "no such request");
    expect(ai_batch_get_fill(b, 1, &f, fix) == TLD_FAIL && ai_status() == AI_EARG && f.risk == 0, "%s", ai_error());
    expect(ai_batch_again(b, 0) == TLD_FAIL && ai_status() == AI_EARG && ai_batch_again(b, 9) == TLD_FAIL, "%s", ai_error());
    double t0 = ai__cloud_now();
    expect(ai_batch_wait(b, 60, &c) == TLD_FAIL && ai_status() == AI_EARG && has(ai_error(), "ai_batch_submit") && ai__cloud_now() - t0 < 5, "waiting for what was not sent: %s", ai_error());
    unsetenv("ANTHROPIC_API_KEY");
    expect(ai_batch_submit(b) == TLD_FAIL && ai_status() == AI_EAUTH && (c = counts(b), counts_are(&c, 3, 0, 0, 0, 0)), "without a key all stay queued: %s", ai_error());
    expect(ai_batch_submit(NULL) == TLD_FAIL && ai_batch_collect(NULL, &c) == TLD_FAIL && c.total == 0 && ai_batch_wait(NULL, 1, &c) == TLD_FAIL && ai_batch_cancel(NULL) == TLD_FAIL && ai_batch_again(NULL, 0) == TLD_FAIL && ai_status() == AI_EARG, "a NULL batch");
    ai_batch_close(b);
    batch_clean();
}

/* ---- against the mock ---- */

#define MISFIT "Fix it [misfit 1] [usage 1000000 0 0 0 0]"
/* The program that is run again and again: text, structs, the same question twice, a shared system prompt. */
static ai_batch *program(const char *more) {
    ai_batch *b = ai_batch_open(bpath);
    int ok = b != NULL;
    for (int i = 0; i < 4; i++) ok = ok && ai_batch_text(b, AI_OPTS(OPUS), "Number %d [say n%d] [usage 1000000 100000 0 0 0]%s", i, i, more) == i;
    ok = ok && ai_batch_fill(b, AI_OPTS(OPUS, .think = "high"), fix, "Propose a fix") == 4;
    ok = ok && ai_batch_fill(b, AI_OPTS(OPUS), fix, "%s", MISFIT) == 5;
    ok = ok && ai_batch_text(b, AI_OPTS(OPUS), "Same") == 6 && ai_batch_text(b, AI_OPTS(OPUS), "Same") == 7;
    ok = ok && ai_batch_text(b, AI_OPTS(OPUS, .system = "Be brief.", .prompt_cache = "1h"), "Hello") == 8;
    expect(ok, "nine requests with their numbers");
    return b;
}
static void first_run(void) {
    ai_batch *b = program(" [slow 2]");
    ai_batch_counts c = {0};
    expect(ai_batch_submit(b) == TLD_OK && ai_batch_collect(b, &c) == TLD_OK && counts_are(&c, 0, 9, 0, 0, 0), "submitted, in progress");
    expect(failed(ai_batch_get(b, 0), AI_EARG, "at the provider"), "%s", ai_error());
    expect(ai_batch_wait(b, 0.2, &c) == TLD_FAIL && ai_status() == AI_EHTTP && has(ai_error(), "goes on"), "%s", ai_error());
    expect(ai_total().requests == 0, "nothing is counted yet");
    /* the program ends without closing it */
}
static void second_run(void) {
    ai_batch *b = program(" [slow 2]");
    ai_batch_counts c = {0};
    expect(ai_batch_submit(b) == TLD_OK && MADE() == 1, "run again, it sends nothing");
    expect(ai_batch_wait(b, 30, &c) == TLD_OK && counts_are(&c, 0, 0, 0, 9, 0) && c.cost.set, "all are answered");
    int ok = 1;
    for (int i = 0; i < 4; i++) {
        ok &= eq(ai_batch_get(b, i), ai_fmt("n%d", i)) && ai_last()->prompt_tokens == 1000000 && near(ai_last()->cost.v, (4 + 2) / 2.) && !ai_last()->from_cache;
    }
    expect(ok, "each request has its own answer, at half the price: $%.2f", ai_last()->cost.v);
    struct fix f;
    struct issue is;
    expect(ai_batch_get_fill(b, 4, &f, fix) == TLD_OK && eq(f.title, "text") && f.risk == 0.5 && ai_last()->thinking, "a struct");
    expect(has(ai_batch_get(b, 4), "\"title\""), "as its JSON text");
    expect(ai_batch_get_fill(b, 4, &is, issue) == TLD_FAIL && ai_status() == AI_EARG && ai_batch_get_fill(b, 0, &f, fix) == TLD_FAIL && ai_status() == AI_EARG, "%s", ai_error());
    expect(ai_batch_get_fill(b, 5, &f, fix) == TLD_FAIL && ai_status() == AI_ESCHEMA && !f.title && near(ai_last()->cost.v, 2), "one that does not fit, paid for: %s", ai_error());
    ai_totals t = ai_total();
    expect(t.requests == 9 && t.failed == 0 && t.unpriced == 0 && near(t.cost, c.cost.v) && t.cost > 14 && t.cost < 14.01, "counted once, at half the price: $%.4f", t.cost);
    expect(ai_batch_collect(b, &c) == TLD_OK && ai_batch_wait(b, 5, &c) == TLD_OK && ai_total().requests == 9, "and not again");
    expect(eq(ASK("Number 1 [say n1] [usage 1000000 100000 0 0 0] [slow 2]"), "n1") && ai_last()->from_cache, "an ordinary call in this process replays it");
    ai_batch_close(b);
}
static void third_run(void) { /* everything from the cache: no key, no server */
    int before = REQUESTS();
    key_env(NULL, NULL);
    struct fix f;
    int ok = 1;
    for (int i = 0; i < 4; i++) ok &= eq(ASK("Number %d [say n%d] [usage 1000000 100000 0 0 0]%s", i, i, " [slow 2]"), ai_fmt("n%d", i)) && ai_last()->from_cache && ai_last()->cost.v == 0;
    expect(ok && ai_fill_with(AI_OPTS(OPUS, .think = "high"), &f, fix, "Propose a fix") == TLD_OK && eq(f.title, "text") && ASK("Same") && ASK("Same") &&
               ai_text_with(AI_OPTS(OPUS, .system = "Be brief.", .prompt_cache = "1h"), "Hello"), "ordinary calls replay the answers");
    expect(REQUESTS() == before && ai_total().requests == 0 && ai_total().replays == 8 && ai_total().cost == 0, "without a request or a cost");
    setenv("ANTHROPIC_API_KEY", KEY, 1);
    expect(ai_fill_with(AI_OPTS(OPUS), &f, fix, "%s", MISFIT) == TLD_OK && ai_total().requests == 1 && near(ai_last()->cost.v, 4), "after the misfit ai_fill asks again, at the full price");
    ai_batch *b = program(" [slow 2]");
    ai_batch_counts c = {0};
    expect(ai_batch_collect(b, &c) == TLD_OK && counts_are(&c, 0, 0, 0, 9, 0) && REQUESTS() == before + 1 && near(c.cost.v, 14) == 0 && c.cost.v > 14 && eq(ai_batch_get(b, 3), "n3"), "the file has them too");
    expect(ai_batch_again(b, 5) == TLD_OK && (c = counts(b), counts_are(&c, 1, 0, 0, 8, 0)) && failed(ai_batch_get(b, 5), AI_EARG, "queued"), "the misfit is queued again");
    ai_batch_close(b);
}
static void fourth_run(void) {
    ai_batch *b = program(" [slow 2]");
    ai_batch_counts c = {0};
    struct fix f;
    expect(ai_batch_submit(b) == TLD_OK && ai_batch_wait(b, 30, &c) == TLD_OK && counts_are(&c, 0, 0, 0, 9, 0) && MADE() == 2 && ai_total().requests == 1, "and sent alone");
    expect(ai_batch_get_fill(b, 5, &f, fix) == TLD_OK && c.cost.v > 16, "now it fits; both attempts cost: $%.4f", c.cost.v);
    expect(ai_batch_text(b, AI_OPTS(OPUS), "Same") == 9, "a third one of the same");
    expect(ai_batch_text(b, AI_OPTS(OPUS, .system = "Be brief."), "Number 1 more") == 10 && ai_batch_text(b, AI_OPTS(OPUS, .fresh = 1), "Same") == 11, "others");
    ai_batch_close(b);
    /* a file of its own, and answers that the cache has: nothing to send */
    snprintf(bpath, sizeof bpath, "%s/b.batch", bdir);
    b = ai_batch_open(bpath);
    int n = MADE();
    expect(ai_batch_text(b, AI_OPTS(OPUS), "Same") == 0 && ai_batch_text(b, AI_OPTS(OPUS), "Same") == 1 && (c = counts(b), counts_are(&c, 0, 0, 0, 2, 0)) && c.cost.v == 0 &&
               ai_batch_get(b, 1) && ai_last()->from_cache, "what the cache has is done at once, for nothing");
    expect(ai_batch_text(b, AI_OPTS(OPUS, .fresh = 1), "Same") == 2 && (c = counts(b), counts_are(&c, 1, 0, 0, 2, 0)) && ai_batch_submit(b) == TLD_OK && MADE() == n + 1, ".fresh asks again");
    ai_batch_close(b);
}
static void g_batch(void) {
    batch_dir();
    expect(setup(), "ai_cloud_use");
    step(first_run);
    step(second_run);
    step(third_run);
    step(fourth_run);
    expect(log_count("203.0.113.1") == 0, "results_url is not followed");
    tld_json_obj *b = log_body(0);
    const tld_json_obj *last = ai__cj_isobj(ai__cj_arr(b, "requests")->v[8]);
    char *s = text_of(ai__cj_obj(last, "params"));
    expect(eq(s, "{\"model\":\"claude-opus-5-6\",\"max_tokens\":16000,\"system\":[{\"type\":\"text\",\"text\":\"Be brief.\",\"cache_control\":{\"type\":\"ephemeral\",\"ttl\":\"1h\"}}],"
                 "\"messages\":[{\"role\":\"user\",\"content\":[{\"type\":\"text\",\"text\":\"Hello\"}]}]}"), "the request is the one of the ordinary call, with its cache mark");
    if (bad) printf("      %s\n", s);
    free(s);
    tld_json_obj_free(b);
    batch_clean();
}

/* Every way in which a request can end, in one batch. */
static void g_batch_mixed(void) {
    static const struct { const char *marks; int status; const char *text, *why; double cost; } c[] = {
        {"[say a]", AI_OK, "a", "", .5}, {"[errored invalid_request_error]", AI_EARG, NULL, "invalid_request_error: It went wrong", 0}, {"[errored api_error]", AI_EHTTP, NULL, "api_error", 0},
        {"[errored overloaded_error]", AI_ELIMIT, NULL, "overloaded_error", 0}, {"[expired]", AI_EHTTP, NULL, "expired", 0}, {"[canceled]", AI_ECANCEL, NULL, "cancelled", 0},
        {"[stop refusal] [category bio]", AI_EREFUSED, NULL, "(bio)", .5}, {"[stop refusal] [category cyber]", AI_EREFUSED, NULL, "(cyber)", 0},
        {"[stop max_tokens]", AI_ELENGTH, NULL, "num_predict", .5}, {"[say caf\303\251 \360\237\230\200]", AI_OK, "caf\303\251 \360\237\230\200", "", .5}, {"[empty]", AI_OK, "", "", .5}, {"[say z]", AI_OK, "z", "", .5}};
    enum { N = sizeof c / sizeof *c };
    batch_dir();
    expect(setup(), "ai_cloud_use");
    ai_batch *b = ai_batch_open(bpath);
    ai_batch_counts n = {0};
    int ok = 1;
    for (int i = 0; i < N; i++) ok &= ai_batch_text(b, AI_OPTS(HAIKU), "%d %s [usage 1000000 0 0 0 0]", i, c[i].marks) == i;
    expect(ok && ai_batch_submit(b) == TLD_OK && ai_batch_wait(b, 20, &n) == TLD_OK && counts_are(&n, 0, 0, 0, 4, 8) && near(n.cost.v, 3), "twelve requests: $%.2f", n.cost.v);
    for (int i = 0; i < N; i++) {
        const char *r = ai_batch_get(b, i);
        expect(eq(r, c[i].text) && ai_status() == c[i].status && has(ai_error(), c[i].why) && (!c[i].cost || near(ai_last()->cost.v, c[i].cost)), "%s: %s %s", c[i].marks, status_name(ai_status()), ai_error());
    }
    ai_totals t = ai_total();
    expect(t.requests == 12 && t.failed == 8 && near(t.cost, 3) && t.unpriced == 0, "in the totals once: %ld, %ld failed, $%.2f", t.requests, t.failed, t.cost);
    int before = REQUESTS();
    expect(ai_text_with(AI_OPTS(HAIKU), "4 [expired] [usage 1000000 0 0 0 0]") && REQUESTS() == before + 1, "a failure is not in the cache");
    expect(ai_batch_again(b, 4) == TLD_OK && ai_batch_again(b, 0) == TLD_OK && ai_batch_again(b, 4) == TLD_FAIL && ai_status() == AI_EARG && b->e[4].n == 1 && b->e[0].n == 2, "again: a failure keeps its key, an answer does not");
    expect(ai_batch_submit(b) == TLD_OK && ai_batch_wait(b, 20, &n) == TLD_OK && counts_are(&n, 0, 0, 0, 4, 8) && near(n.cost.v, 3.5) && MADE() == 2, "the two alone are sent again");

    int i = ai_batch_text(b, AI_OPTS(HAIKU), "no result [none]"), j = ai_batch_text(b, AI_OPTS(HAIKU), "U+0000 [nul]"), k = ai_batch_text(b, AI_OPTS(HAIKU), "fine");
    test_expect_errors();
    expect(ai_batch_submit(b) == TLD_OK && ai_batch_wait(b, 20, &n) == TLD_OK && counts_are(&n, 0, 0, 0, 5, 10) && !n.cost.set, "results that are missing or cannot be read: their cost is not known");
    test_expect_errors_end();
    expect(failed(ai_batch_get(b, i), AI_EHTTP, "without an answer") && failed(ai_batch_get(b, j), AI_EHTTP, "may be charged") && ai_batch_get(b, k), "fail, and the others do not: %s", ai_error());
    i = ai_batch_text(b, AI_OPTS(.model = "anthropic/claude-unpriced-9"), "Hi");
    expect(ai_batch_submit(b) == TLD_OK && ai_batch_wait(b, 20, NULL) == TLD_OK && ai_batch_get(b, i) && !ai_last()->cost.set && ai_total().unpriced == 1, "a model without a price");
    i = ai_batch_text(b, AI_OPTS(HAIKU), "late [archived]");
    expect(ai_batch_submit(b) == TLD_OK && ai_batch_wait(b, 20, NULL) == TLD_OK && failed(ai_batch_get(b, i), AI_EHTTP, "no longer"), "%s", ai_error());
    i = ai_batch_text(b, AI_OPTS(.model = "anthropic/claude-nope"), "Hi");
    expect(ai_batch_submit(b) == TLD_OK && ai_batch_wait(b, 20, NULL) == TLD_OK && failed(ai_batch_get(b, i), AI_ENOMODEL, "claude-nope"), "%s", ai_error());
    ai_batch_close(b);
    batch_clean();
}

static void g_batch_cancel(void) {
    batch_dir();
    expect(setup(), "ai_cloud_use");
    ai_batch *b = ai_batch_open(bpath);
    ai_batch_counts c = {0};
    for (int i = 0; i < 3; i++) ai_batch_text(b, AI_OPTS(OPUS), "%d [slow 60] %s", i, i == 1 ? "[begun]" : "");
    expect(ai_batch_submit(b) == TLD_OK && ai_batch_cancel(b) == TLD_OK && (c = counts(b), counts_are(&c, 0, 3, 0, 0, 0)), "cancelled, and not over yet");
    expect(ai_batch_wait(b, 20, &c) == TLD_OK && counts_are(&c, 0, 0, 0, 1, 2) && ai_batch_get(b, 1) && failed(ai_batch_get(b, 0), AI_ECANCEL, "cancelled"), "what had begun still came: %s", ai_error());
    expect(ai_batch_cancel(b) == TLD_OK, "nothing to cancel");

    /* results that end too early: what came is kept, and the rest comes the next time */
    ai_total_reset();
    for (int i = 0; i < 5; i++) ai_batch_text(b, AI_OPTS(OPUS), "%d [short 2] [usage 1000000 0 0 0 0]", i);
    expect(ai_batch_submit(b) == TLD_OK && ai_batch_collect(b, &c) == TLD_FAIL && ai_status() == AI_EHTTP && !has(ai_error(), "charged") && c.sent == 3, "the connection breaks in the results: %s", ai_error());
    expect(ai_batch_collect(b, &c) == TLD_OK && counts_are(&c, 0, 0, 0, 6, 2) && ai_total().requests == 5 && near(ai_total().cost, 10), "the next time the rest: $%.2f", ai_total().cost);

    /* a batch that was sent to another place stays there: the key goes where the program says */
    ai_batch_text(b, AI_OPTS(OPUS), "Hi [slow 1]");
    expect(ai_batch_submit(b) == TLD_OK && ai_cloud_use("anthropic", &(ai_cloud_config){.base_url = "http://127.0.0.1:9"}) == TLD_OK && ai_batch_collect(b, NULL) == TLD_FAIL && ai_status() == AI_EARG, "%s", ai_error());
    expect(setup() && ai_batch_wait(b, 20, NULL) == TLD_OK, "back again");
    /* a batch that the provider does not know */
    ai_batch_text(b, AI_OPTS(OPUS), "Hi again");
    expect(ai_batch_submit(b) == TLD_OK, "one more");
    snprintf(b->c[b->nc - 1].id, 128, "msgbatch_other");
    double t0 = ai__cloud_now();
    expect(ai_batch_wait(b, 20, &c) == TLD_FAIL && ai_status() == AI_EHTTP && has(ai_error(), "workspace") && c.sent == 1 && ai__cloud_now() - t0 < 5, "%s", ai_error());
    b->c[b->nc - 1].at -= 30 * 86400;
    expect(ai_batch_collect(b, &c) == TLD_OK && c.sent == 0 && failed(ai_batch_get(b, c.total - 1), AI_EHTTP, "no longer"), "after 29 days: %s", ai_error());
    ai_batch_close(b);
    batch_clean();
}

/* ---- interrupted submissions ---- */

static const char *lost_marks; /* of the request that loses the connection */
static void ask_lost(void) {
    ai_batch *b = ai_batch_open(bpath);
    ai_batch_counts c = {0};
    expect(ai_batch_text(b, AI_OPTS(OPUS), "One %s", lost_marks) == 0 && ai_batch_text(b, AI_OPTS(OPUS), "Two [say 2]") == 1, "two requests");
    expect(ai_batch_submit(b) == TLD_FAIL && ai_status() == AI_EHTTP && has(ai_error(), "not known yet") && (c = counts(b), counts_are(&c, 0, 0, 2, 0, 0)), "%s %s", lost_marks, ai_error());
    int n = CREATIONS();
    ai_batch_text(b, AI_OPTS(OPUS), "Three");
    expect(ai_batch_text(b, AI_OPTS(OPUS), "One %s", lost_marks) == 3, "asked for once more, it is another request");
    expect(n == CREATIONS(), "queueing sends nothing");
    ai_batch_close(b);
}
static void ask_found(void) { /* the provider has it */
    ai_batch *b = ai_batch_open(bpath);
    ai_batch_counts c = {0};
    int n = MADE();
    expect(ai_batch_collect(b, &c) == TLD_OK && counts_are(&c, 2, 0, 0, 2, 0) && eq(ai_batch_get(b, 1), "2") && MADE() == n, "found in the provider's list, and collected");
    ai_batch_close(b);
}
static void ask_waiting(void) { /* it does not, but that is not certain yet */
    ai_batch *b = ai_batch_open(bpath);
    ai_batch_counts c = {0};
    int n = CREATIONS();
    expect(ai_batch_collect(b, &c) == TLD_OK && counts_are(&c, 2, 0, 2, 0, 0), "not in the list, too early to tell");
    expect(ai_batch_again(b, 0) == TLD_FAIL && ai_status() == AI_EARG && ai_batch_cancel(b) == TLD_FAIL && ai_status() == AI_EARG, "%s", ai_error());
    expect(ai_batch_wait(b, 1.5, &c) == TLD_FAIL && ai_status() == AI_EHTTP && c.unknown == 2 && CREATIONS() == n, "%s", ai_error());
    ai_batch_close(b);
}
static void ask_late(void) { /* 10 minutes after: it has none */
    ai_batch *b = ai_batch_open(bpath);
    ai_batch_counts c = {0};
    expect(ai_batch_collect(b, &c) == TLD_OK && counts_are(&c, 4, 0, 0, 0, 0), "it is not in the list and will not be: queued again");
    ai_batch_close(b);
}
/* Batches of other programs in the same workspace. */
static void foreign(int n, const char *marks) {
    ai__cloud c = {.p = &ai__anthropic, .base = mock, .timeout = 30};
    ai__batch_item it[4];
    char ids[4][32], text[300], id[128];
    ai__err e = {0};
    int sent;
    snprintf(text, sizeof text, "{\"model\":\"claude-opus-5-6\",\"max_tokens\":9,\"messages\":[{\"role\":\"user\",\"content\":\"Other %s\"}]}", marks);
    for (int i = 0; i < n; i++) {
        snprintf(ids[i], sizeof ids[i], "other-%d", i);
        it[i] = (ai__batch_item){.id = ids[i], .native = text, .n = strlen(text)};
    }
    if (ai__an_batch_submit(&c, it, n, 30, id, &sent, &e) != TLD_OK) {
        printf("BAD   a batch of another program: %s\n", e.msg);
        bad = 1;
    }
}
static void never_told(void) {
    ai_batch *b = ai_batch_open(bpath);
    ai_batch_counts c = {0};
    expect(ai_batch_collect(b, &c) == TLD_OK && counts_are(&c, 2, 0, 0, 0, 2) && !c.cost.set && failed(ai_batch_get(b, 0), AI_EHTTP, "too late"), "after 29 days: %s", ai_error());
    expect(ai_batch_again(b, 0) == TLD_OK, "and the program decides");
    ai_batch_close(b);
}
static void nobody_there(void) {
    ai_batch *b = ai_batch_open(bpath);
    ai_batch_counts c = {0};
    char closed[64];
    ai_batch_text(b, AI_OPTS(OPUS), "Hi");
    snprintf(closed, sizeof closed, "http://127.0.0.1:%s", getenv("CLOUD_CLOSED") ? getenv("CLOUD_CLOSED") : "9");
    ai_cloud_use("anthropic", &(ai_cloud_config){.base_url = closed});
    expect(ai_batch_submit(b) == TLD_FAIL && ai_status() == AI_ENOSERVER && (c = counts(b), counts_are(&c, 1, 0, 0, 0, 0)), "nobody there: still queued: %s", ai_error());
    setup();
    expect(ai_batch_submit(b) == TLD_OK && ai_batch_wait(b, 20, &c) == TLD_OK && c.done == 1 && MADE() == 1, "and sent the next time");
    ai_batch_close(b);
}
static void g_batch_lost(void) {
    static const char *const made[] = {"[drop]", "[late-500]", "[no-id]", "[stuck]"}, *const none[] = {"[lost]", "[create-fail 500 1]", "[create-fail 503 1]", "[create-fail 504 1]", "[create-fail 408 1]"};
    setenv("TLD_AI_TIMEOUT", "3", 1);
    for (size_t i = 0; i < sizeof made / sizeof *made; i++) {
        batch_dir();
        expect(setup(), "ai_cloud_use");
        lost_marks = made[i];
        step(ask_lost);
        for (int k = 0; i == 0 && k < 13; k++) foreign(k % 3 + 1, ""); /* the list has several pages */
        int n = MADE();
        step(ask_found);
        expect(MADE() == n && log_count(":\\\"One [") == 1, "%s: made once", made[i]);
        batch_clean();
    }
    for (size_t i = 0; i < sizeof none / sizeof *none; i++) {
        batch_dir();
        expect(setup(), "ai_cloud_use");
        lost_marks = none[i];
        if (i == 0) foreign(2, "[slow 300] [made -90000]"); /* made a day before: not ours, though it runs */
        step(ask_lost);
        if (i == 0) step(ask_waiting);
        age(590);           /* that is not enough */
        if (i == 0) step(ask_waiting);
        age(15);
        step(ask_late);
        batch_clean();
    }

    /* another batch of the same size can be ours as long as it runs */
    batch_dir();
    setup();
    lost_marks = "[lost]";
    step(ask_lost);
    age(700);
    foreign(2, "[slow 3]");
    foreign(3, "[slow 300]");
    foreign(2, "[slow 300] [made 90000]"); /* made too late to be it */
    step(ask_waiting);
    sleep(2);
    step(ask_late);
    batch_clean();
    /* one whose results are gone will never tell */
    batch_dir();
    setup();
    step(ask_lost);
    age(700);
    foreign(2, "[archived]");
    step(ask_waiting);
    age(30 * 86400);
    step(never_told);
    batch_clean();

    batch_dir();
    setup();
    step(nobody_there);
    batch_clean();

    /* failures that leave no doubt */
    static const struct { const char *marks; int status, made, tries; } sure[] = {{"[create-fail 429 1] [retry-after 0]", AI_OK, 1, 2}, {"[create-fail 529 1] [retry-after 0]", AI_OK, 1, 2},
        {"[create-fail 400 9]", AI_EARG, 0, 1}, {"[create-fail 413 9]", AI_EARG, 0, 1}, {"[create-fail 429 9] [retry-after 99]", AI_ELIMIT, 0, 1}, {"[create-fail 403 9]", AI_EAUTH, 0, 1}};
    for (size_t i = 0; i < sizeof sure / sizeof *sure; i++) {
        batch_dir();
        setup();
        ai_batch *b = ai_batch_open(bpath);
        ai_batch_counts c = {0};
        ai_batch_text(b, AI_OPTS(OPUS), "Hi %s", sure[i].marks);
        int rc = ai_batch_submit(b), st = ai_status();
        char why[512];
        snprintf(why, sizeof why, "%s", ai_error());
        c = counts(b);
        expect(st == sure[i].status && (rc == TLD_OK) == !st && counts_are(&c, !sure[i].made, sure[i].made, 0, 0, 0) && MADE() == sure[i].made && CREATIONS() == sure[i].tries, "%s: %s", sure[i].marks, why);
        ai_batch_close(b);
        batch_clean();
    }
}

/* A clock that is wrong by days, or by more than a year. */
static void g_batch_clock(void) {
    static const long off[] = {2 * 86400, -2 * 86400, 400 * 86400, -400 * 86400};
    setenv("TLD_AI_TIMEOUT", "3", 1);
    for (size_t i = 0; i < sizeof off / sizeof *off; i++) {
        clock_off = off[i];
        batch_dir();
        expect(setup(), "ai_cloud_use, the clock wrong by %ld days", off[i] / 86400);
        lost_marks = "[drop]";
        step(ask_lost);
        age(700);
        step(ask_found);
        expect(log_count(":\\\"One [") == 1, "made once");
        batch_clean();
    }
    batch_dir();
    setup();
    lost_marks = "[lost]";
    step(ask_lost);
    age(700);
    step(ask_late);
    batch_clean();
    clock_off = 0;
}

/* A provider that repeats the key in a result: it is in no message and not in the batch file. */
static void g_batch_secret(void) {
    batch_dir();
    expect(setup(), "ai_cloud_use");
    ai_batch *b = ai_batch_open(bpath);
    int i = ai_batch_text(b, AI_OPTS(OPUS), "Hi [errored api_error] [tell-key]"), j = ai_batch_text(b, AI_OPTS(OPUS), "Hi");
    expect(ai_batch_submit(b) == TLD_OK && ai_batch_wait(b, 20, NULL) == TLD_OK && ai_batch_get(b, j), "two requests");
    expect(failed(ai_batch_get(b, i), AI_EHTTP, "x-api-key: [key]") && !has(ai_error(), KEY), "the key is taken out: %s", ai_error());
    ai_batch_close(b);
    size_t n;
    char *s = slurp(bpath, &n);
    expect(has(s, "[key]") && !has(s, KEY), "also of the batch file");
    free(s);
    batch_clean();
}

static void g_batch_workspace(void) { /* every operation names it */
    batch_dir();
    setenv("ANTHROPIC_WORKSPACE_ID", "wrkspc_01Ab", 1);
    expect(setup(), "ai_cloud_use");
    ai_batch *b = ai_batch_open(bpath);
    ai_batch_text(b, AI_OPTS(OPUS), "Hi [slow 30]");
    expect(ai_batch_submit(b) == TLD_OK && ai_batch_cancel(b) == TLD_OK && ai_batch_wait(b, 20, NULL) == TLD_OK && REQUESTS() >= 4 &&
               REQUESTS() == log_count("\"workspace\": \"wrkspc_01Ab\""), "%d requests about a batch name the workspace", REQUESTS());
    ai_batch_text(b, AI_OPTS(OPUS), "Hi again");
    setenv("ANTHROPIC_WORKSPACE_ID", "wrkspc_elsewhere", 1);
    ai_batch_counts c = {0};
    expect(ai_batch_submit(b) == TLD_FAIL && ai_status() == AI_EAUTH && (c = counts(b), c.queued == 1), "one that is not there: still queued: %s", ai_error());
    ai_batch_close(b);
    batch_clean();
}

/* A program that is killed at any of its writes to the batch file, or before or after any of its requests, and
 * run again until it is done. */
static void killed_program(void) {
    ai_batch *b = ai_batch_open(bpath);
    struct fix f;
    if (!b) _exit(3);
    int i = ai_batch_text(b, AI_OPTS(OPUS), "One [usage 1000000 0 0 0 0]"), j = ai_batch_fill(b, AI_OPTS(OPUS), fix, "Two [usage 1000000 0 0 0 0]");
    if (i != 0 || j != 1 || ai_batch_submit(b) != TLD_OK || ai_batch_wait(b, 0, NULL) != TLD_OK) _exit(4);
    if (!ai_batch_get(b, i) || ai_batch_get_fill(b, j, &f, fix) != TLD_OK || counts(b).cost.v != 4) _exit(5);
    kill_writes = kill_requests = 0;
    ai_batch_close(b);
    _exit(0);
}
static void g_batch_killed(void) {
    int runs = 0, wrong = 0, kinds[2] = {0, 0};
    for (int requests = 0; requests < 2; requests++) {
        for (int at = 1;; at++) { /* three ways each: before it, in its middle, after it */
            batch_dir();
            setup();
            if (requests) kill_requests = at;
            else kill_writes = at;
            int st = step(killed_program), tries = 0, was = st;
            kill_writes = kill_requests = 0;
            while (st && tries++ < 4) {
                age(1000);
                st = step(killed_program);
            }
            size_t n;
            char *s = slurp(bpath, &n);
            runs++;
            if (st || MADE() != 1 || log_count(":\\\"One [") != 1) {
                printf("BAD   killed at %s %d: status %d after %d tries, %d batches made\n%s", requests ? "request" : "write", at, st, tries, MADE(), s);
                wrong++;
            }
            free(s);
            batch_clean();
            if (!was) break;
            kinds[requests]++;
        }
    }
    expect(!wrong && kinds[0] >= 3 * 8 && kinds[1] >= 2 * 3, "killed at %d points of its writes and %d of its requests: one batch each time (%d runs)", kinds[0], kinds[1], runs);
}

/* ---- several at once ---- */

static int tell[2];
static void race(void) { /* as fast as it can: open, collect, close */
    ai_batch *b;
    ai_batch_counts c = {0};
    int busy = 0;
    while (!(b = ai_batch_open(bpath))) {
        if (ai_status() != AI_EIO) exit(3);
        busy = 1;
        ai__cloud_sleep(0.002);
    }
    if (ai_batch_wait(b, 20, &c) != TLD_OK || c.done != 8 || !eq(ai_batch_get(b, 7), "n7")) exit(4);
    ai_batch_close(b);
    ai_totals t = ai_total();
    int out[3] = {(int)t.requests, (int)(t.cost * 10 + .5), busy};
    if (write(tell[1], out, sizeof out) != (ssize_t)sizeof out) exit(5);
    _exit(0);
}
static void g_batch_race(void) {
    batch_dir();
    expect(setup() && !pipe(tell), "ai_cloud_use");
    fflush(stdout);
    pid_t p = fork();
    if (!p) { /* so that this process, which forks, has not used the ai module */
        ai_batch *b = ai_batch_open(bpath);
        for (int i = 0; i < 8; i++) ai_batch_text(b, AI_OPTS(OPUS), "%d [say n%d] [usage 1000000 0 0 0 0]", i, i);
        _exit(ai_batch_submit(b) != TLD_OK);
    }
    int st, sum[3] = {0, 0, 0}, out[3], ok = 1;
    waitpid(p, &st, 0);
    for (int i = 0; i < 6; i++)
        if (!fork()) race();
    close(tell[1]);
    for (int i = 0; i < 6; i++) ok &= wait(&st) > 0 && st == 0;
    for (int i = 0; i < 6 && read(tell[0], out, sizeof out) == (ssize_t)sizeof out; i++)
        for (int k = 0; k < 3; k++) sum[k] += out[k];
    expect(ok && sum[0] == 8 && sum[1] == 160 && MADE() == 1, "six processes collect at once (%d had to wait): each answer is counted by one of them: %d, $%.2f", sum[2], sum[0], sum[1] / 10.);
    expect(log_count("/results\"") == 1, "and fetched once");
    batch_clean();
}

static atomic_int batched;
static void batch_thread(int i, void *ctx) { /* a file for each thread; the cache is everybody's */
    (void)ctx;
    char path[360];
    snprintf(path, sizeof path, "%s/%d.batch", bdir, i);
    ai_batch *b = ai_batch_open(path);
    ai_batch_counts c = {0};
    struct fix f;
    int a = ai_batch_text(b, AI_OPTS(OPUS), "Thread %d [say t%d]", i, i), d = ai_batch_fill(b, AI_OPTS(OPUS), fix, "Thread %d", i);
    if (ai_batch_submit(b) == TLD_OK && ai_batch_wait(b, 60, &c) == TLD_OK && c.done == 2 && eq(ai_batch_get(b, a), ai_fmt("t%d", i)) && ai_batch_get_fill(b, d, &f, fix) == TLD_OK &&
        eq(ASK("Thread %d [say t%d]", i, i), ai_fmt("t%d", i)) && ai_last()->from_cache)
        atomic_fetch_add(&batched, 1);
    ai_batch_close(b);
}
static void g_batch_threads(void) {
    batch_dir();
    expect(setup(), "ai_cloud_use");
    ai_parallel(16, 8, batch_thread, NULL);
    expect(batched == 16 && ai_total().requests == 32 && ai_total().replays == 16 && MADE() == 16, "16 batches on 8 threads: %d right", batched);
    batch_clean();
}

/* Writes that fail: the cache's, then the batch file's. */
static void cache_fails(void) {
    setenv("TLD_AI_DB", ai__loopback(mock) ? bdir : "", 1); /* a directory */
    ai_batch *b = ai_batch_open(bpath);
    ai_batch_counts c = {0};
    expect(ai_batch_collect(b, &c) == TLD_FAIL && ai_status() == AI_EIO && c.sent == 2 && c.cost.v == 0 && ai_total().requests == 0, "an answer that cannot be kept is not taken: %s", ai_error());
    ai_batch_close(b);
}
static void cache_works(void) {
    ai_batch *b = ai_batch_open(bpath);
    ai_batch_counts c = {0};
    fail_writes = 1;
    expect(ai_batch_collect(b, &c) == TLD_FAIL && ai_status() == AI_EIO && c.sent == 2 && ai_total().requests == 0, "nor when the batch file is full: %s", ai_error());
    fail_writes = 0;
    expect(ai_batch_collect(b, &c) == TLD_OK && c.done == 2 && ai_total().requests == 2, "the next time it is");
    int n = CREATIONS();
    expect(ai_batch_text(b, AI_OPTS(OPUS), "More") == 2, "one more");
    fail_writes = 1;
    expect(ai_batch_submit(b) == TLD_FAIL && ai_status() == AI_EIO && CREATIONS() == n && (c = counts(b), counts_are(&c, 1, 0, 0, 2, 0)), "nothing is sent that could not be noted: %s", ai_error());
    fail_writes = 2; /* "sending" is written, "sent" is not */
    expect(ai_batch_submit(b) == TLD_FAIL && ai_status() == AI_EIO && CREATIONS() == n + 1 && (c = counts(b), counts_are(&c, 0, 1, 0, 2, 0)), "a batch that could not be noted is not sent again: %s", ai_error());
    fail_writes = 0;
    expect(ai_batch_submit(b) == TLD_OK && CREATIONS() == n + 1, "not by this process");
    ai_batch_close(b);
    b = ai_batch_open(bpath);
    expect((c = counts(b), counts_are(&c, 0, 0, 1, 2, 0)) && ai_batch_submit(b) == TLD_OK && ai_batch_wait(b, 20, &c) == TLD_OK && c.done == 3 && CREATIONS() == n + 1, "nor by the next, which finds it");
    ai_batch_close(b);
}
static void send_two(void) {
    ai_batch *b = ai_batch_open(bpath);
    expect(ai_batch_text(b, AI_OPTS(OPUS), "A") == 0 && ai_batch_text(b, AI_OPTS(OPUS), "B") == 1 && ai_batch_submit(b) == TLD_OK, "two requests are sent");
}
static void g_batch_io(void) {
    batch_dir();
    expect(setup(), "ai_cloud_use");
    step(send_two);
    step(cache_fails);
    step(cache_works);
    batch_clean();
}

/* With -DAI__AN_BATCH_REQUESTS=3 and -DAI__AN_BATCH_BYTES=3000: more than one batch can hold. */
static void g_batch_split(void) {
    batch_dir();
    expect(setup(), "ai_cloud_use");
    if (ai__an_batch.max_requests != 3) {
        printf("SKIP  needs a build with small limits\n");
        return;
    }
    ai_batch *b = ai_batch_open(bpath);
    ai_batch_counts c = {0};
    char pad[1500];
    memset(pad, 'x', sizeof pad - 1);
    pad[sizeof pad - 1] = 0;
    int ok = 1;
    for (int i = 0; i < 7; i++) ok &= ai_batch_text(b, AI_OPTS(OPUS), "%d [say s%d]", i, i) == i;
    expect(ok && ai_batch_submit(b) == TLD_OK && MADE() == 3 && ai_batch_wait(b, 20, &c) == TLD_OK && c.done == 7 && eq(ai_batch_get(b, 6), "s6"), "seven requests are three batches of three at most");
    for (int i = 0; i < 3; i++) ok &= ai_batch_text(b, AI_OPTS(OPUS), "%d [say l%d] %s", i, i, pad) == 7 + i;
    expect(ok && ai_batch_submit(b) == TLD_OK && MADE() == 6 && ai_batch_wait(b, 20, &c) == TLD_OK && c.done == 10 && eq(ai_batch_get(b, 8), "l1"), "and three long ones are three");
    expect(ai_batch_text(b, AI_OPTS(OPUS), "%s%s", pad, pad) == -1 && ai_status() == AI_EARG && has(ai_error(), "too large"), "one that fits in none: %s", ai_error());
    for (int i = 0; i < 9; i++) ok &= ai_batch_text(b, AI_OPTS(OPUS), "%d %s", i, i == 4 ? "[create-fail 400 1]" : "") == 10 + i;
    expect(ok && ai_batch_submit(b) == TLD_FAIL && ai_status() == AI_EARG && (c = counts(b), counts_are(&c, 6, 3, 0, 10, 0)), "a batch that is refused ends it, and the rest stays queued");
    expect(ai_batch_submit(b) == TLD_OK && ai_batch_wait(b, 20, &c) == TLD_OK && c.done == 19 && MADE() == 9, "until the next time");
    ai_batch_close(b);
    batch_clean();
}

#endif
