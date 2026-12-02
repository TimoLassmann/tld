/* report: what a run found, for a person to read.
 *
 *   screen.tsv  every function x question with the decision model's probability
 *   llm.tsv     every function the LLM saw, with its verdict
 *   tests/      one suggested C test per function the LLM calls buggy (never compiled here)
 *   report.md   the functions the screen flagged or the LLM called buggy, with both views */
#include "tc.h"

#include <errno.h>
#include <sys/stat.h>

int tc_mkdir(const char *path)
{
        char p[4096];
        size_t n = strlen(path);
        if(n == 0 || n >= sizeof p){
                tld_error("cannot create %s", path);
                return TLD_FAIL;
        }
        memcpy(p, path, n + 1);
        for(size_t i = 1; i <= n; i++){
                if(p[i] == '/' || p[i] == '\0'){
                        char keep = p[i];
                        p[i] = '\0';
                        if(mkdir(p, 0777) != 0 && errno != EEXIST){
                                tld_error("cannot create %s: %s", p, strerror(errno));
                                return TLD_FAIL;
                        }
                        p[i] = keep;
                }
        }
        return TLD_OK;
}

static void field(FILE *f, const char *s)
{
        for(; s != NULL && *s; s++){
                fputc(*s == '\t' || *s == '\n' || *s == '\r' ? ' ' : *s, f);
        }
}

/* the highest probability of function i over the questions, and which question */
static double best(const tc_score *s, int i, int *q)
{
        double m = -1;
        *q = -1;
        for(int k = 0; k < tc_n_questions; k++){
                double p = s[i * tc_n_questions + k].p;
                if(p > m){
                        m = p;
                        *q = k;
                }
        }
        return m;
}

int tc_write_screen(const char *out, const tc_funcs *f, const tc_score *s)
{
        char path[4096];
        FILE *fp;
        snprintf(path, sizeof path, "%s/screen.tsv", out);
        if((fp = fopen(path, "w")) == NULL){
                tld_error("cannot write %s", path);
                return TLD_FAIL;
        }
        fprintf(fp, "file\tfunction\tfirst\tlast\tquestion\tp\n");
        for(int i = 0; i < f->n * tc_n_questions; i++){
                const tc_func *fn = &f->v[s[i].func];
                field(fp, fn->file);
                fputc('\t', fp);
                field(fp, fn->name);
                fprintf(fp, "\t%d\t%d\t%s\t%.4f\n", fn->first, fn->last, tc_questions[s[i].q].key, s[i].p);
        }
        fclose(fp);
        return TLD_OK;
}

int tc_write_llm(const char *out, const tc_funcs *f, const tc_llm *l, int n)
{
        char path[4096];
        FILE *fp;
        snprintf(path, sizeof path, "%s/llm.tsv", out);
        if((fp = fopen(path, "w")) == NULL){
                tld_error("cannot write %s", path);
                return TLD_FAIL;
        }
        fprintf(fp, "file\tfunction\tfirst\tlast\tbug\tkind\tinput\texpected\tactual\twhy\tseconds\ttest\n");
        for(int i = 0; i < n; i++){
                const tc_func *fn = &f->v[l[i].func];
                char test[512] = "";
                if(l[i].bug == 1 && l[i].test != NULL && l[i].test[0] != '\0'){
                        char dir[4096];
                        FILE *t;
                        snprintf(dir, sizeof dir, "%s/tests", out);
                        snprintf(test, sizeof test, "tests/%04d_%s.c", i, fn->name);
                        snprintf(path, sizeof path, "%s/%s", out, test);
                        if(tc_mkdir(dir) != TLD_OK || (t = fopen(path, "w")) == NULL){
                                tld_error("cannot write %s", path);
                                fclose(fp);
                                return TLD_FAIL;
                        }
                        fprintf(t, "/* Suggested by tldcheck for %s in %s (lines %d-%d): %s */\n%s\n",
                                fn->name, fn->file, fn->first, fn->last, l[i].why, l[i].test);
                        fclose(t);
                }
                field(fp, fn->file);
                fputc('\t', fp);
                field(fp, fn->name);
                fprintf(fp, "\t%d\t%d\t%d\t", fn->first, fn->last, l[i].bug);
                field(fp, l[i].kind);
                fputc('\t', fp);
                field(fp, l[i].input);
                fputc('\t', fp);
                field(fp, l[i].expected);
                fputc('\t', fp);
                field(fp, l[i].actual);
                fputc('\t', fp);
                field(fp, l[i].why);
                fprintf(fp, "\t%.1f\t%s\n", l[i].seconds, test);
        }
        fclose(fp);
        return TLD_OK;
}

typedef struct {
        int func;
        double p;
        int q;
        int llm;        /* index into the LLM results, or -1 */
} row;

static int by_p(const void *a, const void *b)
{
        const row *x = a;
        const row *y = b;
        if(x->p != y->p){
                return x->p < y->p ? 1 : -1;
        }
        return x->func - y->func;
}

int tc_write_report(const char *out, const tc_funcs *f, const tc_score *s, const tc_llm *l, int nl)
{
        char path[4096];
        FILE *fp;
        row *r;
        int n = 0;
        int flagged = 0;
        int bugs = 0;
        int both = 0;
        r = calloc((size_t)f->n + 1, sizeof *r);
        if(r == NULL){
                return TLD_FAIL;
        }
        for(int i = 0; i < f->n; i++){
                int q = -1;
                double p = s != NULL ? best(s, i, &q) : -1;
                int k = -1;
                for(int j = 0; j < nl; j++){
                        if(l[j].func == i){
                                k = j;
                        }
                }
                if(p > 0.5){
                        flagged++;
                }
                if(k >= 0 && l[k].bug == 1){
                        bugs++;
                }
                if(p > 0.5 && k >= 0 && l[k].bug == 1){
                        both++;
                }
                if(p > 0.5 || (k >= 0 && l[k].bug == 1)){
                        r[n++] = (row){i, p, q, k};
                }
        }
        qsort(r, (size_t)n, sizeof *r, by_p);
        snprintf(path, sizeof path, "%s/report.md", out);
        if((fp = fopen(path, "w")) == NULL){
                tld_error("cannot write %s", path);
                free(r);
                return TLD_FAIL;
        }
        fprintf(fp, "# tldcheck report\n\n");
        fprintf(fp, "| | count |\n|---|---|\n| functions | %d |\n| flagged by the screen (p > 0.5 on a question) | %d |\n"
                    "| functions the LLM saw | %d |\n| called buggy by the LLM | %d |\n| flagged and called buggy | %d |\n\n",
                f->n, flagged, nl, bugs, both);
        fprintf(fp, "Functions the screen flagged or the LLM called buggy, highest screen probability first. "
                    "Suggested tests are in tests/; tldcheck never compiles or runs them.\n");
        for(int i = 0; i < n; i++){
                const tc_func *fn = &f->v[r[i].func];
                fprintf(fp, "\n## %s  (%s:%d-%d)\n\n", fn->name, fn->file, fn->first, fn->last);
                if(s != NULL){
                        fprintf(fp, "Screen:");
                        for(int k = 0; k < tc_n_questions; k++){
                                double p = s[r[i].func * tc_n_questions + k].p;
                                fprintf(fp, " %s%s %.2f%s", p > 0.5 ? "**" : "", tc_questions[k].key, p, p > 0.5 ? "**" : "");
                        }
                        fprintf(fp, "\n\n");
                }
                if(r[i].llm < 0){
                        fprintf(fp, "LLM: not asked.\n");
                }else{
                        const tc_llm *a = &l[r[i].llm];
                        if(a->bug < 0){
                                fprintf(fp, "LLM: the call failed: %s\n", a->why);
                        }else if(a->bug == 0){
                                fprintf(fp, "LLM: no silent bug.\n");
                        }else{
                                fprintf(fp, "LLM: **bug** (%s). %s\n\n- input: %s\n- expected: %s\n- actual: %s\n",
                                        a->kind, a->why, a->input, a->expected, a->actual);
                        }
                }
        }
        fclose(fp);
        free(r);
        return TLD_OK;
}
