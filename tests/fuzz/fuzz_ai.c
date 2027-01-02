/* Reply decoding of the ai module: chunked bodies, JSON replies, struct unpacking, cache lines. */
#define TLD_IMPLEMENTATION
#include "tld.h"
#define E(X) X(str, name, "") X(ints, ids, "", 0, 3)
AI_STRUCT(el, E)
#define F(X) X(str, name, "", 0, 0, 40) X(num, score, "") X(int, count, "") X(bool, ok, "") \
             X(strs, tags, "", 1, 0, 8) X(nums, xs, "") X(bools, flags, "", 0, 2) X(list(el), els, "", 1, 4)
AI_STRUCT(fz, F)
#define OE(X) X(opt(str), name, "") X(opt(ints), ids, "", 0, 3)
AI_STRUCT(oel, OE)
/* the members of fz, all optional */
#define O(X) X(opt(str), name, "", 0, 0, 40) X(opt(num), score, "") X(opt(int), count, "") X(opt(bool), ok, "") \
             X(opt(strs), tags, "", 1, 0, 8) X(opt(nums), xs, "") X(opt(bools), flags, "", 0, 2)                \
             X(opt(list(oel)), els, "", 1, 4)
AI_STRUCT(oz, O)
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n) {
        if (n < 1 || n > 1 << 16) return 0;
        uint8_t mode = d[0] % 4; d++; n--;
        char *s = malloc(n + 1); memcpy(s, d, n); s[n] = 0;
        ai__begin();
        if (mode == 0) {
                tld_strbuf *o = NULL; tld_strbuf_alloc(&o, 16);
                size_t at = 0; ai__dechunk(s, n, &at, o); tld_strbuf_free(o);
        } else if (mode == 1) {
                tld_json_obj *j = NULL;
                if (ai__parse(s, &j) == 0) {
                        ai__str(j, "message.content"); ai__num(j, "prompt_eval_count", 0); ai__long(j, "eval_count");
                        /* what a backend may say of its use, and its error */
                        ai_info used = {0}; ai__usage("/api/chat", j, &used); ai__backend_error("fz", 500, j, s);
                        ai__begin();
                        /* the tool calls of an untrusted reply */
                        static ai_chat *chat;
                        if (!chat) { chat = ai_chat_new(NULL); ai_chat_tool(chat, "fz", "", fz); }
                        ai__tcall *k = NULL; int nk = 0; tld_json_obj *m = NULL;
                        if (chat && tld_json_get_obj(j, "message", &m) == TLD_OK && ai__chat_take(chat, m, &k, &nk) == 0)
                                ai__tcalls_free(k, nk);
                        tld_json_obj_free(j);
                }
        } else if (mode == 2) {
                /* both unpacking paths on the same reply: into a struct (ai_fill) and into
                   a JSON object (ai_fill_dyn); the struct's strings and lists are in the
                   bag and freed either way. A struct that was filled is read to its end. */
                struct fz x; const ai_type *t = fz__type();
                tld_json_obj *jo = NULL;
                ai__bag bag = {0};
                if (ai__unpack(&x, NULL, t, s, &bag) == 0) {
                        size_t sum = strlen(x.name);
                        for (int i = 0; i < x.tags.n; i++) sum += strlen(x.tags.v[i]);
                        for (int i = 0; i < x.xs.n; i++) sum += x.xs.v[i] > 0;
                        for (int i = 0; i < x.flags.n; i++) sum += (size_t)x.flags.v[i];
                        for (int i = 0; i < x.els.n; i++) {
                                sum += strlen(x.els.v[i].name);
                                for (int k = 0; k < x.els.v[i].ids.n; k++) sum += x.els.v[i].ids.v[k] > 0;
                        }
                        (void)sum;
                }
                ai__bag_free(&bag);
                if (ai__unpack(NULL, &jo, t, s, NULL) == 0) tld_json_obj_free(jo);
                /* the same reply with every member optional: what is not set is zero, and
                   the JSON form fits exactly when the struct does, and fits again */
                struct oz o; t = oz__type(); jo = NULL;
                int fits = ai__unpack(&o, NULL, t, s, &bag) == 0;
                if (fits) {
                        size_t sum = o.name.set ? strlen(o.name.v) : 0;
                        if (!o.name.set && o.name.v) abort();
                        if (!o.tags.set && (o.tags.v.n || o.tags.v.v)) abort();
                        if (!o.els.set && (o.els.v.n || o.els.v.v)) abort();
                        for (int i = 0; i < o.tags.v.n; i++) sum += strlen(o.tags.v.v[i]);
                        for (int i = 0; i < o.xs.v.n; i++) sum += o.xs.v.v[i] > 0;
                        for (int i = 0; i < o.flags.v.n; i++) sum += (size_t)o.flags.v.v[i];
                        for (int i = 0; i < o.els.v.n; i++) {
                                const struct oel *e = &o.els.v.v[i];
                                if (e->name.set) sum += strlen(e->name.v);
                                for (int k = 0; k < e->ids.v.n; k++) sum += e->ids.v.v[k] > 0;
                        }
                        (void)sum;
                }
                ai__bag_free(&bag);
                if ((ai__unpack(NULL, &jo, t, s, NULL) == 0) != fits) abort();
                if (fits) {
                        tld_strbuf *b = NULL; tld_json_obj *again = NULL;
                        if (ai__dump(jo, &b, 0) || ai__unpack(NULL, &again, t, TLD_STR(b), NULL)) abort();
                        tld_strbuf_free(b); tld_json_obj_free(again);
                }
                tld_json_obj_free(jo);
        } else {
                if (!ai__cache) tld_hash_alloc(&ai__cache, 64);
                tld_strbuf *l = NULL; tld_strbuf_alloc(&l, (int)n + 1); tld_strbuf_append(l, s);
                int sk = 0; ai__cache_line(l, &sk); tld_strbuf_free(l);
        }
        free(s);
        return 0;
}
