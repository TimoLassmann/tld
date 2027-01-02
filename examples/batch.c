/* examples/batch.c - a summary of each file, asked of a Claude model in a batch: half the price, and the
 * answers come within a day, mostly within an hour.
 *   cmake --build build --target batch            # build/examples/batch
 *   cc -std=c11 -I. examples/batch.c -o batch -lcurl -lpthread -lm   # or by hand
 *   export TLD_AI_KEY_CMD='security find-generic-password -s "$TLD_AI_KEY_FOR" -w'   # see tld_cloud.h
 *   ./batch docs/one.md docs/two.md               # sends them and waits for a minute
 *   ./batch docs/one.md docs/two.md               # later: prints what has come
 * Run it again with the same files as often as you like: the batch file remembers what was sent, so nothing is
 * paid for twice. Files that are new or have changed are sent, the others are not.
 * -b FILE: the batch file (default summaries.batch). -m MODEL: the model (default claude-haiku-5-5).
 * -w SECONDS: how long to wait (default 60). -u URL: a mock server on this machine in place of the provider,
 * for tests. Exit codes: 0 all done, 1 error, or some are not there yet, 2 usage. */
#define TLD_IMPLEMENTATION
#define TLD_CLOUD_IMPLEMENTATION
#include "tld_cloud.h"
#include <getopt.h>

#define SUMMARY(X)                                       \
    X(str,  title, "What the document is", 0, 0, 100)    \
    X(strs, facts, "Its main points", 1, 5, 200)
AI_STRUCT(summary, SUMMARY)

static int failed(const char *what) {
    fprintf(stderr, "batch: %s: %s\n", what, ai_error());
    return 1;
}

int main(int argc, char **argv) {
    static const char usage[] = "usage: batch [-b BATCH_FILE] [-m MODEL] [-w SECONDS] [-u URL] FILE...\n";
    const char *name = "claude-haiku-5-5", *path = "summaries.batch";
    ai_cloud_config config = {0};
    double wait = 60;
    int c, rc = 0;
    while ((c = getopt(argc, argv, "b:m:w:u:h")) != -1) {
        if (c == 'b') path = optarg;
        else if (c == 'm') name = optarg;
        else if (c == 'w') wait = atof(optarg);
        else if (c == 'u') config.base_url = optarg;
        else return fputs(usage, c == 'h' ? stdout : stderr), c == 'h' ? 0 : 2;
    }
    if (optind == argc) return fputs(usage, stderr), 2;
    if (ai_cloud_use("anthropic", &config) != TLD_OK) return failed("anthropic");
    ai_batch *b = ai_batch_open(path);
    if (!b) return failed(path);

    /* one request a file; one that the batch file has already keeps its number */
    const ai_opts *o = AI_OPTS(.model = ai_fmt("anthropic/%s", name), .num_predict = AI_I(4000));
    int n = argc - optind, *id = calloc((size_t)n, sizeof *id);
    for (int i = 0; id && i < n && !rc; i++) {
        tld_strbuf *text = NULL;
        if (tld_path_read(argv[optind + i], &text) != TLD_OK) rc = 1;
        else if ((id[i] = ai_batch_fill(b, o, summary, "Summarise this document:\n\n%s", TLD_STR(text))) < 0) rc = failed(argv[optind + i]);
        tld_strbuf_free(text);
    }
    if (!id || rc) goto done;

    ai_batch_counts all;
    if (ai_batch_submit(b) != TLD_OK) rc = failed("submit");
    else if (ai_batch_wait(b, wait, &all) != TLD_OK) rc = failed("wait");
    for (int i = 0; i < n; i++) {
        struct summary s;
        if (ai_batch_get_fill(b, id[i], &s, summary) != TLD_OK) {
            rc = failed(argv[optind + i]);
            continue;
        }
        printf("%s: %s\n", argv[optind + i], s.title);
        for (int k = 0; k < s.facts.n; k++) printf("  - %s\n", s.facts.v[k]);
    }
    if (ai_batch_collect(b, &all) == TLD_OK && all.cost.set) printf("cost: $%.4f for %d answers\n", all.cost.v, all.done);
done:
    free(id);
    ai_batch_close(b);
    return rc;
}
