/* examples/cloud.c - a local model and a Claude model in one program: the local one reads a
 * letter and says in a sentence what it asks for, and Claude drafts the answer from that
 * sentence, the only thing that leaves the machine. The cost is printed at the end.
 *   cmake --build build --target cloud            # build/examples/cloud
 *   cc -std=c11 -I. examples/cloud.c -o cloud -lcurl -lpthread -lm   # or by hand
 *   export TLD_AI_KEY_CMD='security find-generic-password -s "$TLD_AI_KEY_FOR" -w'   # see tld_cloud.h
 *   ./cloud letter.txt
 *   ./cloud -m claude-haiku-5-5 -v letter.txt
 * -m MODEL: the Claude model (default claude-opus-5-6). -u URL: a mock server on this machine in
 * place of the provider, for tests. The answer goes to stdout; with -v each step goes to
 * stderr. It costs money: a few cents at most. Exit codes: 0 done, 1 error, 2 usage. */
#define TLD_IMPLEMENTATION
#define TLD_CLOUD_IMPLEMENTATION
#include "tld_cloud.h"
#include <getopt.h>

/* what Claude fills in */
#define ANSWER(X)                                                  \
    X(str,  subject, "The subject line", 0, 0, 80)                 \
    X(str,  body,    "The letter, polite and short")               \
    X(strs, open,    "What a person has to look up before sending it", 0, 5, 200)
AI_STRUCT(answer, ANSWER)

static int failed(const char *what) {
    fprintf(stderr, "cloud: %s: %s\n", what, ai_error());
    return 1;
}

int main(int argc, char **argv) {
    static const char usage[] = "usage: cloud [-m MODEL] [-u URL] [-v] FILE\n";
    const char *name = "claude-opus-5-6";
    ai_cloud_config config = {0};
    int c, verbose = 0;
    while ((c = getopt(argc, argv, "m:u:vh")) != -1) {
        if (c == 'm') name = optarg;
        else if (c == 'u') config.base_url = optarg;
        else if (c == 'v') verbose = 1;
        else return fputs(usage, c == 'h' ? stdout : stderr), c == 'h' ? 0 : 2;
    }
    if (optind != argc - 1) return fputs(usage, stderr), 2;

    tld_strbuf *letter = NULL;
    if (tld_path_read(argv[optind], &letter) != TLD_OK) return 1;
    if (ai_cloud_use("anthropic", &config) != TLD_OK) return failed("anthropic");

    /* the default model of tld.h, on this machine */
    fprintf(stderr, "cloud: waiting for the local model\n");
    const char *wish = ai_text_with(AI_OPTS(.think = "false"), /* one sentence needs no long thinking */
                               "Say in one sentence, without names or numbers, what this letter asks for:\n\n%s",
                               TLD_STR(letter));
    tld_strbuf_free(letter);
    if (!wish) return failed("the local model");
    if (verbose) fprintf(stderr, "%s: %s\n", ai_last()->model, wish);

    fprintf(stderr, "cloud: waiting for %s\n", name);
    struct answer a;
    const ai_opts *claude = AI_OPTS(.model = ai_fmt("anthropic/%s", name), .num_predict = AI_I(4000));
    if (ai_fill_with(claude, &a, answer, "Draft the answer to a letter. What it asks for: %s", wish) != TLD_OK) return failed(name);
    if (verbose) fprintf(stderr, "%s: %ld + %ld tokens\n", ai_last()->model, ai_last()->prompt_tokens, ai_last()->output_tokens);

    printf("Subject: %s\n\n%s\n", a.subject, a.body);
    for (int i = 0; i < a.open.n; i++) printf("%s- %s\n", i ? "" : "\nTo look up:\n", a.open.v[i]);

    /* of every request so far, also those that had to be made again */
    ai_totals t = ai_total();
    printf("\ncost: $%.4f%s, %ld requests, %lld + %lld tokens\n", t.cost, t.unpriced ? " and what has no known price" : "",
           t.requests, (long long)t.prompt_tokens, (long long)t.output_tokens);
    return 0;
}
