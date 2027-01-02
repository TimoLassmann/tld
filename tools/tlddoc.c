/* tlddoc - write the tld manuals, docs/tld.md, docs/tld_cloud.md and docs/tld_doc.md, from the
 * comments in tld.h, tld_cloud.h and tld_doc.h, so the manuals follow the headers; the card docs/tld_card.md, the
 * rules of tld.h on one page, from the top comment of tld.h; and the corpus block in
 * tld_doc.h from the entries of docs/tld.md.
 *
 *   tlddoc [--check] [--out DIR] ROOT
 *   tlddoc --examples DIR ROOT
 *
 * ROOT is the repository root (it holds the three headers); DIR defaults to ROOT/docs
 * and holds the manuals (the corpus block is always written into ROOT/tld_doc.h).
 * Without --check the five outputs are made in one run; one whose file already holds
 * that text is left alone (not even its modification time changes, so a docs run that
 * changes nothing rebuilds nothing) and reported as unchanged, the others are written to
 * a temporary file beside them and renamed over them, so a failed run never leaves a
 * file, tld_doc.h above all, half written (replace_file). With --check nothing is
 * written: the exit status is 1, with the problems listed on stderr, when a manual or
 * the corpus block on disk differs from what would be generated or when a public symbol
 * has no doc comment; 0 otherwise. The output holds no dates or paths, so it is
 * byte-for-byte reproducible.
 *
 * THE CORPUS BLOCK
 *   The lines of tld_doc.h from CORPUS_BEGIN to CORPUS_END (the marker lines defined
 *   below) are replaced by: TLD__DOC_N_ENTRIES, TLD__DOC_CORPUS_ID and
 *   the array tld__doc_corpus (one tld_doc_entry per ### entry of docs/tld.md, in
 *   manual order: names, header, module, module description,
 *   declaration as the manual shows it, doc text without its code examples, and the
 *   code examples or NULL). The identifier is
 *   the FNV-1a 64 of the records (as tld_doc_corpus_id in tld_doc.h describes) and the
 *   TLD_VERSION of tld.h. The block is not documented in docs/tld_doc.md.
 *
 * --examples writes no manual and no corpus block. Each block the manual shows as C (a
 * code example in a doc comment of one of the headers) becomes its own
 * program, DIR/tld-NN.c, DIR/tld_cloud-NN.c or DIR/tld_doc-NN.c: #define lines, top-level
 * macro invocations and whole function definitions at file scope, the other lines in a
 * function returning int (0 at its end, so an example leaves with return 1 when a call
 * fails), and a main that returns its result.
 * Blocks with an #include (the USAGE lines) are skipped. tests/docs/examples.sh
 * compiles and runs them (the doc-examples, doc-examples-cloud and doc-examples-doc tests).
 *
 * Build: cc -std=c11 tools/tlddoc.c -o tlddoc -lm -lpthread (or the CMake target).
 *
 * COMMENT CONVENTION
 *   A doc comment is a comment block that ends on the line directly above a public
 *   declaration (a function prototype, a #define, a typedef, struct or enum, or an
 *   extern variable), with no blank line in between. It documents that declaration and
 *   every declaration that follows it without a blank line or another comment in
 *   between, so a family (TLD_MIN and TLD_MAX, the tld_json_get_* getters) shares
 *   one comment. #if, #ifdef, #ifndef, #else and #endif lines do not interrupt this. A
 *   comment at the end of a declaration's last line also documents that declaration.
 *
 *   Each module of tld.h starts with a "---- name ----" banner line and, directly
 *   below it, a module comment "name: what the module is for", in 1 to 4 lines. A large
 *   module may continue in parts: a banner "---- name: part ----" followed by a blank
 *   line. A part is shown as a module of its own, "name: part", without a description.
 *
 *   The top comment of each header gives the title and overview (its first paragraph,
 *   "file - what it is") and sections, each started by a line in capitals ("USAGE",
 *   "ERRORS", "LICENCE: ...") and indented beneath it. Text is plain; a block of lines
 *   that is indented further, or aligned with runs of spaces, is shown verbatim.
 *
 * WHAT IS PUBLIC
 *   Everything outside TLD_IMPLEMENTATION / TLD_CLOUD_IMPLEMENTATION /
 *   TLD_DOC_IMPLEMENTATION, split into modules (tld.h) or sections (the others) at the "---- name ----"
 *   banner lines.
 *   Skipped: anything inside #if/#ifdef ..._IMPLEMENTATION, static declarations, names
 *   that start with '_' or contain "__", include guards, macros #undef'd in the same
 *   module and forward declarations without a doc comment (the full definition
 *   is documented instead). A function-like macro whose body pastes its argument into
 *   prototypes (TLD__SORT_HEADER) is expanded where it is invoked, so tld_sort_asc_int32_t and
 *   the like are documented and indexed.
 *
 * Parsing is line-based and assumes the style of these headers.
 */
#define TLD_IMPLEMENTATION
#include "../tld.h"

#include <ctype.h>
#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define MACRO_FULL_LINES 7   /* longer macros are shown as their signature only */

/* The marker lines around the generated corpus block in tld_doc.h. */
#define CORPUS_BEGIN "/* ---- BEGIN CORPUS: generated by tools/tlddoc.c from tld.h; " \
        "do not edit ---- */"
#define CORPUS_END "/* ---- END CORPUS ---- */"

/* ------------------------------------------------------------------------ */
/* small containers                                                         */
/* ------------------------------------------------------------------------ */

typedef struct {
        char **s;
        int n;
        int n_alloc;
} strlist;

static char *xstrndup(const char *s, size_t n)
{
        char *d = NULL;
        TLD__MMALLOC(d, n + 1);
        memcpy(d, s, n);
        d[n] = 0;
        return d;
ERROR:
        return NULL;
}

static char *xstrdup(const char *s)
{
        return xstrndup(s, strlen(s));
}

static int sl_add(strlist *l, const char *s)
{
        char *c = NULL;
        if(l->n == l->n_alloc){
                l->n_alloc = l->n_alloc ? l->n_alloc * 2 : 8;
                TLD__MREALLOC(l->s, sizeof(char *) * (size_t)l->n_alloc);
        }
        c = xstrdup(s);
        TLD__ASSERT(c != NULL, "Out of memory");
        l->s[l->n++] = c;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

static int sl_has(const strlist *l, const char *s)
{
        for(int i = 0; i < l->n; i++){
                if(strcmp(l->s[i], s) == 0){
                        return 1;
                }
        }
        return 0;
}

static void sl_free(strlist *l)
{
        for(int i = 0; i < l->n; i++){
                TLD__MFREE(l->s[i]);
        }
        TLD__MFREE(l->s);
        l->n = 0;
        l->n_alloc = 0;
}

static int is_ident(int c)
{
        return isalnum((unsigned char)c) || c == '_';
}

static const char *skip_ws(const char *p)
{
        while(*p && isspace((unsigned char)*p)){
                p++;
        }
        return p;
}

static int blank(const char *s)
{
        return *skip_ws(s) == 0;
}

static int starts(const char *s, const char *prefix)
{
        return strncmp(s, prefix, strlen(prefix)) == 0;
}

static int appendf(tld_strbuf *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static int appendf(tld_strbuf *b, const char *fmt, ...)
{
        char buf[4096];
        va_list ap;
        int n;
        va_start(ap, fmt);
        n = vsnprintf(buf, sizeof buf, fmt, ap);
        va_end(ap);
        TLD__ASSERT(n >= 0 && n < (int)sizeof buf, "Formatted text too long");
        TLD__RUN(tld_strbuf_append(b, buf));
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* Append a declaration as the manual shows it: a leading "TLD_API" (the linkage macro,
   documented once in its own entry) and the spaces after it are dropped from each line. */
static int append_code(tld_strbuf *b, const char *code)
{
        const char *p = code;
        while(*p){
                const char *nl = strchr(p, '\n');
                size_t len = nl ? (size_t)(nl - p + 1) : strlen(p);
                if(strncmp(p, "TLD_API ", 8) == 0){
                        size_t skip = 7;
                        while(skip < len && p[skip] == ' '){
                                skip++;
                        }
                        p += skip;
                        len -= skip;
                }
                TLD__RUN(tld_strbuf_append_n(b, p, len));
                p += len;
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* Capitalise the first letter of a sentence, unless its first word is an identifier
   (contains '_' or a digit, e.g. tld_strbuf), which keeps its spelling. */
static void cap_first(char *s)
{
        size_t i = 0;
        while(isalnum((unsigned char)s[i]) || s[i] == '_'){
                if(s[i] == '_' || isdigit((unsigned char)s[i])){
                        return;
                }
                i++;
        }
        s[0] = (char)toupper((unsigned char)s[0]);
}

/* ------------------------------------------------------------------------ */
/* the parsed header                                                        */
/* ------------------------------------------------------------------------ */

enum { IT_BLANK, IT_COMMENT, IT_COND, IT_OTHER, IT_IGNORE, IT_DECL };
enum { D_FUNC, D_MACRO, D_TYPE, D_FWD, D_VAR, D_INVOKE };

typedef struct {
        int kind;
        int first;              /* source lines first..last */
        int last;
        int cond;               /* IT_COND: +1 opens, -1 closes, 0 #else / #elif */
        int dkind;              /* IT_DECL */
        int is_static;
        strlist names;          /* names declared */
        strlist kinds;          /* "function", "macro", ... per name */
        strlist extra;          /* enum constants, for the index */
        strlist generic;        /* D_INVOKE: names with <param> for the heading */
        char *code;             /* text shown in the manual */
        char *trail;            /* comment at the end of the last line */
        char *text;             /* IT_COMMENT: the comment text */
        int dead;               /* IT_COMMENT: commented-out code */
} item;

typedef struct {
        strlist names;
        strlist kinds;
        strlist extra;
        char *heading;          /* NULL: the names */
        tld_strbuf *code;
        char *doc;
        strlist trails;
        int n_decl;
        int n_trailed;
} entry;

typedef struct {
        char *name;             /* the name on the banner line */
        char *title;
        char *desc;             /* module comment without "title: " */
        char *anchor;
        entry **e;
        int n_e;
        int n_alloc;
} module;

typedef struct {
        char *file;             /* "tld.h" */
        char **l;               /* lines, without newline */
        int n;
        int n_alloc;
        uint8_t *skip;          /* line lies inside an ..._IMPLEMENTATION conditional */
        int top_end;            /* last line of the top comment */
        char *top;              /* the cleaned top comment */
        module **m;
        int n_m;
        int m_alloc;
        tld_hash *templates;    /* macro name -> "param\001body" */
        tld_hash *seen;         /* public names already documented */
} header;

static void item_clear(item *it)
{
        sl_free(&it->names);
        sl_free(&it->kinds);
        sl_free(&it->extra);
        sl_free(&it->generic);
        TLD__MFREE(it->code);
        TLD__MFREE(it->trail);
        TLD__MFREE(it->text);
}

static void entry_free(entry *e)
{
        if(e){
                sl_free(&e->names);
                sl_free(&e->kinds);
                sl_free(&e->extra);
                sl_free(&e->trails);
                TLD__MFREE(e->heading);
                TLD__MFREE(e->doc);
                tld_strbuf_free(e->code);
                TLD__MFREE(e);
        }
}

static void module_free(module *m)
{
        if(m){
                for(int i = 0; i < m->n_e; i++){
                        entry_free(m->e[i]);
                }
                TLD__MFREE(m->e);
                TLD__MFREE(m->name);
                TLD__MFREE(m->title);
                TLD__MFREE(m->desc);
                TLD__MFREE(m->anchor);
                TLD__MFREE(m);
        }
}

static void header_free(header *h)
{
        if(h){
                for(int i = 0; i < h->n; i++){
                        TLD__MFREE(h->l[i]);
                }
                TLD__MFREE(h->l);
                TLD__MFREE(h->skip);
                TLD__MFREE(h->top);
                TLD__MFREE(h->file);
                for(int i = 0; i < h->n_m; i++){
                        module_free(h->m[i]);
                }
                TLD__MFREE(h->m);
                tld_hash_free(h->templates);
                tld_hash_free(h->seen);
                TLD__MFREE(h);
        }
}

/* ------------------------------------------------------------------------ */
/* reading                                                                  */
/* ------------------------------------------------------------------------ */

/* The file at path, which must not contain NUL bytes. */
static int read_file(const char *path, tld_strbuf **out)
{
        tld_strbuf *b = NULL;
        TLD__RUN(tld_path_read(path, &b));
        TLD__ASSERT(memchr(b->str, 0, (size_t) b->len) == NULL, "%s contains a NUL byte", path);
        *out = b;
        return TLD_OK;
ERROR:
        tld_strbuf_free(b);
        return TLD_FAIL;
}

static int add_line(header *h, const char *s, size_t n)
{
        if(h->n == h->n_alloc){
                h->n_alloc = h->n_alloc ? h->n_alloc * 2 : 1024;
                TLD__MREALLOC(h->l, sizeof(char *) * (size_t)h->n_alloc);
        }
        h->l[h->n] = xstrndup(s, n);
        TLD__ASSERT(h->l[h->n] != NULL, "Out of memory");
        h->n++;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* Does a '/' '*' comment that is open at the start of s stay open at its end? Strings
 * and character constants are skipped. */
static int comment_open_after(const char *s, int open)
{
        for(const char *p = s; *p; p++){
                if(open){
                        if(p[0] == '*' && p[1] == '/'){
                                open = 0;
                                p++;
                        }
                }else if(p[0] == '/' && p[1] == '*'){
                        open = 1;
                        p++;
                }else if(p[0] == '/' && p[1] == '/'){
                        break;
                }else if(*p == '"' || *p == '\''){
                        char q = *p++;
                        while(*p && *p != q){
                                if(*p == '\\' && p[1]){
                                        p++;
                                }
                                p++;
                        }
                        if(!*p){
                                break;
                        }
                }
        }
        return open;
}

/* The directive of a preprocessor line ("define", "ifdef", ...) into d; 0 if none. */
static int directive(const char *line, char *d, size_t dn)
{
        const char *p = skip_ws(line);
        size_t n = 0;
        if(*p != '#'){
                return 0;
        }
        p = skip_ws(p + 1);
        while(is_ident(p[n]) && n + 1 < dn){
                d[n] = p[n];
                n++;
        }
        d[n] = 0;
        return 1;
}

/* Mark the lines inside #if / #ifdef conditionals that mention _IMPLEMENTATION. */
static int mark_skip(header *h)
{
        int open = 0;
        int depth = 0;
        TLD__MMALLOC(h->skip, (size_t)h->n + 1);
        for(int i = 0; i < h->n; i++){
                char d[32];
                int was_open = open;
                open = comment_open_after(h->l[i], open);
                if(was_open || !directive(h->l[i], d, sizeof d)){
                        h->skip[i] = depth > 0;
                        continue;
                }
                if(depth > 0){
                        h->skip[i] = 1;
                        if(starts(d, "if")){
                                depth++;
                        }else if(strcmp(d, "endif") == 0){
                                depth--;
                        }
                        continue;
                }
                if((strcmp(d, "if") == 0 || strcmp(d, "ifdef") == 0) &&
                   strstr(h->l[i], "_IMPLEMENTATION")){
                        depth = 1;
                        h->skip[i] = 1;
                }
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* ------------------------------------------------------------------------ */
/* comment text                                                             */
/* ------------------------------------------------------------------------ */

/* The text of the comment on lines first..last: comment markers and the leading
 * " * " removed, the common indentation removed, lines joined with '\n'. */
static int clean_comment(header *h, int first, int last, char **out)
{
        strlist lines = {0};
        tld_strbuf *b = NULL;
        int min_ind = 1 << 20;
        for(int i = first; i <= last; i++){
                const char *s = h->l[i];
                const char *p;
                const char *e;
                char *t;
                if(i == first){
                        p = strstr(s, "/*");
                        if(p){
                                p += 2;
                        }else{
                                p = strstr(s, "//");
                                p = p ? p + 2 : s;
                        }
                        if(*p == ' '){
                                p++;
                        }
                }else{
                        p = skip_ws(s);
                        if(starts(p, "//")){
                                p += 2;
                                if(*p == ' '){
                                        p++;
                                }
                        }else if(p[0] == '*' && p[1] != '/'){
                                p++;
                                if(*p == ' '){
                                        p++;
                                }
                        }
                }
                e = strstr(p, "*/");
                if(e == NULL){
                        e = p + strlen(p);
                }
                while(e > p && isspace((unsigned char)e[-1])){
                        e--;
                }
                t = xstrndup(p, (size_t)(e - p));
                TLD__ASSERT(t != NULL, "Out of memory");
                if(sl_add(&lines, t) != TLD_OK){
                        TLD__MFREE(t);
                        TLD__ERROR_MSG("Out of memory");
                }
                TLD__MFREE(t);
        }
        while(lines.n && lines.s[lines.n - 1][0] == 0){
                TLD__MFREE(lines.s[lines.n - 1]);
                lines.n--;
        }
        for(int i = 0; i < lines.n; i++){
                if(lines.s[i][0]){
                        int ind = (int)(skip_ws(lines.s[i]) - lines.s[i]);
                        if(ind < min_ind){
                                min_ind = ind;
                        }
                }
        }
        TLD__RUN(tld_strbuf_alloc(&b, 256));
        for(int i = 0; i < lines.n; i++){
                const char *s = lines.s[i];
                if((int)strlen(s) >= min_ind){
                        s += min_ind;
                }
                TLD__RUN(tld_strbuf_append(b, (char *)s));
                if(i + 1 < lines.n){
                        TLD__RUN(tld_strbuf_append_char(b, '\n'));
                }
        }
        *out = xstrdup(TLD_STR(b));
        TLD__ASSERT(*out != NULL, "Out of memory");
        tld_strbuf_free(b);
        sl_free(&lines);
        return TLD_OK;
ERROR:
        tld_strbuf_free(b);
        sl_free(&lines);
        return TLD_FAIL;
}

/* ------------------------------------------------------------------------ */
/* declarations                                                             */
/* ------------------------------------------------------------------------ */

/* The identifier that ends just before s[pos] (spaces, '*' and [...] skipped). */
static int ident_before(const char *s, int pos, char *out, size_t on)
{
        int e = pos;
        int b;
        for(;;){
                while(e > 0 && (isspace((unsigned char)s[e - 1]) || s[e - 1] == '*')){
                        e--;
                }
                if(e > 0 && s[e - 1] == ']'){
                        while(e > 0 && s[e - 1] != '['){
                                e--;
                        }
                        if(e > 0){
                                e--;
                        }
                        continue;
                }
                break;
        }
        b = e;
        while(b > 0 && is_ident(s[b - 1])){
                b--;
        }
        if(b == e || (size_t)(e - b) >= on){
                return TLD_FAIL;
        }
        memcpy(out, s + b, (size_t)(e - b));
        out[e - b] = 0;
        return TLD_OK;
}

static int ident_at(const char *s, char *out, size_t on)
{
        size_t n = 0;
        s = skip_ws(s);
        while(is_ident(s[n]) && n + 1 < on){
                out[n] = s[n];
                n++;
        }
        out[n] = 0;
        return n ? TLD_OK : TLD_FAIL;
}

/* Is name public? */
static int public_name(const char *name)
{
        return name[0] != '_' && strstr(name, "__") == NULL;
}

static int item_name(item *it, const char *name, const char *kind)
{
        if(!public_name(name) || sl_has(&it->names, name)){
                return TLD_OK;
        }
        TLD__RUN(sl_add(&it->names, name));
        TLD__RUN(sl_add(&it->kinds, kind));
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* The constants of the enum body starting at the '{' at s. */
static int enum_constants(const char *s, strlist *out)
{
        int depth = 0;
        const char *p = s;
        int want = 1;
        for(; *p; p++){
                if(*p == '{'){
                        depth++;
                        want = depth == 1;
                        continue;
                }
                if(*p == '}'){
                        if(--depth == 0){
                                break;
                        }
                        continue;
                }
                if(depth == 1 && *p == ','){
                        want = 1;
                        continue;
                }
                if(depth == 1 && want && is_ident(*p)){
                        char name[256];
                        TLD__RUN(ident_at(p, name, sizeof name));
                        if(public_name(name)){
                                TLD__RUN(sl_add(out, name));
                        }
                        p += strlen(name) - 1;
                        want = 0;
                }
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* Classify the statement s (comments removed, spaces collapsed). */
static int classify(item *it, const char *s)
{
        char name[256];
        const char *brace = strchr(s, '{');
        const char *semi = strrchr(s, ';');
        int pos = semi ? (int)(semi - s) : (int)strlen(s);

        if(starts(s, "static ")){
                it->is_static = 1;
                return TLD_OK;
        }
        if(starts(s, "typedef ")){
                const char *paren = NULL;
                if(brace){
                        const char *close = strrchr(s, '}');
                        TLD__ASSERT(close != NULL, "Unbalanced braces in: %s", s);
                        TLD__RUN(ident_at(close + 1, name, sizeof name));
                        it->dkind = D_TYPE;
                        TLD__RUN(item_name(it, name, "type"));
                        if(starts(s, "typedef enum")){
                                TLD__RUN(enum_constants(brace, &it->extra));
                        }
                        return TLD_OK;
                }
                if(strstr(s, "(*")){
                        TLD__RUN(ident_at(strstr(s, "(*") + 2, name, sizeof name));
                        it->dkind = D_TYPE;
                        return item_name(it, name, "type");
                }
                if((paren = strchr(s, '(')) != NULL){
                        /* a function type, typedef RET NAME(PARAMS); */
                        TLD__RUN(ident_before(s, (int)(paren - s), name, sizeof name));
                        it->dkind = D_TYPE;
                        return item_name(it, name, "type");
                }
                TLD__RUN(ident_before(s, pos, name, sizeof name));
                it->dkind = (starts(s, "typedef struct") || starts(s, "typedef union") ||
                             starts(s, "typedef enum")) ? D_FWD : D_TYPE;
                return item_name(it, name, "type");
        }
        if(starts(s, "struct") || starts(s, "union") || starts(s, "enum")){
                const char *p = s + (s[0] == 'u' ? 5 : s[0] == 's' ? 6 : 4);
                int tagged;
                if(is_ident(*p)){
                        goto FUNC_OR_VAR;       /* e.g. "structure x;" */
                }
                tagged = ident_at(p, name, sizeof name) == TLD_OK;
                if(brace == NULL){
                        TLD__ASSERT(tagged, "Cannot read: %s", s);
                        it->dkind = D_FWD;
                        return item_name(it, name, "type");
                }
                it->dkind = D_TYPE;
                if(tagged && skip_ws(p) + strlen(name) <= brace){
                        TLD__RUN(item_name(it, name, "type"));
                        if(starts(s, "enum")){
                                TLD__RUN(enum_constants(brace, &it->extra));
                        }
                        return TLD_OK;
                }
                if(starts(s, "enum")){
                        /* anonymous enum: the constants are the symbols */
                        strlist c = {0};
                        if(enum_constants(brace, &c) != TLD_OK){
                                sl_free(&c);
                                TLD__ERROR_MSG("Cannot read enum: %s", s);
                        }
                        for(int i = 0; i < c.n; i++){
                                if(item_name(it, c.s[i], "constant") != TLD_OK){
                                        sl_free(&c);
                                        TLD__ERROR_MSG("Out of memory");
                                }
                        }
                        sl_free(&c);
                }
                return TLD_OK;
        }
FUNC_OR_VAR:
        if(strchr(s, '(')){
                TLD__RUN(ident_before(s, (int)(strchr(s, '(') - s), name, sizeof name));
                it->dkind = D_FUNC;
                return item_name(it, name, "function");
        }
        TLD__RUN(ident_before(s, pos, name, sizeof name));
        it->dkind = D_VAR;
        return item_name(it, name, "variable");
ERROR:
        return TLD_FAIL;
}

/* Expand the one-parameter macro template "param\001body" for arg into prototypes,
 * one per line, and their names. */
static int expand_template(const char *tmpl, const char *arg, tld_strbuf *code, strlist *names)
{
        const char *sep = strchr(tmpl, '\001');
        char param[128];
        tld_strbuf *b = NULL;
        tld_strbuf *stmt = NULL;
        size_t pn;
        TLD__ASSERT(sep != NULL, "Bad template");
        pn = (size_t)(sep - tmpl);
        TLD__ASSERT(pn < sizeof param, "Bad template");
        memcpy(param, tmpl, pn);
        param[pn] = 0;
        TLD__RUN(tld_strbuf_alloc(&b, 256));
        for(const char *p = sep + 1; *p;){
                if(p[0] == '#' && p[1] == '#'){
                        while(b->len && b->str[b->len - 1] == ' '){
                                b->len--;
                                b->str[b->len] = 0;
                        }
                        p = skip_ws(p + 2);
                        continue;
                }
                if(is_ident(*p)){
                        size_t n = 0;
                        while(is_ident(p[n])){
                                n++;
                        }
                        if(n == pn && strncmp(p, param, n) == 0){
                                TLD__RUN(tld_strbuf_append(b, (char *)arg));
                        }else{
                                TLD__RUN(tld_strbuf_append_n(b, p, n));
                        }
                        p += n;
                        continue;
                }
                if(isspace((unsigned char)*p)){
                        if(b->len && b->str[b->len - 1] != ' '){
                                TLD__RUN(tld_strbuf_append_char(b, ' '));
                        }
                        p++;
                        continue;
                }
                TLD__RUN(tld_strbuf_append_char(b, *p));
                p++;
        }
        /* split into statements; drop the space before '(' */
        TLD__RUN(tld_strbuf_alloc(&stmt, 256));
        for(int i = 0; i < b->len; i++){
                char c = (char)b->str[i];
                if(c == ' ' && i + 1 < b->len && b->str[i + 1] == '('){
                        continue;
                }
                if(c == ' ' && stmt->len == 0){
                        continue;
                }
                TLD__RUN(tld_strbuf_append_char(stmt, c));
                if(c == ';'){
                        char name[256];
                        const char *s = TLD_STR(stmt);
                        const char *paren = strchr(s, '(');
                        const char *nb;
                        TLD__ASSERT(paren != NULL, "Template does not declare a function: %s", s);
                        /* the name; '<' and '>' belong to it in the generic form */
                        nb = paren;
                        while(nb > s && (is_ident(nb[-1]) || nb[-1] == '<' || nb[-1] == '>')){
                                nb--;
                        }
                        TLD__ASSERT(nb < paren && (size_t)(paren - nb) < sizeof name,
                               "Template does not declare a function: %s", s);
                        memcpy(name, nb, (size_t)(paren - nb));
                        name[paren - nb] = 0;
                        if(names){
                                TLD__RUN(sl_add(names, name));
                        }
                        if(code){
                                TLD__RUN(tld_strbuf_append(code, (char *)s));
                                TLD__RUN(tld_strbuf_append_char(code, '\n'));
                        }
                        TLD__RUN(tld_strbuf_clear(stmt));
                }
        }
        tld_strbuf_free(b);
        tld_strbuf_free(stmt);
        return TLD_OK;
ERROR:
        tld_strbuf_free(b);
        tld_strbuf_free(stmt);
        return TLD_FAIL;
}

/* Lines first..last joined with '\n' (no final newline). */
static char *join_lines(header *h, int first, int last)
{
        tld_strbuf *b = NULL;
        char *r = NULL;
        TLD__RUN(tld_strbuf_alloc(&b, 256));
        for(int i = first; i <= last; i++){
                TLD__RUN(tld_strbuf_append(b, h->l[i]));
                if(i < last){
                        TLD__RUN(tld_strbuf_append_char(b, '\n'));
                }
        }
        r = xstrdup(TLD_STR(b));
        tld_strbuf_free(b);
        return r;
ERROR:
        tld_strbuf_free(b);
        return NULL;
}

/* A #define spanning lines first..last. */
static int lex_define(header *h, item *it, int first, int last, const char *last_ifndef)
{
        tld_strbuf *body = NULL;
        char name[256];
        char params[256];
        const char *p = skip_ws(h->l[first]);
        const char *q;
        int fnlike = 0;
        int n_params = 1;

        p = skip_ws(p + 1);             /* '#' */
        p = skip_ws(p + 6);             /* "define" */
        TLD__RUN(ident_at(p, name, sizeof name));
        q = p + strlen(name);
        params[0] = 0;
        if(*q == '('){
                const char *e = strchr(q, ')');
                TLD__ASSERT(e != NULL, "Unclosed macro parameters: %s", h->l[first]);
                TLD__ASSERT((size_t)(e - q - 1) < sizeof params, "Too many parameters");
                memcpy(params, q + 1, (size_t)(e - q - 1));
                params[e - q - 1] = 0;
                fnlike = 1;
                for(const char *c = params; *c; c++){
                        n_params += *c == ',';
                }
                q = e + 1;
        }
        /* the body, continuation lines joined */
        TLD__RUN(tld_strbuf_alloc(&body, 256));
        for(int i = first; i <= last; i++){
                const char *s = i == first ? q : h->l[i];
                size_t n = strlen(s);
                if(n && s[n - 1] == '\\'){
                        n--;
                }
                TLD__RUN(tld_strbuf_append_n(body, s, n));
                TLD__RUN(tld_strbuf_append_char(body, ' '));
        }
        if(blank(TLD_STR(body)) && strcmp(name, last_ifndef) == 0){
                it->kind = IT_IGNORE;   /* include guard */
                tld_strbuf_free(body);
                return TLD_OK;
        }
        it->kind = IT_DECL;
        it->dkind = D_MACRO;
        TLD__RUN(item_name(it, name, "macro"));
        if(fnlike && n_params == 1 && strstr(TLD_STR(body), "##")){
                tld_strbuf *t = NULL;
                char pname[128];
                TLD__RUN(ident_at(params, pname, sizeof pname));
                TLD__RUN(tld_strbuf_alloc(&t, 256));
                if(tld_strbuf_append(t, pname) != TLD_OK || tld_strbuf_append_char(t, '\001') != TLD_OK ||
                   tld_strbuf_append(t, TLD_STR(body)) != TLD_OK ||
                   tld_hash_add(&h->templates, name, TLD_STR(t)) != TLD_OK){
                        tld_strbuf_free(t);
                        TLD__ERROR_MSG("Out of memory");
                }
                tld_strbuf_free(t);
        }
        if(last - first + 1 <= MACRO_FULL_LINES){
                it->code = join_lines(h, first, last);
        }else{
                tld_strbuf *sig = NULL;
                TLD__RUN(tld_strbuf_alloc(&sig, 128));
                if(appendf(sig, "#define %s%s%s%s ...", name, fnlike ? "(" : "", params,
                           fnlike ? ")" : "") != TLD_OK){
                        tld_strbuf_free(sig);
                        TLD__ERROR_MSG("Out of memory");
                }
                it->code = xstrdup(TLD_STR(sig));
                tld_strbuf_free(sig);
        }
        TLD__ASSERT(it->code != NULL, "Out of memory");
        tld_strbuf_free(body);
        return TLD_OK;
ERROR:
        tld_strbuf_free(body);
        return TLD_FAIL;
}

/* A C statement starting at line first: read up to the ';' that ends it. */
static int lex_statement(header *h, item *it, int first, int end, int *lastp)
{
        tld_strbuf *s = NULL;
        int depth = 0;
        int open = 0;
        int done = 0;
        int i;
        TLD__RUN(tld_strbuf_alloc(&s, 256));
        for(i = first; i < end && !done; i++){
                const char *p = h->l[i];
                TLD__ASSERT(!h->skip[i], "Declaration runs into an implementation block at %s:%d",
                       h->file, first + 1);
                for(; *p; p++){
                        if(open){
                                if(p[0] == '*' && p[1] == '/'){
                                        open = 0;
                                        p++;
                                }
                                continue;
                        }
                        if(p[0] == '/' && p[1] == '*'){
                                open = 1;
                                p++;
                                continue;
                        }
                        if(p[0] == '/' && p[1] == '/'){
                                break;
                        }
                        if(*p == '{' || *p == '('){
                                depth++;
                        }else if(*p == '}' || *p == ')'){
                                depth--;
                        }
                        if(isspace((unsigned char)*p)){
                                if(s->len && s->str[s->len - 1] != ' '){
                                        TLD__RUN(tld_strbuf_append_char(s, ' '));
                                }
                                continue;
                        }
                        TLD__RUN(tld_strbuf_append_char(s, *p));
                        if(*p == ';' && depth == 0){
                                const char *t = skip_ws(p + 1);
                                done = 1;
                                if(starts(t, "/*")){
                                        const char *e = strstr(t, "*/");
                                        t = skip_ws(t + 2);
                                        if(e){
                                                while(e > t && isspace((unsigned char)e[-1])){
                                                        e--;
                                                }
                                                it->trail = xstrndup(t, (size_t)(e - t));
                                        }
                                }
                                break;
                        }
                }
                if(s->len && s->str[s->len - 1] != ' '){
                        TLD__RUN(tld_strbuf_append_char(s, ' '));
                }
        }
        TLD__ASSERT(done, "%s:%d: declaration without ';'", h->file, first + 1);
        *lastp = i - 1;
        it->kind = IT_DECL;
        TLD__RUN(classify(it, TLD_STR(s)));
        it->code = join_lines(h, first, i - 1);
        TLD__ASSERT(it->code != NULL, "Out of memory");
        tld_strbuf_free(s);
        return TLD_OK;
ERROR:
        tld_strbuf_free(s);
        return TLD_FAIL;
}

/* Is line a bare invocation NAME(ARG) of a template macro? */
static int is_invocation(header *h, const char *line, char *name, size_t nn, char *arg, size_t an)
{
        const char *p = skip_ws(line);
        const char *v = NULL;
        if(ident_at(p, name, nn) != TLD_OK){
                return 0;
        }
        p += strlen(name);
        if(*p != '('){
                return 0;
        }
        if(ident_at(p + 1, arg, an) != TLD_OK){
                return 0;
        }
        p = skip_ws(p + 1);
        p += strlen(arg);
        p = skip_ws(p);
        if(*p != ')' || !blank(p + 1)){
                return 0;
        }
        return h->templates && tld_hash_get(h->templates, name, &v) == TLD_OK;
}

/* Split lines begin..end-1 into items. */
static int lex(header *h, int begin, int end, item **out, int *n_out)
{
        item *it = NULL;
        int n = 0;
        int alloc = 0;
        char last_ifndef[256] = "";
        int i = begin;
        while(i < end){
                item *cur;
                const char *s = h->l[i];
                const char *t = skip_ws(s);
                char d[32];
                if(n == alloc){
                        alloc = alloc ? alloc * 2 : 64;
                        TLD__MREALLOC(it, sizeof(item) * (size_t)alloc);
                }
                cur = &it[n];
                memset(cur, 0, sizeof *cur);
                cur->first = i;
                cur->last = i;
                n++;
                if(h->skip[i] || *t == 0){
                        cur->kind = IT_BLANK;
                        i++;
                        continue;
                }
                if(starts(t, "/*")){
                        int j = i;
                        while(j < end && !strstr(j == i ? t : h->l[j], "*/")){
                                j++;
                        }
                        TLD__ASSERT(j < end, "%s:%d: unterminated comment", h->file, i + 1);
                        cur->kind = IT_COMMENT;
                        cur->last = j;
                        TLD__RUN(clean_comment(h, i, j, &cur->text));
                        {
                                const char *e = cur->text + strlen(cur->text);
                                while(e > cur->text && isspace((unsigned char)e[-1])){
                                        e--;
                                }
                                /* a one-line comment ending in ';' is commented-out code */
                                cur->dead = j == i && e > cur->text && e[-1] == ';';
                        }
                        i = j + 1;
                        continue;
                }
                if(starts(t, "//")){
                        int j = i;
                        while(j + 1 < end && starts(skip_ws(h->l[j + 1]), "//")){
                                j++;
                        }
                        cur->kind = IT_COMMENT;
                        cur->last = j;
                        TLD__RUN(clean_comment(h, i, j, &cur->text));
                        i = j + 1;
                        continue;
                }
                if(directive(s, d, sizeof d)){
                        int j = i;
                        while(j + 1 < end && strlen(h->l[j]) && h->l[j][strlen(h->l[j]) - 1] == '\\'){
                                j++;
                        }
                        cur->last = j;
                        if(strcmp(d, "define") == 0){
                                TLD__RUN(lex_define(h, cur, i, j, last_ifndef));
                                last_ifndef[0] = 0;
                        }else if(starts(d, "if") || strcmp(d, "else") == 0 ||
                                 strcmp(d, "elif") == 0 || strcmp(d, "endif") == 0){
                                cur->kind = IT_COND;
                                cur->cond = starts(d, "if") ? 1 : strcmp(d, "endif") == 0 ? -1 : 0;
                                last_ifndef[0] = 0;
                                if(strcmp(d, "ifndef") == 0){
                                        const char *p = skip_ws(skip_ws(t + 1) + 6);
                                        if(ident_at(p, last_ifndef, sizeof last_ifndef) != TLD_OK){
                                                last_ifndef[0] = 0;
                                        }
                                }
                        }else{
                                cur->kind = IT_OTHER;
                                last_ifndef[0] = 0;
                        }
                        i = j + 1;
                        continue;
                }
                last_ifndef[0] = 0;
                if(starts(t, "extern \"C\"") || strcmp(t, "}") == 0){
                        cur->kind = IT_IGNORE;  /* C++ linkage block */
                        i++;
                        continue;
                }
                {
                        char name[256];
                        char arg[256];
                        if(is_invocation(h, s, name, sizeof name, arg, sizeof arg)){
                                const char *tmpl = NULL;
                                tld_strbuf *code = NULL;
                                char generic[300];
                                strlist names = {0};
                                TLD__RUN(tld_hash_get(h->templates, name, &tmpl));
                                TLD__RUN(tld_strbuf_alloc(&code, 256));
                                cur->kind = IT_DECL;
                                cur->dkind = D_INVOKE;
                                {
                                        /* the generic names use <param> */
                                        size_t pn = (size_t)(strchr(tmpl, '\001') - tmpl);
                                        TLD__ASSERT(pn + 3 < sizeof generic, "Parameter name too long");
                                        generic[0] = '<';
                                        memcpy(generic + 1, tmpl, pn);
                                        generic[pn + 1] = '>';
                                        generic[pn + 2] = 0;
                                }
                                if(expand_template(tmpl, arg, code, &names) != TLD_OK ||
                                   expand_template(tmpl, generic, NULL, &cur->generic) != TLD_OK){
                                        tld_strbuf_free(code);
                                        sl_free(&names);
                                        TLD__ERROR_MSG("Cannot expand %s(%s)", name, arg);
                                }
                                for(int k = 0; k < names.n; k++){
                                        if(item_name(cur, names.s[k], "function") != TLD_OK){
                                                tld_strbuf_free(code);
                                                sl_free(&names);
                                                TLD__ERROR_MSG("Out of memory");
                                        }
                                }
                                sl_free(&names);
                                if(code->len && code->str[code->len - 1] == '\n'){
                                        code->len--;
                                        code->str[code->len] = 0;
                                }
                                cur->code = xstrdup(TLD_STR(code));
                                tld_strbuf_free(code);
                                TLD__ASSERT(cur->code != NULL, "Out of memory");
                                i++;
                                continue;
                        }
                }
                {
                        int last = i;
                        TLD__RUN(lex_statement(h, cur, i, end, &last));
                        cur->last = last;
                        i = last + 1;
                }
        }
        *out = it;
        *n_out = n;
        return TLD_OK;
ERROR:
        for(int k = 0; k < n; k++){
                item_clear(&it[k]);
        }
        TLD__MFREE(it);
        return TLD_FAIL;
}

/* ------------------------------------------------------------------------ */
/* grouping items into documented entries                                   */
/* ------------------------------------------------------------------------ */

static int module_add_entry(module *m, entry *e)
{
        if(m->n_e == m->n_alloc){
                m->n_alloc = m->n_alloc ? m->n_alloc * 2 : 16;
                TLD__MREALLOC(m->e, sizeof(entry *) * (size_t)m->n_alloc);
        }
        m->e[m->n_e++] = e;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

static int entry_new(entry **out, const char *doc)
{
        entry *e = NULL;
        TLD__MMALLOC(e, sizeof(entry));
        TLD__RUN(tld_strbuf_alloc(&e->code, 256));
        if(doc){
                e->doc = xstrdup(doc);
                TLD__ASSERT(e->doc != NULL, "Out of memory");
        }
        *out = e;
        return TLD_OK;
ERROR:
        entry_free(e);
        return TLD_FAIL;
}

/* Append a code line to the entry. */
static int entry_code(entry *e, const char *s)
{
        if(e->code->len){
                TLD__RUN(tld_strbuf_append_char(e->code, '\n'));
        }
        TLD__RUN(tld_strbuf_append(e->code, (char *)s));
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* Close the current entry: add the #endif lines held after it while conditionals it
 * opened are still open, then keep it if it declares anything. */
static int entry_close(header *h, module *m, entry **cur, item *it, int *held, int *n_held,
                       int *balance)
{
        entry *e = *cur;
        if(e == NULL){
                *n_held = 0;
                return TLD_OK;
        }
        for(int k = 0; k < *n_held && *balance > 0; k++){
                item *x = &it[held[k]];
                if(x->kind == IT_COND && x->cond < 0){
                        TLD__RUN(entry_code(e, h->l[x->first]));
                        (*balance)--;
                }else{
                        break;
                }
        }
        *n_held = 0;
        *balance = 0;
        *cur = NULL;
        if(e->names.n == 0){
                entry_free(e);
                return TLD_OK;
        }
        TLD__RUN(module_add_entry(m, e));
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

static int set_module_comment(module *m, const char *text)
{
        const char *colon = strchr(text, ':');
        const char *nl = strchr(text, '\n');
        int words = 1;
        if(colon && (nl == NULL || colon < nl) && colon - text < 40){
                for(const char *p = text; p < colon; p++){
                        words += *p == ' ';
                }
        }
        if(colon && words <= 3 && (nl == NULL || colon < nl) && colon - text < 40){
                TLD__MFREE(m->title);
                m->title = xstrndup(text, (size_t)(colon - text));
                TLD__ASSERT(m->title != NULL, "Out of memory");
                text = skip_ws(colon + 1);
        }
        m->desc = xstrdup(text);
        TLD__ASSERT(m->desc != NULL, "Out of memory");
        if(m->desc[0]){
                cap_first(m->desc);
        }
        /* one paragraph: join the lines */
        for(char *p = m->desc; *p; p++){
                if(*p == '\n'){
                        *p = ' ';
                }
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

static int make_anchor(const char *prefix, const char *title, char **out)
{
        tld_strbuf *b = NULL;
        TLD__RUN(tld_strbuf_alloc(&b, 64));
        TLD__RUN(tld_strbuf_append(b, (char *)prefix));
        for(const char *p = title; *p; p++){
                if(isalnum((unsigned char)*p) || *p == '_'){
                        TLD__RUN(tld_strbuf_append_char(b, (char)tolower((unsigned char)*p)));
                }else if((*p == ' ' || *p == '-' || *p == '/' || *p == '.') && b->len &&
                         b->str[b->len - 1] != '-'){
                        TLD__RUN(tld_strbuf_append_char(b, '-'));
                }
        }
        while(b->len && b->str[b->len - 1] == '-'){
                b->len--;
                b->str[b->len] = 0;
        }
        *out = xstrdup(TLD_STR(b));
        tld_strbuf_free(b);
        return *out ? TLD_OK : TLD_FAIL;
ERROR:
        tld_strbuf_free(b);
        return TLD_FAIL;
}

/* Undefined names (#undef) in lines begin..end-1. */
static int undefs(header *h, int begin, int end, strlist *out)
{
        for(int i = begin; i < end; i++){
                char d[32];
                if(!h->skip[i] && directive(h->l[i], d, sizeof d) && strcmp(d, "undef") == 0){
                        char name[256];
                        const char *p = skip_ws(skip_ws(skip_ws(h->l[i]) + 1) + 5);
                        if(ident_at(p, name, sizeof name) == TLD_OK){
                                TLD__RUN(sl_add(out, name));
                        }
                }
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

static int parse_module(header *h, const char *name, int begin, int end)
{
        module *m = NULL;
        item *it = NULL;
        int n = 0;
        entry *cur = NULL;
        const char *pending = NULL;
        int held[256];
        int n_held = 0;
        int balance = 0;
        strlist undef = {0};
        const char *v = NULL;

        TLD__MMALLOC(m, sizeof(module));
        m->name = xstrdup(name);
        TLD__ASSERT(m->name != NULL, "Out of memory");
        m->title = xstrdup(name);
        TLD__ASSERT(m->title != NULL, "Out of memory");

        TLD__RUN(undefs(h, begin, end, &undef));
        TLD__RUN(lex(h, begin, end, &it, &n));

        for(int k = 0; k < n; k++){
                item *x = &it[k];
                if(k == 0 && x->kind == IT_COMMENT && x->first == begin){
                        TLD__RUN(set_module_comment(m, x->text));
                        continue;
                }
                switch(x->kind){
                case IT_BLANK:
                case IT_OTHER:
                        TLD__RUN(entry_close(h, m, &cur, it, held, &n_held, &balance));
                        pending = NULL;
                        break;
                case IT_COMMENT:
                        TLD__RUN(entry_close(h, m, &cur, it, held, &n_held, &balance));
                        pending = x->dead ? NULL : x->text;
                        break;
                case IT_COND:
                case IT_IGNORE:
                        if((cur || pending) && x->kind == IT_COND){
                                TLD__ASSERT(n_held < (int)(sizeof held / sizeof held[0]),
                                       "Too many conditionals");
                                held[n_held++] = k;
                        }
                        break;
                case IT_DECL:{
                        int fresh = cur == NULL;
                        int had = x->names.n;
                        int in_cur = 0;
                        /* names #undef'd here or already documented (in this entry: a
                         * second definition under #else) */
                        for(int j = 0; j < x->names.n;){
                                int dup = cur && sl_has(&cur->names, x->names.s[j]);
                                in_cur += dup;
                                if(dup || sl_has(&undef, x->names.s[j]) ||
                                   (h->seen && tld_hash_get(h->seen, x->names.s[j], &v) == TLD_OK)){
                                        TLD__MFREE(x->names.s[j]);
                                        TLD__MFREE(x->kinds.s[j]);
                                        for(int q = j + 1; q < x->names.n; q++){
                                                x->names.s[q - 1] = x->names.s[q];
                                                x->kinds.s[q - 1] = x->kinds.s[q];
                                        }
                                        x->names.n--;
                                        x->kinds.n--;
                                }else{
                                        j++;
                                }
                        }
                        if(x->is_static || (x->names.n == 0 && !(had && in_cur == had)) ||
                           (fresh && x->dkind == D_FWD && pending == NULL)){
                                /* consumes the comment above; not a symbol */
                                TLD__RUN(entry_close(h, m, &cur, it, held, &n_held, &balance));
                                pending = NULL;
                                break;
                        }
                        if(fresh){
                                TLD__RUN(entry_new(&cur, pending));
                                pending = NULL;
                                if(x->dkind == D_INVOKE && x->generic.n){
                                        tld_strbuf *hd = NULL;
                                        TLD__RUN(tld_strbuf_alloc(&hd, 128));
                                        for(int j = 0; j < x->generic.n; j++){
                                                if(appendf(hd, "%s`%s`", j ? ", " : "",
                                                           x->generic.s[j]) != TLD_OK){
                                                        tld_strbuf_free(hd);
                                                        TLD__ERROR_MSG("Out of memory");
                                                }
                                        }
                                        cur->heading = xstrdup(TLD_STR(hd));
                                        tld_strbuf_free(hd);
                                        TLD__ASSERT(cur->heading != NULL, "Out of memory");
                                }
                        }
                        for(int j = 0; j < n_held; j++){
                                item *c = &it[held[j]];
                                TLD__RUN(entry_code(cur, h->l[c->first]));
                                balance += c->cond;
                                if(balance < 0){
                                        balance = 0;
                                }
                        }
                        n_held = 0;
                        TLD__RUN(entry_code(cur, x->code));
                        for(int j = 0; j < x->names.n; j++){
                                TLD__RUN(sl_add(&cur->names, x->names.s[j]));
                                TLD__RUN(sl_add(&cur->kinds, x->kinds.s[j]));
                                TLD__RUN(tld_hash_add(&h->seen, x->names.s[j], m->title));
                        }
                        for(int j = 0; j < x->extra.n; j++){
                                TLD__RUN(sl_add(&cur->extra, x->extra.s[j]));
                        }
                        cur->n_decl++;
                        if(x->trail){
                                cur->n_trailed++;
                                TLD__RUN(sl_add(&cur->trails, x->trail));
                        }
                        break;
                }
                }
        }
        TLD__RUN(entry_close(h, m, &cur, it, held, &n_held, &balance));
        TLD__RUN(make_anchor("mod-", m->title, &m->anchor));

        for(int k = 0; k < n; k++){
                item_clear(&it[k]);
        }
        TLD__MFREE(it);
        sl_free(&undef);
        if(m->n_e == 0){
                module_free(m);
                return TLD_OK;
        }
        if(h->n_m == h->m_alloc){
                h->m_alloc = h->m_alloc ? h->m_alloc * 2 : 32;
                TLD__MREALLOC(h->m, sizeof(module *) * (size_t)h->m_alloc);
        }
        h->m[h->n_m++] = m;
        return TLD_OK;
ERROR:
        entry_free(cur);
        for(int k = 0; k < n; k++){
                item_clear(&it[k]);
        }
        TLD__MFREE(it);
        sl_free(&undef);
        module_free(m);
        return TLD_FAIL;
}

/* A marker comment "---- name ----" (a whole line): the name into out. */
static int marker(const char *line, char *out, size_t on)
{
        size_t n = strlen(line);
        const char *b;
        const char *e;
        int dashes = 0;
        while(n && isspace((unsigned char)line[n - 1])){
                n--;
        }
        if(!starts(line, "/* ---- ") || n < 11 || line[n - 1] != '/' || line[n - 2] != '*'){
                return 0;
        }
        b = line + 8;
        e = line + n - 2;
        while(e > b && e[-1] == ' '){
                e--;
        }
        while(e > b && e[-1] == '-'){
                e--;
                dashes++;
        }
        while(e > b && e[-1] == ' '){
                e--;
        }
        if(dashes < 2 || e == b || (size_t)(e - b) >= on){
                return 0;
        }
        memcpy(out, b, (size_t)(e - b));
        out[e - b] = 0;
        return 1;
}

static int parse_header(const char *root, const char *file, header **out)
{
        header *h = NULL;
        tld_strbuf *path = NULL;
        tld_strbuf *txt = NULL;
        int open = 0;
        int begin;
        char name[256] = "general";

        TLD__MMALLOC(h, sizeof(header));
        h->file = xstrdup(file);
        TLD__ASSERT(h->file != NULL, "Out of memory");
        TLD__RUN(tld_strbuf_alloc(&path, 256));
        TLD__RUN(tld_strbuf_append(path, (char *)root));
        TLD__RUN(tld_strbuf_append(path, "/"));
        TLD__RUN(tld_strbuf_append(path, (char *)file));
        TLD__RUN(read_file(TLD_STR(path), &txt));
        {
                const char *s = TLD_STR(txt);
                while(*s){
                        const char *nl = strchr(s, '\n');
                        size_t n = nl ? (size_t)(nl - s) : strlen(s);
                        TLD__RUN(add_line(h, s, n));
                        s += n + (nl ? 1 : 0);
                }
        }
        tld_strbuf_free(txt);
        txt = NULL;
        TLD__RUN(mark_skip(h));
        /* the generated corpus block (tld_doc.h) is not documented */
        for(int i = 0, in = 0; i < h->n; i++){
                in |= strcmp(h->l[i], CORPUS_BEGIN) == 0;
                h->skip[i] |= (uint8_t)in;
                in &= strcmp(h->l[i], CORPUS_END) != 0;
        }

        /* the top comment */
        TLD__ASSERT(h->n > 0 && starts(h->l[0], "/*"), "%s does not start with a comment", file);
        h->top_end = 0;
        while(h->top_end < h->n && !strstr(h->l[h->top_end], "*/")){
                h->top_end++;
        }
        TLD__ASSERT(h->top_end < h->n, "%s: unterminated top comment", file);
        TLD__RUN(clean_comment(h, 0, h->top_end, &h->top));

        /* modules: from marker to marker */
        begin = h->top_end + 1;
        for(int i = begin; i <= h->n; i++){
                char next[256];
                int is_marker = 0;
                if(i < h->n){
                        int was_open = open;
                        open = comment_open_after(h->l[i], open);
                        is_marker = !was_open && !h->skip[i] && marker(h->l[i], next, sizeof next);
                }
                if(i == h->n || is_marker){
                        TLD__RUN(parse_module(h, name, begin, i));
                        if(is_marker){
                                snprintf(name, sizeof name, "%s", next);
                                begin = i + 1;
                        }
                }
        }
        tld_strbuf_free(path);
        *out = h;
        return TLD_OK;
ERROR:
        tld_strbuf_free(path);
        tld_strbuf_free(txt);
        header_free(h);
        return TLD_FAIL;
}

/* ------------------------------------------------------------------------ */
/* markdown                                                                 */
/* ------------------------------------------------------------------------ */

static int is_pre_line(const char *s)
{
        const char *p = skip_ws(s);
        if(p != s && *p){
                return 1;
        }
        for(; *p; p++){
                if(p[0] == ' ' && p[1] == ' ' && p[2] && p[2] != ' '){
                        return 1;
                }
        }
        return 0;
}

/* Length of the code on line s: without a trailing // comment (outside string and
 * character literals) and without trailing white space. */
static size_t code_len(const char *s)
{
        size_t n = 0;
        char quote = 0;
        for(; s[n]; n++){
                if(quote){
                        if(s[n] == '\\' && s[n + 1]){
                                n++;
                        }else if(s[n] == quote){
                                quote = 0;
                        }
                }else if(s[n] == '"' || s[n] == '\''){
                        quote = s[n];
                }else if(s[n] == '/' && s[n + 1] == '/'){
                        break;
                }
        }
        while(n && isspace((unsigned char)s[n - 1])){
                n--;
        }
        return n;
}

static int looks_like_code(strlist *blk)
{
        for(int i = 0; i < blk->n; i++){
                const char *s = skip_ws(blk->s[i]);
                size_t n = code_len(s);
                if(starts(s, "#define") || starts(s, "#include") ||
                   (n && (s[n - 1] == ';' || s[n - 1] == '{' || s[n - 1] == '}'))){
                        return 1;
                }
        }
        return 0;
}

static int write_file(const char *path, tld_strbuf *text);

/* --examples: every block shown as C is also written to its own file in ex_dir. */
static const char *ex_dir = NULL;       /* NULL: not collecting */
static const char *ex_file = NULL;      /* header being rendered, "tld.h" */
static const char *ex_where = NULL;     /* the symbol or section the block documents */
static int ex_n = 0;                    /* examples written for ex_file */

/* A line that belongs at file scope: a preprocessor line, or a top-level macro
 * invocation such as AI_CHOICE(team, "...", TEAM) (ends in ')', no ';'). */
static int file_scope_line(const char *s)
{
        size_t n = code_len(s);
        if(s[0] == '#'){
                return 1;
        }
        return n && s[n - 1] == ')' && isupper((unsigned char)s[0]) && strchr(s, '(') != NULL;
}

/* A function definition: its first line is "type name(args)" with no ';', and a line
 * holding just "{" (or the first line ending in '{') follows. */
static int is_definition(strlist *blk, int min_ind)
{
        const char *s = blk->s[0] + min_ind;
        size_t n = code_len(s);
        if(!isalpha((unsigned char)s[0]) || n == 0 || strchr(s, '(') == NULL || strchr(s, '=')){
                return 0;
        }
        if(s[n - 1] == '{'){
                return 1;
        }
        return s[n - 1] == ')' && blk->n > 1 && strcmp(skip_ws(blk->s[1]), "{") == 0;
}

/* Write blk as DIR/<stem>-NN.c: file-scope lines first, the rest in the body of a
 * function returning int (0 at its end), and a main that returns its result. Blocks with
 * an #include (the USAGE lines) are skipped: the file already includes the header. The
 * file includes the header and <stdio.h>, <stdlib.h> and <string.h>, and its own lines
 * use no name of tld.h, so an example of tld_doc.h compiles only when it is plain C. */
static int write_example(strlist *blk, int min_ind)
{
        tld_strbuf *b = NULL;
        char path[1024];
        char stem[64];
        int def = 0;

        for(int i = 0; i < blk->n; i++){
                if(starts(skip_ws(blk->s[i]), "#include")){
                        return TLD_OK;
                }
        }
        snprintf(stem, sizeof stem, "%s", ex_file);
        if(strrchr(stem, '.')){
                *strrchr(stem, '.') = 0;
        }
        ex_n++;
        snprintf(path, sizeof path, "%s/%s-%02d.c", ex_dir, stem, ex_n);
        def = is_definition(blk, min_ind);
        TLD__RUN(tld_strbuf_alloc(&b, 1024));
        TLD__RUN(appendf(b, "/* Example from the doc comment of %s in %s (tlddoc --examples). */\n"
                    "#include \"%s\"\n#include <stdio.h>\n#include <stdlib.h>\n#include <string.h>\n\n",
                    ex_where ? ex_where : "?", ex_file, ex_file));
        /* file scope: a whole definition, or the #define lines (with their continuation
         * lines) and top-level invocations */
        for(int i = 0, cont = 0; i < blk->n; i++){
                const char *s = blk->s[i] + min_ind;
                size_t n = strlen(s);
                int here = def || cont || file_scope_line(s);
                cont = here && s[0] == '#' ? n && s[n - 1] == '\\' : cont && n && s[n - 1] == '\\';
                if(here){
                        TLD__RUN(appendf(b, "%s\n", s));
                }
        }
        TLD__RUN(tld_strbuf_append(b, "\nstatic int example(void)\n{\n"));
        for(int i = 0, cont = 0; i < blk->n && !def; i++){
                const char *s = blk->s[i] + min_ind;
                size_t n = strlen(s);
                int here = cont || file_scope_line(s);
                cont = here && s[0] == '#' ? n && s[n - 1] == '\\' : cont && n && s[n - 1] == '\\';
                if(!here){
                        TLD__RUN(appendf(b, "        %s\n", s));
                }
        }
        TLD__RUN(tld_strbuf_append(b, "        return 0;\n}\n\n"
                              "int main(void)\n{\n        return example();\n}\n"));
        TLD__RUN(write_file(path, b));
        tld_strbuf_free(b);
        return TLD_OK;
ERROR:
        tld_strbuf_free(b);
        return TLD_FAIL;
}

static int flush_block(tld_strbuf *o, strlist *blk)
{
        int pre = 0;
        int min_ind = 1 << 20;
        if(blk->n == 0){
                return TLD_OK;
        }
        for(int i = 0; i < blk->n; i++){
                int ind = (int)(skip_ws(blk->s[i]) - blk->s[i]);
                pre |= is_pre_line(blk->s[i]);
                if(ind < min_ind){
                        min_ind = ind;
                }
        }
        if(pre){
                if(ex_dir && looks_like_code(blk)){
                        TLD__RUN(write_example(blk, min_ind));
                }
                TLD__RUN(appendf(o, "```%s\n", looks_like_code(blk) ? "c" : "text"));
                for(int i = 0; i < blk->n; i++){
                        TLD__RUN(tld_strbuf_append(o, blk->s[i] + min_ind));
                        TLD__RUN(tld_strbuf_append_char(o, '\n'));
                }
                TLD__RUN(tld_strbuf_append(o, "```\n\n"));
        }else{
                for(int i = 0; i < blk->n; i++){
                        TLD__RUN(tld_strbuf_append(o, blk->s[i]));
                        TLD__RUN(tld_strbuf_append_char(o, '\n'));
                }
                TLD__RUN(tld_strbuf_append_char(o, '\n'));
        }
        sl_free(blk);
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* Text as markdown: paragraphs, and indented or aligned blocks verbatim. The text's
 * lines are cut at '\n'; base characters of indentation are removed from each. */
static int render_text(tld_strbuf *o, const char *text, int base)
{
        strlist blk = {0};
        const char *s = text;
        while(*s){
                const char *nl = strchr(s, '\n');
                size_t n = nl ? (size_t)(nl - s) : strlen(s);
                char *line = xstrndup(s, n);
                TLD__ASSERT(line != NULL, "Out of memory");
                if(blank(line)){
                        TLD__MFREE(line);
                        TLD__RUN(flush_block(o, &blk));
                }else{
                        const char *p = line;
                        for(int k = 0; k < base && *p == ' '; k++){
                                p++;
                        }
                        if(sl_add(&blk, p) != TLD_OK){
                                TLD__MFREE(line);
                                TLD__ERROR_MSG("Out of memory");
                        }
                        TLD__MFREE(line);
                }
                s += n + (nl ? 1 : 0);
        }
        TLD__RUN(flush_block(o, &blk));
        return TLD_OK;
ERROR:
        sl_free(&blk);
        return TLD_FAIL;
}

/* A top-comment section heading: "USAGE", "LICENCE: MIT ...". Returns the length of
 * the heading word(s), 0 if line is not a heading. */
static int heading_len(const char *line)
{
        int n = 0;
        int letters = 0;
        if(!isupper((unsigned char)line[0])){
                return 0;
        }
        while(isupper((unsigned char)line[n]) || line[n] == ' '){
                letters += line[n] != ' ';
                n++;
        }
        while(n > 0 && line[n - 1] == ' '){
                n--;
        }
        if(letters < 4 || (line[n] != 0 && line[n] != ':')){
                return 0;
        }
        return n;
}

typedef struct {
        char *title;            /* "Usage" */
        char *anchor;
        char *body;             /* text below the heading */
} section;

static void sections_free(section *s, int n)
{
        for(int i = 0; i < n; i++){
                TLD__MFREE(s[i].title);
                TLD__MFREE(s[i].anchor);
                TLD__MFREE(s[i].body);
        }
        TLD__MFREE(s);
}

/* Split the top comment into title, overview, preamble and sections. */
static int split_top(const char *top, char **title, char **overview, char **preamble,
                     section **secs, int *n_secs)
{
        strlist lines = {0};
        tld_strbuf *b = NULL;
        section *sec = NULL;
        int n_sec = 0;
        int i = 0;
        const char *s = top;
        while(*s){
                const char *nl = strchr(s, '\n');
                size_t n = nl ? (size_t)(nl - s) : strlen(s);
                char *line = xstrndup(s, n);
                TLD__ASSERT(line != NULL, "Out of memory");
                if(sl_add(&lines, line) != TLD_OK){
                        TLD__MFREE(line);
                        TLD__ERROR_MSG("Out of memory");
                }
                TLD__MFREE(line);
                s += n + (nl ? 1 : 0);
        }
        TLD__RUN(tld_strbuf_alloc(&b, 1024));
        /* overview: the first paragraph, "file - text" */
        for(; i < lines.n && !blank(lines.s[i]); i++){
                TLD__RUN(tld_strbuf_append(b, lines.s[i]));
                TLD__RUN(tld_strbuf_append_char(b, i + 1 < lines.n && !blank(lines.s[i + 1]) ? ' ' : '\n'));
        }
        {
                const char *ov = TLD_STR(b);
                const char *dash = strstr(ov, " - ");
                if(dash){
                        *title = xstrndup(ov, (size_t)(dash - ov));
                        ov = dash + 3;
                }else{
                        *title = xstrdup("manual");
                }
                *overview = xstrdup(ov);
                TLD__ASSERT(*title != NULL && *overview != NULL, "Out of memory");
                if((*overview)[0]){
                        cap_first(*overview);
                }
        }
        /* preamble: up to the first heading */
        TLD__RUN(tld_strbuf_clear(b));
        for(; i < lines.n && !heading_len(lines.s[i]); i++){
                TLD__RUN(tld_strbuf_append(b, lines.s[i]));
                TLD__RUN(tld_strbuf_append_char(b, '\n'));
        }
        *preamble = xstrdup(TLD_STR(b));
        TLD__ASSERT(*preamble != NULL, "Out of memory");
        /* sections */
        while(i < lines.n){
                int hl = heading_len(lines.s[i]);
                const char *rest = skip_ws(lines.s[i] + hl + (lines.s[i][hl] == ':'));
                section *x;
                TLD__MREALLOC(sec, sizeof(section) * (size_t)(n_sec + 1));
                x = &sec[n_sec++];
                memset(x, 0, sizeof *x);
                x->title = xstrndup(lines.s[i], (size_t)hl);
                TLD__ASSERT(x->title != NULL, "Out of memory");
                for(char *p = x->title + 1; *p; p++){
                        *p = (char)tolower((unsigned char)*p);
                }
                TLD__RUN(make_anchor("sec-", x->title, &x->anchor));
                TLD__RUN(tld_strbuf_clear(b));
                if(*rest){
                        TLD__RUN(tld_strbuf_append(b, "  "));
                        TLD__RUN(tld_strbuf_append(b, (char *)rest));
                        TLD__RUN(tld_strbuf_append_char(b, '\n'));
                }
                for(i++; i < lines.n && !heading_len(lines.s[i]); i++){
                        TLD__RUN(tld_strbuf_append(b, lines.s[i]));
                        TLD__RUN(tld_strbuf_append_char(b, '\n'));
                }
                x->body = xstrdup(TLD_STR(b));
                TLD__ASSERT(x->body != NULL, "Out of memory");
        }
        tld_strbuf_free(b);
        sl_free(&lines);
        *secs = sec;
        *n_secs = n_sec;
        return TLD_OK;
ERROR:
        tld_strbuf_free(b);
        sl_free(&lines);
        sections_free(sec, n_sec);
        return TLD_FAIL;
}

/* The smallest indentation of the non-blank lines of text. */
static int text_indent(const char *text)
{
        int min_ind = 1 << 20;
        const char *s = text;
        while(*s){
                const char *nl = strchr(s, '\n');
                size_t n = nl ? (size_t)(nl - s) : strlen(s);
                const char *p = s;
                while(p < s + n && *p == ' '){
                        p++;
                }
                if(p < s + n && (int)(p - s) < min_ind){
                        min_ind = (int)(p - s);
                }
                s += n + (nl ? 1 : 0);
        }
        return min_ind == 1 << 20 ? 0 : min_ind;
}

typedef struct {
        const char *name;
        const char *kind;
        const char *module;
        const char *mod_anchor;
        const char *anchor;
} idx_row;

static int idx_cmp(const void *a, const void *b)
{
        const idx_row *x = a;
        const idx_row *y = b;
        for(int i = 0;; i++){
                int cx = tolower((unsigned char)x->name[i]);
                int cy = tolower((unsigned char)y->name[i]);
                if(cx != cy || cx == 0){
                        if(cx != cy){
                                return cx < cy ? -1 : 1;
                        }
                        break;
                }
        }
        return strcmp(x->name, y->name);
}

static int count_symbols(header *h)
{
        int n = 0;
        for(int i = 0; i < h->n_m; i++){
                for(int j = 0; j < h->m[i]->n_e; j++){
                        n += h->m[i]->e[j]->names.n;
                }
        }
        return n;
}

static int render(header *h, const char *impl_macro, tld_strbuf *o)
{
        char *title = NULL;
        char *overview = NULL;
        char *preamble = NULL;
        section *sec = NULL;
        int n_sec = 0;
        idx_row *rows = NULL;
        int n_rows = 0;

        TLD__RUN(split_top(h->top, &title, &overview, &preamble, &sec, &n_sec));

        TLD__RUN(appendf(o, "<!-- Generated by tools/tlddoc.c from %s; do not edit. "
                    "Regenerate with: cmake --build build --target docs -->\n\n", h->file));
        TLD__RUN(appendf(o, "# %s\n\n", title));
        TLD__RUN(appendf(o, "%s\n", overview));
        ex_where = "the top comment";
        TLD__RUN(render_text(o, preamble, text_indent(preamble)));
        TLD__RUN(appendf(o, "Every public symbol of %s is documented below, module by module, with "
                    "its declaration; the [index](#index) at the end lists them "
                    "alphabetically. Implementation: define %s in one .c file (see Usage).\n\n",
                    h->file, impl_macro));

        /* contents */
        TLD__RUN(tld_strbuf_append(o, "## Contents\n\n"));
        for(int i = 0; i < n_sec; i++){
                TLD__RUN(appendf(o, "- [%s](#%s)\n", sec[i].title, sec[i].anchor));
        }
        for(int i = 0; i < h->n_m; i++){
                module *m = h->m[i];
                int n = 0;
                for(int j = 0; j < m->n_e; j++){
                        n += m->e[j]->names.n;
                }
                TLD__RUN(appendf(o, "- [%s](#%s): %d symbol%s\n", m->title, m->anchor, n,
                            n == 1 ? "" : "s"));
        }
        TLD__RUN(tld_strbuf_append(o, "- [Index](#index)\n\n"));

        /* top sections */
        for(int i = 0; i < n_sec; i++){
                TLD__RUN(appendf(o, "<a id=\"%s\"></a>\n\n## %s\n\n", sec[i].anchor, sec[i].title));
                ex_where = sec[i].title;
                TLD__RUN(render_text(o, sec[i].body, text_indent(sec[i].body)));
        }

        /* modules */
        for(int i = 0; i < h->n_m; i++){
                module *m = h->m[i];
                TLD__RUN(appendf(o, "<a id=\"%s\"></a>\n\n## %s\n\n", m->anchor, m->title));
                if(m->desc){
                        TLD__RUN(appendf(o, "%s\n\n", m->desc));
                }
                for(int j = 0; j < m->n_e; j++){
                        entry *e = m->e[j];
                        for(int k = 0; k < e->names.n; k++){
                                TLD__RUN(appendf(o, "<a id=\"%s\"></a>", e->names.s[k]));
                        }
                        TLD__RUN(tld_strbuf_append(o, "\n\n### "));
                        if(e->heading){
                                TLD__RUN(tld_strbuf_append(o, e->heading));
                        }else{
                                for(int k = 0; k < e->names.n; k++){
                                        TLD__RUN(appendf(o, "%s`%s`", k ? ", " : "", e->names.s[k]));
                                }
                        }
                        TLD__RUN(tld_strbuf_append(o, "\n\n```c\n"));
                        TLD__RUN(append_code(o, TLD_STR(e->code)));
                        TLD__RUN(tld_strbuf_append(o, "\n```\n\n"));
                        ex_where = e->names.n ? e->names.s[0] : m->title;
                        if(e->doc){
                                TLD__RUN(render_text(o, e->doc, 0));
                        }else{
                                for(int k = 0; k < e->trails.n; k++){
                                        TLD__RUN(render_text(o, e->trails.s[k], 0));
                                }
                        }
                        for(int k = 0; k < e->names.n + e->extra.n; k++){
                                idx_row *r;
                                TLD__MREALLOC(rows, sizeof(idx_row) * (size_t)(n_rows + 1));
                                r = &rows[n_rows++];
                                r->name = k < e->names.n ? e->names.s[k] : e->extra.s[k - e->names.n];
                                r->kind = k < e->names.n ? e->kinds.s[k] : "constant";
                                r->module = m->title;
                                r->mod_anchor = m->anchor;
                                r->anchor = e->names.s[k < e->names.n ? k : 0];
                        }
                }
        }

        /* index */
        TLD__RUN(tld_strbuf_append(o, "<a id=\"index\"></a>\n\n## Index\n\n"));
        TLD__RUN(tld_strbuf_append(o, "| Symbol | Kind | Module |\n|---|---|---|\n"));
        if(n_rows){
                qsort(rows, (size_t)n_rows, sizeof(idx_row), idx_cmp);
        }
        for(int i = 0; i < n_rows; i++){
                TLD__RUN(appendf(o, "| [`%s`](#%s) | %s | [%s](#%s) |\n", rows[i].name, rows[i].anchor,
                            rows[i].kind, rows[i].module, rows[i].mod_anchor));
        }
        TLD__MFREE(rows);
        TLD__MFREE(title);
        TLD__MFREE(overview);
        TLD__MFREE(preamble);
        sections_free(sec, n_sec);
        return TLD_OK;
ERROR:
        TLD__MFREE(rows);
        TLD__MFREE(title);
        TLD__MFREE(overview);
        TLD__MFREE(preamble);
        sections_free(sec, n_sec);
        return TLD_FAIL;
}

/* ------------------------------------------------------------------------ */
/* the corpus block of tld_doc.h                                            */
/* ------------------------------------------------------------------------ */

enum { R_NAMES, R_HEADER, R_MODULE, R_MODDESC, R_DECL, R_DOC, R_EXAMPLE, R_N };

/* One corpus record: the fields of tld_doc_entry, in its order; R_EXAMPLE may be NULL. */
typedef struct {
        char *f[R_N];
        int section;            /* a general section of the top comment, not a manual entry */
} record;

static uint64_t fnv1a(uint64_t h, const char *p, size_t n)
{
        for(size_t i = 0; i < n; i++){
                h ^= (unsigned char)p[i];
                h *= 0x100000001b3ULL;
        }
        return h;
}

/* s as a C string literal, one literal per line of s, each line starting with ind; NULL
 * as NULL. '?' after '?' is escaped (no trigraphs), bytes outside printable ASCII are
 * octal escapes. */
static int c_string(tld_strbuf *o, const char *s, const char *ind)
{
        char prev = 0;
        if(s == NULL){
                return appendf(o, "%sNULL", ind);
        }
        TLD__RUN(appendf(o, "%s\"", ind));
        for(const unsigned char *p = (const unsigned char *)s; *p; p++){
                if(*p == '\n'){
                        TLD__RUN(tld_strbuf_append(o, "\\n\""));
                        if(p[1]){
                                TLD__RUN(appendf(o, "\n%s\"", ind));
                        }
                        prev = 0;
                        continue;
                }
                if(*p == '\\' || *p == '"' || (*p == '?' && prev == '?')){
                        TLD__RUN(tld_strbuf_append_char(o, '\\'));
                        TLD__RUN(tld_strbuf_append_char(o, (char)*p));
                }else if(*p == '\t'){
                        TLD__RUN(tld_strbuf_append(o, "\\t"));
                }else if(*p < 0x20 || *p >= 0x7f){
                        TLD__RUN(appendf(o, "\\%03o", *p));
                }else{
                        TLD__RUN(tld_strbuf_append_char(o, (char)*p));
                }
                prev = (char)*p;
        }
        if(s[0] == 0 || s[strlen(s) - 1] != '\n'){
                TLD__RUN(tld_strbuf_append_char(o, '"'));
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* Append the lines of blk to b as one block, a blank line before it when b holds text;
 * strip characters of indentation are removed from each line. */
static int add_block(tld_strbuf *b, strlist *blk, int strip)
{
        if(b->len){
                TLD__RUN(tld_strbuf_append(b, "\n\n"));
        }
        for(int i = 0; i < blk->n; i++){
                const char *s = blk->s[i];
                if((int)strlen(s) >= strip){
                        s += strip;
                }
                TLD__RUN(tld_strbuf_append(b, (char *)s));
                if(i + 1 < blk->n){
                        TLD__RUN(tld_strbuf_append_char(b, '\n'));
                }
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* Split a doc text into the text without its code examples (blocks the manual shows as
 * C, as flush_block decides) and the code examples, each without its common indentation
 * and separated by a blank line (NULL when there is none). Blocks of the text are
 * separated by one blank line. */
static int split_doc(const char *text, char **doc, char **example)
{
        tld_strbuf *d = NULL;
        tld_strbuf *x = NULL;
        strlist blk = {0};
        const char *s = text;
        TLD__RUN(tld_strbuf_alloc(&d, 256));
        TLD__RUN(tld_strbuf_alloc(&x, 256));
        for(;;){
                const char *nl = strchr(s, '\n');
                size_t n = nl ? (size_t)(nl - s) : strlen(s);
                char *line = xstrndup(s, n);
                TLD__ASSERT(line != NULL, "Out of memory");
                if(blank(line) && blk.n){
                        int pre = 0;
                        int min_ind = 1 << 20;
                        for(int i = 0; i < blk.n; i++){
                                int ind = (int)(skip_ws(blk.s[i]) - blk.s[i]);
                                pre |= is_pre_line(blk.s[i]);
                                if(ind < min_ind){
                                        min_ind = ind;
                                }
                        }
                        if(pre && looks_like_code(&blk)){
                                if(add_block(x, &blk, min_ind) != TLD_OK){
                                        TLD__MFREE(line);
                                        TLD__ERROR_MSG("Out of memory");
                                }
                        }else if(add_block(d, &blk, 0) != TLD_OK){
                                TLD__MFREE(line);
                                TLD__ERROR_MSG("Out of memory");
                        }
                        sl_free(&blk);
                }else if(!blank(line) && sl_add(&blk, line) != TLD_OK){
                        TLD__MFREE(line);
                        TLD__ERROR_MSG("Out of memory");
                }
                TLD__MFREE(line);
                if(nl == NULL){
                        if(blk.n){
                                s = "";         /* one more round flushes the last block */
                                continue;
                        }
                        break;
                }
                s = nl + 1;
        }
        *doc = xstrdup(TLD_STR(d));
        *example = x->len ? xstrdup(TLD_STR(x)) : NULL;
        TLD__ASSERT(*doc != NULL && (x->len == 0 || *example != NULL), "Out of memory");
        tld_strbuf_free(d);
        tld_strbuf_free(x);
        return TLD_OK;
ERROR:
        sl_free(&blk);
        tld_strbuf_free(d);
        tld_strbuf_free(x);
        return TLD_FAIL;
}

/* The record of entry e of module m in header h. */
static int make_record(header *h, module *m, entry *e, record *r)
{
        tld_strbuf *b = NULL;
        memset(r, 0, sizeof *r);
        TLD__RUN(tld_strbuf_alloc(&b, 256));
        for(int k = 0; k < e->names.n; k++){
                TLD__RUN(appendf(b, "%s%s", k ? ", " : "", e->names.s[k]));
        }
        r->f[R_NAMES] = xstrdup(TLD_STR(b));
        r->f[R_HEADER] = xstrdup(h->file);
        r->f[R_MODULE] = xstrdup(m->title);
        r->f[R_MODDESC] = xstrdup(m->desc ? m->desc : "");
        TLD__RUN(tld_strbuf_clear(b));
        TLD__RUN(append_code(b, TLD_STR(e->code)));
        r->f[R_DECL] = xstrdup(TLD_STR(b));
        TLD__RUN(tld_strbuf_clear(b));
        if(e->doc){
                TLD__RUN(tld_strbuf_append(b, e->doc));
        }else{
                for(int k = 0; k < e->trails.n; k++){
                        TLD__RUN(appendf(b, "%s%s", k ? "\n\n" : "", e->trails.s[k]));
                }
        }
        TLD__RUN(split_doc(TLD_STR(b), &r->f[R_DOC], &r->f[R_EXAMPLE]));
        for(int k = 0; k < R_EXAMPLE; k++){
                TLD__ASSERT(r->f[k] != NULL, "Out of memory");
        }
        tld_strbuf_free(b);
        return TLD_OK;
ERROR:
        tld_strbuf_free(b);
        return TLD_FAIL;
}

/* Is the top-comment section of this title a corpus record? All but the licence. */
static int section_in_corpus(const char *title)
{
        return strcmp(title, "Licence") != 0;
}

/* The record of general section s of header h: names "tld.h: Errors", no module and no
 * declaration, the text and examples as the manual shows them. */
static int make_section_record(header *h, const section *s, record *r)
{
        tld_strbuf *b = NULL;
        int base = text_indent(s->body);
        const char *p = s->body;
        memset(r, 0, sizeof *r);
        r->section = 1;
        TLD__RUN(tld_strbuf_alloc(&b, 256));
        TLD__RUN(appendf(b, "%s: %s", h->file, s->title));
        r->f[R_NAMES] = xstrdup(TLD_STR(b));
        r->f[R_HEADER] = xstrdup(h->file);
        r->f[R_MODULE] = xstrdup("");
        r->f[R_MODDESC] = xstrdup("");
        r->f[R_DECL] = xstrdup("");
        TLD__RUN(tld_strbuf_clear(b));
        while(*p){      /* the body without its common indentation, as render_text reads it */
                const char *nl = strchr(p, '\n');
                size_t n = nl ? (size_t)(nl - p) : strlen(p);
                size_t skip = 0;
                while(skip < (size_t)base && skip < n && p[skip] == ' '){
                        skip++;
                }
                TLD__RUN(tld_strbuf_append_n(b, p + skip, n - skip));
                TLD__RUN(tld_strbuf_append(b, "\n"));
                p += n + (nl ? 1 : 0);
        }
        TLD__RUN(split_doc(TLD_STR(b), &r->f[R_DOC], &r->f[R_EXAMPLE]));
        for(int k = 0; k < R_EXAMPLE; k++){
                TLD__ASSERT(r->f[k] != NULL, "Out of memory");
        }
        tld_strbuf_free(b);
        return TLD_OK;
ERROR:
        tld_strbuf_free(b);
        return TLD_FAIL;
}

static void records_free(record *r, int n)
{
        for(int i = 0; i < n; i++){
                for(int k = 0; k < R_N; k++){
                        TLD__MFREE(r[i].f[k]);
                }
        }
        TLD__MFREE(r);
}

/* The TLD_VERSION string of tld.h (header h) into out. */
static int lib_version(header *h, char *out, size_t on)
{
        for(int i = 0; i < h->n; i++){
                const char *p = skip_ws(h->l[i]);
                if(starts(p, "#define TLD_VERSION ")){
                        const char *b = strchr(p, '"');
                        const char *e = b ? strchr(b + 1, '"') : NULL;
                        TLD__ASSERT(e != NULL && (size_t)(e - b - 1) < on, "%s: cannot read TLD_VERSION",
                               h->file);
                        memcpy(out, b + 1, (size_t)(e - b - 1));
                        out[e - b - 1] = 0;
                        return TLD_OK;
                }
        }
        TLD__ERROR_MSG("%s: no #define TLD_VERSION", h->file);
ERROR:
        return TLD_FAIL;
}

/* The corpus block of tld_doc.h, both marker lines included, from the n headers hs (the
 * one holding TLD_VERSION is hs[lib]): one record per manual entry, then one per general
 * section of the top comments (Usage, Errors, ...), and the corpus identifier (see
 * tld_doc_corpus_id in tld_doc.h). */
static int corpus_block(header **hs, int n, int lib, tld_strbuf *o, int *n_records)
{
        static const char *ind = "                ";
        record *r = NULL;
        int n_r = 0;            /* records made so far: what records_free frees */
        int n_all = 0;
        uint64_t hash = 0xcbf29ce484222325ULL;
        char ver[64];
        char *title = NULL;
        char *overview = NULL;
        char *preamble = NULL;
        section *sec = NULL;
        int n_sec = 0;

        TLD__RUN(lib_version(hs[lib], ver, sizeof ver));
        for(int f = 0; f < n; f++){
                for(int i = 0; i < hs[f]->n_m; i++){
                        n_all += hs[f]->m[i]->n_e;
                }
        }
        for(int f = 0; f < n; f++){
                TLD__RUN(split_top(hs[f]->top, &title, &overview, &preamble, &sec, &n_sec));
                n_all += n_sec;
                TLD__MFREE(title);
                TLD__MFREE(overview);
                TLD__MFREE(preamble);
                sections_free(sec, n_sec);
                sec = NULL;
                n_sec = 0;
        }
        TLD__MMALLOC(r, sizeof(record) * (size_t)(n_all ? n_all : 1));
        for(int f = 0; f < n; f++){
                for(int i = 0; i < hs[f]->n_m; i++){
                        module *m = hs[f]->m[i];
                        for(int j = 0; j < m->n_e; j++){
                                n_r++;
                                TLD__RUN(make_record(hs[f], m, m->e[j], &r[n_r - 1]));
                        }
                }
        }
        for(int f = 0; f < n; f++){
                TLD__RUN(split_top(hs[f]->top, &title, &overview, &preamble, &sec, &n_sec));
                for(int i = 0; i < n_sec; i++){
                        if(section_in_corpus(sec[i].title)){
                                n_r++;
                                TLD__RUN(make_section_record(hs[f], &sec[i], &r[n_r - 1]));
                        }
                }
                TLD__MFREE(title);
                TLD__MFREE(overview);
                TLD__MFREE(preamble);
                sections_free(sec, n_sec);
                sec = NULL;
                n_sec = 0;
        }
        for(int i = 0; i < n_r; i++){
                for(int k = 0; k < R_N; k++){
                        if(r[i].f[k]){
                                hash = fnv1a(hash, r[i].f[k], strlen(r[i].f[k]));
                        }else{
                                hash = fnv1a(hash, "\001", 1);
                        }
                        hash = fnv1a(hash, "", 1);
                }
        }

        TLD__RUN(appendf(o, "%s\n", CORPUS_BEGIN));
        TLD__RUN(appendf(o, "#define TLD__DOC_N_ENTRIES %d\n"
                    "#define TLD__DOC_CORPUS_ID \"%016llx-%s\"\n\n", n_r,
                    (unsigned long long)hash, ver));
        TLD__RUN(tld_strbuf_append(o, "static const tld_doc_entry tld__doc_corpus[TLD__DOC_N_ENTRIES] = {\n"));
        for(int i = 0; i < n_r; i++){
                TLD__RUN(appendf(o, "        {       /* %d: %s, %s */\n", i, r[i].f[R_HEADER],
                            r[i].section ? strchr(r[i].f[R_NAMES], ' ') + 1 : r[i].f[R_MODULE]));
                for(int k = 0; k < R_N; k++){
                        TLD__RUN(c_string(o, r[i].f[k], ind));
                        TLD__RUN(tld_strbuf_append(o, ",\n"));
                }
                TLD__RUN(appendf(o, "%s%s\n", ind, r[i].section ? "TLD_DOC_SECTION" : "TLD_DOC_ENTRY"));
                TLD__RUN(appendf(o, "        }%s\n", i + 1 < n_r ? "," : ""));
        }
        TLD__RUN(tld_strbuf_append(o, "};\n"));
        TLD__RUN(appendf(o, "%s\n", CORPUS_END));
        records_free(r, n_r);
        *n_records = n_r;
        return TLD_OK;
ERROR:
        records_free(r, n_r);
        TLD__MFREE(title);
        TLD__MFREE(overview);
        TLD__MFREE(preamble);
        sections_free(sec, n_sec);
        return TLD_FAIL;
}

/* The text of file with the lines from the CORPUS_BEGIN line to the CORPUS_END line
 * replaced by block. */
static int replace_block(const char *file, const char *text, tld_strbuf *block, tld_strbuf *out)
{
        const char *b = NULL;
        const char *e = NULL;
        for(const char *s = text; *s;){
                const char *nl = strchr(s, '\n');
                size_t n = nl ? (size_t)(nl - s) : strlen(s);
                if(b == NULL && n == strlen(CORPUS_BEGIN) && strncmp(s, CORPUS_BEGIN, n) == 0){
                        b = s;
                }else if(b && n == strlen(CORPUS_END) && strncmp(s, CORPUS_END, n) == 0){
                        e = s + n + (nl ? 1 : 0);
                        break;
                }
                s += n + (nl ? 1 : 0);
        }
        TLD__ASSERT(b != NULL && e != NULL, "%s: no corpus block (the lines %s and %s)", file,
               CORPUS_BEGIN, CORPUS_END);
        TLD__RUN(tld_strbuf_clear(out));
        TLD__RUN(tld_strbuf_append_n(out, text, (size_t)(b - text)));
        TLD__RUN(tld_strbuf_append(out, TLD_STR(block)));
        TLD__RUN(tld_strbuf_append(out, (char *)e));
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* ------------------------------------------------------------------------ */
/* main                                                                     */
/* ------------------------------------------------------------------------ */

/* A part of a module: its banner names the module and the part, "ai: options". */
static int is_part(const module *m)
{
        return strstr(m->name, ": ") != NULL;
}

/* tld.h: the MODULES section of the top comment has one row per module (not per part), in
 * the order of the file. A row is a line indented beyond the section's text; the module's
 * name is its first or second word (the first may name the group). */
static void lint_module_list(header *h, int *problems)
{
        const char *p = h->top;
        int in = 0;
        int found = 0;
        int next = 0;
        while(next < h->n_m && is_part(h->m[next])){
                next++;
        }
        while(p && *p){
                const char *nl = strchr(p, '\n');
                char line[256];
                char w1[64] = "";
                char w2[64] = "";
                snprintf(line, sizeof line, "%.*s", nl ? (int)(nl - p) : (int)strlen(p), p);
                p = nl ? nl + 1 : NULL;
                if(heading_len(line)){
                        in = heading_len(line) == 7 && strncmp(line, "MODULES", 7) == 0;
                        found |= in;
                        continue;
                }
                if(!in || strncmp(line, "    ", 4) != 0 || sscanf(line, "%63s %63s", w1, w2) < 1){
                        continue;
                }
                if(next < h->n_m && (strcmp(w1, h->m[next]->title) == 0 ||
                                     strcmp(w2, h->m[next]->title) == 0)){
                        do{
                                next++;
                        }while(next < h->n_m && is_part(h->m[next]));
                        continue;
                }
                fprintf(stderr, "tlddoc: %s: MODULES lists \"%s %s\" where the file has %s\n",
                        h->file, w1, w2, next < h->n_m ? h->m[next]->title : "no further module");
                (*problems)++;
                return;
        }
        if(!found || next < h->n_m){
                fprintf(stderr, "tlddoc: %s: %s\n", h->file, !found ?
                        "the top comment has no MODULES section" : "MODULES does not list module");
                if(found){
                        fprintf(stderr, "tlddoc: %s: missing from MODULES: %s\n", h->file,
                                h->m[next]->title);
                }
                (*problems)++;
        }
}

/* The sections of the top comment of tld.h that make the card, in the order shown. */
static const char *const card_sections[] = {"Modules", "Usage", "Errors", "Memory", "Threads", "Local models"};

/* The card of header h (tld.h): its title and overview and the card_sections of its top
 * comment, as the manual shows them. A section that is missing is a problem. */
static int render_card(header *h, tld_strbuf *o, int *problems)
{
        char *title = NULL;
        char *overview = NULL;
        char *preamble = NULL;
        section *sec = NULL;
        int n_sec = 0;

        TLD__RUN(split_top(h->top, &title, &overview, &preamble, &sec, &n_sec));
        TLD__RUN(appendf(o, "<!-- Generated by tools/tlddoc.c from %s; do not edit. "
                    "Regenerate with: cmake --build build --target docs -->\n\n", h->file));
        TLD__RUN(appendf(o, "# %s on one page\n\n", title));
        TLD__RUN(appendf(o, "%s\n", overview));
        TLD__RUN(appendf(o, "This card holds the rules every program that uses %s follows, copied from the top "
                    "comment of %s: enough to write correct code, for a person's first read or a "
                    "coding agent's context. Every function, macro and type is in the manual, "
                    "[tld.md](tld.md).\n\n", h->file, h->file));
        for(size_t k = 0; k < sizeof card_sections / sizeof card_sections[0]; k++){
                int found = 0;
                for(int i = 0; i < n_sec; i++){
                        if(strcmp(sec[i].title, card_sections[k]) == 0){
                                found = 1;
                                TLD__RUN(appendf(o, "## %s\n\n", sec[i].title));
                                TLD__RUN(render_text(o, sec[i].body, text_indent(sec[i].body)));
                        }
                }
                if(!found){
                        fprintf(stderr, "tlddoc: %s: the card needs a %s section in the top comment\n",
                                h->file, card_sections[k]);
                        (*problems)++;
                }
        }
        TLD__MFREE(title);
        TLD__MFREE(overview);
        TLD__MFREE(preamble);
        sections_free(sec, n_sec);
        return TLD_OK;
ERROR:
        TLD__MFREE(title);
        TLD__MFREE(overview);
        TLD__MFREE(preamble);
        sections_free(sec, n_sec);
        return TLD_FAIL;
}

/* Report symbols without a doc comment, modules of tld.h without a module comment and a
 * MODULES list of tld.h that differs from its modules. */
static int lint(header *h, int *problems)
{
        if(strcmp(h->file, "tld.h") == 0){
                lint_module_list(h, problems);
        }
        for(int i = 0; i < h->n_m; i++){
                module *m = h->m[i];
                if(strcmp(h->file, "tld.h") == 0 && m->desc == NULL && !is_part(m)){
                        fprintf(stderr, "tlddoc: %s: module %s has no module comment\n",
                                h->file, m->name);
                        (*problems)++;
                }
                if(strcmp(h->file, "tld.h") == 0 && (m->desc || is_part(m)) && strcmp(m->name, m->title) != 0){
                        fprintf(stderr, "tlddoc: %s: the banner says %s, the module comment "
                                "below it %s\n", h->file, m->name, m->title);
                        (*problems)++;
                }
                for(int j = 0; j < m->n_e; j++){
                        entry *e = m->e[j];
                        if(e->doc == NULL && e->n_trailed < e->n_decl){
                                fprintf(stderr, "tlddoc: %s: %s: no doc comment for",
                                        h->file, m->title);
                                for(int k = 0; k < e->names.n; k++){
                                        fprintf(stderr, " %s", e->names.s[k]);
                                }
                                fputc('\n', stderr);
                                (*problems)++;
                        }
                }
        }
        return TLD_OK;
}

static int same_as_file(const char *path, tld_strbuf *text, int *same)
{
        FILE *f = fopen(path, "rb");
        tld_strbuf *old = NULL;
        *same = 0;
        if(f == NULL){
                return TLD_OK;
        }
        fclose(f);
        TLD__RUN(read_file(path, &old));
        *same = old->len == text->len && memcmp(old->str, text->str, (size_t)text->len) == 0;
        tld_strbuf_free(old);
        return TLD_OK;
ERROR:
        tld_strbuf_free(old);
        return TLD_FAIL;
}

static int write_file(const char *path, tld_strbuf *text)
{
        FILE *f = fopen(path, "wb");
        if(f == NULL){
                TLD__ERROR_MSG("Cannot write %s: %s", path, strerror(errno));
        }
        if(fwrite(text->str, 1, (size_t)text->len, f) != (size_t)text->len){
                fclose(f);
                TLD__ERROR_MSG("Cannot write %s", path);
        }
        if(fclose(f) != 0){
                TLD__ERROR_MSG("Cannot write %s", path);
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* Replace path with text without ever leaving it half written: text goes to a new
 * temporary file in the same directory (path.XXXXXX, from mkstemp), which is flushed,
 * synced and closed with every error checked, given the mode of the file it replaces
 * (or 0666 less the umask for a new file), and renamed over path. On any error the
 * temporary file is removed, path is left as it was and TLD_FAIL is returned. rename()
 * replaces a symbolic link at path with a regular file, and the file's owner and group
 * become those of this process; neither matters for the files in this repository. */
static int replace_file(const char *path, tld_strbuf *text)
{
        struct stat st;
        FILE *f = NULL;
        char *tmp = NULL;
        size_t n = strlen(path) + 8;
        mode_t mode;
        int fd = -1;
        int made = 0;

        if(stat(path, &st) == 0){
                mode = st.st_mode & 07777;
        }else if(errno == ENOENT){
                mode_t mask = umask(0);
                umask(mask);
                mode = 0666 & ~mask;
        }else{
                TLD__ERROR_MSG("Cannot stat %s: %s", path, strerror(errno));
        }
        TLD__MMALLOC(tmp, n);
        snprintf(tmp, n, "%s.XXXXXX", path);
        fd = mkstemp(tmp);
        if(fd < 0){
                TLD__ERROR_MSG("Cannot create a temporary file for %s: %s", path, strerror(errno));
        }
        made = 1;
        if(fchmod(fd, mode) != 0){
                TLD__ERROR_MSG("Cannot set the mode of %s: %s", tmp, strerror(errno));
        }
        f = fdopen(fd, "wb");
        if(f == NULL){
                TLD__ERROR_MSG("Cannot write %s: %s", tmp, strerror(errno));
        }
        fd = -1;        /* f owns it now */
        if(fwrite(text->str, 1, (size_t)text->len, f) != (size_t)text->len || fflush(f) != 0 ||
           fsync(fileno(f)) != 0){
                TLD__ERROR_MSG("Cannot write %s: %s", tmp, strerror(errno));
        }
        if(fclose(f) != 0){
                f = NULL;
                TLD__ERROR_MSG("Cannot write %s: %s", tmp, strerror(errno));
        }
        f = NULL;
        if(rename(tmp, path) != 0){
                TLD__ERROR_MSG("Cannot rename %s to %s: %s", tmp, path, strerror(errno));
        }
        TLD__MFREE(tmp);
        return TLD_OK;
ERROR:
        if(f){
                fclose(f);
        }else if(fd >= 0){
                close(fd);
        }
        if(made){
                remove(tmp);
        }
        TLD__MFREE(tmp);
        return TLD_FAIL;
}

static int count_lines(tld_strbuf *b)
{
        int n = 0;
        for(int i = 0; i < b->len; i++){
                n += b->str[i] == '\n';
        }
        return n;
}

static void usage(void)
{
        fprintf(stderr, "usage: tlddoc [--check] [--out DIR] [--examples DIR] ROOT\n"
                "  Writes DIR/tld.md, DIR/tld_cloud.md and DIR/tld_doc.md (DIR defaults to ROOT/docs)\n"
                "  from the comments in ROOT/tld.h, tld_cloud.h and tld_doc.h, DIR/tld_card.md (the rules of\n"
                "  tld.h on one page) from the top comment of ROOT/tld.h, and the corpus block\n"
                "  in ROOT/tld_doc.h from the entries of DIR/tld.md.\n"
                "  --check writes nothing and exits 1 if a file is out of date or a public\n"
                "  symbol has no doc comment.\n"
                "  --examples DIR writes no manual: each code example of the doc comments of\n"
                "  the headers goes to DIR/tld-NN.c, tld_cloud-NN.c or tld_doc-NN.c, a program\n"
                "  that compiles on its own.\n");
}

/* Write text to path, or with check compare it with path and count a difference in
 * *problems. what is reported after the path ("lines, symbols"). A file that already
 * holds text is not written (its modification time stays, so nothing that includes it
 * is rebuilt) and is reported as unchanged; any other is replaced with replace_file. */
static int put_file(const char *path, tld_strbuf *text, int check, int *problems, const char *what)
{
        int same = 0;
        TLD__RUN(same_as_file(path, text, &same));
        if(check){
                if(!same){
                        fprintf(stderr, "tlddoc: %s is out of date; regenerate with "
                                "cmake --build build --target docs\n", path);
                        (*problems)++;
                }
                return TLD_OK;
        }
        if(same){
                fprintf(stdout, "tlddoc: unchanged %s (%s)\n", path, what);
                return TLD_OK;
        }
        TLD__RUN(replace_file(path, text));
        fprintf(stdout, "tlddoc: wrote %s (%s)\n", path, what);
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int main(int argc, char *argv[])
{
        /* the corpus covers the first N_CORPUS headers; tld_doc.h comes last because its
         * corpus block is written from them */
        enum { N_FILES = 3, N_CORPUS = 1, LIB = 0, DOC = 2 };
        static const char *files[N_FILES] = {"tld.h", "tld_cloud.h", "tld_doc.h"};
        static const char *outs[N_FILES] = {"tld.md", "tld_cloud.md", "tld_doc.md"};
        static const char *impl[N_FILES] = {"TLD_IMPLEMENTATION", "TLD_CLOUD_IMPLEMENTATION", "TLD_DOC_IMPLEMENTATION"};
        const char *root = NULL;
        const char *outdir = NULL;
        int check = 0;
        int problems = 0;
        header *hs[N_FILES] = {NULL, NULL, NULL};
        tld_strbuf *o = NULL;
        tld_strbuf *path = NULL;
        tld_strbuf *src = NULL;
        tld_strbuf *nsrc = NULL;
        char what[128];

        for(int i = 1; i < argc; i++){
                if(strcmp(argv[i], "--check") == 0){
                        check = 1;
                }else if(strcmp(argv[i], "--out") == 0 && i + 1 < argc){
                        outdir = argv[++i];
                }else if(strcmp(argv[i], "--examples") == 0 && i + 1 < argc){
                        ex_dir = argv[++i];
                }else if(strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0){
                        usage();
                        return EXIT_SUCCESS;
                }else if(argv[i][0] == '-' || root){
                        usage();
                        return EXIT_FAILURE;
                }else{
                        root = argv[i];
                }
        }
        if(root == NULL){
                usage();
                return EXIT_FAILURE;
        }
        TLD__RUN(tld_strbuf_alloc(&path, 256));
        TLD__RUN(tld_strbuf_alloc(&o, 1 << 16));
        if(outdir == NULL){
                TLD__RUN(tld_strbuf_append(path, (char *)root));
                TLD__RUN(tld_strbuf_append(path, "/docs"));
        }else{
                TLD__RUN(tld_strbuf_append(path, (char *)outdir));
        }
        if(ex_dir && mkdir(ex_dir, 0755) != 0 && errno != EEXIST){
                TLD__ERROR_MSG("Cannot create %s: %s", ex_dir, strerror(errno));
        }
        if(!check && !ex_dir && mkdir(TLD_STR(path), 0755) != 0 && errno != EEXIST){
                TLD__ERROR_MSG("Cannot create %s: %s", TLD_STR(path), strerror(errno));
        }
        for(int f = 0; f < N_FILES; f++){
                int len = path->len;
                if(f == DOC && !ex_dir){
                        /* the corpus block in tld_doc.h, before its manual is made */
                        int n_rec = 0;
                        TLD__RUN(tld_strbuf_clear(o));
                        TLD__RUN(corpus_block(hs, N_CORPUS, LIB, o, &n_rec));
                        TLD__RUN(tld_strbuf_clear(path));
                        TLD__RUN(tld_strbuf_append(path, (char *)root));
                        TLD__RUN(tld_strbuf_append(path, "/"));
                        TLD__RUN(tld_strbuf_append(path, (char *)files[DOC]));
                        TLD__RUN(read_file(TLD_STR(path), &src));
                        TLD__RUN(tld_strbuf_alloc(&nsrc, src->len + o->len + 1));
                        TLD__RUN(replace_block(TLD_STR(path), TLD_STR(src), o, nsrc));
                        snprintf(what, sizeof what, "corpus block, %d records", n_rec);
                        TLD__RUN(put_file(TLD_STR(path), nsrc, check, &problems, what));
                        tld_strbuf_free(src);
                        tld_strbuf_free(nsrc);
                        src = NULL;
                        nsrc = NULL;
                        TLD__RUN(tld_strbuf_clear(path));
                        if(outdir == NULL){
                                TLD__RUN(tld_strbuf_append(path, (char *)root));
                                TLD__RUN(tld_strbuf_append(path, "/docs"));
                        }else{
                                TLD__RUN(tld_strbuf_append(path, (char *)outdir));
                        }
                        len = path->len;
                }
                TLD__RUN(parse_header(root, files[f], &hs[f]));
                TLD__RUN(tld_strbuf_clear(o));
                ex_file = files[f];
                ex_n = 0;
                if(ex_dir){
                        TLD__RUN(render(hs[f], impl[f], o));
                        fprintf(stdout, "tlddoc: %d examples from %s in %s\n", ex_n, files[f], ex_dir);
                        continue;
                }
                TLD__RUN(lint(hs[f], &problems));
                TLD__RUN(render(hs[f], impl[f], o));
                TLD__RUN(tld_strbuf_append(path, "/"));
                TLD__RUN(tld_strbuf_append(path, (char *)outs[f]));
                snprintf(what, sizeof what, "%d lines, %d symbols", count_lines(o),
                         count_symbols(hs[f]));
                TLD__RUN(put_file(TLD_STR(path), o, check, &problems, what));
                path->len = len;
                path->str[len] = 0;
                if(f == LIB){
                        TLD__RUN(tld_strbuf_clear(o));
                        TLD__RUN(render_card(hs[f], o, &problems));
                        TLD__RUN(tld_strbuf_append(path, "/tld_card.md"));
                        snprintf(what, sizeof what, "%d lines", count_lines(o));
                        TLD__RUN(put_file(TLD_STR(path), o, check, &problems, what));
                        path->len = len;
                        path->str[len] = 0;
                }
        }
        for(int f = 0; f < N_FILES; f++){
                header_free(hs[f]);
        }
        tld_strbuf_free(o);
        tld_strbuf_free(path);
        if(check && problems == 0){
                fprintf(stdout, "tlddoc: docs are current\n");
        }
        return check && problems ? EXIT_FAILURE : EXIT_SUCCESS;
ERROR:
        for(int f = 0; f < N_FILES; f++){
                header_free(hs[f]);
        }
        tld_strbuf_free(o);
        tld_strbuf_free(path);
        tld_strbuf_free(src);
        tld_strbuf_free(nsrc);
        return EXIT_FAILURE;
}
