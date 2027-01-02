/* tld.h - single-header C library: a toolbox (terminal messages, typed arrays and
 * matrices, strings, a hash map, JSON, random numbers, statistics, sorting, a k-d tree,
 * approximate string search, a thread pool, text templates and file helpers) and local
 * AI models (LLMs, decision models and embeddings) called as ordinary C functions.
 *
 * This file is the library: the declarations of every module first, each under a
 * "---- name ----" banner, then the implementation in the same order, between
 * #ifdef TLD_IMPLEMENTATION and its #endif. Manual: docs/tld.md, generated from the
 * comments in this file by tools/tlddoc.c.
 *
 * MODULES
 *   In this order, in the declarations and again in the implementation:
 *
 *     basics    core      TLD_OK and TLD_FAIL; log, warning and error messages
 *               alloc     tld_galloc: typed arrays and matrices that know their size
 *               string    tld_strbuf, a growable string
 *               path      file and directory checks, path names, the command line
 *               timing    a stopwatch
 *     data      bitfield  fixed-length bit sets
 *               hash      a string-to-string hash map
 *               json      parse, build, read, update and write JSON
 *               template  fill {{name}} placeholders in text
 *     models    ai        text, typed structs, decisions and embeddings from local models
 *     numerics  rng       random numbers and sampling from a distribution
 *               sort      sort arrays of any numeric type
 *               shuffle   shuffle arrays of any numeric type
 *               stats     mean, variance, correlation, entropy, density, AUC
 *               logsum    probabilities stored as logarithms
 *     search    kdtree    nearest neighbours among points of few dimensions
 *               bpm       approximate string search
 *     threads   tpool     a thread pool, groups of jobs and a parallel for
 *
 * USAGE
 *   In exactly one .c file of your program, before any other #include:
 *
 *       #define TLD_IMPLEMENTATION
 *       #include "tld.h"
 *
 *   and plain #include "tld.h" everywhere else. Build: cc -std=c11 prog.c -lm -lpthread.
 *   Nothing else: no libcurl, no SQLite, no cJSON (HTTP, JSON, the cache and the reviews
 *   of the ai module are done here).
 *
 *   C11 plus POSIX (pthreads, stat, realpath, sockets, poll, flock); macOS and Linux. In
 *   the TLD_IMPLEMENTATION file tld.h asks for POSIX.1-2008 itself (it defines
 *   _POSIX_C_SOURCE, _DEFAULT_SOURCE and _DARWIN_C_SOURCE when they are not set), so
 *   nothing needs -D flags; that is why tld.h comes before every system header there.
 *
 * ERRORS
 *   A function that can fail returns int: TLD_OK (0) on success, TLD_FAIL (1) on failure,
 *   with its results in pointer arguments; one that returns a pointer returns NULL on
 *   failure. Failures print an ERROR line (time, message, file and line) to stderr;
 *   lookups that just find nothing (tld_hash_get, tld_json_get_*, ...) return TLD_FAIL
 *   silently. Yes/no questions (tld_path_exists, tld_path_is_dir, tld_nearly_equal_*,
 *   tld_term_has_color) return 1 or 0, and a few functions return a plain value; each
 *   one says so. Nothing exits or aborts.
 *
 *   A NULL pointer argument is an error unless the function's comment allows it: an
 *   ERROR line and the failure value (TLD_FAIL, NULL, 0 for a 1/0 answer, NaN for a
 *   double result, -1 for an index). The free functions ignore NULL, like free().
 *
 *   Error handling is plain C: check each call and write what happens next. No macro of
 *   tld.h returns, jumps or exits. The usual shape of a function that owns something:
 *
 *       int load(const char *path, tld_strbuf **out)
 *       {
 *               tld_strbuf *b = NULL;
 *               if(tld_strbuf_alloc(&b, 256) != TLD_OK) goto fail;
 *               if(tld_strbuf_append(b, path) != TLD_OK) goto fail;
 *               *out = b;
 *               return TLD_OK;
 *       fail:
 *               tld_strbuf_free(b);
 *               return TLD_FAIL;
 *       }
 *
 *   Initialise every pointer to NULL, so the cleanup may run before an allocation
 *   happened. The failing call has already printed why; to add a line of your own use
 *   tld_error(fmt, ...), which prints and does nothing else.
 *
 *   tld_log, tld_warn, tld_error and the rich-output calls take a printf format, checked
 *   by the compiler. Print text from users or files with "%s", never as the format
 *   itself: tld_log("%s", line), not tld_log(line). The same holds for the prompts of
 *   the ai module: ai_text("%s", prompt).
 *
 *   The ai_* calls return their failure values too (TLD_FAIL, NULL, .x == NULL,
 *   .ok == 0, or -1 for a probability, as documented per call) but print nothing: ai_status() gives this thread's last code
 *   (AI_OK, AI_ENOSERVER, AI_EHTTP, ...) and ai_error() the message. Their warnings (an
 *   ignored environment value, a cache line that cannot be read or written, too many
 *   kept results) and the review notices are WARNING and LOG lines on stderr, so
 *   TLD_VERBOSE=0 silences them.
 *
 * MEMORY
 *   Objects come from an allocator (tld_strbuf_alloc(&b, ...), tld_hash_alloc,
 *   tld_kdtree_alloc, tld_rng_alloc, tld_json_parse, TLD_JSON_OBJECT, ...) and belong
 *   to the caller, who frees them with the matching free function (tld_strbuf_free,
 *   tld_hash_free, tld_kdtree_free, tld_rng_free, tld_json_obj_free, ...); every free
 *   function accepts NULL.
 *   tld_galloc memory is freed with tld_gfree, never with free(); tld_gfree sets the
 *   pointer to NULL, so freeing again on a cleanup path is harmless. A plain array a
 *   function hands back (the matches of tld_bpm_find) is freed with free(); each such
 *   function says so.
 *   Pointers handed out by an object (tld_hash_get, tld_json_get_str, ...) are borrowed
 *   and const: valid until that object changes or is freed; never write through them
 *   or free them. Sizes are int-based: a string buffer holds at most INT32_MAX - 1 bytes
 *   and refuses to grow past that.
 *
 *   What the ai_* calls return (strings, vectors, and the strings and lists in an
 *   AI_STRUCT) belongs to the library: it is const, so the compiler warns when it is
 *   passed to free(). It stays valid until ai_reset() or exit, which means memory grows
 *   with every call. A program that calls in a loop should call ai_reset() each round,
 *   once it has used or copied that round's results. When 100000 values are kept
 *   without an ai_reset(), the library prints a warning to stderr.
 *   A conversation (ai_chat_new) is the caller's: it survives ai_reset() and is freed with
 *   ai_chat_free.
 *
 * THREADS
 *   Objects have no locks: use each one from one thread at a time. The tld_thread_pool_*
 *   and tld_thread_group_* calls and tld_logsum_init are thread-safe, except that a pool
 *   or a group is freed when no other thread uses it any more; free every group of a pool
 *   before the pool. tld_progress and the TLD_START_TIMER timer keep global state.
 *   Every ai_* function may be called from any thread. Call ai_reset() only when no
 *   thread still uses returned values. Error text, status and ai_last() are per thread;
 *   ai_total() is of the whole process.
 *
 * ENVIRONMENT
 *   TLD_VERBOSE  0 errors only, 1 normal (default), 2 also tld_debug lines
 *   NO_COLOR     set and non-empty: no colour on stderr (likewise TERM=dumb)
 *
 *   For the ai module, all optional; read once, at the first ai_* call, so a later
 *   setenv() has no effect:
 *
 *   TLD_AI_HOST      Ollama base URL                      default http://localhost:11434
 *                    (plain http only; https:// fails with AI_EHTTP); not used when
 *                    ai_defaults(.send = ...) is set
 *   TLD_AI_LLM       default LLM                          default inkling-2-mini:latest
 *   TLD_AI_DECIDER   default decision model               default autotrust-jev:latest
 *   TLD_AI_EMBEDDER  default embedding model              default embeddinggemma-2:latest
 *   TLD_AI_NUM_CTX   context length sent with every LLM and embedding call that does not
 *                    set .num_ctx                         default: not sent (server decides).
 *                    Never sent to a backend (ai_backend)
 *   TLD_AI_TIMEOUT   seconds per HTTP request             default 300
 *   TLD_AI_FRESH     1 = ignore the cache                 default 0
 *   TLD_AI_DB        cache file (JSON lines)              default: no cache; "off" turns
 *                    off a cache set with ai_defaults(.db = ...)
 *   TLD_AI_REVIEWS   directory for ai_review files        default ai-reviews
 *
 *   TLD_AI_FRESH accepts 1/0, true/false, yes/no, on/off (any case); TLD_AI_NUM_CTX and
 *   TLD_AI_TIMEOUT must be positive integers. A value that does not parse is ignored with a
 *   warning.
 *
 *   TLD_AI_TIMEOUT bounds a whole request: loading the model and generating every token.
 *   On a slow machine, or with a thinking model that writes long answers, raise it (for
 *   example TLD_AI_TIMEOUT=1800). Two waits stay short whatever it says: opening the
 *   connection gives up after 5 s, and listing the server's models after 30 s. An open
 *   connection is used again by the next request that comes within 5 s.
 *
 * LIMITATIONS
 *   JSON integers that fit in 32 bits are stored exactly; larger ones are stored as
 *   double, exact only up to 2^53 (9007199254740992), so bigger values lose precision.
 *   JSON parsing is strict (RFC 8259): True, NaN, leading zeros and trailing commas are
 *   rejected. JSON keys containing '.' or '[' cannot be addressed by path.
 *   tld_progress keeps one bar at a time and is not for concurrent use from threads.
 *   POSIX only (macOS, Linux, other Unix); not Windows except through WSL.
 *
 * LOCAL MODELS
 *   The ai module calls LLMs, decision models and embedding models through the Ollama
 *   server on this machine, as ordinary C functions:
 *
 *     #define TEAM(X) X(bug, "A software defect") X(billing, "Payments and refunds")
 *     AI_CHOICE(team, "Which team should handle this ticket?", TEAM)
 *     #define FIX(X) X(str, title, "One-line summary") X(num, risk, "Risk 0 to 1")
 *     AI_STRUCT(fix, FIX)
 *     const char *ticket = "The app crashes on start and I want my money back.";
 *     const char *s = ai_text("Summarise:\n%s", ticket);
 *     double p = ai_yesno("Is a refund being requested?", ticket);
 *     struct team_answer t = ai_choose(team, ticket);
 *     struct fix f;
 *     int rc = ai_fill(&f, fix, "Propose a fix for:\n%s", ticket);
 *     ai_vec v = ai_embed(ticket);
 *
 *   Every call that needs the server probes GET /api/version first; with no server
 *   every such call fails fast with AI_ENOSERVER, and the probe is retried at most
 *   every 5 s.
 *
 *   The members of an AI_STRUCT are X(kind, member, "description") entries. The kinds:
 *
 *     str num int bool        const char *, double, long, int
 *     strs nums ints bools    a list of them: s.m.n values at s.m.v[i], maybe none
 *     list(T)                 a list of struct T, an AI_STRUCT defined earlier
 *     opt(kind)               any kind above, which the model may leave out: s.m.set is 1
 *                             when it gave a value, s.m.v is the value (else 0)
 *
 *   Up to three numbers may follow the description, min, max, max_len, 0 for no bound:
 *   the fewest and the most entries of a list, and the most characters of a string or of
 *   each string of a list (a plain string writes 0, 0 first). A reply that does not fit
 *   the struct is retried. A single struct inside another is not supported.
 *
 *   #define ISSUE(X) X(str, title, "One-line summary", 0, 0, 120) \
 *                    X(opt(int), line, "Line number, left out when unknown")
 *   AI_STRUCT(issue, ISSUE)
 *   #define NOTES(X) X(strs, facts, "One fact per entry", 0, 10) \
 *                    X(list(issue), issues, "One entry per problem")
 *   AI_STRUCT(notes, NOTES)
 *   struct notes s;
 *   if (ai_fill(&s, notes, "Read this report:\n%s", "main.c:12 leaks") != TLD_OK) return 1;
 *   for (int i = 0; i < s.facts.n; i++) puts(s.facts.v[i]);
 *   for (int i = 0; i < s.issues.n; i++)
 *       if (s.issues.v[i].line.set) printf("line %ld\n", s.issues.v[i].line.v);
 *
 *   In a conversation the model can call tools of the program; an AI_STRUCT holds a
 *   tool's arguments. Give every call its result, in order, and run the model again until
 *   a reply calls no tool:
 *
 *   #define READ(X) X(str, path, "The file to read") \
 *                   X(opt(int), limit, "Most lines to read, default all")
 *   AI_STRUCT(read_args, READ)
 *   ai_chat *c = ai_chat_new(AI_OPTS(.system = "Use the tools when they help."));
 *   ai_chat_tool(c, "read", "Read a text file", read_args);
 *   ai_chat_user(c, "%s", "What is in notes.txt?");
 *   const char *reply;
 *   while ((reply = ai_chat_run(c)) && ai_chat_calls(c) > 0)
 *       for (int i = 0; i < ai_chat_calls(c); i++) {
 *           struct read_args a;
 *           if (ai_chat_args(c, i, &a, read_args) != TLD_OK)
 *               ai_chat_result(c, i, "error: %s", ai_error());
 *           else
 *               ai_chat_result(c, i, "%s, %ld lines: ...", a.path, a.limit.set ? a.limit.v : 99);
 *       }
 *   if (reply) puts(reply);
 *   ai_chat_free(c);
 *
 *   With several tools, ai_chat_call(c, i).name says which one a call is for. Records,
 *   labels and tools known only at run time: ai_fill_dyn, ai_choose_dyn, ai_rate_dyn and
 *   ai_chat_tool_dyn, with an ai_type or ai_labels the program fills.
 *
 * STREAMING
 *   With .on_text set, ai_text_with and ai_chat_run hand over the reply's text in pieces
 *   while the model writes it, and still return the whole text:
 *
 *   static int show(void *arg, const char *piece) {
 *       fputs(piece, arg);
 *       fflush(arg);
 *       return 0; // non-zero: stop, and the call fails with AI_ECANCEL
 *   }
 *   static void tell(void) {
 *       const char *story = ai_text_with(AI_OPTS(.on_text = show, .on_text_arg = stdout),
 *                                        "Tell a short story");
 *       if (!story) fprintf(stderr, "%s\n", ai_error());
 *   }
 *
 *   on_text runs in the calling thread, in order, before the call returns, and must not call
 *   the AI functions. Joined, the pieces are the returned string; an empty reply gives none. A
 *   call can fail after pieces were delivered: NULL still means there is no reply.
 *   ai_chat_run does not retry an attempt that delivered a piece. Thinking and tool calls
 *   are not delivered: read ai_last()->thinking and ai_chat_calls afterwards. A reply from
 *   the cache comes as one piece. TLD_AI_TIMEOUT covers the whole request, the time spent
 *   in on_text too. ai_fill, decisions and embeddings ignore .on_text.
 *
 * SERVER MEMORY
 *   On a machine that can hold only one model, start Ollama with
 *   OLLAMA_MAX_LOADED_MODELS=1; the server then swaps models safely between requests.
 *
 * DEFAULTS SET IN CODE
 *   ai_defaults(AI_CONFIG(.host = "http://localhost:11434", .llm = "inkling-2-mini",
 *                         .decider = "autotrust-jev", .embedder = "embeddinggemma-2",
 *                         .opts = AI_OPTS(.temperature = AI_F(0.2))));
 *
 *   Each field that is set (a non-NULL string, an ai_i with .set, a non-NULL .opts)
 *   replaces the built-in default; an environment variable, if set, still wins, and
 *   per-call options win over both. Each call replaces the previous one's settings;
 *   ai_defaults(NULL) resets to the built-ins. Strings and .opts are copied. Invalid
 *   input (a host that is not http://, an empty model name, a number <= 0) changes
 *   nothing and returns TLD_FAIL. db is read when the cache is first opened, so a later
 *   change has no effect on that run; reviews is read by each ai_review call. .opts is
 *   merged field by field under each call's options, for text calls only (its .model
 *   is ignored); embeddings take .embed_dimensions as their default dimensions. Calls
 *   in flight keep the settings they started with. Vectors from different embedders
 *   are not comparable: programs that store vectors should store the embedder's name
 *   next to them.
 *
 * WITHOUT A SERVER
 *   ai_defaults(AI_CONFIG(.send = fn, .send_arg = p)) makes fn answer the requests in place of
 *   the Ollama server, say from a model loaded in the same process. fn gets the method,
 *   path and JSON body that would be sent by HTTP and returns the JSON reply; ai_send_fn lists
 *   the four requests and the rules for fn, also how it streams a reply. No socket is
 *   opened and TLD_AI_HOST is not used; ai_last()->host is "in-process". Everything else,
 *   the cache too, works as with a server.
 *   .send follows the rules above, but there is no environment variable for it;
 *   ai_defaults(NULL) goes back to the server.
 *
 * LOCAL AND OTHER MODELS IN ONE PROGRAM
 *   ai_backend("mine", fn, arg) makes fn, an ai_send_fn too, answer for the models named
 *   "mine/...", in .model or in any model setting. All other models stay where they were, so
 *   one program can draft with a local model and check with another one:
 *
 *     const char *draft = ai_text("Summarise:\n%s", "The app crashes on start.");
 *     if (!draft) return 1;
 *     const char *better = ai_text_with(AI_OPTS(.model = "mine/large"), "Improve:\n%s", draft);
 *
 *   It needs no Ollama server for its models. Text, structs, conversations with tools,
 *   streaming, the cache and ai_parallel work alike. ai_backend says what fn gets and returns.
 *   A backend may have the codes AI_EAUTH, AI_ELIMIT, AI_EREFUSED and AI_ELENGTH too.
 *
 *   Requests to a backend can cost money. ai_last() has the tokens, the part of them that came
 *   from the provider's prompt cache, and the cost of the last request in dollars, unset when it
 *   is not known; ai_total() sums up all requests of the process, with the attempts that failed
 *   or did not fit. A replay from TLD_AI_DB costs 0. ai_fill and ai_chat_run make up to three
 *   attempts at a reply that fits, each of them paid for (.max_retries sets the number); a
 *   request that failed is not made again. Conversations ask the provider to keep their
 *   prompt for 5 minutes, which makes the next turn cheaper; .prompt_cache changes that.
 *
 * CLOUD MODELS
 *   Opt-in only. A cloud model is one whose /api/tags entry has "remote_host"; it is
 *   reached through the local server like any other (tld.h does no HTTPS). A backend that the
 *   program registers (ai_backend) may reach one in its own way: tld_cloud.h, a header of
 *   its own that needs libcurl, does so for Claude models. The defaults
 *   are local models, so prompts leave the machine only when such a model is named in
 *   TLD_AI_LLM, TLD_AI_DECIDER, TLD_AI_EMBEDDER or .model. A server that is not signed in answers
 *   with an HTTP error, which comes back as AI_EHTTP with the server's message.
 *
 * CACHE AND REPLAY
 *   Every answered request is appended to TLD_AI_DB as one JSON line
 *   {key, endpoint, model, digest, request, response, seconds, created}, under
 *   flock(LOCK_EX), so several processes can share the file. The key is FNV-1a 64 of
 *   endpoint, model digest and request body, plus "#n" for the n-th identical request
 *   in the process; a rerun therefore replays finished calls in order, and a retry is
 *   a new call. n advances only when an answer is obtained, so a transient failure
 *   does not shift the replay. The digest stops an updated model from replaying old
 *   answers; for a model of a backend it is "backend:" and the backend's name.
 *   TLD_AI_FRESH=1 or .fresh = 1 skips the lookup (the answer is still stored).
 *
 * HUMAN REVIEW
 *   ai_review(what, payload) writes TLD_AI_REVIEWS/<key>.json =
 *   {"what":..., "payload":..., "status":"open", "answer":null} and returns NULL (with
 *   ai_status() == AI_OK) while the review is open. A person edits the file, sets
 *   "status" to "done" and "answer" to a string; the next run returns that answer.
 *
 * LICENCE: MIT, see the end of tld.h.
 */
/* Single-header use: the file with TLD_IMPLEMENTATION needs POSIX.1-2008 and the
 * BSD/XSI extras (realpath, localtime_r, strnlen, ...). A strict -std=c11 build
 * hides them on glibc, so ask for them here, before the first system header. */
#if defined(TLD_IMPLEMENTATION) && !defined(TLD__FEATURES)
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

#ifndef TLD_H
#define TLD_H

/* The standard headers the declarations need. */
#include <float.h>
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- core -------------------------------------------------------------------------- */
/* core: the return codes TLD_OK and TLD_FAIL, timestamped log, warning and error
 * messages and rich terminal output on stderr. No message changes errno, so code can log
 * and then report it. Every other module builds on these. */


/* Version of tld.h. */
#define TLD_VERSION "0.5.0"

/* TLD_API: the linkage of every public tld function and variable, extern (extern "C" in
 * C++). Define it before including tld.h to add attributes (visibility, dllexport). */
#ifndef TLD_API
#ifdef __cplusplus
#define TLD_API extern "C"
#else
#define TLD_API extern
/* Internal, for the implementation of tld only: the three macros below end in goto ERROR,
 * so a function that uses one needs an ERROR: label. Programs check return codes
 * themselves (see TLD_OK).
 *
 * TLD__ERROR_MSG(fmt, ...): print a timestamped ERROR line with file and line to stderr
 * (always, whatever TLD_VERBOSE says) and goto ERROR. The enclosing function needs an
 * ERROR: label. */
#define TLD__ERROR_MSG(...) do {                                     \
                TLD__LITERAL(__VA_ARGS__);                      \
                tld__message_at(TLD__MSG_ERROR, __FILE__, __LINE__, __VA_ARGS__); \
                goto ERROR;                                     \
        }while (0)

/* The string literal "Function \"x\" failed." with x macro-expanded; used by TLD__RUN. */
#define TLD__FAILED(x)  "Function \"" TLD__TOSTRING(x) "\" failed."

/* TLD__RUN(EXP): evaluate EXP (a call returning TLD_OK/TLD_FAIL); if it is not TLD_OK, print
 * Function "EXP" failed. as an ERROR line with file and line and goto ERROR. The
 * enclosing function needs an ERROR: label. */
#define TLD__RUN(EXP) do {                                           \
                if((EXP) != TLD_OK){                                \
                        tld__message_at(TLD__MSG_ERROR, __FILE__, __LINE__, "%s", TLD__FAILED(EXP)); \
                        goto ERROR;                             \
                }                                               \
        } while (0)

/* TLD__ASSERT(TEST, fmt, ...): if TEST is false, print "Assertion failed: TEST" and the
 * printf-style message as ERROR lines (with file and line) and goto ERROR. The message
 * is required. Active in all builds; the enclosing function needs an ERROR: label. */
#define TLD__ASSERT(TEST,...) do {                                   \
                TLD__LITERAL(__VA_ARGS__);                      \
                if(!(TEST)) {                                   \
                        tld__message_at(TLD__MSG_ERROR, __FILE__, __LINE__, "Assertion failed: %s", #TEST); \
                        tld__message_at(TLD__MSG_ERROR, __FILE__, __LINE__, __VA_ARGS__); \
                        goto ERROR;                             \
                }                                               \
        } while (0)

#endif
#endif

/* TLD__STRINGIFY(x) turns the token x into a string literal without expanding it;
 * TLD__TOSTRING(x) expands x first, so TLD__TOSTRING(__LINE__) gives "42". */
#define TLD__STRINGIFY(x) #x
#define TLD__TOSTRING(x) TLD__STRINGIFY(x)

/* Return codes of every tld function that can fail: TLD_OK (0) on success, TLD_FAIL (1) on
 * failure. Check each call and decide what happens next; no tld macro returns or jumps
 * for you:
 *
 *   tld_strbuf *b = NULL;
 *   if(tld_strbuf_alloc(&b, 64) != TLD_OK){
 *           return 1;
 *   }
 *   tld_strbuf_free(b);
 */
#define TLD_OK              0
#define TLD_FAIL            1

/* Smaller / larger of a and b, with the usual arithmetic conversions (int and double
 * give double). Each argument is evaluated exactly once, so TLD_MAX(i++, n) is safe.
 * A GNU statement expression (gcc, clang): not for constant expressions such as a
 * file-scope array size. */
#define TLD_MIN(a,b)          TLD__MINMAX(<, a, b, __COUNTER__)
#define TLD_MAX(a,b)          TLD__MINMAX(>, a, b, __COUNTER__)
#define TLD__MINMAX(op, a, b, n) TLD__MINMAX_(op, a, b, n)
#define TLD__MINMAX_(op, a, b, n)                                       \
        __extension__({                                                 \
                __typeof__(a) tld__a##n = (a);                          \
                __typeof__(b) tld__b##n = (b);                          \
                tld__a##n op tld__b##n ? tld__a##n : tld__b##n;         \
        })

/* Every message macro checks at compile time that its format is a string literal:
 * "" fmt only compiles for a literal, and the check costs nothing at run time. A
 * compile error at TLD__LITERAL means text was passed as the format, which would
 * read or write random memory if it contained a %: print it with "%s" instead,
 * e.g. tld_log("%s", text). */
#define TLD__LITERAL_FIRST(f, ...) f
#define TLD__LITERAL(...) ((void)sizeof("" TLD__LITERAL_FIRST(__VA_ARGS__, ~)))

/* Message types for tld__message and tld__message_at. */
#define TLD__MSG_LOG 0
#define TLD__MSG_WARNING 1
#define TLD__MSG_ERROR 2

/* tld_log(fmt, ...) / tld_warn(fmt, ...): print a timestamped LOG or WARNING line
 * (printf-style, newline added) to stderr. Silent when TLD_VERBOSE=0.
 * tld_error(fmt, ...): print a timestamped ERROR line that also names the file and line
 * of the call, always, whatever TLD_VERBOSE says. All three only print: they do not
 * return, jump or exit, so the caller writes what happens next.
 *
 *   const char *path = "/";
 *   tld_log("checking %s", path);
 *   if(!tld_path_is_dir(path)){
 *           tld_error("%s is not a directory", path);
 *           return 1;
 *   }
 */
#define tld_log(...) (TLD__LITERAL(__VA_ARGS__), tld__message(TLD__MSG_LOG, __VA_ARGS__))
#define tld_warn(...) (TLD__LITERAL(__VA_ARGS__), tld__message(TLD__MSG_WARNING, __VA_ARGS__))
#define tld_error(...) (TLD__LITERAL(__VA_ARGS__), \
                        tld__message_at(TLD__MSG_ERROR, __FILE__, __LINE__, __VA_ARGS__))

/* The functions behind tld_log, tld_warn and tld_error: print a timestamped message of
 * type TLD__MSG_* (printf-style, newline added) to stderr; tld__message_at adds file and
 * line to an ERROR line. LOG and WARNING lines are dropped when TLD_VERBOSE=0; errors
 * never are. Use the macros. */
TLD_API void tld__message(uint8_t type, const char *format, ...)
        __attribute__((format(printf, 2, 3)));
TLD_API void tld__message_at(uint8_t type, const char *file, int line, const char *format, ...)
        __attribute__((format(printf, 4, 5)));

/* The TLD_VERBOSE level: 0, 1 (the default, also for unset or unparsable values) or 2.
 * A single digit is accepted; the variable is read on every call. */
TLD_API int tld_verbosity(void);

/* 1 if stderr gets colour: it is a terminal, NO_COLOR is unset or empty and TERM is
 * not "dumb"; 0 otherwise. */
TLD_API int tld_term_has_color(void);

/* Rich terminal output. Everything goes to stderr, so stdout keeps only a program's
 * results. Colour and symbols are used only when stderr is a terminal and NO_COLOR is
 * not set. TLD_VERBOSE sets how much is shown: 0 errors only, 1 normal (default),
 * 2 also tld_debug lines.
 *
 *   int n = 40;
 *   tld_section("Aligning %d sequences", n);   // ── Aligning 40 sequences ────────
 *   tld_kv("model", "%s", "inkling-2-mini");   //    model     inkling-2-mini
 *   tld_success("done in %.1f s", 1.9);        //  ✓ done in 1.9 s
 *   tld_debug("seed %u", 42u);                 //  · seed 42      (TLD_VERBOSE=2)
 *   for(int i = 0; i < n; i++){
 *           tld_progress(i + 1, n, "aligning");   // aligning [####....]  58% 23/40
 *   }
 */
#define tld_section(...) (TLD__LITERAL(__VA_ARGS__), tld__section(__VA_ARGS__))
#define tld_kv(KEY, ...) (TLD__LITERAL(__VA_ARGS__), tld__kv(KEY, __VA_ARGS__))
#define tld_success(...) (TLD__LITERAL(__VA_ARGS__), tld__success(__VA_ARGS__))
#define tld_debug(...) (TLD__LITERAL(__VA_ARGS__), tld__debug(__VA_ARGS__))

/* The functions behind tld_section, tld_kv, tld_success and tld_debug (printf-style, a
 * newline is added). Use the macros. */
TLD_API void tld__section(const char *format, ...) __attribute__((format(printf, 1, 2)));
TLD_API void tld__kv(const char *key, const char *format, ...)
        __attribute__((format(printf, 2, 3)));
TLD_API void tld__success(const char *format, ...) __attribute__((format(printf, 1, 2)));
TLD_API void tld__debug(const char *format, ...) __attribute__((format(printf, 1, 2)));

/* Progress of a loop: call with done = 1..total. On a terminal one line is redrawn
 * (only when the percentage changes); otherwise only the final line is printed. Not
 * meant to be called from several threads at once. */
TLD_API void tld_progress(long done, long total, const char *label);

/* Internal, for the implementation of tld only: the three macros below end in goto ERROR,
 * so a function that uses one needs an ERROR: label. Programs check return codes
 * themselves (see TLD_OK).
 *
 * TLD__ERROR_MSG(fmt, ...): print a timestamped ERROR line with file and line to stderr
 * (always, whatever TLD_VERBOSE says) and goto ERROR. The enclosing function needs an
 * ERROR: label. */
#define TLD__ERROR_MSG(...) do {                                     \
                TLD__LITERAL(__VA_ARGS__);                      \
                tld__message_at(TLD__MSG_ERROR, __FILE__, __LINE__, __VA_ARGS__); \
                goto ERROR;                                     \
        }while (0)

/* The string literal "Function \"x\" failed." with x macro-expanded; used by TLD__RUN. */
#define TLD__FAILED(x)  "Function \"" TLD__TOSTRING(x) "\" failed."

/* TLD__RUN(EXP): evaluate EXP (a call returning TLD_OK/TLD_FAIL); if it is not TLD_OK, print
 * Function "EXP" failed. as an ERROR line with file and line and goto ERROR. The
 * enclosing function needs an ERROR: label. */
#define TLD__RUN(EXP) do {                                           \
                if((EXP) != TLD_OK){                                \
                        tld__message_at(TLD__MSG_ERROR, __FILE__, __LINE__, "%s", TLD__FAILED(EXP)); \
                        goto ERROR;                             \
                }                                               \
        } while (0)

/* TLD__ASSERT(TEST, fmt, ...): if TEST is false, print "Assertion failed: TEST" and the
 * printf-style message as ERROR lines (with file and line) and goto ERROR. The message
 * is required. Active in all builds; the enclosing function needs an ERROR: label. */
#define TLD__ASSERT(TEST,...) do {                                   \
                TLD__LITERAL(__VA_ARGS__);                      \
                if(!(TEST)) {                                   \
                        tld__message_at(TLD__MSG_ERROR, __FILE__, __LINE__, "Assertion failed: %s", #TEST); \
                        tld__message_at(TLD__MSG_ERROR, __FILE__, __LINE__, __VA_ARGS__); \
                        goto ERROR;                             \
                }                                               \
        } while (0)

/* ---- alloc ------------------------------------------------------------------------- */
/* alloc: tld_galloc and tld_gfree, zeroed, typed 1D arrays and 2D matrices that remember
 * their dimensions. For any other memory use malloc, calloc, realloc and free. */


/* tld_galloc(&a, n): a = zeroed array of n elements of a's element type.
 * tld_galloc(&m, n, k): m = zeroed n x k matrix, used as m[i][j]; the rows share one
 * contiguous block. Any element type (numbers, pointers, structs) whose alignment malloc
 * provides; a more strictly aligned type is a compile error. An expression: TLD_OK, or
 * TLD_FAIL with an ERROR line (n < 1, k < 0, a size that overflows, no memory), and
 * then the pointer is unchanged; the compiler warns when the result is not used. The
 * pointer should be NULL beforehand (an existing block is not freed or resized). Free
 * with tld_gfree; tld_galloc_dim1 and tld_galloc_dim2 give the dimensions back.
 *
 *   double **m = NULL;
 *   if(tld_galloc(&m, 3, 4) != TLD_OK){
 *           return 1;
 *   }
 *   m[2][3] = 1.0;
 *   tld_gfree(m);
 */
#define tld_galloc(...) TLD__GALLOC_ARGS(__VA_ARGS__)

/* tld_gfree(p): free memory from tld_galloc (1D or 2D) and set p to NULL, so a second
 * tld_gfree(p) on a cleanup path is harmless. p must be an lvalue (a variable, field or
 * element); a NULL p is fine. Never pass tld_galloc memory to free(). */
#define tld_gfree(a)                                                    \
        do {                                                            \
                tld__gfree(a);                                          \
                (a) = NULL;                                             \
        } while (0)

/* Dimensions of a tld_galloc block: rows (n) into *d, and columns (k, 0 for a 1D array)
 * into *d. TLD_FAIL if ptr is NULL. Only valid for memory from tld_galloc. */
TLD_API int tld_galloc_dim1(void *ptr, uint32_t *d);
TLD_API int tld_galloc_dim2(void *ptr, uint32_t *d);

/* The function behind tld_gfree: frees a tld_galloc block and its 2D data block. NULL is
 * ignored. */
TLD_API void tld__gfree(void *p);

/* Argument counting for tld_galloc: TLD__NARG3(...) is the number of its 1 to 3
 * arguments. */
#define TLD__XARG3(_0, _1, _2, _3, ...) _3
#define TLD__NARG3(...) TLD__XARG3(__VA_ARGS__, 3, 2, 1, 0)

/* A compile error when the element type T needs more alignment than malloc gives. */
#define TLD__GALLOC_ALIGN(T)                                            \
        ((void)sizeof(struct {                                          \
                _Static_assert(_Alignof(__typeof__(T)) <= _Alignof(max_align_t), \
                               "tld_galloc: element type aligned beyond malloc"); \
                char tld__unused;                                       \
        }))

/* tld_galloc with 1 argument (an error: too few), with 2 (a 1D array) and with 3 (a 2D
 * matrix). Use tld_galloc. */
#define TLD__XGALLOC_ARGS_1(a) tld__galloc_too_few()
#define TLD__XGALLOC_ARGS_2(a, b)                                       \
        (TLD__GALLOC_ALIGN(**(a)),                                      \
         tld__galloc_set((a), sizeof(*(a)), sizeof(**(a)), sizeof(**(a)), (b), 0))
#define TLD__XGALLOC_ARGS_3(a, b, c)                                    \
        (TLD__GALLOC_ALIGN(***(a)),                                     \
         tld__galloc_set((a), sizeof(*(a)), sizeof(**(a)), sizeof(***(a)), (b), (c)))

/* Dispatch from tld_galloc to TLD__XGALLOC_ARGS_<number of arguments>. Use tld_galloc. */
#define TLD__XXGALLOC_ARGS(N, ...) TLD__XGALLOC_ARGS_##N(__VA_ARGS__)
#define TLD__XGALLOC_ARGS(N, ...) TLD__XXGALLOC_ARGS(N, __VA_ARGS__)
#define TLD__GALLOC_ARGS(...) TLD__XGALLOC_ARGS(TLD__NARG3(__VA_ARGS__), __VA_ARGS__)

/* Internal: called by tld_galloc with a single argument; prints an error, returns
 * TLD_FAIL. */
TLD_API int tld__galloc_too_few(void);

/* Internal back end of tld_galloc: allocates a zeroed block of dim1 entries of rsize
 * bytes behind a hidden header that records dim1 and dim2, with dim2 > 0 also a zeroed
 * dim1 x dim2 data block of tsize-byte elements and the row pointers into it, and stores
 * the block's address in the pointer out points to (psize is that pointer's size).
 * TLD_FAIL with an ERROR line on failure (dim1 < 1, dim2 < 0, overflow, no memory). */
TLD_API int tld__galloc_set(void *out, size_t psize, size_t rsize, size_t tsize, int dim1,
                            int dim2) __attribute__((warn_unused_result));

/* Internal, for the implementation of tld only: checked allocation macros that end in
 * goto ERROR, so a function that uses one needs an ERROR: label. Programs use malloc,
 * calloc, realloc and free.
 *
 * TLD__MMALLOC(p, size): p = malloc(size), zero-filled. p must be NULL beforehand and size
 * non-zero; either mistake, or running out of memory, prints an error and does goto
 * ERROR (the enclosing function needs an ERROR: label). Free with TLD__MFREE. */
#define TLD__MMALLOC(p, size)                                                \
        do {                                                            \
                if ((p) != NULL) {                                      \
                        TLD__ERROR_MSG("malloc on a nun-null pointer");      \
                }                                                       \
                if ((size) == 0) {                                      \
                        TLD__ERROR_MSG("malloc of size %zu failed", (size_t)(size)); \
                }                                                       \
                if (((p) = malloc(size)) == NULL) {                     \
                        TLD__ERROR_MSG("malloc of size %zu failed", (size_t)(size)); \
                }                                                       \
                memset(p, 0, size);                                     \
        } while (0)

/* TLD__MMALLOC_ALIGNED: like TLD__MMALLOC, for a struct whose declaration asks for more alignment
 * than malloc guarantees (16 bytes on 64-bit), e.g. __attribute__((aligned(64))). Using
 * plain malloc for such a struct breaks the promise the declaration makes to the compiler
 * (undefined behaviour; UBSan reports "misaligned address ... requires 64 byte alignment").
 * Pass the struct's own alignment: TLD__MMALLOC_ALIGNED(p, sizeof(struct s), _Alignof(struct s)).
 * C11 aligned_alloc requires the size to be a multiple of the alignment, so the size is
 * rounded up. The block is freed with plain free(), so TLD__MFREE works unchanged. On failure
 * an error is printed and goto ERROR; the enclosing function needs an ERROR: label. */
#define TLD__MMALLOC_ALIGNED(p, size, align)                                 \
        do {                                                            \
                if ((p) != NULL) {                                      \
                        TLD__ERROR_MSG("malloc on a nun-null pointer");      \
                }                                                       \
                if ((size) == 0) {                                      \
                        TLD__ERROR_MSG("malloc of size %zu failed", (size_t)(size)); \
                }                                                       \
                if (((p) = aligned_alloc((align),                       \
                                         (((size) + (align) - 1) / (align)) * (align))) == NULL) { \
                        TLD__ERROR_MSG("aligned malloc of size %zu (alignment %zu) failed", \
                                  (size_t)(size), (size_t)(align));     \
                }                                                       \
                memset(p, 0, size);                                     \
        } while (0)

/* TLD__MREALLOC(p, size): resize p to size bytes (malloc when p is NULL). Bytes beyond the old
 * size are not zeroed. On failure p is unchanged, an error is printed and goto ERROR;
 * size 0 is an error. The enclosing function needs an ERROR: label. */
#define TLD__MREALLOC(p, size)                                               \
        do {                                                            \
                void *tmpp;                                             \
                if ((size) == 0) {                                      \
                        TLD__ERROR_MSG("malloc of size %zu failed", (size_t)(size)); \
                }                                                       \
                if ((p) == NULL) {                                      \
                        tmpp = malloc(size);                            \
                } else {                                                \
                        tmpp = realloc((p), (size));                    \
                }                                                       \
                if (tmpp != NULL) {                                     \
                        (p) = tmpp;                                     \
                } else {                                                \
                        TLD__ERROR_MSG("realloc for size %zu failed", (size_t)(size)); \
                }                                                       \
        } while (0)

/* TLD__MFREE(p): free(p) and set p to NULL. For memory from TLD__MMALLOC, TLD__MREALLOC or malloc (use
 * tld_gfree for tld_galloc memory). p must be an lvalue; a NULL p is fine. */
#define TLD__MFREE(p)                                                        \
        do {                                                            \
                free(p);                                                \
                (p) = NULL;                                             \
        } while (0)

/* ---- string ------------------------------------------------------------------------ */
/* string: tld_strbuf, a growable NUL-terminated byte buffer (append, prepend, copy).
 * Inspired by the rayfork str code by Sas Luca. */


/* A growable byte buffer: len bytes at str, always followed by a NUL, in alloc_len
 * bytes. TLD_STR(b) gives it as char *. Appending may move str, so do not keep that
 * pointer across changes. Create with tld_strbuf_alloc, free with tld_strbuf_free.
 * A buffer holds at most INT32_MAX - 1 bytes; an append that would pass that fails
 * with an error and leaves the buffer unchanged. */
typedef struct tld_strbuf {
        uint8_t* str;
        int32_t len;
        int32_t alloc_len;
} tld_strbuf;

/* TLD_STR(b): the contents of the tld_strbuf * b as char *; TLD_STRLEN(b): its length in
 * bytes. */
#define TLD_STR(X) ((char*)(X)->str)
#define TLD_STRLEN(X) (X)->len

/* A new empty buffer in *buffer with size bytes reserved (0 means 1024; size < 0 is an
 * error). It grows as needed. Free with tld_strbuf_free. */
TLD_API int tld_strbuf_alloc(tld_strbuf **buffer, int size);

/* Free a buffer; NULL is ignored. */
TLD_API void tld_strbuf_free(tld_strbuf *b);

/* Empty the buffer (len 0); the memory is kept. */
TLD_API int tld_strbuf_clear(tld_strbuf *b);

/* Replace the contents of t with a copy of s; t grows as needed. */
TLD_API int tld_strbuf_copy(tld_strbuf *t, tld_strbuf *s);

/* Append the NUL-terminated string content to b; b grows as needed. */
TLD_API int tld_strbuf_append(tld_strbuf *b, const char *content);

/* Append the n bytes at s to b (they may include NUL bytes; the buffer is still
 * NUL-terminated after them). s may point into b, and may be NULL when n is 0. */
TLD_API int tld_strbuf_append_n(tld_strbuf *b, const char *s, size_t n);

/* Append the single character c to b. */
TLD_API int tld_strbuf_append_char(tld_strbuf *b, char c);

/* Insert the NUL-terminated string content at the start of b. */
TLD_API int tld_strbuf_prepend(tld_strbuf *b, const char *content);

/* ---- path -------------------------------------------------------------------------- */
/* path: file and directory checks, absolute paths, file and directory names of a
 * path, and capturing the command line. */

/* Predicates: 1 or 0, never a message (a NULL path prints an error and gives 0).
 * tld_path_exists: 1 if path exists (a file, directory or anything else stat() sees).
 * tld_path_is_dir: 1 if path is a directory (following symlinks). */
TLD_API int tld_path_exists(const char *path);
TLD_API int tld_path_is_dir(const char *path);

/* Create the directory dir (mode 0700; its parent must exist). TLD_OK when it was created
 * or already exists as a directory (silently); TLD_FAIL with an error otherwise, also when
 * a file of that name exists. */
TLD_API int tld_path_mkdir(const char *dir);

/* Functions with a tld_strbuf ** result share one rule: a non-NULL *out is cleared and
 * reused, a NULL *out gets a new buffer (free it with tld_strbuf_free). On failure (with
 * an error printed) a buffer the call allocated is freed and *out is left unchanged; a
 * caller's buffer stays the caller's, possibly cleared. */

/* The absolute, symlink-free path of the existing file or directory path into *full.
 * TLD_FAIL when it does not exist. */
TLD_API int tld_path_full(tld_strbuf **full, const char *path);

/* The part of path after the last '/' into *out. TLD_FAIL when that part is empty (path is
 * empty or ends in '/'). */
TLD_API int tld_path_filename(const char *path, tld_strbuf **out);

/* The part of path before the last '/' into *out ("/" for "/name"). TLD_FAIL when path
 * contains no '/'. */
TLD_API int tld_path_dirname(const char *path, tld_strbuf **out);

/* The whole contents of the file at path into *out; the bytes may include NUL. TLD_FAIL
 * when it cannot be opened or read (the error names the file and the reason) or is
 * larger than a buffer holds (INT32_MAX - 1 bytes). */
TLD_API int tld_path_read(const char *path, tld_strbuf **out);

/* argv[0] .. argv[argc - 1], each followed by a space, into *cmdline: for recording
 * how a program was run. */
TLD_API int tld_cmdline_capture(tld_strbuf **cmdline, const int argc, char *const argv[]);

/* ---- timing ------------------------------------------------------------------------ */
/* timing: one global wall-clock stopwatch that logs the elapsed seconds on stderr. */

/* end 0 starts the stopwatch; 1 logs "exec time: 1.23s" (a LOG line on stderr). One
 * global timer (static state, not thread-safe). */
TLD_API void tld__timer(int end);

/* Complete statements (they include the semicolon): TLD_START_TIMER starts the
 * stopwatch, TLD_END_TIMER prints the elapsed time (tld__timer(0) / (1)). */
#define TLD_START_TIMER tld__timer(0);
#define TLD_END_TIMER tld__timer(1);

/* ---- bitfield ---------------------------------------------------------------------- */
/* bitfield: fixed-length bit sets with set, get and clear, OR, copy and (masked)
 * Hamming distance. */


/* A set of len bits, stored in alloc_len 64-bit words m. Create with tld_bitfield_alloc,
 * free with tld_bitfield_free. */
typedef struct {
        uint64_t* m;
        int32_t len;
        int32_t alloc_len;
} tld_bitfield;

/* A new bitfield of size bits, all 0, in *bit_f. Free with tld_bitfield_free. */
TLD_API  int tld_bitfield_alloc(tld_bitfield **bit_f, int32_t size);

/* Free a bitfield; NULL is ignored. */
TLD_API void tld_bitfield_free(tld_bitfield *b);

/* Clear every bit. */
TLD_API  int tld_bitfield_reset(tld_bitfield *b);

/* Set bit index to 1, read it into *bit (0 or 1), or clear it to 0. TLD_FAIL, without a
 * message, when index is outside [0, len). */
TLD_API  int tld_bitfield_set(tld_bitfield *b, int32_t index);
TLD_API  int tld_bitfield_get(tld_bitfield *b, int32_t index, uint8_t* bit);
TLD_API  int tld_bitfield_clear(tld_bitfield *b, int32_t index);

/* Copy the bits of src into dst; both must have the same length. */
TLD_API  int tld_bitfield_copy(tld_bitfield *dst, tld_bitfield *src);

/* ret = b1 | b2, bit by bit; all three must have the same length. */
TLD_API  int tld_bitfield_or(tld_bitfield *b1, tld_bitfield *b2,tld_bitfield* ret);

/* The number of positions at which b1 and b2 differ into *dist, counting only positions
 * set in mask (NULL: all). The bitfields (and mask) must have the same length. */
TLD_API  int tld_bitfield_hamming(tld_bitfield *b1, tld_bitfield *b2,tld_bitfield *mask, int32_t *dist);

/* ---- hash -------------------------------------------------------------------------- */
/* hash: a string-to-string hash map (FNV-1a, chaining, grows automatically). Keys and
 * values are copied in; pointers handed out are borrowed from the map. Not locked: one
 * thread at a time per map. */

/* Opaque string-to-string map. Create with tld_hash_alloc (or let tld_hash_add create
 * it), free with tld_hash_free. */
typedef struct tld_hash tld_hash;

/* Allocate an empty map in *hash with more than size buckets (a prime); it grows when
 * the entries outnumber 3/4 of the buckets. Free with tld_hash_free. */
TLD_API  int tld_hash_alloc(tld_hash **hash, int size);

/* Free the map and every key and value; NULL is ignored. */
TLD_API void tld_hash_free(tld_hash *h);

/* Insert key -> val (both copied), replacing the value if key exists. When *hash is NULL
 * a map is allocated first and stored in *hash. */
TLD_API  int tld_hash_add(tld_hash **hash, const char *key, const char *val);

/* Look up key: *val points to the stored value (borrowed and read-only: do not write
 * to it or free it; valid until the entry changes or the map is freed). Returns TLD_FAIL, without a message, and sets *val to NULL when key
 * is absent. */
TLD_API  int tld_hash_get(tld_hash *h, const char *key, const char **val);

/* Remove key. Returns TLD_FAIL, without a message, when key is absent. */
TLD_API  int tld_hash_del(tld_hash *h, const char *key);

/* Move the value stored under key to new_key (replacing any value there). Returns TLD_FAIL
 * when key is absent. */
TLD_API  int tld_hash_rename(tld_hash *h, const char *key, const char *new_key);

/* Start iterating over the map (entries come in no particular order). */
TLD_API  int tld_hash_iter_init(tld_hash *h);

/* Next entry: *key and *value point into the map (borrowed and read-only). Returns TLD_FAIL, without a
 * message, when there are no more entries. Do not add or delete while iterating.
 *
 *   tld_hash *h = NULL;
 *   const char *k, *v;
 *   if(tld_hash_add(&h, "a", "1") != TLD_OK) return 1;
 *   if(tld_hash_iter_init(h) != TLD_OK) return 1;
 *   while(tld_hash_iter_next(h, &k, &v) == TLD_OK){
 *           printf("%s=%s\n", k, v);
 *   }
 *   tld_hash_free(h);
 */
TLD_API  int tld_hash_iter_next(tld_hash* h, const char **key, const char **value);

/* ---- json -------------------------------------------------------------------------- */
/* json: a JSON tree and everything done to one: parse text into it (tld_json_parse), build
 * it with TLD_JSON_OBJECT and TLD_JSON_ARRAY, read values by path (tld_json_get_*), search,
 * update, deep-copy and write it as text (tld_json_dump). An object (tld_json_obj) maps n
 * keys to values, an array (tld_json_arr) holds n values, and each value (tld_json_val) is
 * tagged with its tld_json_type. Containers own everything below them. */


typedef struct tld_strbuf tld_strbuf;
typedef struct tld_json_obj tld_json_obj;
typedef struct tld_json_arr tld_json_arr;

/* Type tag of a tld_json_val. JSON null is TLD_JSON_NULL. */
typedef enum tld_json_type {
        TLD_JSON_OBJ,
        TLD_JSON_ARR,
        TLD_JSON_STR,
        TLD_JSON_DBL,
        TLD_JSON_INT,
        TLD_JSON_BOOL_TRUE,
        TLD_JSON_BOOL_FALSE,
        TLD_JSON_NULL
} tld_json_type;

/* One JSON value. type selects the member of value: obj, arr, str, d_num (TLD_JSON_DBL),
 * i_num (TLD_JSON_INT) or b_num (the two BOOL types). Integers outside int32_t are stored
 * as TLD_JSON_DBL. */
typedef struct tld_json_val{
        tld_json_type type;
        union{
                tld_json_obj* obj;
                tld_json_arr* arr;
                tld_strbuf* str;
                double d_num;
                int32_t i_num;
                int8_t  b_num;
        } value;
} tld_json_val;

/* A JSON object: key[i] maps to v[i] for i < n, in document order (duplicate keys are
 * kept); n_alloc slots exist. Made by tld_json_parse, TLD_JSON_OBJECT or tld_json_obj_alloc;
 * freed with tld_json_obj_free. top_level_arr is 1 in the object tld_json_parse makes for
 * a top-level array: while it holds just that array, tld_json_dump writes the array. */
typedef struct tld_json_obj{
        tld_strbuf** key;
        tld_json_val** v;
        int n;
        int n_alloc;
        int top_level_arr;
} tld_json_obj;

/* A JSON array of n values v[0..n-1] (read_head is unused). Made by TLD_JSON_ARRAY or
 * tld_json_arr_alloc; freed with tld_json_arr_free. */
typedef struct tld_json_arr {
        tld_json_val** v;
        int read_head;
        int n;
        int n_alloc;
} tld_json_arr;

/* One entry for TLD_JSON_OBJECT / TLD_JSON_ARRAY, made by TLD_JAUTO, TLD_JOBJ, TLD_JARR, TLD_JSTR, TLD_JNUM, TLD_JINT, TLD_JBOOL or
 * TLD_JNULL. */
typedef struct {
        char* key;
        void* value;
        /* TLD__JVAL_AUTO guesses the type from the text (TLD_JAUTO); the values after
           TLD__JVAL_ARR are the typed decorations TLD_JSTR, TLD_JNUM, TLD_JINT, TLD_JBOOL, TLD_JNULL. */
        enum { TLD__JVAL_AUTO, TLD__JVAL_OBJ, TLD__JVAL_ARR, TLD__JVAL_STR, TLD__JVAL_NUM, TLD__JVAL_INT, TLD__JVAL_BOOL, TLD__JVAL_NULL } type;
} tld_json_decoration;

/* json: allocate, deep-copy and free objects, arrays and values */

/* A new empty object in *obj. Free with tld_json_obj_free. */
TLD_API  int tld_json_obj_alloc(tld_json_obj **obj);

/* Free an object with all its keys and values; NULL is ignored. */
TLD_API void tld_json_obj_free(tld_json_obj *n);

/* Deep copy of the object s into a new object in *target (free with tld_json_obj_free). */
TLD_API  int tld_json_obj_copy(tld_json_obj **target, tld_json_obj *s);

/* Make room for more entries: chk_space grows n when every slot is used (n == n_alloc),
 * realloc always grows it by half. Only needed by code that fills key[n] / v[n]
 * directly; TLD_JSON_OBJECT and the parser do this themselves. */
TLD_API  int tld__json_obj_chk_space(tld_json_obj *n);
TLD_API  int tld__json_obj_realloc(tld_json_obj *n);

/* A new empty array in *arr. Free with tld_json_arr_free. */
TLD_API  int tld_json_arr_alloc(tld_json_arr **arr);

/* Free an array with all its values; NULL is ignored. */
TLD_API void tld_json_arr_free(tld_json_arr *n);

/* Deep copy of the array s into a new array in *t (free with tld_json_arr_free). */
TLD_API  int tld_json_arr_copy(tld_json_arr **t, tld_json_arr *s);

/* Make room for more values: chk_space grows n when every slot is used, realloc always
 * grows it by half. Only needed by code that fills v[n] directly. */
TLD_API  int tld__json_arr_chk_space(tld_json_arr *n);
TLD_API  int tld__json_arr_realloc(tld_json_arr *n);

/* A new value of type TLD_JSON_NULL (null) in *node. Free with tld_json_val_free. */
TLD_API   int tld_json_val_alloc(tld_json_val **node);

/* Free a value and everything it owns; NULL is ignored. */
TLD_API  void tld_json_val_free(tld_json_val *n);

/* Deep copy s into t. Whatever t held is released first, so t may change type; s may
 * live inside t. */
TLD_API   int tld_json_val_copy(tld_json_val *t, tld_json_val *s);

/* json: parse, build, read, search, update and write */

/* Parse the NUL-terminated JSON text (RFC 8259, nesting up to 512 levels) into a new
 * object in *out; free it with tld_json_obj_free. A top-level array becomes the single
 * entry of an object, under the key "Top Level Arr" (tld_json_dump writes it back as the
 * array). Strings must be well-formed UTF-8 without raw control characters; a lone
 * surrogate escape (\ud800) becomes U+FFFD. Numbers too large for a double are an error
 * (underflow gives 0); integers outside int32_t are stored as doubles. Invalid JSON
 * prints an error naming the byte offset and returns TLD_FAIL. tld_json_parse_n parses the len bytes
 * at text instead (a NUL byte among them is invalid JSON). For a tld_strbuf b:
 * tld_json_parse(TLD_STR(b), &o). */
TLD_API int tld_json_parse(const char *text, tld_json_obj **out);
TLD_API int tld_json_parse_n(const char *text, size_t len, tld_json_obj **out);

/* Collect deep copies of every value stored under key, at any depth, into a new object
 * in *ret (entries named key, in document order; free with tld_json_obj_free). TLD_OK with
 * an empty result when nothing matches. */
TLD_API int tld_json_search(tld_json_obj *n, char *key, tld_json_obj **ret);

/* Path getters. A path is dot-separated keys with [i] for array elements,
   e.g. "message.content", "embeddings[0]", "models[2].name". tld_json_parse
   stores a top-level array under the key "Top Level Arr"; address it as
   "Top Level Arr[0]..." or simply "[0]...". Keys containing '.' or '[' cannot
   be addressed. All return TLD_OK, or TLD_FAIL (leaving *out unchanged) when the path
   does not exist or the value has another type. Strings, objects and arrays
   are borrowed from the tree. get_num accepts integers; get_int accepts
   integral doubles inside the int64_t range. JSON null has type
   TLD_JSON_NULL and fails every getter. An empty path in get_obj returns
   obj itself. out may be NULL to test whether the path exists. */
TLD_API int tld_json_get_str(tld_json_obj *obj, const char *path, const char **out);
TLD_API int tld_json_get_num(tld_json_obj *obj, const char *path, double *out);
TLD_API int tld_json_get_int(tld_json_obj *obj, const char *path, int64_t *out);
TLD_API int tld_json_get_bool(tld_json_obj *obj, const char *path, int *out);
TLD_API int tld_json_get_obj(tld_json_obj *obj, const char *path, tld_json_obj **out);
TLD_API int tld_json_get_arr(tld_json_obj *obj, const char *path, tld_json_arr **out);

/* Set the value at a path to a deep copy of v. key is a path in the syntax of the
 * tld_json_get_* getters ("name", "a.b", "list[2].id", "[0]" for a parsed top-level
 * array). Everything before the last step must exist. The last step may name a key
 * that is missing (it is added at the end of its object) or the index one past the
 * end of an array (v is appended). An existing value is replaced, even by one of
 * another type, and v may be part of n. Returns TLD_FAIL for a missing parent, an index
 * further past the end, or no memory. Keys containing '.' or '[' cannot be addressed. */
TLD_API int tld_json_set_val(tld_json_obj *n, const char *path, tld_json_val *v);

/* Entries for TLD_JSON_OBJECT / TLD_JSON_ARRAY. TLD_JAUTO(k, s): the string s, with its type guessed from
 * the text: "12" becomes an integer, "0.2" a number, true/false (also True, TRUE, ...) a
 * boolean, anything else a string. TLD_JOBJ(k, o) / TLD_JARR(k, a): a nested tld_json_obj * /
 * tld_json_arr *, which the new container takes over (do not free it yourself), also
 * when the build fails. A TLD_JAUTO or TLD_JSTR entry whose string is NULL is skipped; a TLD_JOBJ or TLD_JARR
 * entry whose value is NULL makes the build fail, since a nested TLD_JSON_OBJECT / TLD_JSON_ARRAY
 * returns NULL only when it failed. Arrays ignore the key; pass NULL. */
#define TLD_JAUTO(k,v) ((tld_json_decoration){.key =(char*)k, .type = TLD__JVAL_AUTO, .value = (void*)(v)})
#define TLD_JOBJ(k,v) ((tld_json_decoration){.key =(char*)k, .type = TLD__JVAL_OBJ, .value = (void*)(v)})
#define TLD_JARR(k,v) ((tld_json_decoration){.key =(char*)k, .type = TLD__JVAL_ARR, .value = (void*)(v)})

/* Typed decorations. TLD_JAUTO above guesses the type from the text ("0.2" becomes
   a number); these do not. TLD_JSTR(k,s) is always a string, TLD_JNUM(k,d) a number
   (non-finite values are written as null), TLD_JINT(k,l) an integer (values
   outside int32_t are stored as double), TLD_JBOOL(k,b) true/false, TLD_JNULL(k) null.
   A NULL string in TLD_JSTR skips the entry, like TLD_JAUTO. */
#define TLD_JSTR(k,v)  ((tld_json_decoration){.key =(char*)k, .type = TLD__JVAL_STR, .value = (void*)(v)})
#define TLD_JNUM(k,v)  ((tld_json_decoration){.key =(char*)k, .type = TLD__JVAL_NUM,  .value = (void*)&(double){(v)}})
#define TLD_JINT(k,v)  ((tld_json_decoration){.key =(char*)k, .type = TLD__JVAL_INT,  .value = (void*)&(long){(v)}})
#define TLD_JBOOL(k,v) ((tld_json_decoration){.key =(char*)k, .type = TLD__JVAL_BOOL, .value = (void*)&(int){(v)}})
#define TLD_JNULL(k)   ((tld_json_decoration){.key =(char*)k, .type = TLD__JVAL_NULL, .value = (void*)""})

/* TLD_JSON_OBJECT(entry, ...): a new tld_json_obj * holding the entries in order; TLD_JSON_ARRAY(...)
 * a new tld_json_arr *. NULL (with an error printed) when an entry cannot be added: out
 * of memory, or a TLD_JOBJ/TLD_JARR entry holding NULL. The containers passed in with TLD_JOBJ/TLD_JARR are then
 * freed too. Free the result with tld_json_obj_free / tld_json_arr_free.
 *
 *   tld_json_obj *o = TLD_JSON_OBJECT(TLD_JSTR("name", "x"), TLD_JINT("n", 3),
 *                              TLD_JARR("v", TLD_JSON_ARRAY(TLD_JNUM(NULL, 0.5), TLD_JNUM(NULL, 2))));
 *   if(o == NULL) return 1;
 *   tld_json_obj_free(o);
 */
#define TLD_JSON_OBJECT(...) tld__json_obj_build(NULL, (tld_json_decoration[]){__VA_ARGS__}, \
                                            sizeof((tld_json_decoration[]){__VA_ARGS__})/sizeof(tld_json_decoration))
#define TLD_JSON_ARRAY(...) tld__json_arr_build(NULL, (tld_json_decoration[]){__VA_ARGS__}, \
                                            sizeof((tld_json_decoration[]){__VA_ARGS__})/sizeof(tld_json_decoration))

/* Back ends of TLD_JSON_OBJECT / TLD_JSON_ARRAY: add count entries to obj / arr (allocated when NULL)
 * and return it. They stop at the first entry that cannot be added and return NULL: the
 * TLD_JOBJ/TLD_JARR children not yet attached are freed, as is a container created by the call; a
 * caller-supplied container keeps the entries added so far and stays the caller's. */
TLD_API tld_json_obj *tld__json_obj_build(tld_json_obj *obj, tld_json_decoration *kvs, int count);
TLD_API tld_json_arr *tld__json_arr_build(tld_json_arr *arr, tld_json_decoration *kvs, int count);

/* Add one entry to *obj / one value to *arr, creating it when *obj / *arr is NULL:
 *
 *   tld_json_obj *req = NULL;
 *   if(tld_json_obj_add(&req, TLD_JSTR("model", "inkling-2-mini")) != TLD_OK) return 1;
 *   if(tld_json_obj_add(&req, TLD_JBOOL("stream", 0)) != TLD_OK) return 1;
 *   tld_json_obj_free(req);
 *
 * Entries are those of TLD_JSON_OBJECT: a TLD_JOBJ/TLD_JARR value passes to the container,
 * also on failure (it is then freed), and a TLD_JAUTO/TLD_JSTR entry whose string is NULL
 * is skipped (nothing is created). TLD_FAIL with an error when out of memory or for a
 * TLD_JOBJ/TLD_JARR holding NULL; the container keeps what it had (a new one is freed,
 * leaving *obj / *arr NULL). */
TLD_API int tld_json_obj_add(tld_json_obj **obj, tld_json_decoration entry);
TLD_API int tld_json_arr_add(tld_json_arr **arr, tld_json_decoration entry);

/* The indent for compact JSON: tld_json_dump(n, b, TLD_JSON_COMPACT) writes no spaces or
 * newlines outside strings. */
#define TLD_JSON_COMPACT (-1)

/* Append n as JSON text to b (b is not cleared): with indent >= 0, 4 spaces of
 * indentation per level on top of indent (pass 0); with TLD_JSON_COMPACT, no whitespace.
 * Strings are escaped (a byte that is not well-formed UTF-8 is written as \ufffd, so the
 * text is always valid JSON), doubles written with the fewest of 15 to 17 significant
 * digits that read back exactly, inf/nan as null. A parsed top-level array is written
 * as the array (see top_level_arr). A NULL n appends nothing. */
TLD_API int tld_json_dump(tld_json_obj *n, tld_strbuf *b,int indent);
TLD_API int tld_json_dump_arr(tld_json_arr *n, tld_strbuf *b, int indent);

/* ---- template ---------------------------------------------------------------------- */
/* template: fill {{name}} placeholders and {{IF name}}...{{ELSE}}...{{ENDIF}} blocks in
 * text from a tld_hash of names to values. */

typedef struct tld_hash tld_hash;

/* Render the template in txt in place. {{name}} becomes map's value for name (nothing
 * when absent); {{IF name}}A{{ELSE}}B{{ENDIF}} keeps A when name has a non-empty value
 * and B otherwise (ELSE is optional; IFs nest up to 512 deep). The text between the
 * braces is the key as written (no trimming, 1 to 63 characters). map must not be NULL.
 * A malformed template (unclosed IF or tag, ELSE or ENDIF without IF, an empty {{}}, an
 * IF with no name, IFs nested deeper than 512) prints the reason with its byte offset
 * and returns TLD_FAIL with txt unchanged.
 *
 *   tld_hash *m = NULL;
 *   tld_strbuf *txt = NULL;
 *   if(tld_hash_add(&m, "who", "world") != TLD_OK) return 1;
 *   if(tld_strbuf_alloc(&txt, 64) != TLD_OK) return 1;
 *   if(tld_strbuf_append(txt, "Hello {{who}}{{IF excl}}!{{ENDIF}}") != TLD_OK) return 1;
 *   if(tld_template_apply(txt, m) != TLD_OK) return 1;      // txt is now "Hello world"
 *   tld_strbuf_free(txt);
 *   tld_hash_free(m);
 */
TLD_API int tld_template_apply(tld_strbuf *txt, tld_hash *map);

/* A new map in *hash (free with tld_hash_free) whose keys are the variable names used
 * in txt, from {{name}} and {{IF name}}, each mapped to itself. */
TLD_API int tld_template_vars(tld_strbuf *txt, tld_hash **hash);

/* ---- ai ---------------------------------------------------------------------------- */
/* ai: local LLMs, decision models and embeddings through the Ollama server on this
 * machine, called as ordinary C functions: text (ai_text), typed structs (AI_STRUCT,
 * ai_fill), decisions (ai_yesno, AI_CHOICE and ai_choose, AI_SCALE and ai_rate) and
 * embeddings (ai_embed), conversations with tools (ai_chat_new). Thread-safe. The top of
 * this file says more under LOCAL MODELS. The module comes in parts, each under its own
 * banner, "---- ai: options ----". */

/* Prompts and ai_fmt take printf formats. The compiler checks the arguments, and the
 * macros below check that the format is a string literal (AI__LITERAL: "" fmt only
 * compiles for a literal, and costs nothing at run time): a compile error there means
 * text was passed as the format, which would read or write random memory if it
 * contained a %. Pass text with "%s": ai_text("%s", prompt). */
#define AI__LITERAL_FIRST(f, ...) f
#define AI__LITERAL(...) ((void)sizeof("" AI__LITERAL_FIRST(__VA_ARGS__, ~)))

/* Status codes: ai_status() returns the one for this thread's last call. */
enum {
    AI_OK = 0,
    AI_ENOSERVER, /* no Ollama server answers at TLD_AI_HOST, or a backend
                     could not connect                                          */
    AI_EHTTP,     /* https host, timeout, truncated reply, HTTP error status,
                     or ai_config.send gave no answer                           */
    AI_EPARSE,    /* the reply is not valid JSON or lacks the expected fields   */
    AI_ESCHEMA,   /* JSON that does not fit the struct, labels, range or tools    */
    AI_ENOMODEL,  /* the model is not installed on the server, or a backend
                     does not know it                                           */
    AI_EIO,       /* cache, review or image file could not be read or written   */
    AI_ENOMEM,    /* out of memory                                              */
    AI_EARG,      /* invalid argument (NULL format, n <= 0, ...)                */
    AI_ECANCEL,   /* ai_opts.on_text returned non-zero, or a batch was cancelled */
    /* from a backend only (ai_backend) */
    AI_EAUTH,     /* no key, or the provider refuses it or the account          */
    AI_ELIMIT,    /* a rate or spending limit, or the provider is overloaded    */
    AI_EREFUSED,  /* the model declined to answer                               */
    AI_ELENGTH    /* the reply was cut off at the output or context limit       */
};

/* ---- ai: options ------------------------------------------------------------------- */

/* Optional numbers for ai_opts and ai_config: .set = 1 marks a value as given, so an
 * unset field differs from 0. Write AI_F(0.2) and AI_I(7). An optional member of an
 * AI_STRUCT, opt(num) or opt(int), has these types too. */
typedef struct { int set; double v; } ai_f;   /* optional double: unset is not 0 */
typedef struct { int set; long   v; } ai_i;   /* optional integer */
#define AI_F(x) ((ai_f){1, (x)})
#define AI_I(x) ((ai_i){1, (x)})

/* Gets one piece of a reply's text while the model writes it; set as ai_opts.on_text.
 * piece is never NULL or empty and is valid only during the call. Return 0 to go on,
 * non-zero to cancel: the call then fails with AI_ECANCEL. */
typedef int (*ai_text_fn)(void *arg, const char *piece);

/* Per-call options for the *_with calls; every field is optional (0 / NULL / unset).
 * Text calls (ai_text, ai_fill) use all fields except dimensions and no_truncate, with
 * unset fields taken from ai_defaults(.opts). Decisions (ai_yesno, ai_choose, ai_rate)
 * use only model, images and fresh. Embeddings use model, dimensions, no_truncate,
 * fresh and the "options" fields (temperature .. num_predict, stop, extra_options),
 * think and keep_alive. retries and max_retries apply to ai_fill and ai_chat_run. A
 * conversation (ai_chat_new) uses the fields of text calls except images. on_text works in
 * ai_text_with and ai_chat_run only (see STREAMING at the top). prompt_cache is for the
 * models of a backend: a local server and .send keep prompts by themselves,
 * charge nothing and are not told. A backend fails a call that sets an option its models
 * do not have; it never drops one silently. */
typedef struct {
    const char *model;            /* overrides TLD_AI_LLM / TLD_AI_DECIDER / TLD_AI_EMBEDDER */
    const char *system;           /* system prompt (LLM calls) */
    ai_f temperature, top_p, min_p;
    ai_i top_k, seed, num_ctx, num_predict;
    const char *const *stop;      /* NULL-terminated stop sequences */
    const char *think;            /* "true", "false", "low", "medium", "high", or another
                                     level the model has */
    const char *keep_alive;       /* "10m", "0", ... */
    const char *const *images;    /* NULL-terminated image file paths */
    const char *extra_options;    /* raw JSON object merged into "options" */
    ai_i dimensions;              /* embeddings: output dimensions, if the model allows */
    int no_truncate;              /* embeddings: fail instead of truncating long input */
    int retries;                  /* extra attempts on malformed output (0 = default 2) */
    int fresh;                    /* 1 = bypass the cache for this call */
    ai_i max_retries;             /* extra attempts, 0 allowed; overrides .retries */
    ai_text_fn on_text;           /* gets the reply's text in pieces; ignored in ai_defaults */
    void *on_text_arg;            /* passed to on_text, not copied                 */
    const char *prompt_cache;     /* models of a backend only: keep the prompt at the provider
                                     for "5m" or "1h"; "off": do not. NULL: "5m" in a
                                     conversation, "off" in text and struct calls */
} ai_opts;

/* AI_OPTS(.temperature = AI_F(0), .seed = AI_I(7)) -> const ai_opts *, pointing to a
 * compound literal that lives until the end of the enclosing block. */
#define AI_OPTS(...) (&(const ai_opts){__VA_ARGS__})

/* ---- ai: program-set defaults ------------------------------------------------------ */

/* Answers one request in place of the server, in this process; set with
 * ai_defaults(AI_CONFIG(.send = fn, .send_arg = p)).
 *
 * arg is .send_arg. method is "GET" or "POST"; path is e.g. "/api/chat", without the path of
 * a host; body is the JSON text, NULL for GET; timeout is in seconds. method, path and body
 * are valid only until it returns. Return 0 with *status = an HTTP status and *reply = the
 * JSON text, from malloc (tld frees it). Return non-zero when no answer could be made;
 * *reply may then be NULL or a malloc'd message. On entry *status is 0 and *reply is NULL.
 *
 * emit is NULL unless the call streams (ai_opts.on_text). Call emit(emit_arg, piece), from
 * the same thread, for each piece of the reply's "content" (whole UTF-8 characters), then
 * return the complete reply, which is what counts. Non-zero from emit: cancelled, stop.
 * With no piece emitted, tld delivers the reply's text as one.
 *
 * Any status but 200 is a failure, with the text "error" of the reply as its message:
 * AI_ENOMODEL for a 404 that says "not found", else AI_EHTTP. A non-zero return, and a 200
 * with a NULL reply, are AI_EHTTP.
 *
 * It must be thread-safe: several threads may enter it at once (tld holds no lock
 * meanwhile). It must not use the ai_ API, and must keep to the timeout itself. arg must
 * stay valid until nothing uses it: a request under way while ai_defaults changes the
 * settings keeps the old .send and arg, and ai_defaults does not wait for it.
 *
 * It has to answer four requests, shown here at their smallest with the least reply.
 *
 * GET /api/tags: the models there are. It comes before every other request, also one that
 * the cache then answers. The digest is part of the cache key: change it when the weights
 * do. A name that is not listed is AI_ENOMODEL; "m" and "m:latest" are one name.
 *
 *   {"models":[{"name":"m:latest","digest":"sha256:1"}]}   (reply)
 *
 * POST /api/chat, for text, structs and conversations:
 *
 *   {"model":"m","messages":[{"role":"user","content":"Hi"}],"stream":false}   (request)
 *   {"message":{"role":"assistant","content":"Hello"}}   (reply)
 *
 * The request also has "format" (a JSON schema; the content is then the JSON text of a value
 * that fits it), "tools", "options" ("temperature", "seed", "num_ctx", ...), "think" and
 * "keep_alive" when they are used, and a message may have "images" (a list of base64 texts).
 * The reply may add "prompt_eval_count" and "eval_count", the token counts, and in "message"
 * the text "thinking". A reply may ask for "tools" to be run; that message comes back in the
 * next request, then the results:
 *
 *   {"message":{"role":"assistant","content":"","tool_calls":[{"function":
 *     {"name":"read","arguments":{"path":"notes.txt"}}}]}}   (reply)
 *   {"role":"tool","tool_name":"read","content":"Buy milk"}   (a result, in "messages")
 *
 * POST /api/embed, for embeddings: a vector for each input, in order, all of one length.
 * "dimensions", "truncate" (false), "options" and "keep_alive" may be there, and the reply
 * may add "prompt_eval_count".
 *
 *   {"model":"m","input":["one","two"]}   (request)
 *   {"embeddings":[[1,0],[0.6,0.8]]}   (reply)
 *
 * POST /v1/systemone, for decisions: yes or no (type "noul", the probability of yes), a
 * "choice", and a "score" on a scale, 0 for its first level. "state" is a text or a JSON
 * object, and "images" may be there, as in a message. An answer has the name of its
 * question. The reply may add "usage":{"input_tokens":9,"output_tokens":1}.
 *
 *   {"model":"m","state":"Refund me","questions":{"q":{"type":"noul",
 *     "instructions":"Is a refund requested?"}}}   (request)
 *   {"answers":{"q":{"noul":0.9}}}   (reply)
 *
 *   {"model":"m","state":"Refund me","questions":{"team":{"type":"choice",
 *     "instructions":"Which team?","criteria":{"bug":"A defect","billing":"Payments"}}}}   (request)
 *   {"answers":{"team":{"choice":"billing","confidence":0.9,
 *     "probabilities":{"bug":0.1,"billing":0.9}}}}   (reply)
 *
 *   {"model":"m","state":"Refund me","questions":{"urgency":{"type":"score",
 *     "instructions":"How urgent?","criteria":["Not at all","Very"]}}}   (request)
 *   {"answers":{"urgency":{"score":0.8,"confidence":0.7}}}   (reply) */
typedef int (*ai_send_fn)(void *arg, const char *method, const char *path,
                          const char *body, double timeout,
                          ai_text_fn emit, void *emit_arg,
                          int *status, char **reply);

/* Program-wide defaults for ai_defaults, written AI_CONFIG(.llm = "...", ...). Precedence,
 * per setting: per-call options > environment > ai_defaults() > built-in. The
 * environment is read once, at the first call into tld.h. With .send set (see ai_send_fn),
 * neither .host nor TLD_AI_HOST is used. */
typedef struct {
    const char *host;      /* TLD_AI_HOST      e.g. "http://localhost:11434" (http:// only) */
    const char *llm;       /* TLD_AI_LLM       text model: ai_text, ai_fill, ai_chat         */
    const char *decider;   /* TLD_AI_DECIDER   decision model: ai_yesno, ai_choose, ai_rate  */
    const char *embedder;  /* TLD_AI_EMBEDDER  embedding model: ai_embed, ai_embed_all       */
    const char *db;        /* TLD_AI_DB        cache file, or "off"                          */
    const char *reviews;   /* TLD_AI_REVIEWS   review directory                              */
    ai_i num_ctx;          /* TLD_AI_NUM_CTX   context length for LLM and embedding calls    */
    ai_i timeout;          /* TLD_AI_TIMEOUT   seconds per request                           */
    ai_i fresh;            /* TLD_AI_FRESH     1 = ignore the cache                          */
    ai_i embed_dimensions; /* default output dimensions for embeddings, if the model allows */
    const ai_opts *opts;   /* default options for text calls (system, temperature, seed,
                              stop, think, keep_alive, retries, ...); decisions take only
                              .fresh from it, embeddings .dimensions, .no_truncate, .fresh */
    ai_send_fn send;       /* answers every request in place of the server; NULL: the server
                              at host. Wins over TLD_AI_HOST; no environment variable. The
                              models of a backend (ai_backend) are not its business */
    void *send_arg;        /* passed to send, not copied                                    */
} ai_config;
#define AI_CONFIG(...) (&(const ai_config){__VA_ARGS__})

/* Set program-wide defaults: the fields c sets replace the built-in defaults; NULL resets
 * to the built-ins. Each call replaces the previous call's settings; strings and .opts are
 * copied, .send_arg is not. TLD_OK on success, TLD_FAIL with ai_status()/ai_error(); an invalid call (host not
 * http://, empty name, number <= 0) changes nothing. Calls in flight keep their settings. */
TLD_API int ai_defaults(const ai_config *c);

/* ---- ai: backends ------------------------------------------------------------------ */

/* Let send answer the requests for every model called "name/...", beside the local models: the
 * part of a model's name up to the first '/' chooses who answers. A model whose prefix is not
 * registered goes where it always went, to .send or the server.
 *
 *   static char *copy(const char *s) {
 *       char *c = malloc(strlen(s) + 1);
 *       return c ? strcpy(c, s) : NULL;
 *   }
 *   static int mine(void *arg, const char *method, const char *path, const char *body,
 *                   double timeout, ai_text_fn emit, void *emit_arg, int *status, char **reply) {
 *       (void)arg, (void)method, (void)path, (void)body, (void)timeout, (void)emit, (void)emit_arg;
 *       *status = 200;
 *       *reply = copy("{\"message\":{\"role\":\"assistant\",\"content\":\"Hello\"},"
 *                     "\"usage\":{\"cost_usd\":0.01}}");
 *       return *reply ? 0 : 1;
 *   }
 *   static void two_models(void) {
 *       if (ai_backend("mine", mine, NULL) != TLD_OK) return;
 *       const char *a = ai_text("Say hello");                              // the local server
 *       const char *b = ai_text_with(AI_OPTS(.model = "mine/large"), "Say hello");    // mine()
 *       if (a && b && ai_last()->cost.set) printf("%s %s $%.4f\n", a, b, ai_last()->cost.v);
 *   }
 *
 * name has 1 to 31 characters a-z, 0-9, '_' and '-', and is copied; arg is not. Registering a
 * name again replaces its function, send NULL removes it, and there can be 16. TLD_OK, or
 * TLD_FAIL with AI_EARG. A request under way keeps the function and arg it started with, so arg
 * must stay valid until nothing uses it. ai_defaults neither sets nor clears backends, and the
 * prefix also counts in TLD_AI_LLM and the other model settings. No Ollama server is needed.
 *
 * send is an ai_send_fn and its rules hold, with these differences. It gets only POST requests,
 * never GET /api/tags, and "model" is the whole name, prefix included. The cache key holds the
 * backend's name in place of a digest. num_ctx and keep_alive are in a request only when the
 * call itself sets them: as a program's or the environment's default they are about the memory
 * of the local server. A request to /api/chat may end in
 *
 *   "prompt_cache":{"ttl":"5m","upto":"end"}   (a member of the request)
 *
 * to keep the prompt at the provider for that time: all of it, or with "system" the system
 * prompt only (ai_opts.prompt_cache). A failure may give a "reason" next to its "error":
 *
 *   {"error":"too many requests","reason":"limit"}   (reply)
 *
 *   argument     AI_EARG, a request the provider cannot take
 *   no_model     AI_ENOMODEL
 *   unreachable  AI_ENOSERVER, no connection was made
 *   auth         AI_EAUTH
 *   limit        AI_ELIMIT
 *   refused      AI_EREFUSED
 *   length       AI_ELENGTH
 *   cancelled    AI_ECANCEL
 *
 * Without one it is AI_EHTTP. ai_error() is then the name and the text. Every reply, also a
 * failed or cancelled one (any status but 200), may say what it used: "prompt_eval_count", the
 * whole prompt, "eval_count", and "usage" with the parts of the prompt read from and written to
 * the provider's cache and the price in dollars. Leave cost_usd out when it is not known:
 *
 *   "usage":{"cache_read_tokens":1800,"cache_write_tokens":248,"cost_usd":0.0123}   (of a reply)
 *
 * The message of a reply may have "carry":{"by":NAME,"data":...} with the name of the backend
 * and any data. In a conversation it comes back unchanged, in the same message, in every later
 * request to that backend, and is left out of requests to any other model.
 *
 * ai_fill and ai_chat_run ask a backend again when a reply does not fit, as they ask a local
 * model, but not when the request itself failed: each attempt may cost money. */
TLD_API int ai_backend(const char *name, ai_send_fn send, void *arg);

/* ---- ai: plain calls --------------------------------------------------------------- */

/* Text from the LLM (TLD_AI_LLM, or o->model) for the printf-style prompt fmt. The
 * string is library memory, valid until ai_reset() (never free it); NULL on failure.
 * ai_text_with takes per-call options (o may be NULL). */
TLD_API const char *ai_text(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
TLD_API const char *ai_text_with(const ai_opts *o, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

/* Probability in [0, 1] that the answer to question about state is yes, from the
 * decision model (TLD_AI_DECIDER, or o->model); -1 on failure. A state that starts
 * with '{' and parses as JSON is sent as a JSON object, anything else as text. */
TLD_API double      ai_yesno(const char *question, const char *state);
TLD_API double      ai_yesno_with(const ai_opts *o, const char *question, const char *state);

/* ---- ai: embeddings ---------------------------------------------------------------- */

/* An embedding of dim floats at x (x == NULL on failure), and n embeddings with row i at
 * x + i*dim. The floats are library memory, valid until ai_reset(); never free them.
 * Vectors from different embedding models are not comparable. */
typedef struct { int dim; const float *x; } ai_vec;              /* x == NULL on failure */
typedef struct { int n, dim; const float *x; } ai_vecs;          /* row i at x + i*dim */

/* The embedding of text from the embedding model (TLD_AI_EMBEDDER, or o->model); .x is
 * NULL on failure. Long input is truncated unless o->no_truncate is set. */
TLD_API ai_vec  ai_embed(const char *text);
TLD_API ai_vec  ai_embed_with(const ai_opts *o, const char *text);

/* Embeddings of texts[0..n-1] in one request, as n rows; .x is NULL on failure. */
TLD_API ai_vecs ai_embed_all(const char *const *texts, int n);           /* one request, n rows */
TLD_API ai_vecs ai_embed_all_with(const ai_opts *o, const char *const *texts, int n);

/* Row i of the ai_vecs vs as an ai_vec (no copy, no bounds check). */
#define ai_row(vs, i) ((ai_vec){(vs).dim, (vs).x + (size_t)(i) * (vs).dim})

/* Cosine similarity of a and b, in [-1, 1]; 0 if either is all zeros; -2 if the
 * dimensions differ or either .x is NULL. Vectors of 32 or more floats are summed in
 * single precision: within 1e-6 of the exact value. */
TLD_API double ai_cosine(ai_vec a, ai_vec b);                            /* -2 if dims differ */

/* The k rows of m most similar to q (cosine), best first: row indices into idx and
 * similarities into score, two arrays of at least k elements. Returns how many were
 * written (fewer than k when m has fewer rows; 0 on bad input). q is compared with
 * every row and each score equals ai_cosine of q and that row; this is the search for
 * embeddings, where a tree (tld_kdtree_nn_search) saves nothing. */
TLD_API int    ai_nearest(ai_vec q, ai_vecs m, int k, int *idx, double *score);

/* ---- ai: typed structs filled by an LLM -------------------------------------------- */

/* Descriptions of a record and of labels: a member's type (ai_kind), one member
 * (ai_field), a record (ai_type), one choice or scale label (ai_label), and a question
 * with its labels (ai_labels). AI_STRUCT, AI_CHOICE and AI_SCALE make them at compile
 * time; a program that learns its schemas at run time (from a file, say) fills them
 * itself and passes them to ai_fill_dyn, ai_choose_dyn and ai_rate_dyn. size and off
 * place members in a C struct and are used only by ai_fill; ai_fill_dyn ignores them.
 *
 * A member with .list set is a list of any length, also empty, of values of its kind.
 * AI_T_rec, a record, is the kind of a list of records only: .list is set and .of is the
 * record's ai_type. of_fn is for AI_STRUCT, which cannot name another record's ai_type
 * in a constant; leave it 0. min and max bound the number of entries of a list, 0
 * meaning no bound (see AI_STRUCT). max_len bounds the number of characters of a
 * string, or of each string of a list of strings, 0 meaning no bound (see AI_STRUCT).
 * opt set makes a member of any kind, also a list, one the model may leave out: opt(kind)
 * in an AI_STRUCT. */
typedef enum { AI_T_str, AI_T_num, AI_T_int, AI_T_bool, AI_T_rec } ai_kind;
typedef struct ai_type ai_type;
typedef struct {
    const char *name; ai_kind kind; size_t off; const char *desc;
    int list;                         /* 1 = a list of kind */
    const ai_type *of;                /* AI_T_rec: the record each element is */
    const ai_type *(*of_fn)(void);    /* set by AI_STRUCT instead of .of */
    int min, max;                     /* a list: fewest and most entries, 0 = no bound */
    int max_len;                      /* a string: most characters, 0 = no bound */
    int opt;                          /* 1 = the model may leave the member out */
} ai_field;
struct ai_type { const char *name; size_t size; const ai_field *f; int n; };
typedef struct { const char *name; const char *desc; } ai_label;
typedef struct { const char *name; const char *question; const ai_label *labels; int n; } ai_labels;

/* a function AI_CHOICE, AI_SCALE or AI_STRUCT defines: no warning when a program does
 * not call it */
#define AI__FN static inline __attribute__((unused))
#define AI__CT_str  const char *
#define AI__CT_num  double
#define AI__CT_int  long
#define AI__CT_bool int

/* The list members of an AI_STRUCT: n values at v, v NULL when n is 0. Library memory
 * until ai_reset(), like the strings; never free them. */
typedef struct { int n; const char *const *v; } ai_strs;
typedef struct { int n; const double *v; } ai_nums;
typedef struct { int n; const long *v; } ai_ints;
typedef struct { int n; const int *v; } ai_bools;

/* The optional strings and booleans of an AI_STRUCT, opt(str) and opt(bool), beside ai_f
 * for opt(num) and ai_i for opt(int): .set is 1 when the model gave a value, .v; else
 * both are 0 (.v NULL for a string). */
typedef struct { int set; const char *v; } ai_s;
typedef struct { int set; int v; } ai_b;

/* The kind of an AI_STRUCT entry is pasted onto AI__CT_ (the member's C type) and
 * AI__K_ (its ai_kind, whether it is a list, the function that gives the record of a
 * list element, and whether it is optional). list(T) leaves (T) behind the pasted name,
 * which makes it the call of a macro: AI__CT_list(T) and AI__K_list(T). opt(K) does the
 * same: AI__CT_opt(K) is the member's C type, pasted from AI__OT_ and K, and AI__K_opt(K)
 * is K's AI__K_ with the last value 1. */
#define AI__CT_strs    ai_strs
#define AI__CT_nums    ai_nums
#define AI__CT_ints    ai_ints
#define AI__CT_bools   ai_bools
#define AI__CT_list(T) struct T##_list
#define AI__CT_opt(K)  AI__OT_##K
#define AI__OT_str     ai_s
#define AI__OT_num     ai_f
#define AI__OT_int     ai_i
#define AI__OT_bool    ai_b
#define AI__OT_strs    struct { int set; ai_strs v; }
#define AI__OT_nums    struct { int set; ai_nums v; }
#define AI__OT_ints    struct { int set; ai_ints v; }
#define AI__OT_bools   struct { int set; ai_bools v; }
#define AI__OT_list(T) struct { int set; struct T##_list v; }
#define AI__K_str      AI_T_str, 0, 0, 0
#define AI__K_num      AI_T_num, 0, 0, 0
#define AI__K_int      AI_T_int, 0, 0, 0
#define AI__K_bool     AI_T_bool, 0, 0, 0
#define AI__K_strs     AI_T_str, 1, 0, 0
#define AI__K_nums     AI_T_num, 1, 0, 0
#define AI__K_ints     AI_T_int, 1, 0, 0
#define AI__K_bools    AI_T_bool, 1, 0, 0
#define AI__K_list(T)  AI_T_rec, 1, T##__type, 0
#define AI__K_opt(K)   AI__K_OPT(AI__K_##K)
#define AI__K_OPT(...) AI__K_OPT1(__VA_ARGS__)
#define AI__K_OPT1(k, l, fn, o) k, l, fn, 1
#define AI__DECL(t, n, ...)  AI__CT_##t n;
/* An entry's arguments after the member are the description and, optionally, min, max
 * and max_len: four zeros are added behind them and the first four taken, so what is
 * not given is 0. AI__FIELD makes the entry's ai_field; AI__BOUND checks its bounds
 * when the program is compiled. */
#define AI__FIELD(t, n, ...) AI__FIELD1(#n, offsetof(S, n), AI__K_##t, __VA_ARGS__, 0, 0, 0, 0)
#define AI__FIELD1(name, off, ...) AI__FIELD2(name, off, __VA_ARGS__)
#define AI__FIELD2(name, off, k, l, fn, o, d, mn, mx, ml, ...) { name, k, off, d, l, NULL, fn, mn, mx, ml, o },
#define AI__BOUND(t, n, ...) AI__BOUND1(#n, AI__K_##t, __VA_ARGS__, 0, 0, 0, 0)
#define AI__BOUND1(name, ...) AI__BOUND2(name, __VA_ARGS__)
#define AI__BOUND2(name, k, l, fn, o, d, mn, mx, ml, ...)                                 \
    _Static_assert((l) || (!(mn) && !(mx)), "AI_STRUCT: min and max are for lists: " name); \
    _Static_assert((mn) >= 0 && (mx) >= 0 && (!(mx) || (mn) <= (mx)),                     \
                   "AI_STRUCT: list bounds need 0 <= min <= max: " name);                 \
    _Static_assert((ml) >= 0, "AI_STRUCT: max_len needs 0 <= max_len: " name);           \
    _Static_assert((k) == AI_T_str || !(ml), "AI_STRUCT: max_len is for strings: " name);

/* AI_STRUCT(name, FIELDS) defines struct name for ai_fill. FIELDS is an X-macro of
 * X(kind, member, "description") entries; kind is str (const char *), num (double), int
 * (long) or bool (int). The descriptions reach the model in a JSON schema.
 *
 *   #define FIX(X) X(str, title, "One-line summary") X(num, risk, "Risk 0 to 1")
 *   AI_STRUCT(fix, FIX)      // struct fix { const char *title; double risk; };
 *
 * A member can be a list: the model decides how many entries it has, none included.
 * The kinds strs, nums, ints and bools are lists of the four kinds above (ai_strs,
 * ai_nums, ai_ints, ai_bools), and list(T) is a list of struct T, an AI_STRUCT defined
 * earlier: its type is struct T_list { int n; const struct T *v; }, which every
 * AI_STRUCT(T, ...) defines. A list's description says what one entry is. Records in a
 * list may hold lists themselves.
 *
 *   #define ISSUE(X) X(str, title, "One-line summary") X(num, risk, "Risk 0 to 1")
 *   AI_STRUCT(issue, ISSUE)  // struct issue, and struct issue_list
 *   #define NOTES(X) X(strs, facts, "One short factual statement per entry") \
 *                    X(list(issue), issues, "One entry per problem")
 *   AI_STRUCT(notes, NOTES)  // struct notes { ai_strs facts; struct issue_list issues; };
 *   struct notes s;
 *   if (ai_fill(&s, notes, "Read this ticket:\n%s", "The app crashes on start") == TLD_OK) {
 *       for (int i = 0; i < s.facts.n; i++) puts(s.facts.v[i]);
 *       for (int i = 0; i < s.issues.n; i++)
 *           printf("%s (risk %.1f)\n", s.issues.v[i].title, s.issues.v[i].risk);
 *   }
 *
 * A list entry takes two more numbers, X(kind, member, "description", min, max): the
 * fewest and the most entries the list may have, 0 or left out meaning no bound. They
 * reach the model in the schema (minItems, maxItems), and a reply with a list outside
 * them does not fit: it is retried, as a wrong type is. Bounds on a member that is not
 * a list, a negative bound and min > max do not compile. A minimum makes the model
 * write that many entries whatever the text holds: asked for at least 4 problems in a
 * text with 2, it invents 2. Set one only when the entries are sure to exist.
 *
 *   #define TOP(X) X(strs, facts, "The most important facts, one per entry", 1, 3) \
 *                  X(strs, people, "Every person named", 0, 10)                    \
 *                  X(strs, places, "Every place named")
 *   AI_STRUCT(top, TOP)      // facts: 1 to 3 entries, people: at most 10, places: any
 *   struct top s;
 *   if (ai_fill(&s, top, "Read:\n%s", "Ada Lovelace was born in London.") == TLD_OK)
 *       printf("%d facts, %d people, %d places\n", s.facts.n, s.people.n, s.places.n);
 *
 * A string entry, str or strs, takes a third number, X(kind, member, "description",
 * min, max, max_len): the most characters (Unicode code points) the string, or each
 * string of the list, may have, 0 or left out meaning no bound. It reaches the model in
 * the schema (maxLength), and a reply with a longer string does not fit and is retried.
 * A string member has no min and max, so it writes 0, 0 before max_len. max_len on a
 * member that is not a string, and a negative max_len, do not compile.
 *
 * max_len is a guard, not a way to ask for short text: some small local models now and
 * then write one character over and over until the reply runs out. Most local Ollama
 * models obey maxLength while they write, so such a string stops at max_len, and so
 * does a long string that is not a runaway: it is cut, mid-word, and still fits. Some
 * local models obey it only now and then, cloud models served through Ollama do not,
 * and the Anthropic API refuses the schema; there the check after the reply is what
 * holds, at the cost of a retry. Set it well above any length a good answer needs.
 *
 *   #define CARD(X) X(str, title, "A title of a few words", 0, 0, 120) \
 *                   X(strs, tags, "Short tags", 0, 8, 40)
 *   AI_STRUCT(card, CARD)    // title: at most 120 characters; tags: at most 8, of 40 each
 *   struct card c;
 *   if (ai_fill(&c, card, "Title and tags for:\n%s", "The app crashes on start") == TLD_OK)
 *       printf("%s (%d tags)\n", c.title, c.tags.n);
 *
 * opt(kind) makes a member optional: the model may leave it out. kind is any kind above,
 * lists included, with the same bounds, which hold when the member is given. The member
 * is then a struct of .set, 1 when the model gave a value, and .v, the value, of the type
 * the kind has without opt; when it was left out both are 0 (NULL, an empty list). So a
 * value left out differs from 0, "" and an empty list given as the answer. opt(str) is an
 * ai_s, opt(num) an ai_f, opt(int) an ai_i and opt(bool) an ai_b.
 *
 *   #define READ(X) X(str, path, "Path of the file to read")                       \
 *                   X(opt(int), offset, "Line to start from, the first line is 1") \
 *                   X(opt(strs), tags, "Tags to filter by", 0, 5)
 *   AI_STRUCT(read_args, READ)  // struct read_args { const char *path; ai_i offset; ... };
 *   struct read_args a;
 *   if (ai_fill(&a, read_args, "Arguments to read %s", "notes.txt") == TLD_OK) {
 *       long first = a.offset.set ? a.offset.v : 1;
 *       printf("%s from line %ld\n", a.path, first);
 *       for (int i = 0; i < a.tags.v.n; i++) puts(a.tags.v.v[i]);
 *   }
 *
 * The schema lists only the other members as "required". A null for an optional member
 * counts as left out, since models write it to say so; any other value of the wrong type
 * does not fit and is retried. Mostly useful for the arguments of a tool (ai_chat_tool),
 * where the program has a default. Say in the description what leaving it out means.
 */
#define AI_STRUCT(name, FIELDS)                                               \
    struct name { FIELDS(AI__DECL) };                                         \
    struct name##_list { int n; const struct name *v; };                      \
    AI__FN const ai_type *name##__type(void) {                                \
        typedef struct name S;                                                \
        FIELDS(AI__BOUND)                                                     \
        static const ai_field f[] = { FIELDS(AI__FIELD) };                    \
        static const ai_type t = { #name, sizeof(S), f,                       \
                                   (int)(sizeof f / sizeof f[0]) };           \
        return &t;                                                            \
    }

/* ---- ai: decisions: pick one label ------------------------------------------------- */

#define AI__ENUM(n, d)  n,
#define AI__ONE(n, d)   +1
#define AI__LABEL(n, d) { #n, d },
#define AI__NAME(n, d)  #n,

/* AI_CHOICE(name, question, OPTIONS) defines enum name, one constant per label in order,
 * and struct name_answer { int ok; enum name value; double confidence; double p[]; }
 * (p: one probability per label), for ai_choose. OPTIONS is an X-macro of
 * X(label, "description") entries. Labels become bare enum constants, so two choices
 * cannot share a label (the compiler reports the clash). It also defines name_count, the
 * number of labels, and name_name(i), label i as a string ("" when i is not a label).
 *
 *   #define TEAM(X) X(bug, "Software defects") X(billing, "Payments and refunds")
 *   AI_CHOICE(team, "Which team should handle this?", TEAM)
 *   // team_count is 2, team_name(billing) is "billing"
 */
#define AI_CHOICE(name, question, OPTIONS)                                    \
    enum name { OPTIONS(AI__ENUM) };                                          \
    enum { name##_count = 0 OPTIONS(AI__ONE) };                               \
    struct name##_answer { int ok; enum name value; double confidence;        \
                           double p[name##_count]; };                         \
    AI__FN const char *name##_name(int i) {                                   \
        static const char *const N[] = { OPTIONS(AI__NAME) };                 \
        return i >= 0 && i < name##_count ? N[i] : "";                        \
    }                                                                         \
    AI__FN struct name##_answer name##__choose(const char *state,             \
                                               const ai_opts *o) {            \
        static const ai_label L[] = { OPTIONS(AI__LABEL) };                   \
        static const ai_labels C = { #name, question, L, name##_count };      \
        struct name##_answer r = {0};                                         \
        int i = ai__choose(&C, state, o, &r.confidence, r.p);                 \
        r.ok = i >= 0; r.value = (enum name)(i >= 0 ? i : 0);                 \
        return r;                                                             \
    }

/* ---- ai: decisions: place on an ordered scale -------------------------------------- */

/* AI_SCALE(name, question, LEVELS) defines enum name, one constant per level from lowest
 * to highest, and struct name_answer { int ok; enum name level; double score; double
 * confidence; }, for ai_rate. LEVELS is an X-macro of X(level, "description") entries.
 * score is the model's probability-weighted position, 0 (lowest level) to n-1; level is
 * score rounded to the nearest level. It also defines name_count, the number of levels,
 * and name_name(i), level i as a string ("" when i is not a level).
 *
 * How many levels a scale may have depends on the decision model, and models do not
 * advertise it: autotrust-jev (the default) needs exactly 6. A count the model rejects
 * fails with AI_EHTTP and the model's own message in ai_error(), e.g. 'question
 * "urgency": score criteria must contain exactly 6 levels'.
 *
 *   #define URGENCY(X) X(none, "No action") X(someday, "Within a month")              \
 *                      X(routine, "Within a week") X(soon, "This week")               \
 *                      X(urgent, "Today") X(critical, "Many customers, now")
 *   AI_SCALE(urgency, "How urgent is this?", URGENCY)
 */
#define AI_SCALE(name, question, LEVELS)                                      \
    enum name { LEVELS(AI__ENUM) };                                           \
    enum { name##_count = 0 LEVELS(AI__ONE) };                                \
    struct name##_answer { int ok; enum name level; double score;             \
                           double confidence; };                              \
    AI__FN const char *name##_name(int i) {                                   \
        static const char *const N[] = { LEVELS(AI__NAME) };                  \
        return i >= 0 && i < name##_count ? N[i] : "";                        \
    }                                                                         \
    AI__FN struct name##_answer name##__rate(const char *state,               \
                                             const ai_opts *o) {              \
        static const ai_label L[] = { LEVELS(AI__LABEL) };                    \
        static const ai_labels C = { #name, question, L, name##_count };      \
        struct name##_answer r = {0};                                         \
        int i = ai__rate(&C, state, o, &r.score, &r.confidence);              \
        r.ok = i >= 0; r.level = (enum name)(i >= 0 ? i : 0);                 \
        return r;                                                             \
    }

/* ---- ai: the calls a program makes ------------------------------------------------- */

#define AI__CHECK(p, T) ((void)sizeof((p) == (struct T *)0), (void *)(p))

/* ai_fill(&s, T, fmt, ...): ask the LLM to fill s, a struct T made by AI_STRUCT, for the
 * printf-style task fmt. The struct's JSON schema is appended to the prompt; a reply
 * that does not fit is retried (o->retries, default 2 extra attempts). TLD_OK on success, TLD_FAIL
 * on failure with s zeroed. Strings and lists in s are library memory until ai_reset();
 * never free them. ai_fill_with(o, &s, T, fmt, ...) takes per-call options. */
#define ai_fill(out, T, ...) \
    (AI__LITERAL(__VA_ARGS__), ai__fill(AI__CHECK(out, T), T##__type(), NULL, __VA_ARGS__))
#define ai_fill_with(o, out, T, ...) \
    (AI__LITERAL(__VA_ARGS__), ai__fill(AI__CHECK(out, T), T##__type(), (o), __VA_ARGS__))

/* ai_choose(T, state): ask the decision model which label of the choice T (AI_CHOICE)
 * fits state; returns struct T_answer (struct team_answer for T = team): .ok (0 on
 * failure), .value, .confidence and .p[label]. A state that starts with '{' and parses as JSON is sent as JSON.
 * ai_choose_with(o, T, state) takes options (model, images, fresh). */
#define ai_choose(T, state)             T##__choose((state), NULL)
#define ai_choose_with(o, T, state)     T##__choose((state), (o))

/* ai_rate(T, state): place state on the scale T (AI_SCALE); returns struct T_answer:
 * .ok (0 on failure), .score (the model's score), .level (score rounded to the nearest
 * level and clamped to the scale) and .confidence. ai_rate_with(o, T, state) takes
 * options (model, images, fresh). */
#define ai_rate(T, state)               T##__rate((state), NULL)
#define ai_rate_with(o, T, state)       T##__rate((state), (o))

/* ---- ai: descriptions built at run time -------------------------------------------- */

/* ai_fill_dyn(t, fmt, ...): ai_fill for a record described at run time. t is an ai_type
 * the program filled (size and each off are ignored); the result is the reply, checked
 * against t, as compact JSON text: one object with exactly t's members, in t's order,
 * typed as declared (str a string, num a number, int an integer, bool true/false; a
 * list member an array of them, or of objects for a list of records). A member with .opt
 * set that the model left out, or gave as null, is not in the object.
 * Library memory until ai_reset(); NULL on failure. The text can be passed on as the
 * state of a decision, which sends it as JSON. Retries as ai_fill does.
 *
 * Checked before anything is sent (AI_EARG): t->name and every member name are
 * non-empty and made of letters, digits, '_' and '-'; t->n >= 1; member names are
 * distinct; every kind is one of ai_kind; an AI_T_rec member is a list with .of set, and
 * its record passes the same checks and does not contain itself; min and max are 0 on a
 * member that is not a list, and 0 <= min <= max on a list (max 0: no upper bound);
 * max_len is 0 on a member that is not AI_T_str, and not negative.
 *
 *   ai_field f[] = { {.name = "title", .kind = AI_T_str, .desc = "One-line summary"},
 *                    {.name = "risk",  .kind = AI_T_num, .desc = "Risk 0 to 1"} };
 *   ai_type t = { .name = "fix", .f = f, .n = 2 };
 *   const char *j = ai_fill_dyn(&t, "Propose a fix for:\n%s", "The app crashes on start");
 *   // j: {"title":"...","risk":0.2}, or NULL
 *   // a list of strings, and a list of the record above
 *   ai_field g[] = { {.name = "facts", .kind = AI_T_str, .list = 1, .max = 5, .desc = "One fact per entry"},
 *                    {.name = "fixes", .kind = AI_T_rec, .list = 1, .of = &t, .desc = "Proposed fixes"} };
 *   ai_type u = { .name = "notes", .f = g, .n = 2 };
 *   const char *k = ai_fill_dyn(&u, "Read this ticket:\n%s", "The app crashes on start");
 *   // k: {"facts":["...","..."],"fixes":[{"title":"...","risk":0.2}]}, or NULL
 *
 * ai_fill_dyn_with(o, t, fmt, ...) takes per-call options, as ai_fill_with. */
TLD_API const char *ai_fill_dyn(const ai_type *t, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
TLD_API const char *ai_fill_dyn_with(const ai_opts *o, const ai_type *t, const char *fmt, ...) __attribute__((format(printf, 3, 4)));

/* The answer of ai_choose_dyn: .ok (0 on failure, when the rest is 0 and p NULL), the
 * index of the chosen label in .value, .confidence, and one probability per label in p
 * (n doubles, library memory until ai_reset()). */
typedef struct { int ok; int value; double confidence; const double *p; } ai_pick;

/* The answer of ai_rate_dyn: .ok (0 on failure), .score (0 for the first label to n-1
 * for the last), .level (score rounded to the nearest level and clamped) and
 * .confidence. */
typedef struct { int ok; int level; double score; double confidence; } ai_rating;

/* ai_choose_dyn(c, state): ai_choose for labels described at run time; c->name names the
 * decision, c->question is asked, and c->labels[0..n-1] are the choices.
 * ai_rate_dyn(c, state): ai_rate likewise, the labels ordered lowest to highest (the
 * default decision model needs exactly 6; see AI_SCALE).
 *
 * Checked before anything is sent (AI_EARG): c->name and every label name are non-empty
 * and made of letters, digits, '_' and '-'; label names are distinct; c->question and
 * every description are non-NULL; c->n >= 2.
 *
 *   ai_label L[] = { {"bug", "A software defect"}, {"billing", "Payments and refunds"} };
 *   ai_labels team = { .name = "team", .question = "Which team?", .labels = L, .n = 2 };
 *   ai_pick a = ai_choose_dyn(&team, "The app crashes on start");
 *   if (a.ok) printf("%s %.2f\n", L[a.value].name, a.confidence);
 *
 * The _with forms take options (model, images, fresh), as ai_choose_with. */
TLD_API ai_pick   ai_choose_dyn(const ai_labels *c, const char *state);
TLD_API ai_pick   ai_choose_dyn_with(const ai_opts *o, const ai_labels *c, const char *state);
TLD_API ai_rating ai_rate_dyn(const ai_labels *c, const char *state);
TLD_API ai_rating ai_rate_dyn_with(const ai_opts *o, const ai_labels *c, const char *state);

/* ---- ai: conversations with tools -------------------------------------------------- */

/* A conversation with the LLM in which the model may call tools the program defines
 * (Ollama's tool calling). The program offers each tool with an AI_STRUCT for its
 * arguments, adds a user message and runs the model. A reply either answers in text or
 * calls tools, one or several at once; the program reads each call's arguments, runs
 * the tool, gives each call a result and runs the model again, until a reply calls no
 * tool. Without tools it is a plain conversation of several turns.
 *
 *   #define PRICE(X) X(str, item, "The product name", 0, 0, 80)
 *   AI_STRUCT(price, PRICE)
 *   ai_chat *c = ai_chat_new(AI_OPTS(.system = "Use the tools when they help."));
 *   ai_chat_tool(c, "price", "The price of a product in dollars", price);
 *   ai_chat_user(c, "%s", "How much is a kettle?");
 *   const char *reply;
 *   while ((reply = ai_chat_run(c)) && ai_chat_calls(c) > 0)
 *       for (int i = 0; i < ai_chat_calls(c); i++) {
 *           struct price p;
 *           if (ai_chat_args(c, i, &p, price) == TLD_OK)
 *               ai_chat_result(c, i, "%s: 24 dollars", p.item);
 *           else
 *               ai_chat_result(c, i, "error: %s", ai_error());
 *       }
 *   if (reply) puts(reply);
 *   ai_chat_free(c);
 *
 * With several tools, ai_chat_call(c, i).name says which one a call is for.
 * ai_chat_msg reads the messages back, and ai_chat_assistant adds a reply the program
 * writes, so a program can save a conversation, restore it, or build one from parts.
 * The conversation belongs to the caller: it keeps its own copies of what it holds,
 * survives ai_reset() and is freed with ai_chat_free. What the ai_chat_ calls return
 * (text, names, arguments, the strings and lists of a filled struct) is library memory
 * until ai_reset(), as for every ai_ call. Use a conversation from one thread at a time. */
typedef struct ai_chat ai_chat;

/* A new, empty conversation; NULL on failure (AI_ENOMEM, or AI_EARG when o->images is
 * set: a conversation sends no images). o may be NULL; it is copied and applies to every
 * ai_chat_run: the model (o->model, else TLD_AI_LLM), the system prompt and the text
 * options, with unset fields taken from ai_defaults(.opts) at each run (images there are
 * not sent either). retries and max_retries bound the attempts at a reply that does not
 * fit, as for ai_fill. */
TLD_API ai_chat *ai_chat_new(const ai_opts *o);

/* Free c and everything it holds; NULL is ignored. What the ai_chat_ calls returned stays
 * valid until ai_reset(). */
TLD_API void ai_chat_free(ai_chat *c);

/* ai_chat_tool(c, name, desc, T): offer the model a tool called name, described by desc,
 * whose arguments are a struct T made by AI_STRUCT. Its members, descriptions and bounds
 * become the tool's parameters, the JSON schema ai_fill sends. To make an argument of the
 * tool optional, declare it with opt(kind), X(opt(int), limit, "Most lines to read"): the
 * model may leave it out, and .set says whether it gave one (see AI_STRUCT). Every later
 * ai_chat_run sends the tools. ai_chat_tool_dyn takes an ai_type built at run time, checked as
 * ai_fill_dyn checks it; t is not copied and must stay valid as long as c.
 * TLD_OK, or TLD_FAIL with AI_EARG: NULL c or desc, a name that is empty, not made of
 * letters, digits, '_' and '-', or already a tool of c, or a bad t. */
#define ai_chat_tool(c, name, desc, T) ai_chat_tool_dyn((c), (name), (desc), T##__type())
TLD_API int ai_chat_tool_dyn(ai_chat *c, const char *name, const char *desc, const ai_type *t);

/* Add a user message, the printf-style fmt, to c; nothing is sent until ai_chat_run.
 * TLD_OK, or TLD_FAIL with AI_EARG (NULL c or fmt, or a call of the last reply has no
 * result yet). */
TLD_API int ai_chat_user(ai_chat *c, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

/* Send the conversation to the model and add its reply. Returns the reply's text, library
 * memory until ai_reset(): the answer, or the text that came with tool calls (often "").
 * ai_chat_calls(c) says how many tools the reply calls. NULL on failure, and c is then as
 * it was. A reply does not fit when it calls a tool c does not have, or when a call's
 * arguments do not fit the tool's struct (a member missing, unless it is optional, or of
 * the wrong type, a list or string outside its bounds). Such a reply is retried as
 * ai_fill retries; when no attempt fits the run fails with AI_ESCHEMA and the message
 * names the call (price.item missing or wrong type). After a successful run every call
 * names a tool of c and has arguments that fit. AI_EARG when the conversation does not end in a user
 * message or in results, or when a call of the last reply has no result. ai_last()
 * describes the last request sent, its thinking text included. With .on_text in the
 * conversation's options the reply's text is also delivered in pieces; an attempt that
 * delivered one is not retried, and a failed or cancelled run leaves c as it was. */
TLD_API const char *ai_chat_run(ai_chat *c);

/* The number of tool calls in the last reply: 0 before the first run, after a reply that
 * calls no tool, and for NULL. Does not change ai_status(). */
TLD_API int ai_chat_calls(const ai_chat *c);

/* Call i (0 to ai_chat_calls(c) - 1) of the last reply: .name, the tool, and .args, its
 * arguments as compact JSON text holding exactly the tool's members, in order, without
 * the optional ones the model left out (as ai_fill_dyn returns them). Library memory
 * until ai_reset(); .name and .args are NULL on failure (AI_EARG for a bad i). */
typedef struct { const char *name; const char *args; } ai_call;
TLD_API ai_call ai_chat_call(const ai_chat *c, int i);

/* ai_chat_args(c, i, &s, T): fill s, a struct T, with the arguments of call i. T must be
 * the struct the call's tool was offered with. TLD_OK, or TLD_FAIL with s zeroed
 * (AI_EARG: a bad i, or another struct). Strings and lists in s are library memory until
 * ai_reset(). */
#define ai_chat_args(c, i, out, T) ai__chat_args((c), (i), AI__CHECK(out, T), T##__type())

/* Give call i of the last reply its result, the printf-style fmt; the model reads it at
 * the next ai_chat_run. Each call needs exactly one result before the conversation goes
 * on (ai_chat_user, ai_chat_run), in call order: Ollama pairs results with calls by
 * position. A tool that failed answers with the reason ("error: no price for
 * Atlantis"), so the model can try again. TLD_OK, or TLD_FAIL with AI_EARG (NULL c or
 * fmt, a bad i, call i already has a result, or an earlier call has none). */
TLD_API int ai_chat_result(ai_chat *c, int i, const char *fmt, ...) __attribute__((format(printf, 3, 4)));

/* Add a reply of the model that the program writes, the printf-style fmt, to c: to
 * restore a saved conversation, or to build one from chosen parts. calls is NULL for a
 * reply that calls no tool, or the reply's tool calls as JSON text, an array of
 * {"name": tool, "args": {...}} in call order, as ai_chat_msg gives them:
 *
 *   #define PRICE(X) X(str, item, "The product name", 0, 0, 80)
 *   AI_STRUCT(price, PRICE)
 *   ai_chat *c = ai_chat_new(NULL);
 *   ai_chat_tool(c, "price", "The price of a product in dollars", price);
 *   ai_chat_user(c, "%s", "How much is a kettle?");
 *   ai_chat_assistant(c, "[{\"name\":\"price\",\"args\":{\"item\":\"kettle\"}}]", "%s", "");
 *   ai_chat_result(c, 0, "%s", "kettle: 24 dollars");
 *   if (ai_chat_assistant(c, NULL, "%s", "A kettle is 24 dollars.") != TLD_OK) return 1;
 *   ai_chat_free(c);
 *
 * The calls are checked as ai_chat_run checks the model's: each names a tool of c and
 * has arguments that fit its struct; what is kept and sent is the arguments as checked,
 * exactly the tool's members (others are dropped), as ai_chat_msg shows them. They
 * become the last reply's calls, so each needs a result (ai_chat_result) before the
 * conversation goes on. Nothing is sent; to have the model answer, add a user message
 * or the results and call ai_chat_run. TLD_OK, or
 * TLD_FAIL with AI_EARG (NULL c or fmt, a call of the last reply has no result yet,
 * calls is not such an array, or a call does not fit) and c as it was. */
TLD_API int ai_chat_assistant(ai_chat *c, const char *calls, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));

/* The number of messages in c: user messages, replies and results, in order, without
 * the system prompt. 0 for NULL. */
TLD_API int ai_chat_len(const ai_chat *c);

/* Message i (0 to ai_chat_len(c) - 1) of c: .role, "user", "assistant" (a reply of the
 * model, or one added by ai_chat_assistant) or "tool" (a result); .text, its text ("" for
 * none); .calls, for a reply that calls tools, the calls as JSON text, an array of
 * {"name": tool, "args": {...}} with exactly the tool's members, in order (what
 * ai_chat_assistant takes), else NULL; .tool, for a result, the tool whose call it
 * answers, else NULL. With ai_chat_assistant, ai_chat_user and ai_chat_result a program
 * saves a conversation and restores it, or copies the messages it chooses into a new
 * one. Library memory until ai_reset(); .role and .text are NULL on failure (AI_EARG for
 * NULL c or a bad i). */
typedef struct { const char *role; const char *text; const char *calls; const char *tool; } ai_msg;
TLD_API ai_msg ai_chat_msg(const ai_chat *c, int i);

/* ai_chat_user, ai_chat_result and ai_chat_assistant are also macros that require a
 * literal format (see AI__LITERAL); (ai_chat_user)(c, fmt, ...) calls the function
 * itself. */
#define ai_chat_user(c, ...) (AI__LITERAL(__VA_ARGS__), (ai_chat_user)((c), __VA_ARGS__))
#define ai_chat_result(c, i, ...) (AI__LITERAL(__VA_ARGS__), (ai_chat_result)((c), (i), __VA_ARGS__))
#define ai_chat_assistant(c, calls, ...) \
    (AI__LITERAL(__VA_ARGS__), (ai_chat_assistant)((c), (calls), __VA_ARGS__))

/* ---- ai: asking a person ----------------------------------------------------------- */

/* Ask a person (HUMAN REVIEW at the top of this file). The first call writes
 * TLD_AI_REVIEWS/<key>.json, the
 * key a hash of what and payload, and returns NULL with ai_status() == AI_OK; so does
 * every call while the review is open. Once a person has set "status" to "done" and
 * "answer" to a string, the call returns that answer (library memory). NULL with
 * another status on errors. */
TLD_API const char *ai_review(const char *what, const char *payload);

/* ---- ai: errors and the last call -------------------------------------------------- */

/* The message about this thread's last call: why it failed, or empty after a success
 * (ai_review leaves a note while a review is open). Valid until the thread's next call. */
TLD_API const char *ai_error(void);

/* The status code (AI_OK, AI_ENOSERVER, ...) of this thread's last call. */
TLD_API int         ai_status(void);

/* Details of a request to the server, from ai_last(). Strings are library memory. */
typedef struct {
    const char *thinking;         /* model's thinking text, if requested */
    long   prompt_tokens, output_tokens;
    double seconds;               /* wall time of the request, 0 if cached */
    int    from_cache;
    const char *model;            /* model that answered */
    const char *host;             /* server that was asked, "in-process" with ai_config.send,
                                     a backend's name for its models */
    long   cache_read_tokens;     /* of prompt_tokens: read from the provider's prompt cache */
    long   cache_write_tokens;    /* of prompt_tokens: written to it */
    ai_f   cost;                  /* US dollars, as the backend estimates them. Not set:
                                     unknown, or a local model. 0 when from_cache */
} ai_info;

/* Details of the last request this thread sent (or tried to send) to the server. After
 * ai_fill and ai_chat_run that is the last attempt; ai_total() has them all. */
TLD_API const ai_info *ai_last(void);

/* What the process has used, from ai_total(). */
typedef struct {
    long requests, failed;        /* requests made; of these, the ones that got no reply:
                                     an error, a timeout, cancelled */
    long replays;                 /* answered from TLD_AI_DB, in no other number here */
    int64_t prompt_tokens, output_tokens, cache_read_tokens, cache_write_tokens;
    double cost;                  /* US dollars, of the requests whose cost is known */
    long unpriced;                /* requests to a backend that used tokens and whose cost is
                                     not known: with any, cost is too low */
} ai_totals;

/* The requests of all threads since the start or the last ai_total_reset(). Every attempt of
 * ai_fill and ai_chat_run counts, also those whose reply did not fit, since each was paid for.
 * A failed request counts with the tokens and the cost it reported, if any. */
TLD_API ai_totals ai_total(void);

/* Start the totals at 0 again. */
TLD_API void ai_total_reset(void);

/* ---- ai: library memory ------------------------------------------------------------ */

/* sprintf into library memory: the formatted string, valid until ai_reset() (never free
 * it); NULL on failure. */
TLD_API const char *ai_fmt(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* ai_text, ai_text_with, ai_fmt, ai_fill_dyn and ai_fill_dyn_with are also macros that require a literal format (see
 * AI__LITERAL); (ai_text)(fmt, ...) calls the function itself. */
#define ai_text(...) (AI__LITERAL(__VA_ARGS__), (ai_text)(__VA_ARGS__))
#define ai_text_with(o, ...) (AI__LITERAL(__VA_ARGS__), (ai_text_with)((o), __VA_ARGS__))
#define ai_fmt(...) (AI__LITERAL(__VA_ARGS__), (ai_fmt)(__VA_ARGS__))
#define ai_fill_dyn(t, ...) (AI__LITERAL(__VA_ARGS__), (ai_fill_dyn)((t), __VA_ARGS__))
#define ai_fill_dyn_with(o, t, ...) \
    (AI__LITERAL(__VA_ARGS__), (ai_fill_dyn_with)((o), (t), __VA_ARGS__))

/* Free every string and vector the library has returned, in all threads. Call it only
 * when no thread still uses them; the library keeps working afterwards. */
TLD_API void        ai_reset(void);

/* ---- ai: parallel work ------------------------------------------------------------- */

/* Run fn(i, ctx) for i = 0..n-1 on `threads` threads and wait for all. The calling
 * thread works too; the calls run concurrently, in no fixed order, and may themselves
 * call tld.h. */
TLD_API void ai_parallel(int n, int threads, void (*fn)(int i, void *ctx), void *ctx);

/* internals used by the macros */
TLD_API int ai__fill(void *out, const ai_type *t, const ai_opts *o, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
TLD_API int ai__choose(const ai_labels *c, const char *state, const ai_opts *o, double *confidence,
               double *p);
TLD_API int ai__rate(const ai_labels *c, const char *state, const ai_opts *o, double *score,
             double *confidence);
TLD_API int ai__chat_args(const ai_chat *c, int i, void *out, const ai_type *t);

/* internals for a companion header that sends requests in another way (batches). An ai__ask is
 * the request that ai_text_with (t NULL) or ai_fill_with would send for the finished prompt to
 * a model of a backend, with its cache key: both build it with the same code. */
typedef struct {
    char base[24];        /* the key without the "#n" of the n-th identical request */
    char *endpoint, *model, *digest, *body; /* malloc'd; body without prompt_cache */
    char *prompt_cache;   /* malloc'd JSON for the body's "prompt_cache", or NULL */
    int fresh;            /* the cache is not to be asked (.fresh, TLD_AI_FRESH) */
} ai__ask;
/* TLD_OK, or TLD_FAIL with the status set and *a zeroed. AI_EARG: not a model of a backend. */
TLD_API int ai__ask_make(const ai_opts *o, const ai_type *t, const char *prompt, ai__ask *a);
TLD_API void ai__ask_free(ai__ask *a);
/* The stored reply under key base#n, whatever a->fresh says: 1 and *reply (malloc'd), 0 when
 * there is none or no cache, -1 on failure. */
TLD_API int ai__ask_cached(const ai__ask *a, int n, char **reply);
/* Store reply, neutral JSON text, under base#n in TLD_AI_DB and in the loaded cache, so that
 * the n-th such call replays it. TLD_OK, also without a cache; TLD_FAIL when it is not stored. */
TLD_API int ai__ask_store(const ai__ask *a, int n, const char *reply);
/* Read reply, a success or a failure as an ai_send_fn gives it, as the call would: into *text
 * (library memory; t NULL), or into the struct out of type t. Sets ai_last(); replay: it is
 * from the cache and cost nothing. TLD_OK or TLD_FAIL. */
TLD_API int ai__ask_read(const ai__ask *a, const char *reply, int replay, const ai_type *t, void *out,
                         const char **text);
/* Add the request that gave reply to ai_total(). TLD_OK, or TLD_FAIL when it was not counted. */
TLD_API int ai__ask_count(const char *reply);
/* The seconds a request may take (TLD_AI_TIMEOUT), or -1 with the status set. */
TLD_API double ai__ask_timeout(void);
/* Set this thread's ai_status() and ai_error(); AI_OK and "" clear them. Returns -1. */
TLD_API int ai__set_error(int status, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

/* ---- rng --------------------------------------------------------------------------- */
/* rng: the xoshiro256** random number generator (seedable, and splittable for threads)
 * with uniform, integer, Gaussian and gamma draws, plus alias-table sampling from a
 * discrete distribution. A generator is not locked: use one per thread. */

/* Opaque generator state. Create with tld_rng_alloc or tld_rng_split, free with
 * tld_rng_free. */
typedef struct tld_rng tld_rng;

/* Opaque alias table for sampling from a discrete distribution (tld_rng_dist_*). */
struct tld_rng_dist;

/* Allocate a generator in *rng seeded with seed; the same seed gives the same sequence.
 * seed 0 picks a seed from /dev/urandom, mixed with the time, the process id and a
 * counter, so every generator made with seed 0 has its own stream, also across jobs
 * started at the same moment. Free with tld_rng_free. */
TLD_API int tld_rng_alloc(struct tld_rng **rng, uint64_t seed);

/* Allocate a generator for another thread in *target: it continues rng's current
 * stream, and rng itself jumps 2^128 draws ahead, so the two streams never overlap.
 * Free with tld_rng_free. */
TLD_API int tld_rng_split(struct tld_rng** target, struct tld_rng* rng);

/* Reseed an existing generator (seed is used as given, 0 included) and drop any cached
 * Gaussian deviate. */
TLD_API int tld_rng_set_seed(struct tld_rng *s, uint64_t seed);

/* Free a generator; NULL is ignored. */
TLD_API void tld_rng_free(struct tld_rng* rng);

/* Uniform double on the open interval (0, 1): never exactly 0 or 1. The double results
 * below are NaN, and tld_rng_int / tld_rng_dist_sample give -1, for a NULL generator or
 * table (with an error). */
TLD_API double tld_rng_double(struct tld_rng* rng);

/* Normal deviate with mean mu and standard deviation sigma (Marsaglia's polar method:
 * values are made in pairs and every other call returns the cached second one, a cache
 * shared with tld_rng_gamma). */
TLD_API double tld_rng_gaussian(struct tld_rng* rng, double mu, double sigma);

/* Gamma deviate with the given shape (> 0, not checked) and scale; mean shape * scale. */
TLD_API double tld_rng_gamma(struct tld_rng* rng, double shape, double scale);

/* Uniform integer in [0, a), without modulo bias; 0 when a <= 1. */
TLD_API int tld_rng_int(struct tld_rng* rng,int a);

/* Build in *dist an alias table that samples index i in [0, n) with probability
 * w[i] / sum(w). Weights must be >= 0 with a finite, positive sum. The table holds no
 * generator: each sample draws from the one passed in, so one table can serve several
 * threads, each with its own generator. Free with tld_rng_dist_free. */
TLD_API int tld_rng_dist_alloc(struct tld_rng_dist** dist, double* w, int n);

/* One sample from the table, drawn with rng: an index in [0, n). */
TLD_API int tld_rng_dist_sample(struct tld_rng_dist* d, struct tld_rng* rng);

/* Free an alias table; NULL is ignored. */
TLD_API void tld_rng_dist_free(struct tld_rng_dist* d);

/* ---- sort -------------------------------------------------------------------------- */
/* sort: in-place sorting of arrays of char, int8_t..int64_t, uint8_t..uint64_t, float
 * and double, ascending or descending; TLD_SORT_ASC and TLD_SORT_DESC pick the function
 * from the array's type. */

/* TLD__SORT_HEADER(type) declares sort_desc_<type> and sort_asc_<type>. */
#define TLD__SORT_HEADER(type)                       \
        int tld_sort_desc_##type(type *a, int len); \
        int tld_sort_asc_##type (type* a, int len);

/* Sort len elements of a in place, descending (sort_desc_*) or ascending (sort_asc_*),
 * with qsort (not stable). Always TLD_OK. Arrays holding NaN have no defined order. */
TLD__SORT_HEADER(char)
        TLD__SORT_HEADER(int8_t)
        TLD__SORT_HEADER(uint8_t)
        TLD__SORT_HEADER(int16_t)
        TLD__SORT_HEADER(uint16_t)
        TLD__SORT_HEADER(int32_t)
        TLD__SORT_HEADER(uint32_t)
        TLD__SORT_HEADER(int64_t)
        TLD__SORT_HEADER(uint64_t)
        TLD__SORT_HEADER(float)
        TLD__SORT_HEADER(double)

/* TLD_SORT_DESC(a, len): sort_desc_<type>(a, len) for a's element type. */
#define TLD_SORT_DESC(A,N) _Generic((A),                                \
                                    char* : tld_sort_desc_char,             \
                                    int8_t* : tld_sort_desc_int8_t,         \
                                    uint8_t* : tld_sort_desc_uint8_t,       \
                                    int16_t* : tld_sort_desc_int16_t,       \
                                    uint16_t* : tld_sort_desc_uint16_t,     \
                                    int32_t *: tld_sort_desc_int32_t,       \
                                    uint32_t* : tld_sort_desc_uint32_t,     \
                                    int64_t* : tld_sort_desc_int64_t,       \
                                    uint64_t*: tld_sort_desc_uint64_t,      \
                                    float* : tld_sort_desc_float,           \
                                    double* : tld_sort_desc_double)(A,N)

/* TLD_SORT_ASC(a, len): sort_asc_<type>(a, len) for a's element type. */
#define TLD_SORT_ASC(A,N) _Generic((A),                             \
                                   char* : tld_sort_asc_char,           \
                                   int8_t* : tld_sort_asc_int8_t,       \
                                   uint8_t* : tld_sort_asc_uint8_t,     \
                                   int16_t* : tld_sort_asc_int16_t,     \
                                   uint16_t* : tld_sort_asc_uint16_t,   \
                                   int32_t *: tld_sort_asc_int32_t,     \
                                   uint32_t* : tld_sort_asc_uint32_t,   \
                                   int64_t* : tld_sort_asc_int64_t,     \
                                   uint64_t*: tld_sort_asc_uint64_t,    \
                                   float* : tld_sort_asc_float,         \
                                   double* : tld_sort_asc_double)(A,N)

#undef TLD__SORT_HEADER

/* ---- shuffle ----------------------------------------------------------------------- */
/* shuffle: uniform random permutation (Fisher-Yates) in place of arrays of char,
 * int8_t..int64_t, uint8_t..uint64_t, float and double; TLD_SHUFFLE picks the function
 * from the array's type. */

/* TLD__SHUFFLE_HEADER(type) declares tld_shuffle_<type>. */
#define TLD__SHUFFLE_HEADER(type)                        \
        int tld_shuffle_##type(type *a, int len, struct tld_rng* rng);

/* Shuffle len elements of a in place, drawing from rng (see tld_rng_alloc). Always TLD_OK. */
TLD__SHUFFLE_HEADER(char)
        TLD__SHUFFLE_HEADER(int8_t)
        TLD__SHUFFLE_HEADER(uint8_t)
        TLD__SHUFFLE_HEADER(int16_t)
        TLD__SHUFFLE_HEADER(uint16_t)
        TLD__SHUFFLE_HEADER(int32_t)
        TLD__SHUFFLE_HEADER(uint32_t)
        TLD__SHUFFLE_HEADER(int64_t)
        TLD__SHUFFLE_HEADER(uint64_t)
        TLD__SHUFFLE_HEADER(float)
        TLD__SHUFFLE_HEADER(double)

/* TLD_SHUFFLE(a, len, rng): tld_shuffle_<type>(a, len, rng) for a's element type. */
#define TLD_SHUFFLE(A,N,R) _Generic((A),                                 \
                                    char* : tld_shuffle_char,             \
                                    int8_t* : tld_shuffle_int8_t,         \
                                    uint8_t* : tld_shuffle_uint8_t,       \
                                    int16_t* : tld_shuffle_int16_t,       \
                                    uint16_t* : tld_shuffle_uint16_t,     \
                                    int32_t *: tld_shuffle_int32_t,       \
                                    uint32_t* : tld_shuffle_uint32_t,     \
                                    int64_t* : tld_shuffle_int64_t,       \
                                    uint64_t*: tld_shuffle_uint64_t,      \
                                    float* : tld_shuffle_float,           \
                                    double* : tld_shuffle_double)(A,N,R)

#undef TLD__SHUFFLE_HEADER

/* ---- stats ------------------------------------------------------------------------- */
/* stats: descriptive statistics of double arrays (mean, variance, covariance, Pearson
 * correlation, Shannon entropy, standardising), the sigmoid, the normal density, Gaussian
 * kernel density estimates, quantile normalisation of the columns of a matrix, and the
 * area under the ROC curve with the best score threshold. Results come back through
 * pointer arguments. */

/* Shannon entropy in bits of the distribution vec[i] / sum(vec) (n >= 1, every
 * vec[i] >= 0); 0 when all values are 0. */
TLD_API int tld_shannon(double *vec, int n, double *entropy);

/* Arithmetic mean of n >= 1 values. */
TLD_API int tld_mean(double *vec, int n, double *mean);

/* Variance dividing by n (population, n >= 1) or by n - 1 (sample, n >= 2). */
TLD_API int tld_pop_variance(double *vec, int n, double *variance);
TLD_API int tld_sample_variance(double *vec, int n, double *variance);

/* Standardise vec in place to (x - mean) / sd, with the sample standard deviation;
 * the mean and sd used come back in *mean and *stdev. TLD_FAIL when sd is 0 or n < 2. */
TLD_API int tld_standardise(double *vec, int n, double *mean, double *stdev);

/* Covariance of two arrays of n values, dividing by n - 1 (sample, n >= 2) or by n
 * (population). */
TLD_API int tld_sample_covariance(double *vec_a, double *vec_b, int n, double *cov);
TLD_API int tld_pop_covariance(double *vec_a, double *vec_b, int n, double *cov);

/* Pearson correlation of two arrays of n values, in [-1, 1]; 0 when either array is
 * constant. */
TLD_API int tld_pearson_corr(double *vec_a, double *vec_b, int n, double *corr);

/* 1 / (1 + exp(-x)) into *out, computed without overflow, for every x: NaN gives NaN,
 * +inf 1 and -inf 0. */
TLD_API int tld_sigmoid(double x, double *out);

/* Density at x of the normal distribution with mean mu and standard deviation
 * sigma (> 0). */
TLD_API int tld_normal_pdf(double x, double mu, double sigma, double* p);

/* Gaussian kernel density estimate of data[0..data_len-1], bandwidth sd * (3n/4)^(-1/5),
 * evaluated at the centres of n_steps equal bins spanning [min, max] of the data. *out
 * is a new n_steps x 2 tld_galloc matrix, out[i][0] = x and out[i][1] = density; free with
 * tld_gfree. */
TLD_API int tld_kde_pdf(double *data, int data_len, int n_steps, double ***out);

/* Weighted kernel density estimate: value data[i] seen cnt[i] (>= 0) times. The density
 * is evaluated at each data[i]: *out is a new data_len x 2 tld_galloc matrix, out[i][0] =
 * data[i] and out[i][1] = density; free with tld_gfree. */
TLD_API int tld_kde_count_pdf(double *data,double* cnt, int data_len, double*** out);

/* Quantile-normalise, in place, the m columns of the n x m matrix data (data[i][j] is
 * row i, column j; e.g. from tld_galloc(&data, n, m)). Afterwards every column has the same
 * distribution: the mean over columns of the sorted values. Tied values in a column
 * share the mean of their positions. NaN is an error. */
TLD_API int tld_quantile_normalise(double** data, int n, int m);

/* ROC analysis of n samples: Y[i] is the label (1.0 positive; any other value in [0, 1]
 * negative), Y_hat[i] the score (higher means more likely positive; no NaN). Both
 * classes must occur. *auc is the AUC (trapezoids, tied scores form one step) and *t
 * the score nearest the (0, 1) corner of the curve: call Y_hat >= *t positive. Either
 * output may be NULL when it is not wanted:
 *
 *   double y[4] = {1, 1, 0, 0}, score[4] = {0.9, 0.4, 0.5, 0.1}, auc;
 *   if(tld_auc(y, score, 4, NULL, &auc) != TLD_OK) return 1;      // auc is 0.75
 */
TLD_API int tld_auc(double *Y, double *Y_hat, int n, double *t, double *auc);

/* ---- logsum ------------------------------------------------------------------------ */
/* logsum: arithmetic on probabilities stored as logarithms (log-sum-exp via a lookup
 * table) and tolerant floating-point equality. */

/* Fill logsum's lookup table. Optional (logsum does it on first use); thread-safe. */
TLD_API void tld_logsum_init(void);

/* log(exp(a) + exp(b)) for log-space values, from a table with steps of 0.001. NaN if
 * either is NaN; -INFINITY acts as log(0); returns max(a, b) when they differ by 15.7 or
 * more. */
TLD_API float tld_logsum(const float a,const float b);

/* 1 if a and b are equal up to a relative difference of FLT_EPSILON / DBL_EPSILON (an
 * absolute one when either is 0 or both are tiny), else 0. */
TLD_API int tld_nearly_equal_float(float a, float b);
TLD_API int tld_nearly_equal_double(double a, double b);

/* TLD_NEARLY_EQUAL(X, Y): tld_nearly_equal_float or tld_nearly_equal_double, chosen by the type of X
 * (float or double only). */
#define TLD_NEARLY_EQUAL(X,Y) _Generic((X),                        \
                                float: tld_nearly_equal_float,  \
                                double: tld_nearly_equal_double \
                )(X,Y)

/* ---- kdtree ------------------------------------------------------------------------ */
/* kdtree: a k-d tree of double vectors with caller-chosen ids for nearest-neighbour
 * search by Euclidean distance; points can be built in bulk or inserted one at a time.
 * It is for points of few dimensions: up to about 10 a search visits a small part of
 * the tree, from about 16 it visits most of the points and is no faster than comparing
 * them all. For embeddings (hundreds of dimensions) use ai_nearest.
 * Not locked: changing a tree (alloc, build, insert, rebalance, reset) needs it to
 * itself, but searches only read it and may run at the same time. */

/* Opaque tree; create with tld_kdtree_alloc, free with tld_kdtree_free. */
typedef struct tld_kdtree tld_kdtree;

/* Allocate in *tree an empty tree for points of dim (> 0) doubles. Storage grows as
 * points are added. Free with tld_kdtree_free. */
TLD_API int tld_kdtree_alloc(tld_kdtree **tree, int dim);

/* Free the tree and all its points; NULL is ignored. */
TLD_API void tld_kdtree_free(tld_kdtree *t);

/* Remove every point and keep the memory for reuse. */
TLD_API int tld_kdtree_reset(tld_kdtree *t);

/* Add n points x[i] (each of the tree's dim doubles) with ids[i] and rebuild the tree
 * balanced. The points are copied; x and ids are not changed. On failure (no memory)
 * the tree is unchanged. */
TLD_API int tld_kdtree_build(tld_kdtree *t, double **x, uint32_t *ids, int n);

/* Insert one point x (dim doubles) with id (copied). Every 10000 insertions the tree is
 * rebuilt if its depth is more than 10 levels off the balanced depth. On failure (no
 * memory) the tree is unchanged. */
TLD_API int tld_kdtree_insert(tld_kdtree *t, double *x, uint32_t id);

/* Rebuild the tree balanced from the points it holds (allocates nothing). */
TLD_API int tld_kdtree_rebalance(tld_kdtree *t);

/* The id of the stored point nearest to x (dim doubles) into *id. TLD_FAIL (with an error)
 * when the tree is empty. */
TLD_API int tld_kdtree_nn_search(tld_kdtree *t, double *x, uint32_t *id);

/* Brute force: the id of the stored point nearest to x, comparing every point; TLD_FAIL
 * (with an error) when the tree is empty. For checking tld_kdtree_nn_search. */
TLD_API int tld_kdtree_bf_search(tld_kdtree *t, double *x, uint32_t *id);

/* ---- bpm --------------------------------------------------------------------------- */
/* bpm: approximate string search: where a pattern occurs in a text with at most k edits
 * (substitutions, insertions, deletions), by Myers' bit-parallel algorithm, for patterns
 * and texts of any length. AVX2 or NEON kernels are chosen at run time and give the same
 * results as the plain ones. A compiled pattern is read-only: threads may share it. */


/* A compiled pattern (opaque). Create with tld_bpm_alloc, free with tld_bpm_free. A
 * search only reads it, so several threads may search with one pattern at once. */
typedef struct tld_bpm tld_bpm;

/* One match: text[start, end) aligns to the pattern with dist edits (its Levenshtein
 * distance). start == end only when dist is the pattern length (every byte deleted). */
typedef struct {
        int64_t start;
        int64_t end;
        int dist;
} tld_bpm_hit;

/* Flags for tld_bpm_alloc. TLD_BPM_NOCASE: an ASCII letter in the pattern matches
 * either case in the text (other bytes match only themselves). TLD_BPM_PLAIN: never use
 * the AVX2 or NEON kernels; results are the same, so this is for tests and timing. */
#define TLD_BPM_NOCASE 1
#define TLD_BPM_PLAIN 2

/* Compile the len (> 0) bytes at pattern into *bpm; the bytes may be anything, including
 * 0, and are copied. flags is 0 or TLD_BPM_NOCASE and TLD_BPM_PLAIN or'ed together. The
 * pattern takes about 16 bytes per distinct byte for every 64 bytes of length (a
 * 10000-byte DNA pattern about 13 KB). Free with tld_bpm_free. */
TLD_API int tld_bpm_alloc(tld_bpm **bpm, const char *pattern, int len, int flags);

/* Free a compiled pattern; NULL is ignored. */
TLD_API void tld_bpm_free(tld_bpm *b);

/* The best match of the pattern in the len (>= 0) bytes at text: the smallest distance;
 * of the matches with that distance the first one tld_bpm_find would return for k = that
 * distance. An empty text gives {0, 0, pattern length}. Time grows with
 * len * (pattern length / 64), plus a pass over at most twice the pattern length.
 *
 *   tld_bpm *b = NULL;
 *   tld_bpm_hit h;
 *   const char text[] = "a call to tld_json_get_string";
 *   if(tld_bpm_alloc(&b, "tld_jsn_get_str", 15, 0) != TLD_OK) return 1;
 *   if(tld_bpm_best(b, text, (int64_t)(sizeof text - 1), &h) != TLD_OK) return 1;
 *   if(h.dist != 1 || h.start != 10 || h.end != 26) return 1;      // 1 edit, at [10, 26)
 *   tld_bpm_free(b);
 */
TLD_API int tld_bpm_best(const tld_bpm *b, const char *text, int64_t len, tld_bpm_hit *hit);

/* Every match with at most k (>= 0) edits in the len (>= 0) bytes at text, in order, none
 * overlapping another: *hits (which must be NULL) gets an array of *n_hits matches, freed
 * with free(), or stays NULL when there are none. A match ends where the distance is
 * smallest locally and starts where the longest stretch of text with that distance does;
 * where two such matches overlap, the one with the smaller distance is kept (then the
 * one that starts first, then the longer one), deciding from left to right. k above the
 * pattern length is taken as the pattern length. An empty text has no matches.
 *
 *   tld_bpm *b = NULL;
 *   tld_bpm_hit *hits = NULL;
 *   int64_t n = 0;
 *   const char text[] = "colour, color or colr";
 *   if(tld_bpm_alloc(&b, "color", 5, 0) != TLD_OK) return 1;
 *   if(tld_bpm_find(b, text, (int64_t)(sizeof text - 1), 1, &hits, &n) != TLD_OK) return 1;
 *   if(n != 3) return 1;
 *   if(hits[1].start != 8 || hits[1].end != 13 || hits[1].dist != 0) return 1;      // "color"
 *   if(hits[2].start != 17 || hits[2].end != 21 || hits[2].dist != 1) return 1;     // "colr"
 *   free(hits);
 *   tld_bpm_free(b);
 */
TLD_API int tld_bpm_find(const tld_bpm *b, const char *text, int64_t len, int k, tld_bpm_hit **hits, int64_t *n_hits);

/* The Levenshtein distance between the pattern and all len (>= 0) bytes at text, into
 * *dist: the fewest substitutions, insertions and deletions that turn one into the other
 * (with TLD_BPM_NOCASE, letters that differ only in case are equal). An empty text gives
 * the pattern length. len is at most INT32_MAX minus the pattern length. To compare one
 * string with many, compile it once and call this for each of the others; for a pattern
 * of at most 64 bytes the call allocates nothing.
 *
 *   tld_bpm *b = NULL;
 *   int d = -1;
 *   if(tld_bpm_alloc(&b, "kitten", 6, 0) != TLD_OK) return 1;
 *   if(tld_bpm_distance(b, "sitting", 7, &d) != TLD_OK) return 1;
 *   if(d != 3) return 1;      // 3 edits
 *   tld_bpm_free(b);
 */
TLD_API int tld_bpm_distance(const tld_bpm *b, const char *text, int64_t len, int *dist);

/* The kernel searches with b run: "word" (pattern of at most 64 bytes), "block" (longer
 * patterns), "avx2" or "neon" (long patterns, when the CPU has the instructions and
 * TLD_BPM_PLAIN was not given). The string is static; NULL b gives NULL. */
TLD_API const char *tld_bpm_kernel(const tld_bpm *b);

/* ---- tpool ------------------------------------------------------------------------- */
/* tpool: a pthread pool. Jobs func(pool, data, start, end, thread_id) are queued with
 * tld_thread_pool_add and run in FIFO order by a fixed set of worker threads; optional
 * time limit and a program-wide stop (tld_thread_pool_stop_all). A group
 * (tld_thread_group_*) is a set of jobs of one pool that can be waited for on its own,
 * also from inside a job (fork-join); tld_thread_pool_for splits an index range into
 * jobs and waits for them. */

/* Opaque pool; create with tld_thread_pool_alloc, free with tld_thread_pool_free. */
typedef struct tld_thread_pool tld_thread_pool;

/* A job: a worker of pool p calls func(p, data, start, end, thread_id), thread_id in
 * [0, n_threads). start and end are passed through (e.g. a slice of an index range).
 * While a job waits for a group (tld_thread_group_wait, tld_thread_pool_for), its worker
 * may run other queued jobs, with the same thread_id, before the wait returns. */
typedef void tld_thread_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id);

/* Opaque group of jobs of one pool; create with tld_thread_group_alloc, free with
 * tld_thread_group_free. Free every group before its pool: tld_thread_pool_free with
 * groups still allocated prints an ERROR line and frees the pool anyway, and those groups
 * can then no longer be used or freed. */
typedef struct tld_thread_group tld_thread_group;

/* Stop every pool, running and future, for the rest of the program: workers stop
 * between jobs and drop queued jobs, and tld_thread_pool_add and tld_thread_group_add
 * refuse new ones. The library installs no signal handlers; this only sets an atomic
 * flag, so a program may call it from its own handler (e.g. on SIGINT). */
TLD_API void tld_thread_pool_stop_all(void);

/* Start a pool of n_threads workers (at least 2) in *pool. max_time is a limit in
 * minutes since creation, checked after each job: once passed, the pool stops and
 * queued jobs are dropped. 0 means no limit. Workers have 8 MB stacks, or the system's
 * default when that is larger, so a job has the same stack on macOS as on Linux. */
TLD_API int  tld_thread_pool_alloc(tld_thread_pool **pool, double max_time, int n_threads);

/* Queue a job: a worker calls func_ptr(p, data, start, end, thread_id) (tld_thread_job).
 * The call wakes at most one worker. Thread-safe; may be called from inside a job. Once
 * the pool has stopped (time limit or tld_thread_pool_stop_all) the job is refused:
 * TLD_FAIL without a message, and data is still the caller's to free. */
TLD_API int tld_thread_pool_add(tld_thread_pool *p, tld_thread_job *func_ptr, void *data, int64_t start, int64_t end);

/* Block until the queue is empty and no job is running (after a stop: until every
 * worker has exited). TLD_OK when every job added to the pool has run; TLD_FAIL, without a
 * message, when a stop refused or abandoned jobs (they did not run, so whatever they
 * would have done or freed did not happen). A running pool can take more jobs
 * afterwards. NULL is ignored (TLD_OK). Called from a job of p it would wait for itself,
 * so it prints an ERROR line and returns TLD_FAIL at once; a job waits for the jobs it
 * added with a group (tld_thread_group_wait). */
TLD_API int tld_thread_pool_wait(tld_thread_pool *p);

/* Run every job still queued, then stop and join the workers and free the pool. NULL
 * is ignored. Free every group of p first: with groups still allocated it prints an
 * ERROR line and frees the pool anyway, and those groups can then no longer be used or
 * freed. Called from a job of p it prints an ERROR line and does nothing. */
TLD_API void tld_thread_pool_free(tld_thread_pool *p);

/* Make an empty group of pool p in *group. May be called from any thread, also inside
 * a job. */
TLD_API int tld_thread_group_alloc(tld_thread_group **group, tld_thread_pool *p);

/* Queue a job of group g on its pool's FIFO queue, as tld_thread_pool_add does: a
 * worker calls func_ptr(p, data, start, end, thread_id). The job counts for the group and
 * for the pool, so tld_thread_pool_wait waits for it too. Thread-safe; may be called from
 * any thread, also from a job of g, and tld_thread_group_wait(g) waits for a job added
 * that way. Once the pool has stopped (time limit or tld_thread_pool_stop_all) the job is
 * refused: TLD_FAIL without a message, and data is still the caller's to free. */
TLD_API int tld_thread_group_add(tld_thread_group *g, tld_thread_job *func_ptr, void *data, int64_t start, int64_t end);

/* Block until every job added to g has finished; when it returns, no job of g is running
 * and none will run later. Inside a job (on a worker of g's pool) the waiting worker runs
 * queued jobs of the pool meanwhile, g's own first, with its own thread_id, so a job that
 * adds children to a group and waits for them never deadlocks, at any depth and with any
 * number of threads. Jobs of other groups nest at most 8 deep in the waits of one
 * thread; beyond that the thread runs only jobs of g and sleeps when there are none. On
 * any other thread the call sleeps until g is done and runs no jobs. TLD_OK when every
 * job of g ran; TLD_FAIL, without a message, when a stop dropped or refused jobs of g:
 * queued jobs of g are dropped and the call returns once g's running jobs have finished.
 * g may take more jobs afterwards and be waited for again.
 *
 * The jobs a waiting job runs share its stack and its thread_id, so across a wait a job
 * should hold no lock that another job may take and keep nothing in a buffer indexed by
 * thread_id. Inside a job, wait only for groups whose jobs that job added: two jobs that
 * wait for each other's groups wait forever. Called inside a job of g (also from a job
 * run in the wait of one) the call would wait for itself: it prints an ERROR line and
 * returns TLD_FAIL at once. */
TLD_API int tld_thread_group_wait(tld_thread_group *g);

/* Wait for g's jobs as tld_thread_group_wait does, then free g. NULL is ignored. Called
 * inside a job of g (also from a job run in the wait of one) it prints an ERROR line and
 * frees nothing. */
TLD_API void tld_thread_group_free(tld_thread_group *g);

/* Parallel for: call func_ptr(p, data, s, e, thread_id) on consecutive, disjoint chunks
 * [s, e) that together cover [start, end) exactly, four chunks per worker or fewer when
 * the range is shorter (every chunk holds at least one index), and return when all have
 * run. start >= end returns TLD_OK at once and calls nothing. The chunks are waited for
 * as a group's jobs are (tld_thread_group_wait), so the call may be made from any
 * thread, also inside a job and inside another tld_thread_pool_for (the cautions of
 * tld_thread_group_wait apply inside a job). TLD_FAIL, without a message, when a stop
 * dropped chunks. Squaring the n values of x:
 *
 *   static void square(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
 *   {
 *           double *x = data;
 *           (void) p;
 *           (void) thread_id;
 *           for(int64_t i = start; i < end; i++){
 *                   x[i] = x[i] * x[i];
 *           }
 *   }
 *   int square_all(tld_thread_pool *p, double *x, int64_t n)
 *   {
 *           return tld_thread_pool_for(p, 0, n, square, x);
 *   }
 */
TLD_API int tld_thread_pool_for(tld_thread_pool *p, int64_t start, int64_t end, tld_thread_job *func_ptr, void *data);


#endif /* TLD_H */

/* ==================================================================================== */
/*                                    IMPLEMENTATION                                    */
/* ==================================================================================== */

#ifdef TLD_IMPLEMENTATION
#ifndef TLD__IMPLEMENTED
#define TLD__IMPLEMENTED

#ifdef __cplusplus
#error "tld.h: the implementation is C only; define TLD_IMPLEMENTATION in a .c file"
#endif

/* The headers only the implementation needs. */
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <locale.h>
#include <netdb.h>
#include <poll.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

/* ---- core -------------------------------------------------------------------------- */

#define TLD__TYPE_MARGIN 8
#define TLD__MESSAGE_MARGIN 22

#define TLD__AT __FILE__ " line " TLD__TOSTRING(__LINE__)

static void tld__vlog(uint8_t type,FILE* f_ptr,const char *file, int line,const char *format,  va_list argp);

static int tld__get_time(char* time_ptr, int size);

void tld__vlog( uint8_t type, FILE* f_ptr,const char *file, int line,const char *format,  va_list argp)
{
        int saved_errno = errno;
        char time_string[BUFSIZ];
        int col = (f_ptr == stderr) && tld_term_has_color();
        if(type != TLD__MSG_ERROR && tld_verbosity() < 1){
                errno = saved_errno;
                return;
        }

        if(tld__get_time(time_string,BUFSIZ) != TLD_OK){
                fprintf(stderr,"notime");
        }
        fprintf(f_ptr,"%*s: ",TLD__MESSAGE_MARGIN,time_string);
        switch (type) {
        case TLD__MSG_LOG: {
                fprintf(f_ptr,"%*s: ",TLD__TYPE_MARGIN,"LOG ");
                vfprintf(f_ptr, format, argp);
                fprintf(f_ptr,"\n");
                break;
        }
        case TLD__MSG_WARNING: {
                fprintf(f_ptr,col ? "\033[1;33m%*s\033[0m: " : "%*s: ",TLD__TYPE_MARGIN,"WARNING ");
                vfprintf(f_ptr, format, argp);
                fprintf(f_ptr,"\n");
                break;
        }
        case TLD__MSG_ERROR: {
                fprintf(f_ptr,col ? "\033[1;31m%*s\033[0m: " : "%*s: ",TLD__TYPE_MARGIN,"ERROR ");
                vfprintf(f_ptr, format, argp);
                if(file){
                        fprintf(f_ptr," (%s line %d)\n",file,line);
                }else{
                        fprintf(f_ptr,"\n");
                }
                break;
        }
        default:
                fprintf(f_ptr,"Unrecognized Message type (in tld) - this should never happen");
                break;
        }

        fflush(f_ptr);
        errno = saved_errno;
}

int tld__get_time(char* time_ptr, int size)
{

        struct tm newtime;
        time_t ltime = 0;

        ltime=time(&ltime);
        localtime_r(&ltime, &newtime);

        if(!strftime(time_ptr, size, "[%F %H:%M:%S] ", &newtime)){
                fprintf(stderr,"%*s: ",TLD__TYPE_MARGIN,"ERROR ");
                fprintf(stderr, "Could not get the time");
                fprintf(stderr," (%s)\n",TLD__AT);
                goto ERROR;
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

void tld__message(uint8_t type, const char *format, ...)
{
        va_list argp;
        va_start(argp, format);
        tld__vlog(type,stderr,NULL,0,format, argp);
        va_end(argp);
}

void tld__message_at(uint8_t type, const char *file, int line, const char *format, ...)
{
        va_list argp;
        va_start(argp, format);
        tld__vlog(type,stderr,file,line,format, argp);
        va_end(argp);
}

int tld_verbosity(void)
{
        const char *v = getenv("TLD_VERBOSE");
        if(v && v[0] >= '0' && v[0] <= '9' && v[1] == 0){
                return v[0] - '0';
        }
        return 1;
}

int tld_term_has_color(void)
{
        const char *nc = getenv("NO_COLOR");
        const char *term = getenv("TERM");
        if(nc && *nc){
                return 0;
        }
        if(term && strcmp(term, "dumb") == 0){
                return 0;
        }
        return isatty(fileno(stderr));
}

void tld__section(const char *format, ...)
{
        int saved_errno = errno;
        char title[256];
        va_list argp;
        int len;
        int col = tld_term_has_color();
        if(tld_verbosity() < 1){
                errno = saved_errno;
                return;
        }
        va_start(argp, format);
        len = vsnprintf(title, sizeof title, format, argp);
        va_end(argp);
        if(len < 0){
                errno = saved_errno;
                return;
        }
        if(len >= (int)sizeof title){
                len = (int)sizeof title - 1;
        }
        if(col){
                fprintf(stderr, "\033[1;36m── %s ", title);
                for(int i = len + 4; i < 60; i++){
                        fputs("─", stderr);
                }
                fputs("\033[0m\n", stderr);
        }else{
                fprintf(stderr, "== %s ==\n", title);
        }
        fflush(stderr);
        errno = saved_errno;
}

void tld__kv(const char *key, const char *format, ...)
{
        int saved_errno = errno;
        va_list argp;
        if(tld_verbosity() < 1){
                errno = saved_errno;
                return;
        }
        if(tld_term_has_color()){
                fprintf(stderr, "   \033[2m%-9s\033[0m ", key);
        }else{
                fprintf(stderr, "   %-9s ", key);
        }
        va_start(argp, format);
        vfprintf(stderr, format, argp);
        va_end(argp);
        fputc('\n', stderr);
        fflush(stderr);
        errno = saved_errno;
}

void tld__success(const char *format, ...)
{
        int saved_errno = errno;
        va_list argp;
        if(tld_verbosity() < 1){
                errno = saved_errno;
                return;
        }
        fputs(tld_term_has_color() ? " \033[1;32m✓\033[0m " : " OK ", stderr);
        va_start(argp, format);
        vfprintf(stderr, format, argp);
        va_end(argp);
        fputc('\n', stderr);
        fflush(stderr);
        errno = saved_errno;
}

void tld__debug(const char *format, ...)
{
        int saved_errno = errno;
        va_list argp;
        int col;
        if(tld_verbosity() < 2){
                errno = saved_errno;
                return;
        }
        col = tld_term_has_color();
        fputs(col ? " \033[2m· " : " . ", stderr);
        va_start(argp, format);
        vfprintf(stderr, format, argp);
        va_end(argp);
        fputs(col ? "\033[0m\n" : "\n", stderr);
        fflush(stderr);
        errno = saved_errno;
}

void tld_progress(long done, long total, const char *label)
{
        int saved_errno = errno;
        static int last = -1;
        int pct;
        int fill;
        if(tld_verbosity() < 1 || total <= 0){
                errno = saved_errno;
                return;
        }
        if(done < 0){
                done = 0;
        }
        if(done > total){
                done = total;
        }
        pct = (int)(100.0 * (double)done / (double)total);
        if(!isatty(fileno(stderr))){
                if(done == total){
                        fprintf(stderr, "   %s %ld/%ld done\n", label ? label : "", done, total);
                }
                errno = saved_errno;
                return;
        }
        if(pct == last && done != total){
                errno = saved_errno;
                return;
        }
        last = (done == total) ? -1 : pct;
        fill = pct * 30 / 100;
        fprintf(stderr, "\r   %s [", label ? label : "");
        for(int i = 0; i < 30; i++){
                fputs(i < fill ? "#" : ".", stderr);
        }
        fprintf(stderr, "] %3d%% %ld/%ld\033[K", pct, done, total);
        if(done == total){
                fputc('\n', stderr);
        }
        fflush(stderr);
        errno = saved_errno;
}

#undef TLD__AT
#undef TLD__MESSAGE_MARGIN
#undef TLD__TYPE_MARGIN

/* ---- alloc ------------------------------------------------------------------------- */

#define ALIGN16 16
typedef struct {
        uint32_t aligned : 1;
        uint32_t dim1 : 31;
        uint32_t dim2;
        void* ptr;
} __attribute__((aligned(ALIGN16))) tld__mem_info;
#undef ALIGN16

#define TLD__MEM_SHIFT sizeof(tld__mem_info)

int tld_galloc_dim1(void* ptr,uint32_t* d)
{
        tld__mem_info* h = NULL;
        TLD__ASSERT(ptr != NULL, "No galloc pointer");
        TLD__ASSERT(d != NULL, "No output pointer");
        h = (tld__mem_info*) ( (size_t)ptr - TLD__MEM_SHIFT);
        *d = h->dim1;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_galloc_dim2(void* ptr,uint32_t* d)
{
        tld__mem_info* h = NULL;
        TLD__ASSERT(ptr != NULL, "No galloc pointer");
        TLD__ASSERT(d != NULL, "No output pointer");
        h = (tld__mem_info*) ( (size_t)ptr - TLD__MEM_SHIFT);
        *d = h->dim2;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

void tld__gfree(void* p)
{
        tld__mem_info* h = NULL;
        if(p == NULL){
                return;
        }
        h = (tld__mem_info*) ( (size_t)p - TLD__MEM_SHIFT);
        if(h->ptr){
                TLD__MFREE(h->ptr);
        }
        TLD__MFREE(h);
}

int tld__galloc_too_few(void)
{
        tld_error("Too few parameters passed to tld_galloc.\nExpects at least 2");
        return TLD_FAIL;
}

int tld__galloc_set(void *out, size_t psize, size_t rsize, size_t tsize, int dim1, int dim2)
{
        tld__mem_info* h = NULL;
        void* tmp = NULL;
        void* rows = NULL;

        TLD__ASSERT(out != NULL, "No pointer to set");
        TLD__ASSERT(dim1 >= 1,"DIM1 is too small: %d",dim1);
        TLD__ASSERT(dim2 >= 0,"DIM2 is negative: %d",dim2);
        TLD__ASSERT(tsize > 0 && rsize > 0,"Element size is 0");
        /* The address is stored, and the rows of a matrix are filled, as void *. */
        TLD__ASSERT(psize == sizeof(void *) && (dim2 == 0 || rsize == sizeof(void *)),
               "Pointer size is not %zu", sizeof(void *));
        /* All sizes in size_t; refuse requests whose byte count does not fit. */
        TLD__ASSERT((size_t)dim1 <= (SIZE_MAX - TLD__MEM_SHIFT) / rsize,
               "Allocation of %d x %zu bytes is too large", dim1, rsize);
        if(dim2){
                TLD__ASSERT((size_t)dim1 <= SIZE_MAX / (size_t)dim2 / tsize,
                       "Allocation of %d x %d x %zu bytes is too large", dim1, dim2, tsize);
        }

        TLD__MMALLOC(tmp, (size_t)dim1 * rsize + TLD__MEM_SHIFT);

        h = (tld__mem_info*)(tmp);
        h->aligned = 0u;
        h->dim1  = dim1;
        h->dim2  = dim2;
        h->ptr = NULL;
        rows = (void *)((size_t)tmp + TLD__MEM_SHIFT);
        if(dim2){
                TLD__MMALLOC(h->ptr, (size_t)dim1 * (size_t)dim2 * tsize);
                for(size_t i = 0; i < (size_t)dim1; i++){
                        void* row = (char *)h->ptr + i * (size_t)dim2 * tsize;
                        memcpy((char *)rows + i * rsize, &row, sizeof row);
                }
        }
        memcpy(out, &rows, sizeof rows);
        return TLD_OK;
ERROR:
        TLD__MFREE(tmp);
        return TLD_FAIL;
}

#undef TLD__MEM_SHIFT

/* ---- string ------------------------------------------------------------------------ */

static int tld__strbuf_resize(tld_strbuf *b, int new_size);
static int tld__strbuf_ensure_size(tld_strbuf *b, size_t size);
static ptrdiff_t tld__strbuf_offset(const tld_strbuf *b, const char *p);

int tld_strbuf_alloc(tld_strbuf **buffer, int size)
{
        tld_strbuf* b = NULL;
        TLD__ASSERT(buffer != NULL, "No output pointer");
        TLD__ASSERT(size >= 0, "Negative buffer size: %d", size);
        TLD__MMALLOC(b,sizeof(tld_strbuf));
        if(size == 0){
                size = 1024;
        }
        b->alloc_len = size;
        b->len = 0;
        b->str = NULL;
        TLD__RUN(tld_galloc(&b->str, b->alloc_len));
        b->str[0] = 0;

        *buffer = b;
        return TLD_OK;
ERROR:
        tld_strbuf_free(b);
        return TLD_FAIL;
}

void tld_strbuf_free(tld_strbuf *b)
{
        if(b){
                if(b->str){
                        tld_gfree(b->str);
                }
                TLD__MFREE(b);
        }
}

int tld_strbuf_clear(tld_strbuf *b)
{
        TLD__ASSERT(b != NULL,"No buffer");
        b->len = 0;
        b->str[b->len] = 0;

        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld__strbuf_resize(tld_strbuf *b, int new_size)
{
        uint8_t* tmp = NULL;
        if (new_size > b->alloc_len){
                TLD__RUN(tld_galloc(&tmp , new_size));
                memcpy(tmp,b->str,b->len);
                tmp[b->len] = 0;

                tld_gfree(b->str);
                b->str = tmp;
                b->alloc_len = new_size;
        }
        return TLD_OK;
ERROR:
        if(tmp){
                tld_gfree(tmp);
        }
        return TLD_FAIL;
}

/* Make room for size more bytes and the NUL. Sizes are size_t so nothing wraps; a
   buffer cannot grow past INT32_MAX bytes (len and alloc_len are int32_t). */
int tld__strbuf_ensure_size(tld_strbuf *b, size_t size)
{
        TLD__ASSERT(b->len >= 0 && size <= (size_t)INT32_MAX - (size_t)b->len - 1,
               "String buffer would exceed %d bytes", INT32_MAX);
        size_t need = (size_t)b->len + size + 1;
        if(need > (size_t)b->alloc_len){
                size_t grow = (size_t)b->alloc_len * 2;
                if(grow < need){
                        grow = need;
                }
                if(grow > (size_t)INT32_MAX){
                        grow = (size_t)INT32_MAX;
                }
                TLD__RUN(tld__strbuf_resize(b, (int)grow));
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* The offset of p in b's bytes, or -1 when p points elsewhere. Text passed to an
   append can come from the buffer itself (TLD_STR(b)), and growing the buffer moves
   it, so callers re-derive the pointer from the offset after growing. */
ptrdiff_t tld__strbuf_offset(const tld_strbuf *b, const char *p)
{
        uintptr_t start = (uintptr_t) b->str;
        uintptr_t q = (uintptr_t) p;
        if(q >= start && q < start + (uintptr_t) b->alloc_len){
                return (ptrdiff_t) (q - start);
        }
        return -1;
}

int tld_strbuf_copy(tld_strbuf *t, tld_strbuf *s)
{
        TLD__ASSERT(t != NULL, "No buffer");
        TLD__ASSERT(s != NULL, "No buffer");
        if(t == s){
                return TLD_OK;
        }
        /* room for s->len bytes in total; t is unchanged if this fails */
        TLD__RUN(tld__strbuf_ensure_size(t, s->len > t->len ? (size_t)(s->len - t->len) : 0));

        memcpy(t->str, s->str, s->len);
        t->len = s->len;
        t->str[t->len] = 0;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_strbuf_append(tld_strbuf *b, const char *content)
{
        TLD__ASSERT(content != NULL, "No text");
        return tld_strbuf_append_n(b, content, strlen(content));
ERROR:
        return TLD_FAIL;
}

int tld_strbuf_append_n(tld_strbuf *b, const char *s, size_t n)
{
        ptrdiff_t off = 0;
        TLD__ASSERT(b != NULL, "No buffer");
        TLD__ASSERT(s != NULL || n == 0, "No text");
        off = tld__strbuf_offset(b, s);

        TLD__RUN(tld__strbuf_ensure_size(b, n));
        if(off >= 0){
                s = TLD_STR(b) + off;
        }
        if(n){
                memmove(b->str + b->len, s, n);
        }
        b->len += (int32_t)n;
        b->str[b->len] = 0;

        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_strbuf_append_char(tld_strbuf *b, char c)
{
        TLD__ASSERT(b != NULL, "No buffer");
        TLD__RUN(tld__strbuf_ensure_size(b, 1));
        b->str[b->len] = c;
        b->len++;
        b->str[b->len] = 0;

        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_strbuf_prepend(tld_strbuf *b, const char *content)
{
        size_t size = 0;
        ptrdiff_t off = 0;
        TLD__ASSERT(b != NULL, "No buffer");
        TLD__ASSERT(content != NULL, "No text");
        size = strlen(content);
        off = tld__strbuf_offset(b, content);

        TLD__RUN(tld__strbuf_ensure_size(b, size));
        memmove(b->str + size, b->str, b->len);
        if(off >= 0){
                /* the text came from b and has just moved size bytes right */
                content = TLD_STR(b) + off + size;
        }
        memmove(b->str, content, size);
        b->len += (int32_t)size;
        b->str[b->len] = 0;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* ---- path -------------------------------------------------------------------------- */

/* The output buffer of a path function: the caller's *out, cleared, or a new one
   (*allocated set, so the error path frees only what the call made). */
static int tld__path_out(tld_strbuf **out, tld_strbuf **b, int *allocated)
{
        *allocated = 0;
        if(*out){
                *b = *out;
                TLD__RUN(tld_strbuf_clear(*b));
        }else{
                TLD__RUN(tld_strbuf_alloc(b, 128));
                *allocated = 1;
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_path_exists(const char *path)
{
        struct stat st;
        TLD__ASSERT(path != NULL, "No path");
        return stat(path, &st) == 0;
ERROR:
        return 0;
}

int tld_path_is_dir(const char *path)
{
        struct stat st;
        TLD__ASSERT(path != NULL, "No path");
        return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
ERROR:
        return 0;
}

int tld_path_mkdir(const char *dir)
{
        struct stat st;
        TLD__ASSERT(dir != NULL, "No directory name");
        if(mkdir(dir, 0700) == 0){
                tld_log("Creating output directory");
                return TLD_OK;
        }
        if(errno == EEXIST){
                if(stat(dir, &st) == 0 && S_ISDIR(st.st_mode)){
                        return TLD_OK;
                }
                TLD__ERROR_MSG("Could not create directory %s: a file of that name exists", dir);
        }
        TLD__ERROR_MSG("Could not create directory %s: %s", dir, strerror(errno));
ERROR:
        return TLD_FAIL;
}

int tld_path_full(tld_strbuf **full, const char *path)
{
        char *full_path = NULL;
        tld_strbuf *f = NULL;
        int allocated = 0;
        TLD__ASSERT(full != NULL, "No output buffer pointer");
        TLD__ASSERT(path != NULL, "No path");
        full_path = realpath(path, NULL);
        if(!full_path){
                TLD__ERROR_MSG("Could not get the full path of %s: %s", path, strerror(errno));
        }
        TLD__RUN(tld__path_out(full, &f, &allocated));
        TLD__RUN(tld_strbuf_append(f, full_path));
        free(full_path);
        *full = f;
        return TLD_OK;
ERROR:
        free(full_path);
        if(allocated){
                tld_strbuf_free(f);
        }
        return TLD_FAIL;
}

int tld_cmdline_capture(tld_strbuf **cmdline, const int argc, char *const argv[])
{
        tld_strbuf *cmd = NULL;
        int allocated = 0;
        TLD__ASSERT(cmdline != NULL, "No output buffer pointer");
        TLD__ASSERT(argc >= 0, "Negative argc: %d", argc);
        TLD__ASSERT(argc == 0 || argv != NULL, "No argv");
        TLD__RUN(tld__path_out(cmdline, &cmd, &allocated));
        for(int i = 0; i < argc; i++){
                TLD__ASSERT(argv[i] != NULL, "argv[%d] is NULL", i);
                TLD__RUN(tld_strbuf_append(cmd, argv[i]));
                TLD__RUN(tld_strbuf_append_char(cmd, ' '));
        }
        *cmdline = cmd;
        return TLD_OK;
ERROR:
        if(allocated){
                tld_strbuf_free(cmd);
        }
        return TLD_FAIL;
}

int tld_path_filename(const char *path, tld_strbuf **out)
{
        tld_strbuf *b = NULL;
        const char *slash = NULL;
        int allocated = 0;
        TLD__ASSERT(path != NULL, "No path");
        TLD__ASSERT(out != NULL, "No output buffer pointer");
        slash = strrchr(path, '/');
        slash = slash ? slash + 1 : path;
        if(*slash == 0){
                TLD__ERROR_MSG("No filename found in: %s", path);
        }
        TLD__RUN(tld__path_out(out, &b, &allocated));
        TLD__RUN(tld_strbuf_append(b, slash));
        *out = b;
        return TLD_OK;
ERROR:
        if(allocated){
                tld_strbuf_free(b);
        }
        return TLD_FAIL;
}

int tld_path_dirname(const char *path, tld_strbuf **out)
{
        tld_strbuf *b = NULL;
        const char *slash = NULL;
        size_t len = 0;
        int allocated = 0;
        TLD__ASSERT(path != NULL, "No path");
        TLD__ASSERT(out != NULL, "No output buffer pointer");
        slash = strrchr(path, '/');
        if(slash == NULL){
                TLD__ERROR_MSG("No dirname found in: %s", path);
        }
        /* the only slash is the leading one: the directory is the root */
        len = slash == path ? 1 : (size_t) (slash - path);
        TLD__RUN(tld__path_out(out, &b, &allocated));
        TLD__RUN(tld_strbuf_append_n(b, path, len));
        *out = b;
        return TLD_OK;
ERROR:
        if(allocated){
                tld_strbuf_free(b);
        }
        return TLD_FAIL;
}

int tld_path_read(const char *path, tld_strbuf **out)
{
        FILE *f = NULL;
        tld_strbuf *b = NULL;
        char buf[1 << 16];
        size_t got = 0;
        int allocated = 0;
        TLD__ASSERT(path != NULL, "No path");
        TLD__ASSERT(out != NULL, "No output buffer pointer");
        f = fopen(path, "rb");
        if(f == NULL){
                TLD__ERROR_MSG("Cannot open %s: %s", path, strerror(errno));
        }
        TLD__RUN(tld__path_out(out, &b, &allocated));
        while((got = fread(buf, 1, sizeof buf, f)) > 0){
                if(tld_strbuf_append_n(b, buf, got) != TLD_OK){
                        TLD__ERROR_MSG("Cannot read %s: too large or out of memory", path);
                }
        }
        if(ferror(f)){
                TLD__ERROR_MSG("Cannot read %s: %s", path, strerror(errno));
        }
        fclose(f);
        *out = b;
        return TLD_OK;
ERROR:
        if(f){
                fclose(f);
        }
        if(allocated){
                tld_strbuf_free(b);
        }
        return TLD_FAIL;
}

/* ---- timing ------------------------------------------------------------------------ */

void tld__timer(int end)
{
        static double time_start;
        struct timespec now = {0};
        double t = 0.0;

        if(timespec_get(&now, TIME_UTC) != TIME_UTC){
                now.tv_sec = time(NULL);
        }
        t = (double) now.tv_sec + (double) now.tv_nsec / 1e9;
        if(end){
                tld_log("exec time: %1.2fs", t - time_start);
                return;
        }
        time_start = t;
}

/* ---- bitfield ---------------------------------------------------------------------- */

#define BITS_W 64
#define BIT_SHIFT 6
#define BIT_MASK 0x3F

static inline int tld__bitfield_popcount(uint64_t x);
/* Here is a piece of code to calculate the hamming distance
        between two bitfields using the popcount instruction
        available on most modern CPUs
 */

int tld_bitfield_alloc(tld_bitfield **bit_f, int32_t size)
{
        tld_bitfield* b = NULL;
        TLD__ASSERT(bit_f != NULL, "No output pointer");
        TLD__MMALLOC(b, sizeof(tld_bitfield));
        b->alloc_len = 1 + size / BITS_W;
        TLD__RUN(tld_galloc(&b->m, b->alloc_len));
        b->len = size;

        TLD__RUN(tld_bitfield_reset(b));
        *bit_f = b;
        return TLD_OK;
ERROR:
        tld_bitfield_free(b);
        return TLD_FAIL;
}

void tld_bitfield_free(tld_bitfield *b)
{
        if(b){
                if(b->m){
                        tld_gfree(b->m);
                }
                free(b);
        }
}

int tld_bitfield_reset(tld_bitfield *b)
{
        TLD__ASSERT(b != NULL, "No bitfield");
        memset(b->m, 0, b->alloc_len * sizeof(uint64_t));
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_bitfield_set(tld_bitfield *b, int32_t index)
{
        TLD__ASSERT(b != NULL, "No bitfield");
        if(index < 0 || index >= b->len){
                return TLD_FAIL;
        }
        b->m[index >> BIT_SHIFT] |= (1ULL << (index & BIT_MASK));
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_bitfield_get(tld_bitfield *b, int32_t index, uint8_t* bit)
{
        TLD__ASSERT(b != NULL, "No bitfield");
        TLD__ASSERT(bit != NULL, "No output pointer");
        if(index < 0 || index >= b->len){
                return TLD_FAIL;
        }
        *bit = (b->m[index >> BIT_SHIFT] & (1ULL << (index & BIT_MASK))) != 0;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_bitfield_clear(tld_bitfield *b, int32_t index)
{
        TLD__ASSERT(b != NULL, "No bitfield");
        if(index < 0 || index >= b->len){
                return TLD_FAIL;
        }
        b->m[index >> BIT_SHIFT] &= ~(1ULL << (index & BIT_MASK));
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_bitfield_copy(tld_bitfield *dst, tld_bitfield *src)
{
        TLD__ASSERT(dst != NULL, "No bitfield");
        TLD__ASSERT(src != NULL, "No bitfield");
        if(dst->len != src->len){
                TLD__ERROR_MSG("bitfields have different lengths");
        }
        memcpy(dst->m, src->m, src->alloc_len * sizeof(uint64_t));
        dst->len = src->len;
        dst->alloc_len = src->alloc_len;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_bitfield_or(tld_bitfield *b1, tld_bitfield *b2,tld_bitfield* ret)
{
        TLD__ASSERT(b1 != NULL, "No bitfield");
        TLD__ASSERT(b2 != NULL, "No bitfield");
        TLD__ASSERT(ret != NULL, "No bitfield");
        if(b1->len != b2->len){
                TLD__ERROR_MSG("bitfields have different lengths");
        }
        if(ret->len != b1->len){
                TLD__ERROR_MSG("bitfields have different lengths");
        }

        int32_t len = b1->alloc_len;

        for(int i = 0; i <  len; i++){
                ret->m[i] = b1->m[i] | b2->m[i];
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* here is an alternative implementation of popcountll using branchless code*/
int tld__bitfield_popcount(uint64_t x)
{
        x = x - ((x >> 1) & 0x5555555555555555ULL);
        x = (x & 0x3333333333333333ULL) + ((x >> 2) & 0x3333333333333333ULL);
        x = (x + (x >> 4)) & 0x0F0F0F0F0F0F0F0FULL;
        x = x + (x >> 8);
        x = x + (x >> 16);
        x = x + (x >> 32);
        return x & 0x7F;
}

int tld_bitfield_hamming(tld_bitfield *b1, tld_bitfield *b2,tld_bitfield* mask, int32_t* dist)
{
        /* making sure the bitfields have the same length */
        TLD__ASSERT(b1 != NULL, "No bitfield");
        TLD__ASSERT(b2 != NULL, "No bitfield");
        TLD__ASSERT(dist != NULL, "No output pointer");
        if(b1->len != b2->len || b2->alloc_len < b1->alloc_len){
                TLD__ERROR_MSG("bitfields have different lengths");
        }
        int32_t len = b1->alloc_len;
        int32_t count = 0;
        if(mask == NULL){
                for(int i = 0; i <  len; i++){
                        count += tld__bitfield_popcount(b1->m[i] ^ b2->m[i]);
                }
        }else{
                if(mask->len != b1->len || mask->alloc_len < len){
                        TLD__ERROR_MSG("mask and bitfields have different lengths");
                }
                for(int i = 0; i <  len; i++){
                        count += tld__bitfield_popcount((b1->m[i] ^ b2->m[i]) & mask->m[i]);
                }
        }
        *dist = count;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

#undef BIT_MASK
#undef BIT_SHIFT
#undef BITS_W

/* ---- hash -------------------------------------------------------------------------- */

#define LOAD_FACTOR_THRESHOLD 0.75


typedef struct tld_hash_entry {
        tld_strbuf* key;
        tld_strbuf* value;
        struct tld_hash_entry* next; /* For handling collisions using chaining */
} tld_hash_entry;

typedef struct tld_hash {
        tld_hash_entry** table; /* Array of pointers to entries */
        tld_hash_entry* cur_entry;
        int cur_index;
        int table_size; /* Size of the hash table */
        int n; /* Number of entries */
        int n_rep;
        int status;
} tld_hash;


static  int tld__hash_entry_alloc(tld_hash_entry **entry);
static void tld__hash_entry_free(tld_hash_entry *n);

static unsigned int tld__hash_fnv1a(const char *str, int table_size);
static int tld__hash_resize(tld_hash *h);

/* The smallest table size in the prime list that is larger than size; 0 if none is. */
static int tld__hash_next_size(int size)
{
        static const int prime_sizes[] = {
                53, 97, 193, 389, 769, 1543, 3079, 6151,
                12289, 24593, 49157, 98317, 196613, 393241,
                786433, 1572869, 3145739, 6291469, 12582917,
                25165843, 50331653, 100663319, 201326611,
                402653189, 805306457, 1610612741
        };
        for (size_t i = 0; i < sizeof(prime_sizes) / sizeof(prime_sizes[0]); i++) {
                if (prime_sizes[i] > size) {
                        return prime_sizes[i];
                }
        }
        return 0;
}

int tld_hash_alloc(tld_hash **hash, int size)
{
        tld_hash* h = NULL;
        int new_size = 0;
        TLD__ASSERT(hash != NULL, "No output pointer");
        TLD__MMALLOC(h, sizeof(tld_hash));

        new_size = tld__hash_next_size(size);
        TLD__ASSERT(new_size > 0, "Requested hash size %d is too large", size);

        /* table_size stays 0 until the table exists, so tld_hash_free on the
           error path never walks a missing table */
        h->table_size = 0;
        h->table = NULL;

        h->n = 0;

        h->cur_index = 0;
        h->cur_entry = NULL;

        TLD__MMALLOC(h->table, sizeof(tld_hash_entry*) * new_size);
        h->table_size = new_size;
        for (int i = 0; i < h->table_size; i++) {
                h->table[i] = NULL;
        }
        *hash = h;
        return TLD_OK;
ERROR:
        if(h){
                tld_hash_free(h);
        }
        return TLD_FAIL;
}

void tld__hash_entry_free(tld_hash_entry *n)
{
        if(n){
                tld_strbuf_free(n->key);
                tld_strbuf_free(n->value);
                TLD__MFREE(n);
        }
}

void tld_hash_free(tld_hash *h)
{
        if(h){
                for(int i = 0; i < h->table_size; i++){
                        tld_hash_entry* entry = h->table[i];
                        while(entry){
                                tld_hash_entry* next = entry->next;
                                tld__hash_entry_free(entry);
                                entry = next;
                        }
                }

                TLD__MFREE(h->table);
                TLD__MFREE(h);
        }
}

static unsigned int tld__hash_fnv1a(const char *str, int table_size)
{
        unsigned int hash = 2166136261u;
        int c;
        while ((c = *str++)) {
                hash ^= c;
                hash *= 16777619;
        }
        return hash % table_size;
}

int tld__hash_entry_alloc(tld_hash_entry **entry)
{
        tld_hash_entry* e = NULL;
        TLD__MMALLOC(e, sizeof(tld_hash_entry));
        e->key = NULL;
        e->value = NULL;
        TLD__RUN(tld_strbuf_alloc(&e->key, 64));
        TLD__RUN(tld_strbuf_alloc(&e->value, 64));
        e->next = NULL;
        *entry = e;
        return TLD_OK;
ERROR:
        tld__hash_entry_free(e);
        return TLD_FAIL;
}

int tld__hash_resize(tld_hash *h)
{
        tld_hash_entry **new_table = NULL;

        int new_size = tld__hash_next_size(h->table_size);
        if (new_size == 0) {
                /* past the prime list: double the size, if that still fits in an int */
                TLD__ASSERT(h->table_size <= (INT_MAX - 1) / 2, "Hash table is too large to grow");
                new_size = h->table_size * 2 + 1;
        }

        TLD__MMALLOC(new_table, sizeof(tld_hash_entry*) * new_size);
        if (!new_table) return TLD_FAIL;

        /* Initialize new table */
        for (int i = 0; i < new_size; i++) {
                new_table[i] = NULL;
        }

        /* Rehash all existing entries */
        for (int i = 0; i < h->table_size; i++) {
                tld_hash_entry *entry = h->table[i];
                while (entry) {
                        tld_hash_entry *next = entry->next;
                        unsigned int new_index = tld__hash_fnv1a(TLD_STR(entry->key), new_size);
                        entry->next = new_table[new_index];
                        new_table[new_index] = entry;
                        entry = next;
                }
        }

        /* Replace old table with new table */
        TLD__MFREE(h->table);
        h->table = new_table;
        h->table_size = new_size;
        h->n_rep++;
        return TLD_OK;
ERROR:
        return TLD_FAIL;

}

/* Replace the stored value v with val. val may point into v itself (a value from
   tld_hash_get passed back in): then it is moved to the front instead of being cleared
   away before it is copied. */
static int tld__hash_set_value(tld_strbuf *v, const char *val)
{
        uintptr_t start = (uintptr_t) v->str;
        uintptr_t p = (uintptr_t) val;
        if(p >= start && p <= start + (uintptr_t) v->len){
                size_t n = strlen(val);
                memmove(v->str, val, n + 1);
                v->len = (int32_t) n;
                return TLD_OK;
        }
        TLD__RUN(tld_strbuf_clear(v));
        TLD__RUN(tld_strbuf_append(v, val));
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_hash_add(tld_hash **hash, const char *key, const char *val)
{
        tld_hash* h = NULL;
        tld_hash_entry* new_entry = NULL;
        int allocated = 0;
        TLD__ASSERT(hash != NULL, "No Map pointer");
        TLD__ASSERT(key != NULL, "No key");
        TLD__ASSERT(val != NULL, "No value");
        if(*hash){
                h = *hash;
        }else{
                TLD__RUN(tld_hash_alloc(&h, 1024));
                allocated = 1;
        }

        TLD__ASSERT(h != NULL, "No Map");

        double load_factor = (double)h->n / (double)h->table_size;

        if (load_factor > LOAD_FACTOR_THRESHOLD) {
                TLD__RUN(tld__hash_resize(h));
        }

        unsigned int index = tld__hash_fnv1a(key, h->table_size);

        /* Check if key already exists */
        tld_hash_entry* current = h->table[index];
        while (current) {
                if (strcmp(TLD_STR(current->key), key) == 0) {
                        TLD__RUN(tld__hash_set_value(current->value, val));
                        return TLD_OK;
                }
                current = current->next;
        }

        /* Key does not exist, create a new entry */
        TLD__RUN(tld__hash_entry_alloc(&new_entry));

        TLD__RUN(tld_strbuf_append(new_entry->key, key));
        TLD__RUN(tld_strbuf_append(new_entry->value, val));
        new_entry->next = h->table[index];
        h->table[index] = new_entry;
        h->n++;

        *hash = h;
        return TLD_OK;
ERROR:
        tld__hash_entry_free(new_entry);
        /* a table allocated by this call is not handed back on failure */
        if(allocated){
                tld_hash_free(h);
        }
        return TLD_FAIL;
}

int tld_hash_get(tld_hash *h, const char *key, const char **val)
{
        TLD__ASSERT(h != NULL, "No hash");
        TLD__ASSERT(key != NULL, "No key");
        TLD__ASSERT(val != NULL, "No output pointer");

        unsigned int index = tld__hash_fnv1a(key, h->table_size);
        tld_hash_entry* entry = h->table[index];

        while (entry) {
                if (strcmp(TLD_STR(entry->key), key) == 0) {
                        *val = TLD_STR(entry->value);
                        return TLD_OK;
                }
                entry = entry->next;
        }

        *val = NULL;
        return TLD_FAIL;
ERROR:
        return TLD_FAIL;
}

int tld_hash_del(tld_hash *h, const char *key)
{
        TLD__ASSERT(h != NULL, "No hash");
        TLD__ASSERT(key != NULL, "No key");

        unsigned int index = tld__hash_fnv1a(key, h->table_size);
        tld_hash_entry* entry = h->table[index];
        tld_hash_entry* prev = NULL;

        while(entry){
                if(strcmp(TLD_STR(entry->key), key) == 0){
                        if(prev){
                                prev->next = entry->next;
                        }else{
                                h->table[index] = entry->next;
                        }
                        tld__hash_entry_free(entry);
                        h->n--;
                        return TLD_OK;
                }
                prev = entry;
                entry = entry->next;
        }

        return TLD_FAIL;
ERROR:
        return TLD_FAIL;
}

int tld_hash_rename(tld_hash *h, const char *key, const char *new_key) {
        tld_strbuf* tmp = NULL;
        TLD__ASSERT(h != NULL, "No hash");
        TLD__ASSERT(key != NULL, "No key");
        TLD__ASSERT(new_key != NULL, "No new key");

        unsigned int index = tld__hash_fnv1a(key, h->table_size);
        tld_hash_entry* entry = h->table[index];

        while (entry) {
                if (strcmp(TLD_STR(entry->key), key) == 0) {
                        if(strcmp(key, new_key) == 0){
                                return TLD_OK;
                        }
                        TLD__RUN(tld_strbuf_alloc(&tmp, 64));
                        TLD__RUN(tld_strbuf_copy(tmp, entry->value));
                        /* Add the new key first so a failure leaves the old
                           entry in place, then remove the old key. */
                        TLD__RUN(tld_hash_add(&h, new_key, TLD_STR(tmp)));
                        TLD__RUN(tld_hash_del(h, key));
                        tld_strbuf_free(tmp);
                        return TLD_OK;
                }
                entry = entry->next;
        }

        return TLD_FAIL;
ERROR:
        tld_strbuf_free(tmp);
        return TLD_FAIL;
}

int tld_hash_iter_init(tld_hash *h)
{
        TLD__ASSERT(h != NULL, "No Map");
        h->cur_index = 0;
        h->cur_entry = NULL;
        while(h->cur_index < h->table_size && h->table[h->cur_index] == NULL){
                h->cur_index++;
        }

        /* Set current_entry to the first non-null entry if found. */
        if(h->cur_index < h->table_size){
                h->cur_entry = h->table[h->cur_index];
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_hash_iter_next(tld_hash* h, const char **key, const char **value)
{
        TLD__ASSERT(h != NULL, "Iterator is NULL");
        TLD__ASSERT(key != NULL, "Key pointer is NULL");
        TLD__ASSERT(value != NULL, "Value pointer is NULL");

        /* If there is no current entry, return 0 (no more entries). */
        if (h->cur_entry == NULL) {
                return TLD_FAIL;
        }

        *key = TLD_STR(h->cur_entry->key);
        *value = TLD_STR(h->cur_entry->value);

        /* Move to the next entry in the current linked list. */
        h->cur_entry = h->cur_entry->next;

        /* If the current entry is NULL, move to the next index in the table. */
        while(h->cur_entry == NULL && h->cur_index + 1 < h->table_size){
                h->cur_index++;
                h->cur_entry = h->table[h->cur_index];
        }

        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

#undef LOAD_FACTOR_THRESHOLD

/* ---- json -------------------------------------------------------------------------- */

/* json: allocate, deep-copy and free */

int tld_json_obj_alloc(tld_json_obj **node)
{
        tld_json_obj *n = NULL;
        const int want = 4;
        TLD__ASSERT(node != NULL, "No output pointer");
        TLD__MMALLOC(n, sizeof(tld_json_obj));
        n->key = NULL;
        n->v = NULL;
        n->n_alloc = 0;         /* counts slots that really exist, so n can always be freed */
        n->n = 0;
        n->top_level_arr = 0;

        TLD__MMALLOC(n->key, sizeof(tld_strbuf*) * want);
        TLD__MMALLOC(n->v, sizeof(tld_json_val*) * want);

        while(n->n_alloc < want){
                int i = n->n_alloc;
                n->key[i] = NULL;
                n->v[i] = NULL;
                TLD__RUN(tld_strbuf_alloc(&n->key[i], 16));
                if(tld_json_val_alloc(&n->v[i]) != TLD_OK){
                        tld_strbuf_free(n->key[i]);
                        TLD__ERROR_MSG("Could not allocate a JSON object");
                }
                n->n_alloc++;
        }
        *node = n;
        return TLD_OK;
ERROR:
        if(n){
                tld_json_obj_free(n);
        }
        return TLD_FAIL;
}

void tld_json_obj_free(tld_json_obj *n)
{
        if(n){
                for(int i = 0 ;i < n->n_alloc;i++){
                        tld_json_val_free(n->v[i]);
                        tld_strbuf_free(n->key[i]);
                }

                TLD__MFREE(n->key);
                TLD__MFREE(n->v);
                TLD__MFREE(n);
        }
}

int tld_json_obj_copy(tld_json_obj **target, tld_json_obj *s)
{
        tld_json_obj* t = NULL;
        TLD__ASSERT(s != NULL, "No source object");
        TLD__ASSERT(target != NULL, "No output pointer");
        TLD__RUN(tld_json_obj_alloc(&t));
        for(int i = 0; i < s->n;i++){
                TLD__RUN(tld_strbuf_append(t->key[i], TLD_STR(s->key[i])));
                TLD__RUN(tld_json_val_copy(t->v[i], s->v[i]));
                t->n++;
                TLD__RUN(tld__json_obj_chk_space(t));
        }
        t->top_level_arr = s->top_level_arr;

        *target = t;
        return TLD_OK;
ERROR:
        if(t){
                tld_json_obj_free(t);
        }
        return TLD_FAIL;
}

int tld__json_obj_chk_space(tld_json_obj *n)
{
        if(n->n == n->n_alloc){
                TLD__RUN(tld__json_obj_realloc(n));
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld__json_obj_realloc(tld_json_obj *n)
{
        /* Grow the arrays first; n_alloc only counts slots that really exist, so a
         * failure part-way leaves the object consistent (and freeable). */
        int target = n->n_alloc + n->n_alloc / 2 + 1;

        TLD__MREALLOC(n->key, sizeof(tld_strbuf*) * target);
        TLD__MREALLOC(n->v, sizeof(tld_json_val*) * target);

        while(n->n_alloc < target){
                int i = n->n_alloc;
                n->key[i] = NULL;
                n->v[i] = NULL;
                if(tld_strbuf_alloc(&n->key[i], 16) != TLD_OK){
                        TLD__ERROR_MSG("Could not grow JSON object");
                }
                if(tld_json_val_alloc(&n->v[i]) != TLD_OK){
                        tld_strbuf_free(n->key[i]);
                        n->key[i] = NULL;
                        TLD__ERROR_MSG("Could not grow JSON object");
                }
                n->v[i]->type = TLD_JSON_NULL;
                n->n_alloc++;
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_json_arr_alloc(tld_json_arr **arr)
{
        tld_json_arr* n = NULL;
        const int want = 16;
        TLD__ASSERT(arr != NULL, "No output pointer");
        TLD__MMALLOC(n, sizeof(tld_json_arr));
        n->n_alloc = 0;         /* counts slots that really exist, so n can always be freed */
        n->n = 0;
        n->read_head = 0;
        n->v = NULL;
        TLD__MMALLOC(n->v,sizeof(tld_json_val*) * want);
        while(n->n_alloc < want){
                n->v[n->n_alloc] = NULL;
                TLD__RUN(tld_json_val_alloc(&n->v[n->n_alloc]));
                n->n_alloc++;
        }
        *arr = n;
        return TLD_OK;
ERROR:
        if(n){
                tld_json_arr_free(n);
        }
        return TLD_FAIL;
}

void tld_json_arr_free(tld_json_arr *n)
{
        if(n){
                if(n->v){
                        for(int i = 0; i < n->n_alloc;i++){
                                tld_json_val_free(n->v[i]);
                        }
                        TLD__MFREE(n->v);
                }
                TLD__MFREE(n);
        }
}

/* <> arr copy must be implemented here  */
int tld_json_arr_copy(tld_json_arr **t, tld_json_arr *s)
{
        tld_json_arr* n = NULL;
        TLD__ASSERT(s != NULL, "No source array");
        TLD__ASSERT(t != NULL, "No output pointer");
        TLD__RUN(tld_json_arr_alloc(&n));
        for(int i = 0; i < s->n;i++){
                TLD__RUN(tld_json_val_copy(n->v[n->n] , s->v[i]));
                n->n++;
                TLD__RUN(tld__json_arr_chk_space(n));
        }
        *t = n;
        return TLD_OK;
ERROR:
        tld_json_arr_free(n);
        return TLD_FAIL;
}

int tld__json_arr_chk_space(tld_json_arr *n)
{
        if(n->n == n->n_alloc){
                TLD__RUN(tld__json_arr_realloc(n));
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld__json_arr_realloc(tld_json_arr *n)
{
        /* As for objects: n_alloc only counts slots that exist. */
        int target = n->n_alloc + n->n_alloc / 2 + 1;

        TLD__MREALLOC(n->v, sizeof(tld_json_val*) * target);
        while(n->n_alloc < target){
                int i = n->n_alloc;
                n->v[i] = NULL;
                TLD__RUN(tld_json_val_alloc(&n->v[i]));
                n->n_alloc++;
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_json_val_alloc(tld_json_val **node)
{
        tld_json_val* n = NULL;
        TLD__ASSERT(node != NULL, "No output pointer");
        TLD__MMALLOC(n, sizeof(tld_json_val));
        n->type = TLD_JSON_NULL;
        *node = n;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* Release whatever v owns and mark it empty. */
static void tld__json_val_clear(tld_json_val *v)
{
        switch (v->type) {
        case TLD_JSON_STR:
                tld_strbuf_free(v->value.str);
                break;
        case TLD_JSON_ARR:
                tld_json_arr_free(v->value.arr);
                break;
        case TLD_JSON_OBJ:
                tld_json_obj_free(v->value.obj);
                break;
        default:
                break;
        }
        v->type = TLD_JSON_NULL;
}

void tld_json_val_free(tld_json_val* n)
{
        if(n){
                tld__json_val_clear(n);
                TLD__MFREE(n);
        }
}

/* Deep copy s into t. Whatever t held before is released, so t may hold a
   value of another type. The copy is built first, so s may live inside t. */
int tld_json_val_copy(tld_json_val *t, tld_json_val *s)
{
        tld_json_val tmp;
        TLD__ASSERT(t != NULL,"No target");
        TLD__ASSERT(s != NULL,"No source");

        if(t == s){
                return TLD_OK;
        }
        tmp.type = s->type;
        switch(s->type){
        case TLD_JSON_OBJ:
                tmp.value.obj = NULL;
                if(s->value.obj){
                        TLD__RUN(tld_json_obj_copy(&tmp.value.obj, s->value.obj));
                }
                break;
        case TLD_JSON_ARR:
                tmp.value.arr = NULL;
                if(s->value.arr){
                        TLD__RUN(tld_json_arr_copy(&tmp.value.arr, s->value.arr));
                }
                break;
        case TLD_JSON_STR:
                tmp.value.str = NULL;
                if(s->value.str){
                        TLD__RUN(tld_strbuf_alloc(&tmp.value.str, s->value.str->len + 1));
                        TLD__RUN(tld_strbuf_copy(tmp.value.str, s->value.str));
                }
                break;
        case TLD_JSON_DBL:
                tmp.value.d_num = s->value.d_num;
                break;
        case TLD_JSON_INT:
                tmp.value.i_num = s->value.i_num;
                break;
        case TLD_JSON_BOOL_TRUE:
        case TLD_JSON_BOOL_FALSE:
                tmp.value.b_num = s->value.b_num;
                break;
        case TLD_JSON_NULL:
                break;
        }
        tld__json_val_clear(t);
        *t = tmp;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* json: parse, build, read, search, update and write */

/* The JSON type the len characters at s would get from TLD_JAUTO, into *type: TLD_JSON_INT or
 * TLD_JSON_DBL when the whole text is a number ([+-]digits[.digits][e[+-]digits]),
 * TLD_JSON_BOOL_TRUE / _FALSE for true, True, TRUE / false, False, FALSE, otherwise
 * TLD_JSON_STR (also for empty text). Always TLD_OK. */
static int tld__json_detect_type(char*s, int len, tld_json_type* type);


/* Maximum nesting depth of objects / arrays accepted by the parser. */
#define TLD__JSON_MAX_DEPTH 512

/* Key under which tld_json_parse stores a top-level array. */
#define TLD__JSON_TOP_LEVEL_ARR "Top Level Arr"

typedef struct tld__json_parser {
        const uint8_t* s;
        int len;
        int pos;
        int depth;
        /* scratch buffer for decoded strings */
        char* buf;
        int b_len;
        int b_alloc;
        const char* err;
} tld__json_parser;

static int tld__json_dump_val(tld_json_val *val, tld_strbuf *b);
static int tld__json_dump_any(tld_json_val *v, tld_strbuf *b, int indent);
static int tld__json_dump_str(tld_strbuf *b, const uint8_t *s, int len);
static int tld__json_add_indent(tld_strbuf *b, int indent);
static int tld__json_get_arr_str(tld_json_arr *n, char *key, tld_json_obj *res);

static int tld__json_add_val(char *buf, int len, tld_json_val *val);
static int tld__json_val_set_str(tld_json_val *v, const char *s, int len);
static void tld__json_val_set_int64(tld_json_val *v, long long x);
static int tld__json_val_from_decoration(tld_json_val *v, tld_json_decoration *d);

static int tld__json_search(tld_json_obj *n, char *key, tld_json_obj* r);

/* parser */
static int tld__jp_fail(tld__json_parser *p, const char *msg);
static void tld__jp_ws(tld__json_parser *p);
static int tld__jp_push(tld__json_parser *p, uint8_t c);
static int tld__jp_push_utf8(tld__json_parser *p, uint32_t cp);
static int tld__jp_hex4(tld__json_parser *p, uint32_t *cp);
static int tld__jp_string(tld__json_parser *p);
static int tld__jp_utf8_len(const uint8_t *s, int avail);
static int tld__jp_number(tld__json_parser *p, tld_json_val *v);
static int tld__jp_literal(tld__json_parser *p, const char *lit);
static int tld__jp_value(tld__json_parser *p, tld_json_val *v);
static int tld__jp_obj(tld__json_parser *p, tld_json_obj **out);
static int tld__jp_arr(tld__json_parser *p, tld_json_arr **out);

/* path getters */
static int tld__json_path_resolve(tld_json_obj *root, const char *path, tld_json_val **out);

static tld_json_obj *tld__json_obj_add_entry(tld_json_obj *obj, tld_json_decoration *d);
static tld_json_arr *tld__json_arr_add_entry(tld_json_arr *arr, tld_json_decoration *d);

/* ------------------------------------------------------------------ */
/* Parser: recursive descent directly over the input text.             */
/* ------------------------------------------------------------------ */

int tld__jp_fail(tld__json_parser *p, const char *msg)
{
        if(p->err == NULL){
                p->err = msg;
        }
        return TLD_FAIL;
}

void tld__jp_ws(tld__json_parser *p)
{
        while(p->pos < p->len){
                uint8_t c = p->s[p->pos];
                if(c == ' ' || c == '\t' || c == '\n' || c == '\r'){
                        p->pos++;
                }else{
                        break;
                }
        }
}

/* Append one byte to the scratch buffer, always leaving room for a
   terminating 0. */
int tld__jp_push(tld__json_parser *p, uint8_t c)
{
        if(p->b_len + 1 >= p->b_alloc){
                int new_alloc = p->b_alloc + p->b_alloc / 2 + 16;
                TLD__MREALLOC(p->buf, new_alloc);
                p->b_alloc = new_alloc;
        }
        p->buf[p->b_len] = (char)c;
        p->b_len++;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld__jp_push_utf8(tld__json_parser *p, uint32_t cp)
{
        if(cp < 0x80){
                TLD__RUN(tld__jp_push(p, (uint8_t)cp));
        }else if(cp < 0x800){
                TLD__RUN(tld__jp_push(p, (uint8_t)(0xC0 | (cp >> 6))));
                TLD__RUN(tld__jp_push(p, (uint8_t)(0x80 | (cp & 0x3F))));
        }else if(cp < 0x10000){
                TLD__RUN(tld__jp_push(p, (uint8_t)(0xE0 | (cp >> 12))));
                TLD__RUN(tld__jp_push(p, (uint8_t)(0x80 | ((cp >> 6) & 0x3F))));
                TLD__RUN(tld__jp_push(p, (uint8_t)(0x80 | (cp & 0x3F))));
        }else{
                TLD__RUN(tld__jp_push(p, (uint8_t)(0xF0 | (cp >> 18))));
                TLD__RUN(tld__jp_push(p, (uint8_t)(0x80 | ((cp >> 12) & 0x3F))));
                TLD__RUN(tld__jp_push(p, (uint8_t)(0x80 | ((cp >> 6) & 0x3F))));
                TLD__RUN(tld__jp_push(p, (uint8_t)(0x80 | (cp & 0x3F))));
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld__jp_hex4(tld__json_parser *p, uint32_t *cp)
{
        uint32_t v = 0;
        if(p->pos + 4 > p->len){
                return tld__jp_fail(p, "truncated \\u escape");
        }
        for(int i = 0; i < 4; i++){
                uint8_t c = p->s[p->pos + i];
                v <<= 4;
                if(c >= '0' && c <= '9'){
                        v |= (uint32_t)(c - '0');
                }else if(c >= 'a' && c <= 'f'){
                        v |= (uint32_t)(c - 'a' + 10);
                }else if(c >= 'A' && c <= 'F'){
                        v |= (uint32_t)(c - 'A' + 10);
                }else{
                        return tld__jp_fail(p, "invalid hex digit in \\u escape");
                }
        }
        p->pos += 4;
        *cp = v;
        return TLD_OK;
}

/* The length (2 to 4) of the well-formed UTF-8 sequence at s, which starts with a byte
   >= 0x80, or 0 when it is not one (RFC 3629: no overlong forms, no surrogates, nothing
   above U+10FFFF, no truncated sequence). avail bytes are readable. */
int tld__jp_utf8_len(const uint8_t *s, int avail)
{
        const uint8_t c = s[0];
        int n = 0;
        uint8_t lo = 0x80;
        uint8_t hi = 0xBF;
        if(c >= 0xC2 && c <= 0xDF){
                n = 2;
        }else if(c >= 0xE0 && c <= 0xEF){
                n = 3;
                if(c == 0xE0){
                        lo = 0xA0;              /* overlong below U+0800 */
                }else if(c == 0xED){
                        hi = 0x9F;              /* surrogates U+D800..U+DFFF */
                }
        }else if(c >= 0xF0 && c <= 0xF4){
                n = 4;
                if(c == 0xF0){
                        lo = 0x90;              /* overlong below U+10000 */
                }else if(c == 0xF4){
                        hi = 0x8F;              /* above U+10FFFF */
                }
        }else{
                return 0;                       /* 0x80..0xC1, 0xF5..0xFF */
        }
        if(avail < n || s[1] < lo || s[1] > hi){
                return 0;
        }
        for(int k = 2; k < n; k++){
                if(s[k] < 0x80 || s[k] > 0xBF){
                        return 0;
                }
        }
        return n;
}

/* Parse a quoted string starting at p->s[p->pos] == '"'. The decoded UTF-8
   bytes end up in p->buf (p->b_len bytes, 0-terminated). */
int tld__jp_string(tld__json_parser *p)
{
        p->pos++;               /* opening quote */
        p->b_len = 0;
        while(1){
                uint8_t c;
                if(p->pos >= p->len){
                        return tld__jp_fail(p, "unterminated string");
                }
                c = p->s[p->pos];
                p->pos++;
                if(c == '"'){
                        break;
                }else if(c == '\\'){
                        uint8_t e;
                        if(p->pos >= p->len){
                                return tld__jp_fail(p, "unterminated string");
                        }
                        e = p->s[p->pos];
                        p->pos++;
                        switch(e){
                        case '"':  if(tld__jp_push(p, '"'))  return TLD_FAIL; break;
                        case '\\': if(tld__jp_push(p, '\\')) return TLD_FAIL; break;
                        case '/':  if(tld__jp_push(p, '/'))  return TLD_FAIL; break;
                        case 'b':  if(tld__jp_push(p, '\b')) return TLD_FAIL; break;
                        case 'f':  if(tld__jp_push(p, '\f')) return TLD_FAIL; break;
                        case 'n':  if(tld__jp_push(p, '\n')) return TLD_FAIL; break;
                        case 'r':  if(tld__jp_push(p, '\r')) return TLD_FAIL; break;
                        case 't':  if(tld__jp_push(p, '\t')) return TLD_FAIL; break;
                        case 'u':{
                                uint32_t cp = 0;
                                if(tld__jp_hex4(p, &cp) != TLD_OK){
                                        return TLD_FAIL;
                                }
                                if(cp >= 0xD800 && cp <= 0xDBFF){
                                        /* high surrogate: needs a following low surrogate */
                                        uint32_t lo = 0;
                                        if(p->pos + 6 <= p->len &&
                                           p->s[p->pos] == '\\' &&
                                           p->s[p->pos+1] == 'u'){
                                                int save = p->pos;
                                                p->pos += 2;
                                                if(tld__jp_hex4(p, &lo) != TLD_OK){
                                                        return TLD_FAIL;
                                                }
                                                if(lo >= 0xDC00 && lo <= 0xDFFF){
                                                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                                                }else{
                                                        /* not a pair: emit replacement, re-read the next escape */
                                                        p->pos = save;
                                                        cp = 0xFFFD;
                                                }
                                        }else{
                                                cp = 0xFFFD;
                                        }
                                }else if(cp >= 0xDC00 && cp <= 0xDFFF){
                                        /* lone low surrogate */
                                        cp = 0xFFFD;
                                }
                                if(cp == 0){
                                        return tld__jp_fail(p, "\\u0000 is not supported in strings");
                                }
                                if(tld__jp_push_utf8(p, cp) != TLD_OK){
                                        return TLD_FAIL;
                                }
                                break;
                        }
                        default:
                                return tld__jp_fail(p, "invalid escape sequence");
                        }
                }else if(c == 0){
                        return tld__jp_fail(p, "NUL byte in string");
                }else if(c < 0x20){
                        return tld__jp_fail(p, "control character in string (escape it, e.g. \\n or \\u0001)");
                }else if(c < 0x80){
                        if(tld__jp_push(p, c) != TLD_OK){
                                return TLD_FAIL;
                        }
                }else{
                        /* a UTF-8 sequence: copied through once it is well formed */
                        int n = tld__jp_utf8_len(p->s + p->pos - 1, p->len - (p->pos - 1));
                        if(n == 0){
                                p->pos--;
                                return tld__jp_fail(p, "invalid UTF-8 in string");
                        }
                        for(int k = 0; k < n; k++){
                                if(tld__jp_push(p, p->s[p->pos - 1 + k]) != TLD_OK){
                                        return TLD_FAIL;
                                }
                        }
                        p->pos += n - 1;
                }
        }
        p->buf[p->b_len] = 0;
        return TLD_OK;
}

/* Numbers in JSON are read and written with '.', whatever LC_NUMERIC the program set: the
 * conversions run under the "C" numeric locale for the calling thread only (uselocale),
 * so the program's own locale is never changed. The locale is made on first use and
 * kept; TLD_FAIL when it cannot be made (out of memory), and the next call tries again. */
static _Atomic(locale_t) tld__json_c_locale = (locale_t)0;

static locale_t tld__json_c_locale_get(void)
{
        locale_t l = atomic_load(&tld__json_c_locale);
        if(l == (locale_t)0){
                locale_t had = (locale_t)0;
                l = newlocale(LC_NUMERIC_MASK, "C", (locale_t)0);
                if(l != (locale_t)0 && !atomic_compare_exchange_strong(&tld__json_c_locale, &had, l)){
                        freelocale(l);  /* another thread made it first */
                        l = had;
                }
        }
        return l;
}

/* strtod(s, NULL) with '.' as decimal point, into *out. */
static int tld__json_strtod(const char *s, double *out)
{
        locale_t c = tld__json_c_locale_get();
        if(c == (locale_t)0){
                return TLD_FAIL;
        }
        locale_t old = uselocale(c);
        *out = strtod(s, NULL);
        uselocale(old);
        return TLD_OK;
}

/* The finite d as the shortest of %.15g .. %.17g that reads back exactly, with '.' as
 * decimal point, into buf (n bytes). */
static int tld__json_dtoa(double d, char *buf, size_t n)
{
        locale_t c = tld__json_c_locale_get();
        if(c == (locale_t)0){
                return TLD_FAIL;
        }
        locale_t old = uselocale(c);
        for(int prec = 15; prec <= 17; prec++){
                snprintf(buf, n, "%.*g", prec, d);
                if(strtod(buf, NULL) == d){
                        break;
                }
        }
        uselocale(old);
        return TLD_OK;
}

int tld__jp_number(tld__json_parser *p, tld_json_val *v)
{
        char tmp[64];
        char* num = tmp;
        char* heap = NULL;
        int start = p->pos;
        int is_int = 1;
        int len;
        int rc = TLD_OK;

        if(p->pos < p->len && p->s[p->pos] == '-'){
                p->pos++;
        }
        if(p->pos < p->len && p->s[p->pos] == '0'){
                p->pos++;
        }else if(p->pos < p->len && p->s[p->pos] >= '1' && p->s[p->pos] <= '9'){
                while(p->pos < p->len && p->s[p->pos] >= '0' && p->s[p->pos] <= '9'){
                        p->pos++;
                }
        }else{
                return tld__jp_fail(p, "invalid number");
        }
        if(p->pos < p->len && p->s[p->pos] == '.'){
                int d = 0;
                is_int = 0;
                p->pos++;
                while(p->pos < p->len && p->s[p->pos] >= '0' && p->s[p->pos] <= '9'){
                        p->pos++;
                        d++;
                }
                if(!d){
                        return tld__jp_fail(p, "invalid number: no digits after '.'");
                }
        }
        if(p->pos < p->len && (p->s[p->pos] == 'e' || p->s[p->pos] == 'E')){
                int d = 0;
                is_int = 0;
                p->pos++;
                if(p->pos < p->len && (p->s[p->pos] == '+' || p->s[p->pos] == '-')){
                        p->pos++;
                }
                while(p->pos < p->len && p->s[p->pos] >= '0' && p->s[p->pos] <= '9'){
                        p->pos++;
                        d++;
                }
                if(!d){
                        return tld__jp_fail(p, "invalid number: no digits in exponent");
                }
        }

        len = p->pos - start;
        if(len >= (int)sizeof(tmp)){
                TLD__MMALLOC(heap, len + 1);
                num = heap;
        }
        memcpy(num, p->s + start, len);
        num[len] = 0;

        if(is_int){
                long long x;
                errno = 0;
                x = strtoll(num, NULL, 10);
                if(errno == ERANGE){
                        v->type = TLD_JSON_DBL;
                        rc = tld__json_strtod(num, &v->value.d_num);
                }else{
                        tld__json_val_set_int64(v, x);
                }
        }else{
                v->type = TLD_JSON_DBL;
                rc = tld__json_strtod(num, &v->value.d_num);
        }
        if(heap){
                TLD__MFREE(heap);
        }
        if(rc != TLD_OK){
                return tld__jp_fail(p, "out of memory");
        }
        if(v->type == TLD_JSON_DBL && isinf(v->value.d_num)){
                /* a value a double cannot hold; underflow to 0 is accepted */
                p->pos = start;
                return tld__jp_fail(p, "number out of range");
        }
        return TLD_OK;
ERROR:
        return tld__jp_fail(p, "out of memory");
}

int tld__jp_literal(tld__json_parser *p, const char *lit)
{
        int l = (int)strlen(lit);
        if(p->pos + l > p->len || memcmp(p->s + p->pos, lit, l) != 0){
                return tld__jp_fail(p, "invalid literal");
        }
        p->pos += l;
        return TLD_OK;
}

/* Parse one value into the empty slot v. On failure v is left untouched
   (TLD_JSON_NULL) and anything allocated on the way is freed. */
int tld__jp_value(tld__json_parser *p, tld_json_val *v)
{
        uint8_t c;
        tld__jp_ws(p);
        if(p->pos >= p->len){
                return tld__jp_fail(p, "unexpected end of input");
        }
        c = p->s[p->pos];
        switch(c){
        case '{':{
                tld_json_obj* o = NULL;
                if(tld__jp_obj(p, &o) != TLD_OK){
                        return TLD_FAIL;
                }
                v->type = TLD_JSON_OBJ;
                v->value.obj = o;
                break;
        }
        case '[':{
                tld_json_arr* a = NULL;
                if(tld__jp_arr(p, &a) != TLD_OK){
                        return TLD_FAIL;
                }
                v->type = TLD_JSON_ARR;
                v->value.arr = a;
                break;
        }
        case '"':
                if(tld__jp_string(p) != TLD_OK){
                        return TLD_FAIL;
                }
                if(tld__json_val_set_str(v, p->buf, p->b_len) != TLD_OK){
                        return tld__jp_fail(p, "out of memory");
                }
                break;
        case 't':
                if(tld__jp_literal(p, "true") != TLD_OK){
                        return TLD_FAIL;
                }
                v->type = TLD_JSON_BOOL_TRUE;
                v->value.b_num = 1;
                break;
        case 'f':
                if(tld__jp_literal(p, "false") != TLD_OK){
                        return TLD_FAIL;
                }
                v->type = TLD_JSON_BOOL_FALSE;
                v->value.b_num = 0;
                break;
        case 'n':
                if(tld__jp_literal(p, "null") != TLD_OK){
                        return TLD_FAIL;
                }
                v->type = TLD_JSON_NULL;
                break;
        default:
                if(c == '-' || (c >= '0' && c <= '9')){
                        return tld__jp_number(p, v);
                }
                return tld__jp_fail(p, "unexpected character");
        }
        return TLD_OK;
}

int tld__jp_obj(tld__json_parser *p, tld_json_obj **out)
{
        tld_json_obj* n = NULL;

        if(p->depth >= TLD__JSON_MAX_DEPTH){
                return tld__jp_fail(p, "nesting too deep");
        }
        p->depth++;
        p->pos++;               /* '{' */

        if(tld_json_obj_alloc(&n) != TLD_OK){
                tld__jp_fail(p, "out of memory");
                goto FAIL_OBJ;
        }
        tld__jp_ws(p);
        if(p->pos < p->len && p->s[p->pos] == '}'){
                p->pos++;
                goto DONE;
        }
        while(1){
                tld__jp_ws(p);
                if(p->pos >= p->len){
                        tld__jp_fail(p, "unexpected end of input in object");
                        goto FAIL_OBJ;
                }
                if(p->s[p->pos] != '"'){
                        tld__jp_fail(p, "expected string as object key");
                        goto FAIL_OBJ;
                }
                if(tld__jp_string(p) != TLD_OK){
                        goto FAIL_OBJ;
                }
                if(tld_strbuf_append(n->key[n->n], p->buf) != TLD_OK){
                        tld__jp_fail(p, "out of memory");
                        goto FAIL_OBJ;
                }
                tld__jp_ws(p);
                if(p->pos >= p->len || p->s[p->pos] != ':'){
                        tld__jp_fail(p, "expected ':'");
                        goto FAIL_OBJ;
                }
                p->pos++;
                if(tld__jp_value(p, n->v[n->n]) != TLD_OK){
                        goto FAIL_OBJ;
                }
                n->n++;
                if(tld__json_obj_chk_space(n) != TLD_OK){
                        tld__jp_fail(p, "out of memory");
                        goto FAIL_OBJ;
                }
                tld__jp_ws(p);
                if(p->pos >= p->len){
                        tld__jp_fail(p, "unexpected end of input in object");
                        goto FAIL_OBJ;
                }
                if(p->s[p->pos] == ','){
                        p->pos++;
                }else if(p->s[p->pos] == '}'){
                        p->pos++;
                        break;
                }else{
                        tld__jp_fail(p, "expected ',' or '}'");
                        goto FAIL_OBJ;
                }
        }
DONE:
        p->depth--;
        *out = n;
        return TLD_OK;
FAIL_OBJ:
        p->depth--;
        if(n){
                tld_json_obj_free(n);
        }
        return TLD_FAIL;
}

int tld__jp_arr(tld__json_parser *p, tld_json_arr **out)
{
        tld_json_arr* n = NULL;

        if(p->depth >= TLD__JSON_MAX_DEPTH){
                return tld__jp_fail(p, "nesting too deep");
        }
        p->depth++;
        p->pos++;               /* '[' */

        if(tld_json_arr_alloc(&n) != TLD_OK){
                tld__jp_fail(p, "out of memory");
                goto FAIL_ARR;
        }
        tld__jp_ws(p);
        if(p->pos < p->len && p->s[p->pos] == ']'){
                p->pos++;
                goto DONE;
        }
        while(1){
                if(tld__jp_value(p, n->v[n->n]) != TLD_OK){
                        goto FAIL_ARR;
                }
                n->n++;
                if(tld__json_arr_chk_space(n) != TLD_OK){
                        tld__jp_fail(p, "out of memory");
                        goto FAIL_ARR;
                }
                tld__jp_ws(p);
                if(p->pos >= p->len){
                        tld__jp_fail(p, "unexpected end of input in array");
                        goto FAIL_ARR;
                }
                if(p->s[p->pos] == ','){
                        p->pos++;
                }else if(p->s[p->pos] == ']'){
                        p->pos++;
                        break;
                }else{
                        tld__jp_fail(p, "expected ',' or ']'");
                        goto FAIL_ARR;
                }
        }
DONE:
        p->depth--;
        *out = n;
        return TLD_OK;
FAIL_ARR:
        p->depth--;
        if(n){
                tld_json_arr_free(n);
        }
        return TLD_FAIL;
}

/* ------------------------------------------------------------------ */
/* Value helpers                                                       */
/* ------------------------------------------------------------------ */

/* Store len bytes of s as a string in the empty slot v. */
int tld__json_val_set_str(tld_json_val *v, const char *s, int len)
{
        tld_strbuf* b = NULL;
        TLD__RUN(tld_strbuf_alloc(&b, len + 1));
        TLD__RUN(tld_strbuf_append_n(b, s, (size_t) len));
        v->type = TLD_JSON_STR;
        v->value.str = b;
        return TLD_OK;
ERROR:
        tld_strbuf_free(b);
        return TLD_FAIL;
}

/* Integers that fit in int32_t are stored as TLD_JSON_INT, larger ones as
   TLD_JSON_DBL (the value layout only has an int32_t). */
void tld__json_val_set_int64(tld_json_val *v, long long x)
{
        if(x >= INT32_MIN && x <= INT32_MAX){
                v->type = TLD_JSON_INT;
                v->value.i_num = (int32_t)x;
        }else{
                v->type = TLD_JSON_DBL;
                v->value.d_num = (double)x;
        }
}

int tld_json_parse(const char *text, tld_json_obj **out)
{
        TLD__ASSERT(text != NULL, "No input");
        return tld_json_parse_n(text, strlen(text), out);
ERROR:
        return TLD_FAIL;
}

int tld_json_parse_n(const char *text, size_t len, tld_json_obj **out)
{
        tld__json_parser p;
        tld_json_obj* n = NULL;
        tld_json_arr* a = NULL;

        p.s = NULL;
        p.len = 0;
        p.pos = 0;
        p.depth = 0;
        p.buf = NULL;
        p.b_len = 0;
        p.b_alloc = 0;
        p.err = NULL;

        TLD__ASSERT(text != NULL, "No input");
        TLD__ASSERT(out != NULL, "No output pointer");
        TLD__ASSERT(len <= (size_t) INT32_MAX, "JSON text of %zu bytes is too long", len);

        p.s = (const uint8_t *) text;
        p.len = (int) len;

        p.b_alloc = 256;
        TLD__MMALLOC(p.buf, p.b_alloc);

        tld__jp_ws(&p);
        if(p.pos >= p.len){
                tld__jp_fail(&p, "empty input");
                goto PARSE_ERROR;
        }
        if(p.s[p.pos] == '{'){
                if(tld__jp_obj(&p, &n) != TLD_OK){
                        goto PARSE_ERROR;
                }
        }else if(p.s[p.pos] == '['){
                if(tld__jp_arr(&p, &a) != TLD_OK){
                        goto PARSE_ERROR;
                }
                TLD__RUN(tld_json_obj_alloc(&n));
                TLD__RUN(tld_strbuf_append(n->key[0], TLD__JSON_TOP_LEVEL_ARR));
                n->v[0]->type = TLD_JSON_ARR;
                n->v[0]->value.arr = a;
                a = NULL;
                n->n++;
                n->top_level_arr = 1;
                TLD__RUN(tld__json_obj_chk_space(n));
        }else{
                tld__jp_fail(&p, "text does not start with { or [");
                goto PARSE_ERROR;
        }
        tld__jp_ws(&p);
        if(p.pos < p.len){
                tld__jp_fail(&p, "trailing characters after JSON value");
                goto PARSE_ERROR;
        }

        TLD__MFREE(p.buf);
        *out = n;
        return TLD_OK;
PARSE_ERROR:
        TLD__ERROR_MSG("JSON parse error at byte %d: %s", p.pos, p.err ? p.err : "unknown error");
ERROR:
        if(a){
                tld_json_arr_free(a);
        }
        if(n){
                tld_json_obj_free(n);
        }
        if(p.buf){
                TLD__MFREE(p.buf);
        }
        return TLD_FAIL;
}

int tld__json_search(tld_json_obj *n, char *key, tld_json_obj* r)
{
        if(n){
                for(int i = 0; i < n->n;i++){
                        if(strcmp(TLD_STR(n->key[i]), key) == 0){
                                TLD__RUN(tld_strbuf_append(r->key[r->n], TLD_STR(n->key[i])));
                                TLD__RUN(tld_json_val_copy(r->v[r->n], n->v[i]));
                                r->n++;
                                TLD__RUN(tld__json_obj_chk_space(r));
                                /* a match is not searched inside; later
                                   siblings still are */
                                continue;
                        }

                        if(n->v[i]->type == TLD_JSON_ARR){
                                TLD__RUN(tld__json_get_arr_str(n->v[i]->value.arr,key,r));
                        }else if(n->v[i]->type == TLD_JSON_OBJ){
                                TLD__RUN(tld__json_search(n->v[i]->value.obj, key,r));
                        }
                }
        }

        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld__json_get_arr_str(tld_json_arr *n, char *key, tld_json_obj* res)
{
        if(n){
                for(int i = 0; i < n->n;i++){
                        if(n->v[i]->type == TLD_JSON_ARR){
                                TLD__RUN(tld__json_get_arr_str(n->v[i]->value.arr,key,res));
                        }else if(n->v[i]->type == TLD_JSON_OBJ){
                                TLD__RUN(tld__json_search(n->v[i]->value.obj, key,res));
                        }
                }
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_json_search(tld_json_obj *n, char *key, tld_json_obj **ret)
{
        tld_json_obj* r = NULL;
        TLD__ASSERT(n != NULL, "No object");
        TLD__ASSERT(key != NULL, "No key");
        TLD__ASSERT(ret != NULL, "No output pointer");
        TLD__RUN(tld_json_obj_alloc(&r));
        TLD__RUN(tld__json_search(n, key, r));
        *ret = r;
        return TLD_OK;
ERROR:
        if(r){
                tld_json_obj_free(r);
        }
        return TLD_FAIL;
}

/* ------------------------------------------------------------------ */
/* Path getters                                                        */
/* ------------------------------------------------------------------ */

/* Resolve "a.b[2].c". *out is NULL when the path is empty (the root
   object itself). A path starting with '[' indexes the array that
   tld_json_parse wraps under "Top Level Arr". */
int tld__json_path_resolve(tld_json_obj *root, const char *path, tld_json_val **out)
{
        tld_json_val* v = NULL;
        tld_json_obj* o = root;
        tld_json_arr* a = NULL;
        const char* p = path;
        int first = 1;

        if(root == NULL || path == NULL){
                return TLD_FAIL;
        }

        if(*p == '['){
                /* address the wrapped top-level array */
                v = NULL;
                for(int i = 0; i < root->n; i++){
                        if(strcmp(TLD_STR(root->key[i]), TLD__JSON_TOP_LEVEL_ARR) == 0){
                                v = root->v[i];
                                break;
                        }
                }
                if(v == NULL || v->type != TLD_JSON_ARR){
                        return TLD_FAIL;
                }
                o = NULL;
                a = v->value.arr;
                first = 0;
        }

        while(*p){
                if(*p == '['){
                        long idx = 0;
                        int digits = 0;
                        p++;
                        while(*p >= '0' && *p <= '9'){
                                if(digits >= 9){
                                        return TLD_FAIL;
                                }
                                idx = idx * 10 + (*p - '0');
                                digits++;
                                p++;
                        }
                        if(!digits || *p != ']'){
                                return TLD_FAIL;
                        }
                        p++;
                        if(a == NULL || idx >= a->n){
                                return TLD_FAIL;
                        }
                        v = a->v[idx];
                }else{
                        const char* k;
                        int klen;
                        tld_json_val* found = NULL;
                        if(!first){
                                if(*p != '.'){
                                        return TLD_FAIL;
                                }
                                p++;
                        }
                        k = p;
                        while(*p && *p != '.' && *p != '['){
                                p++;
                        }
                        klen = (int)(p - k);
                        if(klen == 0 || o == NULL){
                                return TLD_FAIL;
                        }
                        for(int i = 0; i < o->n; i++){
                                if(o->key[i]->len == klen &&
                                   memcmp(o->key[i]->str, k, klen) == 0){
                                        found = o->v[i];
                                        break;
                                }
                        }
                        if(found == NULL){
                                return TLD_FAIL;
                        }
                        v = found;
                }
                first = 0;
                o = NULL;
                a = NULL;
                if(v->type == TLD_JSON_OBJ){
                        o = v->value.obj;
                }else if(v->type == TLD_JSON_ARR){
                        a = v->value.arr;
                }
        }
        *out = v;
        return TLD_OK;
}

int tld_json_get_str(tld_json_obj *obj, const char *path, const char **out)
{
        TLD__ASSERT(obj != NULL, "No object");
        TLD__ASSERT(path != NULL, "No path");
        tld_json_val* v = NULL;
        if(tld__json_path_resolve(obj, path, &v) != TLD_OK || v == NULL){
                return TLD_FAIL;
        }
        if(v->type != TLD_JSON_STR || v->value.str == NULL){
                return TLD_FAIL;
        }
        if(out){
                *out = TLD_STR(v->value.str);
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_json_get_num(tld_json_obj *obj, const char *path, double *out)
{
        TLD__ASSERT(obj != NULL, "No object");
        TLD__ASSERT(path != NULL, "No path");
        tld_json_val* v = NULL;
        if(tld__json_path_resolve(obj, path, &v) != TLD_OK || v == NULL){
                return TLD_FAIL;
        }
        if(v->type == TLD_JSON_DBL){
                if(out){
                        *out = v->value.d_num;
                }
        }else if(v->type == TLD_JSON_INT){
                if(out){
                        *out = (double)v->value.i_num;
                }
        }else{
                return TLD_FAIL;
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_json_get_int(tld_json_obj *obj, const char *path, int64_t *out)
{
        TLD__ASSERT(obj != NULL, "No object");
        TLD__ASSERT(path != NULL, "No path");
        tld_json_val* v = NULL;
        if(tld__json_path_resolve(obj, path, &v) != TLD_OK || v == NULL){
                return TLD_FAIL;
        }
        if(v->type == TLD_JSON_INT){
                if(out){
                        *out = (int64_t)v->value.i_num;
                }
        }else if(v->type == TLD_JSON_DBL){
                double d = v->value.d_num;
                /* only integral values inside the int64_t range */
                if(!isfinite(d) || d != floor(d) ||
                   d < -9223372036854775808.0 || d >= 9223372036854775808.0){
                        return TLD_FAIL;
                }
                if(out){
                        *out = (int64_t)d;
                }
        }else{
                return TLD_FAIL;
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_json_get_bool(tld_json_obj *obj, const char *path, int *out)
{
        TLD__ASSERT(obj != NULL, "No object");
        TLD__ASSERT(path != NULL, "No path");
        tld_json_val* v = NULL;
        if(tld__json_path_resolve(obj, path, &v) != TLD_OK || v == NULL){
                return TLD_FAIL;
        }
        if(v->type == TLD_JSON_BOOL_TRUE){
                if(out){
                        *out = 1;
                }
        }else if(v->type == TLD_JSON_BOOL_FALSE){
                if(out){
                        *out = 0;
                }
        }else{
                return TLD_FAIL;
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_json_get_obj(tld_json_obj *obj, const char *path, tld_json_obj **out)
{
        TLD__ASSERT(obj != NULL, "No object");
        TLD__ASSERT(path != NULL, "No path");
        tld_json_val* v = NULL;
        if(tld__json_path_resolve(obj, path, &v) != TLD_OK){
                return TLD_FAIL;
        }
        if(v == NULL){
                /* empty path: the object itself */
                if(out){
                        *out = obj;
                }
                return TLD_OK;
        }
        if(v->type != TLD_JSON_OBJ || v->value.obj == NULL){
                return TLD_FAIL;
        }
        if(out){
                *out = v->value.obj;
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_json_get_arr(tld_json_obj *obj, const char *path, tld_json_arr **out)
{
        TLD__ASSERT(obj != NULL, "No object");
        TLD__ASSERT(path != NULL, "No path");
        tld_json_val* v = NULL;
        if(tld__json_path_resolve(obj, path, &v) != TLD_OK || v == NULL){
                return TLD_FAIL;
        }
        if(v->type != TLD_JSON_ARR || v->value.arr == NULL){
                return TLD_FAIL;
        }
        if(out){
                *out = v->value.arr;
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* Make sure obj (allocated here when NULL) has a free slot at index n BEFORE anything is
 * written to it. On failure an object allocated here is freed. */
static int tld__json_obj_slot(tld_json_obj *obj, tld_json_obj **np)
{
        tld_json_obj *n = obj;
        if(n == NULL){
                TLD__RUN(tld_json_obj_alloc(&n));
        }
        if(n->n >= n->n_alloc){
                TLD__RUN(tld__json_obj_realloc(n));
        }
        *np = n;
        return TLD_OK;
ERROR:
        if(obj == NULL && n){
                tld_json_obj_free(n);
        }
        *np = NULL;
        return TLD_FAIL;
}

static int tld__json_arr_slot(tld_json_arr *arr, tld_json_arr **np)
{
        tld_json_arr *n = arr;
        if(n == NULL){
                TLD__RUN(tld_json_arr_alloc(&n));
        }
        if(n->n >= n->n_alloc){
                TLD__RUN(tld__json_arr_realloc(n));
        }
        *np = n;
        return TLD_OK;
ERROR:
        if(arr == NULL && n){
                tld_json_arr_free(n);
        }
        *np = NULL;
        return TLD_FAIL;
}

/* Set the value at path (same syntax as the tld_json_get_* getters) to a deep copy of v.
   The last step may name a missing key (it is added) or the index one past the end of an
   array (the value is appended); everything before it must exist. */
int tld_json_set_val(tld_json_obj *n, const char *path, tld_json_val *v)
{
        const char* last = NULL;
        tld_json_val* pv = NULL;
        tld_json_obj* po = NULL;
        tld_json_arr* pa = NULL;
        char* prefix = NULL;
        size_t plen;

        TLD__ASSERT(n != NULL, "No JSON object");
        TLD__ASSERT(path != NULL && *path, "No path");
        TLD__ASSERT(v != NULL, "No value");

        /* the last step starts at the last '.' or '[' (keys contain neither) */
        for(const char* c = path; *c; c++){
                if(*c == '.' || *c == '['){
                        last = c;
                }
        }
        if(last == NULL){
                last = path;            /* a single key */
        }
        plen = (size_t)(last - path);

        if(plen == 0 && *last == '['){
                /* "[i]": the array that tld_json_parse wraps under "Top Level Arr" */
                for(int i = 0; i < n->n; i++){
                        if(strcmp(TLD_STR(n->key[i]), TLD__JSON_TOP_LEVEL_ARR) == 0){
                                pv = n->v[i];
                                break;
                        }
                }
                if(pv == NULL || pv->type != TLD_JSON_ARR){
                        TLD__ERROR_MSG("Path %s: no top-level array", path);
                }
                pa = pv->value.arr;
        }else if(plen == 0){
                po = n;
        }else{
                TLD__MMALLOC(prefix, plen + 1);
                memcpy(prefix, path, plen);
                prefix[plen] = 0;
                if(tld__json_path_resolve(n, prefix, &pv) != TLD_OK || pv == NULL){
                        TLD__ERROR_MSG("Path %s: %s does not exist", path, prefix);
                }
                if(pv->type == TLD_JSON_OBJ){
                        po = pv->value.obj;
                }else if(pv->type == TLD_JSON_ARR){
                        pa = pv->value.arr;
                }
                TLD__MFREE(prefix);
        }

        if(*last == '['){
                long idx = 0;
                int digits = 0;
                const char* c = last + 1;
                while(*c >= '0' && *c <= '9' && digits < 9){
                        idx = idx * 10 + (*c - '0');
                        digits++;
                        c++;
                }
                if(!digits || *c != ']' || c[1] != 0){
                        TLD__ERROR_MSG("Path %s: bad array index", path);
                }
                if(pa == NULL){
                        TLD__ERROR_MSG("Path %s: not an array", path);
                }
                if(idx < pa->n){
                        TLD__RUN(tld_json_val_copy(pa->v[idx], v));
                }else if(idx == pa->n){
                        tld_json_arr* r = NULL;
                        TLD__RUN(tld__json_arr_slot(pa, &r));
                        TLD__RUN(tld_json_val_copy(pa->v[pa->n], v));
                        pa->n++;
                }else{
                        TLD__ERROR_MSG("Path %s: index %ld is past the end (%d entries)", path, idx, pa->n);
                }
                return TLD_OK;
        }

        {
                const char* k = (*last == '.') ? last + 1 : last;
                int klen = (int)strlen(k);
                tld_json_obj* r = NULL;
                if(klen == 0){
                        TLD__ERROR_MSG("Path %s: empty key", path);
                }
                if(po == NULL){
                        TLD__ERROR_MSG("Path %s: not an object", path);
                }
                for(int i = 0; i < po->n; i++){
                        if(po->key[i]->len == klen && memcmp(po->key[i]->str, k, klen) == 0){
                                TLD__RUN(tld_json_val_copy(po->v[i], v));
                                return TLD_OK;
                        }
                }
                TLD__RUN(tld__json_obj_slot(po, &r));
                tld_strbuf_clear(po->key[po->n]);
                TLD__RUN(tld_strbuf_append(po->key[po->n], k));
                TLD__RUN(tld_json_val_copy(po->v[po->n], v));
                po->n++;
        }
        return TLD_OK;
ERROR:
        TLD__MFREE(prefix);
        return TLD_FAIL;
}

static void tld__json_free_unattached(tld_json_decoration *kvs, int from, int count)
{
        for(int k = from; k < count; k++){
                if(kvs[k].value == NULL){
                        continue;
                }
                if(kvs[k].type == TLD__JVAL_OBJ){
                        tld_json_obj_free((tld_json_obj*)kvs[k].value);
                }else if(kvs[k].type == TLD__JVAL_ARR){
                        tld_json_arr_free((tld_json_arr*)kvs[k].value);
                }
        }
}

/* The add helpers put the entry d into the next slot and return the (possibly new)
 * container. When the entry cannot be added it is dropped (an object or array it holds
 * stays unattached); a container allocated by the call is freed and NULL returned. */
tld_json_obj *tld__json_obj_add_entry(tld_json_obj *obj, tld_json_decoration *d)
{
        tld_json_obj* n = NULL;
        TLD__RUN(tld__json_obj_slot(obj, &n));
        tld_strbuf_clear(n->key[n->n]);
        TLD__RUN(tld_strbuf_append(n->key[n->n], d->key ? d->key : ""));
        TLD__RUN(tld__json_val_from_decoration(n->v[n->n], d));
        n->n++;
        return n;
ERROR:
        if(obj == NULL && n){
                tld_json_obj_free(n);
                return NULL;
        }
        return obj;
}

tld_json_arr *tld__json_arr_add_entry(tld_json_arr *arr, tld_json_decoration *d)
{
        tld_json_arr* n = NULL;
        TLD__RUN(tld__json_arr_slot(arr, &n));
        TLD__RUN(tld__json_val_from_decoration(n->v[n->n], d));
        n->n++;
        return n;
ERROR:
        if(arr == NULL && n){
                tld_json_arr_free(n);
                return NULL;
        }
        return arr;
}

/* Used by TLD_JAUTO(): the type is guessed from the text (callers rely on
   TLD_JAUTO("k","0.2") producing a number). */
int tld__json_add_val(char *buf, int len, tld_json_val *val)
{
        tld_json_type type = TLD_JSON_STR;
        tld__json_detect_type(buf,len, &type);

        switch (type) {
        case TLD_JSON_DBL:
                val->type = TLD_JSON_DBL;
                TLD__RUN(tld__json_strtod(buf, &val->value.d_num));
                break;
        case TLD_JSON_INT:{
                long long x;
                errno = 0;
                x = strtoll(buf, NULL, 10);
                if(errno == ERANGE){
                        val->type = TLD_JSON_DBL;
                        TLD__RUN(tld__json_strtod(buf, &val->value.d_num));
                }else{
                        tld__json_val_set_int64(val, x);
                }
                break;
        }
        case TLD_JSON_BOOL_TRUE:
                val->type = TLD_JSON_BOOL_TRUE;
                val->value.b_num = 1;
                break;
        case TLD_JSON_BOOL_FALSE:
                val->type = TLD_JSON_BOOL_FALSE;
                val->value.b_num = 0;
                break;
        case TLD_JSON_STR:
                TLD__RUN(tld__json_val_set_str(val, buf, len));
                break;
        case TLD_JSON_ARR:
        case TLD_JSON_OBJ:
        case TLD_JSON_NULL:
                TLD__ERROR_MSG("This should never happen!!@");
                break;
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* Fill an empty (TLD_JSON_NULL) slot from a decoration of any kind. An object or
   array is attached, not copied. */
int tld__json_val_from_decoration(tld_json_val *v, tld_json_decoration *d)
{
        switch(d->type){
        case TLD__JVAL_AUTO:{
                char* s = (char*)d->value;
                TLD__RUN(tld__json_add_val(s, (int)strlen(s), v));
                break;
        }
        case TLD__JVAL_OBJ:
                v->type = TLD_JSON_OBJ;
                v->value.obj = (tld_json_obj*)d->value;
                break;
        case TLD__JVAL_ARR:
                v->type = TLD_JSON_ARR;
                v->value.arr = (tld_json_arr*)d->value;
                break;
        case TLD__JVAL_STR:{
                const char* s = (const char*)d->value;
                TLD__RUN(tld__json_val_set_str(v, s, (int)strlen(s)));
                break;
        }
        case TLD__JVAL_NUM:
                v->type = TLD_JSON_DBL;
                v->value.d_num = *(double*)d->value;
                break;
        case TLD__JVAL_INT:
                tld__json_val_set_int64(v, *(long*)d->value);
                break;
        case TLD__JVAL_BOOL:
                if(*(int*)d->value){
                        v->type = TLD_JSON_BOOL_TRUE;
                        v->value.b_num = 1;
                }else{
                        v->type = TLD_JSON_BOOL_FALSE;
                        v->value.b_num = 0;
                }
                break;
        case TLD__JVAL_NULL:
                v->type = TLD_JSON_NULL;
                break;
        default:
                TLD__ERROR_MSG("Unexpected decoration type %d", (int)d->type);
                break;
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* TLD_JSON_OBJECT / TLD_JSON_ARRAY back ends. They stop at the first entry that cannot be added and
 * return NULL: the TLD_JOBJ/TLD_JARR children of that entry and the later ones are freed, as is a
 * container created by the call; a caller-supplied container keeps the entries added
 * so far and stays the caller's. A TLD_JOBJ/TLD_JARR entry with a NULL value is such a failure
 * (a nested TLD_JSON_OBJECT / TLD_JSON_ARRAY returns NULL only when it failed). */
tld_json_obj *tld__json_obj_build(tld_json_obj *obj, tld_json_decoration *kvs, int count)
{
        tld_json_obj *in = obj;
        int i = 0;
        for (i = 0; i < count; i++) {
                int before = obj ? obj->n : 0;
                if(kvs[i].value == NULL){
                        if(kvs[i].type == TLD__JVAL_OBJ || kvs[i].type == TLD__JVAL_ARR){
                                TLD__ERROR_MSG("Entry %d holds no object or array (did a nested TLD_JSON_OBJECT / TLD_JSON_ARRAY fail?)", i + 1);
                        }
                        continue;
                }
                obj = tld__json_obj_add_entry(obj, &kvs[i]);
                if(obj == NULL || obj->n != before + 1){
                        TLD__ERROR_MSG("Could not add entry %d", i + 1);
                }
        }
        return obj;
ERROR:
        tld__json_free_unattached(kvs, i, count);
        if(in == NULL){
                tld_json_obj_free(obj);
        }
        return NULL;
}

tld_json_arr *tld__json_arr_build(tld_json_arr *arr, tld_json_decoration *kvs, int count)
{
        tld_json_arr *in = arr;
        int i = 0;
        for (i = 0; i < count; i++) {
                int before = arr ? arr->n : 0;
                if(kvs[i].value == NULL){
                        if(kvs[i].type == TLD__JVAL_OBJ || kvs[i].type == TLD__JVAL_ARR){
                                TLD__ERROR_MSG("Entry %d holds no object or array (did a nested TLD_JSON_OBJECT / TLD_JSON_ARRAY fail?)", i + 1);
                        }
                        continue;
                }
                arr = tld__json_arr_add_entry(arr, &kvs[i]);
                if(arr == NULL || arr->n != before + 1){
                        TLD__ERROR_MSG("Could not add entry %d", i + 1);
                }
        }
        return arr;
ERROR:
        tld__json_free_unattached(kvs, i, count);
        if(in == NULL){
                tld_json_arr_free(arr);
        }
        return NULL;
}

/* Write s as a quoted JSON string, escaping '"', '\\' and control
   characters. Well-formed UTF-8 is written unchanged; a byte that is not part of a
   well-formed sequence becomes \ufffd (U+FFFD), so the text is always valid JSON. */
int tld__json_dump_str(tld_strbuf *b, const uint8_t *s, int len)
{
        static const char hex[] = "0123456789abcdef";
        char* out = NULL;
        int o = 0;

        TLD__MMALLOC(out, (size_t)len * 6 + 3);
        out[o++] = '"';
        for(int i = 0; i < len; i++){
                uint8_t c = s[i];
                switch(c){
                case '"':  out[o++] = '\\'; out[o++] = '"';  break;
                case '\\': out[o++] = '\\'; out[o++] = '\\'; break;
                case '\n': out[o++] = '\\'; out[o++] = 'n';  break;
                case '\r': out[o++] = '\\'; out[o++] = 'r';  break;
                case '\t': out[o++] = '\\'; out[o++] = 't';  break;
                case '\b': out[o++] = '\\'; out[o++] = 'b';  break;
                case '\f': out[o++] = '\\'; out[o++] = 'f';  break;
                default:
                        if(c < 0x20){
                                out[o++] = '\\';
                                out[o++] = 'u';
                                out[o++] = '0';
                                out[o++] = '0';
                                out[o++] = hex[c >> 4];
                                out[o++] = hex[c & 0xF];
                        }else if(c < 0x80){
                                out[o++] = (char)c;
                        }else{
                                int n = tld__jp_utf8_len(s + i, len - i);
                                if(n){
                                        memcpy(out + o, s + i, (size_t) n);
                                        o += n;
                                        i += n - 1;
                                }else{
                                        memcpy(out + o, "\\ufffd", 6);
                                        o += 6;
                                }
                        }
                        break;
                }
        }
        out[o++] = '"';
        out[o] = 0;
        TLD__RUN(tld_strbuf_append(b, out));
        TLD__MFREE(out);
        return TLD_OK;
ERROR:
        if(out){
                TLD__MFREE(out);
        }
        return TLD_FAIL;
}

int tld__json_dump_val(tld_json_val *val, tld_strbuf *b)
{
        char buf[40];
        if(val->type == TLD_JSON_STR){
                if(val->value.str){
                        TLD__RUN(tld__json_dump_str(b, val->value.str->str, val->value.str->len));
                }else{
                        TLD__RUN(tld_strbuf_append(b, "null"));
                }
        }else if(val->type == TLD_JSON_INT) {
                snprintf(buf, sizeof(buf), "%d", val->value.i_num);
                TLD__RUN(tld_strbuf_append(b, buf));
        }else if(val->type == TLD_JSON_DBL){
                double d = val->value.d_num;
                if(!isfinite(d)){
                        /* inf / nan are not valid JSON */
                        TLD__RUN(tld_strbuf_append(b, "null"));
                }else{
                        TLD__RUN(tld__json_dtoa(d, buf, sizeof(buf)));
                        TLD__RUN(tld_strbuf_append(b, buf));
                }
        }else if(val->type == TLD_JSON_BOOL_TRUE){
                TLD__RUN(tld_strbuf_append(b, "true"));
        }else if(val->type == TLD_JSON_BOOL_FALSE){
                TLD__RUN(tld_strbuf_append(b, "false"));
        }else{
                TLD__RUN(tld_strbuf_append(b, "null"));
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld__json_add_indent(tld_strbuf *b, int indent)
{
        static const char spaces[] = "                                ";   /* 32 */
        const int n_spaces = (int) sizeof spaces - 1;
        while(indent > 0){
                int k = indent < n_spaces ? indent : n_spaces;
                TLD__RUN(tld_strbuf_append(b, spaces + n_spaces - k));
                indent -= k;
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* ------------------------------------------------------------------ */
/* Writer                                                              */
/* ------------------------------------------------------------------ */

/* One value of an object or array: nested containers recurse with the deeper indent
   (or stay compact), NULL containers are written as null. */
static int tld__json_dump_any(tld_json_val *v, tld_strbuf *b, int indent)
{
        if(v->type == TLD_JSON_ARR){
                if(v->value.arr){
                        TLD__RUN(tld_json_dump_arr(v->value.arr, b, indent));
                }else{
                        TLD__RUN(tld_strbuf_append(b, "null"));
                }
        }else if(v->type == TLD_JSON_OBJ){
                if(v->value.obj){
                        TLD__RUN(tld_json_dump(v->value.obj, b, indent));
                }else{
                        TLD__RUN(tld_strbuf_append(b, "null"));
                }
        }else{
                TLD__RUN(tld__json_dump_val(v, b));
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_json_dump(tld_json_obj *n, tld_strbuf *b,int indent)
{
        const int compact = indent < 0;
        const int inner = compact ? TLD_JSON_COMPACT : indent + 4;
        TLD__ASSERT(b != NULL, "No output buffer");
        if(n && n->top_level_arr && n->n == 1 && n->v[0]->type == TLD_JSON_ARR && n->v[0]->value.arr){
                /* a parsed top-level array goes back out as the array */
                return tld_json_dump_arr(n->v[0]->value.arr, b, indent);
        }
        if(n){
                TLD__RUN(tld_strbuf_append(b, compact ? "{" : "{\n"));
                for(int i = 0; i < n->n;i++){
                        TLD__RUN(tld__json_add_indent(b, inner));
                        TLD__RUN(tld__json_dump_str(b, n->key[i]->str, n->key[i]->len));
                        TLD__RUN(tld_strbuf_append(b, compact ? ":" : ": "));
                        TLD__RUN(tld__json_dump_any(n->v[i], b, inner));
                        if (i < n->n - 1) {
                                TLD__RUN(tld_strbuf_append(b, ","));
                        }
                        if(!compact){
                                TLD__RUN(tld_strbuf_append(b, "\n"));
                        }
                }
                TLD__RUN(tld__json_add_indent(b, indent));
                TLD__RUN(tld_strbuf_append(b, "}"));
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_json_dump_arr(tld_json_arr *n, tld_strbuf *b,int indent)
{
        const int compact = indent < 0;
        const int inner = compact ? TLD_JSON_COMPACT : indent + 4;
        TLD__ASSERT(b != NULL, "No output buffer");
        if(n){
                TLD__RUN(tld_strbuf_append(b, compact ? "[" : "[\n"));
                for (int i = 0; i < n->n; i++) {
                        TLD__RUN(tld__json_add_indent(b, inner));
                        TLD__RUN(tld__json_dump_any(n->v[i], b, inner));
                        if (i < n->n - 1) {
                                TLD__RUN(tld_strbuf_append(b, ","));
                        }
                        if(!compact){
                                TLD__RUN(tld_strbuf_append(b, "\n"));
                        }
                }
                TLD__RUN(tld__json_add_indent(b, indent));
                TLD__RUN(tld_strbuf_append(b, "]"));
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_json_obj_add(tld_json_obj **obj, tld_json_decoration entry)
{
        tld_json_obj *r = NULL;
        TLD__ASSERT(obj != NULL, "No object pointer");
        if(entry.value == NULL && (entry.type == TLD__JVAL_AUTO || entry.type == TLD__JVAL_STR)){
                return TLD_OK;      /* skipped, as in a build */
        }
        r = tld__json_obj_build(*obj, &entry, 1);
        if(r == NULL){
                TLD__ERROR_MSG("Could not add an entry to the object");
        }
        *obj = r;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_json_arr_add(tld_json_arr **arr, tld_json_decoration entry)
{
        tld_json_arr *r = NULL;
        TLD__ASSERT(arr != NULL, "No array pointer");
        if(entry.value == NULL && (entry.type == TLD__JVAL_AUTO || entry.type == TLD__JVAL_STR)){
                return TLD_OK;      /* skipped, as in a build */
        }
        r = tld__json_arr_build(*arr, &entry, 1);
        if(r == NULL){
                TLD__ERROR_MSG("Could not add a value to the array");
        }
        *arr = r;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

#undef TLD__JSON_MAX_DEPTH
#undef TLD__JSON_TOP_LEVEL_ARR

/* json: type guessing for unquoted text */

/* Guess the JSON type of an unquoted token (used by TLD_JAUTO()).
   The whole token must match: a number ([+-]digits[.digits][e[+-]digits],
   INT when there is no fraction or exponent) or one of
   true/True/TRUE/false/False/FALSE. Everything else, including the empty
   string, is a string. */
int tld__json_detect_type(char*s, int len, tld_json_type* type)
{
        int i = 0;
        int mant = 0;
        int is_int = 1;

        *type = TLD_JSON_STR;
        if(s == NULL || len <= 0){
                return TLD_OK;
        }

        if(len == 4 && (strncmp(s, "true", 4) == 0 ||
                        strncmp(s, "True", 4) == 0 ||
                        strncmp(s, "TRUE", 4) == 0)){
                *type = TLD_JSON_BOOL_TRUE;
                return TLD_OK;
        }
        if(len == 5 && (strncmp(s, "false", 5) == 0 ||
                        strncmp(s, "False", 5) == 0 ||
                        strncmp(s, "FALSE", 5) == 0)){
                *type = TLD_JSON_BOOL_FALSE;
                return TLD_OK;
        }

        if(s[i] == '+' || s[i] == '-'){
                i++;
        }
        while(i < len && s[i] >= '0' && s[i] <= '9'){
                i++;
                mant++;
        }
        if(i < len && s[i] == '.'){
                is_int = 0;
                i++;
                while(i < len && s[i] >= '0' && s[i] <= '9'){
                        i++;
                        mant++;
                }
        }
        if(!mant){
                return TLD_OK;
        }
        if(i < len && (s[i] == 'e' || s[i] == 'E')){
                int ex = 0;
                is_int = 0;
                i++;
                if(i < len && (s[i] == '+' || s[i] == '-')){
                        i++;
                }
                while(i < len && s[i] >= '0' && s[i] <= '9'){
                        i++;
                        ex++;
                }
                if(!ex){
                        return TLD_OK;
                }
        }
        if(i != len){
                return TLD_OK;
        }
        *type = is_int ? TLD_JSON_INT : TLD_JSON_DBL;
        return TLD_OK;
}

/* ---- template ---------------------------------------------------------------------- */

#define TLD__TEMPLATE_MAX_NAME 64
#define TLD__TEMPLATE_MAX_ERROR 256
#define TLD__TEMPLATE_MAX_IF_DEPTH 512

typedef enum {
        TLD__NODE_ROOT,
        TLD__NODE_TEXT,
        TLD__NODE_VARIABLE,
        TLD__NODE_IF,
        TLD__NODE_ELSE,
        TLD__NODE_ENDIF
} tld__template_node_type;

typedef struct tld__template_node {
        tld__template_node_type type;
        tld_strbuf *content;            /* text, or the name of a variable or IF */
        struct tld__template_node** children;
        int n;
        int n_alloc;
        struct tld__template_node* parent;
} tld__template_node;

/* input is the template text; a syntax error leaves its reason in error. */
typedef struct {
        const char *input;
        int position;
        char error[TLD__TEMPLATE_MAX_ERROR];
} tld__template_parser;

static  int tld__template_parse(tld__template_parser *parser, tld__template_node **node);
static  int tld__template_process(tld__template_node *node, tld_hash *hash, tld_strbuf* out);

static  int tld__template_get_vars(tld__template_node *node, tld_hash* h);
static  int tld__template_parse_text(tld__template_parser *parser, tld__template_node **node);
static  int tld__template_parse_tag(tld__template_parser *parser, tld__template_node **node);

static  int tld__template_node_add_child(tld__template_node *parent, tld__template_node *child);
static  int tld__template_node_create(tld__template_node **node, tld__template_node_type type, const char *content);
static  int tld__template_node_resize(tld__template_node *node);
static void tld__template_node_free(tld__template_node *node);

/* Parse the text in txt into a new tree in *root (nodes copy their text). A syntax
   error is printed with its reason. */
static int tld__template_parse_strbuf(tld_strbuf *txt, tld__template_node **root)
{
        tld__template_node* r = NULL;
        tld__template_parser parser = {TLD_STR(txt), 0, ""};
        if(tld__template_parse(&parser, &r) != TLD_OK){
                if(parser.error[0] != '\0'){
                        TLD__ERROR_MSG("Error parsing template: %s", parser.error);
                }
                TLD__ERROR_MSG("Could not parse the template");
        }
        *root = r;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld__template_process(tld__template_node *node, tld_hash *hash, tld_strbuf* out)
{
        switch(node->type){
        case TLD__NODE_ROOT:
                for(int i = 0; i < node->n; i++){
                        TLD__RUN(tld__template_process(node->children[i], hash, out));
                }
                break;

        case TLD__NODE_TEXT:
                TLD__RUN(tld_strbuf_append(out, TLD_STR(node->content)));
                break;

        case TLD__NODE_VARIABLE:
        {
                const char* replacement = NULL;
                /* an absent name gives no output */
                if(tld_hash_get(hash, TLD_STR(node->content), &replacement) == TLD_OK){
                        TLD__RUN(tld_strbuf_append(out, replacement));
                }
        }
        break;

        case TLD__NODE_IF:
        {
                const char* condition_value = NULL;

                tld_hash_get(hash, TLD_STR(node->content), &condition_value);
                int condition_met = (condition_value != NULL && strcmp(condition_value, "") != 0);

                if(condition_met){
                        for(int i = 0; i < node->n; i++){
                                TLD__RUN(tld__template_process(node->children[i], hash, out));
                        }
                }else if(node->parent != NULL){
                        /* The parser places an IF's own ELSE directly after
                           it among the parent's children. Only that ELSE
                           belongs to this IF; an ELSE further up belongs to
                           an enclosing IF. */
                        tld__template_node* parent = node->parent;
                        for(int i = 0; i < parent->n; i++){
                                if(parent->children[i] == node){
                                        if(i + 1 < parent->n && parent->children[i + 1]->type == TLD__NODE_ELSE){
                                                tld__template_node* else_node = parent->children[i + 1];
                                                for(int j = 0; j < else_node->n; j++){
                                                        TLD__RUN(tld__template_process(else_node->children[j], hash, out));
                                                }
                                        }
                                        break;
                                }
                        }
                }
        }
        break;

        case TLD__NODE_ELSE:
        case TLD__NODE_ENDIF:
                /* handled by the IF they belong to */
                break;
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

void tld__template_node_free(tld__template_node *node)
{
        if(node){
                tld_strbuf_free(node->content);
                for(int i = 0; i < node->n; i++){
                        tld__template_node_free(node->children[i]);
                }
                TLD__MFREE(node->children);
                TLD__MFREE(node);
        }
}

/* Build the tree: text and variables are children of the innermost open IF (or
   ELSE, or the root). A syntax error sets parser->error and returns TLD_FAIL, as does
   running out of memory (error left empty). */
int tld__template_parse(tld__template_parser *parser, tld__template_node **node)
{
        tld__template_node *root = NULL;
        tld__template_node *current = NULL;
        tld__template_node *child = NULL;
        tld__template_node** stack = NULL;
        int stack_top = 0;
        int stack_size = 10;
        TLD__MMALLOC(stack, sizeof(tld__template_node*) * stack_size);

        TLD__RUN(tld__template_node_create(&root, TLD__NODE_ROOT, NULL));
        current = root;

        while(parser->input[parser->position] != '\0'){
                int at = parser->position;
                if(strncmp(parser->input + parser->position, "{{", 2) != 0){
                        TLD__RUN(tld__template_parse_text(parser, &child));
                        TLD__RUN(tld__template_node_add_child(current, child));
                        child = NULL;
                        continue;
                }
                if(tld__template_parse_tag(parser, &child) != TLD_OK){
                        goto ERROR;
                }
                switch(child->type){
                case TLD__NODE_IF:
                        if(stack_top >= TLD__TEMPLATE_MAX_IF_DEPTH){
                                snprintf(parser->error, TLD__TEMPLATE_MAX_ERROR,
                                         "IF nesting deeper than %d at byte %d", TLD__TEMPLATE_MAX_IF_DEPTH, at);
                                goto ERROR;
                        }
                        if(stack_top >= stack_size){
                                stack_size = stack_size + stack_size / 2;
                                TLD__MREALLOC(stack, sizeof(tld__template_node*) * stack_size);
                        }
                        TLD__RUN(tld__template_node_add_child(current, child));
                        stack[stack_top++] = current;
                        current = child;
                        break;
                case TLD__NODE_ELSE:
                        if(stack_top == 0 || current->type != TLD__NODE_IF){
                                snprintf(parser->error, TLD__TEMPLATE_MAX_ERROR, "ELSE without matching IF at byte %d", at);
                                goto ERROR;
                        }
                        TLD__RUN(tld__template_node_add_child(stack[stack_top - 1], child));
                        current = child;
                        break;
                case TLD__NODE_ENDIF:
                        if(stack_top == 0){
                                snprintf(parser->error, TLD__TEMPLATE_MAX_ERROR, "ENDIF without matching IF at byte %d", at);
                                goto ERROR;
                        }
                        tld__template_node_free(child);
                        current = stack[--stack_top];
                        break;
                default:
                        TLD__RUN(tld__template_node_add_child(current, child));
                        break;
                }
                child = NULL;
        }
        if(stack_top > 0){
                snprintf(parser->error, TLD__TEMPLATE_MAX_ERROR, "IF without ENDIF (%d still open at the end)", stack_top);
                goto ERROR;
        }
        TLD__MFREE(stack);
        *node = root;
        return TLD_OK;
ERROR:
        tld__template_node_free(child);
        TLD__MFREE(stack);
        tld__template_node_free(root);
        return TLD_FAIL;
}

/* Make child the last child of parent. The parent owns it afterwards; if that
   fails, the caller still does. */
int tld__template_node_add_child(tld__template_node *parent, tld__template_node *child)
{
        if(parent->n == parent->n_alloc){
                TLD__RUN(tld__template_node_resize(parent));
        }
        parent->children[parent->n++] = child;
        child->parent = parent;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* Text up to the next {{ (or the end) as a new text node in *node. */
int tld__template_parse_text(tld__template_parser *parser, tld__template_node **node)
{
        tld__template_node *n = NULL;
        const char *start = parser->input + parser->position;
        int length = 0;
        while(start[length] != '\0' && (start[length] != '{' || start[length + 1] != '{')){
                length++;
        }
        TLD__RUN(tld__template_node_create(&n, TLD__NODE_TEXT, ""));
        TLD__RUN(tld_strbuf_append_n(n->content, start, (size_t) length));
        parser->position += length;
        *node = n;
        return TLD_OK;
ERROR:
        tld__template_node_free(n);
        return TLD_FAIL;
}

/* The {{...}} tag at the parser's position as a new node in *node. A malformed tag
   leaves its reason in parser->error. */
int tld__template_parse_tag(tld__template_parser *parser, tld__template_node **node)
{
        char tag[TLD__TEMPLATE_MAX_NAME];
        int at = parser->position;
        int i = 0;
        const char *p = parser->input + parser->position + 2;   /* after the {{ */

        while(!(p[0] == '}' && p[1] == '}')){
                if(p[0] == '\0'){
                        snprintf(parser->error, TLD__TEMPLATE_MAX_ERROR, "Tag at byte %d is not closed with }}", at);
                        return TLD_FAIL;
                }
                if(i == TLD__TEMPLATE_MAX_NAME - 1){
                        snprintf(parser->error, TLD__TEMPLATE_MAX_ERROR,
                                 "Tag at byte %d is longer than %d characters", at, TLD__TEMPLATE_MAX_NAME - 1);
                        return TLD_FAIL;
                }
                tag[i++] = *p++;
        }
        tag[i] = '\0';
        parser->position = (int) (p + 2 - parser->input);

        if(i == 0){
                snprintf(parser->error, TLD__TEMPLATE_MAX_ERROR, "Empty tag {{}} at byte %d", at);
                return TLD_FAIL;
        }
        if(strcmp(tag, "ELSE") == 0){
                return tld__template_node_create(node, TLD__NODE_ELSE, NULL);
        }
        if(strcmp(tag, "ENDIF") == 0){
                return tld__template_node_create(node, TLD__NODE_ENDIF, NULL);
        }
        if(strcmp(tag, "IF") == 0 || strcmp(tag, "IF ") == 0){
                snprintf(parser->error, TLD__TEMPLATE_MAX_ERROR, "IF without a name at byte %d", at);
                return TLD_FAIL;
        }
        if(strncmp(tag, "IF ", 3) == 0){
                return tld__template_node_create(node, TLD__NODE_IF, tag + 3);
        }
        return tld__template_node_create(node, TLD__NODE_VARIABLE, tag);
}

int tld__template_node_create(tld__template_node **node, tld__template_node_type type, const char *content)
{
        tld__template_node* n = NULL;
        TLD__MMALLOC(n, sizeof(tld__template_node));      /* zeroed: no children, no content */
        n->type = type;
        if(content){
                TLD__RUN(tld_strbuf_alloc(&n->content, 16));
                TLD__RUN(tld_strbuf_append(n->content, content));
        }
        *node = n;
        return TLD_OK;
ERROR:
        tld__template_node_free(n);
        return TLD_FAIL;
}

/* Room for more children: 4 at first, then half as many again. n_alloc changes only
   once the memory is there. */
int tld__template_node_resize(tld__template_node *node)
{
        int new_size = node->n_alloc ? node->n_alloc + node->n_alloc / 2 : 4;
        TLD__MREALLOC(node->children, sizeof(tld__template_node*) * new_size);
        node->n_alloc = new_size;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_template_apply(tld_strbuf *txt, tld_hash *hash)
{
        tld__template_node* root = NULL;
        tld_strbuf* out = NULL;
        TLD__ASSERT(txt != NULL, "No template text");
        TLD__ASSERT(hash != NULL, "No map");

        TLD__RUN(tld__template_parse_strbuf(txt, &root));
        TLD__RUN(tld_strbuf_alloc(&out, 256));
        TLD__RUN(tld__template_process(root, hash, out));
        TLD__RUN(tld_strbuf_copy(txt, out));

        tld__template_node_free(root);
        tld_strbuf_free(out);
        return TLD_OK;
ERROR:
        tld_strbuf_free(out);
        tld__template_node_free(root);
        return TLD_FAIL;
}

int tld__template_get_vars(tld__template_node *node, tld_hash* h)
{
        if(node->type == TLD__NODE_VARIABLE || node->type == TLD__NODE_IF){
                TLD__RUN(tld_hash_add(&h, TLD_STR(node->content), TLD_STR(node->content)));
        }
        for(int i = 0; i < node->n; i++){
                TLD__RUN(tld__template_get_vars(node->children[i], h));
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_template_vars(tld_strbuf *txt, tld_hash **hash)
{
        tld_hash* h = NULL;
        tld__template_node* root = NULL;
        TLD__ASSERT(txt != NULL, "No template text");
        TLD__ASSERT(hash != NULL, "No output pointer");

        TLD__RUN(tld__template_parse_strbuf(txt, &root));
        TLD__RUN(tld_hash_alloc(&h,1024));
        TLD__RUN(tld__template_get_vars(root, h));

        tld__template_node_free(root);
        *hash = h;
        return TLD_OK;
ERROR:
        tld_hash_free(h);
        tld__template_node_free(root);
        return TLD_FAIL;
}

#undef TLD__TEMPLATE_MAX_ERROR
#undef TLD__TEMPLATE_MAX_IF_DEPTH
#undef TLD__TEMPLATE_MAX_NAME

/* ---- ai ---------------------------------------------------------------------------- */

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

#define AI__REPROBE 5.0          /* seconds between probes while the server is down */
#define AI__CONNECT_MAX 5.0      /* connect timeout cap, seconds */
#define AI__IDLE_MAX 5.0         /* an idle connection older than this is not used again, seconds */
#define AI__MAX_BODY (512 << 20) /* largest reply accepted, bytes */

/* ai: status and per-thread results */

static _Thread_local int ai__t_st;
static _Thread_local char ai__t_err[512];
static _Thread_local ai_info ai__t_last;

static void ai__begin(void) {
    ai__t_st = AI_OK;
    ai__t_err[0] = 0;
}

static int ai__fail(int st, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(ai__t_err, sizeof ai__t_err, fmt, ap);
    va_end(ap);
    ai__t_st = st;
    return -1;
}

static int ai__nomem(void) { return ai__fail(AI_ENOMEM, "out of memory"); }

const char *ai_error(void) { return ai__t_err; }
int ai_status(void) { return ai__t_st; }
const ai_info *ai_last(void) { return &ai__t_last; }

int ai__set_error(int status, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(ai__t_err, sizeof ai__t_err, fmt, ap);
    va_end(ap);
    ai__t_st = status;
    return -1;
}

static double ai__now(void) {
#ifdef CLOCK_MONOTONIC
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0)
        return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
#endif
    struct timespec t;
    if (timespec_get(&t, TIME_UTC) != TIME_UTC) return (double)time(NULL);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}


static char *ai__vfmt(const char *fmt, va_list ap) {
    va_list cp;
    va_copy(cp, ap);
    int n = vsnprintf(NULL, 0, fmt, cp);
    va_end(cp);
    if (n < 0) {
        ai__fail(AI_EARG, "bad format string");
        return NULL;
    }
    char *s = malloc((size_t)n + 1);
    if (!s) {
        ai__nomem();
        return NULL;
    }
    vsnprintf(s, (size_t)n + 1, fmt, ap);
    return s;
}

/* FNV-1a 64 over a NUL-terminated part; a zero byte separates parts. */
static uint64_t ai__fnv(uint64_t h, const char *s) {
    for (; *s; s++) {
        h ^= (unsigned char)*s;
        h *= 1099511628211ULL;
    }
    return h * 1099511628211ULL; /* the separator: h ^= 0, then multiply */
}
#define AI__FNV0 1469598103934665603ULL
#define AI__KEEP_WARN 100000 /* kept results before the one-time warning */

/* ai: arena: every string and vector handed to the caller lives here */

static pthread_mutex_t ai__mem_mu = PTHREAD_MUTEX_INITIALIZER;
static void **ai__arena;
static size_t ai__arena_n, ai__arena_cap;
static pthread_once_t ai__exit_once = PTHREAD_ONCE_INIT;
static void ai__shutdown(void);
static void ai__exit_register(void) { atexit(ai__shutdown); }

/* Takes ownership of p. On failure frees p and returns NULL (AI_ENOMEM). */
static void *ai__keep(void *p) {
    if (!p) return NULL;
    pthread_once(&ai__exit_once, ai__exit_register);
    pthread_mutex_lock(&ai__mem_mu);
    if (ai__arena_n == ai__arena_cap) {
        size_t cap = ai__arena_cap ? 2 * ai__arena_cap : 64;
        void **a = realloc(ai__arena, cap * sizeof *a);
        if (!a) {
            pthread_mutex_unlock(&ai__mem_mu);
            free(p);
            ai__nomem();
            return NULL;
        }
        ai__arena = a;
        ai__arena_cap = cap;
    }
    ai__arena[ai__arena_n++] = p;
    int warn = ai__arena_n == AI__KEEP_WARN;
    pthread_mutex_unlock(&ai__mem_mu);
    if (warn)
        tld_warn("ai: %d results are kept in memory; call ai_reset() when they "
                    "are no longer needed (see MEMORY in tld.h)",
                    AI__KEEP_WARN);
    return p;
}

static char *ai__kdup(const char *s) {
    if (!s) return NULL;
    char *d = strdup(s);
    if (!d) {
        ai__nomem();
        return NULL;
    }
    return ai__keep(d);
}

void ai_reset(void) {
    pthread_mutex_lock(&ai__mem_mu);
    for (size_t i = 0; i < ai__arena_n; i++) free(ai__arena[i]);
    ai__arena_n = 0;
    pthread_mutex_unlock(&ai__mem_mu);
}

const char *(ai_fmt)(const char *fmt, ...) {
    ai__begin();
    if (!fmt) {
        ai__fail(AI_EARG, "ai_fmt: NULL format");
        return NULL;
    }
    va_list ap;
    va_start(ap, fmt);
    char *s = ai__vfmt(fmt, ap);
    va_end(ap);
    return ai__keep(s);
}

/* ai: JSON helpers on top of tld_json */
/* tld.h adds one entry at a time and checks each add (json_*_add_multiple return
 * NULL on failure and free the entry's object or array). */

static void ai__drop(tld_json_decoration d) {
    if (!d.value) return;
    if (d.type == TLD__JVAL_OBJ) tld_json_obj_free((tld_json_obj *)d.value);
    if (d.type == TLD__JVAL_ARR) tld_json_arr_free((tld_json_arr *)d.value);
}

/* Add d to *o (created if NULL). A NULL value is skipped (also a NULL object or array,
 * unlike tld_json_obj_add). Ownership of an object or array value passes to *o, also on
 * failure, when tld frees it (*o is then unchanged: NULL, or the caller's object without
 * the child). */
static int ai__put(tld_json_obj **o, tld_json_decoration d) {
    if (!d.value) return 0;
    return tld_json_obj_add(o, d) == TLD_OK ? 0 : ai__nomem();
}

static int ai__push(tld_json_arr **a, tld_json_decoration d) {
    if (!d.value) return 0;
    return tld_json_arr_add(a, d) == TLD_OK ? 0 : ai__nomem();
}

/* d into the object *jo, or into the array *ja when jo is NULL. A TLD_JNUM, TLD_JINT or
 * TLD_JBOOL points at a value that lives only until the end of the block it is written
 * in, so it is written in the call itself and never kept in a variable. */
static int ai__add(tld_json_obj **jo, tld_json_arr **ja, tld_json_decoration d) {
    return jo ? ai__put(jo, d) : ai__push(ja, d);
}

/* JSON text of o (or {} for NULL) in a new strbuf: compact, or indented when pretty. */
static int ai__dump(tld_json_obj *o, tld_strbuf **out, int pretty) {
    tld_strbuf *b = NULL;
    if (tld_strbuf_alloc(&b, 1024) != TLD_OK) return ai__nomem();
    if (o) {
        if (tld_json_dump(o, b, pretty ? 0 : TLD_JSON_COMPACT) != TLD_OK) {
            tld_strbuf_free(b);
            return ai__nomem();
        }
    } else if (tld_strbuf_append(b, "{}") != TLD_OK) {
        tld_strbuf_free(b);
        return ai__nomem();
    }
    *out = b;
    return 0;
}

/* Parse the n bytes at s, which must hold a JSON object. 0, -1 when it does not, or the
 * AI_ENOMEM status. */
static int ai__parse_n(const char *s, size_t n, tld_json_obj **out) {
    size_t i = 0;
    while (i < n && (s[i] == ' ' || s[i] == '\n' || s[i] == '\r' || s[i] == '\t')) i++;
    if (i == n || s[i] != '{') return -1;
    *out = NULL;
    errno = 0;
    if (tld_json_parse_n(s, n, out) == TLD_OK && *out) return 0;
    /* a failed malloc sets ENOMEM and nothing else in the parser does: out of memory is
       not "not JSON" */
    if (errno == ENOMEM) return ai__nomem();
    return -1;
}

static int ai__parse_buf(tld_strbuf *b, tld_json_obj **out) {
    return ai__parse_n(TLD_STR(b), (size_t)b->len, out);
}

static int ai__parse(const char *s, tld_json_obj **out) {
    size_t n = strlen(s);
    if (n > (size_t)AI__MAX_BODY) return -1;
    return ai__parse_n(s, n, out);
}

/* The value of key in o (a direct member, not a path), or NULL. */
static tld_json_val *ai__jfind(const tld_json_obj *o, const char *key) {
    for (int i = 0; o && i < o->n; i++)
        if (!strcmp(TLD_STR(o->key[i]), key)) return o->v[i];
    return NULL;
}

static const char *ai__jstr(const tld_json_obj *o, const char *key) {
    tld_json_val *v = ai__jfind(o, key);
    return v && v->type == TLD_JSON_STR && v->value.str ? TLD_STR(v->value.str) : NULL;
}

static const char *ai__str(tld_json_obj *o, const char *path) {
    const char *s = NULL;
    return tld_json_get_str(o, path, &s) == TLD_OK ? s : NULL;
}

static double ai__num(tld_json_obj *o, const char *path, double dflt) {
    double d;
    return tld_json_get_num(o, path, &d) == TLD_OK ? d : dflt;
}

static long ai__long(tld_json_obj *o, const char *path) {
    int64_t v;
    return tld_json_get_int(o, path, &v) == TLD_OK && v >= 0 && v <= 0x7fffffffL ? (long)v : 0;
}

/* ai: what requests use, for ai_last() and ai_total() */

/* The token counts and the cost in r, a reply of ep, into *l. */
static void ai__usage(const char *ep, tld_json_obj *r, ai_info *l) {
    int decision = !strcmp(ep, "/v1/systemone");
    double cost = ai__num(r, "usage.cost_usd", -1);
    l->prompt_tokens = ai__long(r, decision ? "usage.input_tokens" : "prompt_eval_count");
    if (strcmp(ep, "/api/embed"))
        l->output_tokens = ai__long(r, decision ? "usage.output_tokens" : "eval_count");
    l->cache_read_tokens = ai__long(r, "usage.cache_read_tokens");
    l->cache_write_tokens = ai__long(r, "usage.cache_write_tokens");
    l->cost = cost >= 0 && isfinite(cost) ? AI_F(cost) : (ai_f){0, 0};
}

static pthread_mutex_t ai__total_mu = PTHREAD_MUTEX_INITIALIZER;
static ai_totals ai__totals;

/* Count one request that used *l. ok: it got a reply; paid: it went to a backend, so that a
 * cost that is not known is worth a note. */
static void ai__count(const ai_info *l, int ok, int paid) {
    pthread_mutex_lock(&ai__total_mu);
    ai_totals *t = &ai__totals;
    t->requests++;
    t->failed += !ok;
    t->prompt_tokens += l->prompt_tokens;
    t->output_tokens += l->output_tokens;
    t->cache_read_tokens += l->cache_read_tokens;
    t->cache_write_tokens += l->cache_write_tokens;
    if (l->cost.set) t->cost += l->cost.v;
    else if (paid && (ok || l->prompt_tokens || l->output_tokens)) t->unpriced++;
    pthread_mutex_unlock(&ai__total_mu);
}

static void ai__count_replay(void) {
    pthread_mutex_lock(&ai__total_mu);
    ai__totals.replays++;
    pthread_mutex_unlock(&ai__total_mu);
}

ai_totals ai_total(void) {
    pthread_mutex_lock(&ai__total_mu);
    ai_totals t = ai__totals;
    pthread_mutex_unlock(&ai__total_mu);
    return t;
}

void ai_total_reset(void) {
    pthread_mutex_lock(&ai__total_mu);
    ai__totals = (ai_totals){0};
    pthread_mutex_unlock(&ai__total_mu);
}

/* ai: configuration */
/* Every setting is resolved in ai__resolve(), highest first: per-call options (merged
 * in ai__merge, at the call), the environment (read once, at first use), the values
 * set with ai_defaults(), the built-in defaults. The result is an immutable ai__conf.
 * Each public call holds a reference to the one in force when it started, so
 * ai_defaults() never changes a call in flight; a replaced ai__conf is freed when its
 * last reference goes. One mutex, ai__cfg_mu, guards all of it. */

enum { AI__S_HOST, AI__S_LLM, AI__S_DECIDER, AI__S_EMBEDDER, AI__S_DB, AI__S_REVIEWS,
       AI__S_NUM_CTX, AI__S_TIMEOUT, AI__S_FRESH, AI__S_DIMS };
#define AI__NSTR 6 /* string settings come first */
#define AI__NNUM 4 /* then the numbers */
static const char *const ai__s_name[AI__NSTR + AI__NNUM] = {
    "host", "llm", "decider", "embedder", "db", "reviews", "num_ctx", "timeout",
    "fresh", "embed_dimensions"};
static const char *const ai__s_builtin[AI__NSTR] = {
    "http://localhost:11434", "inkling-2-mini:latest", "autotrust-jev:latest",
    "embeddinggemma-2:latest", "off", "ai-reviews"};

/* One layer of settings. Strings are owned; NULL / .set == 0 = not set here. */
typedef struct {
    char *str[AI__NSTR];
    ai_f num[AI__NNUM]; /* num_ctx, timeout, fresh, embed_dimensions */
    ai_opts *opts;      /* deep copy (defaults layer only) */
    ai_send_fn send;    /* defaults layer only: there is no environment variable */
    void *send_arg;     /* the caller's, not copied */
} ai__layer;

typedef struct ai__conf {
    int refs;            /* calls using it */
    char *str[AI__NSTR]; /* resolved values, owned */
    long num_ctx;        /* 0 = not sent */
    double timeout;
    int fresh;
    long dims;           /* default embedding dimensions, 0 = not sent */
    ai_opts *opts;       /* the defaults' per-call options (deep copy), or NULL */
    ai_send_fn send;     /* answers in place of the server at host, or NULL */
    void *send_arg;
    /* TLD_AI_HOST taken apart */
    char name[256], port[16], authority[300], base[256];
    int https, bad_host, cache_on;
} ai__conf;
#define AI__HOST(c) ((c)->str[AI__S_HOST])
#define AI__WHERE(c) ((c)->send ? "in-process" : AI__HOST(c)) /* who answers, for ai_last() */

static pthread_mutex_t ai__cfg_mu = PTHREAD_MUTEX_INITIALIZER;
static ai__layer ai__env_layer;
static ai__conf *ai__conf_cur;        /* NULL after the exit cleanup */
static _Thread_local ai__conf *ai__c; /* the settings of this thread's call */
static _Thread_local int ai__depth;

static pthread_once_t ai__once = PTHREAD_ONCE_INIT;
static int ai__init_st;

/* Bounded copy that may truncate (no snprintf, so no truncation warnings). */
static void ai__setstr(char *dst, size_t n, const char *s) {
    size_t k = strlen(s);
    if (k >= n) k = n - 1;
    memcpy(dst, s, k);
    dst[k] = 0;
}

/* ai: deep copies and field-by-field merges of ai_opts */

static void ai__strv_free(char **v) {
    for (char **p = v; p && *p; p++) free(*p);
    free(v);
}

static int ai__strv_dup(const char *const *v, const char *const **out) {
    *out = NULL;
    if (!v) return 0;
    size_t n = 0;
    while (v[n]) n++;
    char **d = calloc(n + 1, sizeof *d);
    if (!d) return -1;
    for (size_t i = 0; i < n; i++)
        if (!(d[i] = strdup(v[i]))) {
            ai__strv_free(d);
            return -1;
        }
    *out = (const char *const *)d;
    return 0;
}

static void ai__opts_free(ai_opts *o) {
    if (!o) return;
    free((char *)o->system);
    free((char *)o->think);
    free((char *)o->keep_alive);
    free((char *)o->extra_options);
    free((char *)o->prompt_cache);
    ai__strv_free((char **)o->stop);
    ai__strv_free((char **)o->images);
    free(o);
}

/* Deep copy; .model is dropped (model defaults are llm, decider and embedder). */
static ai_opts *ai__opts_dup(const ai_opts *s) {
    ai_opts *o = calloc(1, sizeof *o);
    if (!o) return NULL;
    *o = *s;
    o->model = o->system = o->think = o->keep_alive = o->extra_options = o->prompt_cache = NULL;
    o->stop = o->images = NULL;
    if ((s->system && !(o->system = strdup(s->system))) ||
        (s->think && !(o->think = strdup(s->think))) ||
        (s->keep_alive && !(o->keep_alive = strdup(s->keep_alive))) ||
        (s->extra_options && !(o->extra_options = strdup(s->extra_options))) ||
        (s->prompt_cache && !(o->prompt_cache = strdup(s->prompt_cache))) ||
        ai__strv_dup(s->stop, &o->stop) || ai__strv_dup(s->images, &o->images)) {
        ai__opts_free(o);
        return NULL;
    }
    return o;
}

/* out = hi where hi sets a field, else lo. A field is set when its ai_f/ai_i has
 * .set, a pointer is non-NULL, an int is non-zero. lo's model and num_ctx are never
 * taken: the model defaults are per endpoint and num_ctx has its own chain. */
static void ai__merge(const ai_opts *hi, const ai_opts *lo, ai_opts *out) {
    static const ai_opts none;
    if (!hi) hi = &none;
    if (!lo) lo = &none;
    *out = *hi;
#define AI__M(f) if (!hi->f) out->f = lo->f
#define AI__MS(f) if (!hi->f.set) out->f = lo->f
    AI__M(system); AI__M(stop); AI__M(think); AI__M(keep_alive); AI__M(images);
    AI__M(extra_options); AI__M(prompt_cache); AI__M(no_truncate); AI__M(retries); AI__M(fresh);
    AI__MS(temperature); AI__MS(top_p); AI__MS(min_p); AI__MS(top_k); AI__MS(seed);
    AI__MS(num_predict); AI__MS(dimensions); AI__MS(max_retries);
#undef AI__M
#undef AI__MS
}

/* ai: layers */

static void ai__layer_free(ai__layer *l) {
    for (int i = 0; i < AI__NSTR; i++) free(l->str[i]);
    ai__opts_free(l->opts);
    memset(l, 0, sizeof *l);
}

static void ai__env_ignored(const char *name, const char *v, const char *want) {
    tld_warn("ai: ignoring %s=%.400s: expected %s", name, v, want);
}


/* The environment, read once. Values that do not parse are ignored with a warning. */
static int ai__env_read(ai__layer *l) {
    static const char *const names[AI__NSTR + 3] = {
        "TLD_AI_HOST", "TLD_AI_LLM", "TLD_AI_DECIDER", "TLD_AI_EMBEDDER", "TLD_AI_DB", "TLD_AI_REVIEWS",
        "TLD_AI_NUM_CTX", "TLD_AI_TIMEOUT", "TLD_AI_FRESH"};
    static const char *const yes[] = {"1", "true", "yes", "on"}, *const no[] = {"0", "false",
                                                                              "no", "off"};
    memset(l, 0, sizeof *l);
    for (int i = 0; i < AI__NSTR + 3; i++) {
        const char *v = getenv(names[i]);
        if (!v || !*v) continue;
        if (i < AI__NSTR) {
            if (!(l->str[i] = strdup(v))) return -1;
            continue;
        }
        ai_f *n = &l->num[i - AI__NSTR];
        if (i == AI__S_FRESH) {
            for (int k = 0; k < 4; k++) {
                if (!strcasecmp(v, yes[k])) *n = AI_F(1);
                if (!strcasecmp(v, no[k])) *n = AI_F(0);
            }
            if (!n->set) ai__env_ignored(names[i], v, "1/0, true/false, yes/no or on/off");
            continue;
        }
        char *end = NULL;
        errno = 0;
        long d = strtol(v, &end, 10);
        if (end != v && !*end && !errno && d > 0)
            *n = AI_F((double)d);
        else
            ai__env_ignored(names[i], v, "a positive integer");
    }
    return 0;
}

static void ai__conf_host(ai__conf *c) {
    char *h = c->str[AI__S_HOST];
    size_t n = strlen(h);
    while (n > 0 && h[n - 1] == '/') h[--n] = 0;
    const char *p = h;
    if (!strncmp(p, "https://", 8)) {
        c->https = 1;
        return;
    }
    if (!strncmp(p, "http://", 7))
        p += 7;
    else if (strstr(p, "://")) {
        c->bad_host = 1;
        return;
    }
    const char *slash = strchr(p, '/');
    size_t alen = slash ? (size_t)(slash - p) : strlen(p);
    if (alen == 0 || alen >= sizeof c->authority) {
        c->bad_host = 1;
        return;
    }
    if (slash && strlen(slash) >= sizeof c->base) {
        c->bad_host = 1;
        return;
    }
    memcpy(c->authority, p, alen);
    c->authority[alen] = 0;
    ai__setstr(c->base, sizeof c->base, slash ? slash : "");
    const char *a = c->authority, *port = NULL;
    size_t hl;
    if (a[0] == '[') { /* [::1]:11434 */
        const char *e = strchr(a, ']');
        if (!e) {
            c->bad_host = 1;
            return;
        }
        hl = (size_t)(e - a - 1);
        if (hl >= sizeof c->name) {
            c->bad_host = 1;
            return;
        }
        memcpy(c->name, a + 1, hl);
        if (e[1] == ':') port = e + 2;
    } else {
        const char *col = strrchr(a, ':');
        hl = col ? (size_t)(col - a) : strlen(a);
        if (hl >= sizeof c->name) {
            c->bad_host = 1;
            return;
        }
        memcpy(c->name, a, hl);
        if (col) port = col + 1;
    }
    if (port && strlen(port) >= sizeof c->port) {
        c->bad_host = 1;
        return;
    }
    ai__setstr(c->port, sizeof c->port, port && *port ? port : "11434");
    if (!c->name[0]) c->bad_host = 1;
}

static void ai__conf_free(ai__conf *c) {
    if (!c) return;
    for (int i = 0; i < AI__NSTR; i++) free(c->str[i]);
    ai__opts_free(c->opts);
    free(c);
}

/* THE resolver: every process-level setting comes from here. def may be NULL. */
static ai__conf *ai__resolve(const ai__layer *env, const ai__layer *def) {
    static const ai__layer none;
    static const double builtin_num[AI__NNUM] = {0, 300, 0, 0};
    if (!def) def = &none;
    ai__conf *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    for (int i = 0; i < AI__NSTR; i++) {
        const char *v = env->str[i] ? env->str[i] : def->str[i] ? def->str[i]
                                                                 : ai__s_builtin[i];
        if (!(c->str[i] = strdup(v))) {
            ai__conf_free(c);
            return NULL;
        }
    }
    double num[AI__NNUM];
    for (int i = 0; i < AI__NNUM; i++) {
        const ai_f *e = &env->num[i], *d = &def->num[i];
        num[i] = e->set ? e->v : d->set ? d->v : builtin_num[i];
    }
    /* TLD_AI_NUM_CTX > config.num_ctx > config.opts->num_ctx */
    if (!env->num[0].set && !def->num[0].set && def->opts && def->opts->num_ctx.set &&
        def->opts->num_ctx.v > 0)
        num[0] = (double)def->opts->num_ctx.v;
    c->num_ctx = (long)num[0];
    c->timeout = num[1];
    c->fresh = num[2] != 0;
    c->dims = (long)num[3];
    c->send = def->send;
    c->send_arg = def->send_arg;
    if (def->opts && !(c->opts = ai__opts_dup(def->opts))) {
        ai__conf_free(c);
        return NULL;
    }
    ai__conf_host(c);
    c->cache_on = strcmp(c->str[AI__S_DB], "off") != 0;
    return c;
}

static void ai__init_once(void) {
    pthread_once(&ai__exit_once, ai__exit_register);
    if (ai__env_read(&ai__env_layer) || !(ai__conf_cur = ai__resolve(&ai__env_layer, NULL)))
        ai__init_st = AI_ENOMEM;
}

static int ai__init(void) {
    pthread_once(&ai__once, ai__init_once);
    if (ai__init_st) return ai__nomem();
    return 0;
}

static int ai__gone(void) {
    return ai__fail(AI_EARG, "tld.h was already shut down (called after exit cleanup)");
}

/* Every public call that uses settings runs between ai__enter and ai__leave. */
static int ai__enter(void) {
    if (ai__init()) return -1;
    if (ai__depth == 0) {
        pthread_mutex_lock(&ai__cfg_mu);
        ai__c = ai__conf_cur;
        if (ai__c) ai__c->refs++;
        pthread_mutex_unlock(&ai__cfg_mu);
        if (!ai__c) return ai__gone();
    }
    ai__depth++;
    return 0;
}

static void ai__leave(void) {
    if (--ai__depth == 0) {
        pthread_mutex_lock(&ai__cfg_mu);
        if (--ai__c->refs == 0 && ai__c != ai__conf_cur) ai__conf_free(ai__c);
        pthread_mutex_unlock(&ai__cfg_mu);
        ai__c = NULL;
    }
}

static int ai__valid_config(const ai_config *c) {
    if (c->host && strncmp(c->host, "http://", 7))
        return ai__fail(AI_EHTTP, "ai_defaults: host %s must start with http:// (tld.h "
                        "talks plain http to the local server)", c->host);
    const char *s[AI__NSTR] = {c->host, c->llm, c->decider, c->embedder, c->db, c->reviews};
    for (int i = 0; i < AI__NSTR; i++)
        if (s[i] && (!*s[i] || (i == AI__S_HOST && !s[i][7])))
            return ai__fail(AI_EARG, "ai_defaults: %s is empty", ai__s_name[i]);
    const ai_i *n[AI__NNUM] = {&c->num_ctx, &c->timeout, &c->fresh, &c->embed_dimensions};
    for (int i = 0; i < AI__NNUM; i++) {
        if (!n[i]->set) continue;
        int flag = i == 2;
        if (flag ? (n[i]->v != 0 && n[i]->v != 1) : n[i]->v <= 0)
            return ai__fail(AI_EARG, "ai_defaults: %s = %ld is invalid (%s)",
                            ai__s_name[AI__NSTR + i], n[i]->v, flag ? "0 or 1" : "must be > 0");
    }
    return 0;
}

/* The defaults layer for c: its strings and .opts copied, its numbers taken. */
static int ai__layer_from(const ai_config *c, ai__layer *l) {
    memset(l, 0, sizeof *l);
    const char *s[AI__NSTR] = {c->host, c->llm, c->decider, c->embedder, c->db, c->reviews};
    const ai_i *n[AI__NNUM] = {&c->num_ctx, &c->timeout, &c->fresh, &c->embed_dimensions};
    for (int i = 0; i < AI__NSTR; i++)
        if (s[i] && !(l->str[i] = strdup(s[i]))) goto nomem;
    for (int i = 0; i < AI__NNUM; i++)
        if (n[i]->set) l->num[i] = AI_F((double)n[i]->v);
    l->send = c->send;
    l->send_arg = c->send_arg;
    if (c->opts && !(l->opts = ai__opts_dup(c->opts))) goto nomem;
    return 0;
nomem:
    ai__layer_free(l);
    return ai__nomem();
}

int ai_defaults(const ai_config *c) {
    ai__begin();
    if (ai__init() || (c && ai__valid_config(c))) return TLD_FAIL;
    ai__layer l = {0};
    if (c && ai__layer_from(c, &l)) return TLD_FAIL;
    pthread_mutex_lock(&ai__cfg_mu);
    ai__conf *nc = NULL;
    int rc = 0;
    if (!ai__conf_cur)
        rc = ai__gone();
    else if (!(nc = ai__resolve(&ai__env_layer, &l)))
        rc = ai__nomem();
    else {
        ai__conf *old = ai__conf_cur;
        ai__conf_cur = nc;
        if (old->refs == 0) ai__conf_free(old);
    }
    pthread_mutex_unlock(&ai__cfg_mu);
    ai__layer_free(&l);
    return rc ? TLD_FAIL : TLD_OK;
}

/* ai: backends: who answers the requests for a model */

/* Who answers the requests of one public call: looked up once, at its start, so that all its
 * attempts go to the same function. */
typedef struct {
    char name[32];   /* a backend's name; "" for the server and .send */
    ai_send_fn send; /* NULL: the server at host */
    void *arg;
    int failed;      /* the last request got no reply (set by ai__call) */
} ai__backend;

#define AI__NBACKENDS 16
static ai__backend ai__backends[AI__NBACKENDS]; /* guarded by ai__cfg_mu */
static int ai__nbackends;

int ai_backend(const char *name, ai_send_fn send, void *arg) {
    ai__begin();
    size_t n = name ? strspn(name, "abcdefghijklmnopqrstuvwxyz0123456789_-") : 0;
    if (!n || name[n] || n >= sizeof ai__backends[0].name) {
        ai__fail(AI_EARG, "ai_backend: bad name '%.40s' (1 to 31 characters a-z, 0-9, '_', '-')",
                 name ? name : "(null)");
        return TLD_FAIL;
    }
    int rc = TLD_OK, i = 0;
    pthread_mutex_lock(&ai__cfg_mu);
    while (i < ai__nbackends && strcmp(ai__backends[i].name, name)) i++;
    if (!send) {
        if (i < ai__nbackends) ai__backends[i] = ai__backends[--ai__nbackends];
    } else if (i == AI__NBACKENDS) {
        ai__fail(AI_EARG, "ai_backend: %s is one too many (at most %d)", name, AI__NBACKENDS);
        rc = TLD_FAIL;
    } else {
        ai__backends[i] = (ai__backend){.send = send, .arg = arg};
        memcpy(ai__backends[i].name, name, n + 1);
        if (i == ai__nbackends) ai__nbackends++;
    }
    pthread_mutex_unlock(&ai__cfg_mu);
    return rc;
}

/* Who answers for model, into *be; 1 when it is a backend. Between ai__enter and ai__leave. */
static int ai__route(const char *model, ai__backend *be) {
    size_t n = strcspn(model, "/");
    *be = (ai__backend){.send = ai__c->send, .arg = ai__c->send_arg};
    if (!model[n]) return 0;
    pthread_mutex_lock(&ai__cfg_mu);
    for (int i = 0; i < ai__nbackends; i++)
        if (strlen(ai__backends[i].name) == n && !memcmp(ai__backends[i].name, model, n)) *be = ai__backends[i];
    pthread_mutex_unlock(&ai__cfg_mu);
    return be->name[0] != 0;
}

/* The settings of one call to an LLM: the options call over the defaults' into *o, who answers
 * into *be. Returns the model: model (a conversation's) or else o's or else the default. */
static const char *ai__llm(const ai_opts *call, const char *model, ai_opts *o, ai__backend *be) {
    ai__merge(call, ai__c->opts, o);
    if (!model) model = o->model ? o->model : ai__c->str[AI__S_LLM];
    /* as a default, keep_alive is for the local server only */
    if (ai__route(model, be)) o->keep_alive = call ? call->keep_alive : NULL;
    return model;
}

/* ai: cache state (guarded by ai__cache_mu) */

static pthread_mutex_t ai__cache_mu = PTHREAD_MUTEX_INITIALIZER;
static tld_hash *ai__cache;    /* key -> compact response JSON, as loaded at start */
static tld_hash *ai__seen;     /* base key -> occurrences reserved in this process */
static char *ai__cache_file;   /* the file loaded and appended to, once opened */

static int ai__cache_line(tld_strbuf *line, int *skipped) {
    tld_json_obj *o = NULL, *resp = NULL;
    const char *k;
    const char *p = TLD_STR(line);
    while (*p == ' ' || *p == '\t' || *p == '\r') p++;
    if (!*p) return 0;
    if (ai__parse_buf(line, &o) || !(k = ai__str(o, "key")) ||
        tld_json_get_obj(o, "response", &resp) != TLD_OK) {
        tld_json_obj_free(o);
        if (ai__t_st == AI_ENOMEM) return -1;
        (*skipped)++;
        return 0;
    }
    tld_strbuf *txt = NULL;
    int rc = ai__dump(resp, &txt, 0);
    if (!rc && tld_hash_add(&ai__cache, k, TLD_STR(txt)) != TLD_OK) rc = ai__nomem();
    tld_strbuf_free(txt);
    tld_json_obj_free(o);
    return rc;
}

static int ai__cache_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        if (errno == ENOENT) return 0;
        return ai__fail(AI_EIO, "cannot read cache %s: %s", path, strerror(errno));
    }
    tld_strbuf *line = NULL;
    if (tld_strbuf_alloc(&line, 4096) != TLD_OK) {
        fclose(f);
        return ai__nomem();
    }
    char buf[16384];
    int rc = 0, skipped = 0;
    size_t got;
    while (!rc && (got = fread(buf, 1, sizeof buf - 1, f)) > 0) {
        buf[got] = 0;
        char *s = buf;
        for (;;) {
            char *nl = memchr(s, '\n', (size_t)(buf + got - s));
            if (nl) *nl = 0;
            if (tld_strbuf_append(line, s) != TLD_OK) {
                rc = ai__nomem();
                break;
            }
            if (!nl) break;
            if ((rc = ai__cache_line(line, &skipped))) break;
            tld_strbuf_clear(line);
            s = nl + 1;
        }
    }
    if (!rc && ferror(f))
        rc = ai__fail(AI_EIO, "cannot read cache %s: %s", path, strerror(errno));
    if (!rc) rc = ai__cache_line(line, &skipped); /* last line without '\n' */
    tld_strbuf_free(line);
    fclose(f);
    if (!rc && skipped) tld_warn("ai: skipped %d damaged line(s) in cache %s", skipped, path);
    return rc;
}

/* Load the cache on first use. From then on its path is fixed. */
static int ai__cache_open(void) {
    int rc = 0;
    pthread_mutex_lock(&ai__cache_mu);
    if (!ai__cache_file) {
        char *path = strdup(ai__c->str[AI__S_DB]);
        if (!path)
            rc = ai__nomem();
        else if ((rc = ai__cache_load(path))) {
            free(path);
            tld_hash_free(ai__cache); /* a partial load is dropped; retried next call */
            ai__cache = NULL;
        } else {
            ai__cache_file = path;
        }
    }
    pthread_mutex_unlock(&ai__cache_mu);
    return rc;
}

/* ai: HTTP over POSIX sockets */

/* Server state per host: -1 unknown, 0 down (since .at), 1 up. */
static pthread_mutex_t ai__probe_mu = PTHREAD_MUTEX_INITIALIZER;
static struct {
    char host[512];
    int up;
    double at;
    char why[256];
} ai__probes[16];
static int ai__nprobes;

/* Slot for the current host. Caller holds ai__probe_mu. */
static int ai__probe_slot(void) {
    for (int i = 0; i < ai__nprobes; i++)
        if (!strcmp(ai__probes[i].host, AI__HOST(ai__c))) return i;
    int i = ai__nprobes < 16 ? ai__nprobes++ : 15;
    ai__setstr(ai__probes[i].host, sizeof ai__probes[i].host, AI__HOST(ai__c));
    ai__probes[i].up = -1;
    ai__probes[i].why[0] = 0;
    return i;
}

static void ai__probe_down(const char *why) {
    pthread_mutex_lock(&ai__probe_mu);
    int i = ai__probe_slot();
    ai__probes[i].up = 0;
    ai__probes[i].at = ai__now();
    ai__setstr(ai__probes[i].why, sizeof ai__probes[i].why, why);
    pthread_mutex_unlock(&ai__probe_mu);
}

static int ai__noserver(const char *why) {
    ai__probe_down(why);
    return ai__fail(AI_ENOSERVER,
                    "no Ollama server at %s: %s (start it with `ollama serve`, or set "
                    "TLD_AI_HOST)",
                    AI__HOST(ai__c), why);
}

static int ai__host_ok(void) {
    if (ai__c->https)
        return ai__fail(AI_EHTTP,
                        "TLD_AI_HOST=%s: https is not supported; tld.h talks plain http to the "
                        "local Ollama server (cloud models are reached through it)",
                        AI__HOST(ai__c));
    if (ai__c->bad_host)
        return ai__fail(AI_EHTTP, "TLD_AI_HOST=%s: expected http://host:port", AI__HOST(ai__c));
    return 0;
}

static int ai__ms_left(double deadline) {
    double left = deadline - ai__now();
    if (left <= 0) return 0;
    return left > 1e6 ? 1000000000 : (int)(left * 1000) + 1;
}

static int ai__wait(int fd, short ev, double deadline) {
    for (;;) {
        int ms = ai__ms_left(deadline);
        if (ms <= 0) return 0;
        struct pollfd p = {fd, ev, 0};
        int r = poll(&p, 1, ms);
        if (r > 0) return 1;
        if (r == 0) return 0;
        if (errno != EINTR) return -1;
    }
}

/* Connected non-blocking socket, or -1 with errno-based text in why. */
static int ai__connect(double deadline, char *why, size_t whyn) {
    struct addrinfo hints, *res = NULL, *a;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    int g = getaddrinfo(ai__c->name, ai__c->port, &hints, &res);
    if (g) {
        if (snprintf(why, whyn, "cannot resolve %s: %s", ai__c->name, gai_strerror(g)) < 0) why[0] = 0;
        return -1;
    }
    int fd = -1, left = 0;
    for (a = res; a; a = a->ai_next) left++;
    snprintf(why, whyn, "cannot connect");
    /* each address gets an equal share of the time that is left, so one that does not
     * answer cannot use up the budget of the ones after it */
    for (a = res; a; a = a->ai_next, left--) {
        double now = ai__now();
        if (now >= deadline) {
            snprintf(why, whyn, "%s", strerror(ETIMEDOUT));
            break;
        }
        double mine = now + (deadline - now) / left;
        fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (fd < 0) continue;
        fcntl(fd, F_SETFD, FD_CLOEXEC);
        int fl = fcntl(fd, F_GETFL, 0);
        if (fl < 0 || fcntl(fd, F_SETFL, fl | O_NONBLOCK) < 0) {
            close(fd);
            fd = -1;
            continue;
        }
#ifdef SO_NOSIGPIPE
        int one = 1;
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
        int rc = connect(fd, a->ai_addr, a->ai_addrlen);
        if (rc < 0 && errno == EINPROGRESS) {
            int w = ai__wait(fd, POLLOUT, mine);
            int err = 0;
            socklen_t el = sizeof err;
            if (w == 1 && getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &el) == 0 && !err)
                rc = 0;
            else
                errno = w == 0 ? ETIMEDOUT : (err ? err : errno);
        }
        if (rc == 0) break;
        snprintf(why, whyn, "%s", strerror(errno));
        close(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    return fd;
}

static int ai__send_all(int fd, const char *p, size_t n, double deadline) {
    while (n > 0) {
        ssize_t k = send(fd, p, n, MSG_NOSIGNAL);
        if (k > 0) {
            p += k;
            n -= (size_t)k;
            continue;
        }
        if (k < 0 && errno == EINTR) continue;
        if (k < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            int w = ai__wait(fd, POLLOUT, deadline);
            if (w == 1) continue;
            errno = w == 0 ? ETIMEDOUT : errno;
        }
        return -1;
    }
    return 0;
}

/* Connections. One carries one request at a time and belongs to the thread that sends it;
 * after a complete reply it waits in ai__idle for the next request to the same host. The
 * list is as long as requests ever ran at once. Connections idle for AI__IDLE_MAX seconds
 * are closed at the next request, all of them at exit. */
typedef struct ai__conn {
    int fd;
    double since;          /* when it became idle */
    struct ai__conn *next;
    char to[];             /* host:port, as in TLD_AI_HOST */
} ai__conn;

static pthread_mutex_t ai__idle_mu = PTHREAD_MUTEX_INITIALIZER;
static ai__conn *ai__idle;     /* newest first */
static pid_t ai__idle_pid;     /* the process that opened them */
static int ai__idle_off;       /* set at exit: keep no more */

static void ai__conn_close(ai__conn *c) {
    if (!c) return;
    close(c->fd);
    free(c);
}

/* Close the idle connections that no request may use: those idle for too long, and all of
 * them when all is set or after a fork (closing the child's copies leaves the parent's
 * open). Caller holds ai__idle_mu. */
static void ai__idle_drop(int all) {
    double now = ai__now();
    if (ai__idle_pid != getpid()) {
        all = 1;
        ai__idle_pid = getpid();
    }
    for (ai__conn **p = &ai__idle; *p;) {
        ai__conn *c = *p;
        if (all || now - c->since > AI__IDLE_MAX) {
            *p = c->next;
            ai__conn_close(c);
        } else {
            p = &c->next;
        }
    }
}

/* An idle connection to the current host, now the caller's, or NULL. One that is readable
 * has been closed by the server, or holds bytes that answer no request: it is closed. */
static ai__conn *ai__idle_take(void) {
    ai__conn *c = NULL;
    pthread_mutex_lock(&ai__idle_mu);
    ai__idle_drop(0);
    for (ai__conn **p = &ai__idle; *p && !c;) {
        if (strcmp((*p)->to, ai__c->authority)) {
            p = &(*p)->next;
            continue;
        }
        c = *p;
        *p = c->next;
        struct pollfd pf = {c->fd, POLLIN, 0};
        if (poll(&pf, 1, 0) != 0) {
            ai__conn_close(c);
            c = NULL;
        }
    }
    pthread_mutex_unlock(&ai__idle_mu);
    return c;
}

static void ai__idle_put(ai__conn *c) {
    pthread_mutex_lock(&ai__idle_mu);
    ai__idle_drop(0);
    if (ai__idle_off) {
        ai__conn_close(c);
    } else {
        c->since = ai__now();
        c->next = ai__idle;
        ai__idle = c;
    }
    pthread_mutex_unlock(&ai__idle_mu);
}

/* Close all idle connections; off (at exit): keep none from now on either. */
static void ai__idle_close(int off) {
    pthread_mutex_lock(&ai__idle_mu);
    ai__idle_drop(1);
    ai__idle_off = off;
    pthread_mutex_unlock(&ai__idle_mu);
}

/* A new connection to the current host, or NULL with the status set. */
static ai__conn *ai__conn_open(double deadline) {
    size_t n = strlen(ai__c->authority) + 1;
    ai__conn *c = malloc(sizeof *c + n);
    if (!c) {
        ai__nomem();
        return NULL;
    }
    memcpy(c->to, ai__c->authority, n);
    char why[256];
    c->fd = ai__connect(TLD_MIN(deadline, ai__now() + AI__CONNECT_MAX), why, sizeof why);
    if (c->fd < 0) {
        free(c);
        ai__noserver(why);
        return NULL;
    }
    return c;
}

/* ai: streamed replies. A server sends one JSON object per line while the model writes;
 * the lines are read as they arrive and joined into the reply a request without streaming
 * would have got. */

typedef struct {
    ai_text_fn fn;        /* the call's on_text */
    void *arg;
    int sent, cancelled;  /* a piece was delivered; fn returned non-zero */
    /* reading a server's reply: */
    double timeout, deadline; /* of the request */
    size_t fed;           /* bytes of the body taken so far */
    char role[32];
    tld_strbuf *line, *content, *thinking;
    tld_json_arr *calls;  /* the tool calls of all lines */
    int has_text;         /* a line had a string "content" */
    /* "content" and "tool_calls" of a wrong type, the first of each, kept for the joined
     * reply so that it is judged as one without streaming is */
    tld_json_val *odd_content, *odd_calls;
    tld_json_obj *reply;  /* the line with "done": true, then the joined reply */
} ai__stream;

static int ai__timed_out(const char *method, const char *path, double timeout) {
    return ai__fail(AI_EHTTP, "%s %s: timed out after %g s (TLD_AI_TIMEOUT)", method, path,
                    timeout);
}

static int ai__cancelled(void) { return ai__fail(AI_ECANCEL, "cancelled by on_text"); }

/* Deliver one piece; non-zero once the caller has cancelled. .send's function gets this
 * as emit. */
static int ai__emit(void *arg, const char *piece) {
    ai__stream *st = arg;
    if (!st->cancelled && piece && *piece) {
        st->sent = 1;
        st->cancelled = st->fn(st->arg, piece) != 0;
    }
    return st->cancelled;
}

/* A reply that was not delivered while it arrived (the cache's, or .send's without emit)
 * is one piece. 0, or -1 when the caller has cancelled. */
static int ai__emit_whole(ai__stream *st, tld_json_obj *reply) {
    if (!st) return 0;
    if (!st->sent) ai__emit(st, ai__str(reply, "message.content"));
    return st->cancelled ? ai__cancelled() : 0;
}

static int ai__stream_open(ai__stream *st, double timeout, double deadline) {
    st->timeout = timeout;
    st->deadline = deadline;
    if (tld_strbuf_alloc(&st->line, 1024) != TLD_OK ||
        tld_strbuf_alloc(&st->content, 1024) != TLD_OK ||
        tld_strbuf_alloc(&st->thinking, 64) != TLD_OK ||
        tld_json_arr_alloc(&st->calls) != TLD_OK)
        return ai__nomem();
    return 0;
}

/* Free what reading needed; .reply stays. */
static void ai__stream_close(ai__stream *st) {
    tld_strbuf_free(st->line);
    tld_strbuf_free(st->content);
    tld_strbuf_free(st->thinking);
    tld_json_arr_free(st->calls);
    tld_json_val_free(st->odd_content);
    tld_json_val_free(st->odd_calls);
    st->odd_content = st->odd_calls = NULL;
    st->line = st->content = st->thinking = NULL;
    st->calls = NULL;
}

/* Move v into *to, unless *to has a value already. */
static int ai__stream_keep(tld_json_val **to, tld_json_val *v) {
    if (*to) return 0;
    if (tld_json_val_alloc(to) != TLD_OK) return ai__nomem();
    **to = *v;
    v->type = TLD_JSON_NULL;
    return 0;
}

/* Join the message of one line to what has come so far and deliver its text. */
static int ai__stream_message(ai__stream *st, const tld_json_obj *msg) {
    const char *role = ai__jstr(msg, "role"), *text = ai__jstr(msg, "content"),
               *th = ai__jstr(msg, "thinking");
    tld_json_val *cv = ai__jfind(msg, "content"), *tc = ai__jfind(msg, "tool_calls");
    if (role) ai__setstr(st->role, sizeof st->role, role);
    if ((text && tld_strbuf_append(st->content, text) != TLD_OK) ||
        (th && tld_strbuf_append(st->thinking, th) != TLD_OK))
        return ai__nomem();
    if (text) st->has_text = 1;
    else if (cv && ai__stream_keep(&st->odd_content, cv)) return -1;
    if (tc && tc->type != TLD_JSON_NULL) {
        if (tc->type != TLD_JSON_ARR || !tc->value.arr) {
            if (ai__stream_keep(&st->odd_calls, tc)) return -1;
        } else {
            for (int i = 0; i < tc->value.arr->n; i++) { /* the values are moved, not copied */
                tld_json_val *to = st->calls->v[st->calls->n], *from = tc->value.arr->v[i];
                *to = *from;
                from->type = TLD_JSON_NULL;
                st->calls->n++;
                if (tld__json_arr_chk_space(st->calls) != TLD_OK) return ai__nomem();
            }
        }
    }
    if (!text || !*text) return 0;
    if (ai__emit(st, text)) return ai__cancelled();
    /* lines already received are read without a wait: the time in on_text counts here */
    if (ai__now() >= st->deadline) return ai__timed_out("POST", "/api/chat", st->timeout);
    return 0;
}

/* Read the line in st->line and empty it. */
static int ai__stream_line(ai__stream *st) {
    const char *s = TLD_STR(st->line);
    size_t n = (size_t)st->line->len;
    if (st->reply || strspn(s, " \t\r") == n) { /* after the last line, or blank */
        tld_strbuf_clear(st->line);
        return 0;
    }
    tld_json_obj *o = NULL;
    if (ai__parse_n(s, n, &o))
        return ai__t_st == AI_ENOMEM
                   ? -1
                   : ai__fail(AI_EPARSE, "/api/chat: a line of the reply is not a JSON object");
    tld_strbuf_clear(st->line);
    const char *err = ai__jstr(o, "error");
    tld_json_val *mv = ai__jfind(o, "message"), *done = ai__jfind(o, "done");
    int rc = 0;
    if (err)
        rc = ai__fail(AI_EHTTP, "POST /api/chat: %.300s", err);
    else if (mv && mv->type == TLD_JSON_OBJ && mv->value.obj)
        rc = ai__stream_message(st, mv->value.obj);
    if (!rc && done && done->type == TLD_JSON_BOOL_TRUE)
        st->reply = o;
    else
        tld_json_obj_free(o);
    return rc;
}

/* Take the next n bytes of the body and read every line they complete. */
static int ai__stream_feed(ai__stream *st, const char *p, size_t n) {
    st->fed += n;
    while (n) {
        const char *nl = memchr(p, '\n', n);
        size_t k = nl ? (size_t)(nl - p) : n;
        if (tld_strbuf_append_n(st->line, p, k) != TLD_OK) return ai__nomem();
        if (!nl) break;
        if (ai__stream_line(st)) return -1;
        p += k + 1;
        n -= k + 1;
    }
    return 0;
}

/* The body has ended: read a last line without a newline and put the joined message into
 * the line with "done": true. */
static int ai__stream_end(ai__stream *st) {
    if (st->line->len && ai__stream_line(st)) return -1;
    if (!st->reply)
        return ai__fail(AI_EHTTP, "POST /api/chat: incomplete reply (no \"done\": true)");
    tld_json_obj *msg = NULL;
    int rc = ai__put(&msg, TLD_JSTR("role", *st->role ? st->role : "assistant")) ||
             ai__put(&msg, TLD_JSTR("content", TLD_STR(st->content)));
    if (!rc && st->thinking->len)
        rc = ai__put(&msg, TLD_JSTR("thinking", TLD_STR(st->thinking)));
    if (!rc && st->odd_content && !st->has_text &&
        tld_json_set_val(msg, "content", st->odd_content) != TLD_OK)
        rc = ai__nomem();
    if (!rc && st->odd_calls) {
        if (tld_json_set_val(msg, "tool_calls", st->odd_calls) != TLD_OK) rc = ai__nomem();
    } else if (!rc && st->calls->n) {
        rc = ai__put(&msg, TLD_JARR("tool_calls", st->calls));
        st->calls = NULL;
    }
    if (!rc) {
        tld_json_val v = {.type = TLD_JSON_OBJ, .value.obj = msg};
        if (tld_json_set_val(st->reply, "message", &v) != TLD_OK) rc = ai__nomem();
    }
    tld_json_obj_free(msg);
    return rc ? -1 : 0;
}

/* The size line of the chunk at s + *i: 1 = read, with *sz the size and *i past the line;
 * 0 = incomplete, -1 = malformed. */
static int ai__chunk_size(const char *s, size_t n, size_t *i, size_t *sz) {
    size_t k = *i, v = 0;
    int digits = 0;
    while (k < n && isxdigit((unsigned char)s[k])) {
        int c = tolower((unsigned char)s[k]);
        v = v * 16 + (size_t)(c <= '9' ? c - '0' : c - 'a' + 10);
        if (++digits > 8) return -1;
        k++;
    }
    if (k >= n) return 0;
    if (!digits) return -1;
    while (k < n && s[k] != '\n') k++; /* chunk extensions, CR */
    if (k >= n) return 0;
    *i = k + 1;
    *sz = v;
    return 1;
}

/* Decode the chunks of a body that begin at s + *at and are complete, append them to out
 * and move *at past them, so a body can be decoded while it arrives. 2 = the body has
 * ended, and *at is its length; 1 = the last chunk is there, but not the empty line after
 * the trailers; 0 = incomplete, -1 = malformed, -2 = out of memory. */
static int ai__dechunk(const char *s, size_t n, size_t *at, tld_strbuf *out) {
    for (;;) {
        size_t i = *at, sz = 0;
        int head = ai__chunk_size(s, n, &i, &sz);
        if (head <= 0) return head;
        while (sz == 0) { /* trailers are ignored, up to an empty line */
            const char *nl = memchr(s + i, '\n', n - i);
            if (!nl) return 1;
            size_t len = (size_t)(nl - (s + i));
            int empty = len == 0 || (len == 1 && s[i] == '\r');
            i += len + 1;
            if (empty) {
                *at = i;
                return 2;
            }
        }
        if (sz > n - i || n - i - sz < 2) return 0; /* no sz + 2: it wraps on 32-bit */
        const char *data = s + i;
        i += sz;
        if (s[i] == '\r') i++;
        if (s[i] != '\n') return -1;
        if (tld_strbuf_append_n(out, data, sz) != TLD_OK) return -2;
        *at = i + 1;
    }
}

/* Feed st the bytes of a streamed body that have arrived and were not read yet. body is
 * the n bytes after the headers; res, when the body is chunked, holds its complete chunks,
 * which end at body + at. The data of a chunk still arriving is read too, so that a line
 * is delivered as soon as it is there. */
static int ai__stream_body(ai__stream *st, const char *body, size_t n, const tld_strbuf *res,
                           size_t at) {
    if (!res) return ai__stream_feed(st, body + st->fed, n - st->fed);
    size_t got = (size_t)res->len, i = at, sz = 0;
    if (st->fed < got && ai__stream_feed(st, TLD_STR(res) + st->fed, got - st->fed)) return -1;
    if (ai__chunk_size(body, n, &i, &sz) != 1) return 0;
    size_t have = TLD_MIN(sz, n - i), off = st->fed - got;
    return off < have ? ai__stream_feed(st, body + i + off, have - off) : 0;
}

/* Message for a non-200 reply: the server's {"error": ...} if it has one. */
static void ai__http_error(const char *method, const char *path, int status,
                           tld_strbuf *body) {
    tld_json_obj *o = NULL;
    const char *msg = NULL;
    if (body && body->len && ai__parse_buf(body, &o) == 0) msg = ai__str(o, "error");
    if (!msg) msg = body ? TLD_STR(body) : "";
    int st = AI_EHTTP;
    if (status == 404 && strstr(msg, "not found")) st = AI_ENOMODEL;
    ai__fail(st, "%s %s: HTTP %d: %.300s", method, path, status, msg);
    tld_json_obj_free(o);
}

/* A failed reply of a backend, o (NULL when text is not JSON), as the status its "reason" says. */
static void ai__backend_error(const char *name, int status, tld_json_obj *o, const char *text) {
    static const struct { const char *reason; int st; } map[] = {
        {"argument", AI_EARG}, {"no_model", AI_ENOMODEL}, {"unreachable", AI_ENOSERVER}, {"auth", AI_EAUTH},
        {"limit", AI_ELIMIT}, {"refused", AI_EREFUSED}, {"length", AI_ELENGTH}, {"cancelled", AI_ECANCEL}};
    const char *msg = o ? ai__str(o, "error") : NULL, *why = o ? ai__str(o, "reason") : NULL;
    int st = AI_EHTTP;
    for (size_t i = 0; why && i < sizeof map / sizeof map[0]; i++)
        if (!strcmp(why, map[i].reason)) st = map[i].st;
    if (msg) ai__fail(st, "%s: %.400s", name, msg);
    else ai__fail(st, "%s: HTTP %d: %.300s", name, status, text ? text : "");
}

/* A function of the program, .send or a backend's, answers instead of the server. What a
 * failed request to a backend used goes into ai_last(). No lock is held here. */
static int ai__ask_program(const ai__backend *be, const char *method, const char *path, const char *body,
                       double timeout, ai__stream *st, tld_strbuf **out) {
    tld_strbuf *res = NULL;
    tld_json_obj *o = NULL;
    char *reply = NULL, who[64];
    int status = 0, rc = -1, backend = be->name[0] != 0;
    int failed = be->send(be->arg, method, path, body, timeout, st ? ai__emit : NULL, st, &status, &reply);
    int cancelled = st && st->cancelled;
    size_t n = reply ? strlen(reply) : 0;
    if (backend) snprintf(who, sizeof who, "%s", be->name);
    else snprintf(who, sizeof who, "%s %s", method, path);
    if (backend && n && (cancelled || failed || status != 200) && ai__parse(reply, &o) && ai__t_st == AI_ENOMEM)
        goto done; /* why it failed is not known */
    if (o) ai__usage(path, o, &ai__t_last);
    if (cancelled)
        ai__cancelled();
    else if (failed)
        ai__fail(AI_EHTTP, "%s: %.300s", who,
                 n ? reply
                   : backend ? "the backend gave no answer" : "the program's send function gave no answer");
    else if (n > (size_t)AI__MAX_BODY)
        ai__fail(AI_EHTTP, "%s: reply larger than %d bytes", who, AI__MAX_BODY);
    else if (!reply && status == 200)
        ai__fail(AI_EHTTP, "%s: HTTP 200 without a reply", who);
    else if (backend && status != 200)
        ai__backend_error(who, status, o, reply);
    else if (tld_strbuf_alloc(&res, (int)n + 1) != TLD_OK ||
             (n && tld_strbuf_append_n(res, reply, n) != TLD_OK))
        ai__nomem();
    else if (status != 200)
        ai__http_error(method, path, status, res);
    else {
        *out = res;
        res = NULL;
        rc = 0;
    }
done:
    free(reply);
    tld_json_obj_free(o);
    tld_strbuf_free(res);
    return rc;
}

/* One HTTP/1.1 request, on an idle connection or a new one. A server may close an idle
 * connection at any moment, so when a reused one fails before a byte of the reply has
 * arrived, the request is sent once more on a new one, within the same timeout; nothing
 * else is retried. After a complete reply, whatever its status, the connection is kept
 * unless the server closes it; after a failure it is closed.
 * body NULL = GET. With st the reply is streamed: its lines are read as they arrive, and on
 * success st->reply is the joined reply (from a server; .send's is in *out).
 * On HTTP 200 returns 0 and the body in *out (caller frees). Otherwise -1 with the status set:
 * AI_ENOSERVER when no connection could be made, AI_EHTTP for the rest. With a function in
 * be that one answers and no socket is opened. */
static int ai__http(const ai__backend *be, const char *method, const char *path, const char *body,
                    double timeout, ai__stream *st, tld_strbuf **out) {
    *out = NULL;
    if (be->send) return ai__ask_program(be, method, path, body, timeout, st, out);
    if (ai__host_ok()) return -1;
    double deadline = ai__now() + timeout;
    ai__conn *conn = ai__idle_take();
    int reused = conn != NULL, keep = 0;
    if (!conn && !(conn = ai__conn_open(deadline))) return -1;

    tld_strbuf *req = NULL, *raw = NULL, *res = NULL;
    int rc = -1;
    char line[1024];
    size_t blen = body ? strlen(body) : 0;
    snprintf(line, sizeof line,
             "%s %s%s HTTP/1.1\r\nHost: %s\r\nUser-Agent: tld.h/" TLD_VERSION
             "\r\nAccept: application/json\r\nConnection: keep-alive\r\n",
             method, ai__c->base, path, ai__c->authority);
    if (tld_strbuf_alloc(&req, (int)(blen + 512)) != TLD_OK || tld_strbuf_append(req, line) != TLD_OK)
        goto nomem;
    if (body) {
        snprintf(line, sizeof line,
                 "Content-Type: application/json\r\nContent-Length: %zu\r\n", blen);
        if (tld_strbuf_append(req, line) != TLD_OK) goto nomem;
    }
    if (tld_strbuf_append(req, "\r\n") != TLD_OK || (body && tld_strbuf_append(req, body) != TLD_OK))
        goto nomem;
    if (tld_strbuf_alloc(&raw, 16384) != TLD_OK) goto nomem;
    if (st && ai__stream_open(st, timeout, deadline)) goto done;
    goto attempt;
again: /* the reused connection was closed: nothing was read, raw is empty */
    ai__conn_close(conn);
    reused = 0;
    if (!(conn = ai__conn_open(deadline))) goto done;
attempt:;
    int fd = conn->fd;
    char buf[16384];
    if (ai__send_all(fd, TLD_STR(req), (size_t)req->len, deadline)) {
        int err = errno;
        if (reused && err != ETIMEDOUT && recv(fd, buf, 1, MSG_PEEK) <= 0) goto again;
        errno = err;
        if (errno == ETIMEDOUT)
            ai__timed_out(method, path, timeout);
        else
            ai__fail(AI_EHTTP, "%s %s: send failed: %s", method, path, strerror(errno));
        goto done;
    }

    long hdr = -1, clen = -1;
    int chunked = 0, chunks = 0, status = 0, stays = 0; /* stays: the server keeps it open */
    size_t at = 0;
    for (;;) {
        int w = ai__wait(fd, POLLIN, deadline);
        if (w == 0) {
            ai__timed_out(method, path, timeout);
            goto done;
        }
        if (w < 0) {
            ai__fail(AI_EHTTP, "%s %s: poll failed: %s", method, path, strerror(errno));
            goto done;
        }
        ssize_t k = recv(fd, buf, sizeof buf - 1, 0);
        if (k < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) continue;
            if (reused && raw->len == 0) goto again;
            ai__fail(AI_EHTTP, "%s %s: receive failed: %s", method, path, strerror(errno));
            goto done;
        }
        if (k == 0) { /* server closed the connection */
            if (reused && raw->len == 0) goto again;
            break;
        }
        if (memchr(buf, 0, (size_t)k)) {
            ai__fail(AI_EHTTP, "%s %s: NUL byte in the reply", method, path);
            goto done;
        }
        buf[k] = 0;
        long from = raw->len > 3 ? raw->len - 3 : 0;
        if (tld_strbuf_append(raw, buf) != TLD_OK) goto nomem;
        if (raw->len > AI__MAX_BODY) {
            ai__fail(AI_EHTTP, "%s %s: reply larger than %d bytes", method, path,
                     AI__MAX_BODY);
            goto done;
        }
        if (hdr < 0) {
            char *e = strstr(TLD_STR(raw) + from, "\r\n\r\n");
            if (!e) continue;
            hdr = (long)(e - TLD_STR(raw)) + 4;
            const char *s = TLD_STR(raw);
            if (strncmp(s, "HTTP/1.", 7) || sscanf(s + 8, " %d", &status) != 1) {
                ai__fail(AI_EHTTP, "%s %s: not an HTTP reply", method, path);
                goto done;
            }
            stays = s[7] == '1';
            for (const char *h = strstr(s, "\r\n") + 2; h < s + hdr - 2;) {
                const char *eol = strstr(h, "\r\n");
                size_t hl = (size_t)(eol - h);
                if (hl > 15 && !strncasecmp(h, "content-length:", 15))
                    clen = strtol(h + 15, NULL, 10);
                else if (hl > 18 && !strncasecmp(h, "transfer-encoding:", 18)) {
                    for (const char *q = h + 18; q + 7 <= eol; q++)
                        if (!strncasecmp(q, "chunked", 7)) chunked = 1;
                } else if (hl > 11 && !strncasecmp(h, "connection:", 11)) {
                    for (const char *q = h + 11; q + 5 <= eol; q++)
                        if (!strncasecmp(q, "close", 5)) stays = 0;
                }
                h = eol + 2;
            }
            if (status == 204 || status == 304) chunked = 0, clen = 0; /* never a body */
        }
        if (chunked) {
            if (!res && tld_strbuf_alloc(&res, raw->len) != TLD_OK) goto nomem;
            chunks = ai__dechunk(TLD_STR(raw) + hdr, (size_t)(raw->len - hdr), &at, res);
            if (chunks == -2) goto nomem;
        }
        if (st && status == 200) {
            size_t got = (size_t)(raw->len - hdr);
            /* what follows the end of the body is not part of it */
            if (chunked && chunks == 2) got = at;
            if (!chunked && clen >= 0 && got > (size_t)clen) got = (size_t)clen;
            if (ai__stream_body(st, TLD_STR(raw) + hdr, got, chunked ? res : NULL, at))
                goto done;
        }
        if (chunked ? chunks == 2 || chunks < 0 : clen >= 0 && raw->len - hdr >= clen) break;
    }
    if (hdr < 0) {
        ai__fail(AI_EHTTP, "%s %s: connection closed before a reply", method, path);
        goto done;
    }
    if (chunked) {
        if (chunks < 1) {
            ai__fail(AI_EHTTP, "%s %s: truncated or malformed chunked reply", method, path);
            goto done;
        }
        keep = stays && chunks == 2 && at == (size_t)(raw->len - hdr);
    } else {
        if (clen >= 0 && raw->len - hdr < clen) {
            ai__fail(AI_EHTTP, "%s %s: truncated reply (%ld of %ld bytes)", method, path,
                     (long)(raw->len - hdr), clen);
            goto done;
        }
        keep = stays && raw->len - hdr == clen; /* more bytes than it said: not kept */
        if (clen >= 0) raw->str[hdr + clen] = 0;
        if (tld_strbuf_alloc(&res, raw->len - (int)hdr + 1) != TLD_OK ||
            tld_strbuf_append(res, TLD_STR(raw) + hdr) != TLD_OK)
            goto nomem;
    }
    if (status != 200) {
        ai__http_error(method, path, status, res);
        goto done;
    }
    if (st && ai__stream_end(st)) {
        keep = 0;
        goto done;
    }
    *out = res;
    res = NULL;
    rc = 0;
    goto done;
nomem:
    ai__nomem();
done:
    if (keep) ai__idle_put(conn);
    else ai__conn_close(conn);
    if (st) ai__stream_close(st);
    tld_strbuf_free(req);
    tld_strbuf_free(raw);
    tld_strbuf_free(res);
    return rc;
}

/* GET with a short deadline, for /api/tags. */
static int ai__get(const char *path, tld_json_obj **out) {
    const ai__backend local = {.send = ai__c->send, .arg = ai__c->send_arg};
    tld_strbuf *b = NULL;
    *out = NULL;
    if (ai__http(&local, "GET", path, NULL, TLD_MIN(ai__c->timeout, 30.0), NULL, &b)) return -1;
    int rc = ai__parse_buf(b, out);
    tld_strbuf_free(b);
    if (rc && ai__t_st != AI_ENOMEM)
        return ai__fail(AI_EPARSE, "GET %s: reply is not a JSON object", path);
    return rc ? -1 : 0;
}

/* The server is probed with GET /api/version on the first live call, and again at
 * most every AI__REPROBE seconds while it is down. Racing probes are harmless. */
static int ai__server_up(void) {
    pthread_mutex_lock(&ai__probe_mu);
    int i = ai__probe_slot();
    int up = ai__probes[i].up;
    double at = ai__probes[i].at;
    char why[256];
    ai__setstr(why, sizeof why, ai__probes[i].why);
    pthread_mutex_unlock(&ai__probe_mu);
    if (up == 1) return 0;
    if (up == 0 && ai__now() - at < AI__REPROBE)
        return ai__fail(AI_ENOSERVER,
                        "no Ollama server at %s: %s (start it with `ollama serve`, or set "
                        "TLD_AI_HOST)",
                        AI__HOST(ai__c), why);
    const ai__backend server = {.send = NULL};
    tld_strbuf *b = NULL;
    if (ai__http(&server, "GET", "/api/version", NULL, TLD_MIN(ai__c->timeout, AI__CONNECT_MAX),
                 NULL, &b)) {
        if (ai__t_st == AI_ENOSERVER) return -1;
        char msg[512];
        ai__setstr(msg, sizeof msg, ai__t_err);
        return ai__noserver(msg);
    }
    tld_strbuf_free(b);
    pthread_mutex_lock(&ai__probe_mu);
    ai__probes[ai__probe_slot()].up = 1;
    pthread_mutex_unlock(&ai__probe_mu);
    return 0;
}

/* ai: models: digests */

static pthread_mutex_t ai__dig_mu = PTHREAD_MUTEX_INITIALIZER;
static tld_hash *ai__dig; /* host 0x1f "name:tag" -> digest; not used with .send */

/* "x" and "x:latest" are one model. -1 when the name does not fit in out. */
static int ai__norm(const char *m, char *out, size_t n) {
    const char *slash = strrchr(m, '/');
    int len = snprintf(out, n, strchr(slash ? slash : m, ':') ? "%s" : "%s:latest", m);
    return len < 0 || (size_t)len >= n ? -1 : 0;
}

/* Digests are kept per host: key = host, 0x1f, model. A valid host (at most ~560
 * bytes, see ai__conf_host) and a name that passed ai__norm(.., 300) always fit in
 * 900 bytes. */
static void ai__hkey(const char *norm, char *out, size_t n) {
    snprintf(out, n, "%s\x1f%s", AI__HOST(ai__c), norm);
}

static int ai__dig_lookup(const char *norm, char *digest, size_t dn) {
    const char *v = NULL;
    char hk[900];
    int found = 0;
    ai__hkey(norm, hk, sizeof hk);
    pthread_mutex_lock(&ai__dig_mu);
    if (ai__dig && tld_hash_get(ai__dig, hk, &v) == TLD_OK && v) {
        found = 1;
        snprintf(digest, dn, "%s", v);
    }
    pthread_mutex_unlock(&ai__dig_mu);
    return found;
}

/* Digest of model from /api/tags. A failed /api/tags is not cached, and neither is a
 * model that is not listed, so a later pull is seen. With .send set the list is asked for
 * at every call and no digest is stored: another function may answer the next one. */
static int ai__model_info(const char *model, char *digest, size_t dn) {
    char norm[300];
    if (ai__norm(model, norm, sizeof norm))
        return ai__fail(AI_EARG, "model name too long (%zu bytes, at most %zu)", strlen(model),
                        sizeof norm - 8);
    int in_process = ai__c->send != NULL, found = 0;
    if (!in_process && ai__dig_lookup(norm, digest, dn)) return 0;
    tld_json_obj *r = NULL;
    tld_json_arr *ms = NULL;
    if (ai__get("/api/tags", &r)) return -1;
    if (tld_json_get_arr(r, "models", &ms) != TLD_OK) {
        tld_json_obj_free(r);
        return ai__fail(AI_EPARSE, "GET /api/tags: no models list");
    }
    int rc = 0;
    pthread_mutex_lock(&ai__dig_mu);
    for (int i = 0; i < ms->n && !rc; i++) {
        if (ms->v[i]->type != TLD_JSON_OBJ) continue;
        tld_json_obj *m = ms->v[i]->value.obj;
        const char *name = ai__str(m, "name"), *dg = ai__str(m, "digest");
        if (!name) name = ai__str(m, "model");
        if (!name) continue;
        char nm[300], key[900];
        if (ai__norm(name, nm, sizeof nm)) continue; /* longer than any name we can ask for */
        if (in_process) {
            if (strcmp(nm, norm)) continue;
            snprintf(digest, dn, "%s", dg ? dg : "");
            found = 1;
            continue;
        }
        ai__hkey(nm, key, sizeof key);
        if (tld_hash_add(&ai__dig, key, dg ? dg : "") != TLD_OK) rc = ai__nomem();
    }
    pthread_mutex_unlock(&ai__dig_mu);
    tld_json_obj_free(r);
    if (rc) return rc;
    if (in_process)
        return found ? 0
                     : ai__fail(AI_ENOMODEL,
                                "model %s is not in the program's reply to GET /api/tags", model);
    if (ai__dig_lookup(norm, digest, dn)) return 0;
    return ai__fail(AI_ENOMODEL,
                    "model %s is not installed on the Ollama server at %s "
                    "(ollama pull %s)",
                    model, AI__HOST(ai__c), model);
}

/* ai: logged, cached call */

static void ai__iso_now(char out[64]) {
    time_t t = time(NULL);
    struct tm tm;
    if (!gmtime_r(&t, &tm) || !strftime(out, 64, "%Y-%m-%dT%H:%M:%SZ", &tm)) out[0] = 0;
}

/* Reserve the next occurrence of base. Caller holds ai__cache_mu. */
static int ai__seen_next(const char *base) {
    const char *v = NULL;
    char s[24];
    int n = 0;
    if (ai__seen && tld_hash_get(ai__seen, base, &v) == TLD_OK && v) n = atoi(v);
    snprintf(s, sizeof s, "%d", n + 1);
    if (tld_hash_add(&ai__seen, base, s) != TLD_OK) return -1;
    return n + 1;
}

/* A call that got no answer gives its occurrence back, so the retry gets the same
 * key and a rerun replays in step. If another thread has reserved a later one
 * meanwhile, the number is left as it is: identical requests are interchangeable,
 * so the gap only costs one extra request on a rerun. */
static void ai__seen_release(const char *base, int occ) {
    const char *v = NULL;
    char s[24];
    pthread_mutex_lock(&ai__cache_mu);
    if (ai__seen && tld_hash_get(ai__seen, base, &v) == TLD_OK && v && atoi(v) == occ) {
        snprintf(s, sizeof s, "%d", occ - 1);
        tld_hash_add(&ai__seen, base, s); /* replaces in place, cannot grow */
    }
    pthread_mutex_unlock(&ai__cache_mu);
}

static int ai__write_all(int fd, const char *p, size_t n) {
    while (n > 0) {
        ssize_t k = write(fd, p, n);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return -1;
        p += k;
        n -= (size_t)k;
    }
    return 0;
}

/* Append one line under flock(LOCK_EX). A line cut short by a crashed writer is
 * terminated first, so it costs only itself. Caller holds ai__cache_mu. */
static int ai__append_line(const char *path, tld_strbuf *line) {
    int fd = open(path, O_RDWR | O_APPEND | O_CREAT, 0644);
    if (fd < 0) return -1;
    int rc = -1;
    while (flock(fd, LOCK_EX) < 0)
        if (errno != EINTR) goto out;
    off_t end = lseek(fd, 0, SEEK_END);
    char last = '\n';
    if (end > 0 && (lseek(fd, end - 1, SEEK_SET) < 0 || read(fd, &last, 1) != 1))
        goto unlock;
    if (last != '\n' && ai__write_all(fd, "\n", 1)) goto unlock;
    if (tld_strbuf_append_char(line, '\n') != TLD_OK) goto unlock;
    rc = ai__write_all(fd, TLD_STR(line), (size_t)line->len);
unlock:
    flock(fd, LOCK_UN);
out:
    close(fd);
    return rc;
}

/* One cache line in *out: {"key", "endpoint", "model", "digest", "request", "response",
 * "seconds", "created"}. req and resp stay the caller's: they are written as text and
 * never attached to an object that could free them. */
static int ai__cache_entry(tld_strbuf **out, const char *key, const char *ep, const char *model,
                          const char *digest, tld_json_obj *req, tld_json_obj *resp,
                          double seconds, const char *created) {
    tld_json_obj *head = NULL, *tail = NULL;
    tld_strbuf *line = NULL, *rq = NULL, *rs = NULL, *tl = NULL;
    int rc = ai__put(&head, TLD_JSTR("key", key)) || ai__put(&head, TLD_JSTR("endpoint", ep)) ||
             ai__put(&head, TLD_JSTR("model", model)) || ai__put(&head, TLD_JSTR("digest", digest)) ||
             ai__put(&tail, TLD_JNUM("seconds", seconds)) || ai__put(&tail, TLD_JSTR("created", created)) ||
             ai__dump(head, &line, 0) || ai__dump(req, &rq, 0) || ai__dump(resp, &rs, 0) ||
             ai__dump(tail, &tl, 0);
    if (!rc) {
        /* line and tl are compact {...}: drop line's '}' and tl's '{' and join */
        line->str[--line->len] = 0;
        const char *sep = line->len > 1 ? "," : "";
        if (tld_strbuf_append(line, sep) != TLD_OK || tld_strbuf_append(line, "\"request\":") != TLD_OK ||
            tld_strbuf_append(line, TLD_STR(rq)) != TLD_OK || tld_strbuf_append(line, ",\"response\":") != TLD_OK ||
            tld_strbuf_append(line, TLD_STR(rs)) != TLD_OK || tld_strbuf_append(line, ",") != TLD_OK ||
            tld_strbuf_append(line, TLD_STR(tl) + 1) != TLD_OK)
            rc = ai__nomem();
    }
    tld_json_obj_free(head);
    tld_json_obj_free(tail);
    tld_strbuf_free(rq);
    tld_strbuf_free(rs);
    tld_strbuf_free(tl);
    if (rc) {
        tld_strbuf_free(line);
        return -1;
    }
    *out = line;
    return 0;
}

/* Append an entry to the cache file, and with load add it to the loaded cache too. 0, or
 * AI_ENOMEM or AI_EIO and the reason in why; ai_status() is not touched. */
static int ai__cache_put(const char *key, const char *ep, const char *model, const char *digest,
                         tld_json_obj *req, tld_json_obj *resp, double seconds, int load, char why[1200]) {
    char created[64];
    ai__iso_now(created);
    tld_strbuf *line = NULL, *txt = NULL;
    int st = ai__t_st, rc = 0;
    char msg[512];
    ai__setstr(msg, sizeof msg, ai__t_err);
    if (ai__cache_entry(&line, key, ep, model, digest, req, resp, seconds, created) ||
        (load && ai__dump(resp, &txt, 0))) {
        snprintf(why, 1200, "cannot write a cache entry: out of memory");
        rc = AI_ENOMEM;
    } else {
        pthread_mutex_lock(&ai__cache_mu);
        if (ai__cache_file && ai__append_line(ai__cache_file, line)) {
            snprintf(why, 1200, "cannot append to cache %.1023s: %s", ai__cache_file, strerror(errno));
            rc = AI_EIO;
        } else if (load && tld_hash_add(&ai__cache, key, TLD_STR(txt)) != TLD_OK) {
            snprintf(why, 1200, "cannot load a cache entry: out of memory");
            rc = AI_ENOMEM;
        }
        pthread_mutex_unlock(&ai__cache_mu);
    }
    tld_strbuf_free(line);
    tld_strbuf_free(txt);
    ai__t_st = st; /* the call itself succeeded */
    ai__setstr(ai__t_err, sizeof ai__t_err, msg);
    return rc;
}

static void ai__cache_store(const char *key, const char *ep, const char *model,
                            const char *digest, tld_json_obj *req, tld_json_obj *resp,
                            double seconds) {
    char why[1200];
    if (ai__cache_put(key, ep, model, digest, req, resp, seconds, 0, why)) tld_warn("ai: %s", why);
}

/* The cache key of a request without its "#n", and the digest of a backend's model. */
static void ai__key(char base[24], const char *ep, const char *digest, const char *body) {
    snprintf(base, 24, "%016llx",
             (unsigned long long)ai__fnv(ai__fnv(ai__fnv(AI__FNV0, ep), digest), body));
}
static void ai__backend_digest(const ai__backend *be, char *digest, size_t dn) {
    snprintf(digest, dn, "backend:%s", be->name);
}

/* Send req to endpoint for model, which be answers, or replay it from the cache. Returns the
 * parsed reply (caller frees) or NULL with the status set and be->failed 1. Sets ai_last(),
 * but for the thinking, and counts the request in ai_total(). req stays the caller's. With st
 * the reply's text is delivered to it; the cache key and entry are those of the request
 * without streaming, "stream": false. mark (NULL for none) is the "prompt_cache" of the body,
 * JSON text: it changes the price of a request and not its answer, so key and entry are
 * without it too. */
static tld_json_obj *ai__call(ai__backend *be, const char *ep, const char *model, tld_json_obj *req,
                              int fresh, ai__stream *st, const char *mark) {
    int backend = be->name[0] != 0;
    const char *where = backend ? be->name : AI__WHERE(ai__c);
    be->failed = 1;
    memset(&ai__t_last, 0, sizeof ai__t_last);
    ai__t_last.model = ai__kdup(model);
    ai__t_last.host = ai__kdup(where);
    if ((model && !ai__t_last.model) || !ai__t_last.host)
        return NULL; /* out of memory, status set */
    tld_debug("ai: %s %s @ %s", ep, model, where);
    if (!be->send && (ai__host_ok() || ai__server_up())) return NULL;
    if (ai__c->cache_on && ai__cache_open()) return NULL;
    char dg[200];
    if (backend) ai__backend_digest(be, dg, sizeof dg);
    else if (ai__model_info(model, dg, sizeof dg)) return NULL;
    tld_strbuf *body = NULL;
    if (ai__dump(req, &body, 0)) return NULL;

    char base[24], key[48], *hit = NULL;
    ai__key(base, ep, dg, TLD_STR(body));
    pthread_mutex_lock(&ai__cache_mu);
    int occ = ai__seen_next(base);
    if (occ > 0) {
        snprintf(key, sizeof key, "%s#%d", base, occ);
        const char *v = NULL;
        if (!fresh && !ai__c->fresh && ai__c->cache_on && ai__cache &&
            tld_hash_get(ai__cache, key, &v) == TLD_OK && v && !(hit = strdup(v)))
            occ = -1;
    }
    pthread_mutex_unlock(&ai__cache_mu);
    if (occ < 0) {
        tld_strbuf_free(body);
        ai__nomem();
        return NULL;
    }

    tld_json_obj *resp = NULL;
    if (hit) {
        int rc = ai__parse(hit, &resp);
        free(hit);
        tld_strbuf_free(body);
        if (rc) {
            if (ai__t_st == AI_OK) ai__fail(AI_EPARSE, "%s: cached reply is damaged", ep);
            ai__seen_release(base, occ);
            return NULL;
        }
        ai__t_last.from_cache = 1;
        ai__t_last.cost = AI_F(0);
        ai__count_replay();
        tld_debug("ai: %s answered from the cache", ep);
        if (ai__emit_whole(st, resp)) {
            tld_json_obj_free(resp);
            ai__seen_release(base, occ);
            return NULL;
        }
        ai__usage(ep, resp, &ai__t_last);
        ai__t_last.cost = AI_F(0); /* whatever it cost when it was stored */
        be->failed = 0;
        return resp;
    }

    double t0 = ai__now();
    tld_strbuf *rb = NULL;
    int rc = 0, lines = st && !be->send; /* a server streams lines */
    if (lines) { /* the same body but for "stream", which keeps its place */
        tld_json_val on = {.type = TLD_JSON_BOOL_TRUE, .value.b_num = 1},
                     off = {.type = TLD_JSON_BOOL_FALSE, .value.b_num = 0};
        tld_strbuf_free(body);
        body = NULL;
        if (tld_json_set_val(req, "stream", &on) != TLD_OK)
            rc = ai__nomem();
        else
            rc = ai__dump(req, &body, 0);
        if (tld_json_set_val(req, "stream", &off) != TLD_OK) rc = ai__nomem();
    }
    if (mark) { /* body is {"model":...}: one more member before its last brace */
        body->str[--body->len] = 0;
        if (tld_strbuf_append(body, ",\"prompt_cache\":") != TLD_OK || tld_strbuf_append(body, mark) != TLD_OK ||
            tld_strbuf_append(body, "}") != TLD_OK)
            rc = ai__nomem();
    }
    int sent = !rc;
    if (!rc) rc = ai__http(be, "POST", ep, TLD_STR(body), ai__c->timeout, st, &rb);
    ai__t_last.seconds = ai__now() - t0;
    if (lines) { /* the joined reply; after a failure it is dropped */
        if (rc) tld_json_obj_free(st->reply);
        else resp = st->reply;
        st->reply = NULL;
    } else if (!rc && ai__parse_buf(rb, &resp)) {
        rc = ai__t_st == AI_ENOMEM
                 ? -1
                 : ai__fail(AI_EPARSE, "POST %s: reply is not a JSON object", ep);
    }
    if (!rc) ai__usage(ep, resp, &ai__t_last);
    if (!rc && ai__emit_whole(st, resp)) {
        tld_json_obj_free(resp);
        resp = NULL;
        rc = -1;
    }
    if (sent) ai__count(&ai__t_last, !rc, backend);
    if (rc && !backend) ai__t_last.prompt_tokens = ai__t_last.output_tokens = 0; /* said of a reply only */
    tld_strbuf_free(rb);
    tld_strbuf_free(body);
    if (rc) {
        ai__seen_release(base, occ);
        tld_debug("ai: %s failed after %.1f s: %s", ep, ai__t_last.seconds, ai_error());
        return NULL;
    }
    tld_debug("ai: %s answered in %.1f s", ep, ai__t_last.seconds);
    if (ai__c->cache_on) ai__cache_store(key, ep, model, dg, req, resp,
                                          ai__t_last.seconds);
    be->failed = 0;
    return resp;
}

/* ai: request building */

/* Read the whole file at path into a new NUL-terminated buffer (*data, *len bytes,
 * free with free()). Returns 0, or 1 if the file does not exist and missing_ok is set,
 * or -1 with the error set. what names the file in messages ("image", "review"). */
/* The file at path in a new strbuf: 0, 1 when it does not exist and missing_ok, or a
 * failure status (AI_EIO, AI_ENOMEM). */
static int ai__slurp(const char *path, const char *what, int missing_ok, tld_strbuf **out) {
    *out = NULL;
    if (missing_ok && !tld_path_exists(path)) return 1;
    errno = 0;
    if (tld_path_read(path, out) != TLD_OK) {
        /* tld's message keeps errno */
        if (errno == ENOMEM) return ai__nomem();
        return ai__fail(AI_EIO, "cannot read %s %s", what, path);
    }
    if ((*out)->len > AI__MAX_BODY) {
        tld_strbuf_free(*out);
        *out = NULL;
        return ai__fail(AI_EIO, "%s %s is too large", what, path);
    }
    return 0;
}

static int ai__b64_file(const char *path, char **out) {
    *out = NULL;
    tld_strbuf *d = NULL;
    if (ai__slurp(path, "image", 0, &d)) return -1;
    size_t got = (size_t)d->len;
    char *o = malloc(4 * ((got + 2) / 3) + 1);
    if (!o) {
        tld_strbuf_free(d);
        return ai__nomem();
    }
    static const char t[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const unsigned char *u = (const unsigned char *)d->str;
    char *q = o;
    for (size_t i = 0; i < got; i += 3) {
        uint32_t v = (uint32_t)u[i] << 16 | (i + 1 < got ? (uint32_t)u[i + 1] << 8 : 0) |
                     (i + 2 < got ? u[i + 2] : 0);
        *q++ = t[v >> 18 & 63];
        *q++ = t[v >> 12 & 63];
        *q++ = i + 1 < got ? t[v >> 6 & 63] : '=';
        *q++ = i + 2 < got ? t[v & 63] : '=';
    }
    *q = 0;
    tld_strbuf_free(d);
    *out = o;
    return 0;
}

static int ai__add_images(tld_json_obj **obj, const ai_opts *o) {
    if (!o || !o->images) return 0;
    tld_json_arr *a = NULL;
    for (const char *const *p = o->images; *p; p++) {
        char *e = NULL;
        if (ai__b64_file(*p, &e) || ai__push(&a, TLD_JSTR(NULL, e))) {
            free(e);
            tld_json_arr_free(a);
            return -1;
        }
        free(e);
    }
    return ai__put(obj, TLD_JARR("images", a));
}

/* Model options, plus TLD_AI_NUM_CTX when the caller did not set num_ctx and the model is not
 * a backend's. */
static int ai__add_options(tld_json_obj **req, const ai_opts *o, const ai__backend *be) {
    tld_json_obj *op = NULL;
    int rc = 0;
    if (o->temperature.set) rc = rc || ai__put(&op, TLD_JNUM("temperature", o->temperature.v));
    if (o->top_p.set) rc = rc || ai__put(&op, TLD_JNUM("top_p", o->top_p.v));
    if (o->min_p.set) rc = rc || ai__put(&op, TLD_JNUM("min_p", o->min_p.v));
    if (o->top_k.set) rc = rc || ai__put(&op, TLD_JINT("top_k", o->top_k.v));
    if (o->seed.set) rc = rc || ai__put(&op, TLD_JINT("seed", o->seed.v));
    if (o->num_ctx.set)
        rc = rc || ai__put(&op, TLD_JINT("num_ctx", o->num_ctx.v));
    else if (ai__c->num_ctx > 0 && !be->name[0])
        rc = rc || ai__put(&op, TLD_JINT("num_ctx", ai__c->num_ctx));
    if (o->num_predict.set) rc = rc || ai__put(&op, TLD_JINT("num_predict", o->num_predict.v));
    if (!rc && o->stop) {
        tld_json_arr *a = NULL;
        for (const char *const *p = o->stop; *p && !rc; p++) rc = ai__push(&a, TLD_JSTR(NULL, *p));
        if (rc && a) tld_json_arr_free(a);
        if (!rc) rc = ai__put(&op, TLD_JARR("stop", a));
    }
    if (!rc && o->extra_options) {
        tld_json_obj *x = NULL;
        if (ai__parse(o->extra_options, &x)) {
            if (ai__t_st == AI_OK)
                rc = ai__fail(AI_EARG, "extra_options is not a JSON object: %.200s",
                              o->extra_options);
            else
                rc = -1;
        }
        if (!rc && !op && tld_json_obj_alloc(&op) != TLD_OK) rc = ai__nomem();
        /* a key already present (built-in or earlier) is replaced, a new one appended */
        for (int i = 0; !rc && x && i < x->n; i++) {
            const char *k = TLD_STR(x->key[i]);
            if (!*k || strpbrk(k, ".[")) {
                rc = ai__fail(AI_EARG, "extra_options: option name \"%.100s\" is empty or contains '.' or '['", k);
                break;
            }
            if (tld_json_set_val(op, k, x->v[i]) != TLD_OK) rc = ai__nomem();
        }
        tld_json_obj_free(x);
    }
    if (rc) {
        tld_json_obj_free(op);
        return -1;
    }
    if (op && op->n > 0) {
        if (ai__put(req, TLD_JOBJ("options", op))) return -1;
    } else if (op) {
        tld_json_obj_free(op);
    }
    if (o->think) {
        if (!strcmp(o->think, "true") || !strcmp(o->think, "false"))
            rc = ai__put(req, TLD_JBOOL("think", !strcmp(o->think, "true")));
        else
            rc = ai__put(req, TLD_JSTR("think", o->think));
    }
    if (!rc && o->keep_alive) rc = ai__put(req, TLD_JSTR("keep_alive", o->keep_alive));
    return rc;
}

/* The body of one /api/chat request in *req (the caller frees it, also on failure): messages
 * msgs (owned), "stream": false, format (owned, may be NULL), tools (owned, may be NULL), then
 * the options of o (already merged), in this key order, so a request without tools is byte for
 * byte what it was and cached replies still match. */
static int ai__chat_body(tld_json_obj **req, const ai_opts *o, const char *model, const ai__backend *be,
                         tld_json_arr *msgs, tld_json_obj *format, tld_json_arr *tools) {
    int rc = ai__put(req, TLD_JSTR("model", model));
    if (!rc) rc = ai__put(req, TLD_JARR("messages", msgs));
    else tld_json_arr_free(msgs);
    if (!rc) rc = ai__put(req, TLD_JBOOL("stream", 0));
    if (!rc && format) rc = ai__put(req, TLD_JOBJ("format", format));
    else tld_json_obj_free(format);
    if (!rc && tools) rc = ai__put(req, TLD_JARR("tools", tools));
    else tld_json_arr_free(tools);
    if (!rc) rc = ai__add_options(req, o, be);
    return rc;
}

/* The "prompt_cache" of a request to a backend as JSON text in *out, NULL for none. What the
 * requests of a conversation (talk) share is everything so far, and what text and struct
 * calls share is the system prompt. */
static int ai__prompt_cache(const ai_opts *o, int talk, tld_strbuf **out) {
    const char *ttl = o->prompt_cache ? o->prompt_cache : talk ? "5m" : "off";
    *out = NULL;
    if (!strcmp(ttl, "off")) return 0;
    tld_json_obj *p = NULL;
    int rc = ai__put(&p, TLD_JSTR("ttl", ttl)) ||
             ai__put(&p, TLD_JSTR("upto", !talk && o->system ? "system" : "end")) || ai__dump(p, out, 0);
    tld_json_obj_free(p);
    return rc ? -1 : 0;
}

/* One /api/chat request (see ai__chat_body) of a conversation (talk) or a single call. With st
 * the reply is streamed (see ai__call). Returns the reply (caller frees) or NULL with the
 * status set; sets ai_last(). */
static tld_json_obj *ai__chat_send(const ai_opts *o, const char *model, ai__backend *be, int talk,
                                   tld_json_arr *msgs, tld_json_obj *format, tld_json_arr *tools,
                                   ai__stream *st) {
    tld_json_obj *req = NULL, *r = NULL;
    tld_strbuf *mark = NULL;
    be->failed = 1;
    if (!ai__chat_body(&req, o, model, be, msgs, format, tools) &&
        !(be->name[0] && ai__prompt_cache(o, talk, &mark))) {
        r = ai__call(be, "/api/chat", model, req, o->fresh, st, mark ? TLD_STR(mark) : NULL);
        if (r) {
            const char *th = ai__str(r, "message.thinking");
            if (th && *th && !(ai__t_last.thinking = ai__kdup(th))) {
                tld_json_obj_free(r);
                r = NULL;
            }
        }
    }
    tld_strbuf_free(mark);
    tld_json_obj_free(req);
    return r;
}

/* The messages of a single call in *msgs, new: o->system, if set, and prompt with o->images. */
static int ai__chat_msgs(const ai_opts *o, const char *prompt, tld_json_arr **msgs) {
    tld_json_obj *sys = NULL, *user = NULL;
    int rc = 0;
    *msgs = NULL;
    if (o->system) {
        rc = ai__put(&sys, TLD_JSTR("role", "system")) || ai__put(&sys, TLD_JSTR("content", o->system));
        if (rc && sys) tld_json_obj_free(sys);
        if (!rc) rc = ai__push(msgs, TLD_JOBJ(NULL, sys));
    }
    if (!rc) {
        rc = ai__put(&user, TLD_JSTR("role", "user")) || ai__put(&user, TLD_JSTR("content", prompt)) ||
             ai__add_images(&user, o);
        if (rc && user) tld_json_obj_free(user);
        if (!rc) rc = ai__push(msgs, TLD_JOBJ(NULL, user));
    }
    if (rc) {
        tld_json_arr_free(*msgs);
        *msgs = NULL;
    }
    return rc ? -1 : 0;
}

/* The text of a reply of /api/chat, malloc'd, or NULL with the status set. */
static char *ai__content(tld_json_obj *r) {
    char *out = NULL;
    const char *c = ai__str(r, "message.content");
    if (!c)
        ai__fail(AI_EPARSE, "/api/chat: no message content in the reply");
    else if (!(out = strdup(c)))
        ai__nomem();
    return out;
}

/* One chat turn with the settings of ai__llm. format (owned, may be NULL) is a JSON schema.
 * Returns malloc'd content or NULL. */
static char *ai__chat(const ai_opts *o, const char *model, ai__backend *be, const char *prompt,
                      tld_json_obj *format) {
    tld_json_arr *msgs = NULL;
    be->failed = 1;
    if (ai__chat_msgs(o, prompt, &msgs)) {
        tld_json_obj_free(format);
        return NULL;
    }
    ai__stream st = {.fn = o->on_text, .arg = o->on_text_arg};
    int streams = st.fn && !format; /* a struct is not streamed */
    tld_json_obj *r = ai__chat_send(o, model, be, 0, msgs, format, NULL, streams ? &st : NULL);
    char *out = r ? ai__content(r) : NULL;
    tld_json_obj_free(r);
    return out;
}

/* ai: text */

static char *ai__text(const ai_opts *o, const char *fmt, va_list ap) {
    if (!fmt) {
        ai__fail(AI_EARG, "ai_text: NULL format");
        return NULL;
    }
    char *p = ai__vfmt(fmt, ap);
    if (!p || ai__enter()) {
        free(p);
        return NULL;
    }
    ai_opts m;
    ai__backend be;
    const char *model = ai__llm(o, NULL, &m, &be);
    char *r = ai__chat(&m, model, &be, p, NULL);
    ai__leave();
    free(p);
    return ai__keep(r);
}

const char *(ai_text_with)(const ai_opts *o, const char *fmt, ...) {
    ai__begin();
    va_list ap;
    va_start(ap, fmt);
    char *r = ai__text(o, fmt, ap);
    va_end(ap);
    return r;
}

const char *(ai_text)(const char *fmt, ...) {
    ai__begin();
    va_list ap;
    va_start(ap, fmt);
    char *r = ai__text(NULL, fmt, ap);
    va_end(ap);
    return r;
}

/* ai: structs */

/* The record a list-of-records member holds: .of, or what AI_STRUCT's of_fn gives. */
static const ai_type *ai__of(const ai_field *f) {
    return f->of ? f->of : f->of_fn ? f->of_fn() : NULL;
}

static tld_json_obj *ai__schema(const ai_type *t);

/* The schema of one member: {"type", "description"}; for a list also "items" and, when
 * they are set, "minItems" and "maxItems"; for a string, or in the items of a list of
 * strings, "maxLength" when max_len is set. */
static tld_json_obj *ai__schema_field(const ai_field *f) {
    static const char *js[] = {"string", "number", "integer", "boolean"};
    tld_json_obj *p = NULL, *items = NULL;
    int rc;
    if (!f->list) {
        rc = ai__put(&p, TLD_JSTR("type", js[f->kind]));
        if (!rc && f->max_len > 0) rc = ai__put(&p, TLD_JINT("maxLength", f->max_len));
    } else {
        if (f->kind == AI_T_rec) {
            if (!(items = ai__schema(ai__of(f)))) return NULL;
            rc = 0;
        } else {
            rc = ai__put(&items, TLD_JSTR("type", js[f->kind]));
            if (!rc && f->max_len > 0) rc = ai__put(&items, TLD_JINT("maxLength", f->max_len));
        }
        if (!rc) rc = ai__put(&p, TLD_JSTR("type", "array"));
        if (!rc) {
            rc = ai__put(&p, TLD_JOBJ("items", items));
            items = NULL;
        }
        tld_json_obj_free(items);
        if (!rc && f->min > 0) rc = ai__put(&p, TLD_JINT("minItems", f->min));
        if (!rc && f->max > 0) rc = ai__put(&p, TLD_JINT("maxItems", f->max));
    }
    if (!rc) rc = ai__put(&p, TLD_JSTR("description", f->desc ? f->desc : ""));
    if (rc) {
        tld_json_obj_free(p);
        return NULL;
    }
    return p;
}

/* The schema of a record. "required" names the members that are not optional, and is left
 * out when there are none. */
static tld_json_obj *ai__schema(const ai_type *t) {
    tld_json_obj *s = NULL, *props = NULL;
    tld_json_arr *req = NULL;
    int rc = ai__put(&s, TLD_JSTR("type", "object"));
    if (!rc && tld_json_obj_alloc(&props) != TLD_OK) rc = ai__nomem();
    for (int i = 0; !rc && i < t->n; i++) {
        tld_json_obj *p = ai__schema_field(&t->f[i]);
        if (!p) rc = -1;
        if (!rc) rc = ai__put(&props, TLD_JOBJ(t->f[i].name, p));
        if (!rc && !t->f[i].opt) rc = ai__push(&req, TLD_JSTR(NULL, t->f[i].name));
    }
    if (!rc) {
        rc = ai__put(&s, TLD_JOBJ("properties", props));
        props = NULL;
    }
    if (!rc && req) {
        rc = ai__put(&s, TLD_JARR("required", req));
        req = NULL;
    }
    tld_json_obj_free(props);
    tld_json_arr_free(req);
    if (rc) {
        tld_json_obj_free(s);
        return NULL;
    }
    return s;
}

/* The allocations made while one reply is unpacked into a struct (strings and list
 * arrays): all move into the arena when the reply fits, all are freed when it does not. */
typedef struct { void **p; size_t n, cap; } ai__bag;

/* Takes ownership of p (NULL: an allocation that failed). On failure frees p and
 * returns NULL (AI_ENOMEM). */
static void *ai__bag_add(ai__bag *b, void *p) {
    if (p && b->n == b->cap) {
        size_t cap = b->cap ? 2 * b->cap : 16;
        void **q = realloc(b->p, cap * sizeof *q);
        if (!q) {
            free(p);
            p = NULL;
        } else {
            b->p = q;
            b->cap = cap;
        }
    }
    if (!p) {
        ai__nomem();
        return NULL;
    }
    return b->p[b->n++] = p;
}

static void ai__bag_free(ai__bag *b) {
    for (size_t i = 0; i < b->n; i++) free(b->p[i]);
    free(b->p);
    *b = (ai__bag){0};
}

/* Move everything into the arena. On failure (-1) part of it may be there already, to
 * be freed by ai_reset(), and the rest is freed. */
static int ai__bag_keep(ai__bag *b) {
    int rc = 0;
    for (size_t i = 0; i < b->n; i++)
        if (!ai__keep(b->p[i])) rc = -1;
    b->n = 0;
    ai__bag_free(b);
    return rc;
}

/* One JSON value v as a str, num, int or bool. With dst, write the C value there (a
 * string is copied into bag); without, add it to the object *jo under key, or to the
 * array *ja. 0, 1 when v is not of that kind, -1 on failure. */
static int ai__scalar(ai_kind kind, const tld_json_val *v, void *dst, ai__bag *bag,
                      tld_json_obj **jo, tld_json_arr **ja, const char *key) {
    double x;
    long l;
    int b;
    switch (kind) {
    case AI_T_str:
        if (v->type != TLD_JSON_STR || !v->value.str) return 1;
        if (dst) {
            char *c = ai__bag_add(bag, strdup(TLD_STR(v->value.str)));
            if (!c) return -1;
            *(const char **)dst = c;
            return 0;
        }
        return ai__add(jo, ja, TLD_JSTR(key, TLD_STR(v->value.str)));
    case AI_T_num:
        if (v->type == TLD_JSON_DBL) x = v->value.d_num;
        else if (v->type == TLD_JSON_INT) x = (double)v->value.i_num;
        else return 1;
        if (dst) {
            *(double *)dst = x;
            return 0;
        }
        return ai__add(jo, ja, TLD_JNUM(key, x));
    case AI_T_int:
        if (v->type == TLD_JSON_INT) {
            l = (long)v->value.i_num;
        } else if (v->type == TLD_JSON_DBL) { /* an integer outside int32_t */
            x = v->value.d_num;
            if (!isfinite(x) || x != floor(x) || x < (double)LONG_MIN || x >= -(double)LONG_MIN)
                return 1;
            l = (long)x;
        } else {
            return 1;
        }
        if (dst) {
            *(long *)dst = l;
            return 0;
        }
        return ai__add(jo, ja, TLD_JINT(key, l));
    case AI_T_bool:
        if (v->type != TLD_JSON_BOOL_TRUE && v->type != TLD_JSON_BOOL_FALSE) return 1;
        b = v->type == TLD_JSON_BOOL_TRUE;
        if (dst) {
            *(int *)dst = b;
            return 0;
        }
        return ai__add(jo, ja, TLD_JBOOL(key, b));
    default:
        return 1;
    }
}

/* A place in a reply, for messages: the record's name, then one link per member (name)
 * or list element (idx), each on the stack of the function that looks there. The text,
 * as notes.issues[1].risk, is written only when a message is. */
typedef struct ai__at {
    const struct ai__at *up;
    const char *name; /* NULL for a list element */
    int idx;
} ai__at;

/* Write the place at into buf[n]; the length written, below n. */
static size_t ai__at_put(const ai__at *at, char *buf, size_t n) {
    size_t k = at->up ? ai__at_put(at->up, buf, n) : 0;
    int w = at->name ? snprintf(buf + k, n - k, at->up ? ".%s" : "%s", at->name)
                     : snprintf(buf + k, n - k, "[%d]", at->idx);
    if (w > 0) k += (size_t)w;
    return k < n ? k : n - 1;
}

/* AI_ESCHEMA, with the place at followed by the message fmt. -1. */
static int ai__fail_at(const ai__at *at, const char *fmt, ...) {
    size_t k = ai__at_put(at, ai__t_err, sizeof ai__t_err);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(ai__t_err + k, sizeof ai__t_err - k, fmt, ap);
    va_end(ap);
    ai__t_st = AI_ESCHEMA;
    return -1;
}

static int ai__unpack_rec(const ai_type *t, tld_json_obj *j, void *out, tld_json_obj **jo,
                          ai__bag *bag, const ai__at *up);

/* 0, or -1 (AI_ESCHEMA, naming at) when v is a string with more characters than f's
 * max_len. Characters are Unicode code points, as JSON Schema counts maxLength; the
 * parser has decoded the string to well-formed UTF-8, so they are the bytes that do not
 * continue a sequence. */
static int ai__too_long(const ai_field *f, const tld_json_val *v, const ai__at *at) {
    if (f->max_len <= 0 || v->type != TLD_JSON_STR || !v->value.str) return 0;
    const tld_strbuf *s = v->value.str;
    long n = 0;
    for (int32_t i = 0; i < s->len; i++) n += (s->str[i] & 0xC0) != 0x80;
    return n > f->max_len ? ai__fail_at(at, ": %ld characters, at most %d allowed", n, f->max_len) : 0;
}

/* The list member f from the JSON value v; at names the member in messages. With dst
 * (the member in a struct), write n and a new array of the elements; without, add the
 * checked array to *jo. 0, 1 when v is not an array, -1 on failure (an element that
 * does not fit, or a number of entries outside f's bounds, is AI_ESCHEMA). */
static int ai__unpack_list(const ai_field *f, const tld_json_val *v, void *dst,
                           tld_json_obj **jo, ai__bag *bag, const ai__at *at) {
    static const size_t size[] = {sizeof(char *), sizeof(double), sizeof(long), sizeof(int)};
    if (v->type != TLD_JSON_ARR || !v->value.arr) return 1;
    const tld_json_arr *a = v->value.arr;
    if (f->min > 0 && a->n < f->min)
        return ai__fail_at(at, ": %d entries, at least %d needed", a->n, f->min);
    if (f->max > 0 && a->n > f->max)
        return ai__fail_at(at, ": %d entries, at most %d allowed", a->n, f->max);
    const ai_type *sub = f->kind == AI_T_rec ? ai__of(f) : NULL;
    size_t es = sub ? sub->size : size[f->kind];
    tld_json_arr *ja = NULL;
    char *items = NULL;
    int rc = 0;
    if (dst && a->n > 0 && !(items = ai__bag_add(bag, calloc((size_t)a->n, es)))) return -1;
    for (int i = 0; i < a->n && !rc; i++) {
        const tld_json_val *e = a->v[i];
        void *ed = items ? items + (size_t)i * es : NULL;
        const ai__at el = {.up = at, .idx = i};
        if (!sub) {
            rc = ai__scalar(f->kind, e, ed, bag, NULL, &ja, NULL);
            if (rc > 0) rc = ai__fail_at(&el, " has the wrong type");
            if (!rc) rc = ai__too_long(f, e, &el);
            continue;
        }
        tld_json_obj *eo = NULL;
        if (e->type != TLD_JSON_OBJ || !e->value.obj)
            rc = ai__fail_at(&el, " is not an object");
        else
            rc = ai__unpack_rec(sub, e->value.obj, ed, dst ? NULL : &eo, bag, &el);
        if (!rc && !dst) rc = ai__push(&ja, TLD_JOBJ(NULL, eo));
    }
    if (!rc && dst) { /* every list type is an int and a pointer, as ai_strs */
        ai_strs l = {a->n, (const char *const *)(void *)items};
        memcpy(dst, &l, sizeof l);
    } else if (!rc) {
        if (!ja && tld_json_arr_alloc(&ja) != TLD_OK) rc = ai__nomem(); /* an empty list */
        if (!rc) {
            rc = ai__put(jo, TLD_JARR(f->name, ja));
            ja = NULL;
        }
    }
    tld_json_arr_free(ja);
    return rc;
}

/* Where .v is in an optional member, after .set: the member types of opt(kind). */
static size_t ai__opt_v(const ai_field *f) {
    typedef struct { int set; ai_strs v; } list; /* every list type is laid out as ai_strs */
    static const size_t off[] = {offsetof(ai_s, v), offsetof(ai_f, v), offsetof(ai_i, v),
                                 offsetof(ai_b, v)};
    return f->list ? offsetof(list, v) : off[f->kind];
}

/* Check the object j against t; up is its place, for messages. With out (t->size zeroed
 * bytes), write the members into it. Without out, set *jo to a new object holding
 * exactly t's members, in t's order (the caller frees it). An optional member that is
 * missing or null stays zeroed, or is not in the new object. 0 or -1. */
static int ai__unpack_rec(const ai_type *t, tld_json_obj *j, void *out, tld_json_obj **jo,
                          ai__bag *bag, const ai__at *up) {
    tld_json_obj *res = NULL;
    int rc = 0;
    for (int i = 0; i < t->n && !rc; i++) {
        const ai_field *f = &t->f[i];
        void *dst = out ? (char *)out + f->off : NULL;
        tld_json_val *v = NULL;
        const ai__at at = {.up = up, .name = f->name};
        int found = tld__json_path_resolve(j, f->name, &v) == TLD_OK && v;
        if (f->opt) {
            if (!found || v->type == TLD_JSON_NULL) continue;
            if (dst) {
                *(int *)dst = 1; /* .set */
                dst = (char *)dst + ai__opt_v(f);
            }
        }
        if (!found) rc = 1;
        else if (f->list) rc = ai__unpack_list(f, v, dst, &res, bag, &at);
        else if (!(rc = ai__scalar(f->kind, v, dst, bag, &res, NULL, f->name)))
            rc = ai__too_long(f, v, &at);
        if (rc > 0) rc = ai__fail_at(&at, f->opt ? " has the wrong type" : " missing or wrong type");
    }
    if (!rc && !out && !res && tld_json_obj_alloc(&res) != TLD_OK) rc = ai__nomem(); /* {} */
    if (rc) tld_json_obj_free(res);
    else if (!out) *jo = res;
    return rc;
}

/* Check the reply text against t. With out (a scratch struct of t->size bytes), write
 * the members into it: its strings and list arrays are new allocations in bag, which
 * the caller frees on failure and moves into the arena on success. Without out, set *jo
 * to a new object holding exactly t's members, in t's order (the caller frees it). */
static int ai__unpack(void *out, tld_json_obj **jo, const ai_type *t, const char *text,
                      ai__bag *bag) {
    tld_json_obj *j = NULL;
    if (out) memset(out, 0, t->size);
    if (ai__parse(text, &j)) {
        if (ai__t_st == AI_OK || ai__t_st == AI_EPARSE)
            ai__fail(AI_EPARSE, "%s: reply is not a JSON object", t->name);
        return -1;
    }
    const ai__at root = {.name = t->name};
    int rc = ai__unpack_rec(t, j, out, jo, bag, &root);
    tld_json_obj_free(j);
    return rc;
}

/* The number of attempts at a reply that fits: one, and the extra attempts of o. */
static int ai__tries(const ai_opts *o) {
    return 1 + (o->max_retries.set ? (o->max_retries.v > 0 ? (int)o->max_retries.v : 0)
                                   : (o->retries > 0 ? o->retries : 2));
}

/* A request to a backend that failed is not made again: each may cost money, and a refusal or
 * a bad key stays one. A reply that does not fit is asked for again wherever it came from. */
static int ai__give_up(const ai__backend *be) { return be->name[0] && be->failed; }

/* The prompt that asks for a t, malloc'd, and t's schema in *sch (the caller frees both), or
 * NULL with the status set. */
static char *ai__fill_prompt(const ai_type *t, const char *task, tld_json_obj **sch) {
    tld_strbuf *txt = NULL;
    char *prompt = NULL;
    if (!(*sch = ai__schema(t)) || ai__dump(*sch, &txt, 0)) return NULL;
    size_t pn = strlen(task) + (size_t)txt->len + 64;
    if ((prompt = malloc(pn)))
        snprintf(prompt, pn, "%s\n\nRespond with JSON matching this schema:\n%s", task, TLD_STR(txt));
    else
        ai__nomem();
    tld_strbuf_free(txt);
    return prompt;
}

/* The work of ai_fill and ai_fill_dyn, between ai__enter and ai__leave: ask for t with
 * the prompt fmt/ap, retrying replies that do not fit. With out, fill the struct at out
 * (zeroed on failure); otherwise set *json to the checked reply as compact JSON text in
 * library memory. 0 or -1. */
static int ai__fill_run(void *out, const char **json, const ai_type *t, const ai_opts *o,
                        const char *fmt, va_list ap) {
    ai_opts merged; /* retries and max_retries may come from the defaults */
    ai__backend be;
    const char *model = ai__llm(o, NULL, &merged, &be);
    o = &merged;
    char *task = ai__vfmt(fmt, ap);
    tld_json_obj *sch = NULL, *jo = NULL;
    char *prompt = task ? ai__fill_prompt(t, task, &sch) : NULL;
    tld_strbuf *jtxt = NULL;
    void *tmp = NULL;
    ai__bag bag = {0};
    int rc = -1;
    if (!prompt) goto out;
    if (out && !(tmp = calloc(1, t->size))) {
        ai__nomem();
        goto out;
    }
    int tries = ai__tries(o);
    for (int k = 0; k < tries && rc; k++) {
        tld_json_obj *fmt_copy = NULL;
        if (tld_json_obj_copy(&fmt_copy, sch) != TLD_OK) {
            ai__nomem();
            break;
        }
        ai__begin();
        char *r = ai__chat(o, model, &be, prompt, fmt_copy);
        if (r) {
            rc = ai__unpack(tmp, out ? NULL : &jo, t, r, &bag);
            if (rc) ai__bag_free(&bag);
        }
        free(r);
        if (ai__t_st == AI_ENOMEM || ai__give_up(&be)) break;
    }
    if (!rc && out) { /* the struct is complete: its strings and lists go to the arena */
        rc = ai__bag_keep(&bag);
        if (!rc) memcpy(out, tmp, t->size);
    } else if (!rc) {
        char *s = NULL;
        rc = ai__dump(jo, &jtxt, 0);
        if (!rc && !(s = ai__kdup(TLD_STR(jtxt)))) rc = -1;
        if (!rc) *json = s;
    }
out:
    free(task);
    free(prompt);
    free(tmp);
    ai__bag_free(&bag);
    tld_strbuf_free(jtxt);
    tld_json_obj_free(sch);
    tld_json_obj_free(jo);
    return rc ? -1 : 0;
}

int ai__fill(void *out, const ai_type *t, const ai_opts *o, const char *fmt, ...) {
    ai__begin();
    if (!out || !t) {
        ai__fail(AI_EARG, "ai_fill: NULL argument");
        return TLD_FAIL;
    }
    memset(out, 0, t->size);
    if (!fmt) {
        ai__fail(AI_EARG, "ai_fill: NULL format");
        return TLD_FAIL;
    }
    if (ai__enter()) return TLD_FAIL;
    va_list ap;
    va_start(ap, fmt);
    int rc = ai__fill_run(out, NULL, t, o, fmt, ap);
    va_end(ap);
    ai__leave();
    return rc ? TLD_FAIL : TLD_OK;
}

/* ai: requests for a companion header that sends them itself (see ai__ask) */

void ai__ask_free(ai__ask *a) {
    if (!a) return;
    free(a->endpoint);
    free(a->model);
    free(a->digest);
    free(a->body);
    free(a->prompt_cache);
    *a = (ai__ask){0};
}

int ai__ask_make(const ai_opts *o, const ai_type *t, const char *prompt, ai__ask *a) {
    ai__begin();
    *a = (ai__ask){0};
    if (!prompt) {
        ai__fail(AI_EARG, "NULL prompt");
        return TLD_FAIL;
    }
    if (ai__enter()) return TLD_FAIL;
    ai_opts m;
    ai__backend be;
    const char *model = ai__llm(o, NULL, &m, &be);
    tld_json_obj *req = NULL, *sch = NULL;
    tld_json_arr *msgs = NULL;
    tld_strbuf *body = NULL, *mark = NULL;
    char *full = NULL, dg[200];
    int rc = -1;
    if (!be.name[0]) {
        ai__fail(AI_EARG, "%.200s is not a model of a backend (see ai_backend)", model);
        goto out;
    }
    if (t && !(full = ai__fill_prompt(t, prompt, &sch))) goto out;
    if (ai__chat_msgs(&m, t ? full : prompt, &msgs)) goto out;
    rc = ai__chat_body(&req, &m, model, &be, msgs, sch, NULL);
    sch = NULL;
    if (rc || (rc = ai__prompt_cache(&m, 0, &mark)) || (rc = ai__dump(req, &body, 0))) goto out;
    ai__backend_digest(&be, dg, sizeof dg);
    ai__key(a->base, "/api/chat", dg, TLD_STR(body));
    a->fresh = m.fresh || ai__c->fresh;
    if (!(a->endpoint = strdup("/api/chat")) || !(a->model = strdup(model)) || !(a->digest = strdup(dg)) ||
        !(a->body = strdup(TLD_STR(body))) || (mark && !(a->prompt_cache = strdup(TLD_STR(mark)))))
        rc = ai__nomem();
out:
    if (rc) ai__ask_free(a);
    free(full);
    tld_strbuf_free(body);
    tld_strbuf_free(mark);
    tld_json_obj_free(sch);
    tld_json_obj_free(req);
    ai__leave();
    return rc ? TLD_FAIL : TLD_OK;
}

int ai__ask_cached(const ai__ask *a, int n, char **reply) {
    ai__begin();
    *reply = NULL;
    if (ai__enter()) return -1;
    int rc = ai__c->cache_on ? ai__cache_open() : 0;
    if (!rc && ai__c->cache_on) {
        char key[48];
        const char *v = NULL;
        snprintf(key, sizeof key, "%s#%d", a->base, n);
        pthread_mutex_lock(&ai__cache_mu);
        if (ai__cache && tld_hash_get(ai__cache, key, &v) == TLD_OK && v)
            rc = (*reply = strdup(v)) ? 1 : ai__nomem();
        pthread_mutex_unlock(&ai__cache_mu);
    }
    ai__leave();
    return rc;
}

int ai__ask_store(const ai__ask *a, int n, const char *reply) {
    ai__begin();
    if (ai__enter()) return TLD_FAIL;
    tld_json_obj *req = NULL, *resp = NULL;
    int rc = 0;
    if (ai__c->cache_on) {
        char key[48], why[1200];
        snprintf(key, sizeof key, "%s#%d", a->base, n);
        rc = ai__cache_open();
        if (!rc && (ai__parse(a->body, &req) || ai__parse(reply, &resp)))
            rc = ai__t_st == AI_ENOMEM ? -1 : ai__fail(AI_EPARSE, "%s: reply is not a JSON object", a->endpoint);
        if (!rc && (rc = ai__cache_put(key, a->endpoint, a->model, a->digest, req, resp, 0, 1, why)))
            rc = ai__fail(rc, "%s", why);
    }
    tld_json_obj_free(req);
    tld_json_obj_free(resp);
    ai__leave();
    return rc ? TLD_FAIL : TLD_OK;
}

int ai__ask_read(const ai__ask *a, const char *reply, int replay, const ai_type *t, void *out,
                 const char **text) {
    const char *colon = strchr(a->digest, ':'), *name = colon ? colon + 1 : a->digest; /* backend:NAME */
    tld_json_obj *r = NULL;
    ai__bag bag = {0};
    void *tmp = NULL;
    char *s = NULL;
    int rc = -1;
    ai__begin();
    if (t) memset(out, 0, t->size);
    else *text = NULL;
    memset(&ai__t_last, 0, sizeof ai__t_last);
    if (!(ai__t_last.model = ai__kdup(a->model)) || !(ai__t_last.host = ai__kdup(name))) return TLD_FAIL;
    if (ai__parse(reply, &r)) {
        if (ai__t_st != AI_ENOMEM) ai__fail(AI_EPARSE, "%s: reply is not a JSON object", a->endpoint);
        return TLD_FAIL;
    }
    ai__usage(a->endpoint, r, &ai__t_last);
    if (replay) {
        ai__t_last.cost = AI_F(0);
        ai__t_last.from_cache = 1;
    }
    if (ai__str(r, "error")) {
        ai__backend_error(name, 0, r, NULL);
        goto done;
    }
    const char *th = ai__str(r, "message.thinking");
    if (th && *th && !(ai__t_last.thinking = ai__kdup(th))) goto done;
    if (!(s = ai__content(r))) goto done;
    if (!t) {
        rc = (*text = ai__keep(s)) ? 0 : -1;
        s = NULL;
    } else if (!(tmp = calloc(1, t->size))) {
        ai__nomem();
    } else if (!ai__unpack(tmp, NULL, t, s, &bag) && !ai__bag_keep(&bag)) {
        memcpy(out, tmp, t->size);
        rc = 0;
    }
done:
    ai__bag_free(&bag);
    free(tmp);
    free(s);
    tld_json_obj_free(r);
    return rc ? TLD_FAIL : TLD_OK;
}

int ai__ask_count(const char *reply) {
    ai_info l = {0};
    tld_json_obj *r = NULL;
    ai__begin();
    if (ai__parse(reply, &r)) {
        if (ai__t_st != AI_ENOMEM) ai__fail(AI_EPARSE, "/api/chat: reply is not a JSON object");
        return TLD_FAIL;
    }
    ai__usage("/api/chat", r, &l);
    ai__count(&l, !ai__jfind(r, "error"), 1);
    tld_json_obj_free(r);
    return TLD_OK;
}

double ai__ask_timeout(void) {
    ai__begin();
    if (ai__enter()) return -1;
    double s = ai__c->timeout;
    ai__leave();
    return s;
}

/* A name in a run-time description: non-empty; letters, digits, '_' and '-' (tld's JSON
 * paths cannot address keys with '.' or '['). */
static int ai__name_ok(const char *s) {
    if (!s || !*s) return 0;
    for (; *s; s++)
        if (!isalnum((unsigned char)*s) && *s != '_' && *s != '-') return 0;
    return 1;
}

/* A record being checked and the records that contain it, innermost first. */
typedef struct ai__nest { const ai_type *t; const struct ai__nest *up; } ai__nest;

static int ai__check_type(const ai_type *t, const ai__nest *up) {
    if (!t) return ai__fail(AI_EARG, "NULL type");
    if (!ai__name_ok(t->name))
        return ai__fail(AI_EARG, "bad type name '%.40s'", t->name ? t->name : "(null)");
    for (const ai__nest *a = up; a; a = a->up)
        if (a->t == t) return ai__fail(AI_EARG, "%s: a record cannot contain itself", t->name);
    if (t->n < 1 || !t->f) return ai__fail(AI_EARG, "%s: no members", t->name);
    const ai__nest here = {t, up};
    for (int i = 0; i < t->n; i++) {
        const ai_field *f = &t->f[i];
        if (!ai__name_ok(f->name))
            return ai__fail(AI_EARG, "%s: bad member name '%.40s'", t->name,
                            f->name ? f->name : "(null)");
        if ((int)f->kind < (int)AI_T_str || (int)f->kind > (int)AI_T_rec)
            return ai__fail(AI_EARG, "%s.%s: unknown kind %d", t->name, f->name, (int)f->kind);
        for (int k = 0; k < i; k++)
            if (!strcmp(t->f[k].name, f->name))
                return ai__fail(AI_EARG, "%s: member '%s' appears twice", t->name, f->name);
        if (!f->list && (f->min || f->max))
            return ai__fail(AI_EARG, "%s.%s: min and max are for lists", t->name, f->name);
        if (f->min < 0 || f->max < 0 || (f->max && f->min > f->max))
            return ai__fail(AI_EARG, "%s.%s: list bounds need 0 <= min <= max, not %d and %d",
                            t->name, f->name, f->min, f->max);
        if (f->max_len && f->kind != AI_T_str)
            return ai__fail(AI_EARG, "%s.%s: max_len is for strings", t->name, f->name);
        if (f->max_len < 0)
            return ai__fail(AI_EARG, "%s.%s: max_len needs 0 <= max_len, not %d", t->name,
                            f->name, f->max_len);
        if (f->kind == AI_T_rec) {
            if (!f->list || !ai__of(f))
                return ai__fail(AI_EARG, "%s.%s: a record member needs .list = 1 and .of",
                                t->name, f->name);
            if (ai__check_type(ai__of(f), &here)) return -1;
        }
    }
    return 0;
}

static const char *ai__fill_dyn_v(const ai_opts *o, const ai_type *t, const char *fmt,
                                  va_list ap) {
    if (ai__check_type(t, NULL)) return NULL;
    if (!fmt) {
        ai__fail(AI_EARG, "ai_fill_dyn: NULL format");
        return NULL;
    }
    if (ai__enter()) return NULL;
    const char *json = NULL;
    ai__fill_run(NULL, &json, t, o, fmt, ap);
    ai__leave();
    return json;
}

const char *(ai_fill_dyn)(const ai_type *t, const char *fmt, ...) {
    ai__begin();
    va_list ap;
    va_start(ap, fmt);
    const char *r = ai__fill_dyn_v(NULL, t, fmt, ap);
    va_end(ap);
    return r;
}

const char *(ai_fill_dyn_with)(const ai_opts *o, const ai_type *t, const char *fmt, ...) {
    ai__begin();
    va_list ap;
    va_start(ap, fmt);
    const char *r = ai__fill_dyn_v(o, t, fmt, ap);
    va_end(ap);
    return r;
}

/* ai: conversations with tools */

typedef struct { char *name; const ai_type *t; } ai__tool;
typedef struct { int tool; char *args; int answered; } ai__tcall; /* args: checked compact JSON */
struct ai_chat {
    ai_opts *o;          /* ai__opts_dup of the options, NULL for none */
    char *model;         /* o->model copied (ai__opts_dup drops .model) */
    tld_json_arr *msgs;  /* user, assistant (as returned) and tool messages, in order */
    tld_json_arr *tools; /* the "tools" array sent with each run; NULL while none */
    ai__tool *tool;
    int ntool;
    ai__tcall *call;     /* the calls of the last reply */
    int ncall;
};

static void ai__tcalls_free(ai__tcall *k, int n) {
    for (int i = 0; i < n; i++) free(k[i].args);
    free(k);
}

ai_chat *ai_chat_new(const ai_opts *o) {
    ai__begin();
    if (o && o->images) {
        ai__fail(AI_EARG, "ai_chat_new: a conversation sends no images");
        return NULL;
    }
    ai_chat *c = calloc(1, sizeof *c);
    if (!c || (o && (!(c->o = ai__opts_dup(o)) || (o->model && !(c->model = strdup(o->model)))))) {
        ai_chat_free(c);
        ai__nomem();
        return NULL;
    }
    return c;
}

void ai_chat_free(ai_chat *c) {
    if (!c) return;
    ai__opts_free(c->o);
    free(c->model);
    tld_json_arr_free(c->msgs);
    tld_json_arr_free(c->tools);
    for (int i = 0; i < c->ntool; i++) free(c->tool[i].name);
    free(c->tool);
    ai__tcalls_free(c->call, c->ncall);
    free(c);
}

int ai_chat_tool_dyn(ai_chat *c, const char *name, const char *desc, const ai_type *t) {
    ai__begin();
    if (!c || !desc) {
        ai__fail(AI_EARG, "ai_chat_tool: NULL argument");
        return TLD_FAIL;
    }
    if (!ai__name_ok(name)) {
        ai__fail(AI_EARG, "ai_chat_tool: bad tool name '%.40s'", name ? name : "(null)");
        return TLD_FAIL;
    }
    for (int i = 0; i < c->ntool; i++)
        if (!strcmp(c->tool[i].name, name)) {
            ai__fail(AI_EARG, "ai_chat_tool: '%s' is already a tool", name);
            return TLD_FAIL;
        }
    if (ai__check_type(t, NULL)) return TLD_FAIL;
    tld_json_obj *fn = NULL, *entry = NULL, *sch = ai__schema(t);
    char *nm = strdup(name);
    ai__tool *grown = sch && nm ? realloc(c->tool, ((size_t)c->ntool + 1) * sizeof *grown) : NULL;
    int rc = !grown;
    if (grown) c->tool = grown;
    if (!rc) rc = ai__put(&fn, TLD_JSTR("name", name)) || ai__put(&fn, TLD_JSTR("description", desc));
    if (!rc) {
        rc = ai__put(&fn, TLD_JOBJ("parameters", sch));
        sch = NULL;
    }
    if (!rc) rc = ai__put(&entry, TLD_JSTR("type", "function"));
    if (!rc) {
        rc = ai__put(&entry, TLD_JOBJ("function", fn));
        fn = NULL;
    }
    if (!rc) {
        rc = ai__push(&c->tools, TLD_JOBJ(NULL, entry));
        entry = NULL;
    }
    tld_json_obj_free(fn);
    tld_json_obj_free(entry);
    tld_json_obj_free(sch);
    if (rc) {
        free(nm);
        if (ai__t_st == AI_OK) ai__nomem();
        return TLD_FAIL;
    }
    c->tool[c->ntool++] = (ai__tool){nm, t};
    return TLD_OK;
}

/* 0, or -1 (AI_EARG) when a call of the last reply has no result yet. */
static int ai__chat_ready(const ai_chat *c) {
    for (int i = 0; i < c->ncall; i++)
        if (!c->call[i].answered)
            return ai__fail(AI_EARG, "call %d (%s) has no result", i, c->tool[c->call[i].tool].name);
    return 0;
}

/* Add {"role": role, "content": text} (and "tool_name" when not NULL) to c's messages. */
static int ai__chat_add(ai_chat *c, const char *role, const char *tool_name, const char *text) {
    tld_json_obj *m = NULL;
    int rc = ai__put(&m, TLD_JSTR("role", role));
    if (!rc && tool_name) rc = ai__put(&m, TLD_JSTR("tool_name", tool_name));
    if (!rc) rc = ai__put(&m, TLD_JSTR("content", text));
    if (rc) {
        tld_json_obj_free(m);
        return -1;
    }
    return ai__push(&c->msgs, TLD_JOBJ(NULL, m));
}

int (ai_chat_user)(ai_chat *c, const char *fmt, ...) {
    ai__begin();
    if (!c || !fmt) {
        ai__fail(AI_EARG, "ai_chat_user: NULL argument");
        return TLD_FAIL;
    }
    if (ai__chat_ready(c)) return TLD_FAIL;
    va_list ap;
    va_start(ap, fmt);
    char *text = ai__vfmt(fmt, ap);
    va_end(ap);
    if (!text) return TLD_FAIL;
    int rc = ai__chat_add(c, "user", NULL, text);
    free(text);
    return rc ? TLD_FAIL : TLD_OK;
}

int (ai_chat_result)(ai_chat *c, int i, const char *fmt, ...) {
    ai__begin();
    if (!c || !fmt) {
        ai__fail(AI_EARG, "ai_chat_result: NULL argument");
        return TLD_FAIL;
    }
    if (i < 0 || i >= c->ncall) {
        ai__fail(AI_EARG, "ai_chat_result: no call %d (the reply has %d)", i, c->ncall);
        return TLD_FAIL;
    }
    if (c->call[i].answered) {
        ai__fail(AI_EARG, "call %d already has a result", i);
        return TLD_FAIL;
    }
    for (int j = 0; j < i; j++) /* Ollama pairs results with calls by position */
        if (!c->call[j].answered) {
            ai__fail(AI_EARG, "call %d has no result yet: give results in call order", j);
            return TLD_FAIL;
        }
    va_list ap;
    va_start(ap, fmt);
    char *text = ai__vfmt(fmt, ap);
    va_end(ap);
    if (!text) return TLD_FAIL;
    int rc = ai__chat_add(c, "tool", c->tool[c->call[i].tool].name, text);
    free(text);
    if (rc) return TLD_FAIL;
    c->call[i].answered = 1;
    return TLD_OK;
}

/* Check the tool calls of a reply message against c's tools: *out gets *n calls (new,
 * free with ai__tcalls_free), each naming a tool of c with arguments checked against
 * its struct and stored as compact JSON. No "tool_calls" is no calls. 0, or -1 with
 * AI_ESCHEMA (AI_ENOMEM) and nothing allocated. Extra argument members are dropped;
 * "index" is ignored, array order is the call order. */
static int ai__chat_take(const ai_chat *c, tld_json_obj *msg, ai__tcall **out, int *n) {
    *out = NULL;
    *n = 0;
    tld_json_val *tc = ai__jfind(msg, "tool_calls");
    if (!tc || tc->type == TLD_JSON_NULL) return 0;
    if (tc->type != TLD_JSON_ARR || !tc->value.arr)
        return ai__fail(AI_ESCHEMA, "tool_calls is not an array");
    const tld_json_arr *a = tc->value.arr;
    if (a->n == 0) return 0;
    ai__tcall *k = calloc((size_t)a->n, sizeof *k);
    if (!k) return ai__nomem();
    for (int i = 0; i < a->n; i++) {
        const tld_json_val *e = a->v[i];
        tld_json_val *fv = e->type == TLD_JSON_OBJ ? ai__jfind(e->value.obj, "function") : NULL;
        const tld_json_obj *fn = fv && fv->type == TLD_JSON_OBJ ? fv->value.obj : NULL;
        const char *name = ai__jstr(fn, "name");
        int rc = 0;
        if (!fn) rc = ai__fail(AI_ESCHEMA, "tool_calls[%d]: no function", i);
        else if (!name) rc = ai__fail(AI_ESCHEMA, "tool_calls[%d]: the function name is not a string", i);
        else {
            int t = 0;
            while (t < c->ntool && strcmp(c->tool[t].name, name)) t++;
            tld_json_val *av = ai__jfind(fn, "arguments");
            tld_json_obj *jo = NULL;
            tld_strbuf *b = NULL;
            if (t == c->ntool) {
                rc = ai__fail(AI_ESCHEMA, "tool_calls[%d]: unknown tool '%.60s'", i, name);
            } else if (!av || av->type != TLD_JSON_OBJ || !av->value.obj) {
                rc = ai__fail(AI_ESCHEMA, "%s: arguments are not a JSON object", name);
            } else {
                const ai__at at = {.name = name};
                rc = ai__unpack_rec(c->tool[t].t, av->value.obj, NULL, &jo, NULL, &at);
                if (!rc) rc = ai__dump(jo, &b, 0);
                if (!rc && !(k[i].args = strdup(TLD_STR(b)))) rc = ai__nomem();
                k[i].tool = t;
            }
            tld_json_obj_free(jo);
            tld_strbuf_free(b);
        }
        if (rc) {
            ai__tcalls_free(k, a->n);
            return -1;
        }
    }
    *out = k;
    *n = a->n;
    return 0;
}

/* Apply one reply r of /api/chat to c: its calls are checked, the message is added as
 * returned, and the calls replace the last reply's. Returns the reply's text (library
 * memory) or NULL with the status set, and then c is as it was. */
static const char *ai__chat_accept(ai_chat *c, tld_json_obj *r) {
    tld_json_val *mv = ai__jfind(r, "message");
    if (!mv || mv->type != TLD_JSON_OBJ || !mv->value.obj) {
        ai__fail(AI_EPARSE, "/api/chat: no message in the reply");
        return NULL;
    }
    tld_json_obj *msg = mv->value.obj, *copy = NULL;
    ai__tcall *k = NULL;
    int nk = 0;
    if (ai__chat_take(c, msg, &k, &nk)) return NULL;
    const char *content = ai__jstr(msg, "content");
    if (!content && nk == 0) {
        ai__fail(AI_EPARSE, "/api/chat: no message content in the reply");
        return NULL;
    }
    char *text = ai__kdup(content ? content : "");
    if (!text || tld_json_obj_copy(&copy, msg) != TLD_OK) {
        if (text) ai__nomem();
        ai__tcalls_free(k, nk);
        return NULL;
    }
    if (ai__push(&c->msgs, TLD_JOBJ(NULL, copy))) {
        ai__tcalls_free(k, nk);
        return NULL;
    }
    ai__tcalls_free(c->call, c->ncall);
    c->call = k;
    c->ncall = nk;
    return text;
}

/* Take the "carry" out of the message m (see ai_backend) unless it is from the backend be:
 * one provider's data is not for another, nor for a local server. */
static void ai__drop_carry(tld_json_obj *m, const ai__backend *be) {
    tld_json_val *v = ai__jfind(m, "carry");
    const char *by = v && v->type == TLD_JSON_OBJ ? ai__jstr(v->value.obj, "by") : NULL;
    if (!by || !strcmp(by, be->name)) return;
    int i = 0;
    while (m->v[i] != v) i++;
    tld_strbuf *k = m->key[i];
    for (m->n--; i < m->n; i++) { /* its slot becomes the first free one */
        m->key[i] = m->key[i + 1];
        m->v[i] = m->v[i + 1];
    }
    m->key[i] = k;
    m->v[i] = v;
    tld_strbuf_clear(k);
    tld__json_val_clear(v);
}

const char *ai_chat_run(ai_chat *c) {
    ai__begin();
    if (!c) {
        ai__fail(AI_EARG, "ai_chat_run: NULL conversation");
        return NULL;
    }
    if (ai__chat_ready(c)) return NULL;
    const char *role = c->msgs && c->msgs->n > 0 && c->msgs->v[c->msgs->n - 1]->type == TLD_JSON_OBJ
                           ? ai__jstr(c->msgs->v[c->msgs->n - 1]->value.obj, "role")
                           : NULL;
    if (!role || (strcmp(role, "user") && strcmp(role, "tool"))) {
        ai__fail(AI_EARG, "ai_chat_run: the conversation must end in a user message or results");
        return NULL;
    }
    if (ai__enter()) return NULL;
    ai_opts m; /* images are never added: only ai__chat_msgs adds them */
    ai__backend be;
    const char *model = ai__llm(c->o, c->model, &m, &be);
    const char *out = NULL;
    int tries = ai__tries(&m);
    for (int k = 0; k < tries && !out; k++) {
        ai__begin();
        tld_json_arr *msgs = NULL, *tools = NULL;
        int rc = 0;
        if (m.system) {
            tld_json_obj *sys = NULL;
            rc = ai__put(&sys, TLD_JSTR("role", "system")) || ai__put(&sys, TLD_JSTR("content", m.system));
            if (!rc) rc = ai__push(&msgs, TLD_JOBJ(NULL, sys));
            else tld_json_obj_free(sys);
        }
        for (int i = 0; !rc && i < c->msgs->n; i++) {
            tld_json_obj *cp = NULL;
            if (tld_json_obj_copy(&cp, c->msgs->v[i]->value.obj) != TLD_OK) {
                rc = ai__nomem();
            } else {
                ai__drop_carry(cp, &be);
                rc = ai__push(&msgs, TLD_JOBJ(NULL, cp));
            }
        }
        if (!rc && c->tools && tld_json_arr_copy(&tools, c->tools) != TLD_OK) rc = ai__nomem();
        if (rc) {
            tld_json_arr_free(msgs);
            tld_json_arr_free(tools);
            break;
        }
        ai__stream st = {.fn = m.on_text, .arg = m.on_text_arg};
        tld_json_obj *r = ai__chat_send(&m, model, &be, 1, msgs, NULL, tools, st.fn ? &st : NULL);
        if (r) {
            out = ai__chat_accept(c, r);
            tld_json_obj_free(r);
        }
        /* text the caller has seen is not asked for again */
        if (ai__t_st == AI_ENOMEM || st.sent || ai__give_up(&be)) break;
    }
    ai__leave();
    return out;
}

int ai_chat_calls(const ai_chat *c) { return c ? c->ncall : 0; }

ai_call ai_chat_call(const ai_chat *c, int i) {
    ai__begin();
    ai_call none = {NULL, NULL};
    if (!c || i < 0 || i >= c->ncall) {
        ai__fail(AI_EARG, "ai_chat_call: no call %d", i);
        return none;
    }
    const char *name = ai__kdup(c->tool[c->call[i].tool].name);
    const char *args = name ? ai__kdup(c->call[i].args) : NULL;
    return args ? (ai_call){name, args} : none;
}

int ai__chat_args(const ai_chat *c, int i, void *out, const ai_type *t) {
    ai__begin();
    if (!c || !out || !t) {
        ai__fail(AI_EARG, "ai_chat_args: NULL argument");
        return TLD_FAIL;
    }
    memset(out, 0, t->size);
    if (i < 0 || i >= c->ncall) {
        ai__fail(AI_EARG, "ai_chat_args: no call %d (the reply has %d)", i, c->ncall);
        return TLD_FAIL;
    }
    const ai__tool *tool = &c->tool[c->call[i].tool];
    /* each translation unit has its own ai_type for a struct: compare what they describe */
    if (strcmp(tool->t->name, t->name) || tool->t->size != t->size || tool->t->n != t->n) {
        ai__fail(AI_EARG, "call %d is %s, whose arguments are not struct %s", i, tool->name, t->name);
        return TLD_FAIL;
    }
    void *tmp = calloc(1, t->size);
    ai__bag bag = {0};
    int rc = -1;
    if (!tmp) {
        ai__nomem();
    } else {
        rc = ai__unpack(tmp, NULL, t, c->call[i].args, &bag);
        if (rc) ai__bag_free(&bag);
        else rc = ai__bag_keep(&bag);
        if (!rc) memcpy(out, tmp, t->size);
    }
    free(tmp);
    return rc ? TLD_FAIL : TLD_OK;
}

/* calls, JSON text holding an array of {"name": tool, "args": {...}}, as the "tool_calls"
 * of a message: *out is new, NULL for an empty array. Only the form is checked here;
 * ai__chat_take checks the tools and arguments. 0, or -1 with AI_EARG (AI_ENOMEM). */
static int ai__chat_parse_calls(const char *calls, tld_json_arr **out) {
    static const char *bad = "ai_chat_assistant: calls must be a JSON array of {\"name\": tool, \"args\": {...}}";
    *out = NULL;
    tld_json_obj *w = NULL;
    errno = 0;
    if (tld_json_parse(calls, &w) != TLD_OK || !w) {
        tld_json_obj_free(w);
        return errno == ENOMEM ? ai__nomem() : ai__fail(AI_EARG, "%s", bad);
    }
    const tld_json_arr *a = w->top_level_arr && w->n == 1 && w->v[0]->type == TLD_JSON_ARR
                                ? w->v[0]->value.arr
                                : NULL;
    int rc = w->top_level_arr ? 0 : ai__fail(AI_EARG, "%s", bad);
    for (int i = 0; !rc && a && i < a->n; i++) {
        const tld_json_obj *e = a->v[i]->type == TLD_JSON_OBJ ? a->v[i]->value.obj : NULL;
        const char *name = ai__jstr(e, "name");
        tld_json_val *args = ai__jfind(e, "args");
        if (!e || e->n != 2 || !name || !args || args->type != TLD_JSON_OBJ || !args->value.obj) {
            rc = ai__fail(AI_EARG, "%s (call %d)", bad, i);
            break;
        }
        tld_json_obj *fn = NULL, *entry = NULL, *cp = NULL;
        rc = ai__put(&fn, TLD_JSTR("name", name));
        if (!rc) rc = tld_json_obj_copy(&cp, args->value.obj) == TLD_OK ? 0 : ai__nomem();
        if (!rc) {
            rc = ai__put(&fn, TLD_JOBJ("arguments", cp));
            cp = NULL;
        }
        if (!rc) {
            rc = ai__put(&entry, TLD_JOBJ("function", fn));
            fn = NULL;
        }
        if (!rc) {
            rc = ai__push(out, TLD_JOBJ(NULL, entry));
            entry = NULL;
        }
        tld_json_obj_free(cp);
        tld_json_obj_free(fn);
        tld_json_obj_free(entry);
    }
    tld_json_obj_free(w);
    if (rc) {
        tld_json_arr_free(*out);
        *out = NULL;
    }
    return rc;
}

int (ai_chat_assistant)(ai_chat *c, const char *calls, const char *fmt, ...) {
    ai__begin();
    if (!c || !fmt) {
        ai__fail(AI_EARG, "ai_chat_assistant: NULL argument");
        return TLD_FAIL;
    }
    if (ai__chat_ready(c)) return TLD_FAIL;
    tld_json_arr *tc = NULL;
    if (calls && ai__chat_parse_calls(calls, &tc)) return TLD_FAIL;
    va_list ap;
    va_start(ap, fmt);
    char *text = ai__vfmt(fmt, ap);
    va_end(ap);
    tld_json_obj *m = NULL;
    int rc = !text || ai__put(&m, TLD_JSTR("role", "assistant")) || ai__put(&m, TLD_JSTR("content", text));
    free(text);
    if (!rc) rc = ai__put(&m, TLD_JARR("tool_calls", tc));
    else tld_json_arr_free(tc);
    ai__tcall *k = NULL;
    int nk = 0;
    if (!rc && ai__chat_take(c, m, &k, &nk)) {
        rc = -1;
        if (ai__t_st != AI_ENOMEM) {
            char why[sizeof ai__t_err];
            memcpy(why, ai__t_err, sizeof why);
            ai__fail(AI_EARG, "ai_chat_assistant: %s", why);
        }
    }
    /* keep and send the arguments as checked: exactly the tool's members */
    tld_json_val *tv = rc ? NULL : ai__jfind(m, "tool_calls");
    for (int i = 0; tv && !rc && i < nk; i++) {
        tld_json_val *av = ai__jfind(ai__jfind(tv->value.arr->v[i]->value.obj, "function")->value.obj, "arguments");
        tld_json_obj *checked = NULL;
        if (ai__parse(k[i].args, &checked)) {
            rc = ai__t_st == AI_ENOMEM ? -1 : ai__fail(AI_EPARSE, "ai_chat_assistant: checked arguments do not parse");
        } else {
            tld_json_obj_free(av->value.obj);
            av->value.obj = checked;
        }
    }
    if (!rc) {
        rc = ai__push(&c->msgs, TLD_JOBJ(NULL, m)); /* takes m, also on failure */
        m = NULL;
    }
    tld_json_obj_free(m);
    if (rc) {
        ai__tcalls_free(k, nk);
        return TLD_FAIL;
    }
    ai__tcalls_free(c->call, c->ncall);
    c->call = k;
    c->ncall = nk;
    return TLD_OK;
}

int ai_chat_len(const ai_chat *c) { return c && c->msgs ? c->msgs->n : 0; }

/* The tool calls of the message m of c as ai_chat_assistant takes them, a JSON array in
 * library memory in *out, NULL when m calls no tool. 0, or -1 with the status set. */
static int ai__chat_calls_text(const ai_chat *c, tld_json_obj *m, const char **out) {
    *out = NULL;
    ai__tcall *k = NULL;
    int nk = 0;
    if (ai__chat_take(c, m, &k, &nk)) return -1;
    if (nk == 0) return 0;
    tld_strbuf *b = NULL;
    int rc = tld_strbuf_alloc(&b, 256) != TLD_OK || tld_strbuf_append(b, "[") != TLD_OK;
    /* tool names are letters, digits, '_' and '-' (ai__name_ok): no escaping needed */
    for (int i = 0; !rc && i < nk; i++)
        rc = tld_strbuf_append(b, i ? ",{\"name\":\"" : "{\"name\":\"") != TLD_OK ||
             tld_strbuf_append(b, c->tool[k[i].tool].name) != TLD_OK ||
             tld_strbuf_append(b, "\",\"args\":") != TLD_OK || tld_strbuf_append(b, k[i].args) != TLD_OK ||
             tld_strbuf_append(b, "}") != TLD_OK;
    if (!rc) rc = tld_strbuf_append(b, "]") != TLD_OK;
    if (rc) ai__nomem();
    else if (!(*out = ai__kdup(TLD_STR(b)))) rc = -1;
    tld_strbuf_free(b);
    ai__tcalls_free(k, nk);
    return rc ? -1 : 0;
}

ai_msg ai_chat_msg(const ai_chat *c, int i) {
    ai__begin();
    ai_msg none = {NULL, NULL, NULL, NULL};
    if (!c || i < 0 || i >= ai_chat_len(c)) {
        ai__fail(AI_EARG, "ai_chat_msg: no message %d (the conversation has %d)", i, ai_chat_len(c));
        return none;
    }
    tld_json_obj *m = c->msgs->v[i]->value.obj;
    const char *role = ai__jstr(m, "role"), *content = ai__jstr(m, "content");
    const char *tool = role && !strcmp(role, "tool") ? ai__jstr(m, "tool_name") : NULL;
    ai_msg r = {ai__kdup(role ? role : ""), NULL, NULL, NULL};
    if (!r.role || !(r.text = ai__kdup(content ? content : ""))) return none;
    if (tool && !(r.tool = ai__kdup(tool))) return none;
    if (role && !strcmp(role, "assistant") && ai__chat_calls_text(c, m, &r.calls)) return none;
    return r;
}

/* ai: decisions */

/* Sends one question about state to the decision model. Returns the whole reply
 * (caller frees) and sets *ans to answers.<name> inside it. criteria is owned. */
static tld_json_obj *ai__decide(const ai_opts *call, const char *name, const char *type,
                                const char *question, tld_json_decoration criteria,
                                const char *state, tld_json_obj **ans) {
    *ans = NULL;
    /* text options never reach the decision endpoint; of the defaults' options only
     * .fresh applies */
    ai_opts dec = call ? *call : (ai_opts){0};
    if (!dec.fresh && ai__c->opts) dec.fresh = ai__c->opts->fresh;
    const ai_opts *o = &dec;
    if (!question || !state) {
        ai__drop(criteria);
        ai__fail(AI_EARG, "decision: NULL question or state");
        return NULL;
    }
    char path[300]; /* answers.<name> */
    if (snprintf(path, sizeof path, "answers.%s", name) >= (int)sizeof path) {
        ai__drop(criteria);
        ai__fail(AI_EARG, "decision name too long: %.40s...", name);
        return NULL;
    }
    const char *model = o->model ? o->model : ai__c->str[AI__S_DECIDER];
    tld_json_obj *req = NULL, *q = NULL, *qs = NULL, *st = NULL, *r = NULL;
    int rc = ai__put(&req, TLD_JSTR("model", model));
    const char *p = state;
    while (isspace((unsigned char)*p)) p++;
    if (!rc && *p == '{' && ai__parse(state, &st) == 0) /* JSON state is sent as JSON */
        rc = ai__put(&req, TLD_JOBJ("state", st));
    else if (!rc) {
        if (ai__t_st == AI_ENOMEM) rc = -1;
        else rc = ai__put(&req, TLD_JSTR("state", state));
    }
    if (!rc) {
        rc = ai__put(&q, TLD_JSTR("type", type)) || ai__put(&q, TLD_JSTR("instructions", question));
        criteria.key = (char *)"criteria";
        if (!rc) rc = ai__put(&q, criteria);
        else ai__drop(criteria);
        criteria.value = NULL;
        if (rc && q) tld_json_obj_free(q);
        if (!rc) rc = ai__put(&qs, TLD_JOBJ(name, q));
        if (!rc) rc = ai__put(&req, TLD_JOBJ("questions", qs));
    }
    ai__drop(criteria);
    if (!rc) rc = ai__add_images(&req, o);
    if (!rc) {
        ai__backend be;
        ai__route(model, &be);
        r = ai__call(&be, "/v1/systemone", model, req, o->fresh, NULL, NULL);
        if (r) {
            if (tld_json_get_obj(r, path, ans) != TLD_OK) {
                ai__fail(AI_EPARSE, "/v1/systemone: no answer for %s", name);
                tld_json_obj_free(r);
                r = NULL;
            }
        }
    }
    tld_json_obj_free(req);
    return r;
}

static int ai__choose_impl(const char *name, const char *question, const ai_label *L,
                           int n, const char *state, const ai_opts *o, double *confidence,
                           double *p) {
    tld_json_obj *crit = NULL, *a = NULL;
    if (!L || n <= 0) return ai__fail(AI_EARG, "%s: no labels", name ? name : "choice");
    for (int i = 0; i < n; i++)
        if (ai__put(&crit, TLD_JSTR(L[i].name, L[i].desc))) {
            tld_json_obj_free(crit);
            return -1;
        }
    tld_json_obj *r = ai__decide(o, name, "choice", question, TLD_JOBJ(NULL, crit), state, &a);
    if (!r) return -1;
    const char *c = ai__str(a, "choice");
    tld_json_obj *pr = NULL;
    int have_p = tld_json_get_obj(a, "probabilities", &pr) == TLD_OK, idx = -1;
    for (int i = 0; i < n; i++) {
        if (c && !strcmp(c, L[i].name)) idx = i;
        p[i] = have_p ? ai__num(pr, L[i].name, 0) : 0;
    }
    if (!c && have_p) /* no choice field: take the most probable label */
        for (int i = 0; i < n; i++)
            if (idx < 0 || p[i] > p[idx]) idx = i;
    *confidence = ai__num(a, "confidence", idx >= 0 ? p[idx] : 0);
    if (!c && !have_p)
        ai__fail(AI_EPARSE, "%s: the answer has neither choice nor probabilities", name);
    else if (!c && !(p[idx] > 0)) {
        ai__fail(AI_ESCHEMA, "%s: the probabilities give no label a positive probability", name);
        idx = -1;
    } else if (idx < 0)
        ai__fail(AI_ESCHEMA, "%s: model chose unknown label '%s'", name, c);
    tld_json_obj_free(r);
    return idx;
}

static int ai__rate_impl(const char *name, const char *question, const ai_label *L, int n,
                         const char *state, const ai_opts *o, double *score,
                         double *confidence) {
    tld_json_arr *crit = NULL;
    tld_json_obj *a = NULL;
    for (int i = 0; i < n; i++)
        if (ai__push(&crit, TLD_JSTR(NULL, L[i].desc))) {
            tld_json_arr_free(crit);
            return -1;
        }
    tld_json_obj *r = ai__decide(o, name, "score", question, TLD_JARR(NULL, crit), state, &a);
    if (!r) return -1;
    double s = ai__num(a, "score", NAN);
    *confidence = ai__num(a, "confidence", 0);
    tld_json_obj_free(r);
    if (isnan(s)) {
        ai__fail(AI_EPARSE, "%s: no score in the answer", name);
        return -1;
    }
    *score = s;
    long lv = lround(s);
    return (int)(lv < 0 ? 0 : lv >= n ? n - 1 : lv);
}

static double ai__yesno_impl(const ai_opts *o, const char *question, const char *state) {
    tld_json_obj *a = NULL;
    tld_json_decoration none = TLD_JNULL(NULL);
    none.value = NULL; /* no criteria for noul */
    tld_json_obj *r = ai__decide(o, "q", "noul", question, none, state, &a);
    if (!r) return -1;
    double v = ai__num(a, "noul", NAN);
    tld_json_obj_free(r);
    if (isnan(v)) {
        ai__fail(AI_EPARSE, "yes/no: no probability in the answer");
        return -1;
    }
    if (v < 0 || v > 1) {
        ai__fail(AI_ESCHEMA, "yes/no: probability %g outside [0,1]", v);
        return -1;
    }
    return v;
}

int ai__choose(const ai_labels *c, const char *state, const ai_opts *o, double *confidence,
               double *p) {
    ai__begin();
    if (ai__enter()) return -1;
    int r = ai__choose_impl(c->name, c->question, c->labels, c->n, state, o, confidence, p);
    ai__leave();
    return r;
}

int ai__rate(const ai_labels *c, const char *state, const ai_opts *o, double *score,
             double *confidence) {
    ai__begin();
    if (ai__enter()) return -1;
    int r = ai__rate_impl(c->name, c->question, c->labels, c->n, state, o, score, confidence);
    ai__leave();
    return r;
}

static int ai__check_labels(const char *who, const ai_labels *c) {
    if (!c) return ai__fail(AI_EARG, "%s: NULL labels", who);
    if (!ai__name_ok(c->name))
        return ai__fail(AI_EARG, "%s: bad name '%.40s'", who, c->name ? c->name : "(null)");
    if (!c->question) return ai__fail(AI_EARG, "%s: NULL question", c->name);
    if (c->n < 2 || !c->labels) return ai__fail(AI_EARG, "%s: fewer than 2 labels", c->name);
    for (int i = 0; i < c->n; i++) {
        const ai_label *l = &c->labels[i];
        if (!ai__name_ok(l->name))
            return ai__fail(AI_EARG, "%s: bad label name '%.40s'", c->name,
                            l->name ? l->name : "(null)");
        if (!l->desc) return ai__fail(AI_EARG, "%s.%s: NULL description", c->name, l->name);
        for (int k = 0; k < i; k++)
            if (!strcmp(c->labels[k].name, l->name))
                return ai__fail(AI_EARG, "%s: label '%s' appears twice", c->name, l->name);
    }
    return 0;
}

ai_pick ai_choose_dyn_with(const ai_opts *o, const ai_labels *c, const char *state) {
    ai_pick r = {0, 0, 0, NULL};
    ai__begin();
    if (ai__check_labels("ai_choose_dyn", c)) return r;
    double *p = calloc((size_t)c->n, sizeof *p);
    if (!p) {
        ai__nomem();
        return r;
    }
    if (ai__enter()) {
        free(p);
        return r;
    }
    int i = ai__choose_impl(c->name, c->question, c->labels, c->n, state, o, &r.confidence, p);
    ai__leave();
    if (i < 0 || !ai__keep(p)) { /* ai__keep frees p when it fails */
        if (i < 0) free(p);
        return (ai_pick){0, 0, 0, NULL};
    }
    r.ok = 1;
    r.value = i;
    r.p = p;
    return r;
}

ai_pick ai_choose_dyn(const ai_labels *c, const char *state) {
    return ai_choose_dyn_with(NULL, c, state);
}

ai_rating ai_rate_dyn_with(const ai_opts *o, const ai_labels *c, const char *state) {
    ai_rating r = {0, 0, 0, 0};
    ai__begin();
    if (ai__check_labels("ai_rate_dyn", c) || ai__enter()) return r;
    int i = ai__rate_impl(c->name, c->question, c->labels, c->n, state, o, &r.score, &r.confidence);
    ai__leave();
    if (i < 0) return (ai_rating){0, 0, 0, 0};
    r.ok = 1;
    r.level = i;
    return r;
}

ai_rating ai_rate_dyn(const ai_labels *c, const char *state) {
    return ai_rate_dyn_with(NULL, c, state);
}

double ai_yesno_with(const ai_opts *o, const char *question, const char *state) {
    ai__begin();
    if (ai__enter()) return -1;
    double r = ai__yesno_impl(o, question, state);
    ai__leave();
    return r;
}

double ai_yesno(const char *question, const char *state) {
    return ai_yesno_with(NULL, question, state);
}

/* ai: embeddings */

static ai_vecs ai__embed_impl(const ai_opts *call, const char *const *texts, int n) {
    ai_vecs out = {0, 0, NULL};
    /* text options never come from the defaults here; dimensions default to
     * embed_dimensions, and no_truncate and fresh may come from the defaults' opts */
    ai_opts emb = call ? *call : (ai_opts){0};
    const ai_opts *d = ai__c->opts;
    if (!emb.dimensions.set && ai__c->dims > 0) emb.dimensions = AI_I(ai__c->dims);
    if (!emb.dimensions.set && d && d->dimensions.set) emb.dimensions = d->dimensions;
    if (!emb.no_truncate && d) emb.no_truncate = d->no_truncate;
    if (!emb.fresh && d) emb.fresh = d->fresh;
    const ai_opts *o = &emb;
    if (!texts || n <= 0) {
        ai__fail(AI_EARG, "ai_embed_all: no texts");
        return out;
    }
    const char *model = o->model ? o->model : ai__c->str[AI__S_EMBEDDER];
    ai__backend be;
    ai__route(model, &be);
    tld_json_obj *req = NULL;
    tld_json_arr *in = NULL;
    int rc = ai__put(&req, TLD_JSTR("model", model));
    for (int i = 0; !rc && i < n; i++) {
        if (!texts[i]) rc = ai__fail(AI_EARG, "ai_embed_all: text %d is NULL", i);
        else rc = ai__push(&in, TLD_JSTR(NULL, texts[i]));
    }
    if (rc && in) tld_json_arr_free(in);
    if (!rc) rc = ai__put(&req, TLD_JARR("input", in));
    if (!rc && o->no_truncate) rc = ai__put(&req, TLD_JBOOL("truncate", 0));
    if (!rc && o->dimensions.set) rc = ai__put(&req, TLD_JINT("dimensions", o->dimensions.v));
    if (!rc) rc = ai__add_options(&req, o, &be);
    tld_json_obj *r = rc ? NULL : ai__call(&be, "/api/embed", model, req, o->fresh, NULL, NULL);
    tld_json_obj_free(req);
    if (!r) return out;
    tld_json_arr *rows = NULL;
    int got = tld_json_get_arr(r, "embeddings", &rows) == TLD_OK ? rows->n : 0;
    int dim = got > 0 && rows->v[0]->type == TLD_JSON_ARR && rows->v[0]->value.arr
                  ? rows->v[0]->value.arr->n
                  : 0;
    float *x = NULL;
    if (got != n || dim <= 0) {
        ai__fail(AI_EPARSE, "/api/embed: expected %d vectors, got %d", n, got);
    } else if (!(x = malloc((size_t)n * (size_t)dim * sizeof *x))) {
        ai__nomem();
    } else {
        int ok = 1;
        for (int i = 0; i < n && ok; i++) {
            tld_json_val *rv = rows->v[i];
            if (rv->type != TLD_JSON_ARR || !rv->value.arr || rv->value.arr->n != dim) {
                ok = 0;
                ai__fail(AI_EPARSE, "/api/embed: vectors of unequal length");
                break;
            }
            for (int j = 0; j < dim; j++) {
                tld_json_val *v = rv->value.arr->v[j];
                if (v->type == TLD_JSON_DBL)
                    x[(size_t)i * dim + j] = (float)v->value.d_num;
                else if (v->type == TLD_JSON_INT)
                    x[(size_t)i * dim + j] = (float)v->value.i_num;
                else {
                    ok = 0;
                    ai__fail(AI_EPARSE, "/api/embed: non-numeric vector element");
                    break;
                }
            }
        }
        if (ok && (x = ai__keep(x)))
            out = (ai_vecs){n, dim, x};
        else if (!ok)
            free(x);
    }
    tld_json_obj_free(r);
    return out;
}

ai_vecs ai_embed_all_with(const ai_opts *o, const char *const *texts, int n) {
    ai__begin();
    ai_vecs out = {0, 0, NULL};
    if (ai__enter()) return out;
    out = ai__embed_impl(o, texts, n);
    ai__leave();
    return out;
}

ai_vecs ai_embed_all(const char *const *texts, int n) {
    return ai_embed_all_with(NULL, texts, n);
}

ai_vec ai_embed_with(const ai_opts *o, const char *text) {
    ai_vecs v = ai_embed_all_with(o, &text, 1);
    return (ai_vec){v.dim, v.x};
}

ai_vec ai_embed(const char *text) { return ai_embed_with(NULL, text); }

/* The dot product of a and b into *ab and the squared length of b into *bb (n floats
 * each). Vectors of at least AI__NSUM floats are added in AI__NSUM partial sums of
 * floats, a loop the compiler turns into vector instructions: about 9 times faster at
 * 768 dimensions than one sum in double, and within 1e-6 of it for a cosine. Shorter
 * vectors, and what is left after the last full block, are added in double. */
#define AI__NSUM 32
static void ai__dot(const float *a, const float *b, int n, double *ab, double *bb) {
    double x = 0, y = 0;
    int i = 0;
    if (n >= AI__NSUM) {
        float sab[AI__NSUM] = {0}, sbb[AI__NSUM] = {0};
        for (; i + AI__NSUM <= n; i += AI__NSUM)
            for (int j = 0; j < AI__NSUM; j++) {
                sab[j] += a[i + j] * b[i + j];
                sbb[j] += b[i + j] * b[i + j];
            }
        for (int j = 0; j < AI__NSUM; j++) {
            x += sab[j];
            y += sbb[j];
        }
    }
    for (; i < n; i++) {
        x += (double)a[i] * b[i];
        y += (double)b[i] * b[i];
    }
    *ab = x;
    *bb = y;
}
#undef AI__NSUM

/* The cosine from a dot product and the two squared lengths: 0 when a length is 0, and
 * never outside [-1, 1]. */
static double ai__cos(double ab, double aa, double bb) {
    double s = aa > 0 && bb > 0 ? ab / sqrt(aa * bb) : 0;
    return s > 1 ? 1 : s < -1 ? -1 : s;
}

double ai_cosine(ai_vec a, ai_vec b) {
    if (!a.x || !b.x || a.dim != b.dim) return -2;
    double ab = 0, aa = 0, bb = 0;
    ai__dot(a.x, a.x, a.dim, &ab, &aa);
    ai__dot(a.x, b.x, a.dim, &ab, &bb);
    return ai__cos(ab, aa, bb);
}

int ai_nearest(ai_vec q, ai_vecs m, int k, int *idx, double *score) {
    if (!q.x || !m.x || q.dim != m.dim || k <= 0 || !idx || !score) return 0;
    int have = 0;
    double ab = 0, qq = 0, bb = 0;
    ai__dot(q.x, q.x, q.dim, &ab, &qq); /* the length of q, once for all rows */
    for (int i = 0; i < m.n; i++) {
        ai__dot(q.x, m.x + (size_t)i * (size_t)m.dim, q.dim, &ab, &bb);
        double s = ai__cos(ab, qq, bb);
        if (have == k && s <= score[k - 1]) continue;
        int j = have < k ? have++ : k - 1; /* insertion into the sorted top k */
        while (j > 0 && score[j - 1] < s) {
            score[j] = score[j - 1];
            idx[j] = idx[j - 1];
            j--;
        }
        score[j] = s;
        idx[j] = i;
    }
    return have;
}

/* ai: parallel work */

typedef struct {
    int n;
    atomic_int next;
    void (*fn)(int, void *);
    void *ctx;
} ai__par_job;

static void *ai__par_worker(void *a) {
    ai__par_job *p = a;
    for (int i; (i = atomic_fetch_add(&p->next, 1)) < p->n;) p->fn(i, p->ctx);
    return NULL;
}

void ai_parallel(int n, int threads, void (*fn)(int i, void *ctx), void *ctx) {
    if (n <= 0 || !fn) return;
    if (threads < 1) threads = 1;
    if (threads > n) threads = n;
    ai__par_job job = {.n = n, .fn = fn, .ctx = ctx};
    atomic_init(&job.next, 0);
    pthread_t *t = threads > 1 ? malloc((size_t)threads * sizeof *t) : NULL;
    int started = 0;
    for (int i = 1; t && i < threads; i++) /* without memory, run serially */
        if (pthread_create(&t[started], NULL, ai__par_worker, &job) == 0) started++;
    ai__par_worker(&job); /* the calling thread works too */
    for (int i = 0; i < started; i++) pthread_join(t[i], NULL);
    free(t);
}

/* ai: human review */

static pthread_mutex_t ai__review_mu = PTHREAD_MUTEX_INITIALIZER;

/* A review file as a strbuf: 0, 1 if it does not exist, -1 on error. */
static int ai__read_file(const char *path, tld_strbuf **out) {
    tld_strbuf *b = NULL;
    *out = NULL;
    int rc = ai__slurp(path, "review", 1, &b);
    if (rc) return rc;
    if (memchr(b->str, 0, (size_t)b->len)) {
        tld_strbuf_free(b);
        return ai__fail(AI_EPARSE, "review %s contains a NUL byte", path);
    }
    *out = b;
    return 0;
}

static const char *ai__review_impl(const char *what, const char *payload) {
    if (!what || !payload) {
        ai__fail(AI_EARG, "ai_review: NULL argument");
        return NULL;
    }
    char path[1200];
    const char *dir = ai__c->str[AI__S_REVIEWS];
    if (snprintf(path, sizeof path, "%s/%016llx.json", dir,
                 (unsigned long long)ai__fnv(ai__fnv(AI__FNV0, what), payload)) >= (int)sizeof path) {
        ai__fail(AI_EARG, "ai_review: review directory name too long (%zu bytes)", strlen(dir));
        return NULL;
    }
    const char *ans = NULL;
    pthread_mutex_lock(&ai__review_mu);
    tld_strbuf *b = NULL;
    int rc = ai__read_file(path, &b);
    if (rc == 0) {
        tld_json_obj *o = NULL;
        if (ai__parse_buf(b, &o)) {
            if (ai__t_st == AI_OK) ai__fail(AI_EPARSE, "review %s is not valid JSON", path);
        } else {
            const char *st = ai__str(o, "status"), *a = ai__str(o, "answer");
            if (st && !strcmp(st, "done") && a)
                ans = ai__kdup(a);
            else if (st && !strcmp(st, "done"))
                ai__fail(AI_ESCHEMA, "review %s is done but has no string answer", path);
            else {
                ai__fail(AI_OK, "review still open: %s (%s)", path, what);
                tld_log("ai: review still open: %s: %s", path, what);
            }
        }
        tld_json_obj_free(o);
    } else if (rc == 1) { /* new review */
        tld_json_obj *o = NULL;
        tld_strbuf *txt = NULL;
        char tmp[1300]; /* path (< 1200) + ".tmp" + a pid always fits */
        snprintf(tmp, sizeof tmp, "%s.tmp%ld", path, (long)getpid());
        if (mkdir(dir, 0755) < 0 && errno != EEXIST)
            ai__fail(AI_EIO, "cannot create %s: %s", dir, strerror(errno));
        else if (!(ai__put(&o, TLD_JSTR("what", what)) || ai__put(&o, TLD_JSTR("payload", payload)) ||
                   ai__put(&o, TLD_JSTR("status", "open")) || ai__put(&o, TLD_JNULL("answer")) ||
                   ai__dump(o, &txt, 1) || tld_strbuf_append_char(txt, '\n') != TLD_OK)) {
            FILE *f = fopen(tmp, "wb");
            int bad = !f || fwrite(TLD_STR(txt), 1, (size_t)txt->len, f) != (size_t)txt->len;
            if (f && fclose(f)) bad = 1;
            if (bad || rename(tmp, path)) {
                ai__fail(AI_EIO, "cannot write %s: %s", path, strerror(errno));
                remove(tmp);
            } else {
                ai__fail(AI_OK, "review opened: %s (%s)", path, what);
                tld_log("ai: review opened: %s: %s", path, what);
            }
        }
        tld_json_obj_free(o);
        tld_strbuf_free(txt);
    }
    pthread_mutex_unlock(&ai__review_mu);
    tld_strbuf_free(b);
    return ans;
}

const char *ai_review(const char *what, const char *payload) {
    ai__begin();
    if (ai__enter()) return NULL;
    const char *r = ai__review_impl(what, payload);
    ai__leave();
    return r;
}

/* ai: shutdown */

static void ai__shutdown(void) {
    ai_reset();
    ai__idle_close(1);
    pthread_mutex_lock(&ai__mem_mu);
    free(ai__arena);
    ai__arena = NULL;
    ai__arena_cap = 0;
    pthread_mutex_unlock(&ai__mem_mu);
    pthread_mutex_lock(&ai__cache_mu);
    tld_hash_free(ai__cache);
    tld_hash_free(ai__seen);
    ai__cache = ai__seen = NULL;
    free(ai__cache_file);
    ai__cache_file = NULL;
    pthread_mutex_unlock(&ai__cache_mu);
    pthread_mutex_lock(&ai__dig_mu);
    tld_hash_free(ai__dig);
    ai__dig = NULL;
    pthread_mutex_unlock(&ai__dig_mu);
    pthread_mutex_lock(&ai__cfg_mu); /* later calls fail cleanly (ai__enter) */
    if (ai__conf_cur && ai__conf_cur->refs == 0) ai__conf_free(ai__conf_cur);
    ai__conf_cur = NULL; /* one still in use is freed by its last ai__leave */
    ai__layer_free(&ai__env_layer);
    pthread_mutex_unlock(&ai__cfg_mu);
}

#undef AI__CONNECT_MAX
#undef AI__FNV0
#undef AI__HOST
#undef AI__IDLE_MAX
#undef AI__KEEP_WARN
#undef AI__MAX_BODY
#undef AI__NBACKENDS
#undef AI__NNUM
#undef AI__NSTR
#undef AI__REPROBE
#undef AI__WHERE

/* ---- rng --------------------------------------------------------------------------- */

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define TLD__2PI ((2.0)*(M_PI))

/* code here was adopted from:  */

/*  Written in 2018 by David Blackman and Sebastiano Vigna (vigna@acm.org)

To the extent possible under law, the author has dedicated all copyright
and related and neighboring rights to this software to the public domain
worldwide. This software is distributed without any warranty.

See <http://creativecommons.org/publicdomain/zero/1.0/>. */

/* http://vigna.di.unimi.it/xorshift/xoshiro256starstar.c */
/* http://xoshiro.di.unimi.it/splitmix64.c */

/* written by: */
/* Sebastiano Vigna (vigna@acm.org) */
/* David Blackman */

/* Code for sampling from various distributions was taken from: */

/* Copyright 2005 Robert Kern (robert.kern@gmail.com)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the
 * "Software"), to deal in the Software without restriction, including
 * without limitation the rights to use, copy, modify, merge, publish,
 * distribute, sublicense, and/or sell copies of the Software, and to
 * permit persons to whom the Software is furnished to do so, subject to
 * the following conditions:
 *
 * The above copyright notice and this permission notice shall be included
 * in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
 * OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
 * IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
 * CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
 * TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
 * SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 */

/* And code bits from  */
/* the easel library (by Sean Eddy) */


#define ALIGN64 64
struct tld_rng{
        uint64_t s[4];
        int has_gauss; /* !=0: gauss contains a gaussian deviate */
        double gauss;
} __attribute__((aligned(ALIGN64)));
#undef ALIGN64

#define ALIGN32 32
struct tld_rng_dist{
        double* p;
        int* a;
        int n;
} __attribute__((aligned(ALIGN32)));

#undef ALIGN32

static inline uint64_t tld__rng_rotl(uint64_t x,  uint64_t k);
static uint64_t tld__rng_next(struct tld_rng* s);
static void tld__rng_jump(struct tld_rng* s);

static uint64_t tld__rng_entropy_seed(void);
static uint64_t tld__rng_mix64(uint64_t z);

static double tld__rng_standard_gamma(struct tld_rng* rng, double shape);
static double tld__rng_standard_exponential(struct tld_rng* rng);
static double tld__rng_gauss(struct tld_rng* rng);

int tld_rng_alloc(struct tld_rng** rng,uint64_t seed)
{
        struct tld_rng* s = NULL;
        TLD__ASSERT(rng != NULL, "No output pointer");

        TLD__MMALLOC_ALIGNED(s, sizeof(struct tld_rng), _Alignof(struct tld_rng));
        s->gauss = 0.0;
        s->has_gauss = 0;

        if(!seed){
                seed = tld__rng_entropy_seed();
        }

        tld_rng_set_seed(s, seed);

        *rng = s;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

static inline uint64_t tld__rng_rotl(const uint64_t x,  uint64_t k) {
        return (x << k) | (x >> (64U - k));
}

/* This is xoshiro256** 1.0, one of our all-purpose, rock-solid
   generators. It has excellent (sub-ns) speed, a state (256 bits) that is
   large enough for any parallel application, and it passes all tests we
   are aware of.

   For generating just floating-point numbers, xoshiro256+ is even faster.

   The state must be seeded so that it is not everywhere zero. If you have
   a 64-bit seed, we suggest to seed a splitmix64 generator and use its
   output to fill s. */

uint64_t tld__rng_next(struct tld_rng* s)
{
        const uint64_t result_starstar = tld__rng_rotl(s->s[1] * 5, 7) * 9;
        const uint64_t t = s->s[1] << 17U;

        s->s[2] ^= s->s[0];
        s->s[3] ^= s->s[1];
        s->s[1] ^= s->s[2];
        s->s[0] ^= s->s[3];

        s->s[2] ^= t;

        s->s[3] = tld__rng_rotl(s->s[3], 45);

        return result_starstar;
}

/* This is the jump function for the generator. It is equivalent
   to 2^128 calls to tld__rng_next(); it can be used to generate 2^128
   non-overlapping subsequences for parallel computations. */

void tld__rng_jump(struct tld_rng* s)
{
        static const uint64_t JUMP[] = { 0x180ec6d33cfd0aba,
                                         0xd5a61266f0c9392c,
                                         0xa9582618e03fc9aa,
                                         0x39abdc4529b1661c };

        uint64_t s0 = 0U;
        uint64_t s1 = 0U;
        uint64_t s2 = 0U;
        uint64_t s3 = 0U;
        for(uint64_t i = 0; i < sizeof JUMP / sizeof *JUMP; i++){
                for(uint64_t b = 0; b < 64; b++) {
                        if (JUMP[i] & UINT64_C(1) << b) {
                                s0 ^= s->s[0];
                                s1 ^= s->s[1];
                                s2 ^= s->s[2];
                                s3 ^= s->s[3];
                        }
                        tld__rng_next(s);
                }
        }

        s->s[0] = s0;
        s->s[1] = s1;
        s->s[2] = s2;
        s->s[3] = s3;
}

int tld_rng_split(struct tld_rng** target, struct tld_rng* rng)
{
        struct tld_rng* s = NULL;
        int i = 0;
        TLD__ASSERT(rng != NULL, "No generator");
        TLD__ASSERT(target != NULL, "No output pointer");
        TLD__MMALLOC_ALIGNED(s, sizeof(struct tld_rng), _Alignof(struct tld_rng));

        for(i = 0; i < 4;i++){
                s->s[i] = rng->s[i];
        }
        /* Do not inherit cached deviates: the child must not repeat the
           parent's next gaussian. */
        s->gauss = 0.0;
        s->has_gauss = 0;
        tld__rng_jump(rng);
        *target = s;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_rng_set_seed(struct tld_rng *s, uint64_t seed)
{
        TLD__ASSERT(s != NULL, "No rng allocated in set seed");
        s->gauss = 0.0;
        s->has_gauss = 0;
        /* splitmix64 fills the state; xoshiro needs it not all zero */
        do{
                for(int i = 0; i < 4; i++){
                        seed += 0x9e3779b97f4a7c15ULL;
                        s->s[i] = tld__rng_mix64(seed);
                }
        }while(!(s->s[0] | s->s[1] | s->s[2] | s->s[3]));
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

void tld_rng_free(struct tld_rng* rng)
{
        if(rng){
                TLD__MFREE(rng);
        }
}

/* The splitmix64 output function: spreads the bits of z over all 64 bits. */
uint64_t tld__rng_mix64(uint64_t z)
{
        z = (z ^ (z >> 30U)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27U)) * 0x94d049bb133111ebULL;
        return z ^ (z >> 31U);
}

/* The seed tld_rng_alloc uses for seed 0: 64 bits from /dev/urandom, mixed with the time in
 * nanoseconds, the process id and a count of the seeds made so far. Generators made
 * in one loop, or by jobs started at the same moment, therefore get different seeds,
 * even if /dev/urandom cannot be read. */
static uint64_t tld__rng_entropy_seed(void)
{
        static _Atomic uint64_t n_made = 0;
        struct timespec now = {0};
        uint64_t seed = 0U;
        FILE *f = fopen("/dev/urandom", "rb");

        if(f){
                if(fread(&seed, sizeof seed, 1, f) != 1){
                        seed = 0U;
                }
                fclose(f);
        }
        if(timespec_get(&now, TIME_UTC) != TIME_UTC){
                now.tv_sec = time(NULL);
        }
        seed ^= tld__rng_mix64((uint64_t) now.tv_sec * 1000000000ULL + (uint64_t) now.tv_nsec);
        seed ^= tld__rng_mix64(((uint64_t) getpid() << 32U) ^ atomic_fetch_add(&n_made, 1));
        return tld__rng_mix64(seed);
}

/* Uniform on the open interval (0,1): the top 53 bits of a draw give a
   multiple of 2^-53 in [0, 1 - 2^-53]; zero is rejected. */
double tld_rng_double(struct tld_rng* rng)
{
        uint64_t x = 0U;
        TLD__ASSERT(rng != NULL, "No generator");
        do{
                x = tld__rng_next(rng) >> 11U;
        }while (x == 0U);
        return (double) x * 0x1.0p-53;
ERROR:
        return NAN;
}

double tld_rng_gaussian(struct tld_rng* rng, double mu, double sigma)
{
        TLD__ASSERT(rng != NULL, "No generator");
        return mu + sigma * tld__rng_gauss(rng);
ERROR:
        return NAN;
}

double tld__rng_standard_gamma(struct tld_rng* rng, double shape)
{
        double b = 0.0;
        double c = 0.0;
        double U = 0.0;
        double V = 0.0;
        double X = 0.0;
        double Y = 0.0;
        double r = 0.0;
        if (shape == 1.0){
                r = tld__rng_standard_exponential(rng);
        }else if (shape < 1.0){
                for (;;){
                        U = tld_rng_double(rng);
                        V = tld__rng_standard_exponential(rng);
                        if (U <= 1.0 - shape){
                                X = pow(U, 1./shape);
                                if (X <= V){
                                        r = X;
                                        break;
                                }
                        }else{
                                Y = -log((1-U)/shape);
                                X = pow(1.0 - shape + shape*Y, 1./shape);
                                if (X <= (V + Y)){
                                        r = X;
                                        break;
                                }
                        }
                }
        }else{
                b = shape - 1./3.;
                c = 1./sqrt(9*b);
                for (;;){
                        do
                        {
                                X = tld__rng_gauss(rng);
                                V = 1.0 + c*X;
                        } while (V <= 0.0);

                        V = V*V*V;
                        U = tld_rng_double(rng);
                        if (U < 1.0 - 0.0331*(X*X)*(X*X)){
                                r = b*V;
                                break;
                        }
                        if (log(U) < 0.5*X*X + b*(1. - V + log(V))){
                                r = b*V;
                                break;
                        }
                }
        }
        return r;
}

double tld__rng_standard_exponential(struct tld_rng* rng)
{
    /* We use -log(1-U) since U is [0, 1) */
        return -log(1.0 - tld_rng_double(rng));
}

double tld__rng_gauss(struct tld_rng* rng)
{
        double r = 0.0;
        if (rng->has_gauss) {
                const double tmp = rng->gauss;
                rng->gauss = 0;
                rng->has_gauss = 0;
                r = tmp;
        } else {
                double f = 0.0;
                double x1 = 0.0;
                double x2 = 0.0;
                double r2 = 0.0;

                do {
                        x1 = 2.0*tld_rng_double(rng) - 1.0;
                        x2 = 2.0*tld_rng_double(rng) - 1.0;
                        r2 = x1*x1 + x2*x2;
                }
                while (r2 >= 1.0 || r2 == 0.0);

                /* Box-Muller transform */
                f = sqrt(-2.0*log(r2)/r2);
                /* Keep for next call */
                rng->gauss = f*x1;
                rng->has_gauss = 1;
                r = f*x2;
        }
        return r;
}

double tld_rng_gamma(struct tld_rng* rng, double shape, double scale)
{
        TLD__ASSERT(rng != NULL, "No generator");
        return scale * tld__rng_standard_gamma(rng, shape);
ERROR:
        return NAN;
}

/* Uniform integer in [0, a). Unbiased: draws below 2^64 mod a are
   rejected so that every residue is equally likely. Returns 0 if a <= 1. */
int tld_rng_int(struct tld_rng* rng,int a)
{
        uint64_t n = 0U;
        uint64_t threshold = 0U;
        uint64_t x = 0U;
        TLD__ASSERT(rng != NULL, "No generator");
        if(a <= 1){
                return 0;
        }
        n = (uint64_t) a;
        threshold = ((uint64_t) 0 - n) % n;
        do{
                x = tld__rng_next(rng);
        }while(x < threshold);
        return (int) (x % n);
ERROR:
        return -1;
}

int tld_rng_dist_alloc(struct tld_rng_dist** dist, double* w, int n)
{
        struct tld_rng_dist* d = NULL;

        double* p = NULL;
        int* s = NULL;
        int* l = NULL;
        int n_s = 0;
        int n_l = 0;
        double sum = 0.0;
        int a = 0;
        int g = 0;
        TLD__ASSERT(dist != NULL, "No dist pointer");
        TLD__ASSERT(w != NULL, "No weights");
        TLD__ASSERT(n > 0, "Number of weights must be positive (got %d)", n);
        TLD__MMALLOC_ALIGNED(d, sizeof(struct tld_rng_dist), _Alignof(struct tld_rng_dist));
        d->p = NULL;
        d->a = NULL;
        d->n = n;

        TLD__RUN(tld_galloc(&d->p, d->n));
        TLD__RUN(tld_galloc(&d->a, d->n));
        TLD__RUN(tld_galloc(&p,n));
        TLD__RUN(tld_galloc(&s,n));
        TLD__RUN(tld_galloc(&l,n));
        sum = 0.0;

        for(int i = 0; i < n;i++){
                if(!(w[i] >= 0.0)){
                        TLD__ERROR_MSG("invalid weight: w[%d] = %f", i, w[i]);
                }
                sum += w[i];
        }
        TLD__ASSERT(sum > 0.0 && isfinite(sum), "Sum of weights is zero or not finite.");

        for(int i = 0; i < n;i++){
                p[i] = w[i] * (double) n / sum;
        }
        n_s = 0;
        n_l = 0;

        for (int i= n-1; i >= 0; --i ){
                if(p[i] < 1.0){
                        s[n_s] = i;
                        n_s++;
                }else{
                        l[n_l] = i;
                        n_l++;
                }
        }

        while(n_s && n_l){
                n_s--;
                a = s[n_s];
                n_l--;
                g = l[n_l];

                d->p[a] = p[a];
                d->a[a] = g;
                p[g] = p[g] + p[a] - 1.0;
                if(p[g] < 1.0){
                        s[n_s] = g;
                        n_s++;
                }else{
                        l[n_l] = g;
                        n_l++;
                }
        }
        while(n_l){
                d->p[l[--n_l]] = 1.0;
        }
        while(n_s){
                d->p[s[--n_s]] = 1.0;
        }
        tld_gfree(p);
        tld_gfree(s);
        tld_gfree(l);

        *dist = d;
        return TLD_OK;
ERROR:
        if(p){
                tld_gfree(p);
        }
        if(s){
                tld_gfree(s);
        }
        if(l){
                tld_gfree(l);
        }
        tld_rng_dist_free(d);
        return TLD_FAIL;
}

int tld_rng_dist_sample(struct tld_rng_dist* d, struct tld_rng* rng)
{
        double r1 = 0.0;
        double r2 = 0.0;
        int i = 0;
        TLD__ASSERT(d != NULL, "No table");
        TLD__ASSERT(rng != NULL, "No generator");
        r1 = tld_rng_double(rng);
        r2 = tld_rng_double(rng);
        i = (int) (d->n * r1);
        if(i >= d->n){
                i = d->n - 1;
        }
        return r2 < d->p[i] ? i : d->a[i];
ERROR:
        return -1;
}

void tld_rng_dist_free(struct tld_rng_dist* d)
{
        if(d){
                if(d->p){
                        tld_gfree(d->p);
                }
                if(d->a){
                        tld_gfree(d->a);
                }
                TLD__MFREE(d);
        }
}

#undef TLD__2PI

/* ---- sort -------------------------------------------------------------------------- */

#define TLD__SORT_DESC_FUNC(type)                                             \
        static int tld__sort_cmp_desc_##type (const void *a, const void *b);  \
                                                                    \
        int tld_sort_desc_##type(type *a, int len)                      \
        {                                                           \
                qsort(a, len, sizeof(type), tld__sort_cmp_desc_##type);      \
                return TLD_OK;                                          \
        }                                                           \
                                                                    \
        int tld__sort_cmp_desc_##type (const void *a, const void *b)          \
        {                                                           \
                const type  *ia = (const type *)a;                  \
                const type  *ib = (const type *)b;                  \
                return (*ia < *ib) - (*ia > *ib);                   \
        }                                                           \
                                                                    \
        static int tld__sort_cmp_asc_##type (const void *a, const void *b);   \
                                                                    \
        int tld_sort_asc_##type(type *a, int len)                       \
        {                                                           \
                qsort(a, len, sizeof(type), tld__sort_cmp_asc_##type);       \
                return TLD_OK;                                          \
        }                                                           \
                                                                    \
        int tld__sort_cmp_asc_##type (const void *a, const void *b)           \
        {                                                           \
                const type  *ia = (const type *)a;                  \
                const type  *ib = (const type *)b;                  \
                return (*ia > *ib) - (*ia < *ib);                   \
        }

TLD__SORT_DESC_FUNC(char)
TLD__SORT_DESC_FUNC(int8_t)
TLD__SORT_DESC_FUNC(uint8_t)
TLD__SORT_DESC_FUNC(int16_t)
TLD__SORT_DESC_FUNC(uint16_t)
TLD__SORT_DESC_FUNC(int32_t)
TLD__SORT_DESC_FUNC(uint32_t)
TLD__SORT_DESC_FUNC(int64_t)
TLD__SORT_DESC_FUNC(uint64_t)
TLD__SORT_DESC_FUNC(float)
TLD__SORT_DESC_FUNC(double)

#undef TLD__SORT_DESC_FUNC

/* ---- shuffle ----------------------------------------------------------------------- */

#define TLD__SHUFFLE_FUNC(type)                                              \
        int tld_shuffle_##type(type* arr,int n, struct tld_rng* rng)  \
        {                                                               \
                int i,j;                                                \
                type tmp;                                               \
                for (i = 0; i < n - 1; i++) {                           \
                        j = i + tld_rng_int(rng, n - i);              \
                        tmp = arr[j];                                   \
                        arr[j] = arr[i];                                \
                        arr[i] = tmp;                                   \
                }                                                       \
                return TLD_OK;                                              \
        }

TLD__SHUFFLE_FUNC(char)
TLD__SHUFFLE_FUNC(int8_t)
TLD__SHUFFLE_FUNC(uint8_t)
TLD__SHUFFLE_FUNC(int16_t)
TLD__SHUFFLE_FUNC(uint16_t)
TLD__SHUFFLE_FUNC(int32_t)
TLD__SHUFFLE_FUNC(uint32_t)
TLD__SHUFFLE_FUNC(int64_t)
TLD__SHUFFLE_FUNC(uint64_t)
TLD__SHUFFLE_FUNC(float)
TLD__SHUFFLE_FUNC(double)

#undef TLD__SHUFFLE_FUNC

/* ---- stats ------------------------------------------------------------------------- */

int tld_shannon(double *vec, int n, double *entropy)
{
        double t = 0.0;
        double s = 0.0;
        TLD__ASSERT(vec != NULL, "No vector");
        TLD__ASSERT(entropy != NULL, "No output pointer");
        TLD__ASSERT(n > 0, "Need at least one value");
        for(int i = 0; i < n;i++){
                TLD__ASSERT(vec[i] >= 0.0, "Value %d is negative or NaN", i);
                t += vec[i];
        }
        if(t == 0.0){
                *entropy = 0.0;
                return TLD_OK;
        }
        for(int i = 0; i < n;i++){
                if(vec[i]){
                        double p = vec[i] / t;
                        s += p * log2(p);
                }
        }

        s = s * -1.0;
        *entropy = s;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_mean(double *vec, int n, double *mean)
{
        TLD__ASSERT(vec != NULL, "No vector");
        TLD__ASSERT(mean != NULL, "No output pointer");
        TLD__ASSERT(n > 0, "Need at least one value");
        double m = 0.0;
        for(int i = 0; i < n;i++){
                m += vec[i];
        }
        m /= (double) n;
        *mean = m;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* sum of (a[i] - mean(a)) * (b[i] - mean(b)): n times the population covariance, and
   with a == b n times the population variance. */
static int tld__stats_codev(const double *a, const double *b, int n, double *sum)
{
        double mean_a = 0.0;
        double mean_b = 0.0;
        double c = 0.0;
        TLD__RUN(tld_mean((double *) a, n, &mean_a));
        TLD__RUN(tld_mean((double *) b, n, &mean_b));
        for(int i = 0; i < n; i++){
                c += (a[i] - mean_a) * (b[i] - mean_b);
        }
        *sum = c;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_pop_variance(double *vec, int n, double *variance)
{
        double v = 0.0;
        TLD__ASSERT(variance != NULL, "No output pointer");
        TLD__RUN(tld__stats_codev(vec, vec, n, &v));
        *variance = v / (double) n;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_sample_variance(double *vec, int n, double *variance)
{
        double v = 0.0;
        TLD__ASSERT(variance != NULL, "No output pointer");
        TLD__ASSERT(n > 1, "Sample variance needs at least two values");
        TLD__RUN(tld__stats_codev(vec, vec, n, &v));
        *variance = v / (double) (n - 1);
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_standardise(double *vec, int n, double *mean, double *stdev)
{
        double m;
        double variance;
        double s;
        TLD__ASSERT(mean != NULL, "No output pointer");
        TLD__ASSERT(stdev != NULL, "No output pointer");

        TLD__RUN(tld_mean(vec, n, &m));
        TLD__RUN(tld_sample_variance(vec, n, &variance));

        s = sqrt(variance);
        if(s == 0.0){
                TLD__ERROR_MSG("Standard deviation is zero");
        }
        for(int i = 0; i < n;i++){
                vec[i] = (vec[i] -m) / s;
        }

        *mean = m;
        *stdev = s;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_sample_covariance(double *vec_a, double *vec_b, int n, double *cov)
{
        double c = 0.0;
        TLD__ASSERT(cov != NULL, "No output pointer");
        TLD__ASSERT(n > 1, "Sample covariance needs at least two values");
        TLD__RUN(tld__stats_codev(vec_a, vec_b, n, &c));
        *cov = c / (double) (n - 1);
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_pop_covariance(double *vec_a, double *vec_b, int n, double *cov)
{
        double c = 0.0;
        TLD__ASSERT(cov != NULL, "No output pointer");
        TLD__RUN(tld__stats_codev(vec_a, vec_b, n, &c));
        *cov = c / (double) n;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_pearson_corr(double *vec_a, double *vec_b, int n, double *corr)
{
        double var_a;
        double var_b;

        double cov;
        double c;
        TLD__ASSERT(corr != NULL, "No output pointer");
        TLD__RUN(tld_pop_variance(vec_a, n, &var_a));
        TLD__RUN(tld_pop_variance(vec_b, n, &var_b));

        TLD__RUN(tld_pop_covariance(vec_a, vec_b, n, &cov));

        c = sqrt(var_a * var_b);
        if(c == 0){
                c = 0;
        }else{
                c = cov / c;
        }

        *corr = c;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_sigmoid(double x, double *out)
{
        /* Define truncation limits based on double-precision floating point */
        const double MAX_X = 709.782712893384; /* Approximately log(DBL_MAX) */
        const double MIN_X = -709.782712893384; /* Approximately log(DBL_MIN) */
        double y;
        TLD__ASSERT(out != NULL, "No output pointer");
        if(isnan(x)){
                y = NAN;
                *out = y;
                return TLD_OK;
        }

        /* Handle positive and negative infinity */
        if(isinf(x)){
                if (x > 0){
                        y = 1.0;
                        *out = y;
                        return TLD_OK;

                }else{
                        y = 0.0;
                        *out = y;
                        return TLD_OK;
                }
        }

        /* Truncate x to prevent overflow */
        if(x > MAX_X){
                y = 1.0;
                *out = y;
                return TLD_OK;
        }else if(x < MIN_X){
                y = 0.0;
                *out = y;
                return TLD_OK;
        }

        /* Compute sigmoid in a numerically stable way */

        if(x < 0.0){
                y = exp(x);
                y = y / (1.0 + y);
        }else{
                y = 1.0 / (1.0 + exp(-x));
        }
        *out = y;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_normal_pdf(double x, double mu, double sigma, double* p)
{
        double z;
        TLD__ASSERT(p != NULL, "No output pointer");
        TLD__ASSERT(sigma > 0.0, "stdev must be positive.");
        z = (x - mu) / sigma;

        *p = exp(-z*z*0.5) / (sigma * sqrt(2. * 3.14159265358979323846264338328));

        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* stats: kernel density estimates */

/*
  adopted from:

  https://metacpan.org/release/JANERT/Statistics-KernelEstimation-0.05/source/lib/Statistics/KernelEstimation.pm
*/
static int tld__kde_copy_steps(double *data, int data_len, double ***ret);
static int tld__kde_create_steps(double *data, int data_len, int n_steps, double band, double*** ret);
static int tld__kde_default_bandwidth(double *x,double* cnt, int len, double* band);
static int tld__kde_eval(double **ladder, int n_pts, const double *data, const double *cnt, int data_len, double band, double total);

int tld_kde_pdf(double *data, int data_len, int n_steps, double ***out)
{
        double total_cnt = 0.0;
        double band = 0.1;

        double** ladder = NULL;

        TLD__ASSERT(data != NULL, "No data");
        TLD__ASSERT(out != NULL, "No output pointer");
        TLD__ASSERT(data_len > 0,"No data len?");
        TLD__ASSERT(n_steps > 0,"Number of steps must be positive");

        TLD__RUN(tld__kde_default_bandwidth(data,NULL,data_len,&band));

        TLD__RUN(tld__kde_create_steps(data,data_len, n_steps, band, &ladder));

        total_cnt = data_len;
        TLD__RUN(tld__kde_eval(ladder, n_steps, data, NULL, data_len, band, total_cnt));

        *out = ladder;

        return TLD_OK;
ERROR:
        if(ladder){
                tld_gfree(ladder);
        }
        return TLD_FAIL;
}

int tld_kde_count_pdf(double *data,double* cnt, int data_len, double*** out)
{
        double total_cnt = 0.0;
        double band = 0.1;

        double** ladder = NULL;

        TLD__ASSERT(data != NULL, "No data");
        TLD__ASSERT(cnt != NULL, "No counts");
        TLD__ASSERT(out != NULL, "No output pointer");
        TLD__ASSERT(data_len > 0,"No data len?");

        total_cnt = 0.0;
        for(int i = 0; i < data_len; i++){
                TLD__ASSERT(cnt[i] >= 0.0, "Count %d is negative or NaN", i);
                total_cnt += cnt[i];
        }
        TLD__ASSERT(total_cnt > 0.0, "Total count is zero");

        TLD__RUN(tld__kde_copy_steps(data,data_len, &ladder ));

        TLD__RUN(tld__kde_default_bandwidth(data,cnt,data_len,&band));

        TLD__RUN(tld__kde_eval(ladder, data_len, data, cnt, data_len, band, total_cnt));

        *out = ladder;

        return TLD_OK;
ERROR:
        if(ladder){
                tld_gfree(ladder);
        }
        return TLD_FAIL;
}

/* ladder[i][1] = sum over j of w[j] * N(ladder[i][0]; data[j], band) / total, for
   i < n_pts, with w = cnt, or 1 when cnt is NULL. */
int tld__kde_eval(double **ladder, int n_pts, const double *data, const double *cnt, int data_len, double band, double total)
{
        for(int i = 0; i < n_pts; i++){
                double d = 0.0;
                for(int j = 0; j < data_len; j++){
                        double add_d = 0.0;
                        TLD__RUN(tld_normal_pdf(ladder[i][0], data[j], band, &add_d));
                        /* two statements: one expression may be fused into an fma */
                        add_d = add_d * (cnt ? cnt[j] : 1.0);
                        d += add_d;
                }
                ladder[i][1] = d / total;
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld__kde_copy_steps(double *data, int data_len, double ***ret)
{
        double** x = NULL;
        TLD__RUN(tld_galloc(&x, data_len,2));
        for(int i = 0; i < data_len;i++){
                x[i][0] = data[i];
                x[i][1] = 0.0;
        }
        *ret = x;
        return TLD_OK;
ERROR:
        if(x){
                tld_gfree(x);
        }
        return TLD_FAIL;
}

/* Evaluation points: n_steps bin centres spanning [min, max]. When all
   data are equal the range is empty, so span mean +/- 4 bandwidths. */
int tld__kde_create_steps(double *data, int data_len, int n_steps, double band, double*** ret)
{
        double** x = NULL;
        double min = DBL_MAX;
        double max = -DBL_MAX;
        double step = 0.0;
        for(int i = 0;i < data_len;i++){
                if(max < data[i]){
                        max = data[i];
                }
                if(min > data[i]){
                        min = data[i];
                }
        }
        if(!(max > min)){
                min = min - 4.0 * band;
                max = max + 4.0 * band;
        }
        step = (max- min)  / (double)(n_steps);
        TLD__RUN(tld_galloc(&x, n_steps,2));
        for(int i = 0; i < n_steps;i++){
                x[i][0] = min + (double) i * step + step / 2.0;
                x[i][1] = 0.0;
        }
        *ret = x;
        return TLD_OK;
ERROR:
        if(x){
                tld_gfree(x);
        }
        return TLD_FAIL;

}

/* Silverman-style bandwidth sigma * (3n/4)^(-1/5). The variance is
   computed in two passes (mean first, then squared deviations) to avoid
   the cancellation of E[x^2] - E[x]^2 for data with a large offset. For
   constant data the bandwidth falls back to 1e-3 * |mean|, or 1.0 when
   the mean is zero. */
int tld__kde_default_bandwidth(double *x,double* cnt, int len, double* band)
{
        double sum_x = 0.0;
        double sum_dd = 0.0;
        double mean;
        double var;
        double sigma;
        double sum = 0.0;
        double b;

        for(int i = 0; i < len; i++){
                double w = cnt ? cnt[i] : 1.0;
                sum_x += w * x[i];
                sum += w;
        }
        TLD__ASSERT(sum > 0.0, "Total weight is zero");
        mean = sum_x / sum;
        TLD__ASSERT(isfinite(mean), "Data contain NaN or infinite values");

        for(int i = 0; i < len; i++){
                double w = cnt ? cnt[i] : 1.0;
                double d = x[i] - mean;
                sum_dd += w * d * d;
        }
        var = sum_dd / sum;
        if(!(var > 0.0)){
                var = 0.0;
        }
        sigma = sqrt(var);

        b = sigma * pow(3.0 * sum / 4.0 , -1.0 / 5.0 );
        if(!(b > 0.0)){
                b = fabs(mean) * 1e-3;
                if(!(b > DBL_MIN)){
                        b = 1.0;
                }
        }
        TLD__ASSERT(isfinite(b), "Bandwidth is not finite");
        *band = b;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* stats: quantile normalisation */

typedef struct {
        double v;
        int idx;
} tld__qnorm_item;

static int tld__qnorm_item_cmp (const void *a, const void *b);

/* Quantile normalisation of the m columns of an n x m matrix (in place).
   The reference distribution is the mean over columns of the sorted
   values. Each group of tied values in a column covers a run of sorted
   positions and gets the mean of the reference values over that run. */
int tld_quantile_normalise(double **data, int n, int m)
{
        double** data_rank = NULL;
        tld__qnorm_item* l = NULL;

        double sum = 0.0;

        TLD__ASSERT(data != NULL, "No data");
        TLD__ASSERT(n > 0, "Need at least one row");
        TLD__ASSERT(m > 0, "Need at least one column");

        for(int i = 0; i < n; i++){
                for(int j = 0; j < m; j++){
                        TLD__ASSERT(!isnan(data[i][j]), "NaN at row %d column %d", i, j);
                }
        }

        TLD__RUN(tld_galloc(&data_rank,n,m));
        TLD__MMALLOC(l, sizeof(tld__qnorm_item) * (size_t) n);

        /* Sorted values of each column */
        for(int column = 0; column < m; column++){
                for(int i = 0; i < n; i++){
                        l[i].idx = i;
                        l[i].v = data[i][column];
                }
                qsort(l, (size_t) n, sizeof(tld__qnorm_item), tld__qnorm_item_cmp);

                for(int i = 0;i < n;i++){
                        data_rank[i][column] = l[i].v;
                }
        }

        /* Reference quantiles: mean across columns at each sorted position */
        for(int i = 0; i < n;i++){
                sum = 0.0;
                for(int j = 0; j < m;j++){
                        sum += data_rank[i][j];
                }
                sum /= (double) m;
                data_rank[i][0] = sum;
        }

        for(int column = 0; column < m; column++){
                for(int i = 0; i < n; i++){
                        l[i].idx = i;
                        l[i].v = data[i][column];
                }
                qsort(l, (size_t) n, sizeof(tld__qnorm_item), tld__qnorm_item_cmp);

                int start = 0;
                while(start < n){
                        int end = start + 1;
                        while(end < n && l[end].v == l[start].v){
                                end++;
                        }
                        sum = 0.0;
                        for(int k = start; k < end; k++){
                                sum += data_rank[k][0];
                        }
                        sum /= (double) (end - start);
                        for(int k = start; k < end; k++){
                                data[l[k].idx][column] = sum;
                        }
                        start = end;
                }
        }

        tld_gfree(data_rank);
        TLD__MFREE(l);
        return TLD_OK;
ERROR:
        if(data_rank){
                tld_gfree(data_rank);
        }
        if(l){
                TLD__MFREE(l);
        }
        return TLD_FAIL;
}

int tld__qnorm_item_cmp (const void *a, const void *b)
{
        const tld__qnorm_item *one = a;
        const tld__qnorm_item *two = b;
        if(one->v > two->v){
                return 1;
        }else if(one->v < two->v){
                return -1;
        }
        /* Equal values: order by original index so the sort is deterministic */
        if(one->idx > two->idx){
                return 1;
        }else if(one->idx < two->idx){
                return -1;
        }
        return 0;
}

/* stats: area under the ROC curve */

struct tld__auc_pt {
        double Y;
        double Y_hat;
};

static int tld__auc_sweep(double *Y, double *Y_hat, int n, double *auc_out, double *thres_out);

/* qsort comparator: ascending Y_hat */
static int tld__auc_pt_sort(const void *a, const void *b) {
        const struct tld__auc_pt *one = a;
        const struct tld__auc_pt *two = b;

        if (one->Y_hat < two->Y_hat) {
                return -1;
        } else if (one->Y_hat > two->Y_hat) {
                return 1;
        } else {
                return 0;
        }
}

/* Sorts the scores, sweeps the ROC curve from the highest score down,
   accumulates the area with the trapezoidal rule (tied scores form one
   step) and records the score nearest to the (0,1) corner. */
int tld__auc_sweep(double *Y, double *Y_hat, int n, double *auc_out, double *thres_out)
{
        struct tld__auc_pt* l = NULL;
        double thres = 0.0;
        double auc = 0.0;
        double tpr = 0.0;
        double fpr = 0.0;
        double last_tpr = 0.0;
        double last_fpr = 0.0;
        double best_distance = INFINITY;
        int tp = 0;
        int fp = 0;
        int total_positive = 0;
        int total_negative = 0;

        TLD__ASSERT(n > 0, "TLD auc needs more than 0 datapoints");
        TLD__ASSERT(Y != NULL, "No labels");
        TLD__ASSERT(Y_hat != NULL, "No predictions");

        TLD__MMALLOC(l, sizeof(struct tld__auc_pt) * (size_t) n);

        for(int i = 0; i < n; i++) {
                if(!(Y[i] >= 0.0 && Y[i] <= 1.0)) {
                        TLD__ERROR_MSG("label %d out of range: %f", i, Y[i]);
                }
                if(isnan(Y_hat[i])) {
                        TLD__ERROR_MSG("prediction %d is NaN", i);
                }
                l[i].Y = Y[i];
                l[i].Y_hat = Y_hat[i];
                if (Y[i] == 1.0) {
                        total_positive++;
                } else {
                        total_negative++;
                }
        }

        if(total_positive == 0 || total_negative == 0) {
                TLD__ERROR_MSG("AUC needs both classes (%d positive, %d negative)", total_positive, total_negative);
        }

        qsort(l, (size_t) n, sizeof(struct tld__auc_pt), tld__auc_pt_sort);

        for (int i = n - 1; i >= 0; i--) {
                if(l[i].Y == 1.0){
                        tp++;
                } else {
                        fp++;
                }

                if(i == 0 || l[i].Y_hat != l[i-1].Y_hat){
                        tpr = (double)tp / (double)total_positive;
                        fpr = (double)fp / (double)total_negative;

                        auc += (fpr - last_fpr) * (tpr + last_tpr) / 2.0;

                        double distance = sqrt(fpr * fpr + (1.0 - tpr) * (1.0 - tpr));
                        if (distance < best_distance) {
                                best_distance = distance;
                                thres = l[i].Y_hat;
                        }

                        last_tpr = tpr;
                        last_fpr = fpr;
                }
        }

        *auc_out = auc;
        *thres_out = thres;

        TLD__MFREE(l);
        return TLD_OK;
ERROR:
        if(l){
                TLD__MFREE(l);
        }
        return TLD_FAIL;
}

/* The best threshold is the score closest to the (0,1) corner of the ROC curve;
   samples with Y_hat >= threshold are called positive. */
int tld_auc(double *Y, double *Y_hat, int n, double *t, double *auc)
{
        double thres = 0.0;
        double area = 0.0;
        TLD__RUN(tld__auc_sweep(Y, Y_hat, n, &area, &thres));
        if(t){
                *t = thres;
        }
        if(auc){
                *auc = area;
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* ---- logsum ------------------------------------------------------------------------ */

#define TLD__LOGSUM_SCALE 1000.0F
#define TLD__LOGSUM_SIZE 16000

static float tld__logsum_lookup[TLD__LOGSUM_SIZE];
static pthread_once_t tld__logsum_once = PTHREAD_ONCE_INIT;

static void tld__logsum_fill_table(void)
{
        for(int i = 0; i < TLD__LOGSUM_SIZE;i++){
                tld__logsum_lookup[i] = logf(1.0F + expf((float) -i / TLD__LOGSUM_SCALE));
        }
}

/* Thread-safe; calling it is optional, tld_logsum() initialises the table on first use. */
void tld_logsum_init(void)
{
        pthread_once(&tld__logsum_once, tld__logsum_fill_table);
}

float tld_logsum(const float a,const float b)
{
        if(isnan(a) || isnan(b)){
                return NAN;
        }
        const float max = TLD_MAX(a, b);
        const float min = TLD_MIN(a, b);

        if(  TLD_NEARLY_EQUAL(min, -INFINITY)){
                return max;
        }
        /* !(d < 15.7) also catches +inf - +inf = NaN */
        if( !((max-min) < 15.7F)){
                return max;
        }
        tld_logsum_init();
        return  max+ tld__logsum_lookup[(int)((max-min)*TLD__LOGSUM_SCALE)];
}

int tld_nearly_equal_float(float a, float b)
{
        const float min = FLT_MIN;
        float absa = fabsf(a);
        float absb = fabsf(b);
        float d = fabsf(a-b);
        int ret = 0;
        if(a == b){
                ret = 1;
        }else if (a == 0.0F || b == 0 || (absa + absb < min)){
                ret =  d < (FLT_EPSILON * min);
        }else{
                ret =  d / TLD_MIN((absa+absb), FLT_MAX) < FLT_EPSILON;
        }
        return ret;
}

int tld_nearly_equal_double(double a, double b)
{
        const double min = DBL_MIN;
        double absa = fabs(a);
        double absb = fabs(b);
        double d = fabs(a-b);
        int ret = 0;
        if(a == b){
                ret = 1;
        }else if (a == 0.0 || b == 0 || (absa + absb < min)){
                ret = d < (DBL_EPSILON * min);
        }else{
                ret = d / TLD_MIN((absa+absb), DBL_MAX) < DBL_EPSILON;
        }
        return ret;
}

#undef TLD__LOGSUM_SCALE
#undef TLD__LOGSUM_SIZE

/* ---- kdtree ------------------------------------------------------------------------ */

/* A tree node: p is the point (the tree's dim doubles, owned by the yard), id the
   caller's id. */
typedef struct tld__kdtree_node {
        double* p;
        struct tld__kdtree_node* left;
        struct tld__kdtree_node* right;
        uint32_t id;
} tld__kdtree_node;

/* The yard owns every node and its point. nodes[0 .. n_node) are in the tree; the
   slots up to n_alloc are allocated and free for later points. Building and
   rebalancing only re-link these nodes, so they never allocate and never move a
   point between nodes. */
struct tld__kdyard {
        tld__kdtree_node** nodes;
        int n_alloc;
        int n_node;
        int vec_len;
};

/* rebalance_at: insertions between balance checks (10000; the oom test lowers it). */
struct tld_kdtree {
        tld__kdtree_node* root;
        struct tld__kdyard* yard;
        int rebalance_at;
        int n_step;
        int depth;
        int max_depth;
        int min_depth;
        int vec_len;
};

static int tld__kdtree_nn(const tld_kdtree *t, const tld__kdtree_node* n, const double *x, int depth, double* min_d, uint32_t *id);

static int tld__kdyard_alloc(struct tld__kdyard ** yard, int size, int len);
static int tld__kdyard_reserve(struct tld__kdyard *y, int n);
static void tld__kdyard_free(struct tld__kdyard *n);

static void tld__kdtree_node_set(tld_kdtree *t, tld__kdtree_node *n, const double *x, uint32_t id);
static double tld__kdtree_dist(const double *a, const double *b, int vec_len);
static void tld__kdtree_relink(tld_kdtree *t);
static tld__kdtree_node* tld__kdtree_link_balanced(tld__kdtree_node **v, int n, int depth, int dim, int *max_depth);
static void tld__kdtree_select_nth(tld__kdtree_node **v, int n, int k, int cd);
static int tld__kdtree_node_alloc(tld__kdtree_node **node, int size);
static void tld__kdtree_node_free(tld__kdtree_node *n);

int tld__kdtree_node_alloc(tld__kdtree_node **node, int size)
{
        tld__kdtree_node* n = NULL;
        TLD__MMALLOC(n, sizeof(tld__kdtree_node));
        TLD__RUN(tld_galloc(&n->p, size));
        *node = n;
        return TLD_OK;
ERROR:
        tld__kdtree_node_free(n);
        return TLD_FAIL;
}

void tld__kdtree_node_free(tld__kdtree_node *n)
{
        if(n){
                tld_gfree(n->p);
                TLD__MFREE(n);
        }
}

int tld__kdyard_alloc(struct tld__kdyard ** yard, int size, int len)
{
        struct tld__kdyard* n = NULL;
        TLD__MMALLOC(n, sizeof(struct tld__kdyard));
        n->vec_len = len;
        TLD__RUN(tld__kdyard_reserve(n, size));
        *yard = n;
        return TLD_OK;
ERROR:
        tld__kdyard_free(n);
        return TLD_FAIL;
}

/* Room for n more nodes after the ones in the tree, growing by at least half. On
   failure the yard is unchanged apart from extra free slots, so the tree is intact. */
int tld__kdyard_reserve(struct tld__kdyard *y, int n)
{
        int need = 0;
        int new_size = 0;
        TLD__ASSERT(n >= 0 && y->n_node <= INT32_MAX - n, "Too many points (%d more after %d)", n, y->n_node);
        need = y->n_node + n;
        if(need <= y->n_alloc){
                return TLD_OK;
        }
        new_size = y->n_alloc + y->n_alloc / 2 + 1;
        if(new_size < need || new_size < y->n_alloc){
                new_size = need;
        }
        TLD__MREALLOC(y->nodes, sizeof(tld__kdtree_node*) * (size_t) new_size);
        while(y->n_alloc < new_size){
                y->nodes[y->n_alloc] = NULL;
                TLD__RUN(tld__kdtree_node_alloc(&y->nodes[y->n_alloc], y->vec_len));
                y->n_alloc++;
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

void tld__kdyard_free(struct tld__kdyard *n)
{
        if(n){
                for(int i = 0; i < n->n_alloc; i++){
                        tld__kdtree_node_free(n->nodes[i]);
                }
                TLD__MFREE(n->nodes);
                TLD__MFREE(n);
        }
}

int tld_kdtree_alloc(tld_kdtree **tree, int dim)
{
        tld_kdtree* t = NULL;
        TLD__ASSERT(tree != NULL, "No output pointer");
        TLD__ASSERT(dim > 0, "Number of dimensions must be positive (got %d)", dim);
        TLD__MMALLOC(t, sizeof(tld_kdtree));
        t->rebalance_at = 10000;
        t->vec_len = dim;
        TLD__RUN(tld__kdyard_alloc(&t->yard, 1024, dim));
        *tree = t;
        return TLD_OK;
ERROR:
        tld_kdtree_free(t);
        return TLD_FAIL;
}

void tld_kdtree_free(tld_kdtree *t)
{
        if(t){
                tld__kdyard_free(t->yard);
                TLD__MFREE(t);
        }
}

int tld_kdtree_reset(tld_kdtree *t)
{
        TLD__ASSERT(t != NULL, "No tree");
        t->root = NULL;
        t->yard->n_node = 0;
        t->depth = 0;
        t->max_depth = 0;
        t->min_depth = 0;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* Put point x (the tree's vec_len doubles) and id into the free node n. */
void tld__kdtree_node_set(tld_kdtree *t, tld__kdtree_node *n, const double *x, uint32_t id)
{
        n->left = NULL;
        n->right = NULL;
        n->id = id;
        for(int i = 0; i < t->vec_len; i++){
                n->p[i] = x[i];
        }
}

/* Reorder v[0..n) so that v[k] holds the node whose coordinate cd would be k-th in
   sorted order, with no larger value before it and no smaller one after it. */
void tld__kdtree_select_nth(tld__kdtree_node **v, int n, int k, int cd)
{
        int lo = 0;
        int hi = n - 1;
        while(lo < hi){
                const double pivot = v[lo + (hi - lo) / 2]->p[cd];
                int i = lo;
                int j = hi;
                while(i <= j){
                        while(v[i]->p[cd] < pivot){
                                i++;
                        }
                        while(v[j]->p[cd] > pivot){
                                j--;
                        }
                        if(i <= j){
                                tld__kdtree_node* tmp = v[i];
                                v[i] = v[j];
                                v[j] = tmp;
                                i++;
                                j--;
                        }
                }
                if(k <= j){
                        hi = j;
                }else if(k >= i){
                        lo = i;
                }else{
                        break;
                }
        }
}

/* Link v[0..n) into a balanced subtree splitting on coordinate depth % dim; returns
   its root. */
tld__kdtree_node* tld__kdtree_link_balanced(tld__kdtree_node **v, int n, int depth, int dim, int *max_depth)
{
        tld__kdtree_node* r = NULL;
        int mid = n / 2;
        if(n <= 0){
                return NULL;
        }
        tld__kdtree_select_nth(v, n, mid, depth % dim);
        r = v[mid];
        if(depth > *max_depth){
                *max_depth = depth;
        }
        r->left = tld__kdtree_link_balanced(v, mid, depth + 1, dim, max_depth);
        r->right = tld__kdtree_link_balanced(v + mid + 1, n - mid - 1, depth + 1, dim, max_depth);
        return r;
}

/* Rebuild the tree balanced from the nodes it holds. */
void tld__kdtree_relink(tld_kdtree *t)
{
        t->max_depth = 0;
        t->min_depth = 0;
        t->root = tld__kdtree_link_balanced(t->yard->nodes, t->yard->n_node, 0, t->vec_len, &t->max_depth);
}

int tld_kdtree_build(tld_kdtree *t, double **x, uint32_t *ids, int n)
{
        TLD__ASSERT(t != NULL, "No tree");
        TLD__ASSERT(n >= 0, "Negative number of points (%d)", n);
        TLD__ASSERT(n == 0 || (x != NULL && ids != NULL), "No points or ids");
        for(int i = 0; i < n; i++){
                TLD__ASSERT(x[i] != NULL, "Point %d is NULL", i);
        }
        TLD__RUN(tld__kdyard_reserve(t->yard, n));
        for(int i = 0; i < n; i++){
                tld__kdtree_node_set(t, t->yard->nodes[t->yard->n_node + i], x[i], ids[i]);
        }
        t->yard->n_node += n;
        tld__kdtree_relink(t);
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_kdtree_insert(tld_kdtree *t, double *x, uint32_t id)
{
        tld__kdtree_node* n = NULL;
        tld__kdtree_node** slot = NULL;
        int depth = 0;
        TLD__ASSERT(t != NULL, "No tree");
        TLD__ASSERT(x != NULL, "No point");

        TLD__RUN(tld__kdyard_reserve(t->yard, 1));
        n = t->yard->nodes[t->yard->n_node];
        tld__kdtree_node_set(t, n, x, id);
        t->yard->n_node++;

        slot = &t->root;
        while(*slot != NULL){
                const int cd = depth % t->vec_len;
                slot = n->p[cd] < (*slot)->p[cd] ? &(*slot)->left : &(*slot)->right;
                depth++;
        }
        *slot = n;
        if(depth > t->max_depth){
                t->max_depth = depth;
        }

        t->n_step = t->n_step + 1;
        if(t->n_step >= t->rebalance_at){
                int test = t->yard->n_node;
                int opt_d = 0;
                while(test){
                        test = test / 2;
                        opt_d++;
                }
                t->n_step = 0;
                if(abs(t->max_depth - opt_d) > 10){
                        tld__kdtree_relink(t);
                }
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_kdtree_rebalance(tld_kdtree *t)
{
        TLD__ASSERT(t != NULL, "No tree");
        tld__kdtree_relink(t);
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* Depth-first nearest-neighbour search below n (at depth). The tree is only read, so
   searches of one tree may run at the same time. */
int tld__kdtree_nn(const tld_kdtree *t, const tld__kdtree_node* n, const double *x, int depth, double* min_d, uint32_t *id)
{
        double d = 0.0;
        int cd = 0;
        int near_left = 0;

        if(n == NULL){
                return TLD_OK;
        }
        d = tld__kdtree_dist(n->p, x, t->vec_len);
        if(d < *min_d){
                *min_d = d;
                *id = n->id;
        }
        cd = depth % t->vec_len;
        near_left = x[cd] < n->p[cd];
        tld__kdtree_nn(t, near_left ? n->left : n->right, x, depth + 1, min_d, id);
        /* the far side can hold a nearer point only if the splitting plane is closer
           than the best distance so far */
        if((n->p[cd] - x[cd]) * (n->p[cd] - x[cd]) < *min_d){
                tld__kdtree_nn(t, near_left ? n->right : n->left, x, depth + 1, min_d, id);
        }
        return TLD_OK;
}

int tld_kdtree_nn_search(tld_kdtree *t, double *x, uint32_t *id)
{
        double min_d = DBL_MAX;
        uint32_t best = 0;
        TLD__ASSERT(t != NULL, "No tree");
        TLD__ASSERT(x != NULL, "No point");
        TLD__ASSERT(id != NULL, "No id");
        TLD__ASSERT(t->root != NULL, "The tree is empty");
        TLD__RUN(tld__kdtree_nn(t, t->root, x, 0, &min_d, &best));
        *id = best;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_kdtree_bf_search(tld_kdtree *t, double *x, uint32_t *id)
{
        double min_d = DBL_MAX;
        double d = 0.0;
        uint32_t best = 0;
        TLD__ASSERT(t != NULL, "No tree");
        TLD__ASSERT(x != NULL, "No point");
        TLD__ASSERT(id != NULL, "No id");
        TLD__ASSERT(t->yard->n_node > 0, "The tree is empty");
        for(int i = 0; i < t->yard->n_node; i++){
                d = tld__kdtree_dist(x, t->yard->nodes[i]->p, t->vec_len);
                if(d < min_d){
                        min_d = d;
                        best = t->yard->nodes[i]->id;
                }
        }
        *id = best;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* Squared Euclidean distance between a and b (vec_len doubles). */
double tld__kdtree_dist(const double *a, const double *b, int vec_len)
{
        double d = 0.0;
        for(int i = 0; i < vec_len; i++){
                const double x = a[i] - b[i];
                d += x * x;
        }
        return d;
}

/* ---- bpm --------------------------------------------------------------------------- */

/* Myers' bit-parallel edit distance (Myers 1999, J. ACM 46:395), in the block form of
 * Hyyrö (2003) for patterns longer than one 64-bit word.
 *
 * The dynamic-programming matrix has a row per pattern byte and a column per text byte;
 * D[j][i] is the distance between the first j pattern bytes and the best stretch of
 * text ending at text byte i. Each column is kept as its vertical differences, one bit
 * per row in Pv (+1) and Mv (-1); a step over one text byte updates a word of 64 rows in
 * a few operations. Row 0 is 0 in every column for a search (a match may start anywhere)
 * and i for an anchored scan (it starts at the first text byte); column 0 is j. The
 * distance of the whole pattern, row m, is followed in d and handed out for every text
 * position: d_e is the smallest distance of the pattern to a stretch of text ending just
 * before e.
 *
 * Kernels (all give the same d for every position):
 *   word   one word, m <= 64
 *   block  words one after another for each text byte, the carry passed down
 *   avx2 / neon   the blocks as a wavefront: lane b of a 4-word vector holds block b and
 *          works on text byte s - b at step s, so the carry from block b - 1 is the
 *          previous step's output, shifted one lane. Rows past m (the padding of the last
 *          word) match nothing; they cannot change rows <= m, which only feed on rows
 *          above them.
 *
 * Bytes are mapped to classes (the distinct bytes of the pattern, or of its letters
 * folded with TLD_BPM_NOCASE; class 0 is every other byte), so a pattern stores one
 * bit row per class rather than per byte value.
 *
 * Where matches start: the best stretch ending at e with distance d starts at most
 * m + d bytes before e. The reversed pattern is scanned anchored over the reversed text
 * before e; after j bytes its row m is the distance of text[e - j, e) to the pattern, and
 * the largest j with distance d is the start. */

enum { TLD__BPM_WORD, TLD__BPM_BLOCK, TLD__BPM_AVX2, TLD__BPM_NEON };

#if (defined(__x86_64__) || defined(__amd64__)) && (defined(__GNUC__) || defined(__clang__))
#define TLD__BPM_HAVE_AVX2 1
#include <immintrin.h>
#define TLD__BPM_TARGET __attribute__((target("avx2")))
#elif defined(__aarch64__) && defined(__ARM_NEON)
#define TLD__BPM_HAVE_NEON 1
#include <arm_neon.h>
#define TLD__BPM_TARGET
#endif

/* Fewest words for the wavefront kernels; below this the block kernel is faster. */
#ifndef TLD__BPM_AVX2_MIN             /* tests set these lower to run the wavefront on short patterns */
#define TLD__BPM_AVX2_MIN 2
#endif
#ifndef TLD__BPM_NEON_MIN
#define TLD__BPM_NEON_MIN 6
#endif

#define TLD__BPM_CHUNK 1024     /* distances handed to a sink at a time */

/* Patterns of at most 64 bytes in long texts: four stretches of text are scanned at once
 * (they are independent, so the CPU overlaps them), each stretch of QMIN to QMAX end
 * positions. Tests set these small to put many stretch boundaries into short texts. */
#ifndef TLD__BPM_IL_QMAX
#define TLD__BPM_IL_QMAX 65536
#endif
#ifndef TLD__BPM_IL_QMIN
#define TLD__BPM_IL_QMIN 1024
#endif
/* tld_bpm_find with patterns over 64 bytes uses the cut-off (the band kernel) when
 * (k + 1) * RATIO <= m: measured on random DNA, the cut-off is faster up to about k = m/8
 * for 128-byte patterns and k = m/5 for longer ones. Both give the same matches. Tests
 * set 0 (always) or a large number (never). */
#ifndef TLD__BPM_BAND_RATIO
#define TLD__BPM_BAND_RATIO 8
#endif

struct tld_bpm {
        uint64_t *peq;          /* [n_class][nwp]: bit j of word w: pattern byte 64w + j is in the class */
        uint64_t *rpeq;         /* the same for the reversed pattern */
        int m;                  /* pattern length */
        int nw;                 /* words: (m + 63) / 64 */
        int nwp;                /* nw rounded up to a multiple of 4; the padding words are 0 */
        int n_class;
        int kernel;
        uint16_t map[256];      /* byte -> class */
};

/* A sink takes the distances d[0 .. cnt) for the end positions e0 .. e0 + cnt - 1, and
 * dmin, the smallest of them (so a sink can pass over a chunk without reading it), and
 * returns 0 to go on, 1 to stop the scan, -1 on failure. */
typedef int (*tld__bpm_sink)(void *ctx, const int32_t *d, int64_t e0, int cnt, int32_t dmin);

static int tld__bpm_scan(const tld_bpm *b, int rev, const uint8_t *t, int64_t n, int anchored,
                         int64_t e_base, uint64_t *ws, tld__bpm_sink sink, void *ctx);

int tld_bpm_alloc(tld_bpm **bpm, const char *pattern, int len, int flags)
{
        tld_bpm *b = NULL;
        const uint8_t *p = (const uint8_t *)pattern;
        size_t words = 0;
        TLD__ASSERT(bpm != NULL, "No output pointer");
        TLD__ASSERT(pattern != NULL, "No pattern");
        TLD__ASSERT(len > 0, "Pattern length must be positive (got %d)", len);
        TLD__ASSERT((flags & ~(TLD_BPM_NOCASE | TLD_BPM_PLAIN)) == 0, "Unknown flags 0x%x", (unsigned)flags);
        TLD__MMALLOC(b, sizeof(tld_bpm));
        b->m = len;
        b->nw = (int)(((int64_t)len + 63) / 64);
        b->nwp = (b->nw + 3) & ~3;
        b->n_class = 1;
        for(int i = 0; i < len; i++){
                int c = p[i];
                if(b->map[c] != 0){
                        continue;
                }
                b->map[c] = (uint16_t)b->n_class;
                if(flags & TLD_BPM_NOCASE){
                        if(c >= 'a' && c <= 'z'){
                                b->map[c - 'a' + 'A'] = (uint16_t)b->n_class;
                        }else if(c >= 'A' && c <= 'Z'){
                                b->map[c - 'A' + 'a'] = (uint16_t)b->n_class;
                        }
                }
                b->n_class++;
        }
        words = (size_t)b->n_class * (size_t)b->nwp;
        TLD__MMALLOC(b->peq, words * sizeof(uint64_t));
        TLD__MMALLOC(b->rpeq, words * sizeof(uint64_t));
        for(int i = 0; i < len; i++){
                const size_t row = (size_t)b->map[p[i]] * (size_t)b->nwp;
                const int ri = len - 1 - i;
                b->peq[row + (size_t)(i / 64)] |= (uint64_t)1 << (i % 64);
                b->rpeq[row + (size_t)(ri / 64)] |= (uint64_t)1 << (ri % 64);
        }
        b->kernel = b->nw == 1 ? TLD__BPM_WORD : TLD__BPM_BLOCK;
        if(!(flags & TLD_BPM_PLAIN)){
#if defined(TLD__BPM_HAVE_AVX2)
                if(b->nw >= TLD__BPM_AVX2_MIN && __builtin_cpu_supports("avx2")){
                        b->kernel = TLD__BPM_AVX2;
                }
#elif defined(TLD__BPM_HAVE_NEON)
                if(b->nw >= TLD__BPM_NEON_MIN){
                        b->kernel = TLD__BPM_NEON;
                }
#endif
        }
        *bpm = b;
        return TLD_OK;
ERROR:
        tld_bpm_free(b);
        return TLD_FAIL;
}

void tld_bpm_free(tld_bpm *b)
{
        if(b){
                TLD__MFREE(b->peq);
                TLD__MFREE(b->rpeq);
                TLD__MFREE(b);
        }
}

const char *tld_bpm_kernel(const tld_bpm *b)
{
        TLD__ASSERT(b != NULL, "No pattern");
        switch(b->kernel){
        case TLD__BPM_WORD: return "word";
        case TLD__BPM_BLOCK: return "block";
        case TLD__BPM_AVX2: return "avx2";
        default: return "neon";
        }
ERROR:
        return NULL;
}

/* ------------------------------------------------------------------------ */
/* kernels                                                                  */
/* ------------------------------------------------------------------------ */

/* m <= 64: one word. */
static int tld__bpm_scan_word(const tld_bpm *b, const uint64_t *peq, const uint8_t *t, int64_t n,
                              int anchored, int64_t e_base, tld__bpm_sink sink, void *ctx)
{
        int32_t buf[TLD__BPM_CHUNK];
        const uint16_t *map = b->map;
        const size_t nwp = (size_t)b->nwp;
        const uint64_t hin = anchored ? 1 : 0;
        const int r = b->m - 1;
        uint64_t Pv = ~(uint64_t)0;
        uint64_t Mv = 0;
        int32_t d = b->m;
        int64_t e0 = e_base + 1;
        int cnt = 0;
        int32_t cmin = INT32_MAX;
        int st;
        for(int64_t i = 0; i < n; i++){
                const uint64_t Eq = peq[(size_t)map[t[i]] * nwp];
                const uint64_t Xv = Eq | Mv;
                const uint64_t Xh = (((Eq & Pv) + Pv) ^ Pv) | Eq;
                uint64_t Ph = Mv | ~(Xh | Pv);
                uint64_t Mh = Pv & Xh;
                d += (int32_t)((Ph >> r) & 1) - (int32_t)((Mh >> r) & 1);
                Ph = (Ph << 1) | hin;
                Mh = Mh << 1;
                Pv = Mh | ~(Xv | Ph);
                Mv = Ph & Xv;
                buf[cnt++] = d;
                cmin = d < cmin ? d : cmin;
                if(cnt == TLD__BPM_CHUNK){
                        if((st = sink(ctx, buf, e0, cnt, cmin)) != 0){
                                return st;
                        }
                        e0 += cnt;
                        cnt = 0;
                        cmin = INT32_MAX;
                }
        }
        return cnt ? sink(ctx, buf, e0, cnt, cmin) : 0;
}

/* m > 64: the words of each column one after another. ws holds 2 * nw words. */
static int tld__bpm_scan_block(const tld_bpm *b, const uint64_t *peq, const uint8_t *t, int64_t n,
                               int anchored, int64_t e_base, uint64_t *ws, tld__bpm_sink sink, void *ctx)
{
        int32_t buf[TLD__BPM_CHUNK];
        const uint16_t *map = b->map;
        const size_t nwp = (size_t)b->nwp;
        const int last = b->nw - 1;
        const int r = (b->m - 1) % 64;
        const uint64_t hin = anchored ? 1 : 0;
        uint64_t *P = ws;
        uint64_t *M = ws + b->nw;
        int32_t d = b->m;
        int64_t e0 = e_base + 1;
        int cnt = 0;
        int32_t cmin = INT32_MAX;
        int st;
        for(int w = 0; w < b->nw; w++){
                P[w] = ~(uint64_t)0;
                M[w] = 0;
        }
        for(int64_t i = 0; i < n; i++){
                const uint64_t *row = peq + (size_t)map[t[i]] * nwp;
                uint64_t hp = hin;
                uint64_t hn = 0;
                for(int w = 0; w < last; w++){
                        const uint64_t Pv = P[w];
                        const uint64_t Mv = M[w];
                        uint64_t Eq = row[w];
                        const uint64_t Xv = Eq | Mv;
                        Eq |= hn;
                        const uint64_t Xh = (((Eq & Pv) + Pv) ^ Pv) | Eq;
                        uint64_t Ph = Mv | ~(Xh | Pv);
                        uint64_t Mh = Pv & Xh;
                        const uint64_t op = Ph >> 63;
                        const uint64_t on = Mh >> 63;
                        Ph = (Ph << 1) | hp;
                        Mh = (Mh << 1) | hn;
                        P[w] = Mh | ~(Xv | Ph);
                        M[w] = Ph & Xv;
                        hp = op;
                        hn = on;
                }
                {
                        const uint64_t Pv = P[last];
                        const uint64_t Mv = M[last];
                        uint64_t Eq = row[last];
                        const uint64_t Xv = Eq | Mv;
                        Eq |= hn;
                        const uint64_t Xh = (((Eq & Pv) + Pv) ^ Pv) | Eq;
                        uint64_t Ph = Mv | ~(Xh | Pv);
                        uint64_t Mh = Pv & Xh;
                        d += (int32_t)((Ph >> r) & 1) - (int32_t)((Mh >> r) & 1);
                        Ph = (Ph << 1) | hp;
                        Mh = (Mh << 1) | hn;
                        P[last] = Mh | ~(Xv | Ph);
                        M[last] = Ph & Xv;
                }
                buf[cnt++] = d;
                cmin = d < cmin ? d : cmin;
                if(cnt == TLD__BPM_CHUNK){
                        if((st = sink(ctx, buf, e0, cnt, cmin)) != 0){
                                return st;
                        }
                        e0 += cnt;
                        cnt = 0;
                        cmin = INT32_MAX;
                }
        }
        return cnt ? sink(ctx, buf, e0, cnt, cmin) : 0;
}

/* Four 64-bit lanes: one __m256i (AVX2) or two uint64x2_t (NEON). */
#if defined(TLD__BPM_HAVE_AVX2)
typedef __m256i tld__u4;
#define TLD__U4_FN static inline __attribute__((always_inline, target("avx2")))
TLD__U4_FN tld__u4 tld__u4_load(const uint64_t *p) { return _mm256_loadu_si256((const __m256i *)(const void *)p); }
TLD__U4_FN void tld__u4_store(uint64_t *p, tld__u4 a) { _mm256_storeu_si256((__m256i *)(void *)p, a); }
TLD__U4_FN tld__u4 tld__u4_set(uint64_t a, uint64_t b, uint64_t c, uint64_t d)
{
        return _mm256_set_epi64x((long long)d, (long long)c, (long long)b, (long long)a);
}
TLD__U4_FN tld__u4 tld__u4_and(tld__u4 a, tld__u4 b) { return _mm256_and_si256(a, b); }
TLD__U4_FN tld__u4 tld__u4_or(tld__u4 a, tld__u4 b) { return _mm256_or_si256(a, b); }
TLD__U4_FN tld__u4 tld__u4_xor(tld__u4 a, tld__u4 b) { return _mm256_xor_si256(a, b); }
TLD__U4_FN tld__u4 tld__u4_add(tld__u4 a, tld__u4 b) { return _mm256_add_epi64(a, b); }
TLD__U4_FN tld__u4 tld__u4_not(tld__u4 a) { return _mm256_xor_si256(a, _mm256_set1_epi64x(-1)); }
TLD__U4_FN tld__u4 tld__u4_shl1(tld__u4 a) { return _mm256_slli_epi64(a, 1); }
TLD__U4_FN tld__u4 tld__u4_shr63(tld__u4 a) { return _mm256_srli_epi64(a, 63); }
/* [prev lane 3, cur lane 0, cur lane 1, cur lane 2] */
TLD__U4_FN tld__u4 tld__u4_shift_in(tld__u4 prev, tld__u4 cur)
{
        const tld__u4 c = _mm256_permute4x64_epi64(cur, _MM_SHUFFLE(2, 1, 0, 3));
        const tld__u4 p = _mm256_permute4x64_epi64(prev, _MM_SHUFFLE(2, 1, 0, 3));
        return _mm256_blend_epi32(c, p, 0x03);
}
/* lanes whose mask is all ones take a, the others b */
TLD__U4_FN tld__u4 tld__u4_sel(tld__u4 mask, tld__u4 a, tld__u4 b) { return _mm256_blendv_epi8(b, a, mask); }
#elif defined(TLD__BPM_HAVE_NEON)
typedef struct { uint64x2_t lo, hi; } tld__u4;
#define TLD__U4_FN static inline __attribute__((always_inline))
TLD__U4_FN tld__u4 tld__u4_load(const uint64_t *p) { tld__u4 r = { vld1q_u64(p), vld1q_u64(p + 2) }; return r; }
TLD__U4_FN void tld__u4_store(uint64_t *p, tld__u4 a) { vst1q_u64(p, a.lo); vst1q_u64(p + 2, a.hi); }
TLD__U4_FN tld__u4 tld__u4_set(uint64_t a, uint64_t b, uint64_t c, uint64_t d)
{
        tld__u4 r = { vcombine_u64(vcreate_u64(a), vcreate_u64(b)), vcombine_u64(vcreate_u64(c), vcreate_u64(d)) };
        return r;
}
TLD__U4_FN tld__u4 tld__u4_and(tld__u4 a, tld__u4 b) { tld__u4 r = { vandq_u64(a.lo, b.lo), vandq_u64(a.hi, b.hi) }; return r; }
TLD__U4_FN tld__u4 tld__u4_or(tld__u4 a, tld__u4 b) { tld__u4 r = { vorrq_u64(a.lo, b.lo), vorrq_u64(a.hi, b.hi) }; return r; }
TLD__U4_FN tld__u4 tld__u4_xor(tld__u4 a, tld__u4 b) { tld__u4 r = { veorq_u64(a.lo, b.lo), veorq_u64(a.hi, b.hi) }; return r; }
TLD__U4_FN tld__u4 tld__u4_add(tld__u4 a, tld__u4 b) { tld__u4 r = { vaddq_u64(a.lo, b.lo), vaddq_u64(a.hi, b.hi) }; return r; }
TLD__U4_FN tld__u4 tld__u4_not(tld__u4 a)
{
        tld__u4 r = { vreinterpretq_u64_u32(vmvnq_u32(vreinterpretq_u32_u64(a.lo))),
                      vreinterpretq_u64_u32(vmvnq_u32(vreinterpretq_u32_u64(a.hi))) };
        return r;
}
TLD__U4_FN tld__u4 tld__u4_shl1(tld__u4 a) { tld__u4 r = { vshlq_n_u64(a.lo, 1), vshlq_n_u64(a.hi, 1) }; return r; }
TLD__U4_FN tld__u4 tld__u4_shr63(tld__u4 a) { tld__u4 r = { vshrq_n_u64(a.lo, 63), vshrq_n_u64(a.hi, 63) }; return r; }
TLD__U4_FN tld__u4 tld__u4_shift_in(tld__u4 prev, tld__u4 cur)
{
        tld__u4 r = { vextq_u64(prev.hi, cur.lo, 1), vextq_u64(cur.lo, cur.hi, 1) };
        return r;
}
TLD__U4_FN tld__u4 tld__u4_sel(tld__u4 mask, tld__u4 a, tld__u4 b)
{
        tld__u4 r = { vbslq_u64(mask.lo, a.lo, b.lo), vbslq_u64(mask.hi, a.hi, b.hi) };
        return r;
}
#endif

#if defined(TLD__BPM_HAVE_AVX2) || defined(TLD__BPM_HAVE_NEON)
/* The class of text byte i, or class 0 outside the text (lanes that have not started
 * or have finished; their results are never read). */
#define TLD__BPM_CLS(i) (((i) >= 0 && (i) < n) ? (size_t)map[t[(i)]] : 0)

/* nw >= 2: the wavefront. ws holds 4 * nwp words. */
static TLD__BPM_TARGET int tld__bpm_scan_wave(const tld_bpm *b, const uint64_t *peq, const uint8_t *t, int64_t n,
                                              int anchored, int64_t e_base, uint64_t *ws, tld__bpm_sink sink, void *ctx)
{
        int32_t buf[TLD__BPM_CHUNK];
        const uint16_t *map = b->map;
        const int nw = b->nw;
        const size_t nwp = (size_t)b->nwp;
        const int nv = b->nwp / 4;
        const int lv = (nw - 1) / 4;            /* vector and lane of the last word */
        const int ll = (nw - 1) % 4;
        const int r = (b->m - 1) % 64;
        const int64_t steps = n + nw - 1;
        const int64_t safe_from = 4 * (int64_t)nv - 1; /* from here every lane is inside the text ... */
        uint64_t *P = ws;
        uint64_t *M = ws + nwp;
        uint64_t *HP = ws + 2 * nwp;            /* each lane's carry out of the previous step */
        uint64_t *HN = ws + 3 * nwp;
        const tld__u4 zero = tld__u4_set(0, 0, 0, 0);
        const tld__u4 first_hp = tld__u4_set(0, 0, 0, anchored ? 1 : 0);
        uint64_t lane[4];
        int32_t d = b->m;
        int64_t e0 = e_base + 1;
        int cnt = 0;
        int32_t cmin = INT32_MAX;
        int st;
        for(size_t w = 0; w < nwp; w++){
                P[w] = ~(uint64_t)0;
                M[w] = 0;
                HP[w] = 0;
                HN[w] = 0;
        }
        for(int64_t s = 0; s < steps; s++){
                const int edge = s < safe_from || s >= n;  /* ... up to here */
                tld__u4 prevp = first_hp;
                tld__u4 prevn = zero;
                int64_t ph_r = 0;
                int64_t mh_r = 0;
                for(int v = 0; v < nv; v++){
                        const size_t b0 = 4 * (size_t)v;
                        const tld__u4 hpv = tld__u4_load(HP + b0);
                        const tld__u4 hnv = tld__u4_load(HN + b0);
                        const tld__u4 hp = tld__u4_shift_in(prevp, hpv);
                        const tld__u4 hn = tld__u4_shift_in(prevn, hnv);
                        const tld__u4 Pv = tld__u4_load(P + b0);
                        const tld__u4 Mv = tld__u4_load(M + b0);
                        const int64_t i0 = s - (int64_t)b0;
                        size_t c0, c1, c2, c3;
                        prevp = hpv;
                        prevn = hnv;
                        if(edge){
                                c0 = TLD__BPM_CLS(i0);
                                c1 = TLD__BPM_CLS(i0 - 1);
                                c2 = TLD__BPM_CLS(i0 - 2);
                                c3 = TLD__BPM_CLS(i0 - 3);
                        }else{
                                c0 = map[t[i0]];
                                c1 = map[t[i0 - 1]];
                                c2 = map[t[i0 - 2]];
                                c3 = map[t[i0 - 3]];
                        }
                        tld__u4 Eq = tld__u4_set(peq[c0 * nwp + b0], peq[c1 * nwp + b0 + 1],
                                                 peq[c2 * nwp + b0 + 2], peq[c3 * nwp + b0 + 3]);
                        const tld__u4 Xv = tld__u4_or(Eq, Mv);
                        Eq = tld__u4_or(Eq, hn);
                        const tld__u4 Xh = tld__u4_or(tld__u4_xor(tld__u4_add(tld__u4_and(Eq, Pv), Pv), Pv), Eq);
                        tld__u4 Ph = tld__u4_or(Mv, tld__u4_not(tld__u4_or(Xh, Pv)));
                        tld__u4 Mh = tld__u4_and(Pv, Xh);
                        if(v == lv){
                                tld__u4_store(lane, Ph);
                                ph_r = (int64_t)((lane[ll] >> r) & 1);
                                tld__u4_store(lane, Mh);
                                mh_r = (int64_t)((lane[ll] >> r) & 1);
                        }
                        const tld__u4 op = tld__u4_shr63(Ph);
                        const tld__u4 on = tld__u4_shr63(Mh);
                        Ph = tld__u4_or(tld__u4_shl1(Ph), hp);
                        Mh = tld__u4_or(tld__u4_shl1(Mh), hn);
                        tld__u4 nP = tld__u4_or(Mh, tld__u4_not(tld__u4_or(Xv, Ph)));
                        tld__u4 nM = tld__u4_and(Ph, Xv);
                        if(i0 < 3){             /* lanes that have not started keep their column */
                                const uint64_t on1 = ~(uint64_t)0;
                                const tld__u4 act = tld__u4_set(i0 >= 0 ? on1 : 0, i0 >= 1 ? on1 : 0,
                                                                i0 >= 2 ? on1 : 0, i0 >= 3 ? on1 : 0);
                                nP = tld__u4_sel(act, nP, Pv);
                                nM = tld__u4_sel(act, nM, Mv);
                        }
                        tld__u4_store(P + b0, nP);
                        tld__u4_store(M + b0, nM);
                        tld__u4_store(HP + b0, op);
                        tld__u4_store(HN + b0, on);
                }
                if(s >= nw - 1){                /* the last word is at text byte s - (nw - 1) */
                        d += (int32_t)(ph_r - mh_r);
                        buf[cnt++] = d;
                        cmin = d < cmin ? d : cmin;
                        if(cnt == TLD__BPM_CHUNK){
                                if((st = sink(ctx, buf, e0, cnt, cmin)) != 0){
                                        return st;
                                }
                                e0 += cnt;
                                cnt = 0;
                                cmin = INT32_MAX;
                        }
                }
        }
        return cnt ? sink(ctx, buf, e0, cnt, cmin) : 0;
}
#undef TLD__BPM_CLS
#endif

/* m > 64, for tld_bpm_find only: the block kernel with Ukkonen's cut-off (Ukkonen 1985;
 * in blocks as in Hyyro 2003 and edlib). Only distances <= k are needed exactly; for a
 * larger one it is enough to know that it is larger. Blocks 0 .. y are computed; every
 * cell of the blocks below y is > k. Such cells can only feed cells that are > k as well
 * (a cell is the smallest of its neighbours plus 0 or 1), so leaving them out changes no
 * cell <= k. A block is added when the bottom of block y was <= k in the last column
 * (the lowest row <= k moves down by at most one per column); its last column is taken
 * as one more than the row above it, row by row, values that are all > k like the true
 * ones, which again leaves every cell <= k exact. A block is dropped when its bottom row
 * is >= k + 64: no row of it can then be <= k. Row m is handed out exactly while the last
 * block is computed and it is <= k, and as k + 1 otherwise. ws holds 3 * nw words. */
static int tld__bpm_scan_band(const tld_bpm *b, const uint64_t *peq, const uint8_t *t, int64_t n,
                              int32_t k, int64_t e_base, uint64_t *ws, tld__bpm_sink sink, void *ctx)
{
        int32_t buf[TLD__BPM_CHUNK];
        const uint16_t *map = b->map;
        const size_t nwp = (size_t)b->nwp;
        const int last = b->nw - 1;
        const int r = (b->m - 1) % 64;
        const int32_t over = k + 1;
        uint64_t *P = ws;
        uint64_t *M = ws + b->nw;
        int64_t *S = (int64_t *)(void *)(ws + 2 * (size_t)b->nw);      /* each block's bottom row */
        int64_t dm = b->m;              /* row m, while the last block is computed */
        int y = k / 64;                 /* column 0 is j, so rows past k are > k */
        int64_t e0 = e_base + 1;
        int cnt = 0;
        int32_t cmin = INT32_MAX;
        int st;
        if(y > last){
                y = last;
        }
        for(int w = 0; w <= y; w++){
                P[w] = ~(uint64_t)0;
                M[w] = 0;
                S[w] = 64 * (int64_t)(w + 1);
        }
        for(int64_t i = 0; i < n; i++){
                const uint64_t *row = peq + (size_t)map[t[i]] * nwp;
                uint64_t hp = 0;
                uint64_t hn = 0;
                int32_t d = over;
                if(y < last && S[y] <= k){
                        y++;
                        P[y] = ~(uint64_t)0;
                        M[y] = 0;
                        S[y] = S[y - 1] + 64;
                        if(y == last){
                                dm = S[y - 1] + r + 1;
                        }
                }
                for(int w = 0; w <= y; w++){
                        const uint64_t Pv = P[w];
                        const uint64_t Mv = M[w];
                        uint64_t Eq = row[w];
                        const uint64_t Xv = Eq | Mv;
                        Eq |= hn;
                        const uint64_t Xh = (((Eq & Pv) + Pv) ^ Pv) | Eq;
                        uint64_t Ph = Mv | ~(Xh | Pv);
                        uint64_t Mh = Pv & Xh;
                        const uint64_t op = Ph >> 63;
                        const uint64_t on = Mh >> 63;
                        if(w == last){
                                dm += (int64_t)((Ph >> r) & 1) - (int64_t)((Mh >> r) & 1);
                                d = dm <= k ? (int32_t)dm : over;
                        }
                        Ph = (Ph << 1) | hp;
                        Mh = (Mh << 1) | hn;
                        P[w] = Mh | ~(Xv | Ph);
                        M[w] = Ph & Xv;
                        S[w] += (int64_t)op - (int64_t)on;
                        hp = op;
                        hn = on;
                }
                while(y > 0 && S[y] >= (int64_t)k + 64){
                        y--;
                }
                buf[cnt++] = d;
                cmin = d < cmin ? d : cmin;
                if(cnt == TLD__BPM_CHUNK){
                        if((st = sink(ctx, buf, e0, cnt, cmin)) != 0){
                                return st;
                        }
                        e0 += cnt;
                        cnt = 0;
                        cmin = INT32_MAX;
                }
        }
        return cnt ? sink(ctx, buf, e0, cnt, cmin) : 0;
}

/* m <= 64: four stretches of text at once. Stretch j is the T bytes from a[j] (all inside
 * the text); its distances go to sinks[j] (ctxs[j]) for end positions a[j] + 1 ..
 * a[j] + T. Each stretch is the word kernel on its own; the four are written out side by
 * side so their steps overlap. Returns -1 when a sink fails. */
static int tld__bpm_scan_word4(const tld_bpm *b, const uint8_t *t, const int64_t *a, int64_t T,
                               tld__bpm_sink const *sinks, void *const *ctxs)
{
        int32_t buf[4][TLD__BPM_CHUNK];
        int32_t cmin[4];
        const uint16_t *map = b->map;
        const uint64_t *peq = b->peq;
        const size_t nwp = (size_t)b->nwp;
        const int r = b->m - 1;
        const uint8_t *t0 = t + a[0], *t1 = t + a[1], *t2 = t + a[2], *t3 = t + a[3];
        uint64_t P0 = ~(uint64_t)0, P1 = ~(uint64_t)0, P2 = ~(uint64_t)0, P3 = ~(uint64_t)0;
        uint64_t M0 = 0, M1 = 0, M2 = 0, M3 = 0;
        int32_t d0 = b->m, d1 = b->m, d2 = b->m, d3 = b->m;
        for(int64_t i0 = 0; i0 < T; i0 += TLD__BPM_CHUNK){
                const int cnt = (int)(T - i0 < TLD__BPM_CHUNK ? T - i0 : TLD__BPM_CHUNK);
                cmin[0] = cmin[1] = cmin[2] = cmin[3] = INT32_MAX;
#define TLD__BPM_STEP(P, M, D, TP, J)                                                    \
                {                                                                       \
                        const uint64_t Eq = peq[(size_t)map[TP[i0 + ii]] * nwp];        \
                        const uint64_t Xv = Eq | M;                                     \
                        const uint64_t Xh = (((Eq & P) + P) ^ P) | Eq;                  \
                        uint64_t Ph = M | ~(Xh | P);                                    \
                        uint64_t Mh = P & Xh;                                           \
                        D += (int32_t)((Ph >> r) & 1) - (int32_t)((Mh >> r) & 1);       \
                        Ph <<= 1;                                                       \
                        Mh <<= 1;                                                       \
                        P = Mh | ~(Xv | Ph);                                            \
                        M = Ph & Xv;                                                    \
                        buf[J][ii] = D;                                                 \
                        cmin[J] = D < cmin[J] ? D : cmin[J];                            \
                }
                for(int ii = 0; ii < cnt; ii++){
                        TLD__BPM_STEP(P0, M0, d0, t0, 0)
                        TLD__BPM_STEP(P1, M1, d1, t1, 1)
                        TLD__BPM_STEP(P2, M2, d2, t2, 2)
                        TLD__BPM_STEP(P3, M3, d3, t3, 3)
                }
#undef TLD__BPM_STEP
                for(int j = 0; j < 4; j++){
                        if(sinks[j](ctxs[j], buf[j], a[j] + 1 + i0, cnt, cmin[j]) < 0){
                                return -1;
                        }
                }
        }
        return 0;
}

/* Scan text t[0, n) (text position e_base + i for t[i]) with the pattern (rev: the
 * reversed pattern), anchored at t[0] or not; ws holds 4 * nwp words. Returns the last
 * sink result: 0 done, 1 stopped, -1 failed. */
static int tld__bpm_scan(const tld_bpm *b, int rev, const uint8_t *t, int64_t n, int anchored,
                         int64_t e_base, uint64_t *ws, tld__bpm_sink sink, void *ctx)
{
        const uint64_t *peq = rev ? b->rpeq : b->peq;
        switch(b->kernel){
        case TLD__BPM_WORD:
                return tld__bpm_scan_word(b, peq, t, n, anchored, e_base, sink, ctx);
#if defined(TLD__BPM_HAVE_AVX2)
        case TLD__BPM_AVX2:
                return tld__bpm_scan_wave(b, peq, t, n, anchored, e_base, ws, sink, ctx);
#elif defined(TLD__BPM_HAVE_NEON)
        case TLD__BPM_NEON:
                return tld__bpm_scan_wave(b, peq, t, n, anchored, e_base, ws, sink, ctx);
#endif
        default:
                return tld__bpm_scan_block(b, peq, t, n, anchored, e_base, ws, sink, ctx);
        }
}

/* ------------------------------------------------------------------------ */
/* starts, matches, the best match                                          */
/* ------------------------------------------------------------------------ */

/* Working memory of one call: a scan forward, a scan backward from a match's end, and
 * the reversed text before that end. A pattern of one 64-bit word (m <= 64, so nwp is 4)
 * uses the arrays inside the struct, so a call with a short pattern allocates nothing
 * for its scans (tld_doc.h makes thousands of such calls per question). */
#define TLD__BPM_WORK_SMALL_WORDS 16                    /* 4 * nwp for nwp = 4 */
#define TLD__BPM_WORK_SMALL_M 64
struct tld__bpm_work {
        uint64_t *ws_fwd;
        uint64_t *ws_rev;
        uint8_t *rbuf;          /* 2 * m bytes: a match is at most m + d <= 2m long */
        int small;              /* ws_fwd and rbuf point into the arrays below */
        uint64_t ws_small[2 * TLD__BPM_WORK_SMALL_WORDS];
        uint8_t rbuf_small[2 * TLD__BPM_WORK_SMALL_M];
};

static int tld__bpm_work_alloc(const tld_bpm *b, struct tld__bpm_work *w)
{
        const size_t words = 4 * (size_t)b->nwp;
        w->ws_fwd = NULL;
        w->ws_rev = NULL;
        w->rbuf = NULL;
        w->small = words <= TLD__BPM_WORK_SMALL_WORDS && b->m <= TLD__BPM_WORK_SMALL_M;
        if(w->small){
                memset(w->ws_small, 0, sizeof w->ws_small);
                memset(w->rbuf_small, 0, sizeof w->rbuf_small);
                w->ws_fwd = w->ws_small;
                w->ws_rev = w->ws_fwd + words;
                w->rbuf = w->rbuf_small;
                return TLD_OK;
        }
        TLD__MMALLOC(w->ws_fwd, 2 * words * sizeof(uint64_t));
        w->ws_rev = w->ws_fwd + words;
        TLD__MMALLOC(w->rbuf, 2 * (size_t)b->m);
        return TLD_OK;
ERROR:
        TLD__MFREE(w->ws_fwd);
        return TLD_FAIL;
}

static void tld__bpm_work_free(struct tld__bpm_work *w)
{
        if(w->small){
                w->ws_fwd = NULL;
                w->rbuf = NULL;
                w->small = 0;
                return;
        }
        TLD__MFREE(w->ws_fwd);
        TLD__MFREE(w->rbuf);
}

struct tld__bpm_start_ctx {
        int32_t d;
        int64_t j;              /* the longest stretch so far with distance d */
};

static int tld__bpm_start_sink(void *ctx, const int32_t *d, int64_t e0, int cnt, int32_t dmin)
{
        struct tld__bpm_start_ctx *c = ctx;
        if(dmin > c->d){                /* no stretch in this chunk has distance d */
                return 0;
        }
        for(int i = 0; i < cnt; i++){
                if(d[i] == c->d){
                        c->j = e0 + i;
                }
        }
        return 0;
}

/* The start of the match ending at e with distance d: e - j for the largest j with
 * distance(pattern, t[e - j, e)) == d, j <= m + d. */
static int tld__bpm_start(const tld_bpm *b, const uint8_t *t, int64_t e, int32_t d,
                          struct tld__bpm_work *w, int64_t *start)
{
        int64_t len = (int64_t)b->m + d;
        struct tld__bpm_start_ctx c;
        if(len > e){
                len = e;
        }
        for(int64_t j = 0; j < len; j++){
                w->rbuf[j] = t[e - 1 - j];
        }
        c.d = d;
        c.j = d == b->m ? 0 : -1;       /* j = 0, the empty stretch, has distance m */
        TLD__RUN(tld__bpm_scan(b, 1, w->rbuf, len, 1, 0, w->ws_rev, tld__bpm_start_sink, &c) == 0 ? TLD_OK : TLD_FAIL);
        TLD__ASSERT(c.j >= 0, "Internal error: no start for the match ending at %lld (distance %d)",
               (long long)e, (int)d);
        *start = e - c.j;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* The candidate test for the end positions of one stretch of text: an end in [lo, hi)
 * whose distance is <= k and no larger than either neighbour's. */
struct tld__bpm_det {
        int64_t lo;
        int64_t hi;
        int64_t ep;             /* the end position waiting for its right neighbour, or -1 */
        int32_t dp;             /* its distance */
        int32_t dl;             /* the distance at ep - 1 (m before the first position) */
};

/* Candidates of one stretch, kept until the stretches before it are done. */
struct tld__bpm_cand {
        int64_t e;
        int32_t d;
};
struct tld__bpm_cands {
        struct tld__bpm_cand *x;
        int64_t n;
        int64_t n_alloc;
};

struct tld__bpm_find_ctx {
        const tld_bpm *b;
        const uint8_t *t;
        int64_t n;
        struct tld__bpm_work *w;
        tld_bpm_hit *hits;
        int64_t n_hits;
        int64_t n_alloc;
        struct tld__bpm_det det;        /* of the stretch scanned one at a time */
        int32_t k;
        int band;               /* scan with the cut-off */
        int first_only;         /* stop once the first match is settled */
};

/* a is the better of two overlapping matches */
static int tld__bpm_better(const tld_bpm_hit *a, const tld_bpm_hit *b)
{
        if(a->dist != b->dist){
                return a->dist < b->dist;
        }
        if(a->start != b->start){
                return a->start < b->start;
        }
        return a->end > b->end;
}

/* A local minimum of the distance at end e, in text order: find its start and keep it
 * unless an overlapping kept match is better; the kept matches it beats are dropped. */
static int tld__bpm_candidate(struct tld__bpm_find_ctx *c, int64_t e, int32_t d)
{
        tld_bpm_hit h;
        int64_t j;
        h.end = e;
        h.dist = (int)d;
        TLD__RUN(tld__bpm_start(c->b, c->t, e, d, c->w, &h.start));
        /* kept matches end in order, so the ones overlapping h are the last few */
        j = c->n_hits;
        while(j > 0 && c->hits[j - 1].end > h.start){
                if(!tld__bpm_better(&h, &c->hits[j - 1])){
                        return TLD_OK;
                }
                j--;
        }
        c->n_hits = j;
        if(c->n_hits == c->n_alloc){
                int64_t na = c->n_alloc ? c->n_alloc * 2 : 16;
                TLD__MREALLOC(c->hits, (size_t)na * sizeof(tld_bpm_hit));
                c->n_alloc = na;
        }
        c->hits[c->n_hits++] = h;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

static void tld__bpm_det_init(struct tld__bpm_det *s, int64_t lo, int64_t hi, int32_t m)
{
        s->lo = lo;
        s->hi = hi;
        s->ep = -1;
        s->dp = m;
        s->dl = m;
}

/* Feed the distance d at end e; e - 1 is then decided. A candidate goes to out, or
 * straight to c when out is NULL. */
static int tld__bpm_det_step(struct tld__bpm_det *s, int64_t e, int32_t d, struct tld__bpm_find_ctx *c,
                             struct tld__bpm_cands *out)
{
        if(s->ep >= 0){
                if(s->ep >= s->lo && s->ep < s->hi && s->dp <= c->k && s->dp <= s->dl && s->dp <= d){
                        if(out){
                                if(out->n == out->n_alloc){
                                        int64_t na = out->n_alloc ? out->n_alloc * 2 : 64;
                                        TLD__MREALLOC(out->x, (size_t)na * sizeof(struct tld__bpm_cand));
                                        out->n_alloc = na;
                                }
                                out->x[out->n].e = s->ep;
                                out->x[out->n].d = s->dp;
                                out->n++;
                        }else{
                                TLD__RUN(tld__bpm_candidate(c, s->ep, s->dp));
                        }
                }
                s->dl = s->dp;
        }
        s->ep = e;
        s->dp = d;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* Feed a chunk. When every distance in it is above k no position in it is a candidate:
 * only its first distance is needed (the right neighbour of the position waiting from
 * the last chunk) and its last two (the new waiting position and its left neighbour);
 * the state is then what stepping through the whole chunk would leave. */
static int tld__bpm_det_chunk(struct tld__bpm_det *s, const int32_t *d, int64_t e0, int cnt, int32_t dmin,
                              struct tld__bpm_find_ctx *c, struct tld__bpm_cands *out)
{
        if(dmin > c->k){
                TLD__RUN(tld__bpm_det_step(s, e0, d[0], c, out));
                if(cnt > 1){
                        s->dl = d[cnt - 2];
                        s->ep = e0 + cnt - 1;
                        s->dp = d[cnt - 1];
                }
                return TLD_OK;
        }
        for(int i = 0; i < cnt; i++){
                TLD__RUN(tld__bpm_det_step(s, e0 + i, d[i], c, out));
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* every later match starts at or after e - (m + k), so the first kept match is final */
static int tld__bpm_settled(const struct tld__bpm_find_ctx *c, int64_t e)
{
        return c->n_hits > 0 && e - ((int64_t)c->b->m + c->k) >= c->hits[0].end;
}

static int tld__bpm_find_sink(void *ctx, const int32_t *d, int64_t e0, int cnt, int32_t dmin)
{
        struct tld__bpm_find_ctx *c = ctx;
        if(!c->first_only || dmin > c->k){
                if(tld__bpm_det_chunk(&c->det, d, e0, cnt, dmin, c, NULL) != TLD_OK){
                        return -1;
                }
                return c->first_only && tld__bpm_settled(c, e0 + cnt - 1) ? 1 : 0;
        }
        for(int i = 0; i < cnt; i++){
                if(tld__bpm_det_step(&c->det, e0 + i, d[i], c, NULL) != TLD_OK){
                        return -1;
                }
                if(tld__bpm_settled(c, e0 + i)){
                        return 1;
                }
        }
        return 0;
}

/* Candidates ending in [lo, hi), one stretch scanned on its own, straight to c. A match
 * ending at e starts at most m + k <= 2m bytes before it, so a scan from lo - 1 - 2m
 * gives the same distances from lo - 1 on as a scan from the start of the text. Returns
 * 0, or 1 when the first match is settled (first_only). */
static int tld__bpm_find_seg(struct tld__bpm_find_ctx *c, int64_t lo, int64_t hi)
{
        const tld_bpm *b = c->b;
        int64_t a = lo - 1 - 2 * (int64_t)b->m;
        const int64_t end = hi <= c->n ? hi : c->n;     /* bytes [a, end): ends a + 1 .. end */
        int st;
        if(a < 0){
                a = 0;
        }
        tld__bpm_det_init(&c->det, lo, hi, b->m);
        if(c->band){
                st = tld__bpm_scan_band(b, b->peq, c->t + a, end - a, c->k, a, c->w->ws_fwd, tld__bpm_find_sink, c);
        }else{
                st = tld__bpm_scan(b, 0, c->t + a, end - a, 0, a, c->w->ws_fwd, tld__bpm_find_sink, c);
        }
        TLD__ASSERT(st >= 0, "Search failed");
        if(st == 0 && hi > c->n && c->det.ep >= 0){     /* the last position has no right neighbour */
                TLD__RUN(tld__bpm_det_step(&c->det, c->det.ep + 1, INT32_MAX, c, NULL));
        }
        return st;
ERROR:
        return -1;
}

struct tld__bpm_seg_ctx {
        struct tld__bpm_find_ctx *c;
        struct tld__bpm_det det;
        struct tld__bpm_cands *out;
};

static int tld__bpm_seg_sink(void *ctx, const int32_t *d, int64_t e0, int cnt, int32_t dmin)
{
        struct tld__bpm_seg_ctx *g = ctx;
        return tld__bpm_det_chunk(&g->det, d, e0, cnt, dmin, g->c, g->out) == TLD_OK ? 0 : -1;
}

/* m <= 64: candidates ending in [R, R + 4Q), four stretches of Q ends at once; each also
 * scans the 2m + 1 bytes before its stretch and the one end after it. The candidates
 * then go to c in text order. Needs R >= 2m + 1 and R + 4Q <= n. */
static int tld__bpm_find_word4(struct tld__bpm_find_ctx *c, int64_t R, int64_t Q, struct tld__bpm_cands *out)
{
        const int64_t warm = 2 * (int64_t)c->b->m + 1;
        struct tld__bpm_seg_ctx g[4];
        tld__bpm_sink sinks[4];
        void *ctxs[4];
        int64_t a[4];
        for(int j = 0; j < 4; j++){
                const int64_t lo = R + j * Q;
                g[j].c = c;
                g[j].out = &out[j];
                out[j].n = 0;
                tld__bpm_det_init(&g[j].det, lo, lo + Q, c->b->m);
                a[j] = lo - warm;
                sinks[j] = tld__bpm_seg_sink;
                ctxs[j] = &g[j];
        }
        TLD__ASSERT(tld__bpm_scan_word4(c->b, c->t, a, Q + warm, sinks, ctxs) == 0, "Search failed");
        for(int j = 0; j < 4; j++){
                for(int64_t i = 0; i < out[j].n; i++){
                        TLD__RUN(tld__bpm_candidate(c, out[j].x[i].e, out[j].x[i].d));
                }
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

static void tld__bpm_find_init(struct tld__bpm_find_ctx *c, const tld_bpm *b, const uint8_t *t, int64_t n,
                               int32_t k, int first_only, struct tld__bpm_work *w)
{
        c->b = b;
        c->t = t;
        c->n = n;
        c->w = w;
        c->hits = NULL;
        c->n_hits = 0;
        c->n_alloc = 0;
        c->k = k;
        c->first_only = first_only;
        c->band = b->nw > 1 && (int64_t)(k + 1) * TLD__BPM_BAND_RATIO <= b->m;
        tld__bpm_det_init(&c->det, 1, n + 1, b->m);
}

/* All matches with distance <= k. Short patterns in long texts: the first 2m ends on
 * their own, then four stretches at a time, then the rest on its own. */
static int tld__bpm_find_all(struct tld__bpm_find_ctx *c)
{
        struct tld__bpm_cands out[4] = { { NULL, 0, 0 }, { NULL, 0, 0 }, { NULL, 0, 0 }, { NULL, 0, 0 } };
        const int64_t n = c->n;
        int64_t R = 2 * (int64_t)c->b->m + 1;
        if(c->b->kernel != TLD__BPM_WORD || n - R < 4 * (int64_t)TLD__BPM_IL_QMIN){
                TLD__ASSERT(tld__bpm_find_seg(c, 1, n + 1) == 0, "Search failed");
                return TLD_OK;
        }
        TLD__ASSERT(tld__bpm_find_seg(c, 1, R) == 0, "Search failed");
        while(n - R >= 4 * (int64_t)TLD__BPM_IL_QMIN){
                int64_t Q = (n - R) / 4;
                if(Q > TLD__BPM_IL_QMAX){
                        Q = TLD__BPM_IL_QMAX;
                }
                TLD__RUN(tld__bpm_find_word4(c, R, Q, out));
                R += 4 * Q;
        }
        TLD__ASSERT(tld__bpm_find_seg(c, R, n + 1) == 0, "Search failed");
        for(int j = 0; j < 4; j++){
                TLD__MFREE(out[j].x);
        }
        return TLD_OK;
ERROR:
        for(int j = 0; j < 4; j++){
                TLD__MFREE(out[j].x);
        }
        return TLD_FAIL;
}

int tld_bpm_find(const tld_bpm *b, const char *text, int64_t len, int k, tld_bpm_hit **hits, int64_t *n_hits)
{
        struct tld__bpm_work w = { 0 };
        struct tld__bpm_find_ctx c;
        c.hits = NULL;
        TLD__ASSERT(b != NULL, "No pattern");
        TLD__ASSERT(text != NULL, "No text");
        TLD__ASSERT(hits != NULL, "No output pointer for the matches");
        TLD__ASSERT(n_hits != NULL, "No output pointer for the number of matches");
        TLD__ASSERT(*hits == NULL, "*hits must be NULL");
        TLD__ASSERT(len >= 0, "Text length must not be negative (got %lld)", (long long)len);
        TLD__ASSERT(k >= 0, "k must not be negative (got %d)", k);
        *n_hits = 0;
        if(k > b->m){
                k = b->m;
        }
        if(len == 0){
                return TLD_OK;
        }
        TLD__RUN(tld__bpm_work_alloc(b, &w));
        tld__bpm_find_init(&c, b, (const uint8_t *)text, len, k, 0, &w);
        TLD__RUN(tld__bpm_find_all(&c));
        tld__bpm_work_free(&w);
        *hits = c.hits;
        *n_hits = c.n_hits;
        return TLD_OK;
ERROR:
        TLD__MFREE(c.hits);
        tld__bpm_work_free(&w);
        return TLD_FAIL;
}

struct tld__bpm_min_ctx {
        int32_t d;
        int64_t e;              /* the first end in [lo, hi) with distance d */
        int64_t lo;
        int64_t hi;
};

static int tld__bpm_min_sink(void *ctx, const int32_t *d, int64_t e0, int cnt, int32_t dmin)
{
        struct tld__bpm_min_ctx *c = ctx;
        if(dmin >= c->d){               /* nothing here is smaller than the minimum so far */
                return 0;
        }
        for(int i = 0; i < cnt; i++){
                const int64_t e = e0 + i;
                if(d[i] < c->d && e >= c->lo && e < c->hi){
                        c->d = d[i];
                        c->e = e;
                        if(c->d == 0){
                                return 1;       /* nothing beats an exact match */
                        }
                }
        }
        return 0;
}

/* The smallest distance and the first end with it: as tld__bpm_find_all, the first 2m
 * ends, then four stretches at a time, then the rest; a stretch's minimum counts only
 * when it is smaller than every one before it. */
static int tld__bpm_min_all(const tld_bpm *b, const uint8_t *t, int64_t n, uint64_t *ws, struct tld__bpm_min_ctx *mc)
{
        const int64_t warm = 2 * (int64_t)b->m + 1;
        int64_t R = warm;
        mc->d = INT32_MAX;
        mc->e = -1;
        mc->lo = 1;
        mc->hi = n + 1;
        if(b->kernel != TLD__BPM_WORD || n - R < 4 * (int64_t)TLD__BPM_IL_QMIN){
                TLD__ASSERT(tld__bpm_scan(b, 0, t, n, 0, 0, ws, tld__bpm_min_sink, mc) >= 0, "Search failed");
                return TLD_OK;
        }
        mc->hi = R;
        TLD__ASSERT(tld__bpm_scan(b, 0, t, R - 1, 0, 0, ws, tld__bpm_min_sink, mc) >= 0, "Search failed");
        while(mc->d > 0 && n - R >= 4 * (int64_t)TLD__BPM_IL_QMIN){
                struct tld__bpm_min_ctx g[4];
                tld__bpm_sink sinks[4];
                void *ctxs[4];
                int64_t a[4];
                int64_t Q = (n - R) / 4;
                if(Q > TLD__BPM_IL_QMAX){
                        Q = TLD__BPM_IL_QMAX;
                }
                for(int j = 0; j < 4; j++){
                        g[j].d = mc->d;         /* only a smaller distance is of use */
                        g[j].e = -1;
                        g[j].lo = R + j * Q;
                        g[j].hi = R + (j + 1) * Q;
                        a[j] = g[j].lo - warm;
                        sinks[j] = tld__bpm_min_sink;
                        ctxs[j] = &g[j];
                }
                TLD__ASSERT(tld__bpm_scan_word4(b, t, a, Q + warm, sinks, ctxs) == 0, "Search failed");
                for(int j = 0; j < 4; j++){
                        if(g[j].e >= 0 && g[j].d < mc->d){
                                mc->d = g[j].d;
                                mc->e = g[j].e;
                        }
                }
                R += 4 * Q;
        }
        if(mc->d > 0 && R <= n){
                struct tld__bpm_min_ctx g;
                int64_t a = R - warm;
                g.d = mc->d;
                g.e = -1;
                g.lo = R;
                g.hi = n + 1;
                TLD__ASSERT(tld__bpm_scan(b, 0, t + a, n - a, 0, a, ws, tld__bpm_min_sink, &g) >= 0, "Search failed");
                if(g.e >= 0 && g.d < mc->d){
                        mc->d = g.d;
                        mc->e = g.e;
                }
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_bpm_best(const tld_bpm *b, const char *text, int64_t len, tld_bpm_hit *hit)
{
        struct tld__bpm_work w = { 0 };
        struct tld__bpm_find_ctx c;
        struct tld__bpm_min_ctx mc;
        const uint8_t *t = (const uint8_t *)text;
        c.hits = NULL;
        TLD__ASSERT(b != NULL, "No pattern");
        TLD__ASSERT(text != NULL, "No text");
        TLD__ASSERT(hit != NULL, "No output pointer");
        TLD__ASSERT(len >= 0, "Text length must not be negative (got %lld)", (long long)len);
        if(len == 0){
                hit->start = 0;
                hit->end = 0;
                hit->dist = b->m;
                return TLD_OK;
        }
        TLD__RUN(tld__bpm_work_alloc(b, &w));
        /* pass 1: the smallest distance and where it first occurs */
        TLD__RUN(tld__bpm_min_all(b, t, len, w.ws_fwd, &mc));
        /* pass 2: the first match with that distance, which ends at mc.e or later (none
         * before mc.e is that small) */
        tld__bpm_find_init(&c, b, t, len, mc.d, 1, &w);
        TLD__ASSERT(tld__bpm_find_seg(&c, mc.e, len + 1) >= 0, "Search failed");
        TLD__ASSERT(c.n_hits > 0, "Internal error: no match with distance %d", (int)mc.d);
        *hit = c.hits[0];
        TLD__MFREE(c.hits);
        tld__bpm_work_free(&w);
        return TLD_OK;
ERROR:
        TLD__MFREE(c.hits);
        tld__bpm_work_free(&w);
        return TLD_FAIL;
}

static int tld__bpm_last_sink(void *ctx, const int32_t *d, int64_t e0, int cnt, int32_t dmin)
{
        (void)e0;
        (void)dmin;
        *(int32_t *)ctx = d[cnt - 1];
        return 0;
}

/* Anchored at the first text byte, row m after the last byte is the distance of the
 * whole text. */
int tld_bpm_distance(const tld_bpm *b, const char *text, int64_t len, int *dist)
{
        uint64_t *ws = NULL;
        int32_t d;
        TLD__ASSERT(b != NULL, "No pattern");
        TLD__ASSERT(text != NULL, "No text");
        TLD__ASSERT(dist != NULL, "No output pointer");
        TLD__ASSERT(len >= 0 && len <= (int64_t)INT32_MAX - b->m,
               "Text length must be 0 to %lld (got %lld)", (long long)INT32_MAX - b->m, (long long)len);
        d = b->m;
        if(len > 0){
                if(b->kernel != TLD__BPM_WORD){         /* the word kernel needs no working memory */
                        TLD__MMALLOC(ws, 4 * (size_t)b->nwp * sizeof(uint64_t));
                }
                TLD__ASSERT(tld__bpm_scan(b, 0, (const uint8_t *)text, len, 1, 0, ws, tld__bpm_last_sink, &d) == 0,
                       "Distance failed");
                TLD__MFREE(ws);
        }
        *dist = (int)d;
        return TLD_OK;
ERROR:
        TLD__MFREE(ws);
        return TLD_FAIL;
}

#undef TLD__BPM_HAVE_AVX2
#undef TLD__BPM_HAVE_NEON
#undef TLD__BPM_TARGET
#undef TLD__BPM_AVX2_MIN
#undef TLD__BPM_NEON_MIN
#undef TLD__BPM_CHUNK
#undef TLD__BPM_IL_QMAX
#undef TLD__BPM_IL_QMIN
#undef TLD__BPM_WORK_SMALL_WORDS
#undef TLD__BPM_WORK_SMALL_M
#undef TLD__BPM_BAND_RATIO
#undef TLD__U4_FN

/* ---- tpool ------------------------------------------------------------------------- */

/* One mutex (lock) guards everything a pool and its groups hold. Queued jobs wait in one
   FIFO queue; a job of a group is also linked in its group's list of queued jobs, so a
   thread that may run only that group's jobs takes one without searching the queue.
   Every sleeping thread (an idle worker, or a thread inside a group's wait) sleeps on the
   condition variable of its own sleeper, which is filed in the lists that say what it
   may be woken for: an add wakes one thread that may run the job, and a group whose last
   job finishes wakes the threads waiting for it. */

#define TLD__POOL_STACK ((size_t) 8 * 1024 * 1024) /* the least stack of a worker */
#define TLD__POOL_NEST_MAX 8    /* jobs of other groups nested in the waits of one thread */
#define TLD__POOL_CHUNKS 4      /* chunks of tld_thread_pool_for per worker */

/* A doubly linked ring through a sentinel. A link in no list points to itself, so it can
   be cut from whichever list holds it, or none, in O(1). */
struct tld__link {
        struct tld__link *prev;
        struct tld__link *next;
};

/* The struct of type TYPE whose member FIELD is the link L. */
#define TLD__POOL_OWNER(L, TYPE, FIELD) ((TYPE *) (void *) ((char *) (L) - offsetof(TYPE, FIELD)))

static void tld__link_init(struct tld__link *l)
{
        l->prev = l;
        l->next = l;
}

static int tld__link_empty(const struct tld__link *head)
{
        return head->next == head;
}

/* Put l at the end of the list head. */
static void tld__link_append(struct tld__link *head, struct tld__link *l)
{
        l->prev = head->prev;
        l->next = head;
        head->prev->next = l;
        head->prev = l;
}

/* Take l out of its list (nothing when it is in none). */
static void tld__link_cut(struct tld__link *l)
{
        l->prev->next = l->next;
        l->next->prev = l->prev;
        l->prev = l;
        l->next = l;
}

/* A queued job: in the pool's queue by q (an unused item is in the pool's store by q),
   and, when it is a job of a group, in the group's list of queued jobs by gl. */
struct tld__work_item {
        struct tld__link q;
        struct tld__link gl;
        tld_thread_job *func_ptr;
        void *data;
        int64_t start;
        int64_t end;
        tld_thread_group *group;        /* NULL for a job of tld_thread_pool_add */
};

/* A sleeping thread. run files it in one list of threads that may be woken to run a job
   (p->idle, p->helpers or g->capped), wait in g->waiters while it waits for group g. The
   thread that wakes it takes it out of both. */
struct tld__sleeper {
        pthread_cond_t cond;
        struct tld__link run;
        struct tld__link wait;
        int woken;
        int for_job;                    /* woken by an add, to run a job */
};

struct tld_thread_group {
        tld_thread_pool *p;
        struct tld__link jobs;          /* its queued jobs, oldest first */
        struct tld__link waiters;       /* threads asleep in a wait for it */
        struct tld__link capped;        /* those at the nesting cap: they run only its jobs */
        int64_t n_pending;              /* jobs added and not finished: queued or running */
        int failed;                     /* a stop dropped or refused one of its jobs */
};

struct tld_thread_pool {
        pthread_mutex_t lock;
        pthread_cond_t working_cond;    /* tld_thread_pool_wait sleeps on it */
        pthread_attr_t attr;
        pthread_t *threads;
        struct tld__link jobs;          /* the queue, oldest first */
        struct tld__link store;         /* unused queue items */
        struct tld__link idle;          /* workers asleep between jobs */
        struct tld__link helpers;       /* workers asleep in a wait, below the nesting cap */
        int n_groups;                   /* groups of the pool not yet freed */
        int n_threads;
        int n_active_threads;           /* workers that have not exited */
        int thread_id_idx;              /* the next worker's thread_id */
        int n_working;                  /* jobs running, nested ones included */
        int stop;
        int n_dropped;                  /* jobs refused or abandoned after a stop */
        double maxtime;
        time_t internal_time;
};

/* A job running on the calling thread: its group (NULL for a plain job), and the job in
   whose wait it runs (NULL when it runs straight from the worker loop). */
struct tld__pool_frame {
        tld_thread_group *group;
        const struct tld__pool_frame *up;
};

/* What the calling thread is to the pools: the pool it is a worker of (NULL on any other
   thread), its thread_id and sleeper, how many jobs of other groups run nested in its
   waits, and the job it runs innermost (NULL for none). */
struct tld__pool_self {
        tld_thread_pool *pool;
        struct tld__sleeper *sleeper;
        const struct tld__pool_frame *job;
        int thread_id;
        int nest;
};

static _Thread_local struct tld__pool_self tld__pool_me;

/* Set by tld_thread_pool_stop_all (possibly from a signal handler); every pool checks it
   when a job is added or has finished and when a wait starts. Never cleared. */
static atomic_int tld__pool_stop_all;

void tld_thread_pool_stop_all(void)
{
        atomic_store(&tld__pool_stop_all, 1);
}

/* Make s a sleeper in no list. */
static void tld__pool_sleeper_init(struct tld__sleeper *s)
{
        pthread_cond_init(&s->cond, NULL);
        tld__link_init(&s->run);
        tld__link_init(&s->wait);
}

/* Wake s (p->lock held): it leaves every list and its sleep ends. */
static void tld__pool_wake(struct tld__sleeper *s, int for_job)
{
        tld__link_cut(&s->run);
        tld__link_cut(&s->wait);
        s->woken = 1;
        s->for_job = for_job;
        pthread_cond_signal(&s->cond);
}

/* A job of group g (NULL for a plain job) is queued (p->lock held): wake one sleeping
   thread that may run it. A waiter of g at the nesting cap comes first (only that job
   lets it go on), then an idle worker, then a waiter below the cap. */
static void tld__pool_notify(tld_thread_pool *p, tld_thread_group *g)
{
        struct tld__link *l = NULL;
        if(g != NULL && !tld__link_empty(&g->capped)){
                l = g->capped.next;
        }else if(!tld__link_empty(&p->idle)){
                l = p->idle.prev;
        }else if(!tld__link_empty(&p->helpers)){
                l = p->helpers.prev;
        }
        if(l != NULL){
                tld__pool_wake(TLD__POOL_OWNER(l, struct tld__sleeper, run), 1);
        }
}

/* Wake every thread waiting for g (p->lock held). */
static void tld__pool_wake_waiters(tld_thread_group *g)
{
        while(!tld__link_empty(&g->waiters)){
                tld__pool_wake(TLD__POOL_OWNER(g->waiters.next, struct tld__sleeper, wait), 0);
        }
}

/* Sleep on s until another thread wakes it (p->lock held). s is filed in the list run
   (NULL: in none) and, while it waits for group g, in g's waiters. Returns 1 when it was
   woken to run a job. */
static int tld__pool_sleep(tld_thread_pool *p, struct tld__sleeper *s, struct tld__link *run,
                           tld_thread_group *g)
{
        s->woken = 0;
        s->for_job = 0;
        if(run != NULL){
                tld__link_append(run, &s->run);
        }
        if(g != NULL){
                tld__link_append(&g->waiters, &s->wait);
        }
        while(!s->woken){
                pthread_cond_wait(&s->cond, &p->lock);
        }
        return s->for_job;
}

/* Take w out of the queue and out of its group's list; the item goes back to the store. */
static void tld__pool_unqueue(tld_thread_pool *p, struct tld__work_item *w)
{
        tld__link_cut(&w->q);
        tld__link_cut(&w->gl);
        tld__link_append(&p->store, &w->q);
}

/* One job of g fewer (p->lock held); when none is left, its waiters wake. */
static void tld__pool_group_less(tld_thread_group *g)
{
        g->n_pending--;
        if(g->n_pending == 0){
                tld__pool_wake_waiters(g);
        }
}

/* Stop p (p->lock held): drop every queued job (each counts for tld_thread_pool_wait and
   for its group) and wake the idle workers, so that they exit. A thread waiting for a
   group wakes when the group's last job is dropped here or, when jobs of the group still
   run, once they have finished. */
static void tld__pool_set_stop_locked(tld_thread_pool *p)
{
        p->stop = 1;
        while(!tld__link_empty(&p->jobs)){
                struct tld__work_item *w = TLD__POOL_OWNER(p->jobs.next, struct tld__work_item, q);
                tld_thread_group *g = w->group;
                tld__pool_unqueue(p, w);
                p->n_dropped++;
                if(g != NULL){
                        g->failed = 1;
                        tld__pool_group_less(g);
                }
        }
        while(!tld__link_empty(&p->idle)){
                tld__pool_wake(TLD__POOL_OWNER(p->idle.next, struct tld__sleeper, run), 0);
        }
        pthread_cond_broadcast(&p->working_cond);
}

/* Stop p when tld_thread_pool_stop_all was called (p->lock held). */
static void tld__pool_check_stop(tld_thread_pool *p)
{
        if(!p->stop && atomic_load(&tld__pool_stop_all)){
                tld__pool_set_stop_locked(p);
        }
}

/* Run the queued job w on the calling worker, as its thread_id (p->lock held, and
   released while the job runs). Afterwards the time limit is checked. */
static void tld__pool_run(tld_thread_pool *p, struct tld__work_item *w)
{
        tld_thread_job *func_ptr = w->func_ptr;
        void *data = w->data;
        int64_t start = w->start;
        int64_t end = w->end;
        tld_thread_group *g = w->group;
        struct tld__pool_frame frame;

        frame.group = g;
        frame.up = tld__pool_me.job;
        tld__pool_unqueue(p, w);
        p->n_working++;
        pthread_mutex_unlock(&p->lock);
        tld__pool_me.job = &frame;
        func_ptr(p, data, start, end, tld__pool_me.thread_id);
        tld__pool_me.job = frame.up;
        pthread_mutex_lock(&p->lock);
        p->n_working--;
        if(g != NULL){
                tld__pool_group_less(g);
        }
        if(p->maxtime && !p->stop && difftime(time(NULL), p->internal_time) / 60.0 > p->maxtime){
                tld__pool_set_stop_locked(p);
        }
        tld__pool_check_stop(p);
        if(p->n_working == 0 && tld__link_empty(&p->jobs)){
                pthread_cond_broadcast(&p->working_cond);
        }
}

static void *tld__pool_worker(void *data)
{
        tld_thread_pool *p = (tld_thread_pool *) data;
        struct tld__sleeper me;

        tld__pool_sleeper_init(&me);
        pthread_mutex_lock(&p->lock);
        tld__pool_me.pool = p;
        tld__pool_me.sleeper = &me;
        tld__pool_me.thread_id = p->thread_id_idx++;
        while(1){
                tld__pool_check_stop(p);
                /* a stop drops the queue; tld_thread_pool_free runs the queue first */
                if(p->stop){
                        break;
                }
                if(!tld__link_empty(&p->jobs)){
                        tld__pool_run(p, TLD__POOL_OWNER(p->jobs.next, struct tld__work_item, q));
                }else{
                        (void) tld__pool_sleep(p, &me, &p->idle, NULL);
                }
        }
        p->n_active_threads--;
        pthread_cond_broadcast(&p->working_cond);
        pthread_mutex_unlock(&p->lock);
        pthread_cond_destroy(&me.cond);
        return NULL;
}

/* Free the items of the list head (the queue or the store). */
static void tld__pool_free_items(struct tld__link *head)
{
        while(!tld__link_empty(head)){
                struct tld__work_item *w = TLD__POOL_OWNER(head->next, struct tld__work_item, q);
                tld__link_cut(&w->q);
                TLD__MFREE(w);
        }
}

/* Stop the workers, join the first n_started threads and free the pool. Does not run
   the queue. */
static void tld__pool_shutdown(tld_thread_pool *p, int n_started)
{
        pthread_mutex_lock(&p->lock);
        tld__pool_set_stop_locked(p);
        pthread_mutex_unlock(&p->lock);

        for(int t = 0; t < n_started; t++){
                int rc = pthread_join(p->threads[t], NULL);
                if(rc){
                        tld_warn("pthread_join() failed with return code %d", rc);
                }
        }

        TLD__MFREE(p->threads);
        tld__pool_free_items(&p->jobs);
        tld__pool_free_items(&p->store);
        pthread_attr_destroy(&p->attr);
        pthread_mutex_destroy(&p->lock);
        pthread_cond_destroy(&p->working_cond);
        TLD__MFREE(p);
}

int tld_thread_pool_alloc(tld_thread_pool **pool, double max_time, int n_threads)
{
        tld_thread_pool *p = NULL;
        size_t stack = 0;
        int n_started = 0;
        TLD__ASSERT(pool != NULL, "No pool pointer");
        /* zero-filled; the lock, the condition variable and attr come first, so that
           tld__pool_shutdown can undo a pool made only in part */
        TLD__MMALLOC(p, sizeof(tld_thread_pool));
        pthread_mutex_init(&p->lock, NULL);
        pthread_cond_init(&p->working_cond, NULL);
        pthread_attr_init(&p->attr);
        tld__link_init(&p->jobs);
        tld__link_init(&p->store);
        tld__link_init(&p->idle);
        tld__link_init(&p->helpers);
        if(n_threads < 2){
                n_threads = 2;
        }
        p->n_threads = n_threads;
        p->n_active_threads = n_threads;
        p->maxtime = max_time;
        time(&p->internal_time);
        TLD__MMALLOC(p->threads, sizeof(pthread_t) * (size_t) p->n_threads);

        pthread_attr_setdetachstate(&p->attr, PTHREAD_CREATE_JOINABLE);
        /* 8 MB stacks, or the system default when that is larger (macOS gives threads
           512 KB, musl 128 KB) */
        pthread_attr_getstacksize(&p->attr, &stack);
        if(stack < TLD__POOL_STACK){
                int rc = pthread_attr_setstacksize(&p->attr, TLD__POOL_STACK);
                if(rc){
                        TLD__ERROR_MSG("pthread_attr_setstacksize() failed with return code %d", rc);
                }
        }
        for(int t = 0; t < p->n_threads; t++){
                int rc = pthread_create(&p->threads[t], &p->attr, tld__pool_worker, (void *) p);
                if(rc){
                        TLD__ERROR_MSG("pthread_create() failed with return code %d", rc);
                }
                n_started++;
        }
        *pool = p;
        return TLD_OK;
ERROR:
        if(p){
                tld__pool_shutdown(p, n_started);
        }
        return TLD_FAIL;
}

/* Queue a job of group g (NULL for a plain job) and wake one thread for it (p->lock
   held). After a stop the job is refused: TLD_FAIL without a message. */
static int tld__pool_push_locked(tld_thread_pool *p, tld_thread_group *g, tld_thread_job *func_ptr, void *data,
                                 int64_t start, int64_t end)
{
        struct tld__work_item *w = NULL;
        tld__pool_check_stop(p);
        if(p->stop){
                /* refused: the job will not run, so data is still the caller's */
                p->n_dropped++;
                if(g != NULL){
                        g->failed = 1;
                }
                return TLD_FAIL;
        }
        /* an unused item, or a new one: items are reused, so the store ends up with as many
           as the queue was ever long */
        if(tld__link_empty(&p->store)){
                TLD__MMALLOC(w, sizeof(struct tld__work_item));
                tld__link_init(&w->gl);
        }else{
                w = TLD__POOL_OWNER(p->store.next, struct tld__work_item, q);
                tld__link_cut(&w->q);
        }
        w->func_ptr = func_ptr;
        w->data = data;
        w->start = start;
        w->end = end;
        w->group = g;
        tld__link_append(&p->jobs, &w->q);
        if(g != NULL){
                tld__link_append(&g->jobs, &w->gl);
                g->n_pending++;
        }
        tld__pool_notify(p, g);
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

static int tld__pool_push(tld_thread_pool *p, tld_thread_group *g, tld_thread_job *func_ptr, void *data,
                          int64_t start, int64_t end)
{
        int rc;
        pthread_mutex_lock(&p->lock);
        rc = tld__pool_push_locked(p, g, func_ptr, data, start, end);
        pthread_mutex_unlock(&p->lock);
        return rc;
}

int tld_thread_pool_add(tld_thread_pool *p, tld_thread_job *func_ptr, void *data, int64_t start, int64_t end)
{
        TLD__ASSERT(p != NULL, "No thread pool");
        TLD__ASSERT(func_ptr != NULL, "No job function");
        return tld__pool_push(p, NULL, func_ptr, data, start, end);
ERROR:
        return TLD_FAIL;
}

int tld_thread_pool_wait(tld_thread_pool *p)
{
        int dropped = 0;
        if(p == NULL){
                return TLD_OK;
        }
        if(tld__pool_me.pool == p){
                TLD__ERROR_MSG("tld_thread_pool_wait called from a job of the same pool, which would wait for itself");
        }
        pthread_mutex_lock(&p->lock);
        tld__pool_check_stop(p);
        while(1){
                if(p->stop){
                        /* queued jobs were dropped; wait for every worker to exit */
                        if(p->n_active_threads == 0){
                                break;
                        }
                }else if(p->n_working == 0 && tld__link_empty(&p->jobs)){
                        break;
                }
                pthread_cond_wait(&p->working_cond, &p->lock);
        }
        dropped = p->n_dropped;
        pthread_mutex_unlock(&p->lock);
        return dropped ? TLD_FAIL : TLD_OK;
ERROR:
        return TLD_FAIL;
}

void tld_thread_pool_free(tld_thread_pool *p)
{
        int n_groups = 0;
        if(p == NULL){
                return;
        }
        if(tld__pool_me.pool == p){
                tld_error("tld_thread_pool_free called from a job of the same pool: the pool is not freed");
                return;
        }
        pthread_mutex_lock(&p->lock);
        n_groups = p->n_groups;
        pthread_mutex_unlock(&p->lock);
        if(n_groups){
                tld_error("tld_thread_pool_free: %d group%s of the pool still allocated, now lost: %s can no longer be used or freed; free every group before its pool",
                          n_groups, n_groups == 1 ? "" : "s", n_groups == 1 ? "it" : "they");
        }
        /* run everything already queued before stopping */
        (void) tld_thread_pool_wait(p);
        tld__pool_shutdown(p, p->n_threads);
}

/* Make g an empty group of p (p->lock held). */
static void tld__pool_group_init(tld_thread_group *g, tld_thread_pool *p)
{
        g->p = p;
        tld__link_init(&g->jobs);
        tld__link_init(&g->waiters);
        tld__link_init(&g->capped);
        g->n_pending = 0;
        g->failed = 0;
        p->n_groups++;
}

/* g is no longer a group of its pool (p->lock held). */
static void tld__pool_group_end(tld_thread_group *g)
{
        g->p->n_groups--;
}

/* 1 when a job of g runs on the calling thread, innermost or below a wait: a wait for g
   would then wait for that job, which cannot finish before the wait returns. */
static int tld__pool_in_job_of(const tld_thread_group *g)
{
        for(const struct tld__pool_frame *f = tld__pool_me.job; f != NULL; f = f->up){
                if(f->group == g){
                        return 1;
                }
        }
        return 0;
}

/* Wait until g has no job queued or running (p->lock held). A worker of g's pool runs
   queued jobs meanwhile: g's own first, then, below the nesting cap, the oldest of the
   queue. Any other thread sleeps until g is done. TLD_FAIL when a stop dropped or
   refused a job of g. */
static int tld__pool_group_wait_locked(tld_thread_group *g)
{
        tld_thread_pool *p = g->p;
        const int worker = tld__pool_me.pool == p;
        const int capped = worker && tld__pool_me.nest >= TLD__POOL_NEST_MAX;
        struct tld__sleeper own;
        struct tld__sleeper *s = worker ? tld__pool_me.sleeper : &own;
        struct tld__link *run = NULL;   /* the list it sleeps in, besides g's waiters */
        int for_job = 0;                /* woken to run a job, and none run since */

        if(worker){
                run = capped ? &g->capped : &p->helpers;
        }else{
                tld__pool_sleeper_init(&own);
        }
        tld__pool_check_stop(p);
        while(1){
                struct tld__work_item *w = NULL;
                if(worker && g->n_pending > 0){
                        if(!tld__link_empty(&g->jobs)){
                                w = TLD__POOL_OWNER(g->jobs.next, struct tld__work_item, gl);
                        }else if(!capped && !tld__link_empty(&p->jobs)){
                                w = TLD__POOL_OWNER(p->jobs.next, struct tld__work_item, q);
                        }
                }
                if(w != NULL){
                        const int other = w->group != g;
                        for_job = 0;
                        tld__pool_me.nest += other;
                        tld__pool_run(p, w);
                        tld__pool_me.nest -= other;
                        continue;
                }
                /* woken to run a job but running none (another thread took it, or this one
                   may not run what is queued): pass the wake-up on, whether this thread
                   sleeps again or leaves */
                if(for_job && !tld__link_empty(&p->jobs)){
                        tld__pool_notify(p, TLD__POOL_OWNER(p->jobs.next, struct tld__work_item, q)->group);
                }
                if(g->n_pending == 0){
                        break;
                }
                for_job = tld__pool_sleep(p, s, run, g);
        }
        if(!worker){
                pthread_cond_destroy(&own.cond);
        }
        return g->failed ? TLD_FAIL : TLD_OK;
}

int tld_thread_group_alloc(tld_thread_group **group, tld_thread_pool *p)
{
        tld_thread_group *g = NULL;
        TLD__ASSERT(group != NULL, "No group pointer");
        TLD__ASSERT(p != NULL, "No thread pool");
        TLD__MMALLOC(g, sizeof(tld_thread_group));
        pthread_mutex_lock(&p->lock);
        tld__pool_group_init(g, p);
        pthread_mutex_unlock(&p->lock);
        *group = g;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_thread_group_add(tld_thread_group *g, tld_thread_job *func_ptr, void *data, int64_t start, int64_t end)
{
        TLD__ASSERT(g != NULL, "No thread group");
        TLD__ASSERT(func_ptr != NULL, "No job function");
        return tld__pool_push(g->p, g, func_ptr, data, start, end);
ERROR:
        return TLD_FAIL;
}

int tld_thread_group_wait(tld_thread_group *g)
{
        int rc = TLD_FAIL;
        TLD__ASSERT(g != NULL, "No thread group");
        if(tld__pool_in_job_of(g)){
                TLD__ERROR_MSG("tld_thread_group_wait called inside a job of the group, which would wait for itself");
        }
        pthread_mutex_lock(&g->p->lock);
        rc = tld__pool_group_wait_locked(g);
        pthread_mutex_unlock(&g->p->lock);
        return rc;
ERROR:
        return TLD_FAIL;
}

void tld_thread_group_free(tld_thread_group *g)
{
        tld_thread_pool *p = NULL;
        if(g == NULL){
                return;
        }
        if(tld__pool_in_job_of(g)){
                tld_error("tld_thread_group_free called inside a job of the group, which would wait for itself: the group is not freed");
                return;
        }
        p = g->p;
        pthread_mutex_lock(&p->lock);
        (void) tld__pool_group_wait_locked(g);
        tld__pool_group_end(g);
        pthread_mutex_unlock(&p->lock);
        TLD__MFREE(g);
}

/* start + off, for a sum inside the range of int64_t: added in uint64_t, which cannot
   overflow, and turned back into int64_t without an out-of-range conversion. */
static int64_t tld__pool_offset(int64_t start, uint64_t off)
{
        uint64_t u = (uint64_t) start + off;
        if(u <= (uint64_t) INT64_MAX){
                return (int64_t) u;
        }
        return -(int64_t) (UINT64_MAX - u) - 1;
}

int tld_thread_pool_for(tld_thread_pool *p, int64_t start, int64_t end, tld_thread_job *func_ptr, void *data)
{
        tld_thread_group g;
        uint64_t len = 0;
        uint64_t n = 0;
        uint64_t off = 0;
        int rc = TLD_OK;
        TLD__ASSERT(p != NULL, "No thread pool");
        TLD__ASSERT(func_ptr != NULL, "No job function");
        if(start >= end){
                return TLD_OK;
        }
        /* n chunks: the first len % n hold one index more than the others */
        len = (uint64_t) end - (uint64_t) start;
        n = (uint64_t) p->n_threads * TLD__POOL_CHUNKS;
        if(n > len){
                n = len;
        }
        /* one lock for all of it: the chunks are queued together, then waited for */
        pthread_mutex_lock(&p->lock);
        tld__pool_group_init(&g, p);
        for(uint64_t i = 0; i < n && rc == TLD_OK; i++){
                uint64_t size = len / n + (i < len % n ? 1 : 0);
                rc = tld__pool_push_locked(p, &g, func_ptr, data, tld__pool_offset(start, off),
                                           tld__pool_offset(start, off + size));
                off += size;
        }
        if(tld__pool_group_wait_locked(&g) != TLD_OK){
                rc = TLD_FAIL;
        }
        tld__pool_group_end(&g);
        pthread_mutex_unlock(&p->lock);
        return rc;
ERROR:
        return TLD_FAIL;
}

#undef TLD__POOL_STACK
#undef TLD__POOL_NEST_MAX
#undef TLD__POOL_CHUNKS
#undef TLD__POOL_OWNER
#endif /* TLD__IMPLEMENTED */
#endif /* TLD_IMPLEMENTATION */

/*
MIT License

Copyright (c) 2022-2026 Timo Lassmann

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/
