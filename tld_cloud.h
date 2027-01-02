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
 *                     recent models refuse. ai_last()->thinking is then a summary. For Claude
 *                     Opus 4.5 a level is the effort alone, without thinking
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
 *     export TLD_AI_KEY_CMD='security find-generic-password -s "$TLD_AI_KEY_FOR" -w'
 *
 *   The command finds the provider's name, "anthropic", in TLD_AI_KEY_FOR. It is asked for the key of
 *   every provider that has no variable set, so let it use that name: one that always prints the
 *   same key gives it to all of them. It has 60 s. No key, or one that the provider refuses, is
 *   AI_EAUTH. There is no function that takes a key, so that none ends up in source code.
 *
 *   An Anthropic key that is scoped to the organization, not to one workspace, needs the workspace
 *   to use in ANTHROPIC_WORKSPACE_ID ("wrkspc_..."), which goes with every request. Without it, or
 *   with a wrong one, a request is AI_EAUTH. Leave it unset for other keys.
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
 * BATCHES
 *   Work that can wait costs half in a batch: many text and struct requests sent at once and
 *   answered within 24 hours, most within one. The requests, and later their answers, are kept in a
 *   batch file, so the program can end meanwhile:
 *
 *     ai_batch *b = ai_batch_open("reviews.batch");
 *     if (!b) return 1;
 *     const ai_opts *o = AI_OPTS(.model = "anthropic/claude-opus-5-6");
 *     const char *text[] = {"Arrived broken.", "Works as described."};
 *     int n = 2, id[2];
 *     for (int i = 0; i < n; i++) id[i] = ai_batch_text(b, o, "Summarise this review: %s", text[i]);
 *     ai_batch_counts c;
 *     if (ai_batch_submit(b) != TLD_OK || ai_batch_wait(b, 3600, &c) != TLD_OK)
 *         fprintf(stderr, "%s\n", ai_error());               // run it again later
 *     for (int i = 0; i < n; i++) {
 *         const char *s = ai_batch_get(b, id[i]);
 *         printf("%d: %s\n", i, s ? s : ai_error());
 *     }
 *     ai_batch_close(b);
 *
 *   Such a program is right as it is when it runs again, after an hour or a crash: the file
 *   knows each request, which gets the same number as before and is not sent twice. One that
 *   only collects opens the file and needs no requests: the numbers go from 0 to c.total - 1.
 *
 *   An answer also goes into TLD_AI_DB, under the key of the ordinary call: the same ai_text_with or
 *   ai_fill_with then replays it, at no cost. A request that the cache has already is not
 *   sent. What becomes of a request:
 *
 *     an answer      ai_batch_get, ai_batch_get_fill. It is paid for at the batch price
 *     a misfit       an answer that does not fit its struct: ai_batch_get_fill says so
 *                    (AI_ESCHEMA, AI_EPARSE). It is paid for and in the cache, where the next
 *                    ai_fill_with finds it, and then asks again, at the full price
 *     refused,       AI_EREFUSED, AI_ELENGTH. Paid for, not in the cache
 *     cut off
 *     an error       the request was not valid (AI_EARG) or the provider failed. Not paid for
 *     expired        AI_EHTTP: the provider did not come to it within 24 hours. Not paid for
 *     cancelled      AI_ECANCEL, after ai_batch_cancel. Not paid for
 *
 *   No request is sent a second time by itself; ai_batch_again queues one again. The provider
 *   checks the requests of a batch only when it works on them, so try one with
 *   ai_text_with first: a mistake in the options then does not come back a thousand times.
 *
 *   When the connection breaks while a batch is sent, or the program is killed there, nobody
 *   knows at first whether the provider has it. The requests are then "unknown": they are not sent
 *   again until ai_batch_collect, _wait or _submit has found out, from the list of the provider's
 *   batches, that it has none of them. That takes at least 10 minutes from the time when the
 *   attempt would have ended by TLD_AI_TIMEOUT.
 *
 *   Limits. There is a second payment if the batch file is deleted before its answers are
 *   collected, if two files have the same request, or if the key meanwhile changes to one of another
 *   workspace, which cannot see the batch, or if the clock of this machine is moved by more than a day after
 *   an interrupted submission. The answers can be fetched for 29 days. The batch
 *   file holds prompts and answers, and no key; only its owner can read it. It belongs on a local disk, and
 *   while one process has it open no other can. It is read into memory whole. Conversations
 *   and .on_text are not for batches. Prompts that share a long .system are cheaper still with
 *   .prompt_cache = "1h"; the provider does not promise that a batch finds it in its cache.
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
 *     AI_ELIMIT     a rate or spending limit, also one you set yourself, or the provider is overloaded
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
                               "...-20261021" or "...-2026-10-21", too, unless that has rows
                               of its own */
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

/* ---- batches ------------------------------------------------------------------------ */

/* Requests that are answered later, at half the price; see BATCHES above. Use one from one thread
 * at a time, and not in a child process. The functions set ai_status() and ai_error() as
 * the ai calls do. */
typedef struct ai_batch ai_batch;

/* Where the requests of a batch file are. Each is in one of the first five. */
typedef struct {
    int queued;             /* not sent yet: ai_batch_submit */
    int sent;               /* the provider has them */
    int unknown;            /* it may have them: a submission was interrupted */
    int done;               /* answered */
    int failed;             /* ended without an answer: ai_batch_get says why */
    int total;
    ai_f cost;              /* dollars, estimated, of all that came back so far; not set when a part
                               of it is not known */
} ai_batch_counts;

/* Open the batch file at path, which is made when it is not there. NULL with AI_EIO when it cannot be
 * read, written or locked (another process has it open), AI_EPARSE when it is damaged, AI_EARG when it
 * is another kind of file, AI_ENOMEM. It needs no key and sends nothing. */
TLD_API ai_batch *ai_batch_open(const char *path);

/* Close the file and free b; NULL is ignored. Batches that were sent go on at the provider. */
TLD_API void ai_batch_close(ai_batch *b);

/* Queue the request that ai_text_with(o, fmt, ...) would send; fmt is a string literal. Returns its number,
 * from 0, or -1. Nothing is sent. The same request again is another one, as it is for ai_text_with;
 * but one that the file has from before, and that was not asked for since it was opened, is
 * that one. A request with an answer in TLD_AI_DB is done at once, unless .fresh is set.
 *
 * The model has to be one of a provider with batches, and ai_cloud_use to have been called for it. That, .on_text
 * and options that the provider does not take are AI_EARG. */
TLD_API int ai_batch_text(ai_batch *b, const ai_opts *o, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
#define ai_batch_text(b, o, ...) (AI__LITERAL(__VA_ARGS__), (ai_batch_text)((b), (o), __VA_ARGS__))

/* The same for ai_fill_with: ai_batch_fill(b, o, T, fmt, ...) asks for a struct T, made with AI_STRUCT.
 *
 *   #define BUG(X) X(str, title, "One line") X(num, risk, "0 to 1")
 *   AI_STRUCT(bug, BUG)
 *   ai_batch *b = ai_batch_open("bugs.batch");
 *   const ai_opts *o = AI_OPTS(.model = "anthropic/claude-haiku-5-5");
 *   int i = ai_batch_fill(b, o, bug, "Read: %s", "It crashes on start.");
 *   struct bug s;
 *   if (ai_batch_submit(b) == TLD_OK && ai_batch_wait(b, 600, NULL) == TLD_OK &&
 *       ai_batch_get_fill(b, i, &s, bug) == TLD_OK)
 *       printf("%s, risk %.1f\n", s.title, s.risk);
 *   ai_batch_close(b);
 */
#define ai_batch_fill(b, o, T, ...) \
    (AI__LITERAL(__VA_ARGS__), ai__batch_fill((b), (o), T##__type(), __VA_ARGS__))

/* Send everything that is queued, in as many batches as the provider's limits ask for. TLD_OK also when
 * there is nothing to send. TLD_FAIL: what was not sent is still queued, or unknown when the
 * connection broke at the wrong moment; ai_error() says which. */
TLD_API int ai_batch_submit(ai_batch *b);

/* Ask the provider once and fetch the answers that are ready. *n (may be NULL) is set in any case. TLD_OK when
 * the asking worked, also when nothing was ready. Each answer is counted in ai_total() by the
 * process that fetches it, once. */
TLD_API int ai_batch_collect(ai_batch *b, ai_batch_counts *n);

/* Collect again and again, after 1 s and then less often, up to once a minute, until no request is sent or
 * unknown. TLD_FAIL when that is not so after that many seconds (AI_EHTTP, or the last error), or when
 * the rest is queued only (AI_EARG). Networks that fail meanwhile are waited out. The work goes on all the
 * same: wait again, also in another process. */
TLD_API int ai_batch_wait(ai_batch *b, double seconds, ai_batch_counts *n);

/* The answer to request i: its text, in library memory as from ai_text (of a struct request its JSON
 * text). NULL when it ended without one, with the status that the ordinary call would have, or has
 * no answer yet (AI_EARG). ai_last() then has its tokens and what it cost. */
TLD_API const char *ai_batch_get(ai_batch *b, int i);

/* ai_batch_get_fill(b, i, &s, T): fill s, a struct T, from the answer to request i, as ai_fill_with does.
 * TLD_OK, or TLD_FAIL and s is zeroed: also for an answer that does not fit, and for a request that
 * did not ask for a T (AI_EARG). */
#define ai_batch_get_fill(b, i, out, T) ai__batch_get_fill((b), (i), AI__CHECK(out, T), T##__type())

/* Queue request i again after it ended, because it failed or its answer is no use. An answer that was
 * paid for stays paid for. TLD_OK, or TLD_FAIL with AI_EARG while it has not ended. */
TLD_API int ai_batch_again(ai_batch *b, int i);

/* Ask the provider to stop working on what was sent. What it has begun still comes, and is paid for, so go
 * on with ai_batch_wait. TLD_FAIL with AI_EARG when a batch is unknown, and the others are cancelled. */
TLD_API int ai_batch_cancel(ai_batch *b);

/* internals used by the macros */
TLD_API int ai__batch_fill(ai_batch *b, const ai_opts *o, const ai_type *t, const char *fmt, ...)
    __attribute__((format(printf, 4, 5)));
TLD_API int ai__batch_get_fill(ai_batch *b, int i, void *out, const ai_type *t);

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
 *   batches    the batch file, and what is sent, settled and collected by it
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
#include <sys/file.h>
#include <sys/stat.h>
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

/* A number, whole or not, or none. */
static double ai__cj_num(const tld_json_obj *o, const char *key, double none) {
    tld_json_val *v = ai__cj_find(o, key);
    return !v ? none : v->type == TLD_JSON_INT ? v->value.i_num : v->type == TLD_JSON_DBL ? v->value.d_num : none;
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
    const char *const *headers, *const *more;    /* "name: value", NULL at the end; or NULL */
    const char *auth_header, *auth_prefix;       /* the header that carries the key */
    const ai__secret *key;                       /* NULL: none is sent */
    const char *retry_header;                    /* a header that says true or false, or NULL */
    double deadline;         /* on ai__cloud_now's clock */
    double idle;             /* give up after so many seconds without a byte; 0: wait for the deadline */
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
    int64_t ahead;           /* seconds that the clock here is ahead of the server's, 0 when it does not say */
    tld_strbuf *body;        /* whole; of a 200 only when there was no line */
    char why[256];
} ai__http_res;

#define AI__HTTP_MAX (512 << 20)     /* bytes of a reply or of one of its lines */
#define AI__HTTP_MAX_ERROR (1 << 20) /* bytes kept of a reply that is not a 200 */
#define AI__HTTP_KEY 16              /* bytes of a key that is taken out of the lines of a 200 too */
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

static int ai__http_has(const char *s, size_t n, const ai__secret *key) {
    for (const char *p = s, *end = s + n; (size_t)(end - p) >= key->n && (p = memchr(p, key->s[0], (size_t)(end - p) - key->n + 1)); p++)
        if (!memcmp(p, key->s, key->n)) return 1;
    return 0;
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

static int ai__http_line(ai__http_io *io, const char *s, size_t n) {
    char *clean = NULL;
    if (n && s[n - 1] == '\r') n--;
    /* a shorter one, as a test server may take, could be a word of an answer */
    if (io->q->key && io->q->key->n >= AI__HTTP_KEY && ai__http_has(s, n, io->q->key)) {
        if (!(clean = malloc(n + 1))) return io->end = -2;
        memcpy(clean, s, n);
        n = ai__http_redact(clean, n, io->q->key);
        s = clean;
    }
    io->end = io->q->line(io->q->arg, s, n);
    free(clean);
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
        io->r->ahead = 0;
    } else if (ai__http_header_is(s, n, "retry-after", v, sizeof v)) {
        char *stop;
        double d = strtod(v, &stop);
        if (stop != v && !*stop && isfinite(d) && d >= 0) io->r->retry_after = d; /* not a date */
    } else if (ai__http_header_is(s, n, "date", v, sizeof v)) {
        time_t t = curl_getdate(v, NULL);
        if (t != (time_t)-1) io->r->ahead = (int64_t)time(NULL) - (int64_t)t;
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

/* The headers of q, or NULL without memory. The last one holds the key. */
static struct curl_slist *ai__http_headers(const ai__http_req *q) {
    struct curl_slist *l = NULL, *m;
    char type[128];
    snprintf(type, sizeof type, "Content-Type: %s", q->content_type ? q->content_type : "application/json");
    if (!(l = curl_slist_append(NULL, type))) return NULL;
    if (!(m = curl_slist_append(l, "Expect:"))) goto fail; /* a large body goes out at once */
    for (const char *const *h = q->headers; h && *h; h++)
        if (!(m = curl_slist_append(l, *h))) goto fail;
    for (const char *const *h = q->more; h && *h; h++)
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
    if (q->idle > 0) {
        AI__SET(CURLOPT_LOW_SPEED_LIMIT, 1L);
        AI__SET(CURLOPT_LOW_SPEED_TIME, (long)TLD_MIN(q->idle, 1e6) + 1);
    }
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
static pthread_cond_t ai__key_cv = PTHREAD_COND_INITIALIZER; /* a reader is done */
static struct {
    const char *name;        /* the provider's; static */
    ai__secret key;
    pid_t reader;            /* the process of the thread that reads it now, or 0 */
    unsigned failed;         /* ai__key_reads after the last failure */
    char why[200];           /* the last failure, "" after a success */
} ai__keys[AI__KEYS];
static atomic_uint ai__key_reads;    /* attempts to read a key that are over */
static unsigned ai__key_forgets;     /* calls of ai_cloud_forget_keys */
static pthread_once_t ai__key_once = PTHREAD_ONCE_INIT;

void ai_cloud_forget_keys(void) {
    pthread_mutex_lock(&ai__key_mu);
    ai__key_forgets++;
    for (int i = 0; i < AI__KEYS; i++) ai__secret_wipe(&ai__keys[i].key);
    pthread_mutex_unlock(&ai__key_mu);
}

/* At exit. In a child process the mutex can be locked for ever, by a thread that only its parent has. */
static pid_t ai__key_pid;
static void ai__key_shutdown(void) {
    if (ai__key_pid == getpid()) {
        ai_cloud_forget_keys();
    } else if (!pthread_mutex_trylock(&ai__key_mu)) {
        for (int i = 0; i < AI__KEYS; i++) ai__secret_wipe(&ai__keys[i].key);
        pthread_mutex_unlock(&ai__key_mu);
    }
}
static void ai__key_init(void) {
    ai__key_pid = getpid();
    atexit(ai__key_shutdown);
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

/* The key of the provider name from the variable env or the command, in *key, or none and the reason in why. */
static void ai__key_read(const char *name, const char *env, double end, ai__secret *key, char *why, size_t nwhy) {
    const char *v = getenv(env), *cmd = getenv(AI__KEY_CMD), *from = env;
    if (v && *v) {
        if (ai__secret_copy(key, v, strlen(v))) snprintf(why, nwhy, "out of memory");
    } else if (cmd && *cmd) {
        from = "the output of " AI__KEY_CMD;
        ai__key_run(cmd, name, TLD_MIN(end, ai__cloud_now() + AI__KEY_WAIT), key, why, nwhy);
    } else {
        snprintf(why, nwhy, "no key: set %s, or " AI__KEY_CMD " to a command that prints it", env);
    }
    if (key->s && !ai__key_valid(key)) {
        ai__secret_wipe(key);
        snprintf(why, nwhy, "%s is not a key: it has a space, a line end or another character that no key has", from);
    }
}

/* A copy of the key of the provider name, whose variable is env, in *out, which the caller
 * wipes. end bounds the command. TLD_OK, or TLD_FAIL with AI_EAUTH. The mutex is not held while the
 * command runs, which may take a minute: the program can end meanwhile, or forget its keys. */
static int ai__key_get(const char *name, const char *env, double end, ai__secret *out, ai__err *e) {
    int i = 0, nomem = 0;
    ai__secret key = {0};
    char why[sizeof ai__keys[0].why] = "";
    unsigned seen = atomic_load(&ai__key_reads);
    pthread_once(&ai__key_once, ai__key_init);
    pthread_mutex_lock(&ai__key_mu);
    while (i < AI__KEYS - 1 && ai__keys[i].name && strcmp(ai__keys[i].name, name)) i++;
    ai__keys[i].name = name;
    /* in a child process nobody reads what a thread of its parent was reading */
    while (ai__keys[i].reader && ai__keys[i].reader == getpid()) pthread_cond_wait(&ai__key_cv, &ai__key_mu);
    /* threads that waited while another one ran the command share its failure */
    if (!ai__keys[i].key.s && !(ai__keys[i].why[0] && (int)(ai__keys[i].failed - seen) > 0)) {
        unsigned forgets = ai__key_forgets;
        ai__keys[i].reader = getpid();
        pthread_mutex_unlock(&ai__key_mu);
        ai__key_read(name, env, end, &key, why, sizeof why);
        pthread_mutex_lock(&ai__key_mu);
        ai__keys[i].reader = 0;
        ai__keys[i].failed = atomic_fetch_add(&ai__key_reads, 1) + 1;
        memcpy(ai__keys[i].why, why, sizeof why);
        /* one that was to be forgotten meanwhile is for this request only */
        if (key.s && forgets == ai__key_forgets) nomem = ai__secret_copy(&ai__keys[i].key, key.s, key.n);
        pthread_cond_broadcast(&ai__key_cv);
    } else if (ai__keys[i].key.s) {
        nomem = ai__secret_copy(&key, ai__keys[i].key.s, ai__keys[i].key.n);
    } else {
        memcpy(why, ai__keys[i].why, sizeof why);
    }
    pthread_mutex_unlock(&ai__key_mu);
    if (nomem || !key.s) {
        ai__secret_wipe(&key);
        return nomem ? ai__err_mem(e) : ai__err_set(e, AI_EAUTH, "%s", why);
    }
    *out = key;
    return TLD_OK;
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

/* The length of the name without its date when model, n bytes, is NAME-YYYYMMDD or NAME-YYYY-MM-DD, else 0. */
static size_t ai__price_dated(const char *model, size_t n) {
    static const char *const how[] = {"-dddddddd", "-dddd-dd-dd"};
    for (size_t k = 0; k < sizeof how / sizeof how[0]; k++) {
        size_t m = strlen(how[k]), i = 0;
        if (n <= m) continue;
        while (i < m && (how[k][i] == 'd' ? isdigit((unsigned char)model[n - m + i]) : model[n - m + i] == '-')) i++;
        if (i == m) return n - m;
    }
    return 0;
}

/* The cost of *u for model, its full name, in dollars by the program's rows or else the nt built-in
 * ones at t. Not set when it has no price. */
static ai_f ai__price(const ai_price *t, int nt, const char *model, const ai__used *u) {
    const ai_f unknown = {0, 0};
    long prompt = u->input + u->cache_read + u->cache_write + u->cache_write_long;
    size_t n = strlen(model), dated = ai__price_dated(model, n);
    ai_price r = {0};
    if (u->cost.set) return u->cost;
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
typedef struct {
    const ai__provider *p;
    const char *base;
    double timeout;                  /* seconds for a request, for the batch operations */
} ai__cloud;

/* Requests in batches. Each operation makes its requests with ai__cloud_http, within c->timeout, and
 * returns TLD_OK or TLD_FAIL with *e, whose retry is -1 when asking again is no use. The id of a batch
 * is checked with ai__batch_id_ok before it becomes part of an address. */
typedef struct { const char *id; const char *native; size_t n; } ai__batch_item; /* JSON text, n bytes */
typedef struct {
    int ended;                       /* the results are there */
    int gone;                        /* they were, and are not any more */
} ai__batch_state;
/* kind: 0 a native reply, 1 an error body, 2 expired, 3 cancelled. Non-zero: stop. */
typedef int (*ai__batch_result_fn)(void *arg, const char *id, int kind, const tld_json_obj *native);
typedef struct {
    int max_requests;
    size_t max_bytes;                /* of the native requests, with AI__BATCH_ITEM bytes for each */
    double keep;                     /* seconds for which results can be fetched */
    /* Make a batch, within so many seconds. On failure *sent is 1 when it may have been made all the same. */
    int (*submit)(const ai__cloud *c, const ai__batch_item *it, int n, double seconds, char id[128], int *sent, ai__err *e);
    int (*state)(const ai__cloud *c, const char *id, ai__batch_state *s, ai__err *e);
    /* Hand each result to fn, in any order. What cannot be read is left out. */
    int (*results)(const ai__cloud *c, const char *id, ai__batch_result_fn fn, void *arg, ai__err *e);
    /* Look for the batch of n requests whose ids start with nonce, made between from and to (as of
     * time() here; what the provider's clock differs is for find to know): 1 and its id, 0 the provider has
     * none, 2 it cannot be told yet, -1 with *e */
    int (*find)(const ai__cloud *c, const char *nonce, int n, int64_t from, int64_t to, char id[128], ai__err *e);
    int (*cancel)(const ai__cloud *c, const char *id, ai__err *e);
} ai__batch_ops;
#define AI__BATCH_ITEM 128           /* more than an id and the text around a request */

#define AI__ENV_HEADERS 2
typedef struct { const char *env, *name; } ai__env_header; /* the value of the variable env as the header name */

/* A provider. Neutral is the format of ai_send_fn in tld.h, native the provider's own. */
struct ai__provider {
    const char *name;                /* the prefix of its models, and the "by" of its carry */
    const char *base_url;
    const char *key_env;             /* the variable that holds the key */
    const char *auth_header, *auth_prefix;
    const char *const *headers;      /* sent with every request; NULL at the end */
    const ai__env_header *env_headers; /* sent when their variable is set; at most AI__ENV_HEADERS, or NULL */
    int nenv_headers;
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

/* For the error the request q failed with: what the provider says, or what the network did. */
static void ai__cloud_why(const ai__cloud *c, const ai__http_req *q, const ai__http_res *r, double waited, ai__err *e) {
    const char *paid = q->body ? "; it may be charged for" : "";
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
        ai__err_set(e, AI_EHTTP, "no complete reply within %.0f s (TLD_AI_TIMEOUT)%s", waited, paid);
    } else {
        ai__err_set(e, AI_EHTTP, "the connection broke before the reply was complete (%.200s)%s", r->why, paid);
    }
}

/* The headers of p that come from variables, as lines in text and a list of them in more. */
static int ai__cloud_env(const ai__provider *p, char text[AI__ENV_HEADERS][256], const char *more[AI__ENV_HEADERS + 1], ai__err *e) {
    int n = 0;
    for (int i = 0; i < p->nenv_headers && n < AI__ENV_HEADERS; i++) {
        const char *v = getenv(p->env_headers[i].env);
        if (!v || !*v) continue;
        int len = snprintf(text[n], 256, "%s: %s", p->env_headers[i].name, v);
        for (const char *c = v; *c; c++) len = *c <= ' ' || *c > '~' ? 256 : len; /* nor may it end the line */
        if (len < 0 || len >= 256)
            return ai__err_set(e, AI_EARG, "%s is too long, or has a space, a line end or another character that it cannot have", p->env_headers[i].env);
        more[n] = text[n];
        n++;
    }
    more[n] = NULL;
    return TLD_OK;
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
    char text[AI__ENV_HEADERS][256];
    const char *more[AI__ENV_HEADERS + 1];
    int rc = TLD_FAIL;
    *r = (ai__http_res){0};
    if (!url) return ai__err_mem(e);
    snprintf(url, nu, "%s%s", c->base, path);
    if (ai__cloud_env(p, text, more, e) != TLD_OK) goto done;
    if (ai__key_get(p->name, p->key_env, q->deadline, &key, e) != TLD_OK) goto done;
    q->url = url;
    q->headers = p->headers;
    q->more = more;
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
        ai__cloud_why(c, q, r, ai__cloud_now() - t0, e);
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
    q->more = NULL;
    q->key = NULL;
    return rc;
}

/* Whether a request with *r that failed may have made something all the same. Not when it was not sent
 * or was refused with a complete reply. */
static int ai__cloud_unsure(const ai__http_res *r) {
    return r->status ? (r->status < 400 || r->status >= 500 || r->status == 408) && r->status != 529 : r->sent;
}

/* Whether id, which the provider or the batch file gave, is one that an address can hold. */
static int ai__batch_id_ok(const char *id) {
    size_t n = id ? strlen(id) : 0;
    for (size_t i = 0; i < n; i++)
        if (!isalnum((unsigned char)id[i]) && id[i] != '_' && id[i] != '-') return 0;
    return n > 0 && n < 128;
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
/* a key that is scoped to the organization works in several workspaces, and each request names one */
#define AI__AN_WORKSPACE "ANTHROPIC_WORKSPACE_ID"
static const ai__env_header ai__an_env_headers[] = {{AI__AN_WORKSPACE, "anthropic-workspace-id"}};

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
    /* https://platform.claude.com/docs/en/build-with-claude/effort: the one model with effort and without adaptive thinking */
    if (effort && !strncmp(q->model, "claude-opus-4-5", 15)) thinks = -1;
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
    int rc = ai__cj_parse(body, strlen(body), &o);
    if (rc < 0 && !status) { /* only the body says what it was, and a batch keeps it for good */
        ai__err_mem(e);
        return;
    }
    if (rc == 0) err = ai__cj_obj(o, "error");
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
    /* two kinds that only the message tells from a mistake in the request:
     * https://platform.claude.com/docs/en/api/rate-limits and .../docs/en/manage-claude/api-keys */
    int spent = msg && !strcmp(type, "invalid_request_error") && !strncmp(msg, "You have reached your specified ", 32) && strstr(msg, "usage limits");
    int where = msg && (!strncmp(msg, "This API key is not scoped to a workspace", 41) || !strncmp(msg, "anthropic-workspace-id header", 29) ||
                        !strncmp(msg, "Workspace `", 11));
    if (spent) st = AI_ELIMIT;
    if (where) st = AI_EAUTH;
    if (status) snprintf(http, sizeof http, "HTTP %d%s", status, *type ? " " : "");
    if (c) snprintf(code, sizeof code, ", %.80s", c);
    if (req) snprintf(id, sizeof id, " (request %.80s)", req);
    ai__err_set(e, st, "%s%.60s%s: %.200s%s%s", http, type, code, msg ? msg : body, where ? "; the workspace comes from " AI__AN_WORKSPACE : "", id);
    /* a spending limit stays one, and a request that timed out there was worked on */
    if (spent || (c && !strcmp(c, "enforced_spend_limit_reached")) || !strcmp(type, "timeout_error")) e->retry = -1;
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

/* Message Batches: https://platform.claude.com/docs/en/build-with-claude/batch-processing */

#define AI__AN_BATCHES "/v1/messages/batches"

static int ai__an_batch_submit(const ai__cloud *c, const ai__batch_item *it, int n, double seconds, char id[128], int *sent,
                              ai__err *e) {
    static const char head[] = "{\"requests\":[", mid[] = ",\"params\":", tail[] = "]}";
    size_t size = sizeof head + sizeof tail, at = 0;
    tld_json_obj *o = NULL;
    ai__http_res r;
    *sent = 0;
    for (int i = 0; i < n; i++) size += it[i].n + AI__BATCH_ITEM;
    char *body = malloc(size);
    if (!body) return ai__err_mem(e);
    at += (size_t)snprintf(body, size, "%s", head);
    for (int i = 0; i < n; i++) {
        at += (size_t)snprintf(body + at, size - at, "%s{\"custom_id\":\"%.64s\"%s", i ? "," : "", it[i].id, mid);
        memcpy(body + at, it[i].native, it[i].n);
        at += it[i].n;
        body[at++] = '}';
    }
    at += (size_t)snprintf(body + at, size - at, "%s", tail);
    ai__http_req h = {.method = "POST", .body = body, .nbody = at, .once = 1, .deadline = ai__cloud_now() + seconds};
    int rc = ai__cloud_http(c, AI__AN_BATCHES, &h, &r, e);
    if (rc != TLD_OK) {
        *sent = ai__cloud_unsure(&r);
    } else {
        *sent = 1;
        rc = r.body ? ai__cj_parse(TLD_STR(r.body), (size_t)r.body->len, &o) : 1;
        const char *s = ai__cj_str(o, "id");
        if (rc < 0) rc = ai__err_mem(e);
        else if (!ai__batch_id_ok(s)) rc = ai__err_set(e, AI_EHTTP, "the reply to a new batch has no id");
        else snprintf(id, 128, "%s", s), rc = TLD_OK;
    }
    tld_json_obj_free(o);
    tld_strbuf_free(r.body);
    free(body);
    return rc;
}

/* After a failed request about the batch of path: what asking again does not change. */
static void ai__an_batch_lost(int status, const char *path, ai__err *e) {
    if (status == 404 && e->status != AI_EAUTH)
        ai__err_set(e, AI_EHTTP, "the provider does not know the batch (%.60s): it was deleted there, or the key is one of "
                                 "another workspace", path + sizeof AI__AN_BATCHES);
    if (status == 404 || e->status == AI_EAUTH || e->status == AI_EARG) e->retry = -1;
}

/* A request without a body to path, and the object it is answered with in *o. *ahead (may be NULL): what
 * the clock here is ahead of the provider's. */
static int ai__an_batch_ask(const ai__cloud *c, const char *method, const char *path, tld_json_obj **o, int64_t *ahead, ai__err *e) {
    ai__http_req h = {.method = method, .deadline = ai__cloud_now() + c->timeout};
    ai__http_res r;
    int rc = ai__cloud_http(c, path, &h, &r, e);
    if (ahead) *ahead = r.ahead;
    if (rc == TLD_OK) {
        int bad = r.body ? ai__cj_parse(TLD_STR(r.body), (size_t)r.body->len, o) : 1;
        if (bad) rc = bad < 0 ? ai__err_mem(e) : ai__err_set(e, AI_EHTTP, "the reply about a batch is not a JSON object");
    } else {
        ai__an_batch_lost(r.status, path, e);
    }
    tld_strbuf_free(r.body);
    return rc;
}

/* Of a batch object: whether it ended and its results are gone, and how many requests it has. */
static ai__batch_state ai__an_batch_read(const tld_json_obj *o, double *total) {
    static const char *const counts[] = {"processing", "succeeded", "errored", "canceled", "expired"};
    const char *st = ai__cj_str(o, "processing_status");
    const tld_json_obj *n = ai__cj_obj(o, "request_counts");
    ai__batch_state s = {.ended = st && !strcmp(st, "ended")};
    s.gone = s.ended && ai__cj_str(o, "archived_at") != NULL;
    for (size_t i = 0; total && i < sizeof counts / sizeof counts[0]; i++) *total += ai__cj_num(n, counts[i], 0);
    return s;
}

static int ai__an_batch_state(const ai__cloud *c, const char *id, ai__batch_state *s, ai__err *e) {
    char path[200];
    tld_json_obj *o = NULL;
    snprintf(path, sizeof path, AI__AN_BATCHES "/%.127s", id);
    int rc = ai__an_batch_ask(c, "GET", path, &o, NULL, e);
    if (rc == TLD_OK) *s = ai__an_batch_read(o, NULL);
    tld_json_obj_free(o);
    return rc;
}

static int ai__an_batch_cancel(const ai__cloud *c, const char *id, ai__err *e) {
    char path[200];
    tld_json_obj *o = NULL;
    snprintf(path, sizeof path, AI__AN_BATCHES "/%.127s/cancel", id);
    int rc = ai__an_batch_ask(c, "POST", path, &o, NULL, e);
    tld_json_obj_free(o);
    return rc;
}

typedef struct { ai__batch_result_fn fn; void *arg; int nomem, unread; } ai__an_lines;

/* One line of the results: {"custom_id":ID,"result":{"type":TYPE,...}}. */
static int ai__an_batch_line(void *arg, const char *s, size_t n) {
    ai__an_lines *l = arg;
    tld_json_obj *o = NULL;
    if (!n) return 0;
    int rc = ai__cj_parse(s, n, &o);
    const tld_json_obj *r = ai__cj_obj(o, "result"), *native = r;
    const char *id = ai__cj_str(o, "custom_id"), *type = ai__cj_str(r, "type");
    if (rc < 0) {
        l->nomem = 1;
        return -1;
    }
    if (rc || !id || !type) { /* such as one with U+0000: its request is found to have no result */
        l->unread++;
        tld_json_obj_free(o);
        return 0;
    }
    int kind = !strcmp(type, "succeeded") ? 0 : !strcmp(type, "expired") ? 2 : !strcmp(type, "canceled") ? 3 : 1;
    if (kind < 2 && ai__cj_obj(r, kind ? "error" : "message")) native = ai__cj_obj(r, kind ? "error" : "message");
    rc = l->fn(l->arg, id, kind, native) ? -1 : 0;
    tld_json_obj_free(o);
    return rc;
}

static int ai__an_batch_results(const ai__cloud *c, const char *id, ai__batch_result_fn fn, void *arg, ai__err *e) {
    ai__an_lines l = {.fn = fn, .arg = arg};
    ai__http_res r;
    char path[200];
    /* not the address in the batch object: the key goes to the provider's own host only. There can be
     * gigabytes, so what counts is that they keep coming */
    ai__http_req h = {.method = "GET", .deadline = ai__cloud_now() + TLD_MAX(c->timeout, 4 * 3600.0), .idle = c->timeout,
                      .line = ai__an_batch_line, .arg = &l};
    snprintf(path, sizeof path, AI__AN_BATCHES "/%.127s/results", id);
    int rc = ai__cloud_http(c, path, &h, &r, e);
    if (rc != TLD_OK) ai__an_batch_lost(r.status, path, e);
    else if (l.nomem) rc = ai__err_mem(e);
    if (rc == TLD_OK && l.unread) tld_warn("ai: %d results of the batch %s cannot be read", l.unread, id);
    tld_strbuf_free(r.body);
    return rc;
}

/* "2026-10-21T18:37:24.100435Z" as seconds since 1970, or -1. */
static int64_t ai__an_time(const char *s) {
    int y, m, d, hh, mm, ss;
    if (!s || sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2d", &y, &m, &d, &hh, &mm, &ss) != 6 || y < 1970 || m < 1 || m > 12) return -1;
    y -= m <= 2; /* years from March on, so that a leap day is the last of its year */
    int64_t days = (int64_t)y * 365 + y / 4 - y / 100 + y / 400 + (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1 - 719468;
    return days * 86400 + hh * 3600 + mm * 60 + ss;
}

typedef struct { const char *nonce; int seen, ours; } ai__an_peek;
static int ai__an_batch_first(void *arg, const char *id, int kind, const tld_json_obj *native) {
    ai__an_peek *p = arg;
    (void)kind, (void)native;
    p->seen = 1;
    p->ours = !strncmp(id, p->nonce, strlen(p->nonce));
    return 1; /* one tells for all */
}

/* A batch shows the ids of its requests only in its results. So one that is still running and has as many
 * requests as ours may be ours. */
static int ai__an_batch_find(const ai__cloud *c, const char *nonce, int n, int64_t from, int64_t to, char id[128],
                            ai__err *e) {
    char after[128] = "", path[256];
    int64_t ahead = 0;
    int found = 0;
    for (int more = 1; more && found != 1;) {
        tld_json_obj *o = NULL;
        snprintf(path, sizeof path, AI__AN_BATCHES "?limit=1000%s%s", *after ? "&after_id=" : "", after);
        if (ai__an_batch_ask(c, "GET", path, &o, &ahead, e) != TLD_OK) return -1;
        const tld_json_arr *l = ai__cj_arr(o, "data");
        const tld_json_val *m = ai__cj_find(o, "has_more");
        more = m && m->type == TLD_JSON_BOOL_TRUE;
        for (int i = 0; l && i < l->n && found != 1; i++) { /* the newest first */
            const tld_json_obj *b = ai__cj_isobj(l->v[i]);
            const char *bid = ai__cj_str(b, "id");
            int64_t made = ai__an_time(ai__cj_str(b, "created_at")), here = made + ahead; /* by the clock here */
            double total = 0;
            ai__batch_state s = ai__an_batch_read(b, &total);
            if (made >= 0 && here < from) {
                more = 0;
                break;
            }
            if ((made >= 0 && here > to) || total != n || !ai__batch_id_ok(bid)) continue;
            ai__an_peek p = {.nonce = nonce};
            if (s.ended && !s.gone && ai__an_batch_results(c, bid, ai__an_batch_first, &p, e) != TLD_OK) found = -1;
            if (found < 0) break;
            if (p.ours) {
                snprintf(id, 128, "%s", bid);
                found = 1;
            } else if (!p.seen) {
                found = 2;
            }
        }
        const char *last = ai__cj_str(o, "last_id");
        int bad = !l || (more && (!ai__batch_id_ok(last) || !strcmp(last, after)));
        if (more && !bad) snprintf(after, sizeof after, "%s", last);
        tld_json_obj_free(o);
        if (found < 0) return -1;
        if (bad && found != 1) { /* an incomplete list does not show that there is none */
            ai__err_set(e, AI_EHTTP, "the list of batches cannot be read");
            return -1;
        }
    }
    return found;
}

/* 256 MB is the limit; this is less, whichever way they count. Results are there for 29 days. The
 * tests are built with smaller ones. */
#ifndef AI__AN_BATCH_REQUESTS
#define AI__AN_BATCH_REQUESTS 100000
#define AI__AN_BATCH_BYTES 250000000
#endif
static const ai__batch_ops ai__an_batch = {
    .max_requests = AI__AN_BATCH_REQUESTS,
    .max_bytes = AI__AN_BATCH_BYTES,
    .keep = 29 * 86400.0,
    .submit = ai__an_batch_submit,
    .state = ai__an_batch_state,
    .results = ai__an_batch_results,
    .find = ai__an_batch_find,
    .cancel = ai__an_batch_cancel,
};

static const ai__provider ai__anthropic = {
    .name = "anthropic",
    .base_url = "https://api.anthropic.com",
    .key_env = "ANTHROPIC_API_KEY",
    .auth_header = "x-api-key",
    .auth_prefix = "",
    .headers = ai__an_headers,
    .env_headers = ai__an_env_headers,
    .nenv_headers = sizeof ai__an_env_headers / sizeof ai__an_env_headers[0],
    .retry_header = "x-should-retry",
    .chat_path = "/v1/messages",
    .prices = ai__an_prices,
    .nprices = sizeof ai__an_prices / sizeof ai__an_prices[0],
    .request = ai__an_request,
    .reply = ai__an_reply,
    .event = ai__an_event,
    .error = ai__an_error,
    .batch = &ai__an_batch,
};

#undef AI__AN_MAX_TOKENS
#undef AI__AN_WORKSPACE
#undef AI__AN_BATCHES
#undef AI__AN_BATCH_BYTES
#undef AI__AN_BATCH_REQUESTS

/* ---- cloud: requests ---- */

/* Every provider; the only line outside its layer that names one. */
static const ai__provider *const ai__providers[] = {&ai__anthropic};

#define AI__N_PROVIDERS (sizeof ai__providers / sizeof ai__providers[0])

/* What ai_cloud_use set, by provider. A base that is replaced stays until the end, as a request may be
 * using it. */
typedef struct ai__base { struct ai__base *next; char url[64]; } ai__base;
static pthread_mutex_t ai__cloud_mu = PTHREAD_MUTEX_INITIALIZER;
static const char *ai__cloud_base[AI__N_PROVIDERS];
static int ai__cloud_used[AI__N_PROVIDERS]; /* ai_cloud_use was called for it */
static ai__base *ai__cloud_bases;
static pthread_once_t ai__cloud_once = PTHREAD_ONCE_INIT;

static void ai__cloud_shutdown(void) {
    pthread_mutex_lock(&ai__cloud_mu);
    for (size_t i = 0; i < AI__N_PROVIDERS; i++) ai__cloud_base[i] = NULL, ai__cloud_used[i] = 0;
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
        {AI_ELIMIT, "limit"}, {AI_EREFUSED, "refused"}, {AI_ELENGTH, "length"}, {AI_ECANCEL, "cancelled"}};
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

/* The native text of the neutral request in, new, and *q for its reply, which borrows from in. */
static int ai__cloud_native(const ai__cloud *c, const tld_json_obj *in, int stream, ai__ask_info *q, tld_strbuf **text,
                            ai__err *e) {
    tld_json_obj *native = NULL;
    const char *model = ai__cj_str(in, "model"), *slash = model ? strchr(model, '/') : NULL;
    if (!model) return ai__err_set(e, AI_EARG, "the request names no model");
    *q = (ai__ask_info){.model = slash ? slash + 1 : model, .has_format = ai__cj_find(in, "format") != NULL};
    if (!*q->model) return ai__err_set(e, AI_ENOMODEL, "no model named after \"%.40s\"", model);
    int rc = c->p->request(in, q, stream, &native, e);
    if (rc == TLD_OK && (tld_strbuf_alloc(text, 4096) != TLD_OK || tld_json_dump(native, *text, TLD_JSON_COMPACT) != TLD_OK))
        rc = ai__err_mem(e);
    tld_json_obj_free(native);
    return rc;
}

/* Answer the chat request body through c: *a, or TLD_FAIL with *e, and then *a may still have
 * what it used. *cost is set when the provider's reply was complete, so that its counts are
 * all there is to pay, and the model has a price. */
static int ai__cloud_chat(const ai__cloud *c, const char *body, double deadline, ai_text_fn emit, void *emit_arg,
                          ai__answer *a, ai_f *cost, ai__err *e) {
    tld_json_obj *in = NULL;
    tld_strbuf *text = NULL;
    ai__ask_info q;
    ai__cloud_stream st = {.c = c, .emit = emit, .emit_arg = emit_arg};
    ai__sse sse = {.fn = ai__cloud_event, .arg = &st};
    ai__http_res r = {0};
    int rc = ai__cj_parse(body, strlen(body), &in);
    if (rc) {
        rc = rc < 0 ? ai__err_mem(e) : ai__err_set(e, AI_EARG, "the request is not JSON");
        goto done;
    }
    if ((rc = ai__cloud_native(c, in, 1, &q, &text, e)) != TLD_OK) goto done;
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
    if (a->has_usage && st.complete)
        *cost = ai__price(c->p->prices, c->p->nprices, ai__cj_str(in, "model"), &a->usage);
done:
    ai__sse_free(&sse);
    tld_strbuf_free(r.body);
    tld_strbuf_free(text);
    tld_json_obj_free(st.native);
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
    if (!base || b) ai__cloud_base[i] = base ? b->url : NULL, ai__cloud_used[i] = 1;
    pthread_mutex_unlock(&ai__cloud_mu);
    if (base && !b) {
        ai__set_error(AI_ENOMEM, "out of memory");
        return TLD_FAIL;
    }
    return ai_backend(name, ai__cloud_send, (void *)&ai__providers[i]);
}

/* ---- cloud: batches ---- */

/* The batch file has one JSON object a line and is only appended to:
 *
 *   {"t":"open","v":1}
 *   {"t":"add","i":0,"key":"0123456789abcdef#1","digest":..,"model":..,"endpoint":..,"type":"fix",
 *    "request":{..},"prompt_cache":{..},"reply":{..}}      type: of a struct; reply: the cache had it
 *   {"t":"sending","chunk":NONCE,"provider":..,"base":..,"at":1798912345,"until":1798912645,
 *    "i":[0,1]}                           the attempt is over at "until"
 *   {"t":"sent","chunk":NONCE,"id":..}   or   {"t":"notsent","chunk":NONCE,"why":..}
 *   {"t":"result","i":0,"reply":{..}}    neutral; "unpriced":true when it may have cost something
 *   {"t":"ended","chunk":NONCE}          every result of it is in the file
 *   {"t":"again","i":0,"key":"0123456789abcdef#2"}
 *
 * "sending" is on the disk before the provider gets a byte. So a chunk without "sent" or "notsent" is
 * one of which nobody knows whether the provider has it, and it is settled with the provider's list. */

#define AI__BATCH_SETTLED 600        /* a batch that is not listed so many seconds after the attempt was not made */
#define AI__BATCH_LINE (INT32_MAX / 2) /* bytes of a line that can be read */

typedef struct {
    ai__ask ask;
    int n;                           /* of its key, base#n */
    char *type;                      /* the struct it asks for, NULL for text */
    enum { AI__B_QUEUED, AI__B_SENT, AI__B_OVER } at;
    int chunk;                       /* AI__B_SENT: the one it is in */
    char *reply;                     /* AI__B_OVER: neutral JSON */
    int replay, failed;              /* it came from the cache; it has an "error" */
    int next;                        /* the next entry with this ask.base, or -1 */
    int head;                        /* the first one: the other three are of all of them */
    int last, top;                   /* the last entry, the largest n */
    int give;                        /* the next one that an identical request gets, -1: a new one */
} ai__bentry;

typedef struct {
    char nonce[17];
    char id[128];                    /* the provider's; "" while it is not known to have it */
    char provider[32], base[128];
    int64_t at, until;               /* time() of the attempt, and when it was over for certain */
    int over;                        /* not sent, or ended */
    int *i, n;                       /* its entries */
} ai__bchunk;

struct ai_batch {
    char *path;
    int fd;
    pid_t pid;
    off_t size;                      /* of the file, which ends with a whole line */
    int broken;                      /* a write failed and could not be undone */
    double timeout;
    ai__bentry *e;
    int n, cap;
    ai__bchunk *c;
    int nc, capc;
    int *slot, nslot;                /* hash table from ask.base to its first entry, +1 */
    double cost;
    int unpriced;                    /* parts of the cost that are not known */
};

/* A failure of one of the ai__ask hooks, which set the status themselves. */
static int ai__batch_hook(ai__err *e) { return ai__err_set(e, ai_status(), "%s", ai_error()); }

static char *ai__batch_dump(const tld_json_obj *o) {
    tld_strbuf *b = NULL;
    char *s = NULL;
    if (tld_strbuf_alloc(&b, 256) == TLD_OK && tld_json_dump((tld_json_obj *)o, b, TLD_JSON_COMPACT) == TLD_OK)
        s = strdup(TLD_STR(b));
    tld_strbuf_free(b);
    return s;
}

/* Append to the file the object head, whose last members are the n pairs of a name and JSON text in raw (a
 * NULL text leaves one out), and with sync wait until the disk has it. What could not be written is
 * taken back. Frees head; bad: building it failed. */
static int ai__batch_write(ai_batch *b, tld_json_obj *head, int bad, const char *const (*raw)[2], int n, int sync, ai__err *e) {
    tld_strbuf *l = NULL;
    bad = bad || tld_strbuf_alloc(&l, 256) != TLD_OK || tld_json_dump(head, l, TLD_JSON_COMPACT) != TLD_OK;
    tld_json_obj_free(head);
    if (!bad) l->str[--l->len] = 0; /* without its '}' */
    for (int i = 0; i < n && !bad; i++)
        if (raw[i][1])
            bad = tld_strbuf_append(l, ",\"") != TLD_OK || tld_strbuf_append(l, raw[i][0]) != TLD_OK ||
                  tld_strbuf_append(l, "\":") != TLD_OK || tld_strbuf_append(l, raw[i][1]) != TLD_OK;
    if (bad || tld_strbuf_append(l, "}\n") != TLD_OK) {
        tld_strbuf_free(l);
        return ai__err_mem(e);
    }
    int rc = TLD_OK, err = 0;
    const char *p = TLD_STR(l);
    size_t left = (size_t)l->len;
    while (left && !err) {
        ssize_t k = write(b->fd, p, left);
        if (k > 0) p += k, left -= (size_t)k;
        else if (k == 0 || errno != EINTR) err = k ? errno : EIO;
    }
    if (!err && sync) {
#ifdef F_FULLFSYNC
        if (fcntl(b->fd, F_FULLFSYNC)) /* fsync leaves it in the disk's own memory there */
#endif
            if (fsync(b->fd)) err = errno;
    }
    if (!err) {
        b->size += l->len;
    } else {
        b->broken = ftruncate(b->fd, b->size) != 0;
        rc = ai__err_set(e, AI_EIO, "cannot write %.200s: %s", b->path, strerror(err));
    }
    tld_strbuf_free(l);
    return rc;
}

/* Where the first entry with base is in the hash table, or belongs. */
static int *ai__batch_slot(const ai_batch *b, const char *base) {
    size_t i = (size_t)strtoull(base, NULL, 16) & (size_t)(b->nslot - 1);
    while (b->slot[i] && strcmp(b->e[b->slot[i] - 1].ask.base, base)) i = (i + 1) & (size_t)(b->nslot - 1);
    return &b->slot[i];
}
static ai__bentry *ai__batch_head(const ai_batch *b, const char *base) {
    int s = b->nslot ? *ai__batch_slot(b, base) : 0;
    return s ? &b->e[s - 1] : NULL;
}

/* Make room for one more entry. 0 or -1. */
static int ai__batch_room(ai_batch *b) {
    if (b->n == b->cap) {
        if (b->cap > INT32_MAX / 4) return -1;
        int cap = b->cap ? 2 * b->cap : 16;
        ai__bentry *g = realloc(b->e, (size_t)cap * sizeof *g);
        if (!g) return -1;
        b->e = g;
        b->cap = cap;
    }
    if (b->nslot < 2 * b->cap) {
        int *g = calloc((size_t)b->cap * 2, sizeof *g), *old = b->slot;
        if (!g) return -1;
        b->slot = g;
        b->nslot = 2 * b->cap; /* a power of two, and never more than half full */
        for (int i = 0; i < b->n; i++)
            if (b->e[i].head) *ai__batch_slot(b, b->e[i].ask.base) = i + 1;
        free(old);
    }
    return 0;
}

/* Add *x as the last entry, for which there is room; the file had it: an identical request may still ask for it. */
static void ai__batch_push(ai_batch *b, const ai__bentry *x, int had) {
    int i = b->n, *s = ai__batch_slot(b, x->ask.base);
    b->e[b->n++] = *x;
    b->e[i].next = b->e[i].last = b->e[i].give = -1;
    b->e[i].head = !*s;
    if (!*s) {
        *s = i + 1;
        b->e[i].give = had ? i : -1;
    } else {
        b->e[b->e[*s - 1].last].next = i;
    }
    ai__bentry *h = &b->e[*s - 1];
    h->last = i;
    h->top = h == &b->e[i] ? x->n : TLD_MAX(h->top, x->n);
}

static void ai__batch_entry_free(ai__bentry *x) {
    ai__ask_free(&x->ask);
    free(x->type);
    free(x->reply);
}

/* Entry i ended with the neutral reply o, whose text is s, which passes to the entry. */
static void ai__batch_over(ai_batch *b, int i, const tld_json_obj *o, char *s, int replay, int unpriced) {
    ai__bentry *x = &b->e[i];
    const tld_json_obj *use = ai__cj_obj(o, "usage");
    double cost = ai__cj_num(use, "cost_usd", -1);
    free(x->reply);
    x->reply = s;
    x->at = AI__B_OVER;
    x->chunk = -1;
    x->replay = replay;
    x->failed = ai__cj_find(o, "error") != NULL;
    if (replay) return;
    if (cost >= 0) b->cost += cost;
    else if (use || !x->failed || unpriced) b->unpriced++; /* a failure that used nothing cost nothing */
}

/* A new chunk with room for n entries, or NULL. */
static ai__bchunk *ai__batch_chunk(ai_batch *b, int n) {
    if (b->nc == b->capc) {
        int cap = b->capc ? 2 * b->capc : 4;
        ai__bchunk *g = realloc(b->c, (size_t)cap * sizeof *g);
        if (!g) return NULL;
        b->c = g;
        b->capc = cap;
    }
    ai__bchunk *c = &b->c[b->nc];
    *c = (ai__bchunk){.at = 0};
    if (!(c->i = malloc((size_t)TLD_MAX(n, 1) * sizeof *c->i))) return NULL;
    b->nc++;
    return c;
}

/* The provider does not have chunk k: its entries are queued again. */
static void ai__batch_requeue(ai_batch *b, int k) {
    b->c[k].over = 1;
    for (int j = 0; j < b->c[k].n; j++) {
        ai__bentry *x = &b->e[b->c[k].i[j]];
        if (x->at == AI__B_SENT && x->chunk == k) x->at = AI__B_QUEUED, x->chunk = -1;
    }
}

/* "0123456789abcdef#7" into its parts: 1 when it is a key. */
static int ai__batch_key(const char *s, char base[24], int *n) {
    size_t k = s ? strspn(s, "0123456789abcdef") : 0;
    char *end;
    if (k != 16 || s[16] != '#' || !isdigit((unsigned char)s[17])) return 0;
    long v = strtol(s + 17, &end, 10);
    if (*end || v < 1 || v >= INT32_MAX) return 0;
    snprintf(base, 24, "%.16s", s);
    *n = (int)v;
    return 1;
}

/* Add the entry that the line o describes. 0, 1 when it is damaged, -1 without memory. */
static int ai__batch_load_add(ai_batch *b, const tld_json_obj *o) {
    static const char *const names[] = {"model", "digest", "endpoint", "type"};
    ai__bentry x = {.chunk = -1};
    char **to[] = {&x.ask.model, &x.ask.digest, &x.ask.endpoint, &x.type};
    const tld_json_obj *req = ai__cj_obj(o, "request"), *mark = ai__cj_obj(o, "prompt_cache"), *reply = ai__cj_obj(o, "reply");
    char *s = NULL;
    int rc = 0;
    if (ai__cj_count(o, "i") != b->n || !req || !ai__batch_key(ai__cj_str(o, "key"), x.ask.base, &x.n)) return 1;
    for (int k = 0; k < 4 && !rc; k++) {
        const char *v = ai__cj_str(o, names[k]);
        if (!v) rc = k < 3;
        else if (!(*to[k] = strdup(v))) rc = -1;
    }
    if (!rc && (!(x.ask.body = ai__batch_dump(req)) || (mark && !(x.ask.prompt_cache = ai__batch_dump(mark))) ||
                (reply && !(s = ai__batch_dump(reply))) || ai__batch_room(b)))
        rc = -1;
    if (rc) {
        ai__batch_entry_free(&x);
        free(s);
        return rc;
    }
    ai__batch_push(b, &x, 1);
    if (reply) ai__batch_over(b, b->n - 1, reply, s, 1, 0);
    return 0;
}

/* Do what the line o of the file says. 0, 1 when it makes no sense, -1 without memory. */
static int ai__batch_load_line(ai_batch *b, const tld_json_obj *o) {
    const char *t = ai__cj_str(o, "t"), *nonce = ai__cj_str(o, "chunk");
    long i = ai__cj_count(o, "i");
    ai__bentry *x = i >= 0 && i < b->n ? &b->e[i] : NULL;
    int k = b->nc - 1;
    if (!t) return 1;
    if (!strcmp(t, "add")) return ai__batch_load_add(b, o);
    if (!strcmp(t, "sending")) {
        const tld_json_arr *l = ai__cj_arr(o, "i");
        const char *who = ai__cj_str(o, "provider"), *base = ai__cj_str(o, "base");
        double at = ai__cj_num(o, "at", -1), until = ai__cj_num(o, "until", -1);
        if (!l || l->n < 1 || !nonce || strlen(nonce) != 16 || !who || !base || !(at >= 0 && until >= at && until < 1e15)) return 1;
        ai__bchunk *c = ai__batch_chunk(b, l->n);
        if (!c) return -1;
        if (strlen(who) >= sizeof c->provider || strlen(base) >= sizeof c->base) return 1;
        memcpy(c->nonce, nonce, 17);
        snprintf(c->provider, sizeof c->provider, "%s", who);
        snprintf(c->base, sizeof c->base, "%s", base);
        c->at = (int64_t)at;
        c->until = (int64_t)until;
        for (int j = 0; j < l->n; j++) {
            int v = l->v[j]->type == TLD_JSON_INT ? l->v[j]->value.i_num : -1;
            if (v < 0 || v >= b->n || b->e[v].at != AI__B_QUEUED) return 1;
            c->i[c->n++] = v;
            b->e[v].at = AI__B_SENT;
            b->e[v].chunk = b->nc - 1;
        }
        return 0;
    }
    if (!strcmp(t, "result")) {
        const tld_json_obj *reply = ai__cj_obj(o, "reply");
        const tld_json_val *u = ai__cj_find(o, "unpriced");
        char *s;
        if (!x || x->at != AI__B_SENT || !reply) return 1;
        if (!(s = ai__batch_dump(reply))) return -1;
        ai__batch_over(b, (int)i, reply, s, 0, u && u->type == TLD_JSON_BOOL_TRUE);
        return 0;
    }
    if (!strcmp(t, "again")) {
        char base[24];
        if (!x || x->at != AI__B_OVER || !ai__batch_key(ai__cj_str(o, "key"), base, &x->n) || strcmp(base, x->ask.base)) return 1;
        ai__bentry *h = ai__batch_head(b, base);
        h->top = TLD_MAX(h->top, x->n);
        x->at = AI__B_QUEUED;
        return 0;
    }
    while (k >= 0 && (!nonce || strcmp(b->c[k].nonce, nonce))) k--;
    if (k < 0 || b->c[k].over) return 1;
    if (!strcmp(t, "sent")) {
        const char *id = ai__cj_str(o, "id");
        if (!ai__batch_id_ok(id) || b->c[k].id[0]) return 1;
        snprintf(b->c[k].id, sizeof b->c[k].id, "%s", id);
    } else if (!strcmp(t, "notsent") && !b->c[k].id[0]) {
        ai__batch_requeue(b, k);
    } else if (!strcmp(t, "ended")) {
        for (int j = 0; j < b->c[k].n; j++)
            if (b->e[b->c[k].i[j]].chunk == k) return 1;
        b->c[k].over = 1;
    } else {
        return 1;
    }
    return 0;
}

/* Read the n bytes s of the file. The last line counts only when it has its end: a program that was killed
 * may have left a part of one, which is cut off. */
static int ai__batch_load(ai_batch *b, const char *s, size_t n, ai__err *e) {
    static const char first[] = "{\"t\":\"open\",\"v\":1}\n";
    size_t at = sizeof first - 1;
    if (n < at && !memcmp(s, first, n)) return TLD_OK; /* new, or killed while it was made */
    if (n < at || memcmp(s, first, at)) return ai__err_set(e, AI_EARG, "%.200s is not a batch file of this version of tld_cloud.h", b->path);
    b->size = (off_t)at;
    for (int line = 2; at < n; line++) {
        const char *nl = memchr(s + at, '\n', n - at);
        tld_json_obj *o = NULL;
        if (!nl) break;
        size_t k = (size_t)(nl - (s + at));
        int rc = k > AI__BATCH_LINE ? 1 : ai__cj_parse(s + at, k, &o);
        if (!rc) rc = ai__batch_load_line(b, o);
        tld_json_obj_free(o);
        if (rc < 0) return ai__err_mem(e);
        /* to go on without a line could pay twice for what it says */
        if (rc) return ai__err_set(e, AI_EPARSE, "%.200s: line %d is damaged", b->path, line);
        at += k + 1;
        b->size = (off_t)at;
    }
    return TLD_OK;
}

static int ai__batch_open(ai_batch *b, ai__err *e) {
    struct stat st;
    char *s = NULL;
    size_t n = 0;
    b->fd = open(b->path, O_RDWR | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    if (b->fd < 0) return ai__err_set(e, AI_EIO, "cannot open %.200s: %s", b->path, strerror(errno));
    while (flock(b->fd, LOCK_EX | LOCK_NB)) {
        if (errno == EINTR) continue;
        if (errno == EWOULDBLOCK) return ai__err_set(e, AI_EIO, "%.200s is open already, here or in another process", b->path);
        return ai__err_set(e, AI_EIO, "cannot lock %.200s: %s", b->path, strerror(errno));
    }
    if (fstat(b->fd, &st)) return ai__err_set(e, AI_EIO, "cannot read %.200s: %s", b->path, strerror(errno));
    if (!S_ISREG(st.st_mode)) return ai__err_set(e, AI_EARG, "%.200s is not a file", b->path);
    if (!(s = malloc((size_t)st.st_size + 1))) return ai__err_mem(e);
    while (n < (size_t)st.st_size) {
        ssize_t k = read(b->fd, s + n, (size_t)st.st_size - n);
        if (k < 0 && errno == EINTR) continue;
        if (k < 0) {
            free(s);
            return ai__err_set(e, AI_EIO, "cannot read %.200s: %s", b->path, strerror(errno));
        }
        if (!k) break;
        n += (size_t)k;
    }
    int rc = ai__batch_load(b, s, n, e);
    free(s);
    if (rc != TLD_OK) return rc;
    if (b->size < (off_t)n && ftruncate(b->fd, b->size))
        return ai__err_set(e, AI_EIO, "cannot write %.200s: %s", b->path, strerror(errno));
    if (b->size) return TLD_OK;
    tld_json_obj *o = NULL;
    int bad = ai__cj_put(&o, TLD_JSTR("t", "open")) || ai__cj_put(&o, TLD_JINT("v", 1));
    if ((rc = ai__batch_write(b, o, bad, NULL, 0, 1, e)) != TLD_OK) return rc;
    /* its name has to outlast a crash too; not every system lets a directory be opened */
    char *slash = strrchr(b->path, '/'), *dir = slash ? strdup(b->path) : strdup(".");
    if (!dir) return ai__err_mem(e);
    if (slash) dir[slash == b->path ? 1 : slash - b->path] = 0;
    int fd = open(dir, O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        fsync(fd);
        close(fd);
    }
    free(dir);
    return TLD_OK;
}

/* What every function starts with: whether b can be used here. */
static int ai__batch_begin(const ai_batch *b, const char *what, ai__err *e) {
    ai__set_error(AI_OK, "%s", "");
    if (!b) return ai__err_set(e, AI_EARG, "%s: NULL batch", what);
    if (b->pid != getpid()) return ai__err_set(e, AI_EARG, "%s: the batch was opened by the parent process", what);
    if (b->broken) return ai__err_set(e, AI_EIO, "an earlier write to %.200s failed: open it again", b->path);
    return TLD_OK;
}
/* And ends with: rc, and *e as the status when it failed. */
static int ai__batch_end(int rc, const ai__err *e) {
    if (rc == TLD_OK) ai__set_error(AI_OK, "%s", "");
    else ai__set_error(e->status, "%s", e->msg);
    return rc;
}

ai_batch *ai_batch_open(const char *path) {
    ai__err e = {0};
    ai__set_error(AI_OK, "%s", "");
    if (!path || !*path) {
        ai__set_error(AI_EARG, "ai_batch_open: no path");
        return NULL;
    }
    ai_batch *b = calloc(1, sizeof *b);
    int rc = TLD_FAIL;
    if (b) {
        b->fd = -1;
        b->pid = getpid();
        b->path = strdup(path);
    }
    if (!b || !b->path) ai__err_mem(&e);
    else rc = ai__batch_open(b, &e);
    if (rc != TLD_OK) {
        ai_batch_close(b);
        b = NULL;
    }
    ai__batch_end(rc, &e);
    return b;
}

void ai_batch_close(ai_batch *b) {
    if (!b) return;
    for (int i = 0; i < b->n; i++) ai__batch_entry_free(&b->e[i]);
    for (int k = 0; k < b->nc; k++) free(b->c[k].i);
    if (b->fd >= 0) close(b->fd); /* that unlocks it, unless a child process still has it */
    free(b->e);
    free(b->c);
    free(b->slot);
    free(b->path);
    free(b);
}

/* The provider called name, when it can be used for batches. */
static int ai__batch_cloud(const char *name, ai__cloud *c, ai__err *e) {
    size_t i = 0;
    int used;
    while (i < AI__N_PROVIDERS && strcmp(ai__providers[i]->name, name)) i++;
    if (i == AI__N_PROVIDERS || !ai__providers[i]->batch) return ai__err_set(e, AI_EARG, "%.40s has no batches", name);
    *c = (ai__cloud){.p = ai__providers[i]};
    pthread_mutex_lock(&ai__cloud_mu);
    c->base = ai__cloud_base[i] ? ai__cloud_base[i] : c->p->base_url;
    used = ai__cloud_used[i];
    pthread_mutex_unlock(&ai__cloud_mu);
    if (!used) return ai__err_set(e, AI_EARG, "ai_cloud_use(\"%.40s\", ...) has not been called", name);
    return (c->timeout = ai__ask_timeout()) > 0 ? TLD_OK : ai__batch_hook(e);
}
/* The one that chunk k was sent to. The key goes where the program says, and never where the file says. */
static int ai__batch_cloud_of(const ai_batch *b, int k, ai__cloud *c, ai__err *e) {
    if (ai__batch_cloud(b->c[k].provider, c, e) != TLD_OK) return TLD_FAIL;
    if (strcmp(c->base, b->c[k].base))
        return ai__err_set(e, AI_EARG, "a batch in %.120s was sent to %.100s, and %.40s is at %.60s now", b->path, b->c[k].base,
                           c->p->name, c->base);
    return TLD_OK;
}
/* Put the name of the provider before a message about it. */
static int ai__batch_says(const ai__cloud *c, ai__err *e) {
    char msg[sizeof e->msg];
    memcpy(msg, e->msg, sizeof msg);
    snprintf(e->msg, sizeof e->msg, "%s: %.350s", c->p->name, msg);
    return TLD_FAIL;
}

static const char *ai__batch_provider(const ai__ask *a) { /* the digest is backend:NAME */
    const char *colon = strchr(a->digest, ':');
    return colon ? colon + 1 : a->digest;
}

/* The native request of *a, new. */
static int ai__batch_native(const ai__cloud *c, const ai__ask *a, tld_strbuf **text, ai__err *e) {
    tld_json_obj *in = NULL, *mark = NULL;
    ai__ask_info q;
    int rc = ai__cj_parse(a->body, strlen(a->body), &in);
    if (!rc && a->prompt_cache && !(rc = ai__cj_parse(a->prompt_cache, strlen(a->prompt_cache), &mark))) {
        rc = ai__cj_put(&in, TLD_JOBJ("prompt_cache", mark));
        mark = NULL;
    }
    if (rc) rc = rc < 0 ? ai__err_mem(e) : ai__err_set(e, AI_EARG, "the request is not JSON");
    else if (ai__cloud_native(c, in, 0, &q, text, e) != TLD_OK) rc = ai__batch_says(c, e);
    tld_json_obj_free(in);
    tld_json_obj_free(mark);
    return rc;
}

/* Queue the request of o, t and prompt: its number, or -1 with *e. */
static int ai__batch_queue(ai_batch *b, const ai_opts *o, const ai_type *t, const char *prompt, ai__err *e) {
    ai__bentry x = {.chunk = -1};
    ai__cloud c;
    tld_strbuf *native = NULL;
    tld_json_obj *l = NULL, *ro = NULL;
    char *reply = NULL, key[48];
    int i = -1;
    if (o && o->on_text) return ai__err_set(e, AI_EARG, ".on_text: the answer of a batch does not come in pieces"), -1;
    if (ai__ask_make(o, t, prompt, &x.ask) != TLD_OK) return ai__batch_hook(e), -1;
    ai__bentry *h = ai__batch_head(b, x.ask.base);
    if (h && h->give >= 0) { /* the file has it from before */
        i = h->give;
        h->give = b->e[i].next;
        goto done;
    }
    /* what the provider cannot take is found now, and not when all has been sent */
    if (ai__batch_cloud(ai__batch_provider(&x.ask), &c, e) != TLD_OK || ai__batch_native(&c, &x.ask, &native, e) != TLD_OK) goto done;
    if ((size_t)native->len + AI__BATCH_ITEM + 64 > c.p->batch->max_bytes) {
        ai__err_set(e, AI_EARG, "%s: a request of %d bytes is too large for a batch", c.p->name, native->len);
        goto done;
    }
    x.n = h ? h->top + 1 : 1;
    if (!x.ask.fresh && ai__ask_cached(&x.ask, x.n, &reply) < 0) {
        ai__batch_hook(e);
        goto done;
    }
    snprintf(key, sizeof key, "%s#%d", x.ask.base, x.n);
    int bad = (t && !(x.type = strdup(t->name))) || ai__batch_room(b) || (reply && ai__cj_parse(reply, strlen(reply), &ro)) ||
              ai__cj_put(&l, TLD_JSTR("t", "add")) || ai__cj_put(&l, TLD_JINT("i", b->n)) || ai__cj_put(&l, TLD_JSTR("key", key)) ||
              ai__cj_put(&l, TLD_JSTR("digest", x.ask.digest)) || ai__cj_put(&l, TLD_JSTR("model", x.ask.model)) ||
              ai__cj_put(&l, TLD_JSTR("endpoint", x.ask.endpoint)) || (t && ai__cj_put(&l, TLD_JSTR("type", t->name)));
    const char *const raw[][2] = {{"request", x.ask.body}, {"prompt_cache", x.ask.prompt_cache}, {"reply", reply}};
    if (ai__batch_write(b, l, bad, raw, 3, 0, e) != TLD_OK) goto done;
    i = b->n;
    ai__batch_push(b, &x, 0);
    memset(&x, 0, sizeof x);
    if (reply) {
        ai__batch_over(b, i, ro, reply, 1, 0);
        reply = NULL;
    }
done:
    ai__batch_entry_free(&x);
    tld_strbuf_free(native);
    tld_json_obj_free(ro);
    free(reply);
    return i;
}

static int ai__batch_vqueue(ai_batch *b, const ai_opts *o, const ai_type *t, int fill, const char *fmt, va_list ap) {
    ai__err e = {0};
    va_list cp;
    char *prompt = NULL;
    int i = -1, n = -1;
    if (ai__batch_begin(b, fill ? "ai_batch_fill" : "ai_batch_text", &e) == TLD_OK) {
        va_copy(cp, ap);
        if (fmt && (!fill || t)) n = vsnprintf(NULL, 0, fmt, cp);
        va_end(cp);
        if (n < 0) ai__err_set(&e, AI_EARG, "%s", fmt && (!fill || t) ? "bad format string" : "NULL format or type");
        else if (!(prompt = malloc((size_t)n + 1))) ai__err_mem(&e);
        else {
            vsnprintf(prompt, (size_t)n + 1, fmt, ap);
            i = ai__batch_queue(b, o, t, prompt, &e);
        }
    }
    free(prompt);
    ai__batch_end(i < 0 ? TLD_FAIL : TLD_OK, &e);
    return i;
}
int (ai_batch_text)(ai_batch *b, const ai_opts *o, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int i = ai__batch_vqueue(b, o, NULL, 0, fmt, ap);
    va_end(ap);
    return i;
}
int ai__batch_fill(ai_batch *b, const ai_opts *o, const ai_type *t, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int i = ai__batch_vqueue(b, o, t, 1, fmt, ap);
    va_end(ap);
    return i;
}

/* Write that the provider has chunk k as id, or with id NULL that it does not, and why. */
static int ai__batch_settled(ai_batch *b, int k, const char *id, const char *why, ai__err *e) {
    tld_json_obj *l = NULL;
    int bad = ai__cj_put(&l, TLD_JSTR("t", id ? "sent" : "notsent")) || ai__cj_put(&l, TLD_JSTR("chunk", b->c[k].nonce)) ||
              ai__cj_put(&l, TLD_JSTR(id ? "id" : "why", id ? id : why));
    if (id) snprintf(b->c[k].id, sizeof b->c[k].id, "%s", id); /* known here, whatever becomes of the line */
    int rc = ai__batch_write(b, l, bad, NULL, 0, 1, e);
    if (!id && rc == TLD_OK) ai__batch_requeue(b, k);
    return rc;
}

/* Entry i ended with the neutral reply s, which is taken over. */
static int ai__batch_record(ai_batch *b, int i, char *s, int unpriced, ai__err *e) {
    ai__bentry *x = &b->e[i];
    tld_json_obj *l = NULL, *o = NULL;
    int rc = TLD_FAIL;
    if (!s || ai__cj_parse(s, strlen(s), &o)) {
        ai__err_mem(e);
    } else if (!ai__cj_find(o, "error") && ai__ask_store(&x->ask, x->n, s) != TLD_OK) {
        ai__batch_hook(e); /* the cache comes first: once the file has the answer nobody fetches it again */
    } else {
        const char *const raw[][2] = {{"reply", s}, {"unpriced", unpriced ? "true" : NULL}};
        int bad = ai__cj_put(&l, TLD_JSTR("t", "result")) || ai__cj_put(&l, TLD_JINT("i", i));
        rc = ai__batch_write(b, l, bad, raw, 2, 0, e);
    }
    if (rc == TLD_OK) {
        ai__batch_over(b, i, o, s, 0, unpriced);
        if (ai__ask_count(s) != TLD_OK) rc = ai__batch_hook(e);
    } else {
        free(s);
    }
    tld_json_obj_free(o);
    return rc;
}

typedef struct { ai_batch *b; int k; const ai__cloud *c; int failed; ai__err e; } ai__batch_taker;

/* One result of chunk k. What is not about a request that waits for it is passed over: a batch is read
 * again from its start when it was interrupted. */
static int ai__batch_take(void *arg, const char *id, int kind, const tld_json_obj *native) {
    ai__batch_taker *t = arg;
    ai_batch *b = t->b;
    char *end, *s = NULL;
    if (strncmp(id, b->c[t->k].nonce, 16) || id[16] != '-' || !isdigit((unsigned char)id[17])) return 0;
    long i = strtol(id + 17, &end, 10);
    if (*end || i >= b->n || b->e[i].at != AI__B_SENT || b->e[i].chunk != t->k) return 0;
    const ai__bentry *x = &b->e[i];
    const ai__provider *p = t->c->p;
    const char *slash = strchr(x->ask.model, '/');
    const ai__ask_info q = {.model = slash ? slash + 1 : x->ask.model, .has_format = x->type != NULL};
    ai__answer a = {0};
    ai_f cost = {0, 0};
    ai__err e = {0};
    if (kind == 0) {
        int rc = p->reply(native, &q, &a, &e);
        a.usage.batch = 1;
        if (a.has_usage) cost = ai__price(p->prices, p->nprices, x->ask.model, &a.usage);
        if (rc == TLD_OK) e.status = AI_OK;
    } else if (kind == 1) {
        char *body = ai__batch_dump(native);
        if (body) p->error(0, body, &e);
        else ai__err_mem(&e);
        free(body);
    } else if (kind == 2) {
        ai__err_set(&e, AI_EHTTP, "the request expired: the provider did not come to it in time (not charged for)");
    } else {
        ai__err_set(&e, AI_ECANCEL, "the request was cancelled with its batch (not charged for)");
    }
    if (e.status != AI_ENOMEM) s = ai__cloud_reply(&a, cost, &e);
    tld_json_obj_free(a.message);
    t->failed = ai__batch_record(b, (int)i, s, 0, &t->e) != TLD_OK;
    return t->failed;
}

/* Chunk k gives nothing more: what still waits for an answer failed, for the reason why, and may have been paid. */
static int ai__batch_finish(ai_batch *b, int k, const char *why, ai__err *e) {
    for (int j = 0; j < b->c[k].n; j++) {
        int i = b->c[k].i[j];
        ai__err x = {0};
        if (b->e[i].at != AI__B_SENT || b->e[i].chunk != k) continue;
        ai__err_set(&x, AI_EHTTP, "%s", why);
        if (ai__batch_record(b, i, ai__cloud_reply(&(ai__answer){0}, (ai_f){0, 0}, &x), 1, e) != TLD_OK) return TLD_FAIL;
    }
    tld_json_obj *l = NULL;
    if (fsync(b->fd)) return ai__err_set(e, AI_EIO, "cannot write %.200s: %s", b->path, strerror(errno));
    int bad = ai__cj_put(&l, TLD_JSTR("t", "ended")) || ai__cj_put(&l, TLD_JSTR("chunk", b->c[k].nonce));
    if (ai__batch_write(b, l, bad, NULL, 0, 0, e) != TLD_OK) return TLD_FAIL;
    b->c[k].over = 1;
    return TLD_OK;
}

/* Find out whether the provider has chunk k, whose submission was interrupted. TLD_OK also when that
 * cannot be told yet. */
static int ai__batch_settle(ai_batch *b, int k, ai__err *e) {
    ai__cloud c;
    char id[128] = "";
    int64_t age = (int64_t)time(NULL) - b->c[k].at;
    if (ai__batch_cloud_of(b, k, &c, e) != TLD_OK) return TLD_FAIL;
    if ((double)age > c.p->batch->keep)
        return ai__batch_finish(b, k, "the submission was interrupted, and it is too late to find out whether the provider has "
                                      "the request; it may have been charged for", e);
    int rc = c.p->batch->find(&c, b->c[k].nonce, b->c[k].n, b->c[k].at - 86400, b->c[k].until + 86400, id, e); /* a day for a clock that was set right meanwhile */
    if (rc < 0) return ai__batch_says(&c, e);
    if (rc == 1) return ai__batch_settled(b, k, id, NULL, e);
    if (rc == 0 && (int64_t)time(NULL) >= b->c[k].until + AI__BATCH_SETTLED) return ai__batch_settled(b, k, NULL, "the provider does not list it", e);
    return TLD_OK;
}

/* Send the n entries it, whose numbers are in idx, as one chunk. */
static int ai__batch_send(ai_batch *b, const ai__cloud *c, const int *idx, ai__batch_item *it, int n, ai__err *e) {
    unsigned char r[8];
    char id[128] = "", at[32], until[32], num[16];
    tld_strbuf *list = NULL;
    tld_json_obj *l = NULL;
    int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC), sent = 0, k = b->nc, rc = TLD_FAIL;
    ssize_t got = fd >= 0 ? read(fd, r, sizeof r) : -1;
    if (fd >= 0) close(fd);
    if (got != (ssize_t)sizeof r) return ai__err_set(e, AI_EIO, "cannot read /dev/urandom");
    char (*ids)[32] = malloc((size_t)n * sizeof *ids);
    ai__bchunk *ch = ids ? ai__batch_chunk(b, n) : NULL;
    if (!ch) {
        free(ids);
        return ai__err_mem(e);
    }
    for (int j = 0; j < 8; j++) snprintf(ch->nonce + 2 * j, 3, "%02x", r[j]);
    snprintf(ch->provider, sizeof ch->provider, "%s", c->p->name);
    snprintf(ch->base, sizeof ch->base, "%s", c->base);
    ch->at = (int64_t)time(NULL);
    /* a large one gets the time that a slow connection needs for it, 200 kB a second */
    double seconds = c->timeout;
    for (int j = 0; j < n; j++) seconds += (double)(it[j].n + AI__BATCH_ITEM) / 2e5;
    ch->until = ch->at + (int64_t)TLD_MIN(seconds, 1e9) + 1;
    snprintf(at, sizeof at, "%lld", (long long)ch->at);
    snprintf(until, sizeof until, "%lld", (long long)ch->until);
    int bad = tld_strbuf_alloc(&list, 64) != TLD_OK;
    for (int j = 0; j < n && !bad; j++) {
        snprintf(ids[j], sizeof ids[j], "%s-%d", ch->nonce, idx[j]);
        it[j].id = ids[j];
        ch->i[j] = idx[j];
        snprintf(num, sizeof num, "%c%d", j ? ',' : '[', idx[j]);
        bad = tld_strbuf_append(list, num) != TLD_OK;
    }
    ch->n = n;
    bad = bad || tld_strbuf_append(list, "]") != TLD_OK || ai__cj_put(&l, TLD_JSTR("t", "sending")) ||
          ai__cj_put(&l, TLD_JSTR("chunk", ch->nonce)) || ai__cj_put(&l, TLD_JSTR("provider", ch->provider)) ||
          ai__cj_put(&l, TLD_JSTR("base", ch->base));
    const char *const raw[][2] = {{"at", at}, {"until", until}, {"i", list ? TLD_STR(list) : NULL}};
    if (ai__batch_write(b, l, bad, raw, 3, 1, e) != TLD_OK) { /* nothing is sent that the file does not know */
        free(ch->i);
        b->nc--;
        goto done;
    }
    for (int j = 0; j < n; j++) b->e[idx[j]].at = AI__B_SENT, b->e[idx[j]].chunk = k;
    if ((rc = c->p->batch->submit(c, it, n, seconds, id, &sent, e)) == TLD_OK) {
        rc = ai__batch_settled(b, k, id, NULL, e);
    } else if (!sent) {
        ai__err w = {0};
        ai__batch_says(c, e);
        ai__batch_settled(b, k, NULL, e->msg, &w); /* without that line it is settled as unknown */
    } else {
        char msg[sizeof e->msg];
        memcpy(msg, e->msg, sizeof msg);
        ai__err_set(e, e->status == AI_ENOMEM ? AI_ENOMEM : AI_EHTTP,
                    "%s: %.200s: not known yet whether the provider has these %d requests; ai_batch_collect finds out, and "
                    "until then they are not sent again", c->p->name, msg, n);
    }
done:
    tld_strbuf_free(list);
    free(ids);
    return rc;
}

/* Send as many of the queued entries from the first one on as go together. 0, 1 when none is queued, or -1. */
static int ai__batch_submit_some(ai_batch *b, int *from, ai__err *e) {
    ai__cloud c;
    int n = 0, cap = 0, rc = TLD_OK, *idx = NULL;
    ai__batch_item *it = NULL;
    tld_strbuf **text = NULL;
    size_t size = 64;
    while (*from < b->n && b->e[*from].at != AI__B_QUEUED) ++*from;
    if (*from == b->n) return 1;
    const char *who = ai__batch_provider(&b->e[*from].ask);
    if (ai__batch_cloud(who, &c, e) != TLD_OK) return -1;
    for (int i = *from; i < b->n && n < c.p->batch->max_requests; i++) {
        tld_strbuf *t = NULL;
        if (b->e[i].at != AI__B_QUEUED || strcmp(ai__batch_provider(&b->e[i].ask), who)) continue;
        if (n == cap) {
            cap = cap ? 2 * cap : 16;
            int *a = realloc(idx, (size_t)cap * sizeof *a);
            if (a) idx = a;
            ai__batch_item *m = a ? realloc(it, (size_t)cap * sizeof *m) : NULL;
            if (m) it = m;
            tld_strbuf **s = m ? realloc(text, (size_t)cap * sizeof *s) : NULL;
            if (s) text = s;
            else rc = ai__err_mem(e);
        }
        if (rc == TLD_OK) rc = ai__batch_native(&c, &b->e[i].ask, &t, e);
        if (rc == TLD_OK && n && size + (size_t)t->len + AI__BATCH_ITEM > c.p->batch->max_bytes) {
            tld_strbuf_free(t);
            break; /* the next one */
        }
        if (rc != TLD_OK) {
            tld_strbuf_free(t);
            goto done;
        }
        size += (size_t)t->len + AI__BATCH_ITEM;
        idx[n] = i;
        text[n] = t;
        it[n++] = (ai__batch_item){.native = TLD_STR(t), .n = (size_t)t->len};
    }
    rc = ai__batch_send(b, &c, idx, it, n, e);
done:
    for (int i = 0; i < n; i++) tld_strbuf_free(text[i]);
    free(text);
    free(it);
    free(idx);
    return rc == TLD_OK ? 0 : -1;
}

int ai_batch_submit(ai_batch *b) {
    ai__err e = {0};
    int rc = ai__batch_begin(b, "ai_batch_submit", &e), from = 0, more = 0;
    for (int k = 0; rc == TLD_OK && k < b->nc; k++)
        if (!b->c[k].over && !b->c[k].id[0]) rc = ai__batch_settle(b, k, &e);
    while (rc == TLD_OK && !more)
        if ((more = ai__batch_submit_some(b, &from, &e)) < 0) rc = TLD_FAIL;
    return ai__batch_end(rc, &e);
}

/* Fetch the answers of chunk k, when it has ended. */
static int ai__batch_fetch(ai_batch *b, int k, ai__err *e) {
    ai__cloud c;
    ai__batch_state s = {0};
    if (ai__batch_cloud_of(b, k, &c, e) != TLD_OK) return TLD_FAIL;
    if (c.p->batch->state(&c, b->c[k].id, &s, e) != TLD_OK) {
        if (e->retry >= 0 || (double)((int64_t)time(NULL) - b->c[k].at) <= c.p->batch->keep) return ai__batch_says(&c, e);
        s.gone = 1;
    }
    if (s.gone) return ai__batch_finish(b, k, "the provider no longer has the answer; the request was charged for, unless it failed", e);
    if (!s.ended) return TLD_OK;
    ai__batch_taker t = {.b = b, .k = k, .c = &c};
    int rc = c.p->batch->results(&c, b->c[k].id, ai__batch_take, &t, e);
    if (t.failed) {
        *e = t.e;
        return TLD_FAIL;
    }
    if (rc != TLD_OK) return ai__batch_says(&c, e);
    return ai__batch_finish(b, k, "the batch ended without an answer to this request that can be read; it may be charged for", e);
}

/* Ask once about everything that is under way. The first failure is in *e, and the others go on. */
static int ai__batch_collect(ai_batch *b, ai__err *e) {
    int rc = TLD_OK;
    for (int k = 0; k < b->nc && !b->broken; k++) {
        ai__err x = {0};
        int one = TLD_OK;
        if (b->c[k].over) continue;
        if (!b->c[k].id[0]) one = ai__batch_settle(b, k, &x);
        if (one == TLD_OK && !b->c[k].over && b->c[k].id[0]) one = ai__batch_fetch(b, k, &x);
        if (one != TLD_OK && (rc == TLD_OK || (e->retry >= 0 && x.retry < 0))) *e = x;
        if (one != TLD_OK) rc = one;
    }
    return rc;
}

static ai_batch_counts ai__batch_count(const ai_batch *b) {
    ai_batch_counts n = {0};
    if (!b) return n;
    for (int i = 0; i < b->n; i++) {
        const ai__bentry *x = &b->e[i];
        if (x->at == AI__B_QUEUED) n.queued++;
        else if (x->at == AI__B_SENT) ++*(b->c[x->chunk].id[0] ? &n.sent : &n.unknown);
        else ++*(x->failed ? &n.failed : &n.done);
    }
    n.total = b->n;
    if (!b->unpriced) n.cost = AI_F(b->cost);
    return n;
}

int ai_batch_collect(ai_batch *b, ai_batch_counts *n) {
    ai__err e = {0};
    int rc = ai__batch_begin(b, "ai_batch_collect", &e);
    if (rc == TLD_OK) rc = ai__batch_collect(b, &e);
    if (n) *n = ai__batch_count(b);
    return ai__batch_end(rc, &e);
}

int ai_batch_wait(ai_batch *b, double seconds, ai_batch_counts *n) {
    ai__err e = {0};
    ai_batch_counts c = {0};
    double end = ai__cloud_now() + (seconds > 0 ? seconds : 0), pause = 1;
    int rc = ai__batch_begin(b, "ai_batch_wait", &e);
    while (rc == TLD_OK) {
        e = (ai__err){0};
        int asked = ai__batch_collect(b, &e);
        c = ai__batch_count(b);
        /* a network that fails may come back; a refused key or a full disk does not get better by waiting */
        if (asked != TLD_OK && (e.retry < 0 || (e.status != AI_ENOSERVER && e.status != AI_ELIMIT && e.status != AI_EHTTP))) rc = asked;
        else if (!c.sent && !c.unknown && c.queued)
            rc = ai__err_set(&e, AI_EARG, "%d requests in %.200s are queued and not sent: ai_batch_submit sends them", c.queued, b->path);
        if (rc != TLD_OK || (!c.sent && !c.unknown)) break;
        double left = end - ai__cloud_now();
        if (left <= 0) {
            if (asked == TLD_OK)
                ai__err_set(&e, AI_EHTTP, "%d requests in %.200s have no answer after %.0f s; the work goes on", c.sent + c.unknown, b->path,
                            seconds > 0 ? seconds : 0);
            rc = TLD_FAIL;
            break;
        }
        ai__cloud_sleep(TLD_MIN(pause, left));
        pause = TLD_MIN(2 * pause, 60);
    }
    if (n) *n = ai__batch_count(b);
    return ai__batch_end(rc, &e);
}

/* Entry i, which has ended, or NULL with *e. */
static ai__bentry *ai__batch_ended(ai_batch *b, int i, const char *what, ai__err *e) {
    static const char *const at[] = {"it is queued", "it is at the provider"};
    if (ai__batch_begin(b, what, e) != TLD_OK) return NULL;
    if (i >= 0 && i < b->n && b->e[i].at == AI__B_OVER) return &b->e[i];
    if (i < 0 || i >= b->n) ai__err_set(e, AI_EARG, "%s: no request %d, there are %d", what, i, b->n);
    else ai__err_set(e, AI_EARG, "%s: request %d has no answer yet: %s", what, i, at[b->e[i].at]);
    return NULL;
}

const char *ai_batch_get(ai_batch *b, int i) {
    ai__err e = {0};
    const char *text = NULL;
    const ai__bentry *x = ai__batch_ended(b, i, "ai_batch_get", &e);
    if (!x) return ai__batch_end(TLD_FAIL, &e), NULL;
    return ai__ask_read(&x->ask, x->reply, x->replay, NULL, NULL, &text) == TLD_OK ? text : NULL;
}

int ai__batch_get_fill(ai_batch *b, int i, void *out, const ai_type *t) {
    ai__err e = {0};
    if (!out || !t) return ai__set_error(AI_EARG, "ai_batch_get_fill: NULL argument"), TLD_FAIL;
    memset(out, 0, t->size);
    const ai__bentry *x = ai__batch_ended(b, i, "ai_batch_get_fill", &e);
    if (x && (!x->type || strcmp(x->type, t->name))) {
        ai__err_set(&e, AI_EARG, "ai_batch_get_fill: request %d asked for %.60s, not for %.60s", i, x->type ? x->type : "text", t->name);
        x = NULL;
    }
    return x ? ai__ask_read(&x->ask, x->reply, x->replay, t, out, NULL) : ai__batch_end(TLD_FAIL, &e);
}

int ai_batch_again(ai_batch *b, int i) {
    ai__err e = {0};
    ai__bentry *x = ai__batch_ended(b, i, "ai_batch_again", &e);
    if (!x) return ai__batch_end(TLD_FAIL, &e);
    /* an answer is in the cache as base#n, and the next one must not take its place */
    int n = x->n, had = !x->failed, rc = TLD_OK;
    ai__bentry *h = ai__batch_head(b, x->ask.base);
    if (had) n = h->top + 1;
    while (had && rc == TLD_OK) {
        char *s = NULL;
        had = ai__ask_cached(&x->ask, n, &s);
        free(s);
        if (had < 0) rc = ai__batch_hook(&e);
        else n += had;
    }
    if (rc == TLD_OK) {
        tld_json_obj *l = NULL;
        char key[48];
        snprintf(key, sizeof key, "%s#%d", x->ask.base, n);
        int bad = ai__cj_put(&l, TLD_JSTR("t", "again")) || ai__cj_put(&l, TLD_JINT("i", i)) || ai__cj_put(&l, TLD_JSTR("key", key));
        rc = ai__batch_write(b, l, bad, NULL, 0, 0, &e);
    }
    if (rc == TLD_OK) {
        x->n = n;
        h->top = TLD_MAX(h->top, n);
        x->at = AI__B_QUEUED;
        free(x->reply);
        x->reply = NULL;
    }
    return ai__batch_end(rc, &e);
}

int ai_batch_cancel(ai_batch *b) {
    ai__err e = {0};
    int rc = ai__batch_begin(b, "ai_batch_cancel", &e), begun = rc == TLD_OK;
    for (int k = 0; begun && k < b->nc; k++) {
        ai__cloud c;
        ai__batch_state s = {0};
        ai__err x = {0};
        int one = TLD_OK;
        if (b->c[k].over) continue;
        if (!b->c[k].id[0]) one = ai__batch_settle(b, k, &x);
        if (one == TLD_OK && !b->c[k].over && !b->c[k].id[0])
            one = ai__err_set(&x, AI_EARG, "%d requests cannot be cancelled yet: it is not known whether the provider has them", b->c[k].n);
        if (one == TLD_OK && !b->c[k].over && (one = ai__batch_cloud_of(b, k, &c, &x)) == TLD_OK &&
            ((one = c.p->batch->state(&c, b->c[k].id, &s, &x)) != TLD_OK ||
             (!s.ended && (one = c.p->batch->cancel(&c, b->c[k].id, &x)) != TLD_OK)))
            ai__batch_says(&c, &x);
        if (one != TLD_OK) {
            if (rc == TLD_OK) e = x;
            rc = one;
        }
    }
    return ai__batch_end(rc, &e);
}

#undef AI__BATCH_ITEM
#undef AI__BATCH_LINE
#undef AI__BATCH_SETTLED
#undef AI__ENV_HEADERS
#undef AI__HTTP_IDLE
#undef AI__HTTP_KEY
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
