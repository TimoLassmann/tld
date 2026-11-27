/* tests/migrate: old.c is code written for the old tld, and expected.c is what
 * tools/migrate.py makes of it (checked by run.sh). Neither is compiled. */
#include "tld.h"
#include "string/tld-string.h"
#include "lib/tld/src/stats/tld-auc.h"
#include "tpool/tpool_sig.h"
/* logsum and kdtree in a comment stay */
struct own { int logsum; };
static int own_helper(struct own *o) { return o->logsum; }

#define MY_ERR(...) ERROR_MSG(__VA_ARGS__)
#define MY_LOG(fmt, ...) tld_log(fmt, __VA_ARGS__)

int run(tld_strbuf *b, double *Y, double *Yh, int n, double *w, char *path, char **name, double **pts, uint32_t *ids)
{
        struct tld_rng *rng = NULL;
        struct tld_rng_dist *d = NULL;
        tld_kdtree *t = NULL;
        tld_json_obj *o = NULL;
        double auc, thr, s;
        double x[2] = {0, 0};
        if(tld_rng_alloc(&rng, 42) != TLD_OK) goto ERROR;
        if(!(rng != NULL)){ tld_error("no generator"); goto ERROR; }
        if(tld_galloc(&w, 4) != TLD_OK) goto ERROR;
        if(tld_rng_dist_alloc(&d, w, n) != TLD_OK) goto ERROR;
        int k = tld_rng_dist_sample(d);
        if(tld_kdtree_alloc(&t, 2) != TLD_OK) goto ERROR;
        if(tld_kdtree_insert(t, x, 1) != TLD_OK) goto ERROR;
        if(tld_kdtree_build(t, pts, ids, 1) != TLD_OK) goto ERROR;
        if(tld_json_parse(TLD_STR(b), &o) != TLD_OK) goto ERROR;
        if(tld_auc(Y, Yh, n, NULL, &auc) != TLD_OK) goto ERROR;
        if(tld_auc(Y, Yh, n, &thr, NULL) != TLD_OK) goto ERROR;
        if(tld_sigmoid(auc, &s) != TLD_OK) goto ERROR;
        if(tld_path_exists(path)){ tld_log("found"); }
        if(!tld_path_is_dir(path)){ if(tld_path_mkdir(path) != TLD_OK) goto ERROR; }
        if(!(!tld_path_exists(path))){ tld_error("should not exist: %s", path); goto ERROR; }
        if(tld_path_exists(path)){ tld_log("%s", path); }
        if(tld_path_filename(path, name) != TLD_OK) goto ERROR;
        tld_strbuf_append(b, "x");
        tld_log("%s %d", "kdtree", k);
        tld_warn("%s", path);
        tld_thread_pool_stop_all();
        if(tld_global_stop_run){ return TLD_FAIL; }
        tld_hash_print(NULL);
        TLD_JSON_OBJECT(TLD_JSTR("a", "b"), TLD_JAUTO("c", "1"));
        tld_rng_free(rng);
        tld_rng_dist_free(d);
        tld_kdtree_free(t);
        own_helper(NULL);
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

struct item { char *name; double *v; };
int idioms(struct item *it, int n, char **buf)
{
        double **m = NULL;
        if((it->name = calloc(1, sizeof(char) * 64)) == NULL){ tld_error("Out of memory"); goto ERROR; }
        { void *tld_new_ = realloc(*buf, n * 2); if(tld_new_ == NULL){ tld_error("Out of memory"); goto ERROR; } *buf = tld_new_; }
        if(tld_galloc(&m, n, 4) != TLD_OK) goto ERROR;
        if(n > 3) { if(own_helper(NULL) != TLD_OK) goto ERROR; } else tld_log("small");
        for(int i = 0; i < n; i++) { if(tld_strbuf_append_char(NULL, 'x') != TLD_OK) goto ERROR; }
        if((n > 1 ? TLD_OK : TLD_FAIL) != TLD_OK) goto ERROR;
        if(n == 7){
                tld_error("seven: %d", n); goto ERROR;
        }
        if(!it) { tld_error("no item"); goto ERROR; }
        MMALLOC_ALIGNED(it->v, 64, 32);
        int rc = RUN(own_helper(NULL));
        tld_section("done"); tld_kv("n", "%d", n); tld_success("ok"); tld_debug("dbg");
        free(it->name); it->name = NULL;
        tld_gfree(m);
        return TLD_OK;
ERROR:
        free(it->name); it->name = NULL;
        tld_gfree(m);
        return TLD_FAIL;
}
