/* oom-tld: allocation-failure sweep over tld.h and tld_doc.h (see oom.h). Each scenario
 * uses one module the way a program would; every allocation it makes fails in turn. */
#include "oom.h"
#define TLD_IMPLEMENTATION
#define TLD_DOC_IMPLEMENTATION
#include "tld_doc.h"

static int sc_str(void)
{
        tld_strbuf *a = NULL, *b = NULL;
        TEST_RUN(tld_strbuf_alloc(&a, 8));
        for(int i = 0; i < 12; i++){
                TEST_RUN(tld_strbuf_append(a, "0123456789"));
                TEST_RUN(tld_strbuf_append_char(a, '-'));
        }
        TEST_RUN(tld_strbuf_prepend(a, "start:"));
        TEST_RUN(tld_strbuf_alloc(&b, 4));
        TEST_RUN(tld_strbuf_copy(b, a));
        TEST_RUN(tld_strbuf_append(b, TLD_STR(b)));
        TEST_RUN(tld_strbuf_append_n(b, "a\0b", 3));
        tld_strbuf_free(a); tld_strbuf_free(b);
        return TLD_OK;
ERROR:
        tld_strbuf_free(a); tld_strbuf_free(b);
        return TLD_FAIL;
}

static int sc_hash(void)
{
        tld_hash *h = NULL;
        const char *k, *v;
        char key[32], val[160];
        TEST_RUN(tld_hash_alloc(&h, 16));
        for(int i = 0; i < 120; i++){
                snprintf(key, sizeof key, "key%d", i);
                snprintf(val, sizeof val, "value %d %0*d", i, i, 0);      /* values of growing length */
                TEST_RUN(tld_hash_add(&h, key, val));
        }
        TEST_RUN(tld_hash_add(&h, "key3", "a replacement value that is much longer than the one before it, to force growth"));
        TEST_RUN(tld_hash_rename(h, "key5", "renamed"));
        TEST_RUN(tld_hash_del(h, "key7"));
        TEST_RUN(tld_hash_get(h, "renamed", &v));
        TEST_RUN(tld_hash_iter_init(h));
        while(tld_hash_iter_next(h, &k, &v) == TLD_OK){ }
        tld_hash_free(h);
        return TLD_OK;
ERROR:
        tld_hash_free(h);
        return TLD_FAIL;
}

static int sc_hash_auto(void)           /* tld_hash_add creates the map */
{
        tld_hash *h = NULL;
        TEST_RUN(tld_hash_add(&h, "a", "1"));
        TEST_RUN(tld_hash_add(&h, "b", "2"));
        tld_hash_free(h);
        return TLD_OK;
ERROR:
        tld_hash_free(h);
        return TLD_FAIL;
}

static const char *DOC =
        "{\"name\": \"x\\ty \\u00e9 \\ud83d\\ude00\", \"n\": 3, \"big\": 12345678901234, \"f\": 0.25, \"t\": true, \"z\": null,"
        " \"list\": [1, 2.5, \"three\", [4, 5, {\"deep\": [6, 7]}], {\"k\": \"v\"}],"
        " \"obj\": {\"a\": {\"b\": {\"c\": \"d\", \"name\": \"inner\"}}, \"e\": []},"
        " \"m1\": 1, \"m2\": 2, \"m3\": 3, \"m4\": 4, \"m5\": 5, \"m6\": 6, \"m7\": 7, \"m8\": 8, \"m9\": 9, \"m10\": 10,"
        " \"m11\": 11, \"m12\": 12, \"m13\": 13, \"m14\": 14, \"m15\": 15, \"m16\": 16, \"m17\": 17, \"m18\": 18}";

static int sc_json_parse(void)
{
        tld_strbuf *b = NULL, *out = NULL;
        tld_json_obj *j = NULL, *c = NULL, *found = NULL, *sub = NULL;
        tld_json_arr *arr = NULL;
        tld_json_val *v = NULL;
        const char *s = NULL;
        double d; int64_t i64; int bo;
        TEST_RUN(tld_strbuf_alloc(&b, 64));
        TEST_RUN(tld_strbuf_append(b, DOC));
        TEST_RUN(tld_json_parse(TLD_STR(b), &j));
        TEST_RUN(tld_json_get_str(j, "name", &s));
        TEST_RUN(tld_json_get_num(j, "f", &d));
        TEST_RUN(tld_json_get_int(j, "big", &i64));
        TEST_RUN(tld_json_get_bool(j, "t", &bo));
        TEST_RUN(tld_json_get_obj(j, "obj.a.b", &sub));
        TEST_RUN(tld_json_get_arr(j, "list", &arr));
        TEST_RUN(tld_json_search(j, (char *)"name", &found));
        TEST_RUN(tld_json_val_alloc(&v));
        TEST_RUN(tld_json_val_copy(v, j->v[6]));                     /* the list */
        TEST_RUN(tld_json_set_val(j, (char *)"obj.a.copy", v));
        TEST_RUN(tld_json_set_val(j, (char *)"list[5]", v));
        TEST_RUN(tld_json_set_val(j, (char *)"n", v));
        TEST_RUN(tld_json_obj_copy(&c, j));
        TEST_RUN(tld_strbuf_alloc(&out, 16));
        TEST_RUN(tld_json_dump(c, out, 0));
        tld_json_val_free(v); tld_json_obj_free(found); tld_json_obj_free(c); tld_json_obj_free(j);
        tld_strbuf_free(b); tld_strbuf_free(out);
        return TLD_OK;
ERROR:
        tld_json_val_free(v); tld_json_obj_free(found); tld_json_obj_free(c); tld_json_obj_free(j);
        tld_strbuf_free(b); tld_strbuf_free(out);
        return TLD_FAIL;
}

static int sc_json_toparr(void)
{
        tld_strbuf *b = NULL, *out = NULL;
        tld_json_obj *j = NULL;
        TEST_RUN(tld_strbuf_alloc(&b, 64));
        TEST_RUN(tld_strbuf_append(b, "[{\"a\": [1, 2, 3]}, \"x\", [[\"y\"]]]"));
        TEST_RUN(tld_json_parse(TLD_STR(b), &j));
        TEST_RUN(tld_strbuf_alloc(&out, 16));
        TEST_RUN(tld_json_dump(j, out, 0));
        tld_json_obj_free(j); tld_strbuf_free(b); tld_strbuf_free(out);
        return TLD_OK;
ERROR:
        tld_json_obj_free(j); tld_strbuf_free(b); tld_strbuf_free(out);
        return TLD_FAIL;
}

static int sc_json_build(void)          /* the documented way: TLD_JSON_OBJECT returns NULL on failure */
{
        tld_strbuf *out = NULL;
        tld_json_obj *o = TLD_JSON_OBJECT(TLD_JSTR("name", "x"), TLD_JINT("n", 3), TLD_JNUM("f", 0.5), TLD_JBOOL("t", 1), TLD_JNULL("z"),
                                   TLD_JAUTO("guess", "0.25"), TLD_JAUTO("word", "hello"),
                                   TLD_JARR("v", TLD_JSON_ARRAY(TLD_JNUM(NULL, 0.5), TLD_JNUM(NULL, 2), TLD_JSTR(NULL, "s"),
                                                    TLD_JOBJ(NULL, TLD_JSON_OBJECT(TLD_JSTR("in", "arr"))),
                                                    TLD_JARR(NULL, TLD_JSON_ARRAY(TLD_JINT(NULL, 1), TLD_JINT(NULL, 2))))),
                                   TLD_JOBJ("o", TLD_JSON_OBJECT(TLD_JSTR("k", "v"), TLD_JOBJ("deeper", TLD_JSON_OBJECT(TLD_JINT("i", 1))))));
        if(o == NULL){
                return TLD_FAIL;
        }
        TEST_RUN(tld_strbuf_alloc(&out, 16));
        TEST_RUN(tld_json_dump(o, out, 0));
        tld_json_obj_free(o); tld_strbuf_free(out);
        return TLD_OK;
ERROR:
        tld_json_obj_free(o); tld_strbuf_free(out);
        return TLD_FAIL;
}

static int sc_json_add(void)            /* one entry at a time, then compact text parsed back */
{
        tld_json_obj *o = NULL, *p = NULL;
        tld_json_arr *a = NULL;
        tld_strbuf *out = NULL;
        TEST_RUN(tld_json_obj_add(&o, TLD_JSTR("model", "m")));
        for(int i = 0; i < 20; i++){
                TEST_RUN(tld_json_arr_add(&a, TLD_JINT(NULL, i)));
        }
        TEST_RUN(tld_json_obj_add(&o, TLD_JARR("v", a)));
        a = NULL;
        TEST_RUN(tld_json_obj_add(&o, TLD_JOBJ("opt", TLD_JSON_OBJECT(TLD_JNUM("t", 0.5)))));
        TEST_RUN(tld_strbuf_alloc(&out, 16));
        TEST_RUN(tld_json_dump(o, out, TLD_JSON_COMPACT));
        TEST_RUN(tld_json_parse_n(TLD_STR(out), (size_t) TLD_STRLEN(out), &p));
        tld_json_obj_free(o); tld_json_obj_free(p); tld_strbuf_free(out);
        return TLD_OK;
ERROR:
        tld_json_obj_free(o); tld_json_obj_free(p); tld_json_arr_free(a); tld_strbuf_free(out);
        return TLD_FAIL;
}

static int sc_template(void)
{
        tld_strbuf *t = NULL;
        tld_hash *m = NULL, *vars = NULL;
        TEST_RUN(tld_strbuf_alloc(&t, 16));
        TEST_RUN(tld_strbuf_append(t, "Dear {{name}},{{IF vip}} thank you for {{years}} years{{IF gold}} (gold){{ELSE}} (silver){{ENDIF}}"
                          "{{ELSE}} welcome{{ENDIF}}. {{a}}{{b}}{{c}}{{d}}{{e}}{{f}}{{g}}{{h}}{{i}}{{j}}{{k}}{{l}} Bye {{name}}."));
        TEST_RUN(tld_hash_add(&m, "name", "Ada"));
        TEST_RUN(tld_hash_add(&m, "vip", "1"));
        TEST_RUN(tld_hash_add(&m, "years", "12"));
        TEST_RUN(tld_template_vars(t, &vars));
        TEST_RUN(tld_template_apply(t, m));
        tld_hash_free(vars); tld_hash_free(m); tld_strbuf_free(t);
        return TLD_OK;
ERROR:
        tld_hash_free(vars); tld_hash_free(m); tld_strbuf_free(t);
        return TLD_FAIL;
}

static int sc_kdtree(void)
{
        tld_kdtree *t = NULL;
        double **x = NULL;
        uint32_t *ids = NULL;
        uint32_t id = 0;
        double q[3] = {0.5, 0.5, 0.5};
        double p[3];
        TEST_RUN(tld_kdtree_alloc(&t, 3));
        t->rebalance_at = 40;                           /* internal: visible with TLD_IMPLEMENTATION */
        for(int i = 0; i < 150; i++){                   /* sorted input: a degenerate tree, so it rebalances */
                p[0] = i; p[1] = i * 0.5; p[2] = -i;
                TEST_RUN(tld_kdtree_insert(t, p, (uint32_t)i));
        }
        TEST_RUN(tld_kdtree_rebalance(t));
        TEST_RUN(tld_kdtree_nn_search(t, q, &id));
        TEST_RUN(tld_kdtree_reset(t));
        TEST_RUN(tld_galloc(&x, 60, 3));
        TEST_RUN(tld_galloc(&ids, 60));
        for(int i = 0; i < 60; i++){ x[i][0] = i % 7; x[i][1] = i % 5; x[i][2] = i; ids[i] = (uint32_t)i; }
        TEST_RUN(tld_kdtree_build(t, x, ids, 60));
        TEST_RUN(tld_kdtree_nn_search(t, q, &id));
        tld_gfree(x); tld_gfree(ids); tld_kdtree_free(t);
        return TLD_OK;
ERROR:
        tld_gfree(x); tld_gfree(ids); tld_kdtree_free(t);
        return TLD_FAIL;
}

static int sc_kdtree_reuse(void)        /* a failed operation, then the tree is used again and freed */
{
        tld_kdtree *t = NULL;
        double p[2];
        uint32_t id = 0;
        int failed = 0;
        TEST_RUN(tld_kdtree_alloc(&t, 2));
        t->rebalance_at = 30;
        for(int i = 0; i < 100; i++){
                p[0] = i; p[1] = i;
                if(tld_kdtree_insert(t, p, (uint32_t)i) != TLD_OK){
                        failed++;                       /* out of memory: carry on with the tree */
                }
        }
        p[0] = 3; p[1] = 3;
        (void)tld_kdtree_nn_search(t, p, &id);
        tld_kdtree_free(t);
        return failed ? TLD_FAIL : TLD_OK;
ERROR:
        tld_kdtree_free(t);
        return TLD_FAIL;
}

static int sc_kdtree_grow(void)         /* growing past the initial 1024 nodes; failures are carried on from */
{
        tld_kdtree *t = NULL;
        double **x = NULL;
        uint32_t *ids = NULL;
        double p[2];
        uint32_t id = 0, id_bf = 0;
        int failed = 0;
        TEST_RUN(tld_kdtree_alloc(&t, 2));
        for(int i = 0; i < 1100; i++){
                p[0] = (i * 37) % 101; p[1] = i % 13;
                if(tld_kdtree_insert(t, p, (uint32_t)i) != TLD_OK) failed++;
        }
        TEST_RUN(tld_galloc(&x, 900, 2));
        TEST_RUN(tld_galloc(&ids, 900));
        for(int i = 0; i < 900; i++){ x[i][0] = i % 30 + 0.5; x[i][1] = i / 30 + 0.25; ids[i] = (uint32_t)(5000 + i); }
        if(tld_kdtree_build(t, x, ids, 900) != TLD_OK) failed++;
        p[0] = 3.3; p[1] = 4.4;
        if(tld_kdtree_nn_search(t, p, &id) == TLD_OK && tld_kdtree_bf_search(t, p, &id_bf) == TLD_OK && id != id_bf){
                /* a wrong answer must not hide behind the expected failure: crash */
                fprintf(stderr, "kdtree_grow: nn %u != bf %u after failures\n", id, id_bf);
                abort();
        }
        tld_gfree(x); tld_gfree(ids); tld_kdtree_free(t);
        return failed ? TLD_FAIL : TLD_OK;
ERROR:
        tld_gfree(x); tld_gfree(ids); tld_kdtree_free(t);
        return TLD_FAIL;
}

static int sc_rng(void)
{
        struct tld_rng *r = NULL, *r2 = NULL;
        struct tld_rng_dist *d = NULL;
        double w[5] = {1, 2, 3, 4, 5};
        TEST_RUN(tld_rng_alloc(&r, 42));
        TEST_RUN(tld_rng_split(&r2, r));
        TEST_RUN(tld_rng_dist_alloc(&d, w, 5));
        (void)tld_rng_dist_sample(d, r);
        tld_rng_dist_free(d); tld_rng_free(r); tld_rng_free(r2);
        return TLD_OK;
ERROR:
        tld_rng_dist_free(d); tld_rng_free(r); tld_rng_free(r2);
        return TLD_FAIL;
}

static int sc_stats(void)
{
        double data[40], cnt[40], y[40], yh[40];
        double **m = NULL, **kde = NULL, **kde2 = NULL;
        double auc, thr;
        for(int i = 0; i < 40; i++){ data[i] = (i * 37) % 11 + i * 0.01; cnt[i] = 1 + i % 3; y[i] = i % 2; yh[i] = (i % 2) * 0.5 + (i % 7) * 0.1; }
        TEST_RUN(tld_kde_pdf(data, 40, 16, &kde));
        TEST_RUN(tld_kde_count_pdf(data, cnt, 40, &kde2));
        TEST_RUN(tld_galloc(&m, 12, 3));
        for(int i = 0; i < 12; i++){ m[i][0] = i; m[i][1] = (i * 5) % 12; m[i][2] = 12 - i; }
        TEST_RUN(tld_quantile_normalise(m, 12, 3));
        TEST_RUN(tld_auc(y, yh, 40, &thr, &auc));
        tld_gfree(m); tld_gfree(kde); tld_gfree(kde2);
        return TLD_OK;
ERROR:
        tld_gfree(m); tld_gfree(kde); tld_gfree(kde2);
        return TLD_FAIL;
}

static int sc_misc(void)
{
        char path[] = "/usr/lib/libexample.dylib";
        char *argv[] = {(char *)"prog", (char *)"-x", (char *)"file name", NULL};
        tld_strbuf *f = NULL, *d = NULL, *cmd = NULL, *full = NULL;
        tld_bitfield *b1 = NULL, *b2 = NULL, *b3 = NULL;
        int32_t dist;
        TEST_RUN(tld_path_filename(path, &f));
        TEST_RUN(tld_path_dirname(path, &d));
        TEST_RUN(tld_cmdline_capture(&cmd, 3, argv));
        TEST_RUN(tld_cmdline_capture(&cmd, 2, argv));    /* reused */
        TEST_RUN(tld_path_filename("/a/other", &f));
        TEST_RUN(tld_path_read(__FILE__, &full));       /* this source file */
        TEST_RUN(tld_bitfield_alloc(&b1, 300));
        TEST_RUN(tld_bitfield_alloc(&b2, 300));
        TEST_RUN(tld_bitfield_alloc(&b3, 300));
        TEST_RUN(tld_bitfield_set(b1, 17));
        TEST_RUN(tld_bitfield_or(b1, b2, b3));
        TEST_RUN(tld_bitfield_hamming(b1, b2, NULL, &dist));
        tld_strbuf_free(f); tld_strbuf_free(d); tld_strbuf_free(cmd); tld_strbuf_free(full);
        tld_bitfield_free(b1); tld_bitfield_free(b2); tld_bitfield_free(b3);
        return TLD_OK;
ERROR:
        tld_strbuf_free(f); tld_strbuf_free(d); tld_strbuf_free(cmd); tld_strbuf_free(full);
        tld_bitfield_free(b1); tld_bitfield_free(b2); tld_bitfield_free(b3);
        return TLD_FAIL;
}

static atomic_int jobs_done;
static atomic_int jobs_failed;          /* a call that failed inside a job */
static void job(tld_thread_pool *p, void *data, int64_t s, int64_t e, int tid)
{
        (void)p; (void)data; (void)s; (void)e; (void)tid;
        atomic_fetch_add(&jobs_done, 1);
}
static void for_in_job(tld_thread_pool *p, void *data, int64_t s, int64_t e, int tid)
{
        (void)data; (void)tid;
        if(tld_thread_pool_for(p, s, e, job, NULL) != TLD_OK) atomic_store(&jobs_failed, 1);
}
static int sc_tpool(void)
{
        tld_thread_pool *p = NULL;
        tld_thread_group *g = NULL;
        int refused = 0;
        atomic_store(&jobs_failed, 0);
        /* the group first: the pool makes a queue item when its queue is longer than ever
           before, which depends on timing, so the allocations that are not queue items
           come before any of them and always have the same index */
        TEST_RUN(tld_thread_pool_alloc(&p, 0, 3));
        TEST_RUN(tld_thread_group_alloc(&g, p));
        for(int i = 0; i < 40; i++){
                if(tld_thread_pool_add(p, job, NULL, i, i + 1) != TLD_OK) refused++;
        }
        (void)tld_thread_pool_wait(p);
        for(int i = 0; i < 40; i++){
                if(tld_thread_group_add(g, job, NULL, i, i + 1) != TLD_OK) refused++;
        }
        if(tld_thread_group_add(g, for_in_job, NULL, 0, 100) != TLD_OK) refused++;
        if(tld_thread_group_wait(g) != TLD_OK) refused++;
        tld_thread_group_free(g);
        g = NULL;
        if(tld_thread_pool_for(p, 0, 1000, job, NULL) != TLD_OK) refused++;
        tld_thread_pool_free(p);
        return refused || atomic_load(&jobs_failed) ? TLD_FAIL : TLD_OK;
ERROR:
        tld_thread_group_free(g);
        tld_thread_pool_free(p);
        return TLD_FAIL;
}

static int sc_bpm(void)                 /* short and long patterns; matches past the first array */
{
        tld_bpm *a = NULL, *b = NULL;
        tld_bpm_hit *hits = NULL;
        tld_bpm_hit h;
        int64_t n = 0;
        int d = 0;
        char text[600], pat[400];
        for(int i = 0; i < 600; i++) text[i] = "abcab"[i % 5];
        for(int i = 0; i < 400; i++) pat[i] = "abcab"[i % 5];
        TEST_RUN(tld_bpm_alloc(&a, "abx", 3, TLD_BPM_NOCASE));
        TEST_RUN(tld_bpm_find(a, text, 600, 1, &hits, &n));
        TEST_FREE(hits);
        TEST_RUN(tld_bpm_best(a, text, 600, &h));
        TEST_RUN(tld_bpm_alloc(&b, pat, 400, 0));
        TEST_RUN(tld_bpm_find(b, text, 600, 3, &hits, &n));
        TEST_FREE(hits);
        TEST_RUN(tld_bpm_best(b, text, 600, &h));
        TEST_RUN(tld_bpm_distance(a, text, 600, &d));
        {                       /* long enough for four stretches at once: their candidate lists */
                static char big[9000];
                for(int i = 0; i < 9000; i++) big[i] = "abcab"[i % 5];
                TEST_RUN(tld_bpm_find(a, big, 9000, 1, &hits, &n));
                TEST_FREE(hits);
                TEST_RUN(tld_bpm_best(a, big, 9000, &h));
        }
        TEST_RUN(tld_bpm_distance(b, text, 600, &d));
        tld_bpm_free(a); tld_bpm_free(b);
        return TLD_OK;
ERROR:
        TEST_FREE(hits);
        tld_bpm_free(a); tld_bpm_free(b);
        return TLD_FAIL;
}

static int sc_doc(void)                 /* tld_doc.h: search, near matches, budget */
{
        tld_doc_answer *a = NULL;
        tld_doc_opts o = {.max_bytes = 1200, .top_n = 4};
        TEST_RUN(tld_doc_ask("parse a json string, allocatoin", &o, &a));
        TEST_ASSERT(a->n_hits > 0 && a->text != NULL, "no answer");
        tld_doc_answer_free(a);
        return TLD_OK;
ERROR:
        tld_doc_answer_free(a);
        return TLD_FAIL;
}

static int sc_doc_manual(void)          /* tld_doc.h: the manual of tld.h, its buffer growing */
{
        char *m = tld_doc_manual("tld.h");
        TEST_ASSERT(m != NULL, "no manual");
        free(m);
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

static const struct oom_scenario scenarios[] = {
        {"str", sc_str, "string buffer append, prepend, copy", NULL, 0},
        {"hash", sc_hash, "hash add (growing values), replace, rename, delete, iterate", NULL, 0},
        {"hash_auto", sc_hash_auto, "tld_hash_add creating the map", NULL, 0},
        {"json_parse", sc_json_parse, "parse, getters, search, set_val, copy, dump", NULL, 0},
        {"json_toparr", sc_json_toparr, "a top-level array parsed and dumped", NULL, 0},
        {"json_build", sc_json_build, "TLD_JSON_OBJECT / TLD_JSON_ARRAY with nested containers", NULL, 0},
        {"json_add", sc_json_add, "tld_json_obj_add / arr_add, compact dump, parse_n", NULL, 0},
        {"template", sc_template, "extract variables and apply nested IF/ELSE", NULL, 0},
        {"kdtree", sc_kdtree, "inserts with rebalancing, reset, build, search", NULL, 0},
        {"kdtree_reuse", sc_kdtree_reuse, "inserts that fail, then the tree is searched and freed", NULL, 0},
        {"kdtree_grow", sc_kdtree_grow, "growing past the initial 1024 nodes; nn agrees with bf", NULL, 0},
        {"bpm", sc_bpm, "approximate search: short and long patterns, growing the match array, best, distance", NULL, 0},
        {"rng", sc_rng, "generators and a sampling distribution", NULL, 0},
        {"stats", sc_stats, "kde, quantile normalisation, auc", NULL, 0},
        {"misc", sc_misc, "file names, command line, reading a file, bitfields", NULL, 0},
        {"tpool", sc_tpool, "thread pool: 40 jobs, a group of 40 jobs and one running a parallel for, a parallel for", NULL, 0},
        {"doc", sc_doc, "tld_doc_ask: a typo searched again, entries cut by the byte budget", NULL, 31},
        {"doc_manual", sc_doc_manual, "tld_doc_manual: the manual of tld.h as a string", NULL, 0},
};

int main(int argc, char *argv[])
{
        return oom_main(argc, argv, scenarios, (int) (sizeof scenarios / sizeof scenarios[0]),
                        "tld.h and tld_doc.h");
}
