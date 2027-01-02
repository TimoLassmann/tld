/* What tld_cloud.h reads from a provider. The first byte of the input chooses, the rest is
 *   0  the body of a streamed reply, through lines, events and the provider's translator. Read whole or cut
 *      anywhere (the second byte) it gives the same reply or the same failure, and the pieces
 *      handed to on_text make up the text of the reply;
 *   1  a whole native reply. What is made of it goes back into a request unchanged;
 *   2  a neutral request, as another backend's conversation could have it;
 *   3  the body of an error;
 *   4  a batch file, and the lines of a batch's results. What can be opened can be opened again and is the
 *      same, and every request in it has an answer, a failure or a reason why it has neither.
 * A failure always has a status and a message, and nothing is sent anywhere. */
#define TLD_IMPLEMENTATION
#define TLD_CLOUD_IMPLEMENTATION
#include "tld_cloud.h"
#include <unistd.h>

int LLVMFuzzerInitialize(int *argc, char ***argv) {
        (void)argc; (void)argv;
        setenv("TLD_VERBOSE", "0", 1);
        return 0;
}
static const ai__provider *const P = &ai__anthropic;
static const ai__ask_info Q = {.model = "m"};
static char *dump(tld_json_obj *o) {
        tld_strbuf *b = NULL;
        if (tld_strbuf_alloc(&b, 256) != TLD_OK || tld_json_dump(o, b, TLD_JSON_COMPACT) != TLD_OK) abort();
        char *s = strdup(TLD_STR(b));
        tld_strbuf_free(b);
        if (!s) abort();
        return s;
}
static char *dump_arr(tld_json_arr *a) { /* in an object, for the same function */
        tld_json_obj *o = NULL; tld_json_arr *c = NULL;
        if (tld_json_arr_copy(&c, a) != TLD_OK || ai__cj_put(&o, TLD_JARR("a", c))) abort();
        char *s = dump(o);
        tld_json_obj_free(o);
        return s;
}
static void sane(int rc, const ai__answer *a, const ai__err *e) {
        const ai__used *u = &a->usage;
        if ((rc == TLD_OK) != (a->message != NULL) || (rc != TLD_OK && (e->status <= 0 || !e->msg[0]))) abort();
        if (u->input < 0 || u->output < 0 || u->cache_read < 0 || u->cache_write < 0 || u->cache_write_long < 0) abort();
        ai_f c = ai__price(P->prices, P->nprices, "anthropic/claude-haiku-5-5", u);
        if (!c.set || !isfinite(c.v) || c.v < 0) abort();
        char *s = ai__cloud_reply(a, c, e);      /* is JSON that tld.h can read */
        tld_json_obj *o = NULL;
        if (!s || ai__cj_parse(s, strlen(s), &o) != 0) abort();
        tld_json_obj_free(o);
        free(s);
}
/* The reply goes back as part of a conversation: its blocks are the ones that came. */
static void back(const ai__answer *a) {
        tld_json_arr *data = ai__cj_arr(ai__cj_obj(a->message, "carry"), "data"), *calls = ai__cj_arr(a->message, "tool_calls");
        tld_json_obj *in = NULL, *out = NULL, *m = NULL; tld_json_arr *l = NULL;
        ai__err e = {0};
        if (!data || data->n == 0) return;
        if (ai__cj_put(&m, TLD_JSTR("role", "user")) || ai__cj_put(&m, TLD_JSTR("content", "x")) || ai__cj_push(&l, TLD_JOBJ(NULL, m))) abort();
        m = NULL;
        if (tld_json_obj_copy(&m, a->message) != TLD_OK || ai__cj_push(&l, TLD_JOBJ(NULL, m))) abort();
        for (int i = 0; calls && i < calls->n; i++) {
                m = NULL;
                if (ai__cj_put(&m, TLD_JSTR("role", "tool")) || ai__cj_put(&m, TLD_JSTR("content", "r")) || ai__cj_push(&l, TLD_JOBJ(NULL, m))) abort();
        }
        if (ai__cj_put(&in, TLD_JARR("messages", l))) abort();
        if (P->request(in, &Q, 1, &out, &e) == TLD_OK) {
                char *x = dump_arr(data), *y = dump_arr(ai__cj_arr(ai__cj_isobj(ai__cj_arr(out, "messages")->v[1]), "content"));
                if (strcmp(x, y)) abort();
                free(x); free(y);
        } else if (e.status != AI_EARG) abort();         /* a call without an id, say */
        tld_json_obj_free(in);
        tld_json_obj_free(out);
}

struct got { tld_strbuf *text; char *reply; ai__err e; int end, nomem; };
static int emit(void *arg, const char *piece) {
        struct got *g = arg;
        if (!piece || !*piece || tld_strbuf_append(g->text, piece) != TLD_OK) abort();
        return 0;
}
static struct got stream(const uint8_t *d, size_t n, size_t cut) {
        struct got g = {0};
        static const ai__cloud c = {.p = &ai__anthropic, .base = ""};
        if (tld_strbuf_alloc(&g.text, 64) != TLD_OK) abort();
        ai__cloud_stream st = {.c = &c, .emit = emit, .emit_arg = &g};
        ai__sse sse = {.fn = ai__cloud_event, .arg = &st};
        ai__http_req q = {.line = ai__sse_line, .arg = &sse};
        ai__http_res r = {0};
        ai__http_io io = {.q = &q, .r = &r};
        for (size_t at = 0, k; at < n && !io.end; at += k) {
                k = cut && cut < n - at ? cut : n - at;
                ai__http_feed(&io, (const char *)d + at, k);
        }
        g.end = io.end;
        if (io.end == 1) {
                ai__answer a = {0};
                int rc = P->reply(st.native, &Q, &a, &g.e);
                sane(rc, &a, &g.e);
                if (a.message) {
                        if (strcmp(ai__cj_str(a.message, "content"), TLD_STR(g.text))) abort();
                        g.reply = dump(a.message);
                        back(&a);
                }
                tld_json_obj_free(a.message);
        } else {
                g.e = st.e;
                if (io.end == -1 && st.e.status <= 0) abort();
        }
        tld_strbuf_free(io.part);
        ai__sse_free(&sse);
        tld_json_obj_free(st.native);
        return g;
}
static int line_seen(void *arg, const char *id, int kind, const tld_json_obj *native) {
        if (!id || kind < 0 || kind > 3 || !native) abort();
        ++*(int *)arg;
        return 0;
}
static void batch_lines(const char *s, size_t n) {
        int seen = 0;
        ai__an_lines l = {.fn = line_seen, .arg = &seen};
        for (const char *end = s + n, *nl; s < end; s = nl + 1) {
                if (!(nl = memchr(s, '\n', (size_t)(end - s)))) break;
                if (ai__an_batch_line(&l, s, (size_t)(nl - s))) abort();
        }
}
static void batch_file(const char *s, size_t n) {
        static char path[64];
        static const char head[] = "{\"t\":\"open\",\"v\":1}\n";
        ai_batch_counts c[2];
        if (!path[0]) snprintf(path, sizeof path, "/tmp/fuzz-cloud-%d.batch", (int)getpid());
        FILE *f = fopen(path, "wb");
        if (!f || fputs(head, f) < 0 || fwrite(s, 1, n, f) != n || fclose(f)) abort();
        for (int k = 0; k < 2; k++) {
                ai_batch *b = ai_batch_open(path);
                if (!b) {
                        if (k || ai_status() != AI_EPARSE || !*ai_error()) abort();
                        break;
                }
                c[k] = ai__batch_count(b);
                if (c[k].queued + c[k].sent + c[k].unknown + c[k].done + c[k].failed != c[k].total || (c[k].cost.set && !(c[k].cost.v >= 0))) abort();
                for (int i = 0; i < c[k].total; i++)
                        if (!ai_batch_get(b, i) == !ai_status()) abort();
                ai_batch_close(b);
                if (k && (c[0].total != c[1].total || c[0].queued != c[1].queued || c[0].done != c[1].done || c[0].unknown != c[1].unknown)) abort();
        }
        unlink(path);
}
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n) {
        if (n < 2) return 0;
        int mode = d[0] & 4 ? 4 : d[0] & 3;
        size_t cut = d[1] ? d[1] : 1;
        d += 2; n -= 2;
        if (mode == 0) {
                struct got a = stream(d, n, 0), b = stream(d, n, cut);
                if (a.end != b.end || a.e.status != b.e.status || strcmp(a.e.msg, b.e.msg) || strcmp(TLD_STR(a.text), TLD_STR(b.text)) ||
                    !a.reply != !b.reply || (a.reply && strcmp(a.reply, b.reply))) abort();
                tld_strbuf_free(a.text); tld_strbuf_free(b.text);
                free(a.reply); free(b.reply);
                return 0;
        }
        char *s = malloc(n + 1);
        if (!s) return 0;
        memcpy(s, d, n); s[n] = 0;
        ai__err e = {0};
        tld_json_obj *o = NULL, *out = NULL;
        if (mode == 4) {
                batch_lines(s, n);
                batch_file(s, n);
        } else if (mode == 3) {
                static const int st[] = {0, 400, 401, 402, 403, 404, 413, 429, 500, 529};
                P->error(st[cut % 10], s, &e);
                if (e.status <= 0 || !e.msg[0]) abort();
        } else if (ai__cj_parse(s, n, &o) == 0) {
                if (mode == 1) {
                        ai__answer a = {0};
                        int rc = P->reply(o, &Q, &a, &e);
                        sane(rc, &a, &e);
                        if (a.message) back(&a);
                        tld_json_obj_free(a.message);
                } else {
                        int rc = P->request(o, &Q, 1, &out, &e);
                        if ((rc == TLD_OK) != (out != NULL) || (rc != TLD_OK && e.status != AI_EARG)) abort();
                        if (out && !ai__cj_arr(out, "messages")) abort();
                        tld_json_obj_free(out);
                }
                tld_json_obj_free(o);
        }
        free(s);
        return 0;
}
