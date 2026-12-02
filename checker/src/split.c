/* split: find top-level function definitions in C text without a parser.
 *
 * One pass over the text tracks comments, string and character literals, preprocessor
 * lines (with backslash continuations) and the depth of braces. A '{' at depth 0 whose
 * last significant character before it is ')' opens a function body; the identifier before
 * the '(' that matches that ')' is its name. The header starts after the last ';', '}' or
 * preprocessor line at depth 0. 'extern "C" {' does not count as a level. */
#include "tc.h"

#include <ctype.h>

static char *dup_n(const char *s, size_t n)
{
        char *d = malloc(n + 1);
        if(d != NULL){
                memcpy(d, s, n);
                d[n] = '\0';
        }
        return d;
}

/* The kind of every byte: 1 if it is code, 0 if it is in a comment, literal or
 * preprocessor line. */
static int classify(const char *t, size_t n, char *code)
{
        size_t i = 0;
        int bol = 1;    /* only white space since the start of the line */
        while(i < n){
                char c = t[i];
                if(bol && c == '#'){
                        /* preprocessor line, with continuations; comments inside end it as usual */
                        while(i < n && t[i] != '\n'){
                                if(t[i] == '\\' && i + 1 < n && t[i + 1] == '\n'){
                                        code[i] = 0;
                                        code[i + 1] = 0;
                                        i += 2;
                                        continue;
                                }
                                if(t[i] == '/' && i + 1 < n && t[i + 1] == '*'){
                                        code[i++] = 0;
                                        code[i++] = 0;
                                        while(i < n && !(t[i] == '*' && i + 1 < n && t[i + 1] == '/')){
                                                code[i++] = 0;
                                        }
                                        if(i < n){
                                                code[i++] = 0;
                                                code[i++] = 0;
                                        }
                                        continue;
                                }
                                code[i++] = 0;
                        }
                        continue;
                }
                if(c == '/' && i + 1 < n && t[i + 1] == '/'){
                        while(i < n && t[i] != '\n'){
                                code[i++] = 0;
                        }
                        continue;
                }
                if(c == '/' && i + 1 < n && t[i + 1] == '*'){
                        code[i++] = 0;
                        code[i++] = 0;
                        while(i < n && !(t[i] == '*' && i + 1 < n && t[i + 1] == '/')){
                                code[i++] = 0;
                        }
                        if(i < n){
                                code[i++] = 0;
                                code[i++] = 0;
                        }
                        bol = 0;
                        continue;
                }
                if(c == '"' || c == '\''){
                        char q = c;
                        code[i++] = 0;
                        while(i < n && t[i] != q && t[i] != '\n'){
                                if(t[i] == '\\' && i + 1 < n){
                                        code[i++] = 0;
                                }
                                code[i++] = 0;
                        }
                        if(i < n){
                                code[i++] = 0;
                        }
                        bol = 0;
                        continue;
                }
                code[i] = 1;
                if(c == '\n'){
                        bol = 1;
                }else if(!isspace((unsigned char)c)){
                        bol = 0;
                }
                i++;
        }
        return TLD_OK;
}

static int is_ident(char c)
{
        return isalnum((unsigned char)c) || c == '_';
}

/* Does the code before position i (skipping space) end with the word w? */
static int ends_with_word(const char *t, const char *code, size_t i, const char *w)
{
        size_t n = strlen(w);
        while(i > 0 && (!code[i - 1] || isspace((unsigned char)t[i - 1]))){
                i--;
        }
        if(i < n || strncmp(t + i - n, w, n) != 0){
                return 0;
        }
        return i == n || !is_ident(t[i - n - 1]);
}

static int add_func(tc_funcs *out, tc_func *f)
{
        if(out->n == out->n_alloc){
                int na = out->n_alloc ? out->n_alloc * 2 : 64;
                tc_func *v = realloc(out->v, (size_t)na * sizeof *v);
                if(v == NULL){
                        return TLD_FAIL;
                }
                out->v = v;
                out->n_alloc = na;
        }
        out->v[out->n++] = *f;
        return TLD_OK;
}

/* The name before the parameter list that ends at the ')' at position close. */
static int func_name(const char *t, const char *code, size_t hdr, size_t close, size_t *ns, size_t *ne)
{
        size_t i = close;
        int depth = 0;
        for(;;){
                if(code[i]){
                        if(t[i] == ')'){
                                depth++;
                        }else if(t[i] == '('){
                                depth--;
                                if(depth == 0){
                                        break;
                                }
                        }
                }
                if(i == hdr){
                        return TLD_FAIL;
                }
                i--;
        }
        /* i at '(' : skip space back to the identifier */
        while(i > hdr && (isspace((unsigned char)t[i - 1]) || !code[i - 1])){
                i--;
        }
        if(i > hdr && t[i - 1] == ')'){
                /* int (*pick(int i))(int): a parenthesised declarator; the name is the one
                 * before the last parameter list inside it */
                size_t j = i - 1;
                while(j > hdr && (isspace((unsigned char)t[j - 1]) || !code[j - 1])){
                        j--;
                }
                return j > hdr && t[j - 1] == ')' ? func_name(t, code, hdr, j - 1, ns, ne) : TLD_FAIL;
        }
        *ne = i;
        while(i > hdr && code[i - 1] && is_ident(t[i - 1])){
                i--;
        }
        *ns = i;
        return *ns < *ne ? TLD_OK : TLD_FAIL;
}

/* Start of the doc comment that ends just above the header at hdr (only blank lines
 * between), or hdr. */
static size_t doc_start(const char *t, const char *code, size_t lo, size_t hdr)
{
        size_t i = hdr;
        size_t start = hdr;
        /* back over white space */
        while(i > lo && isspace((unsigned char)t[i - 1]) && code[i - 1]){
                i--;
        }
        if(i > lo && !code[i - 1] && i >= 2 && t[i - 1] == '/' && t[i - 2] == '*'){
                /* a block comment ends here: find its start */
                size_t j = i - 2;
                while(j > lo && !(t[j] == '/' && t[j + 1] == '*')){
                        j--;
                }
                if(t[j] == '/' && t[j + 1] == '*'){
                        start = j;
                }
        }else{
                /* consecutive // lines */
                size_t j = i;
                for(;;){
                        size_t ls = j;
                        while(ls > lo && t[ls - 1] != '\n'){
                                ls--;
                        }
                        size_t k = ls;
                        while(k < j && (t[k] == ' ' || t[k] == '\t')){
                                k++;
                        }
                        if(k + 1 < j && t[k] == '/' && t[k + 1] == '/'){
                                start = k;
                                if(ls == lo){
                                        break;
                                }
                                j = ls - 1;
                                continue;
                        }
                        break;
                }
        }
        /* include the indentation of the first line */
        while(start > lo && (t[start - 1] == ' ' || t[start - 1] == '\t')){
                start--;
        }
        return start;
}

int tc_split(const char *file, const char *text, tc_funcs *out)
{
        size_t n = strlen(text);
        char *code = NULL;
        int *line_at = NULL;
        int depth = 0;
        int extern_c = 0;       /* open extern "C" blocks at depth 0 */
        size_t hdr = 0;         /* start of the current top-level declaration */
        size_t lo = 0;          /* end of the previous top-level item */
        size_t body = 0;
        size_t close = 0;
        int rc = TLD_FAIL;
        if(n == 0){
                return TLD_OK;
        }
        code = calloc(n, 1);
        line_at = malloc(n * sizeof *line_at);
        if(code == NULL || line_at == NULL){
                goto done;
        }
        for(size_t i = 0, l = 1; i < n; i++){
                line_at[i] = (int)l;
                if(text[i] == '\n'){
                        l++;
                }
        }
        classify(text, n, code);
        for(size_t i = 0; i < n; i++){
                char c = text[i];
                if(!code[i]){
                        /* a preprocessor line at depth 0 ends a declaration */
                        if(depth == 0 && text[i] == '#'){
                                size_t j = i;
                                while(j < n && !code[j]){
                                        j++;
                                }
                                /* only if this run really is a directive line */
                                hdr = lo = j;
                                i = j - 1;
                        }
                        continue;
                }
                if(depth == 0){
                        if(c == ';' || c == '}'){
                                if(c == '}' && extern_c > 0){
                                        extern_c--;
                                }
                                hdr = lo = i + 1;
                                continue;
                        }
                        if(c == '{'){
                                size_t k = i;
                                while(k > hdr && (!code[k - 1] || isspace((unsigned char)text[k - 1]))){
                                        k--;
                                }
                                if(k > hdr && text[k - 1] == ')'){
                                        body = i;
                                        close = k - 1;
                                        depth = 1;
                                        continue;
                                }
                                if(ends_with_word(text, code, i, "extern")){
                                        /* extern "C" { : the literal is not code, so the word before { is extern */
                                        extern_c++;
                                        hdr = lo = i + 1;
                                        continue;
                                }
                                body = 0;
                                depth = 1;
                                continue;
                        }
                        continue;
                }
                if(c == '{'){
                        depth++;
                }else if(c == '}'){
                        depth--;
                        if(depth == 0){
                                if(body != 0){
                                        size_t ns;
                                        size_t ne;
                                        size_t hs = hdr;
                                        int found;
                                        while(hs < body && isspace((unsigned char)text[hs])){
                                                hs++;
                                        }
                                        found = func_name(text, code, hs, close, &ns, &ne) == TLD_OK;
                                        /* void f(void) __attribute__((x)) { : the name is before the attribute */
                                        while(found && ne - ns == 13 && strncmp(text + ns, "__attribute__", 13) == 0){
                                                size_t k = ns;
                                                while(k > hs && (isspace((unsigned char)text[k - 1]) || !code[k - 1])){
                                                        k--;
                                                }
                                                found = k > hs && text[k - 1] == ')'
                                                        && func_name(text, code, hs, k - 1, &ns, &ne) == TLD_OK;
                                        }
                                        if(found){
                                                size_t ds = doc_start(text, code, lo, hs);
                                                tc_func f;
                                                memset(&f, 0, sizeof f);
                                                f.file = dup_n(file, strlen(file));
                                                f.name = dup_n(text + ns, ne - ns);
                                                f.first = line_at[ds];
                                                f.last = line_at[i];
                                                f.text = dup_n(text + ds, i + 1 - ds);
                                                for(size_t w = hs; w + 6 <= ns; w++){
                                                        if(code[w] && strncmp(text + w, "static", 6) == 0
                                                           && (w == 0 || !is_ident(text[w - 1])) && !is_ident(text[w + 6])){
                                                                f.is_static = 1;
                                                                break;
                                                        }
                                                }
                                                if(f.file == NULL || f.name == NULL || f.text == NULL || add_func(out, &f) != TLD_OK){
                                                        free(f.file);
                                                        free(f.name);
                                                        free(f.text);
                                                        goto done;
                                                }
                                        }
                                }
                                body = 0;
                                close = 0;
                                hdr = lo = i + 1;
                        }
                }
        }
        rc = TLD_OK;
done:
        free(code);
        free(line_at);
        return rc;
}

void tc_funcs_free(tc_funcs *f)
{
        for(int i = 0; i < f->n; i++){
                free(f->v[i].file);
                free(f->v[i].name);
                free(f->v[i].text);
        }
        free(f->v);
        memset(f, 0, sizeof *f);
}
