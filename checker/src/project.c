/* project: the C files a project compiles, from compile_commands.json, plus the files they
 * include with #include "..." (headers and, in unity builds, .c files). */
#include "tc.h"

#include <ctype.h>
#include <limits.h>

typedef struct {
        char **v;
        int n;
        int n_alloc;
} strv;

static int strv_has(const strv *s, const char *x)
{
        for(int i = 0; i < s->n; i++){
                if(strcmp(s->v[i], x) == 0){
                        return 1;
                }
        }
        return 0;
}

static int strv_add(strv *s, const char *x)
{
        char *d;
        if(strv_has(s, x)){
                return TLD_OK;
        }
        if(s->n == s->n_alloc){
                int na = s->n_alloc ? s->n_alloc * 2 : 32;
                char **v = realloc(s->v, (size_t)na * sizeof *v);
                if(v == NULL){
                        return TLD_FAIL;
                }
                s->v = v;
                s->n_alloc = na;
        }
        d = strdup(x);
        if(d == NULL){
                return TLD_FAIL;
        }
        s->v[s->n++] = d;
        return TLD_OK;
}

static void strv_free(strv *s)
{
        for(int i = 0; i < s->n; i++){
                free(s->v[i]);
        }
        free(s->v);
        memset(s, 0, sizeof *s);
}

/* dir/path, or path when it is absolute; then the real path. NULL if it does not exist
 * or is longer than PATH_MAX. */
static char *resolve(const char *dir, const char *path)
{
        char buf[PATH_MAX];
        char real[PATH_MAX];
        int n;
        if(path[0] == '/'){
                n = snprintf(buf, sizeof buf, "%s", path);
        }else{
                n = snprintf(buf, sizeof buf, "%s/%s", dir, path);
        }
        if(n < 0 || (size_t)n >= sizeof buf){
                return NULL;
        }
        if(realpath(buf, real) == NULL){
                return NULL;
        }
        return strdup(real);
}

static int ends_with(const char *s, const char *suffix)
{
        size_t n = strlen(s);
        size_t m = strlen(suffix);
        return n >= m && strcmp(s + n - m, suffix) == 0;
}

static int under(const char *path, const char *dir)
{
        size_t n = strlen(dir);
        if(n > 0 && dir[n - 1] == '/'){
                n--;    /* "/" (the root) holds every absolute path */
        }
        return strncmp(path, dir, n) == 0 && (path[n] == '/' || path[n] == '\0');
}

/* Add the -I directories of one compile command (an arguments array or a command string). */
static int add_includes(tld_json_obj *e, int i, const char *dir, strv *inc)
{
        char key[64];
        tld_json_arr *args = NULL;
        const char *cmd = NULL;
        strv words;
        int rc = TLD_FAIL;
        memset(&words, 0, sizeof words);
        snprintf(key, sizeof key, "[%d].arguments", i);
        if(tld_json_get_arr(e, key, &args) == TLD_OK){
                for(int k = 0; k < args->n; k++){
                        const tld_json_val *a = args->v[k];
                        if(a->type == TLD_JSON_STR && a->value.str != NULL){
                                const char *w = TLD_STR(a->value.str);
                                /* duplicates are fine here: words is only read in order */
                                if(words.n == words.n_alloc){
                                        int na = words.n_alloc ? words.n_alloc * 2 : 32;
                                        char **v = realloc(words.v, (size_t)na * sizeof *v);
                                        if(v == NULL){
                                                goto done;
                                        }
                                        words.v = v;
                                        words.n_alloc = na;
                                }
                                if((words.v[words.n] = strdup(w)) == NULL){
                                        goto done;
                                }
                                words.n++;
                        }
                }
        }else{
                snprintf(key, sizeof key, "[%d].command", i);
                if(tld_json_get_str(e, key, &cmd) == TLD_OK){
                        const char *s = cmd;
                        while(*s){
                                const char *b;
                                while(isspace((unsigned char)*s)){
                                        s++;
                                }
                                b = s;
                                while(*s && !isspace((unsigned char)*s)){
                                        s++;
                                }
                                if(s > b){
                                        if(words.n == words.n_alloc){
                                                int na = words.n_alloc ? words.n_alloc * 2 : 32;
                                                char **v = realloc(words.v, (size_t)na * sizeof *v);
                                                if(v == NULL){
                                                        goto done;
                                                }
                                                words.v = v;
                                                words.n_alloc = na;
                                        }
                                        if((words.v[words.n] = strndup(b, (size_t)(s - b))) == NULL){
                                                goto done;
                                        }
                                        words.n++;
                                }
                        }
                }
        }
        for(int k = 0; k < words.n; k++){
                const char *d = NULL;
                if(strcmp(words.v[k], "-I") == 0 || strcmp(words.v[k], "-iquote") == 0){
                        d = k + 1 < words.n ? words.v[++k] : NULL;
                }else if(strncmp(words.v[k], "-I", 2) == 0){
                        d = words.v[k] + 2;
                }
                if(d != NULL){
                        char *r = resolve(dir, d);
                        if(r != NULL){
                                int a = strv_add(inc, r);
                                free(r);
                                if(a != TLD_OK){
                                        goto done;
                                }
                        }
                }
        }
        rc = TLD_OK;
done:
        strv_free(&words);
        return rc;
}

/* The longest common directory of the paths. */
static char *common_dir(const strv *s)
{
        char *c;
        char *slash;
        if(s->n == 0){
                return NULL;
        }
        c = strdup(s->v[0]);
        if(c == NULL){
                return NULL;
        }
        slash = strrchr(c, '/');
        if(slash != NULL){
                *slash = '\0';
        }
        for(int i = 1; i < s->n; i++){
                while(!under(s->v[i], c)){
                        slash = strrchr(c, '/');
                        if(slash == NULL || slash == c){
                                c[0] = '/';
                                c[1] = '\0';
                                break;
                        }
                        *slash = '\0';
                }
        }
        return c;
}

/* Follow the #include "..." lines of file. */
static int follow(const char *file, const strv *inc, const char *base, strv *files)
{
        tld_strbuf *b = NULL;
        char dir[PATH_MAX];
        char *slash;
        const char *p;
        int rc = TLD_FAIL;
        snprintf(dir, sizeof dir, "%s", file);
        slash = strrchr(dir, '/');
        if(slash != NULL){
                *slash = '\0';
        }
        if(tld_strbuf_alloc(&b, 4096) != TLD_OK || tld_path_read(file, &b) != TLD_OK){
                goto done;
        }
        for(p = TLD_STR(b); *p; ){
                const char *e = strchr(p, '\n');
                const char *s = p;
                size_t len = e ? (size_t)(e - p) : strlen(p);
                const char *end = p + len;
                while(s < end && isspace((unsigned char)*s)){
                        s++;
                }
                if(s < end && *s == '#'){
                        s++;
                        while(s < end && isspace((unsigned char)*s)){
                                s++;
                        }
                        if((size_t)(end - s) > 7 && strncmp(s, "include", 7) == 0){
                                s += 7;
                                while(s < end && isspace((unsigned char)*s)){
                                        s++;
                                }
                                if(s < end && *s == '"'){
                                        const char *q = memchr(s + 1, '"', (size_t)(end - s - 1));
                                        if(q != NULL && (size_t)(q - s - 1) < PATH_MAX){
                                                char name[PATH_MAX];
                                                char *r;
                                                snprintf(name, sizeof name, "%.*s", (int)(q - s - 1), s + 1);
                                                r = resolve(dir, name);
                                                for(int k = 0; r == NULL && k < inc->n; k++){
                                                        r = resolve(inc->v[k], name);
                                                }
                                                if(r != NULL){
                                                        int a = under(r, base) ? strv_add(files, r) : TLD_OK;
                                                        free(r);
                                                        if(a != TLD_OK){
                                                                goto done;
                                                        }
                                                }
                                        }
                                }
                        }
                }
                p = e ? e + 1 : end;
        }
        rc = TLD_OK;
done:
        tld_strbuf_free(b);
        return rc;
}

int tc_project_load(const char *ccjson, tc_files *out)
{
        tld_strbuf *b = NULL;
        tld_json_obj *j = NULL;
        tld_json_arr *entries = NULL;
        char *root = NULL;
        char *base = NULL;
        strv srcs;
        strv span;      /* the sources and their build directories: base is their common directory */
        strv inc;
        strv files;
        int rc = TLD_FAIL;
        memset(out, 0, sizeof *out);
        memset(&srcs, 0, sizeof srcs);
        memset(&span, 0, sizeof span);
        memset(&inc, 0, sizeof inc);
        memset(&files, 0, sizeof files);
        {
                char real[PATH_MAX];
                char *slash;
                if(realpath(ccjson, real) == NULL){
                        tld_error("%s: no such file", ccjson);
                        goto done;
                }
                slash = strrchr(real, '/');
                *slash = '\0';
                root = strdup(real[0] ? real : "/");
                if(root == NULL){
                        goto done;
                }
        }
        if(tld_strbuf_alloc(&b, 4096) != TLD_OK || tld_path_read(ccjson, &b) != TLD_OK){
                goto done;
        }
        if(tld_json_parse(TLD_STR(b), &j) != TLD_OK || tld_json_get_arr(j, "Top Level Arr", &entries) != TLD_OK){
                tld_error("%s: not a compile_commands.json (a JSON array of compile commands)", ccjson);
                goto done;
        }
        for(int i = 0; i < entries->n; i++){
                char key[64];
                const char *d = NULL;
                const char *f = NULL;
                char *dir;
                char *path;
                snprintf(key, sizeof key, "[%d].directory", i);
                if(tld_json_get_str(j, key, &d) != TLD_OK){
                        d = ".";
                }
                dir = resolve(root, d);
                if(dir == NULL){
                        tld_error("%s: entry %d: directory %s does not exist", ccjson, i, d);
                        goto done;
                }
                snprintf(key, sizeof key, "[%d].file", i);
                if(tld_json_get_str(j, key, &f) != TLD_OK){
                        free(dir);
                        tld_error("%s: entry %d has no file", ccjson, i);
                        goto done;
                }
                path = resolve(dir, f);
                if(path != NULL && ends_with(path, ".c")){
                        char dot[PATH_MAX];
                        snprintf(dot, sizeof dot, "%s/.", dir);
                        if(strv_add(&srcs, path) != TLD_OK || strv_add(&span, path) != TLD_OK
                           || strv_add(&span, dot) != TLD_OK || add_includes(j, i, dir, &inc) != TLD_OK){
                                free(path);
                                free(dir);
                                goto done;
                        }
                }else if(path == NULL){
                        tld_warn("%s: entry %d: %s does not exist; skipped", ccjson, i, f);
                }
                free(path);
                free(dir);
        }
        if(srcs.n == 0){
                tld_error("%s: no C source files", ccjson);
                goto done;
        }
        base = common_dir(&span);
        if(base == NULL){
                goto done;
        }
        for(int i = 0; i < srcs.n; i++){
                if(strv_add(&files, srcs.v[i]) != TLD_OK){
                        goto done;
                }
        }
        /* files grows while it is walked: each new file is followed in turn */
        for(int i = 0; i < files.n; i++){
                if(follow(files.v[i], &inc, base, &files) != TLD_OK){
                        goto done;
                }
        }
        out->path = files.v;
        out->n = files.n;
        out->n_alloc = files.n_alloc;
        out->root = root;
        memset(&files, 0, sizeof files);
        root = NULL;
        rc = TLD_OK;
done:
        free(root);
        free(base);
        strv_free(&srcs);
        strv_free(&span);
        strv_free(&inc);
        strv_free(&files);
        tld_json_obj_free(j);
        tld_strbuf_free(b);
        return rc;
}

void tc_files_free(tc_files *f)
{
        for(int i = 0; i < f->n; i++){
                free(f->path[i]);
        }
        free(f->path);
        free(f->root);
        memset(f, 0, sizeof *f);
}

const char *tc_rel(const tc_files *f, const char *path)
{
        if(f->root != NULL && under(path, f->root) && path[strlen(f->root)] == '/'){
                return path + strlen(f->root) + 1;
        }
        return path;
}
