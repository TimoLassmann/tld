/* tldcheck: find silent bugs in a C project (checker/PLAN.md). See usage() or tldcheck -h.
 *
 * Every setting is an option: the TLD_AI_* and TLD_VERBOSE environment variables are
 * ignored (with a warning when set), so a variable left in a shell never changes a run.
 * Progress goes to stderr; results go to the --out directory only. */
#include "tc.h"

#include <errno.h>
#include <getopt.h>
#include <limits.h>
#include <sys/stat.h>
#include <time.h>

#define TC_DECIDER "autotrust-jev:latest"
#define TC_LLM "inkling-2-mini:latest"
#define TC_HOST "http://localhost:11434"
#define TC_THREADS 4

/* the environment variables tld.h would read; tldcheck takes these settings from options */
static const char *const ignored_env[] = {"TLD_AI_HOST", "TLD_AI_LLM", "TLD_AI_DECIDER", "TLD_AI_EMBEDDER",
                                          "TLD_AI_DB", "TLD_AI_REVIEWS", "TLD_AI_NUM_CTX", "TLD_AI_TIMEOUT",
                                          "TLD_AI_FRESH", "TLD_VERBOSE"};

#define OPT(name, text, dflt) fprintf(stdout, "   %-22s: %s [%s]\n", name, text, dflt)

static void usage(void)
{
        fprintf(stdout, "\nUsage: tldcheck -o DIR [-p compile_commands.json] [options]\n\n");
        fprintf(stdout, "Finds silent bugs (a wrong value or status, no crash) in every C file a project\n"
                        "compiles. A decision model asks %d yes/no questions about each function; the LLM\n"
                        "looks at the functions it flags and suggests a test for each bug it finds.\n"
                        "Nothing is compiled or run; results go to DIR only.\n",
                tc_n_questions);
        fprintf(stdout, "\nInput and output:\n\n");
        OPT("-p/--project FILE", "the project's compile_commands.json", "compile_commands.json");
        OPT("-o/--out DIR", "where the results go; created if needed", "required");
        OPT("--cache FILE", "model answers, reused by later runs", "DIR/ai-cache.jsonl");
        fprintf(stdout, "\nModels:\n\n");
        OPT("-d/--decider MODEL", "decision model for the yes/no screen", TC_DECIDER);
        OPT("-m/--llm MODEL", "LLM that explains suspected bugs", TC_LLM);
        OPT("--host URL", "Ollama server (http only)", TC_HOST);
        OPT("-e/--explain WHICH", "functions the LLM sees: flagged, all or off", "flagged");
        OPT("-n/--threads N", "model calls at once (at least 1)", "4");
        fprintf(stdout, "\nTerminal:\n\n");
        OPT("-v/--verbose", "also one line per model answer", "off");
        OPT("-q/--quiet", "errors only", "off");
        OPT("-h/--help", "this help", "NA");
        fprintf(stdout, "\nFor measuring (the bench scripts), not for normal use:\n\n");
        OPT("--functions FILE", "only these functions: file<TAB>function per line", "all");
        fprintf(stdout, "\nResults in DIR:\n\n"
                        "   report.md      the flagged and buggy functions, both models' view of each\n"
                        "   tests/         one suggested C test per bug, for your own test suite\n"
                        "   screen.tsv     every function x question with its probability\n"
                        "   llm.tsv        every LLM answer\n"
                        "   functions.tsv  every function found\n");
        fprintf(stdout, "\nThe TLD_AI_* and TLD_VERBOSE environment variables are ignored; NO_COLOR=1 turns\n"
                        "off colour.\n");
        fprintf(stdout, "\nExamples:\n\n"
                        "   cmake -B build -DCMAKE_EXPORT_COMPILE_COMMANDS=ON\n"
                        "   tldcheck -p build/compile_commands.json -o tc-out\n\n"
                        "   A cloud decision model, and the LLM on every function:\n"
                        "   tldcheck -p build/compile_commands.json -o tc-out -d clef:cloud -e all\n\n");
}

static void bad(const char *fmt, const char *arg)
{
        fprintf(stderr, "tldcheck: ");
        fprintf(stderr, fmt, arg);
        fprintf(stderr, " (tldcheck -h for help)\n");
}

/* ---- colour on stderr (tld_term_has_color: a terminal, NO_COLOR unset) --------------- */

static int color;
#define C(code) (color ? "\033[" code "m" : "")
#define RESET C("0")
#define BOLD C("1")
#define DIM C("2")
#define RED C("1;31")
#define YELLOW C("33")
#define GREEN C("1;32")

static double now(void)
{
        struct timespec t;
        clock_gettime(CLOCK_MONOTONIC, &t);
        return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

/* Keep only the functions listed in path. */
static int filter(tc_funcs *f, const char *path)
{
        tld_strbuf *b = NULL;
        int k = 0;
        if(tld_strbuf_alloc(&b, 1024) != TLD_OK || tld_path_read(path, &b) != TLD_OK){
                tld_strbuf_free(b);
                tld_error("cannot read %s", path);
                return TLD_FAIL;
        }
        for(int i = 0; i < f->n; i++){
                char key[1024];
                int keep;
                snprintf(key, sizeof key, "%s\t%s\n", f->v[i].file, f->v[i].name);
                /* a line of the file, also the first one */
                keep = strncmp(TLD_STR(b), key, strlen(key)) == 0;
                if(!keep){
                        char nl[1100];
                        snprintf(nl, sizeof nl, "\n%s", key);
                        keep = strstr(TLD_STR(b), nl) != NULL;
                }
                if(keep){
                        f->v[k++] = f->v[i];
                }else{
                        free(f->v[i].file);
                        free(f->v[i].name);
                        free(f->v[i].text);
                }
        }
        f->n = k;
        tld_strbuf_free(b);
        return TLD_OK;
}

static long count_lines(const char *path)
{
        FILE *f = fopen(path, "r");
        long n = 0;
        int c;
        if(f == NULL){
                return 0;
        }
        while((c = fgetc(f)) != EOF){
                n += c == '\n';
        }
        fclose(f);
        return n;
}

/* the question with the highest probability for function i */
static int top_question(const tc_score *s, int i)
{
        int q = 0;
        for(int k = 1; k < tc_n_questions; k++){
                if(s[i * tc_n_questions + k].p > s[i * tc_n_questions + q].p){
                        q = k;
                }
        }
        return q;
}

int main(int argc, char **argv)
{
        static struct option long_options[] = {
                {"project", required_argument, 0, 'p'}, {"out", required_argument, 0, 'o'},
                {"cache", required_argument, 0, 'c'},   {"decider", required_argument, 0, 'd'},
                {"llm", required_argument, 0, 'm'},     {"host", required_argument, 0, 'H'},
                {"explain", required_argument, 0, 'e'}, {"threads", required_argument, 0, 'n'},
                {"functions", required_argument, 0, 'F'}, {"verbose", no_argument, 0, 'v'},
                {"quiet", no_argument, 0, 'q'},         {"help", no_argument, 0, 'h'},
                {0, 0, 0, 0}};
        const char *project = "compile_commands.json";
        const char *out = NULL;
        const char *cache = NULL;
        const char *decider = TC_DECIDER;
        const char *llm = TC_LLM;
        const char *host = TC_HOST;
        const char *explain = "flagged";
        const char *only = NULL;
        int threads = TC_THREADS;
        int verbose = 1;
        tc_files files;
        tc_funcs funcs;
        tc_score *scores = NULL;
        tc_llm *answers = NULL;
        int *which = NULL;
        int nwhich = 0;
        int flagged = 0;
        int failed = 0;
        int bugs = 0;
        int tests = 0;
        char cache_path[4096];
        char path[4096];
        double t0 = now();
        double t;
        FILE *f = NULL;
        int rc = 1;
        int c;
        memset(&files, 0, sizeof files);
        memset(&funcs, 0, sizeof funcs);
        while((c = getopt_long(argc, argv, "p:o:d:m:e:n:vqh", long_options, NULL)) != -1){
                switch(c){
                case 'p': project = optarg; break;
                case 'o': out = optarg; break;
                case 'c': cache = optarg; break;
                case 'd': decider = optarg; break;
                case 'm': llm = optarg; break;
                case 'H': host = optarg; break;
                case 'e': explain = optarg; break;
                case 'F': only = optarg; break;
                case 'v': verbose = 2; break;
                case 'q': verbose = 0; break;
                case 'h': usage(); return 0;
                case 'n': {
                        char *end = NULL;
                        long v;
                        errno = 0;
                        v = strtol(optarg, &end, 10);
                        if(end == optarg || *end != '\0' || errno != 0 || v < 1 || v > INT_MAX){
                                bad("--threads needs a whole number of at least 1, not '%s'", optarg);
                                return 2;
                        }
                        threads = (int)v;
                        break;
                }
                default:
                        fprintf(stderr, "tldcheck -h for help\n");
                        return 2;
                }
        }
        if(optind < argc){
                bad("unexpected argument '%s'", argv[optind]);
                return 2;
        }
        if(out == NULL){
                bad("%s", "-o/--out DIR is required");
                return 2;
        }
        if(strcmp(explain, "flagged") != 0 && strcmp(explain, "all") != 0 && strcmp(explain, "off") != 0){
                bad("--explain takes flagged, all or off, not '%s'", explain);
                return 2;
        }

        /* the options are the only settings: drop what the environment would add */
        for(size_t i = 0; i < sizeof ignored_env / sizeof *ignored_env; i++){
                const char *v = getenv(ignored_env[i]);
                if(v != NULL && v[0] != '\0'){
                        fprintf(stderr, "tldcheck: ignoring %s=%s; settings come from options (tldcheck -h)\n",
                                ignored_env[i], v);
                }
                unsetenv(ignored_env[i]);
        }
        setenv("TLD_VERBOSE", verbose == 2 ? "2" : verbose == 1 ? "1" : "0", 1);
        color = tld_term_has_color();

        if(tc_mkdir(out) != TLD_OK){
                return 1;
        }
        if(cache == NULL){
                snprintf(cache_path, sizeof cache_path, "%s/ai-cache.jsonl", out);
                cache = cache_path;
        }
        if(ai_defaults(AI_CONFIG(.host = host, .llm = llm, .decider = decider, .db = cache,
                                 .opts = AI_OPTS(.think = "minimal", .temperature = AI_F(0), .seed = AI_I(1))))
           != TLD_OK){
                tld_error("invalid model settings (a --host must start with http://): %s", ai_error());
                return 1;
        }

        tld_section("tldcheck");
        tld_kv("project", "%s", project);
        tld_kv("out", "%s", out);
        tld_kv("decider", "%s", decider);
        tld_kv("llm", "%s %s(%s)%s", llm, DIM,
               strcmp(explain, "all") == 0 ? "every function" : strcmp(explain, "off") == 0 ? "off" : "flagged functions",
               RESET);
        tld_kv("host", "%s", host);
        tld_kv("cache", "%s %s(%ld answers)%s", cache, DIM, count_lines(cache), RESET);
        tld_kv("threads", "%d", threads);

        tld_section("Functions");
        if(tc_project_load(project, &files) != TLD_OK){
                goto done;
        }
        for(int i = 0; i < files.n; i++){
                tld_strbuf *b = NULL;
                int before = funcs.n;
                int ok = tld_strbuf_alloc(&b, 4096) == TLD_OK && tld_path_read(files.path[i], &b) == TLD_OK
                         && tc_split(tc_rel(&files, files.path[i]), TLD_STR(b), &funcs) == TLD_OK;
                tld_strbuf_free(b);
                if(!ok){
                        tld_error("cannot read %s", files.path[i]);
                        goto done;
                }
                tld_debug("%-40s %3d functions", tc_rel(&files, files.path[i]), funcs.n - before);
        }
        tld_kv("files", "%d", files.n);
        tld_kv("functions", "%s%d%s", BOLD, funcs.n, RESET);
        snprintf(path, sizeof path, "%s/functions.tsv", out);
        if((f = fopen(path, "w")) == NULL){
                tld_error("cannot write %s", path);
                goto done;
        }
        fprintf(f, "file\tfunction\tfirst\tlast\tstatic\n");
        for(int i = 0; i < funcs.n; i++){
                const tc_func *fn = &funcs.v[i];
                fprintf(f, "%s\t%s\t%d\t%d\t%d\n", fn->file, fn->name, fn->first, fn->last, fn->is_static);
        }
        fclose(f);
        f = NULL;
        if(only != NULL){
                if(filter(&funcs, only) != TLD_OK){
                        goto done;
                }
                tld_kv("kept", "%d %s(--functions)%s", funcs.n, DIM, RESET);
        }

        tld_section("Screen: %d questions x %d functions", tc_n_questions, funcs.n);
        t = now();
        if(tc_screen(&funcs, tc_ask_model, NULL, threads, &scores) != TLD_OK || tc_write_screen(out, &funcs, scores) != TLD_OK){
                goto done;
        }
        which = calloc((size_t)funcs.n + 1, sizeof *which);
        if(which == NULL){
                goto done;
        }
        for(int i = 0; i < funcs.n; i++){
                int hit = 0;
                for(int k = 0; k < tc_n_questions; k++){
                        double p = scores[i * tc_n_questions + k].p;
                        failed += p < 0;
                        hit |= p > 0.5;
                }
                flagged += hit;
                if(strcmp(explain, "all") == 0 || (hit && strcmp(explain, "flagged") == 0)){
                        which[nwhich++] = i;
                }
        }
        tld_kv("flagged", "%s%d%s of %d functions %s(p > 0.5 on a question; %.1f s)%s", flagged ? YELLOW : "", flagged,
               RESET, funcs.n, DIM, now() - t, RESET);
        if(tld_verbosity() >= 1){
                fprintf(stderr, "   %s%-9s%s", DIM, "questions", RESET);
                for(int k = 0; k < tc_n_questions; k++){
                        int n = 0;
                        for(int i = 0; i < funcs.n; i++){
                                n += scores[i * tc_n_questions + k].p > 0.5;
                        }
                        fprintf(stderr, " %s%s %s%d%s", k ? "· " : "", tc_questions[k].key, n ? YELLOW : DIM, n, RESET);
                }
                fputc('\n', stderr);
        }
        if(failed > 0){
                tld_warn("%d decision-model calls failed (is %s pulled? the last error: %s)", failed, decider, ai_error());
        }

        if(strcmp(explain, "off") != 0){
                tld_section("LLM: %d %s", nwhich, strcmp(explain, "all") == 0 ? "functions" : "flagged functions");
                t = now();
                if(tc_explain(&funcs, which, nwhich, threads, &answers) != TLD_OK
                   || tc_write_llm(out, &funcs, answers, nwhich) != TLD_OK){
                        goto done;
                }
                failed = 0;
                for(int i = 0; i < nwhich; i++){
                        bugs += answers[i].bug == 1;
                        failed += answers[i].bug < 0;
                }
                tld_kv("buggy", "%s%d%s of %d %s(%.1f s)%s", bugs ? RED : "", bugs, RESET, nwhich, DIM, now() - t, RESET);
                if(failed > 0){
                        tld_warn("%d LLM calls failed (is %s pulled? reasons in llm.tsv)", failed, llm);
                }
        }

        if(tc_write_report(out, &funcs, scores, answers, nwhich) != TLD_OK){
                goto done;
        }

        /* the findings: the LLM's bugs, or, without the LLM, what the screen flagged */
        if(tld_verbosity() >= 1 && (bugs > 0 || (strcmp(explain, "off") == 0 && flagged > 0))){
                tld_section("Findings");
                for(int j = 0; j < nwhich; j++){
                        const tc_llm *a = &answers[j];
                        const tc_func *fn = &funcs.v[a->func];
                        if(a->bug != 1){
                                continue;
                        }
                        fprintf(stderr, " %s✗%s %s%s%s %s%s:%d%s %s%s%s\n", RED, RESET, BOLD, fn->name, RESET, DIM, fn->file,
                                fn->first, RESET, YELLOW, a->kind, RESET);
                        fprintf(stderr, "   %s\n", a->why);
                        fprintf(stderr, "   %sinput    %s %s\n", DIM, RESET, a->input);
                        fprintf(stderr, "   %sexpected %s %s\n", DIM, RESET, a->expected);
                        fprintf(stderr, "   %sactual   %s %s\n", DIM, RESET, a->actual);
                }
                for(int i = 0; strcmp(explain, "off") == 0 && i < funcs.n; i++){
                        int q = top_question(scores, i);
                        double p = scores[i * tc_n_questions + q].p;
                        if(p > 0.5){
                                fprintf(stderr, " %s?%s %s%s%s %s%s:%d%s %s%s %.2f%s\n", YELLOW, RESET, BOLD, funcs.v[i].name,
                                        RESET, DIM, funcs.v[i].file, funcs.v[i].first, RESET, YELLOW, tc_questions[q].key, p,
                                        RESET);
                        }
                }
                if(strcmp(explain, "flagged") == 0 && flagged > bugs){
                        fprintf(stderr, "   %s%d flagged functions the LLM did not call buggy are in report.md%s\n", DIM,
                                flagged - bugs, RESET);
                }
        }
        tld_section("Done");
        tld_success("%d functions, %d flagged, %d called buggy, in %.1f s", funcs.n, flagged, bugs, now() - t0);
        tld_kv("report", "%s/report.md", out);
        for(int j = 0; j < nwhich; j++){
                tests += answers[j].bug == 1 && answers[j].test != NULL && answers[j].test[0] != '\0';
        }
        if(tests > 0){
                tld_kv("tests", "%s/tests/ %s(%d suggested; never compiled or run here)%s", out, DIM, tests, RESET);
        }
        rc = 0;
done:
        if(f != NULL){
                fclose(f);
        }
        free(which);
        free(scores);
        tc_llm_free(answers, nwhich);
        tc_funcs_free(&funcs);
        tc_files_free(&files);
        return rc;
}
