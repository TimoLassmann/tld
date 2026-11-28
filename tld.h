/* tld.h - single-header C toolbox: terminal messages, typed arrays and matrices,
 * strings, a hash map, JSON, random numbers, statistics, sorting, a k-d tree,
 * approximate string search, a thread pool, text templates and file helpers.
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
 *     numerics  rng       random numbers and sampling from a distribution
 *               sort      sort arrays of any numeric type
 *               shuffle   shuffle arrays of any numeric type
 *               stats     mean, variance, correlation, entropy, density, AUC
 *               logsum    probabilities stored as logarithms
 *     search    kdtree    nearest neighbours among points
 *               bpm       approximate string search
 *     threads   tpool     a thread pool
 *
 * USAGE
 *   In exactly one .c file of your program, before any other #include:
 *
 *       #define TLD_IMPLEMENTATION
 *       #include "tld.h"
 *
 *   and plain #include "tld.h" everywhere else. C11 plus POSIX (pthreads, stat,
 *   realpath); macOS and Linux. Build: cc -std=c11 prog.c -lm -lpthread.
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
 *   itself: tld_log("%s", line), not tld_log(line).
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
 * THREADS
 *   Objects have no locks: use each one from one thread at a time. The tld_thread_pool_*
 *   calls and tld_logsum_init are thread-safe; tld_progress and the TLD_START_TIMER
 *   timer keep global state.
 *
 * ENVIRONMENT
 *   TLD_VERBOSE  0 errors only, 1 normal (default), 2 also tld_debug lines
 *   NO_COLOR     set and non-empty: no colour on stderr (likewise TERM=dumb)
 *
 * LIMITATIONS
 *   JSON integers that fit in 32 bits are stored exactly; larger ones are stored as
 *   double, exact only up to 2^53 (9007199254740992), so bigger values lose precision.
 *   JSON parsing is strict (RFC 8259): True, NaN, leading zeros and trailing commas are
 *   rejected. JSON keys containing '.' or '[' cannot be addressed by path.
 *   tld_progress keeps one bar at a time and is not for concurrent use from threads.
 *   POSIX only (macOS, Linux, other Unix); not Windows except through WSL.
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
 * time limit and a program-wide stop (tld_thread_pool_stop_all). */

/* Opaque pool; create with tld_thread_pool_alloc, free with tld_thread_pool_free. */
typedef struct tld_thread_pool tld_thread_pool;

/* Stop every pool, running and future, for the rest of the program: workers stop
 * between jobs and drop queued jobs, and tld_thread_pool_add refuses new ones. The
 * library installs no signal handlers; this only sets an atomic flag, so a program may
 * call it from its own handler (e.g. on SIGINT). */
TLD_API void tld_thread_pool_stop_all(void);

/* Start a pool of n_threads workers (at least 2) in *pool. max_time is a limit in
 * minutes since creation, checked after each job: once passed, the pool stops and
 * queued jobs are dropped. 0 means no limit. */
TLD_API int  tld_thread_pool_alloc(tld_thread_pool **pool, double max_time, int n_threads);

/* Queue a job: a worker calls func_ptr(p, data, start, end, thread_id), thread_id in
 * [0, n_threads). start and end are passed through (e.g. a slice of an index range).
 * Thread-safe; may be called from inside a job. Once the pool has stopped (time limit
 * or tld_thread_pool_stop_all) the job is refused: TLD_FAIL without a message, and data is still
 * the caller's to free. */
TLD_API int tld_thread_pool_add(tld_thread_pool *p, void (*func_ptr)(tld_thread_pool*,void *,int64_t, int64_t,int), void *data, int64_t start, int64_t end);

/* Block until the queue is empty and no job is running (after a stop: until every
 * worker has exited). TLD_OK when every job added to the pool has run; TLD_FAIL, without a
 * message, when a stop refused or abandoned jobs (they did not run, so whatever they
 * would have done or freed did not happen). A running pool can take more jobs
 * afterwards. NULL is ignored (TLD_OK). */
TLD_API int tld_thread_pool_wait(tld_thread_pool *p);

/* Run every job still queued, then stop and join the workers and free the pool. NULL
 * is ignored. */
TLD_API void tld_thread_pool_free(tld_thread_pool *p);


#endif /* TLD_H */

/* ==================================================================================== */
/*                                    IMPLEMENTATION                                    */
/* ==================================================================================== */

#ifdef TLD_IMPLEMENTATION
#ifndef TLD__IMPLEMENTED
#define TLD__IMPLEMENTED

/* The headers only the implementation needs. */
#include <errno.h>
#include <limits.h>
#include <sys/stat.h>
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

int tld__jp_number(tld__json_parser *p, tld_json_val *v)
{
        char tmp[64];
        char* num = tmp;
        char* heap = NULL;
        int start = p->pos;
        int is_int = 1;
        int len;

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
                        v->value.d_num = strtod(num, NULL);
                }else{
                        tld__json_val_set_int64(v, x);
                }
        }else{
                v->type = TLD_JSON_DBL;
                v->value.d_num = strtod(num, NULL);
        }
        if(heap){
                TLD__MFREE(heap);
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
                val->value.d_num = strtod(buf, NULL);
                break;
        case TLD_JSON_INT:{
                long long x;
                errno = 0;
                x = strtoll(buf, NULL, 10);
                if(errno == ERANGE){
                        val->type = TLD_JSON_DBL;
                        val->value.d_num = strtod(buf, NULL);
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
                        /* shortest of %.15g .. %.17g that reads back exactly */
                        for(int prec = 15; prec <= 17; prec++){
                                snprintf(buf, sizeof(buf), "%.*g", prec, d);
                                if(strtod(buf, NULL) == d){
                                        break;
                                }
                        }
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
 * the reversed text before that end. */
struct tld__bpm_work {
        uint64_t *ws_fwd;
        uint64_t *ws_rev;
        uint8_t *rbuf;          /* 2 * m bytes: a match is at most m + d <= 2m long */
};

static int tld__bpm_work_alloc(const tld_bpm *b, struct tld__bpm_work *w)
{
        const size_t words = 4 * (size_t)b->nwp;
        w->ws_fwd = NULL;
        w->ws_rev = NULL;
        w->rbuf = NULL;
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
        struct tld__bpm_work w = { NULL, NULL, NULL };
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
        struct tld__bpm_work w = { NULL, NULL, NULL };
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
#undef TLD__BPM_BAND_RATIO
#undef TLD__U4_FN

/* ---- tpool ------------------------------------------------------------------------- */

/* Weird but works... */


#define TLD__WORK_EMPTY 0
#define TLD__WORK_TODO 1
#define TLD__WORK_DONE 2
typedef struct tld_thread_pool tld_thread_pool;

struct tld__work_item {
        struct tld__work_item* next;
        void (*func_ptr)(tld_thread_pool*, void*,int64_t, int64_t, int);
        void* data;
        int64_t start;
        int64_t end;
        int status;
};

struct tld__work_queue {
        struct tld__work_item** l;

        struct tld__work_item* store;
        struct tld__work_item* head;
        struct tld__work_item* tail;

        int n_alloc;
        int n;
};

static int tld__work_queue_haswork(struct tld__work_queue *q);
static int tld__work_queue_push(struct tld__work_queue *q, void (*func_ptr)(tld_thread_pool*, void *,int64_t, int64_t,int), void *data, int64_t start, int64_t end);

static int tld__work_queue_pop(struct tld__work_queue *q, void (**func_ptr)(tld_thread_pool*, void *,int64_t, int64_t,int), void **data,int64_t* start, int64_t* end);

static int tld__work_queue_alloc(struct tld__work_queue **queue, int size);
static void tld__work_queue_free(struct tld__work_queue *q);

/* tpool: workers and queue */

static int  tld__work_item_alloc(struct tld__work_item **work);
static void tld__work_item_free(struct tld__work_item *w);
static int tld__work_queue_add_storage(struct tld__work_queue *q, int size);

int tld__work_queue_haswork(struct tld__work_queue *q)
{
        if(q->head != NULL){
                return 1;
        }
        return 0;
}

int tld__work_queue_push(struct tld__work_queue *q, void (*func_ptr)(tld_thread_pool*, void *,int64_t, int64_t,int), void *data, int64_t start, int64_t end)
{
        struct tld__work_item* new = NULL;

        if(q->store == NULL){
                TLD__RUN(tld__work_queue_add_storage(q, 1024));
        }

        new = q->store;

        q->store = q->store->next;

        new->next = NULL;

        new->func_ptr = func_ptr;
        new->data = data;
        new->status = TLD__WORK_TODO;
        new->start = start;
        new->end = end;

        if(q->head == NULL){
                q->tail = new;
                q->head = new;
        }else{
                q->tail->next = new;
                q->tail = q->tail->next;
        }

        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld__work_queue_pop(struct tld__work_queue *q, void (**func_ptr)(tld_thread_pool*,void *, int64_t, int64_t , int), void **data,int64_t* start, int64_t* end)
{

        struct tld__work_item* tmp = NULL;

        if(q->head == NULL){
                tld_warn("Queue is empty");
                return TLD_OK;
        }

        tmp = q->head;

        *func_ptr = tmp->func_ptr;
        *data = tmp->data;
        *start = tmp->start;
        *end = tmp->end;
        q->head = tmp->next;

        tmp->next = q->store;
        q->store = tmp;

        return TLD_OK;
}

int tld__work_queue_add_storage(struct tld__work_queue *q, int size)
{
        struct tld__work_item* n = NULL;
        if(q->store == NULL){
                TLD__RUN(tld__work_item_alloc(&n));
                q->store = n;
        }
        for(int i = 0; i < size;i++){
                TLD__RUN(tld__work_item_alloc(&n));
                n->next = q->store;
                q->store = n;
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld__work_queue_alloc(struct tld__work_queue **queue, int size)
{
        struct tld__work_queue* q = NULL;

        TLD__MMALLOC(q, sizeof(struct tld__work_queue));

        q->n_alloc = size;
        q->n = -1;
        q->l = NULL;

        q->store = NULL;
        q->head = NULL;
        q->tail = NULL;

        TLD__RUN(tld__work_queue_add_storage(q, q->n_alloc));

        *queue = q;
        return TLD_OK;
ERROR:
        tld__work_queue_free(q);
        return TLD_FAIL;
}

void tld__work_queue_free(struct tld__work_queue *q)
{
        if(q){
                struct tld__work_item* n = NULL;
                struct tld__work_item* tmp = NULL;
                n = q->head;
                while(n){
                        tmp = n;
                        n = n->next;
                        tld__work_item_free(tmp);
                }

                n = q->store;
                while(n){
                        tmp = n;
                        n = n->next;
                        tld__work_item_free(tmp);
                }

                TLD__MFREE(q);
        }
}

int tld__work_item_alloc(struct tld__work_item **work)
{
        struct tld__work_item* w = NULL;
        TLD__MMALLOC(w, sizeof(struct tld__work_item));
        w->next = NULL;
        w->func_ptr = NULL;
        w->start = 0;
        w->end = 0;
        w->status = TLD__WORK_EMPTY;
        *work = w;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

void tld__work_item_free(struct tld__work_item *w)
{
        if(w){
                TLD__MFREE(w);
        }
}


struct tld_thread_pool {
        struct tld__work_queue* work;
        int n_threads;
        int n_active_threads;
        int n_jobs_processed;
        /* Pausing */
        pthread_mutex_t lock;

        pthread_cond_t work_cond;
        pthread_cond_t working_cond;
        pthread_attr_t attr;

        pthread_t* threads;
        int64_t* thread_id_map;
        int thread_id_idx;
        int n_working;
        int stop;
        double maxtime;
        time_t internal_time;
        time_t stop_watch;
        int n_dropped;          /* jobs refused or abandoned after a stop */
};

/* Set by tld_thread_pool_stop_all (possibly from a signal handler); workers and
   tld_thread_pool_add check it. Never cleared. */
static atomic_int tld__pool_stop_all;

void tld_thread_pool_stop_all(void)
{
        atomic_store(&tld__pool_stop_all, 1);
}

static void *tld__pool_worker(void *data);
static int tld__pool_get_tid(tld_thread_pool *p);
static void tld__pool_set_stop_locked(tld_thread_pool *p);
static void tld__pool_shutdown(tld_thread_pool *p, int n_started);

static int tld__pool_test_runtime(time_t internal_time,time_t* stop_watch,double maxtime,int* run);

/* Must be called with p->lock held. Marks the pool as stopped and wakes
   every thread: idle workers (work_cond) so they can exit and waiters
   (working_cond) so they can re-check their condition. */
static void tld__pool_set_stop_locked(tld_thread_pool *p)
{
        p->stop = 1;
        pthread_cond_broadcast(&p->work_cond);
        pthread_cond_broadcast(&p->working_cond);
}

void *tld__pool_worker(void *data)
{
        tld_thread_pool*  p = (tld_thread_pool*) data;
        void (*func_ptr)(tld_thread_pool*, void *,int64_t, int64_t, int ) = NULL;
        void* fun_data = NULL;
        const int thread_id = tld__pool_get_tid(p);
        int64_t start;
        int64_t end;

        pthread_mutex_lock(&p->lock);
        while(1){
                while(!tld__work_queue_haswork(p->work) && !p->stop){
                        pthread_cond_wait(&p->work_cond, &p->lock);
                }
                if(atomic_load(&tld__pool_stop_all) && !p->stop){
                        tld__pool_set_stop_locked(p);
                }
                /* stop means abandon queued work (time limit or global
                   stop flag); tld_thread_pool_free drains the queue
                   before it sets stop. */
                if(p->stop){
                        break;
                }

                start = 0 ;
                end = 0;
                tld__work_queue_pop(p->work,  &func_ptr, &fun_data, &start, &end);
                p->n_working++;
                pthread_mutex_unlock(&p->lock);

                func_ptr(p,fun_data,start, end, thread_id);

                pthread_mutex_lock(&p->lock);
                p->n_jobs_processed++;
                p->n_working--;
                if(p->maxtime && !p->stop){
                        int timeout = 0;
                        tld__pool_test_runtime(p->internal_time, &p->stop_watch, p->maxtime, &timeout);
                        if(timeout){
                                tld__pool_set_stop_locked(p);
                        }
                }
                if(p->n_working == 0 && !tld__work_queue_haswork(p->work)){
                        pthread_cond_broadcast(&p->working_cond);
                }
        }
        p->n_active_threads--;
        pthread_cond_broadcast(&p->working_cond);
        pthread_mutex_unlock(&p->lock);
        return NULL;
}

/* Stops the workers and joins the first n_started threads, then frees the
   pool. Does not drain the queue. */
static void tld__pool_shutdown(tld_thread_pool *p, int n_started)
{
        pthread_mutex_lock(&p->lock);
        tld__pool_set_stop_locked(p);
        pthread_mutex_unlock(&p->lock);

        for(int t = 0; t < n_started; t++) {
                int rc = pthread_join(p->threads[t], NULL);
                if(rc){
                        tld_warn("pthread_join() failed with return code %d", rc);
                }
        }

        TLD__MFREE(p->threads);
        tld_gfree(p->thread_id_map);
        tld__work_queue_free(p->work);
        pthread_attr_destroy(&p->attr);
        pthread_mutex_destroy(&p->lock);
        pthread_cond_destroy(&p->work_cond);
        pthread_cond_destroy(&p->working_cond);
        TLD__MFREE(p);
}

int tld__pool_test_runtime(time_t internal_time,time_t* stop_watch,double maxtime,int* run)
{
        double diff_t = 0.0;
        time_t cur_time;

        time(&cur_time);
        diff_t = difftime(cur_time , *stop_watch) / 60.0;

        if(diff_t > 1.0){
                time(stop_watch);
        }

        diff_t = difftime(cur_time , internal_time) / 60.0;
        if(diff_t > maxtime){
                *run = 1;
        }
        return TLD_OK;
}

int tld__pool_get_tid(tld_thread_pool *p)
{
        int i;
        int64_t tid = (int64_t) pthread_self();
        int ID = -1;
        pthread_mutex_lock(&p->lock);
        for(i = 0; i < p->thread_id_idx;i++){
                if(p->thread_id_map[i] == tid){
                        ID = i;
                        break;
                }
        }
        if(ID == -1){
                ID = p->thread_id_idx;
                p->thread_id_map[p->thread_id_idx] = tid;
                p->thread_id_idx++;
        }
        pthread_mutex_unlock(&p->lock);

        return ID;
}

int tld_thread_pool_alloc(tld_thread_pool **pool, double max_time, int n_threads)
{
        tld_thread_pool* p = NULL;
        int n_started = 0;
        int sync_init = 0;
        TLD__ASSERT(pool != NULL, "No pool pointer");
        TLD__MMALLOC(p, sizeof(tld_thread_pool));

        if(n_threads < 2){
                n_threads = 2;
        }
        p->work = NULL;
        p->n_threads = n_threads;
        p->n_active_threads = 0;
        p->n_jobs_processed = 0;
        p->maxtime = max_time;
        p->n_working = 0;
        p->stop = 0;
        p->n_dropped = 0;

        p->thread_id_map = NULL;
        p->threads = NULL;
        TLD__RUN(tld_galloc(&p->thread_id_map,p->n_threads));
        p->thread_id_idx = 0;
        TLD__MMALLOC(p->threads, sizeof(pthread_t) * p->n_threads);
        TLD__RUN(tld__work_queue_alloc(&p->work, 1024));

        pthread_mutex_init(&p->lock, NULL);
        pthread_cond_init(&p->work_cond, NULL);
        pthread_cond_init(&p->working_cond, NULL);
        pthread_attr_init(&p->attr);
        pthread_attr_setdetachstate(&p->attr, PTHREAD_CREATE_JOINABLE);
        sync_init = 1;

        time(&p->internal_time);
        time(&p->stop_watch);

        for(int t = 0; t < p->n_threads; t++){
                int rc = 0;
                pthread_mutex_lock(&p->lock);
                p->n_active_threads++;
                pthread_mutex_unlock(&p->lock);
                rc = pthread_create(&p->threads[t], &p->attr, tld__pool_worker,  (void *)p);
                if(rc){
                        pthread_mutex_lock(&p->lock);
                        p->n_active_threads--;
                        pthread_mutex_unlock(&p->lock);
                        TLD__ERROR_MSG("pthread_create() failed with return code %d", rc);
                }
                n_started++;
        }

        *pool = p;
        return TLD_OK;
ERROR:
        if(p){
                if(sync_init){
                        tld__pool_shutdown(p, n_started);
                }else{
                        if(p->threads){
                                TLD__MFREE(p->threads);
                        }
                        if(p->thread_id_map){
                                tld_gfree(p->thread_id_map);
                        }
                        tld__work_queue_free(p->work);
                        TLD__MFREE(p);
                }
        }
        return TLD_FAIL;
}

int tld_thread_pool_add(tld_thread_pool *p, void (*func_ptr)(tld_thread_pool*,void *,int64_t, int64_t,int), void *data, int64_t start, int64_t end)
{
        int status = TLD_OK;
        TLD__ASSERT(p != NULL, "No thread pool");
        TLD__ASSERT(func_ptr != NULL, "No job function");
        pthread_mutex_lock(&p->lock);
        if(atomic_load(&tld__pool_stop_all) && !p->stop){
                tld__pool_set_stop_locked(p);
        }
        if(p->stop){
                /* refused: the job will not run, so data is still the caller's */
                p->n_dropped++;
                pthread_mutex_unlock(&p->lock);
                return TLD_FAIL;
        }
        status = tld__work_queue_push(p->work, func_ptr, data, start, end);
        if(status == TLD_OK){
                pthread_cond_broadcast(&p->work_cond);
        }
        pthread_mutex_unlock(&p->lock);
        TLD__RUN(status);
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_thread_pool_wait(tld_thread_pool *p)
{
        int dropped = 0;
        if(p){
                pthread_mutex_lock(&p->lock);
                while(1){
                        if(p->stop){
                                /* Queued work is abandoned; wait for every
                                   worker to exit. */
                                if(p->n_active_threads == 0){
                                        break;
                                }
                        }else if(p->n_working == 0 && !tld__work_queue_haswork(p->work)){
                                break;
                        }
                        pthread_cond_wait(&p->working_cond, &p->lock);
                }
                /* Count (and discard) the jobs a stop left in the queue. */
                while(p->stop && tld__work_queue_haswork(p->work)){
                        void (*fn)(tld_thread_pool*, void *,int64_t, int64_t, int) = NULL;
                        void* data = NULL;
                        int64_t s = 0;
                        int64_t e = 0;
                        tld__work_queue_pop(p->work, &fn, &data, &s, &e);
                        p->n_dropped++;
                }
                dropped = p->n_dropped;
                pthread_mutex_unlock(&p->lock);
        }
        return dropped ? TLD_FAIL : TLD_OK;
}

void tld_thread_pool_free(tld_thread_pool *p)
{
        if(p){
                /* Run everything already queued before stopping. */
                (void)tld_thread_pool_wait(p);
                tld__pool_shutdown(p, p->n_threads);
        }
}

#undef TLD__WORK_DONE
#undef TLD__WORK_EMPTY
#undef TLD__WORK_TODO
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
