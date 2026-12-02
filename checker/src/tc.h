/* tldcheck: shared types of the light checker (see checker/PLAN.md).
 *
 * project  compile_commands.json -> the C files the project compiles, plus the local
 *          headers and .c files they include with #include "..."
 * split    one file's text -> its top-level function definitions
 * screen   every function x every question -> a decision-model probability
 */
#ifndef TC_H
#define TC_H

/* POSIX.1-2008 and the BSD/XSI extras (realpath, strdup, clock_gettime, ...), asked for as
 * tld.h asks for them; tc.h comes before any system header in every checker file. */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE
#endif

#include "tld.h"

/* ---- project ---------------------------------------------------------------------- */

typedef struct {
        char **path;            /* absolute, real paths, each listed once */
        int n;
        int n_alloc;
        char *root;             /* directory of compile_commands.json: paths are shown relative to it */
} tc_files;

/* Read compile_commands.json at ccjson and list every C source it compiles, followed by the
 * files those sources include with #include "..." (resolved against the including file's
 * directory and the -I directories), recursively. Only files under the common directory
 * of the compiled sources and their build directories are followed. */
int  tc_project_load(const char *ccjson, tc_files *out);
void tc_files_free(tc_files *f);

/* path shown in output: relative to f->root when under it, else as is. */
const char *tc_rel(const tc_files *f, const char *path);

/* ---- split ------------------------------------------------------------------------ */

typedef struct {
        char *file;             /* path as shown (tc_rel) */
        char *name;
        int first;              /* first line of the doc comment or, without one, the header */
        int last;               /* line of the closing brace */
        int is_static;
        char *text;             /* doc comment + header + body, as in the file */
} tc_func;

typedef struct {
        tc_func *v;
        int n;
        int n_alloc;
} tc_funcs;

/* Append the top-level function definitions in text (the contents of file) to out.
 * Comments, string and character literals and preprocessor lines are skipped, so functions
 * written inside a #define are not found. */
int  tc_split(const char *file, const char *text, tc_funcs *out);
void tc_funcs_free(tc_funcs *f);

/* ---- screen ----------------------------------------------------------------------- */

typedef struct {
        const char *key;        /* short name, used in output */
        const char *question;   /* asked of the decision model */
} tc_question;

extern const tc_question tc_questions[];
extern const int tc_n_questions;

/* The decision model as a function, so tests can replace it: the probability that the
 * answer to question about state is yes, or -1 on failure. */
typedef double (*tc_ask_fn)(const char *question, const char *state, void *ctx);

/* ai_yesno through tld.h; ctx is unused. */
double tc_ask_model(const char *question, const char *state, void *ctx);

typedef struct {
        int func;               /* index into the tc_funcs */
        int q;                  /* index into tc_questions */
        double p;               /* -1 when the call failed */
} tc_score;

/* Ask every question of every function, on threads threads. scores gets n_funcs *
 * tc_n_questions entries, function-major. */
int tc_screen(const tc_funcs *f, tc_ask_fn ask, void *ctx, int threads, tc_score **scores);

/* The text the decision model sees for one function. */
int tc_state(const tc_func *fn, tld_strbuf *out);

/* ---- explain ---------------------------------------------------------------------- */

typedef struct {
        int func;               /* index into the tc_funcs */
        int bug;                /* 1 the LLM names a silent bug, 0 it does not, -1 the call failed */
        char *kind;             /* edge, property, standard, overlap, status, side-effect or none */
        char *input;
        char *expected;
        char *actual;
        char *why;              /* the LLM's reason, or the error when the call failed */
        char *test;             /* suggested C test; never compiled or run by tldcheck */
        double seconds;
} tc_llm;

/* One LLM call for each function f->v[which[i]], i < n, on threads threads. */
int  tc_explain(const tc_funcs *f, const int *which, int n, int threads, tc_llm **out);
void tc_llm_free(tc_llm *v, int n);

/* ---- report ----------------------------------------------------------------------- */

/* mkdir -p path, quietly */
int tc_mkdir(const char *path);

/* out/screen.tsv; out/llm.tsv and out/tests/; out/report.md (s or l may be NULL). */
int tc_write_screen(const char *out, const tc_funcs *f, const tc_score *s);
int tc_write_llm(const char *out, const tc_funcs *f, const tc_llm *l, int n);
int tc_write_report(const char *out, const tc_funcs *f, const tc_score *s, const tc_llm *l, int nl);

#endif
