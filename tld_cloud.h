/* tld_cloud.h - paid cloud models for the ai module of tld.h: a program names a Claude model
 * where it names a local one, and uses both side by side. It makes the HTTPS requests, finds
 * the key, keeps prompts in the provider's cache and says what each call cost. Single header;
 * needs tld.h and libcurl. Programs that do not include it need neither libcurl nor a key.
 *
 *   if (ai_cloud_use("anthropic", NULL) != TLD_OK) return 1;
 *   const char *draft = ai_text("Summarise: %s", "The app crashes on start.");       // local
 *   if (!draft) return 1;
 *   const char *better = ai_text_with(AI_OPTS(.model = "anthropic/claude-opus-5-6"),
 *                                     "Improve this summary: %s", draft);            // Claude
 *   if (!better) return 1;
 *   printf("%s\n", better);
 *   if (ai_last()->cost.set) printf("$%.4f\n", ai_last()->cost.v);
 *
 * Manual: docs/tld_cloud.md, generated from tld_cloud.h by tools/tlddoc.c. The calls
 * themselves (ai_text_with, ai_fill_with, ai_chat_new, ...) are those of tld.h.
 *
 * USAGE
 *   In exactly one .c file, before any other #include:
 *
 *       #define TLD_IMPLEMENTATION      // unless another file already compiles tld.h
 *       #define TLD_CLOUD_IMPLEMENTATION
 *       #include "tld_cloud.h"          // includes "tld.h"
 *
 *   and plain #include "tld_cloud.h" in a file that calls the functions below. Build:
 *   cc -std=c11 prog.c -lcurl -lpthread -lm. libcurl 7.68 or later; only the file with the
 *   implementation includes its header.
 *
 *   ai_cloud_use("anthropic", NULL) once, then name models "anthropic/claude-opus-5-6", in
 *   .model or in a model setting such as TLD_AI_LLM. All other models stay with the local
 *   server, which the Claude models do not need. A prompt leaves the machine only when such a
 *   model is named.
 *
 * WHAT WORKS
 *   Text, images, structs (ai_fill: the schema is enforced by the provider), conversations
 *   with tools, streaming (.on_text), thinking, the cache TLD_AI_DB, ai_parallel. Embeddings
 *   and decisions (ai_embed, ai_yesno, ai_choose, ai_rate) have no Claude counterpart: naming
 *   a Claude model for one is AI_EARG.
 *
 *   Options for Claude models:
 *
 *     .num_predict    the most tokens of a reply, thinking included; default 16000. A reply that
 *                     reaches it is AI_ELENGTH, and is paid for
 *     .think          the effort: "low", "medium", "high", "xhigh" or "max", where the model has
 *                     it; "true": think at the model's default effort; "false": do not, which
 *                     recent models refuse. ai_last()->thinking is then a summary
 *     .stop           stop sequences
 *     .prompt_cache   see COSTS
 *
 *   .temperature, .top_p, .top_k and the other sampling options do not exist for Claude, nor
 *   do .seed, .num_ctx and .keep_alive: a call that sets one is AI_EARG. That holds for
 *   .temperature in ai_defaults(.opts) too, so a program that mixes models sets it on the
 *   calls to local models instead. What a single model lacks is known only to the provider,
 *   whose refusal is AI_EARG too, with its message.
 *
 *   In a conversation, what the model thought goes back to it with the later turns, as the
 *   provider asks. Recent models tie it to what came before: adding a tool, or changing the
 *   system prompt through ai_defaults, after a reply with thinking can be refused (AI_EARG).
 *   A new conversation made of the same messages (ai_chat_msg, ai_chat_assistant) gets out of
 *   that.
 *
 * KEYS
 *   The key comes from the environment variable ANTHROPIC_API_KEY. When that is not set or
 *   empty, TLD_AI_KEY_CMD is a command that prints it, run with /bin/sh. On macOS, from the
 *   keychain:
 *
 *     security add-generic-password -s anthropic -a "$USER" -w     (asks for the key, once)
 *     export TLD_AI_KEY_CMD='security find-generic-password -s anthropic -w'
 *
 *   The command finds the provider's name in TLD_AI_KEY_FOR, so one command can serve
 *   several. It has 60 s. No key, or one that the provider refuses, is AI_EAUTH. There is no
 *   function that takes a key, so that none ends up in source code.
 *
 *   The key is read at the first request and kept in memory until the end, a refusal, or
 *   ai_cloud_forget_keys(). It is sent to the provider's own host only, over HTTPS with the
 *   certificate checked; redirects are not followed. It is in no message, no log, no cache
 *   file and no argument of a process. The library overwrites its own copies after use.
 *
 *   What that does not cover: other processes of the same user can read an environment
 *   variable, and child processes inherit it; libcurl and the TLS library have copies of
 *   their own that are not overwritten; a core dump or the swap space can hold any of them. A
 *   key written into TLD_AI_KEY_CMD itself is visible to every user in the list of processes:
 *   the command should fetch it.
 *
 * COSTS
 *   ai_last()->cost is the cost of the last request in US dollars and ai_total() has the sum,
 *   also of the attempts that failed or did not fit. They are estimates, the tokens the
 *   provider counted times a built-in table of list prices of 2027-01-02, without taxes,
 *   discounts or credits: what counts is the provider's bill. ai_price_set changes or adds
 *   prices. The cost of a model that is not in the table is not set, never 0. A replay from
 *   TLD_AI_DB costs 0.
 *
 *   A prompt that the provider keeps costs a tenth or less when it is read again, and a
 *   quarter more when it is stored (twice as much for an hour). Conversations do that by
 *   default, since every turn repeats the ones before. For text and struct calls that share a
 *   long system prompt ask for it with .prompt_cache = "5m" or "1h". The provider keeps only
 *   prompts over a length that depends on the model and says nothing about a shorter one:
 *   ai_last()->cache_read_tokens and .cache_write_tokens show what happened.
 *
 * RETRIES
 *   A request that certainly was not processed is made again, at most twice: no connection,
 *   or the statuses 429, 500, 502, 503 and 529, after the wait the provider asks for, if
 *   TLD_AI_TIMEOUT leaves room for it. Anything that may have been processed is not: a
 *   timeout, a connection that broke, a stream that stopped. It may be paid for, and its
 *   tokens are not always known. An idle connection that the provider closed meanwhile is the
 *   one exception: libcurl opens another and sends the request there.
 *
 *   TLD_AI_TIMEOUT (default 300 s) bounds a call with its retries. Long answers of a model
 *   that thinks can need more.
 *
 * ERRORS
 *   Those of the ai calls: ai_status() and ai_error(). From a cloud model:
 *
 *     AI_EARG       an option or a request that the provider does not take
 *     AI_ENOMODEL   the provider does not know the model
 *     AI_ENOSERVER  no connection
 *     AI_EAUTH      no key, a key refused, no permission, a billing problem
 *     AI_ELIMIT     a rate or spending limit, or the provider is overloaded
 *     AI_EREFUSED   the model declined
 *     AI_ELENGTH    the reply was cut off
 *     AI_EHTTP      timeout, broken connection, any other HTTP error
 *
 * LIMITATIONS
 *   Whole numbers above 2^53 in the arguments of a tool call lose digits (see tld.h), also
 *   when the call goes back to the model in the next turn. A reply that contains the
 *   character U+0000 is AI_EHTTP.
 *
 * LICENCE: MIT, see the end of tld_cloud.h.
 */

/* The file with the implementation needs POSIX.1-2008 and the BSD/XSI extras, as tld.h does. */
#if defined(TLD_CLOUD_IMPLEMENTATION) && !defined(TLD__FEATURES)
#define TLD__FEATURES
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE
#endif
#endif

#ifndef TLD_CLOUD_H
#define TLD_CLOUD_H

#include "tld.h"

/* Version of tld_cloud.h. */
#define TLD_CLOUD_VERSION "0.1.0"

/* ---- providers ---------------------------------------------------------------------- */

/* Settings for ai_cloud_use; NULL or {0} for the real provider. */
typedef struct {
    const char *base_url;   /* for tests: a server on this machine in place of the provider, as
                               "http://127.0.0.1:8080". The host is 127.x.y.z or [::1], not a
                               name; the key that is found is sent there */
} ai_cloud_config;

/* Let a program use the models "NAME/..." of a provider: "anthropic". It reads no key and sends
 * nothing yet. TLD_OK, or TLD_FAIL with AI_EARG for a name that is not known or a base_url that is not
 * on this machine. Calling it again replaces the settings; requests under way keep theirs. */
TLD_API int ai_cloud_use(const char *name, const ai_cloud_config *c);

/* Overwrite and forget the keys held in memory. The next request reads them again. */
TLD_API void ai_cloud_forget_keys(void);

/* ---- prices ------------------------------------------------------------------------- */

/* One row of the price table: US dollars per million tokens. A model can have several rows,
 * with different .above: a row holds for prompts of more than .above tokens, the parts from
 * the provider's cache included, and the one with the largest .above that applies counts. */
typedef struct {
    const char *model;      /* "anthropic/claude-opus-5-6"; holds for a name with a date, as in
                               "...-20261021", too, unless that has rows of its own */
    long   above;
    double input, output;
    double cache_read;      /* prompt tokens read from the provider's cache */
    double cache_write, cache_write_long;     /* written to it, for 5 minutes and for an hour */
    double batch;           /* factor for requests in a batch, 0.5; 0: there is no such price */
} ai_price;

/* Use these n rows for the models they name, in place of all rows those models had, built in
 * or set before. The rows are copied. TLD_OK, or TLD_FAIL with AI_EARG (no rows, an empty name, a
 * price that is negative or not a number) or AI_ENOMEM, and then nothing changes.
 *
 *   ai_price mine = {.model = "anthropic/claude-opus-5-6", .input = 3.2, .output = 16,
 *                    .cache_read = 0.16, .cache_write = 4, .cache_write_long = 6.4, .batch = 0.5};
 *   if (ai_price_set(&mine, 1) != TLD_OK) return 1;
 */
TLD_API int ai_price_set(const ai_price *rows, int n);

#endif /* TLD_CLOUD_H */

/* ==================================================================================== */
/* implementation                                                                       */
/* ==================================================================================== */
#ifdef TLD_CLOUD_IMPLEMENTATION
#ifndef TLD__CLOUD_IMPLEMENTED
#define TLD__CLOUD_IMPLEMENTED

/* The layers, each with what it may know:
 *
 *   helpers    JSON trees, errors, the clock
 *   http       one HTTP request over libcurl, and server-sent events; no provider, no JSON
 *   keys       where a key comes from and how long it stays
 *   prices     tokens times a table
 *   providers  the description of a provider (ai__provider) and the one way to talk to it
 *   anthropic  the Messages API: the only layer that knows its fields, headers and models
 *   requests   the ai_send_fn that every provider shares
 *
 * Another provider is one more ai__provider with its translators, and a line in
 * ai__providers. A test greps the other layers for the names of this one. The design is in
 * docs/design/cloud.md. */

#include <ctype.h>
#include <curl/curl.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

/* ---- cloud: helpers ---- */

typedef struct {
    int status;              /* an AI_ code */
    int retry;               /* -1: making the request again cannot help or could be paid twice */
    char msg[400];
} ai__err;

/* Describe a failure in *e. Returns TLD_FAIL. */
static int ai__err_set(ai__err *e, int status, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static int ai__err_set(ai__err *e, int status, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(e->msg, sizeof e->msg, fmt, ap);
    va_end(ap);
    e->status = status;
    return TLD_FAIL;
}
static int ai__err_mem(ai__err *e) { return ai__err_set(e, AI_ENOMEM, "out of memory"); }

static double ai__cloud_now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static void ai__cloud_sleep(double s) {
    struct timespec t = {.tv_sec = (time_t)s, .tv_nsec = (long)((s - (double)(time_t)s) * 1e9)};
    while (nanosleep(&t, &t) && errno == EINTR) continue;
}

/* The members of a JSON object, by name and not by path: a name may hold a dot. */
static tld_json_val *ai__cj_find(const tld_json_obj *o, const char *key) {
    for (int i = 0; o && i < o->n; i++)
        if (!strcmp(TLD_STR(o->key[i]), key)) return o->v[i];
    return NULL;
}
static const char *ai__cj_text(const tld_json_val *v) {
    return v && v->type == TLD_JSON_STR && v->value.str ? TLD_STR(v->value.str) : NULL;
}
static const char *ai__cj_str(const tld_json_obj *o, const char *key) { return ai__cj_text(ai__cj_find(o, key)); }
static tld_json_obj *ai__cj_isobj(const tld_json_val *v) {
    return v && v->type == TLD_JSON_OBJ ? v->value.obj : NULL;
}
static tld_json_obj *ai__cj_obj(const tld_json_obj *o, const char *key) { return ai__cj_isobj(ai__cj_find(o, key)); }
static tld_json_arr *ai__cj_arr(const tld_json_obj *o, const char *key) {
    tld_json_val *v = ai__cj_find(o, key);
    return v && v->type == TLD_JSON_ARR ? v->value.arr : NULL;
}
/* A whole number from 0 to 2^31 - 1, or -1 when key has none. */
static long ai__cj_count(const tld_json_obj *o, const char *key) {
    tld_json_val *v = ai__cj_find(o, key);
    return v && v->type == TLD_JSON_INT && v->value.i_num >= 0 ? (long)v->value.i_num : -1;
}

/* Add d, whose objects and arrays pass to *o also on failure. 0 or -1 (no memory). */
static int ai__cj_put(tld_json_obj **o, tld_json_decoration d) { return tld_json_obj_add(o, d) == TLD_OK ? 0 : -1; }
static int ai__cj_push(tld_json_arr **a, tld_json_decoration d) { return tld_json_arr_add(a, d) == TLD_OK ? 0 : -1; }

/* Set key to a copy of v, replacing the value it has. 0 or -1 (no memory). */
static int ai__cj_set(tld_json_obj *o, const char *key, const tld_json_val *v) {
    tld_json_val *at = ai__cj_find(o, key);
    if (!at) {
        if (ai__cj_put(&o, TLD_JNULL(key))) return -1;
        at = o->v[o->n - 1];
    }
    return tld_json_val_copy(at, (tld_json_val *)v) == TLD_OK ? 0 : -1;
}

/* Take key out of o. */
static void ai__cj_del(tld_json_obj *o, const char *key) {
    tld_json_val *v = ai__cj_find(o, key), none = {.type = TLD_JSON_NULL};
    if (!v) return;
    int i = 0;
    while (o->v[i] != v) i++;
    tld_strbuf *k = o->key[i];
    for (o->n--; i < o->n; i++) { /* its slot becomes the first free one */
        o->key[i] = o->key[i + 1];
        o->v[i] = o->v[i + 1];
    }
    o->key[i] = k;
    o->v[i] = v;
    tld_strbuf_clear(k);
    tld_json_val_copy(v, &none); /* frees what v held; copying null allocates nothing */
}

/* Parse n bytes that should hold a JSON object: 0, 1 when they do not, -1 without memory. */
static int ai__cj_parse(const char *s, size_t n, tld_json_obj **out) {
    size_t i = 0;
    *out = NULL;
    while (i < n && strchr(" \t\r\n", s[i]) && s[i]) i++;
    if (i == n || s[i] != '{') return 1;
    errno = 0;
    if (tld_json_parse_n(s, n, out) == TLD_OK && *out) return 0;
    return errno == ENOMEM ? -1 : 1;
}

/* ---- cloud: http ---- */

/* A text that is overwritten before its memory is freed. */
typedef struct { char *s; size_t n; } ai__secret;

static void ai__wipe(void *p, size_t n) {
    volatile unsigned char *v = p; /* volatile: the writes are not optimised away */
    while (n--) *v++ = 0;
}
static void ai__secret_wipe(ai__secret *k) {
    if (k->s) ai__wipe(k->s, k->n);
    free(k->s);
    *k = (ai__secret){0};
}
static int ai__secret_copy(ai__secret *to, const char *s, size_t n) {
    if (!(to->s = malloc(n + 1))) return -1;
    memcpy(to->s, s, n);
    to->s[n] = 0;
    to->n = n;
    return 0;
}

typedef struct {
    const char *method;      /* "GET" or "POST" */
    const char *url;
    const char *body;        /* NULL: none */
    size_t nbody;
    const char *content_type;                    /* NULL: "application/json" */
    const char *const *headers;                  /* "name: value", NULL at the end; or NULL */
    const char *auth_header, *auth_prefix;       /* the header that carries the key */
    const ai__secret *key;                       /* NULL: none is sent */
    const char *retry_header;                    /* a header that says true or false, or NULL */
    double deadline;         /* on ai__cloud_now's clock */
    int once;                /* it makes something that must not exist twice */
    int (*line)(void *arg, const char *s, size_t n); /* gets each line of a 200 reply, without its
                                end: 0 go on, 1 the reply is complete, -1 stop. NULL: into body */
    void *arg;
} ai__http_req;

typedef struct {
    int status;              /* 0: no complete reply, see why */
    int sent;                /* 0: certainly nothing was sent. 1: it may have been processed */
    int hopeless;            /* another attempt would end the same way (a bad certificate) */
    int timeout, nomem;
    double retry_after;      /* seconds, -1 when the reply names none */
    int should_retry;        /* of retry_header: 1, 0, or -1 when there is none */
    tld_strbuf *body;        /* whole; of a 200 only when there was no line */
    char why[256];
} ai__http_res;

#define AI__HTTP_MAX (512 << 20)     /* bytes of a reply or of one of its lines */
#define AI__HTTP_MAX_ERROR (1 << 20) /* bytes kept of a reply that is not a 200 */
#define AI__HTTP_IDLE 16             /* connections kept */

/* Whether url is on this machine for certain: http or https, and a literal loopback address. A
 * name, also "localhost", can be made to mean another host. */
static int ai__loopback(const char *url) {
    const char *p = !strncmp(url, "http://", 7) ? url + 7 : !strncmp(url, "https://", 8) ? url + 8 : "";
    if (!strncmp(p, "[::1]", 5)) {
        p += 5;
    } else {
        if (strncmp(p, "127.", 4)) return 0;
        p += 3;
        for (int i = 0; i < 3; i++) {
            int v = 0, n = 0;
            if (*p++ != '.') return 0;
            for (; isdigit((unsigned char)*p) && n < 3; n++) v = v * 10 + (*p++ - '0');
            if (!n || v > 255) return 0;
        }
    }
    if (*p == ':') {
        int n = 0;
        for (p++; isdigit((unsigned char)*p); p++) n++;
        if (n < 1 || n > 5) return 0;
    }
    return *p == 0 || *p == '/';
}

/* libcurl handles that wait for the next request, each with its connections. A child process
 * leaves those of its parent alone. */
static pthread_mutex_t ai__curl_mu = PTHREAD_MUTEX_INITIALIZER;
static CURL *ai__curl_idle[AI__HTTP_IDLE];
static int ai__curl_nidle;
static pid_t ai__curl_pid;
static int ai__curl_ok;
static pthread_once_t ai__curl_once = PTHREAD_ONCE_INIT;

static void ai__curl_shutdown(void) {
    pthread_mutex_lock(&ai__curl_mu);
    while (ai__curl_nidle > 0 && ai__curl_pid == getpid()) curl_easy_cleanup(ai__curl_idle[--ai__curl_nidle]);
    ai__curl_nidle = 0;
    pthread_mutex_unlock(&ai__curl_mu);
}
static void ai__curl_init(void) {
    ai__curl_ok = curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
    ai__curl_pid = getpid();
    atexit(ai__curl_shutdown);
}
static CURL *ai__curl_get(void) {
    CURL *h = NULL;
    pthread_once(&ai__curl_once, ai__curl_init);
    if (!ai__curl_ok) return NULL;
    pthread_mutex_lock(&ai__curl_mu);
    if (ai__curl_pid != getpid()) {
        ai__curl_nidle = 0;
        ai__curl_pid = getpid();
    }
    if (ai__curl_nidle > 0) h = ai__curl_idle[--ai__curl_nidle];
    pthread_mutex_unlock(&ai__curl_mu);
    return h ? h : curl_easy_init();
}
static void ai__curl_put(CURL *h) {
    curl_easy_reset(h); /* forgets the request and keeps the connections */
    pthread_mutex_lock(&ai__curl_mu);
    if (ai__curl_nidle < AI__HTTP_IDLE && ai__curl_pid == getpid()) {
        ai__curl_idle[ai__curl_nidle++] = h;
        h = NULL;
    }
    pthread_mutex_unlock(&ai__curl_mu);
    if (h) curl_easy_cleanup(h);
}

/* A reply while it arrives. */
typedef struct {
    const ai__http_req *q;
    ai__http_res *r;
    CURL *h;
    tld_strbuf *part;        /* the start of a line whose end has not come */
    int end;                 /* 0 reading, 1 complete (the rest is ignored), -1 stopped by line,
                                -2 no memory, -3 too large */
    double ended;            /* when it was complete */
} ai__http_io;

static int ai__http_append(ai__http_io *io, tld_strbuf **b, const char *s, size_t n) {
    if (!*b && tld_strbuf_alloc(b, 1024) != TLD_OK) return io->end = -2;
    if (n > (size_t)(AI__HTTP_MAX - (*b)->len)) return io->end = -3;
    if (tld_strbuf_append_n(*b, s, n) != TLD_OK) return io->end = -2;
    return 0;
}

static int ai__http_line(ai__http_io *io, const char *s, size_t n) {
    if (n && s[n - 1] == '\r') n--;
    io->end = io->q->line(io->q->arg, s, n);
    if (io->end == 1) io->ended = ai__cloud_now();
    return io->end;
}

/* Hand the lines in the next n bytes of a reply to q->line. */
static void ai__http_feed(ai__http_io *io, const char *s, size_t n) {
    while (n && !io->end) {
        const char *nl = memchr(s, '\n', n);
        size_t k = nl ? (size_t)(nl - s) : n;
        if (!nl || (io->part && io->part->len)) {
            if (ai__http_append(io, &io->part, s, k)) break;
            if (nl) {
                ai__http_line(io, TLD_STR(io->part), (size_t)io->part->len);
                tld_strbuf_clear(io->part);
            }
        } else {
            ai__http_line(io, s, k);
        }
        k += nl != NULL;
        s += k;
        n -= k;
    }
}

static size_t ai__http_write(char *s, size_t size, size_t count, void *arg) {
    ai__http_io *io = arg;
    size_t n = size * count, all = n;
    long status = 0;
    if (io->end == 1) return all;
    if (io->end) return 0;
    curl_easy_getinfo(io->h, CURLINFO_RESPONSE_CODE, &status);
    if (status == 200 && io->q->line) {
        ai__http_feed(io, s, n);
    } else {
        size_t have = io->r->body ? (size_t)io->r->body->len : 0;
        if (status != 200 && have + n > AI__HTTP_MAX_ERROR) n = AI__HTTP_MAX_ERROR - have;
        ai__http_append(io, &io->r->body, s, n);
    }
    return io->end < 0 ? 0 : all;
}

/* The value of the header line s, n bytes, when its name is name: a copy in v. */
static int ai__http_header_is(const char *s, size_t n, const char *name, char *v, size_t nv) {
    size_t i = 0, k = 0;
    for (; name[i]; i++)
        if (i >= n || tolower((unsigned char)s[i]) != tolower((unsigned char)name[i])) return 0;
    if (i >= n || s[i++] != ':') return 0;
    while (i < n && (s[i] == ' ' || s[i] == '\t')) i++;
    while (i < n && s[i] != '\r' && s[i] != '\n' && k + 1 < nv) v[k++] = s[i++];
    while (k && (v[k - 1] == ' ' || v[k - 1] == '\t')) k--;
    v[k] = 0;
    return 1;
}

static size_t ai__http_header(char *s, size_t size, size_t count, void *arg) {
    ai__http_io *io = arg;
    size_t n = size * count;
    char v[64];
    if (n > 5 && !strncmp(s, "HTTP/", 5)) { /* another reply starts: a proxy's came before */
        io->r->retry_after = -1;
        io->r->should_retry = -1;
    } else if (ai__http_header_is(s, n, "retry-after", v, sizeof v)) {
        char *stop;
        double d = strtod(v, &stop);
        if (stop != v && !*stop && isfinite(d) && d >= 0) io->r->retry_after = d; /* not a date */
    } else if (io->q->retry_header && ai__http_header_is(s, n, io->q->retry_header, v, sizeof v)) {
        if (!strcmp(v, "true")) io->r->should_retry = 1;
        if (!strcmp(v, "false")) io->r->should_retry = 0;
    }
    return n;
}

/* Called about once a second: do not wait for a server that keeps the connection open
 * after a complete reply. */
static int ai__http_progress(void *arg, curl_off_t a, curl_off_t b, curl_off_t c, curl_off_t d) {
    const ai__http_io *io = arg;
    (void)a, (void)b, (void)c, (void)d;
    return io->end == 1 && ai__cloud_now() - io->ended > 1;
}

/* Put "[key]" in place of the key wherever it is in s, n bytes. */
static size_t ai__http_redact(char *s, size_t n, const ai__secret *key) {
    static const char mark[] = "[key]";
    size_t nm = sizeof mark - 1, to = 0;
    if (!key || key->n < nm) return n;
    for (size_t i = 0; i < n;) {
        if (n - i >= key->n && !memcmp(s + i, key->s, key->n)) {
            memcpy(s + to, mark, nm);
            to += nm;
            i += key->n;
        } else {
            s[to++] = s[i++];
        }
    }
    s[to] = 0;
    return to;
}

/* The headers of q, or NULL without memory. The last one holds the key. */
static struct curl_slist *ai__http_headers(const ai__http_req *q) {
    struct curl_slist *l = NULL, *m;
    char type[128];
    snprintf(type, sizeof type, "Content-Type: %s", q->content_type ? q->content_type : "application/json");
    if (!(l = curl_slist_append(NULL, type))) return NULL;
    if (!(m = curl_slist_append(l, "Expect:"))) goto fail; /* a large body goes out at once */
    for (const char *const *h = q->headers; h && *h; h++)
        if (!(m = curl_slist_append(l, *h))) goto fail;
    if (q->key) {
        size_t n = strlen(q->auth_header) + strlen(q->auth_prefix) + q->key->n + 3;
        char *s = malloc(n);
        if (!s) goto fail;
        snprintf(s, n, "%s: %s%s", q->auth_header, q->auth_prefix, q->key->s);
        m = curl_slist_append(l, s);
        ai__wipe(s, n);
        free(s);
        if (!m) goto fail;
    }
    return l;
fail:
    curl_slist_free_all(l);
    return NULL;
}
static void ai__http_headers_free(struct curl_slist *l) {
    for (struct curl_slist *p = l; p; p = p->next) ai__wipe(p->data, strlen(p->data));
    curl_slist_free_all(l);
}

/* A TLS library may write to a connection that the other side closed, which raises SIGPIPE
 * and ends the program. Block it in this thread meanwhile, and take one that came. */
static int ai__sigpipe_block(sigset_t *old) {
    sigset_t s, pending;
    sigemptyset(&s);
    sigaddset(&s, SIGPIPE);
    sigpending(&pending);
    pthread_sigmask(SIG_BLOCK, &s, old);
    return sigismember(&pending, SIGPIPE);
}
static void ai__sigpipe_restore(const sigset_t *old, int was_pending) {
    sigset_t s, pending;
    int sig;
    sigpending(&pending);
    if (!was_pending && sigismember(&pending, SIGPIPE)) {
        sigemptyset(&s);
        sigaddset(&s, SIGPIPE);
        sigwait(&s, &sig);
    }
    pthread_sigmask(SIG_SETMASK, old, NULL);
}

/* Make the request q once. *r says what came of it; the caller frees r->body. */
static void ai__http_once(const ai__http_req *q, ai__http_res *r) {
    ai__http_io io = {.q = q, .r = r};
    char err[CURL_ERROR_SIZE] = "";
    int local = ai__loopback(q->url), plain = !strncmp(q->url, "http://", 7);
    double left = q->deadline - ai__cloud_now();
    struct curl_slist *headers = NULL;
    CURLcode rc = CURLE_OK;
    *r = (ai__http_res){.retry_after = -1, .should_retry = -1};
    if (plain && !local) { /* whatever the caller did: no key over an open connection */
        r->hopeless = 1;
        snprintf(r->why, sizeof r->why, "http:// is for this machine only");
        return;
    }
    if (left <= 0) {
        r->timeout = 1;
        return;
    }
    if (left > 1e6) left = 1e6;
    if (!(io.h = ai__curl_get()) || !(headers = ai__http_headers(q))) {
        r->nomem = 1;
        if (io.h) ai__curl_put(io.h);
        return;
    }
#define AI__SET(option, value) (rc = rc ? rc : curl_easy_setopt(io.h, (option), (value)))
    AI__SET(CURLOPT_URL, q->url);
    AI__SET(CURLOPT_NOSIGNAL, 1L);
    AI__SET(CURLOPT_ERRORBUFFER, err);
    AI__SET(CURLOPT_FOLLOWLOCATION, 0L);
#if LIBCURL_VERSION_NUM >= 0x075500
    AI__SET(CURLOPT_PROTOCOLS_STR, plain ? "http" : "https");
#else
    AI__SET(CURLOPT_PROTOCOLS, (long)(plain ? CURLPROTO_HTTP : CURLPROTO_HTTPS));
#endif
    AI__SET(CURLOPT_SSL_VERIFYPEER, 1L);
    AI__SET(CURLOPT_SSL_VERIFYHOST, 2L);
    AI__SET(CURLOPT_SSLVERSION, (long)CURL_SSLVERSION_TLSv1_2);
    AI__SET(CURLOPT_NETRC, (long)CURL_NETRC_IGNORED);
    if (local) AI__SET(CURLOPT_PROXY, "");
    AI__SET(CURLOPT_USERAGENT, "tld-cloud/" TLD_CLOUD_VERSION);
    AI__SET(CURLOPT_HEADEROPT, (long)CURLHEADER_SEPARATE); /* a proxy does not get them */
    AI__SET(CURLOPT_HTTPHEADER, headers);
    if (q->body) {
        AI__SET(CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)q->nbody);
        AI__SET(CURLOPT_POSTFIELDS, q->body);
    } else if (!strcmp(q->method, "POST")) {
        AI__SET(CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)0);
        AI__SET(CURLOPT_POSTFIELDS, "");
    }
    AI__SET(CURLOPT_TIMEOUT_MS, (long)(left * 1000) + 1);
    AI__SET(CURLOPT_CONNECTTIMEOUT_MS, (long)(TLD_MIN(left, 10.0) * 1000) + 1);
    AI__SET(CURLOPT_TCP_KEEPALIVE, 1L); /* a model can think for minutes without a byte */
    if (q->once) AI__SET(CURLOPT_FRESH_CONNECT, 1L); /* libcurl repeats a request by itself when
                                                        a reused connection was dead */
    else AI__SET(CURLOPT_MAXAGE_CONN, 30L);
    AI__SET(CURLOPT_WRITEFUNCTION, ai__http_write);
    AI__SET(CURLOPT_WRITEDATA, &io);
    AI__SET(CURLOPT_HEADERFUNCTION, ai__http_header);
    AI__SET(CURLOPT_HEADERDATA, &io);
    AI__SET(CURLOPT_XFERINFOFUNCTION, ai__http_progress);
    AI__SET(CURLOPT_XFERINFODATA, &io);
    AI__SET(CURLOPT_NOPROGRESS, 0L);
#undef AI__SET
    long status = 0, request = 0;
    double begun = 0;
    if (!rc) {
        sigset_t old;
        int pending = ai__sigpipe_block(&old);
        rc = curl_easy_perform(io.h);
        ai__sigpipe_restore(&old, pending);
        curl_easy_getinfo(io.h, CURLINFO_RESPONSE_CODE, &status);
        curl_easy_getinfo(io.h, CURLINFO_REQUEST_SIZE, &request);
        curl_easy_getinfo(io.h, CURLINFO_PRETRANSFER_TIME, &begun);
        r->sent = request > 0 || begun > 0;
    }
    if (!rc && !io.end && io.part && io.part->len) /* the last line need not have an end */
        ai__http_line(&io, TLD_STR(io.part), (size_t)io.part->len);
    if (io.end == 1 || io.end == -1) r->status = 200;
    else if (io.end == -2 || rc == CURLE_OUT_OF_MEMORY) r->nomem = 1;
    else if (io.end == -3) snprintf(r->why, sizeof r->why, "the reply is larger than %d bytes", AI__HTTP_MAX);
    else if (rc == CURLE_OPERATION_TIMEDOUT) r->timeout = r->sent || ai__cloud_now() >= q->deadline;
    else if (!rc) r->status = (int)status;
    if (!r->status && !r->why[0]) snprintf(r->why, sizeof r->why, "%s", err[0] ? err : curl_easy_strerror(rc));
    r->hopeless = rc == CURLE_PEER_FAILED_VERIFICATION || rc == CURLE_UNSUPPORTED_PROTOCOL ||
                  rc == CURLE_URL_MALFORMAT || rc == CURLE_SSL_CACERT_BADFILE || rc == CURLE_NOT_BUILT_IN;
    ai__http_redact(r->why, strlen(r->why), q->key);
    if (r->body) r->body->len = (int32_t)ai__http_redact(TLD_STR(r->body), (size_t)r->body->len, q->key);
    tld_strbuf_free(io.part);
    ai__http_headers_free(headers);
    ai__curl_put(io.h);
}

/* Server-sent events out of lines: "event:" names the next event, "data:" lines add up to its
 * data, joined by newlines, a line that starts with ':' is a comment and an empty line
 * ends the event. fn gets each event that has data: 0 go on, 1 complete, -1 stop. An event
 * without a name has the name "". */
typedef struct {
    int (*fn)(void *arg, const char *event, const char *data);
    void *arg;
    char event[64];          /* a longer name is cut, and then nobody's */
    tld_strbuf *data;
    int has_data, started, nomem;
} ai__sse;

static void ai__sse_free(ai__sse *p) {
    tld_strbuf_free(p->data);
    p->data = NULL;
}

/* A line function for ai__http_req; arg is the ai__sse. */
static int ai__sse_line(void *arg, const char *s, size_t n) {
    ai__sse *p = arg;
    if (!p->started && n >= 3 && !memcmp(s, "\xef\xbb\xbf", 3)) s += 3, n -= 3; /* byte order mark */
    p->started = 1;
    if (!n) {
        int rc = p->has_data ? p->fn(p->arg, p->event, TLD_STR(p->data)) : 0;
        p->event[0] = 0;
        p->has_data = 0;
        if (p->data) tld_strbuf_clear(p->data);
        return rc;
    }
    const char *colon = memchr(s, ':', n);
    size_t name = colon ? (size_t)(colon - s) : n, at = colon ? name + 1 : n;
    if (at < n && s[at] == ' ') at++;
    if (name == 5 && !memcmp(s, "event", 5)) {
        size_t k = TLD_MIN(n - at, sizeof p->event - 1);
        memcpy(p->event, s + at, k);
        p->event[k] = 0;
    } else if (name == 4 && !memcmp(s, "data", 4)) {
        if ((!p->data && tld_strbuf_alloc(&p->data, 1024) != TLD_OK) ||
            (p->has_data && tld_strbuf_append_char(p->data, '\n') != TLD_OK) ||
            tld_strbuf_append_n(p->data, s + at, n - at) != TLD_OK) {
            p->nomem = 1;
            return -1;
        }
        p->has_data = 1;
    }
    return 0;
}

/* ---- cloud: keys ---- */

#define AI__KEY_CMD "TLD_AI_KEY_CMD"
#define AI__KEY_MAX 4096     /* bytes of a key */
#define AI__KEY_WAIT 60.0    /* seconds for the command, which may ask a person */
#define AI__KEYS 8           /* providers with a key at the same time */

static pthread_mutex_t ai__key_mu = PTHREAD_MUTEX_INITIALIZER;
static struct {
    const char *name;        /* the provider's; static */
    ai__secret key;
    unsigned failed;         /* ai__key_reads after the last failure */
    char why[200];           /* the last failure, "" after a success */
} ai__keys[AI__KEYS];
static atomic_uint ai__key_reads;    /* attempts to read a key that are over */
static pthread_once_t ai__key_once = PTHREAD_ONCE_INIT;
static void ai__key_init(void) { atexit(ai_cloud_forget_keys); }

void ai_cloud_forget_keys(void) {
    pthread_mutex_lock(&ai__key_mu);
    for (int i = 0; i < AI__KEYS; i++) ai__secret_wipe(&ai__keys[i].key);
    pthread_mutex_unlock(&ai__key_mu);
}

/* Start /bin/sh -c cmd with TLD_AI_KEY_FOR=name, its output in the pipe *fd. 0 or an errno. */
static int ai__key_spawn(const char *cmd, const char *name, pid_t *pid, int *fd) {
    char *argv[] = {"sh", "-c", (char *)cmd, NULL}, var[64];
    int p[2], n = 0, k = 0, rc;
    posix_spawn_file_actions_t fa;
    while (environ && environ[n]) n++;
    char **env = malloc(((size_t)n + 2) * sizeof *env);
    if (!env) return ENOMEM;
    snprintf(var, sizeof var, "TLD_AI_KEY_FOR=%s", name);
    for (int i = 0; i < n; i++)
        if (strncmp(environ[i], "TLD_AI_KEY_FOR=", 15)) env[k++] = environ[i];
    env[k++] = var;
    env[k] = NULL;
    if (pipe(p)) {
        rc = errno;
        free(env);
        return rc;
    }
    for (int i = 0; i < 2; i++) { /* not 0, 1 or 2, when the program has closed one of them */
        int up = fcntl(p[i], F_DUPFD_CLOEXEC, 3);
        close(p[i]);
        p[i] = up;
    }
    rc = p[0] < 0 || p[1] < 0 ? EMFILE : posix_spawn_file_actions_init(&fa);
    if (!rc) {
        if (!(rc = posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0)) &&
            !(rc = posix_spawn_file_actions_adddup2(&fa, p[1], 1)))
            rc = posix_spawn(pid, "/bin/sh", &fa, NULL, argv, env);
        posix_spawn_file_actions_destroy(&fa);
    }
    free(env);
    if (p[1] >= 0) close(p[1]);
    if (rc && p[0] >= 0) close(p[0]);
    *fd = p[0];
    return rc;
}

/* Wait for pid until end, then kill it. Returns its wait status, or -1 when it was killed here. */
static int ai__key_reap(pid_t pid, double end) {
    int st = 0;
    for (;;) {
        pid_t w = waitpid(pid, &st, WNOHANG);
        if (w == pid) return st;
        if (w < 0 && errno != EINTR) return 0; /* the program ignores SIGCHLD: not known */
        if (ai__cloud_now() >= end) break;
        ai__cloud_sleep(0.005);
    }
    kill(pid, SIGKILL);
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) continue;
    return -1;
}

/* The output of cmd, a key, in *out. 0, or -1 with the reason in why. What the command wrote
 * is never in why. */
static int ai__key_run(const char *cmd, const char *name, double end, ai__secret *out, char *why, size_t nwhy) {
    char buf[AI__KEY_MAX + 2]; /* not stdio, whose buffer would keep the key */
    size_t n = 0;
    pid_t pid = -1;
    int fd = -1, late = 0, rc = ai__key_spawn(cmd, name, &pid, &fd);
    if (rc) {
        snprintf(why, nwhy, "the command of " AI__KEY_CMD " did not start: %s", strerror(rc));
        return -1;
    }
    while (n < sizeof buf) {
        double left = end - ai__cloud_now();
        struct pollfd pf = {.fd = fd, .events = POLLIN};
        int k = left > 0 ? poll(&pf, 1, (int)(left * 1000) + 1) : 0;
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) {
            late = 1;
            break;
        }
        ssize_t got = read(fd, buf + n, sizeof buf - n);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) break;
        n += (size_t)got;
    }
    close(fd);
    int st = ai__key_reap(pid, late || n == sizeof buf ? 0 : end);
    rc = -1;
    if (late || (st == -1 && n < sizeof buf))
        snprintf(why, nwhy, "the command of " AI__KEY_CMD " was stopped: it took too long");
    else if (n == sizeof buf)
        snprintf(why, nwhy, "the command of " AI__KEY_CMD " printed more than a key");
    else if (WIFSIGNALED(st))
        snprintf(why, nwhy, "the command of " AI__KEY_CMD " was ended by signal %d", WTERMSIG(st));
    else if (WEXITSTATUS(st))
        snprintf(why, nwhy, "the command of " AI__KEY_CMD " failed with exit status %d", WEXITSTATUS(st));
    else {
        if (n && buf[n - 1] == '\n') n--;
        if (!n) snprintf(why, nwhy, "the command of " AI__KEY_CMD " printed nothing");
        else if (ai__secret_copy(out, buf, n)) snprintf(why, nwhy, "out of memory");
        else rc = 0;
    }
    ai__wipe(buf, sizeof buf);
    return rc;
}

/* The bytes a key can have: what a header value may hold, without the two that JSON would
 * write in another way, since ai__http_redact looks for the key as it is. */
static int ai__key_valid(const ai__secret *k) {
    for (size_t i = 0; i < k->n; i++)
        if (k->s[i] <= ' ' || k->s[i] > '~' || k->s[i] == '"' || k->s[i] == '\\') return 0;
    return k->n > 0;
}

/* A copy of the key of the provider name, whose variable is env, in *out, which the caller
 * wipes. end bounds the command. TLD_OK, or TLD_FAIL with AI_EAUTH. */
static int ai__key_get(const char *name, const char *env, double end, ai__secret *out, ai__err *e) {
    int i = 0, rc = TLD_FAIL;
    unsigned seen = atomic_load(&ai__key_reads);
    pthread_once(&ai__key_once, ai__key_init);
    pthread_mutex_lock(&ai__key_mu);
    while (i < AI__KEYS - 1 && ai__keys[i].name && strcmp(ai__keys[i].name, name)) i++;
    ai__keys[i].name = name;
    /* threads that waited while another one ran the command share its failure */
    if (!ai__keys[i].key.s && !(ai__keys[i].why[0] && (int)(ai__keys[i].failed - seen) > 0)) {
        const char *v = getenv(env), *cmd = getenv(AI__KEY_CMD), *from = env;
        char *why = ai__keys[i].why;
        size_t nwhy = sizeof ai__keys[i].why;
        why[0] = 0;
        if (v && *v) {
            if (ai__secret_copy(&ai__keys[i].key, v, strlen(v))) snprintf(why, nwhy, "out of memory");
        } else if (cmd && *cmd) {
            from = "the output of " AI__KEY_CMD;
            ai__key_run(cmd, name, TLD_MIN(end, ai__cloud_now() + AI__KEY_WAIT), &ai__keys[i].key, why, nwhy);
        } else {
            snprintf(why, nwhy, "no key: set %s, or " AI__KEY_CMD " to a command that prints it", env);
        }
        if (ai__keys[i].key.s && !ai__key_valid(&ai__keys[i].key)) {
            ai__secret_wipe(&ai__keys[i].key);
            snprintf(why, nwhy, "%s is not a key: it has a space, a line end or another character that no key has",
                     from);
        }
        ai__keys[i].failed = atomic_fetch_add(&ai__key_reads, 1) + 1;
    }
    if (!ai__keys[i].key.s) ai__err_set(e, AI_EAUTH, "%s", ai__keys[i].why);
    else if (ai__secret_copy(out, ai__keys[i].key.s, ai__keys[i].key.n)) ai__err_mem(e);
    else rc = TLD_OK;
    pthread_mutex_unlock(&ai__key_mu);
    return rc;
}

/* The provider refused key: read it again for the next request. */
static void ai__key_drop(const char *name, const ai__secret *key) {
    pthread_mutex_lock(&ai__key_mu);
    for (int i = 0; i < AI__KEYS; i++)
        if (ai__keys[i].name && !strcmp(ai__keys[i].name, name) && ai__keys[i].key.s && ai__keys[i].key.n == key->n &&
            !memcmp(ai__keys[i].key.s, key->s, key->n))
            ai__secret_wipe(&ai__keys[i].key);
    pthread_mutex_unlock(&ai__key_mu);
}

/* ---- cloud: prices ---- */

/* What a request used. input is the part of the prompt that was not in a cache. */
typedef struct {
    long input, output, cache_read, cache_write, cache_write_long;
    int batch;
    double factor;           /* a surcharge of the provider's; 0 is 1 */
    ai_f cost;               /* dollars, when the provider says so itself: then it counts */
} ai__used;

static pthread_mutex_t ai__price_mu = PTHREAD_MUTEX_INITIALIZER;
static ai_price *ai__price_own;      /* the rows of ai_price_set; .model is malloc'd */
static int ai__price_nown;
static pthread_once_t ai__price_once = PTHREAD_ONCE_INIT;

static void ai__price_free(ai_price *p, int n) {
    for (int i = 0; p && i < n; i++) free((char *)p[i].model);
    free(p);
}
static void ai__price_shutdown(void) {
    pthread_mutex_lock(&ai__price_mu);
    ai__price_free(ai__price_own, ai__price_nown);
    ai__price_own = NULL;
    ai__price_nown = 0;
    pthread_mutex_unlock(&ai__price_mu);
}
static void ai__price_init(void) { atexit(ai__price_shutdown); }

int ai_price_set(const ai_price *rows, int n) {
    ai__set_error(AI_OK, "%s", "");
    for (int i = 0; i < n || !i; i++) {
        const ai_price *p = rows + i;
        double v[6];
        if (!rows || n < 1 || !p->model || !p->model[0] || p->above < 0) {
            ai__set_error(AI_EARG, "ai_price_set: row %d has no model or a negative .above", i);
            return TLD_FAIL;
        }
        v[0] = p->input, v[1] = p->output, v[2] = p->cache_read;
        v[3] = p->cache_write, v[4] = p->cache_write_long, v[5] = p->batch;
        for (int k = 0; k < 6; k++)
            if (!isfinite(v[k]) || v[k] < 0) {
                ai__set_error(AI_EARG, "ai_price_set: a price of %.100s is negative or not a number", p->model);
                return TLD_FAIL;
            }
    }
    pthread_once(&ai__price_once, ai__price_init);
    pthread_mutex_lock(&ai__price_mu);
    int k = 0, ok = 1;
    ai_price *t = calloc((size_t)ai__price_nown + (size_t)n, sizeof *t);
    for (int i = 0; t && ok && i < ai__price_nown + n; i++) {
        const ai_price *p = i < ai__price_nown ? &ai__price_own[i] : &rows[i - ai__price_nown];
        int replaced = 0;
        for (int j = 0; i < ai__price_nown && j < n; j++) replaced |= !strcmp(p->model, rows[j].model);
        if (replaced) continue;
        t[k] = *p;
        t[k].model = strdup(p->model);
        ok = t[k++].model != NULL;
    }
    if (t && ok) {
        ai__price_free(ai__price_own, ai__price_nown);
        ai__price_own = t;
        ai__price_nown = k;
    } else {
        ai__price_free(t, k);
        ai__set_error(AI_ENOMEM, "out of memory");
    }
    pthread_mutex_unlock(&ai__price_mu);
    return t && ok ? TLD_OK : TLD_FAIL;
}

/* The row of t for a prompt of that many tokens: 1 with *row, 0 when the model's rows start
 * higher, -1 when it has none. The model is the first nm bytes of model. */
static int ai__price_row(const ai_price *t, int n, const char *model, size_t nm, long prompt, ai_price *row) {
    int known = -1;
    for (int i = 0; i < n; i++) {
        if (strncmp(t[i].model, model, nm) || t[i].model[nm]) continue;
        if (known < 0) known = 0;
        if (prompt <= t[i].above && t[i].above > 0) continue;
        if (known < 1 || t[i].above > row->above) *row = t[i];
        known = 1;
    }
    return known;
}

/* The cost of *u for model, its full name, in dollars by the program's rows or else the nt built-in
 * ones at t. Not set when it has no price. */
static ai_f ai__price(const ai_price *t, int nt, const char *model, const ai__used *u) {
    const ai_f unknown = {0, 0};
    long prompt = u->input + u->cache_read + u->cache_write + u->cache_write_long;
    size_t n = strlen(model), d = 0;
    ai_price r = {0};
    if (u->cost.set) return u->cost;
    while (d < n && isdigit((unsigned char)model[n - 1 - d])) d++;
    size_t dated = d == 8 && n > 9 && model[n - 9] == '-' ? n - 9 : 0; /* NAME-YYYYMMDD */
    pthread_mutex_lock(&ai__price_mu);
    int got = ai__price_row(ai__price_own, ai__price_nown, model, n, prompt, &r);
    if (got < 0) got = ai__price_row(t, nt, model, n, prompt, &r);
    if (got < 0 && dated) got = ai__price_row(ai__price_own, ai__price_nown, model, dated, prompt, &r);
    if (got < 0 && dated) got = ai__price_row(t, nt, model, dated, prompt, &r);
    pthread_mutex_unlock(&ai__price_mu);
    if (got < 1 || (u->batch && r.batch <= 0)) return unknown;
    double c = (double)u->input * r.input + (double)u->output * r.output + (double)u->cache_read * r.cache_read +
               (double)u->cache_write * r.cache_write + (double)u->cache_write_long * r.cache_write_long;
    return AI_F(c / 1e6 * (u->factor > 0 ? u->factor : 1) * (u->batch ? r.batch : 1));
}

/* ---- cloud: providers ---- */

typedef struct {                     /* one request, as the translators see it */
    const char *model;               /* without the provider's prefix */
    int has_format;                  /* the reply is to fit a schema */
} ai__ask_info;

typedef struct {                     /* what a translator makes of a reply */
    tld_json_obj *message;           /* the neutral "message", with "carry"; the caller frees it */
    ai__used usage;
    int has_usage;                   /* also set when the translator fails: it may be paid for */
} ai__answer;

typedef struct ai__provider ai__provider;
typedef struct { const ai__provider *p; const char *base; } ai__cloud;

/* Requests in batches: the slots, which the batch layer will fill and use (docs/design/cloud.md,
 * section 11). Each operation makes its requests with ai__cloud_http. */
typedef struct { const char *id; const tld_json_obj *native; } ai__batch_item;
typedef struct { int ended; int total; } ai__batch_state;
/* kind: 0 a native reply, 1 an error body, 2 expired, 3 cancelled. Non-zero: stop. */
typedef int (*ai__batch_result_fn)(void *arg, const char *id, int kind, const tld_json_obj *native);
typedef struct {
    int max_requests;
    size_t max_bytes;
    /* TLD_OK with the batch's id. Else *sent is 1 when it may have been made all the same. */
    int (*submit)(const ai__cloud *c, const ai__batch_item *it, int n, const char *nonce, char id[128],
                  int *sent, ai__err *e);
    int (*state)(const ai__cloud *c, const char *id, ai__batch_state *s, ai__err *e);
    int (*results)(const ai__cloud *c, const char *id, ai__batch_result_fn fn, void *arg, ai__err *e);
    /* Look for the batch of n requests with this nonce: 1 and its id, 0 none, 2 undecided, -1 */
    int (*find)(const ai__cloud *c, const char *nonce, int n, int64_t since, char id[128], ai__err *e);
    int (*cancel)(const ai__cloud *c, const char *id, ai__err *e);
} ai__batch_ops;

/* A provider. Neutral is the format of ai_send_fn in tld.h, native the provider's own. */
struct ai__provider {
    const char *name;                /* the prefix of its models, and the "by" of its carry */
    const char *base_url;
    const char *key_env;             /* the variable that holds the key */
    const char *auth_header, *auth_prefix;
    const char *const *headers;      /* sent with every request; NULL at the end */
    const char *retry_header;        /* of a reply, "true" or "false"; or NULL */
    const char *chat_path;
    const ai_price *prices;          /* with full model names */
    int nprices;

    /* A neutral request to a native one in *native, new. stream: ask for a stream. */
    int (*request)(const tld_json_obj *neutral, const ai__ask_info *q, int stream, tld_json_obj **native,
                   ai__err *e);
    /* A complete native reply to a neutral one in *a, zeroed before. TLD_FAIL with *e when it is no answer. */
    int (*reply)(const tld_json_obj *native, const ai__ask_info *q, ai__answer *a, ai__err *e);
    /* One event of a stream. Builds the native reply in *native, NULL before the first one, as it would have
     * been without a stream, and hands its text to emit (NULL: nobody wants it). Helper
     * members may be in it until the end. 0 go on, 1 complete, -1 failed with *e. */
    int (*event)(tld_json_obj **native, const char *event, const char *data, ai_text_fn emit, void *emit_arg,
                 ai__err *e);
    /* Describe a failure in *e: the body of a reply with this HTTP status, or status 0 for an error
     * inside a stream or a batch. Sets e->retry to -1 when trying again is no use. */
    void (*error)(int status, const char *body, ai__err *e);
    const ai__batch_ops *batch;      /* NULL: it has no batches */
};

/* For the error a request with *r failed with: what the provider says, or what the network did. */
static void ai__cloud_why(const ai__cloud *c, const ai__http_res *r, double waited, ai__err *e) {
    if (r->nomem) {
        ai__err_mem(e);
    } else if (r->status) {
        c->p->error(r->status, r->body ? TLD_STR(r->body) : "", e);
        size_t n = strlen(e->msg);
        if (r->retry_after >= 0) snprintf(e->msg + n, sizeof e->msg - n, "; try again after %.0f s", r->retry_after);
    } else if (!r->sent) {
        ai__err_set(e, r->timeout ? AI_EHTTP : AI_ENOSERVER, "%s%.200s",
                    r->timeout ? "no time left for the request (TLD_AI_TIMEOUT)" : "no connection: ",
                    r->timeout ? "" : r->why);
    } else if (r->timeout) {
        ai__err_set(e, AI_EHTTP, "no complete reply within %.0f s (TLD_AI_TIMEOUT); it may be charged for", waited);
    } else {
        ai__err_set(e, AI_EHTTP, "the connection broke before the reply was complete (%.200s); it may be charged for",
                    r->why);
    }
}

/* Make the request q to path of the provider, with its headers and its key. What certainly was
 * not processed is tried again, at most twice and within q->deadline. TLD_OK when a reply of
 * status 200 came, or a line function that stopped it; else TLD_FAIL with *e. The caller frees r->body. */
static int ai__cloud_http(const ai__cloud *c, const char *path, ai__http_req *q, ai__http_res *r, ai__err *e) {
    const ai__provider *p = c->p;
    ai__secret key = {0};
    double t0 = ai__cloud_now();
    size_t nu = strlen(c->base) + strlen(path) + 1;
    char *url = malloc(nu);
    int rc = TLD_FAIL;
    *r = (ai__http_res){0};
    if (!url) return ai__err_mem(e);
    snprintf(url, nu, "%s%s", c->base, path);
    if (ai__key_get(p->name, p->key_env, q->deadline, &key, e) != TLD_OK) goto done;
    q->url = url;
    q->headers = p->headers;
    q->auth_header = p->auth_header;
    q->auth_prefix = p->auth_prefix;
    q->retry_header = p->retry_header;
    q->key = &key;
    for (int k = 0;; k++) {
        ai__http_once(q, r);
        if (r->status == 200) {
            rc = TLD_OK;
            break;
        }
        *e = (ai__err){0};
        ai__cloud_why(c, r, ai__cloud_now() - t0, e);
        if (r->status == 401) ai__key_drop(p->name, &key);
        int s = r->status, again;
        if (!s) again = !r->sent && !r->hopeless && !r->nomem && !r->timeout;
        else if (s == 408 || s == 504 || e->retry < 0) again = 0; /* it may have been processed */
        else if (r->should_retry >= 0 && !q->once) again = r->should_retry;
        else again = r->should_retry && (s == 429 || s == 529 || (!q->once && (s == 500 || s == 502 || s == 503)));
        /* half a second, doubled each time, more or less: many threads do not come back at once */
        double wait = r->retry_after >= 0 ? r->retry_after
                                          : 0.5 * (1 << k) * (0.75 + fmod(ai__cloud_now() * 1e6, 1000) / 2000);
        if (!again || k == 2 || ai__cloud_now() + wait >= q->deadline) break;
        tld_debug("ai: %s: %s; again in %.1f s", p->name, e->msg, wait);
        tld_strbuf_free(r->body);
        r->body = NULL;
        ai__cloud_sleep(wait);
    }
done:
    ai__secret_wipe(&key);
    free(url);
    q->url = NULL;
    q->key = NULL;
    return rc;
}

/* The calls of the last assistant message, for the translators: neutral results name no call
 * and answer them in order. */
typedef struct { char **id; int n, cap, next; } ai__call_ids;

static void ai__ids_clear(ai__call_ids *c) {
    while (c->n > 0) free(c->id[--c->n]);
    c->next = 0;
}
static void ai__ids_free(ai__call_ids *c) {
    ai__ids_clear(c);
    free(c->id);
    *c = (ai__call_ids){0};
}
static int ai__ids_add(ai__call_ids *c, const char *id) {
    if (c->n == c->cap) {
        int cap = c->cap ? 2 * c->cap : 8;
        char **g = realloc(c->id, (size_t)cap * sizeof *g);
        if (!g) return -1;
        c->id = g;
        c->cap = cap;
    }
    if (!(c->id[c->n] = strdup(id))) return -1;
    c->n++;
    return 0;
}
/* The call that the next result answers, or NULL. */
static const char *ai__ids_next(ai__call_ids *c) { return c->next < c->n ? c->id[c->next++] : NULL; }

/* Call edit for every schema in the JSON schema o: o itself, then those of its members, items
 * and alternatives. 0 or -1 (no memory), what edit returns. */
static int ai__schema_edit(tld_json_obj *o, int (*edit)(tld_json_obj *schema)) {
    static const char *const maps[] = {"properties", "$defs", "definitions"}, *const lists[] = {"anyOf", "allOf"};
    tld_json_obj *items = ai__cj_obj(o, "items");
    if (edit(o)) return -1;
    if (items && ai__schema_edit(items, edit)) return -1;
    for (size_t k = 0; k < sizeof maps / sizeof maps[0]; k++) {
        tld_json_obj *m = ai__cj_obj(o, maps[k]);
        for (int i = 0; m && i < m->n; i++)
            if (ai__cj_isobj(m->v[i]) && ai__schema_edit(m->v[i]->value.obj, edit)) return -1;
    }
    for (size_t k = 0; k < sizeof lists / sizeof lists[0]; k++) {
        tld_json_arr *a = ai__cj_arr(o, lists[k]);
        for (int i = 0; a && i < a->n; i++)
            if (ai__cj_isobj(a->v[i]) && ai__schema_edit(a->v[i]->value.obj, edit)) return -1;
    }
    return 0;
}

/* The media type of an image from the start of its base64 text, or NULL. */
static const char *ai__image_type(const char *b64) {
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    unsigned char b[12] = {0};
    for (int i = 0; i < 4; i++) { /* 16 characters, 12 bytes */
        uint32_t v = 0;
        for (int k = 0; k < 4; k++) {
            const char *p = b64[0] ? strchr(t, b64[0]) : NULL;
            v = v << 6 | (p ? (uint32_t)(p - t) : 0);
            if (b64[0]) b64++;
        }
        b[3 * i] = (unsigned char)(v >> 16);
        b[3 * i + 1] = (unsigned char)(v >> 8);
        b[3 * i + 2] = (unsigned char)v;
    }
    return !memcmp(b, "\x89PNG\r\n\x1a\n", 8)                      ? "image/png"
           : !memcmp(b, "\xff\xd8\xff", 3)                          ? "image/jpeg"
           : !memcmp(b, "GIF8", 4)                                  ? "image/gif"
           : !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "WEBP", 4)     ? "image/webp"
                                                                    : NULL;
}

/* ---- cloud: anthropic ---- */

/* The Messages API, version 2026-10-21: https://platform.claude.com/docs/en/api/messages */

#define AI__AN_MAX_TOKENS 16000

static const char *const ai__an_headers[] = {"anthropic-version: 2026-10-21", NULL};

/* List prices of 2027-01-02, https://platform.claude.com/docs/en/about-claude/pricing. Storing a
 * prompt costs 1.25 times its input price for 5 minutes and twice for an hour. */
#define AI__AN_PRICE(name, above, input, output, read) \
    {"anthropic/claude-" name, above, input, output, read, 1.25 * (input), 2.0 * (input), 0.5}
static const ai_price ai__an_prices[] = {
    AI__AN_PRICE("fable-5-2", 0, 8, 40, 0.20),
    AI__AN_PRICE("mythos-5-2", 0, 8, 40, 0.20),
    AI__AN_PRICE("fable-5-1", 0, 10, 50, 0.25),
    AI__AN_PRICE("mythos-5-1", 0, 10, 50, 0.25),
    AI__AN_PRICE("fable-5", 0, 10, 50, 1),
    AI__AN_PRICE("mythos-5", 0, 10, 50, 1),
    AI__AN_PRICE("opus-5-6", 0, 4, 20, 0.20),
    AI__AN_PRICE("opus-5-5", 0, 4, 20, 0.20),
    AI__AN_PRICE("opus-5", 0, 5, 25, 0.50),
    AI__AN_PRICE("opus-4-8", 0, 5, 25, 0.50),
    AI__AN_PRICE("opus-4-7", 0, 5, 25, 0.50),
    AI__AN_PRICE("opus-4-6", 0, 5, 25, 0.50),
    AI__AN_PRICE("opus-4-5", 0, 5, 25, 0.50),
    AI__AN_PRICE("sonnet-5-6", 0, 2, 10, 0.10),
    AI__AN_PRICE("sonnet-5-5", 0, 2, 10, 0.10),
    AI__AN_PRICE("sonnet-5", 0, 2, 10, 0.20),
    AI__AN_PRICE("sonnet-4-6", 0, 3, 15, 0.30),
    AI__AN_PRICE("haiku-5-5", 0, 0.10, 0.50, 0.01),
    AI__AN_PRICE("haiku-5-5", 100000, 0.50, 2.50, 0.05),
    AI__AN_PRICE("haiku-4-5", 0, 1, 5, 0.10),
};
#undef AI__AN_PRICE

/* {"type":"ephemeral"}, with "ttl":"1h" for an hour, under "cache_control" of *o. 0 or -1. */
static int ai__an_mark(tld_json_obj **o, int hour) {
    tld_json_obj *c = NULL;
    if (ai__cj_put(&c, TLD_JSTR("type", "ephemeral"))) return -1;
    if (hour && ai__cj_put(&c, TLD_JSTR("ttl", "1h"))) {
        tld_json_obj_free(c);
        return -1;
    }
    return ai__cj_put(o, TLD_JOBJ("cache_control", c));
}

/* What structured outputs accept: every object is closed, and the limits they do not know are
 * taken out. The prompt has the whole schema, and tld.h checks the reply against it. */
static int ai__an_schema(tld_json_obj *s) {
    const char *type = ai__cj_str(s, "type");
    const tld_json_val no = {.type = TLD_JSON_BOOL_FALSE, .value.b_num = 0}, one = {.type = TLD_JSON_INT, .value.i_num = 1};
    ai__cj_del(s, "maxLength");
    ai__cj_del(s, "maxItems");
    if (ai__cj_count(s, "minItems") > 1 && ai__cj_set(s, "minItems", &one)) return -1;
    return type && !strcmp(type, "object") ? ai__cj_set(s, "additionalProperties", &no) : 0;
}

/* Add {"type":"text","text":text} to *a. 0 or -1. */
static int ai__an_text(tld_json_arr **a, const char *text) {
    tld_json_obj *b = NULL;
    if (ai__cj_put(&b, TLD_JSTR("type", "text"))) return -1;
    if (ai__cj_put(&b, TLD_JSTR("text", text))) {
        tld_json_obj_free(b);
        return -1;
    }
    return ai__cj_push(a, TLD_JOBJ(NULL, b));
}

/* The content of a user message: its images, then its text. TLD_OK or TLD_FAIL with *e. */
static int ai__an_user(const tld_json_obj *m, int at, tld_json_arr **content, ai__err *e) {
    const tld_json_arr *img = ai__cj_arr(m, "images");
    const char *text = ai__cj_str(m, "content");
    for (int i = 0; img && i < img->n; i++) {
        const char *data = ai__cj_text(img->v[i]), *type = data ? ai__image_type(data) : NULL;
        tld_json_obj *src = NULL, *b = NULL;
        if (!type) return ai__err_set(e, AI_EARG, "image %d is not a PNG, JPEG, GIF or WebP file", i + 1);
        int rc = ai__cj_put(&src, TLD_JSTR("type", "base64")) || ai__cj_put(&src, TLD_JSTR("media_type", type)) ||
                 ai__cj_put(&src, TLD_JSTR("data", data)) || ai__cj_put(&b, TLD_JSTR("type", "image"));
        if (!rc) {
            rc = ai__cj_put(&b, TLD_JOBJ("source", src));
            src = NULL;
        }
        if (!rc) {
            rc = ai__cj_push(content, TLD_JOBJ(NULL, b));
            b = NULL;
        }
        tld_json_obj_free(src);
        tld_json_obj_free(b);
        if (rc) return ai__err_mem(e);
    }
    if (text && *text && ai__an_text(content, text)) return ai__err_mem(e);
    return *content ? TLD_OK : ai__err_set(e, AI_EARG, "message %d is empty", at);
}

/* The content of an assistant message, NULL when it is empty, and the ids of its calls. What came
 * from the provider goes back as it came ("carry"). Anything else is made from the neutral
 * members, with ids from the place of the message, so that later requests repeat them. */
static int ai__an_assistant(const tld_json_obj *m, int at, tld_json_arr **content, ai__call_ids *ids, ai__err *e) {
    const tld_json_obj *carry = ai__cj_obj(m, "carry");
    const char *by = ai__cj_str(carry, "by"), *text = ai__cj_str(m, "content");
    tld_json_arr *data = by && !strcmp(by, "anthropic") ? ai__cj_arr(carry, "data") : NULL;
    const tld_json_arr *calls = ai__cj_arr(m, "tool_calls");
    if (data) {
        if (data->n && tld_json_arr_copy(content, data) != TLD_OK) return ai__err_mem(e);
        for (int i = 0; i < data->n; i++) {
            const tld_json_obj *b = ai__cj_isobj(data->v[i]);
            const char *type = ai__cj_str(b, "type"), *id = ai__cj_str(b, "id");
            if (type && id && !strcmp(type, "tool_use") && ai__ids_add(ids, id)) return ai__err_mem(e);
        }
        return TLD_OK;
    }
    if (text && *text && ai__an_text(content, text)) return ai__err_mem(e);
    for (int i = 0; calls && i < calls->n; i++) {
        const tld_json_obj *fn = ai__cj_obj(ai__cj_isobj(calls->v[i]), "function");
        const char *name = ai__cj_str(fn, "name");
        tld_json_obj *args = ai__cj_obj(fn, "arguments"), *in = NULL, *b = NULL;
        char id[48];
        if (!name || !args) return ai__err_set(e, AI_EARG, "message %d: call %d has no name or arguments", at, i);
        snprintf(id, sizeof id, "call_%d_%d", at, i);
        int rc = tld_json_obj_copy(&in, args) != TLD_OK || ai__ids_add(ids, id) ||
                 ai__cj_put(&b, TLD_JSTR("type", "tool_use")) || ai__cj_put(&b, TLD_JSTR("id", id)) ||
                 ai__cj_put(&b, TLD_JSTR("name", name));
        if (!rc) {
            rc = ai__cj_put(&b, TLD_JOBJ("input", in));
            in = NULL;
        }
        if (!rc) {
            rc = ai__cj_push(content, TLD_JOBJ(NULL, b));
            b = NULL;
        }
        tld_json_obj_free(in);
        tld_json_obj_free(b);
        if (rc) return ai__err_mem(e);
    }
    return TLD_OK;
}

/* Add the result of the call id to *content. 0 or -1. */
static int ai__an_result(tld_json_arr **content, const char *id, const char *text) {
    tld_json_obj *b = NULL;
    if (ai__cj_put(&b, TLD_JSTR("type", "tool_result")) || ai__cj_put(&b, TLD_JSTR("tool_use_id", id)) ||
        (text && *text && ai__cj_put(&b, TLD_JSTR("content", text)))) {
        tld_json_obj_free(b);
        return -1;
    }
    return ai__cj_push(content, TLD_JOBJ(NULL, b));
}

/* The neutral messages in, as "system" and "messages" of *out. Each message is made from itself
 * and the ones before it only, so a longer conversation starts with the same bytes, which the
 * provider's cache and its check of thinking blocks need. */
static int ai__an_messages(const tld_json_arr *in, int mark_system, int hour, tld_json_obj **out, ai__err *e) {
    tld_json_arr *sys = NULL, *msgs = NULL, *content = NULL;
    ai__call_ids ids = {0};
    int rc = TLD_OK, at = 0; /* at: the message, the system prompt not counted */
    for (int i = 0; in && i < in->n && rc == TLD_OK; i++) {
        const tld_json_obj *m = ai__cj_isobj(in->v[i]);
        const char *role = ai__cj_str(m, "role"), *text = ai__cj_str(m, "content");
        tld_json_obj *msg = NULL;
        if (!role) {
            rc = ai__err_set(e, AI_EARG, "a message has no role");
        } else if (!strcmp(role, "system")) {
            if (at) rc = ai__err_set(e, AI_EARG, "a system prompt after the first message");
            else if (text && *text && ai__an_text(&sys, text)) rc = ai__err_mem(e);
            continue;
        } else if (!strcmp(role, "tool")) { /* all results of a reply are one message */
            for (; i < in->n && rc == TLD_OK; i++, at++) {
                const tld_json_obj *t = ai__cj_isobj(in->v[i]);
                const char *r = ai__cj_str(t, "role"), *id;
                if (!r || strcmp(r, "tool")) break;
                if (!(id = ai__ids_next(&ids))) rc = ai__err_set(e, AI_EARG, "message %d is a result without a call", at);
                else if (ai__an_result(&content, id, ai__cj_str(t, "content"))) rc = ai__err_mem(e);
            }
            i--, at--;
            role = "user";
        } else if (ids.next < ids.n) {
            rc = ai__err_set(e, AI_EARG, "message %d comes before the results of the calls", at);
        } else if (!strcmp(role, "user")) {
            rc = ai__an_user(m, at, &content, e);
        } else if (!strcmp(role, "assistant")) {
            ai__ids_clear(&ids);
            rc = ai__an_assistant(m, at, &content, &ids, e);
        } else {
            rc = ai__err_set(e, AI_EARG, "message %d has the role \"%.40s\"", at, role);
        }
        at++;
        if (rc != TLD_OK || !content) continue; /* an empty reply is left out: it may not be sent */
        if (ai__cj_put(&msg, TLD_JSTR("role", role))) {
            rc = ai__err_mem(e);
            continue;
        }
        if (ai__cj_put(&msg, TLD_JARR("content", content))) {
            rc = ai__err_mem(e);
            tld_json_obj_free(msg);
        } else if (ai__cj_push(&msgs, TLD_JOBJ(NULL, msg))) {
            rc = ai__err_mem(e);
        }
        content = NULL;
    }
    if (rc == TLD_OK && ids.next < ids.n) rc = ai__err_set(e, AI_EARG, "a call has no result");
    if (rc == TLD_OK && !msgs) rc = ai__err_set(e, AI_EARG, "no messages");
    if (rc == TLD_OK && sys && mark_system && ai__an_mark(&sys->v[sys->n - 1]->value.obj, hour)) rc = ai__err_mem(e);
    if (rc == TLD_OK && sys) {
        if (ai__cj_put(out, TLD_JARR("system", sys))) rc = ai__err_mem(e);
        sys = NULL;
    }
    if (rc == TLD_OK) {
        if (ai__cj_put(out, TLD_JARR("messages", msgs))) rc = ai__err_mem(e);
        msgs = NULL;
    }
    ai__ids_free(&ids);
    tld_json_arr_free(sys);
    tld_json_arr_free(msgs);
    tld_json_arr_free(content);
    return rc;
}

static int ai__an_tools(const tld_json_arr *in, tld_json_obj **out, ai__err *e) {
    tld_json_arr *a = NULL;
    for (int i = 0; i < in->n; i++) {
        const tld_json_obj *fn = ai__cj_obj(ai__cj_isobj(in->v[i]), "function");
        const char *name = ai__cj_str(fn, "name"), *desc = ai__cj_str(fn, "description");
        tld_json_obj *par = ai__cj_obj(fn, "parameters"), *t = NULL, *sch = NULL;
        if (!name || !par) {
            tld_json_arr_free(a);
            return ai__err_set(e, AI_EARG, "tool %d has no name or parameters", i);
        }
        int rc = ai__cj_put(&t, TLD_JSTR("name", name)) || (desc && ai__cj_put(&t, TLD_JSTR("description", desc))) ||
                 tld_json_obj_copy(&sch, par) != TLD_OK;
        if (!rc) rc = ai__cj_put(&t, TLD_JOBJ("input_schema", sch));
        if (!rc) {
            rc = ai__cj_push(&a, TLD_JOBJ(NULL, t));
            t = NULL;
        }
        if (rc) {
            tld_json_obj_free(t);
            tld_json_arr_free(a);
            return ai__err_mem(e);
        }
    }
    return !a || !ai__cj_put(out, TLD_JARR("tools", a)) ? TLD_OK : ai__err_mem(e);
}

/* The neutral "options": the output limit in *max, the stop sequences in *stop (borrowed). Any other is
 * refused here, before the request is paid for. */
static int ai__an_options(const tld_json_obj *o, long *max, const tld_json_val **stop, ai__err *e) {
    for (int i = 0; o && i < o->n; i++) {
        const char *k = TLD_STR(o->key[i]);
        if (!strcmp(k, "num_predict")) {
            if ((*max = ai__cj_count(o, k)) < 1)
                return ai__err_set(e, AI_EARG, "num_predict, the most tokens of the reply, has to be 1 or more");
        } else if (!strcmp(k, "stop")) {
            if (o->v[i]->type != TLD_JSON_ARR) return ai__err_set(e, AI_EARG, "stop is not a list");
            *stop = o->v[i];
        } else {
            return ai__err_set(e, AI_EARG, "Claude models do not take the option %.60s (if ai_defaults sets it, set it "
                                           "on the calls to other models instead)", k);
        }
    }
    return TLD_OK;
}

static int ai__an_request(const tld_json_obj *in, const ai__ask_info *q, int stream, tld_json_obj **native, ai__err *e) {
    tld_json_obj *out = NULL, *think = NULL, *conf = NULL;
    const tld_json_obj *cache = NULL;
    const tld_json_arr *msgs = NULL, *tools = NULL;
    const tld_json_val *stop = NULL;
    tld_json_obj *format = NULL;
    long max = AI__AN_MAX_TOKENS;
    int thinks = -1, hour = 0, whole = 0, rc = TLD_OK;
    const char *effort = NULL;
    for (int i = 0; i < in->n && rc == TLD_OK; i++) {
        const char *k = TLD_STR(in->key[i]);
        const tld_json_val *v = in->v[i];
        if (!strcmp(k, "model") || !strcmp(k, "stream")) {
            continue;
        } else if (!strcmp(k, "messages") && v->type == TLD_JSON_ARR) {
            msgs = v->value.arr;
        } else if (!strcmp(k, "tools") && v->type == TLD_JSON_ARR) {
            tools = v->value.arr;
        } else if (!strcmp(k, "format") && v->type == TLD_JSON_OBJ) {
            format = v->value.obj;
        } else if (!strcmp(k, "options") && v->type == TLD_JSON_OBJ) {
            rc = ai__an_options(v->value.obj, &max, &stop, e);
        } else if (!strcmp(k, "think")) {
            effort = ai__cj_text(v);
            thinks = effort || v->type == TLD_JSON_BOOL_TRUE;
        } else if (!strcmp(k, "prompt_cache") && v->type == TLD_JSON_OBJ) {
            cache = v->value.obj;
        } else if (!strcmp(k, "keep_alive")) {
            rc = ai__err_set(e, AI_EARG, "keep_alive is for the models of a local server");
        } else {
            rc = ai__err_set(e, AI_EARG, "the request has a member \"%.60s\" that Claude models do not take", k);
        }
    }
    if (rc == TLD_OK && cache) {
        const char *ttl = ai__cj_str(cache, "ttl"), *upto = ai__cj_str(cache, "upto");
        hour = ttl && !strcmp(ttl, "1h");
        whole = !upto || strcmp(upto, "system") != 0;
        if (!hour && (!ttl || strcmp(ttl, "5m")))
            rc = ai__err_set(e, AI_EARG, "prompt_cache is \"5m\", \"1h\" or \"off\", not \"%.40s\"", ttl ? ttl : "");
    }
    if (rc != TLD_OK) return rc;

    int bad = ai__cj_put(&out, TLD_JSTR("model", q->model)) || ai__cj_put(&out, TLD_JINT("max_tokens", max)) ||
              (stream && ai__cj_put(&out, TLD_JBOOL("stream", 1)));
    if (bad) rc = ai__err_mem(e);
    if (rc == TLD_OK) rc = ai__an_messages(msgs, cache != NULL, hour, &out, e);
    if (rc == TLD_OK && tools) rc = ai__an_tools(tools, &out, e);
    if (rc != TLD_OK) goto fail;
    if (thinks >= 0) {
        bad = ai__cj_put(&think, TLD_JSTR("type", thinks ? "adaptive" : "disabled")) ||
              (thinks && ai__cj_put(&think, TLD_JSTR("display", "summarized")));
        if (!bad) {
            bad = ai__cj_put(&out, TLD_JOBJ("thinking", think));
            think = NULL;
        }
        if (bad) goto nomem;
    }
    if (effort && ai__cj_put(&conf, TLD_JSTR("effort", effort))) goto nomem;
    if (format) {
        tld_json_obj *f = NULL, *s = NULL;
        bad = tld_json_obj_copy(&s, format) != TLD_OK || ai__schema_edit(s, ai__an_schema) ||
              ai__cj_put(&f, TLD_JSTR("type", "json_schema"));
        if (!bad) {
            bad = ai__cj_put(&f, TLD_JOBJ("schema", s));
            s = NULL;
        }
        if (!bad) {
            bad = ai__cj_put(&conf, TLD_JOBJ("format", f));
            f = NULL;
        }
        tld_json_obj_free(s);
        tld_json_obj_free(f);
        if (bad) goto nomem;
    }
    if (conf) {
        bad = ai__cj_put(&out, TLD_JOBJ("output_config", conf));
        conf = NULL;
        if (bad) goto nomem;
    }
    if (stop && ai__cj_set(out, "stop_sequences", stop)) goto nomem;
    if (cache && whole && ai__an_mark(&out, hour)) goto nomem;
    *native = out;
    return TLD_OK;
nomem:
    rc = ai__err_mem(e);
fail:
    tld_json_obj_free(out);
    tld_json_obj_free(think);
    tld_json_obj_free(conf);
    return rc;
}

/* A count of tokens, 0 when it is not there. */
static long ai__an_tokens(const tld_json_obj *u, const char *key) { return TLD_MAX(ai__cj_count(u, key), 0L); }

static void ai__an_usage(const tld_json_obj *native, ai__answer *a) {
    const tld_json_obj *u = ai__cj_obj(native, "usage"), *split = ai__cj_obj(u, "cache_creation");
    const char *geo = ai__cj_str(u, "inference_geo");
    if (!u) return;
    long written = ai__cj_count(u, "cache_creation_input_tokens"), hour = ai__an_tokens(split, "ephemeral_1h_input_tokens");
    a->usage.input = ai__an_tokens(u, "input_tokens");
    a->usage.output = ai__an_tokens(u, "output_tokens");
    a->usage.cache_read = ai__an_tokens(u, "cache_read_input_tokens");
    a->usage.cache_write_long = hour;
    a->usage.cache_write = written >= hour ? written - hour : ai__an_tokens(split, "ephemeral_5m_input_tokens");
    a->usage.factor = geo && !strcmp(geo, "us") ? 1.1 : 1;
    a->has_usage = 1;
}

/* Whether the stop reason of native ends a reply that can be used. Else *e says why not. */
static int ai__an_stop(const tld_json_obj *native, const ai__ask_info *q, ai__answer *a, ai__err *e) {
    const char *stop = ai__cj_str(native, "stop_reason");
    const tld_json_arr *content = ai__cj_arr(native, "content");
    if (!stop) return ai__err_set(e, AI_EHTTP, "the reply has no stop_reason");
    if (!strcmp(stop, "end_turn") || !strcmp(stop, "stop_sequence") || !strcmp(stop, "tool_use")) return TLD_OK;
    if (!strcmp(stop, "schema_enforcement_failed") && q->has_format) return TLD_OK; /* ai_fill asks again */
    if (!strcmp(stop, "max_tokens"))
        return ai__err_set(e, AI_ELENGTH, "the reply was cut off after %ld tokens, thinking included: .num_predict sets "
                                          "the limit (default %d)", a->usage.output, AI__AN_MAX_TOKENS);
    if (!strcmp(stop, "model_context_window_exceeded"))
        return ai__err_set(e, AI_ELENGTH, "the prompt and the reply together are longer than the model's context");
    if (!strcmp(stop, "refusal")) {
        const tld_json_obj *d = ai__cj_obj(native, "stop_details");
        const char *cat = ai__cj_str(d, "category"), *why = ai__cj_str(d, "explanation");
        /* https://platform.claude.com/docs/en/build-with-claude/refusals-and-fallback/pricing */
        int early = !content || content->n == 0;
        if (early && (!cat || !strcmp(cat, "cyber") || !strcmp(cat, "cryptanalysis") || !strcmp(cat, "general_harms")))
            a->usage.cost = AI_F(0);
        return ai__err_set(e, AI_EREFUSED, "the model declined%s%.40s%s%s%.250s", cat ? " (" : "", cat ? cat : "",
                           cat ? ")" : "", why ? ": " : "", why ? why : "");
    }
    return ai__err_set(e, AI_EHTTP, "the reply stopped with \"%.60s\", which this version of tld_cloud.h does not know", stop);
}

/* Join text to *all, after sep when there is some already. 0 or -1. */
static int ai__an_join(tld_strbuf **all, const char *sep, const char *text) {
    if (!text || !*text) return 0;
    if (!*all && tld_strbuf_alloc(all, 256) != TLD_OK) return -1;
    return ((*all)->len && tld_strbuf_append(*all, sep) != TLD_OK) || tld_strbuf_append(*all, text) != TLD_OK ? -1 : 0;
}

static int ai__an_reply(const tld_json_obj *native, const ai__ask_info *q, ai__answer *a, ai__err *e) {
    tld_json_arr *content = ai__cj_arr(native, "content"), *calls = NULL, *data = NULL;
    tld_strbuf *text = NULL, *think = NULL;
    tld_json_obj *msg = NULL, *carry = NULL;
    ai__an_usage(native, a);
    if (ai__an_stop(native, q, a, e) != TLD_OK) return TLD_FAIL;
    if (!content) return ai__err_set(e, AI_EHTTP, "the reply has no content");
    int bad = 0;
    for (int i = 0; i < content->n && !bad; i++) {
        const tld_json_obj *b = ai__cj_isobj(content->v[i]);
        const char *type = ai__cj_str(b, "type");
        if (type && !strcmp(type, "text")) {
            bad = ai__an_join(&text, "", ai__cj_str(b, "text"));
        } else if (type && !strcmp(type, "thinking")) {
            bad = ai__an_join(&think, "\n\n", ai__cj_str(b, "thinking"));
        } else if (type && !strcmp(type, "tool_use")) {
            const tld_json_val none = {.type = TLD_JSON_NULL}, *input = ai__cj_find(b, "input");
            const char *name = ai__cj_str(b, "name");
            tld_json_obj *fn = NULL, *c = NULL;
            /* arguments that are not an object do not fit, which tld.h finds and asks again */
            bad = ai__cj_put(&fn, TLD_JSTR("name", name ? name : "")) || ai__cj_set(fn, "arguments", input ? input : &none);
            if (!bad) {
                bad = ai__cj_put(&c, TLD_JOBJ("function", fn));
                fn = NULL;
            }
            if (!bad) {
                bad = ai__cj_push(&calls, TLD_JOBJ(NULL, c));
                c = NULL;
            }
            tld_json_obj_free(fn);
            tld_json_obj_free(c);
        } /* blocks of other types are in the carry */
    }
    bad = bad || ai__cj_put(&msg, TLD_JSTR("role", "assistant")) ||
          ai__cj_put(&msg, TLD_JSTR("content", text ? TLD_STR(text) : "")) ||
          (think && ai__cj_put(&msg, TLD_JSTR("thinking", TLD_STR(think))));
    if (!bad && calls) {
        bad = ai__cj_put(&msg, TLD_JARR("tool_calls", calls));
        calls = NULL;
    }
    bad = bad || ai__cj_put(&carry, TLD_JSTR("by", "anthropic")) || tld_json_arr_copy(&data, content) != TLD_OK;
    if (!bad) {
        bad = ai__cj_put(&carry, TLD_JARR("data", data));
        data = NULL;
    }
    if (!bad) {
        bad = ai__cj_put(&msg, TLD_JOBJ("carry", carry));
        carry = NULL;
    }
    tld_strbuf_free(text);
    tld_strbuf_free(think);
    tld_json_arr_free(calls);
    tld_json_arr_free(data);
    tld_json_obj_free(carry);
    if (bad) {
        tld_json_obj_free(msg);
        return ai__err_mem(e);
    }
    a->message = msg;
    return TLD_OK;
}

static void ai__an_error(int status, const char *body, ai__err *e) {
    tld_json_obj *o = NULL;
    const tld_json_obj *err = NULL;
    char http[32] = "", code[100] = "", id[100] = "";
    if (ai__cj_parse(body, strlen(body), &o) == 0) err = ai__cj_obj(o, "error");
    const char *type = ai__cj_str(err, "type"), *msg = ai__cj_str(err, "message"), *req = ai__cj_str(o, "request_id");
    const char *c = ai__cj_str(ai__cj_obj(err, "details"), "error_code");
    if (!type) type = "";
    static const struct { int http; const char *type; int st; } map[] = {
        {400, "invalid_request_error", AI_EARG}, {413, "request_too_large", AI_EARG}, {401, "authentication_error", AI_EAUTH},
        {402, "billing_error", AI_EAUTH}, {403, "permission_error", AI_EAUTH}, {404, "not_found_error", AI_ENOMODEL},
        {429, "rate_limit_error", AI_ELIMIT}, {529, "overloaded_error", AI_ELIMIT}};
    int st = AI_EHTTP;
    for (size_t i = 0; i < sizeof map / sizeof map[0]; i++)
        if (status ? status == map[i].http : !strcmp(type, map[i].type)) st = map[i].st;
    if (status) snprintf(http, sizeof http, "HTTP %d%s", status, *type ? " " : "");
    if (c) snprintf(code, sizeof code, ", %.80s", c);
    if (req) snprintf(id, sizeof id, " (request %.80s)", req);
    ai__err_set(e, st, "%s%.60s%s: %.200s%s", http, type, code, msg ? msg : body, id);
    /* a spending limit stays one, and a request that timed out there was worked on */
    if ((c && !strcmp(c, "enforced_spend_limit_reached")) || !strcmp(type, "timeout_error")) e->retry = -1;
    tld_json_obj_free(o);
}

/* The block that the event d is about, or NULL. */
static tld_json_obj *ai__an_block(const tld_json_obj *native, const tld_json_obj *d) {
    const tld_json_arr *content = ai__cj_arr(native, "content");
    long i = ai__cj_count(d, "index");
    return content && i >= 0 && i < content->n ? ai__cj_isobj(content->v[i]) : NULL;
}

/* Hand the text of the block b on, when it is the kind that ai__an_reply joins. 0, or -1 when emit cancels. */
static int ai__an_emit(const tld_json_obj *b, const char *text, ai_text_fn emit, void *emit_arg, ai__err *e) {
    const char *type = ai__cj_str(b, "type");
    if (!emit || !text || !*text || !type || strcmp(type, "text") || !emit(emit_arg, text)) return 0;
    ai__err_set(e, AI_ECANCEL, "cancelled");
    return -1;
}

/* Append text to the member key of the block b. 0 or -1. */
static int ai__an_grow(tld_json_obj *b, const char *key, const char *text) {
    tld_json_val *v = ai__cj_find(b, key);
    if (!v || v->type != TLD_JSON_STR || !v->value.str) {
        if (v) ai__cj_del(b, key);
        return ai__cj_put(&b, TLD_JSTR(key, text));
    }
    return tld_strbuf_append(v->value.str, text) == TLD_OK ? 0 : -1;
}

/* The arguments of a call come as pieces of JSON text, collected under ".json". Put the value they
 * make in their place, or the text itself when it makes none. 0 or -1. */
static int ai__an_finish(tld_json_obj *native) {
    const tld_json_arr *content = ai__cj_arr(native, "content");
    for (int i = 0; content && i < content->n; i++) {
        tld_json_obj *b = ai__cj_isobj(content->v[i]), *args = NULL;
        tld_json_val *v = ai__cj_find(b, ".json");
        if (!v) continue;
        const char *s = ai__cj_text(v);
        if (s && *s) {
            int rc = ai__cj_parse(s, strlen(s), &args);
            const tld_json_val made = {.type = TLD_JSON_OBJ, .value.obj = args};
            if (rc >= 0) rc = ai__cj_set(b, "input", args ? &made : v);
            tld_json_obj_free(args);
            if (rc) return -1;
        }
        ai__cj_del(b, ".json");
    }
    return 0;
}

/* Copy the members of from into the object key of native, or into native itself but for its
 * blocks; those that are null only when it has none. 0 or -1. */
static int ai__an_merge(tld_json_obj *native, const char *key, const tld_json_obj *from) {
    const tld_json_val whole = {.type = TLD_JSON_OBJ, .value.obj = (tld_json_obj *)from};
    tld_json_obj *to = key ? ai__cj_obj(native, key) : native;
    if (!from) return 0;
    if (!to) return ai__cj_set(native, key, &whole);
    for (int i = 0; i < from->n; i++) {
        const char *k = TLD_STR(from->key[i]);
        if ((!key && !strcmp(k, "content")) || (from->v[i]->type == TLD_JSON_NULL && ai__cj_find(to, k))) continue;
        if (ai__cj_set(to, k, from->v[i])) return -1;
    }
    return 0;
}

static int ai__an_event(tld_json_obj **native, const char *event, const char *data, ai_text_fn emit, void *emit_arg,
                        ai__err *e) {
    static const char *const known[] = {"message_start", "content_block_start", "content_block_delta", "message_delta",
                                        "message_stop", "error"};
    size_t k = 0, n = sizeof known / sizeof known[0];
    while (k < n && strcmp(known[k], event)) k++;
    if (k == n) return 0; /* ping, content_block_stop, and what may come later */
    tld_json_obj *d = NULL, *b;
    const char *text;
    int rc = ai__cj_parse(data, strlen(data), &d);
    if (rc) {
        if (rc < 0) ai__err_mem(e);
        else ai__err_set(e, AI_EHTTP, "the event %s of the reply is not JSON", event);
        return -1;
    }
    rc = 0;
    if (k == 5) {
        ai__an_error(0, data, e);
        rc = -1;
    } else if (k == 0) {
        tld_json_obj *m = ai__cj_obj(d, "message");
        const tld_json_arr *content = ai__cj_arr(m, "content");
        if (*native || !content || content->n) {
            ai__err_set(e, AI_EHTTP, "the reply does not start as one");
            rc = -1;
        } else if (tld_json_obj_copy(native, m) != TLD_OK) {
            ai__err_mem(e);
            rc = -1;
        }
    } else if (!*native) {
        ai__err_set(e, AI_EHTTP, "the reply starts with %s", event);
        rc = -1;
    } else if (k == 1) {
        tld_json_arr *content = ai__cj_arr(*native, "content");
        tld_json_val *v = ai__cj_find(d, "content_block");
        if (!ai__cj_isobj(v) || !content || ai__cj_count(d, "index") != content->n) {
            ai__err_set(e, AI_EHTTP, "a block of the reply is out of place");
            rc = -1;
        } else if (ai__cj_push(&content, TLD_JNULL(NULL)) || tld_json_val_copy(content->v[content->n - 1], v) != TLD_OK) {
            ai__err_mem(e);
            rc = -1;
        } else {
            rc = ai__an_emit(v->value.obj, ai__cj_str(v->value.obj, "text"), emit, emit_arg, e);
        }
    } else if (k == 2) {
        const tld_json_obj *delta = ai__cj_obj(d, "delta");
        const char *type = ai__cj_str(delta, "type");
        static const struct { const char *type, *from, *to; } map[] = {{"text_delta", "text", "text"},
                                                                       {"thinking_delta", "thinking", "thinking"},
                                                                       {"signature_delta", "signature", "signature"},
                                                                       {"input_json_delta", "partial_json", ".json"}};
        size_t t = 0;
        while (type && t < 4 && strcmp(map[t].type, type)) t++;
        b = ai__an_block(*native, d);
        text = type && t < 4 ? ai__cj_str(delta, map[t].from) : NULL;
        if (!b || !text) { /* a block that is not whole could not be sent back */
            ai__err_set(e, AI_EHTTP, "the reply has a piece (%.60s) that this version of tld_cloud.h does not know",
                        type ? type : "without a type");
            rc = -1;
        } else {
            if (t == 2) ai__cj_del(b, "signature"); /* comes whole */
            if ((*text || t != 1) && ai__an_grow(b, map[t].to, text)) {
                ai__err_mem(e);
                rc = -1;
            } else if (t == 0) {
                rc = ai__an_emit(b, text, emit, emit_arg, e);
            }
        }
    } else if (k == 3) { /* the counts are running totals, and replace */
        if (ai__an_merge(*native, NULL, ai__cj_obj(d, "delta")) || ai__an_merge(*native, "usage", ai__cj_obj(d, "usage"))) {
            ai__err_mem(e);
            rc = -1;
        }
    } else if (ai__an_finish(*native)) {
        ai__err_mem(e);
        rc = -1;
    } else {
        rc = 1;
    }
    tld_json_obj_free(d);
    return rc;
}

static const ai__provider ai__anthropic = {
    .name = "anthropic",
    .base_url = "https://api.anthropic.com",
    .key_env = "ANTHROPIC_API_KEY",
    .auth_header = "x-api-key",
    .auth_prefix = "",
    .headers = ai__an_headers,
    .retry_header = "x-should-retry",
    .chat_path = "/v1/messages",
    .prices = ai__an_prices,
    .nprices = sizeof ai__an_prices / sizeof ai__an_prices[0],
    .request = ai__an_request,
    .reply = ai__an_reply,
    .event = ai__an_event,
    .error = ai__an_error,
    .batch = NULL, /* not built yet */
};

#undef AI__AN_MAX_TOKENS

/* ---- cloud: requests ---- */

/* Every provider; the only line outside its layer that names one. */
static const ai__provider *const ai__providers[] = {&ai__anthropic};

#define AI__N_PROVIDERS (sizeof ai__providers / sizeof ai__providers[0])

/* What ai_cloud_use set, by provider. A base that is replaced stays until the end, as a request may be
 * using it. */
typedef struct ai__base { struct ai__base *next; char url[64]; } ai__base;
static pthread_mutex_t ai__cloud_mu = PTHREAD_MUTEX_INITIALIZER;
static const char *ai__cloud_base[AI__N_PROVIDERS];
static ai__base *ai__cloud_bases;
static pthread_once_t ai__cloud_once = PTHREAD_ONCE_INIT;

static void ai__cloud_shutdown(void) {
    pthread_mutex_lock(&ai__cloud_mu);
    for (size_t i = 0; i < AI__N_PROVIDERS; i++) ai__cloud_base[i] = NULL;
    while (ai__cloud_bases) {
        ai__base *b = ai__cloud_bases;
        ai__cloud_bases = b->next;
        free(b);
    }
    pthread_mutex_unlock(&ai__cloud_mu);
}
static void ai__cloud_init(void) { atexit(ai__cloud_shutdown); }

/* A stream on its way from ai__sse to the provider's translator. */
typedef struct {
    const ai__cloud *c;
    tld_json_obj *native;
    ai_text_fn emit;
    void *emit_arg;
    int complete;
    ai__err e;               /* why the translator stopped */
} ai__cloud_stream;

static int ai__cloud_event(void *arg, const char *event, const char *data) {
    ai__cloud_stream *s = arg;
    int rc = s->c->p->event(&s->native, event, data, s->emit, s->emit_arg, &s->e);
    s->complete = rc == 1;
    return rc;
}

/* The neutral reply as JSON text, malloc'd: a->message, or *e when that is NULL; with the
 * counts of *a, and the cost when it is known. NULL without memory. */
static char *ai__cloud_reply(const ai__answer *a, ai_f cost, const ai__err *e) {
    static const struct { int st; const char *reason; } map[] = {
        {AI_EARG, "argument"}, {AI_ENOMODEL, "no_model"}, {AI_ENOSERVER, "unreachable"}, {AI_EAUTH, "auth"},
        {AI_ELIMIT, "limit"}, {AI_EREFUSED, "refused"}, {AI_ELENGTH, "length"}};
    tld_json_obj *o = NULL, *use = NULL;
    tld_strbuf *b = NULL;
    char *out = NULL;
    int bad = 0;
    if (a->message) {
        const tld_json_val v = {.type = TLD_JSON_OBJ, .value.obj = a->message};
        bad = tld_json_obj_alloc(&o) != TLD_OK || ai__cj_set(o, "message", &v);
    } else {
        bad = ai__cj_put(&o, TLD_JSTR("error", e->msg));
        for (size_t i = 0; i < sizeof map / sizeof map[0] && !bad; i++)
            if (map[i].st == e->status) bad = ai__cj_put(&o, TLD_JSTR("reason", map[i].reason));
    }
    if (!bad && a->has_usage) {
        const ai__used *u = &a->usage;
        bad = ai__cj_put(&o, TLD_JINT("prompt_eval_count", u->input + u->cache_read + u->cache_write + u->cache_write_long)) ||
              ai__cj_put(&o, TLD_JINT("eval_count", u->output)) ||
              ai__cj_put(&use, TLD_JINT("cache_read_tokens", u->cache_read)) ||
              ai__cj_put(&use, TLD_JINT("cache_write_tokens", u->cache_write + u->cache_write_long)) ||
              (cost.set && ai__cj_put(&use, TLD_JNUM("cost_usd", cost.v)));
        if (!bad) {
            bad = ai__cj_put(&o, TLD_JOBJ("usage", use));
            use = NULL;
        }
    }
    if (!bad && tld_strbuf_alloc(&b, 1024) == TLD_OK && tld_json_dump(o, b, TLD_JSON_COMPACT) == TLD_OK)
        out = strdup(TLD_STR(b));
    tld_strbuf_free(b);
    tld_json_obj_free(use);
    tld_json_obj_free(o);
    return out;
}

/* Answer the chat request body through c: *a, or TLD_FAIL with *e, and then *a may still have
 * what it used. *cost is set when the provider's reply was complete, so that its counts are
 * all there is to pay, and the model has a price. */
static int ai__cloud_chat(const ai__cloud *c, const char *body, double deadline, ai_text_fn emit, void *emit_arg,
                          ai__answer *a, ai_f *cost, ai__err *e) {
    tld_json_obj *in = NULL, *native = NULL;
    tld_strbuf *text = NULL;
    ai__cloud_stream st = {.c = c, .emit = emit, .emit_arg = emit_arg};
    ai__sse sse = {.fn = ai__cloud_event, .arg = &st};
    ai__http_res r = {0};
    int rc = ai__cj_parse(body, strlen(body), &in);
    const char *model = ai__cj_str(in, "model");
    if (rc || !model) {
        rc = rc < 0 ? ai__err_mem(e) : ai__err_set(e, AI_EARG, "the request is not JSON or names no model");
        goto done;
    }
    const char *slash = strchr(model, '/');
    const ai__ask_info q = {.model = slash ? slash + 1 : model, .has_format = ai__cj_find(in, "format") != NULL};
    if (!*q.model) {
        rc = ai__err_set(e, AI_ENOMODEL, "no model named after \"%.40s\"", model);
        goto done;
    }
    if ((rc = c->p->request(in, &q, 1, &native, e)) != TLD_OK) goto done;
    if (tld_strbuf_alloc(&text, 4096) != TLD_OK || tld_json_dump(native, text, TLD_JSON_COMPACT) != TLD_OK) {
        rc = ai__err_mem(e);
        goto done;
    }
    /* Every reply is streamed, wanted or not: a long one would otherwise leave the
     * connection silent for minutes, and there is one way to read a reply. */
    ai__http_req h = {.method = "POST", .body = TLD_STR(text), .nbody = (size_t)text->len, .deadline = deadline,
                      .line = ai__sse_line, .arg = &sse};
    rc = ai__cloud_http(c, c->p->chat_path, &h, &r, e);
    if (rc == TLD_OK && !st.complete)
        rc = sse.nomem ? ai__err_mem(e)
             : st.e.status ? (*e = st.e, TLD_FAIL)
                           : ai__err_set(e, AI_EHTTP, "the reply ended before it was complete; it may be charged for");
    if (rc == TLD_OK) rc = c->p->reply(st.native, &q, a, e);
    else if (st.native) { /* what was used so far */
        ai__err ignored = {0};
        c->p->reply(st.native, &q, a, &ignored);
        tld_json_obj_free(a->message);
        a->message = NULL;
    }
    if (a->has_usage && st.complete) *cost = ai__price(c->p->prices, c->p->nprices, model, &a->usage);
done:
    ai__sse_free(&sse);
    tld_strbuf_free(r.body);
    tld_strbuf_free(text);
    tld_json_obj_free(st.native);
    tld_json_obj_free(native);
    tld_json_obj_free(in);
    return rc;
}

/* The ai_send_fn of every provider; arg is its entry in ai__providers. */
static int ai__cloud_send(void *arg, const char *method, const char *path, const char *body, double timeout,
                          ai_text_fn emit, void *emit_arg, int *status, char **reply) {
    size_t i = (size_t)((const ai__provider *const *)arg - ai__providers);
    ai__cloud c = {.p = ai__providers[i]};
    ai__answer a = {0};
    ai__err e = {0};
    ai_f cost = {0, 0};
    int rc;
    double deadline = ai__cloud_now() + timeout;
    (void)method;
    pthread_mutex_lock(&ai__cloud_mu);
    c.base = ai__cloud_base[i] ? ai__cloud_base[i] : c.p->base_url;
    pthread_mutex_unlock(&ai__cloud_mu);
    if (strcmp(path, "/api/chat")) {
        int embed = !strcmp(path, "/api/embed");
        rc = ai__err_set(&e, AI_EARG, "no %s models here: name a local one in .model or %s",
                         embed ? "embedding" : "decision", embed ? "TLD_AI_EMBEDDER" : "TLD_AI_DECIDER");
    } else {
        rc = ai__cloud_chat(&c, body, deadline, emit, emit_arg, &a, &cost, &e);
    }
    *reply = ai__cloud_reply(&a, cost, &e);
    *status = rc == TLD_OK ? 200 : e.status == AI_ECANCEL ? 499 : 500;
    tld_json_obj_free(a.message);
    return *reply ? 0 : 1;
}

int ai_cloud_use(const char *name, const ai_cloud_config *c) {
    const char *base = c ? c->base_url : NULL;
    size_t i = 0;
    ai__set_error(AI_OK, "%s", "");
    while (name && i < AI__N_PROVIDERS && strcmp(ai__providers[i]->name, name)) i++;
    if (!name || i == AI__N_PROVIDERS) {
        ai__set_error(AI_EARG, "ai_cloud_use: no provider \"%.40s\"", name ? name : "(null)");
        return TLD_FAIL;
    }
    const char *host = base ? strstr(base, "://") : NULL;
    if (base && (!ai__loopback(base) || strchr(host + 3, '/') || strlen(base) >= sizeof ((ai__base *)0)->url)) {
        ai__set_error(AI_EARG, "ai_cloud_use: base_url is for tests on this machine, as http://127.0.0.1:8080, "
                               "not \"%.100s\"", base);
        return TLD_FAIL;
    }
    pthread_once(&ai__cloud_once, ai__cloud_init);
    pthread_mutex_lock(&ai__cloud_mu);
    ai__base *b = ai__cloud_bases;
    while (base && b && strcmp(b->url, base)) b = b->next;
    if (base && !b && (b = malloc(sizeof *b))) {
        snprintf(b->url, sizeof b->url, "%s", base);
        b->next = ai__cloud_bases;
        ai__cloud_bases = b;
    }
    if (!base || b) ai__cloud_base[i] = base ? b->url : NULL;
    pthread_mutex_unlock(&ai__cloud_mu);
    if (base && !b) {
        ai__set_error(AI_ENOMEM, "out of memory");
        return TLD_FAIL;
    }
    return ai_backend(name, ai__cloud_send, (void *)&ai__providers[i]);
}

#undef AI__HTTP_IDLE
#undef AI__HTTP_MAX
#undef AI__HTTP_MAX_ERROR
#undef AI__KEYS
#undef AI__KEY_CMD
#undef AI__KEY_MAX
#undef AI__KEY_WAIT
#undef AI__N_PROVIDERS

#endif /* TLD__CLOUD_IMPLEMENTED */
#endif /* TLD_CLOUD_IMPLEMENTATION */

/*
MIT License

Copyright (c) 2026 Timo Lassmann

Permission is hereby granted, free of charge, to any person obtaining a copy of this
software and associated documentation files (the "Software"), to deal in the Software
without restriction, including without limitation the rights to use, copy, modify, merge,
publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons
to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or
substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED,
INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR
PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE
FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
DEALINGS IN THE SOFTWARE.
*/
