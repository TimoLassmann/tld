/* core: the return codes TLD_OK and TLD_FAIL, timestamped log, warning and error
 * messages and rich terminal output on stderr. No message changes errno, so code can log
 * and then report it. Every other module builds on these. */
#ifndef TLD_CORE_H
#define TLD_CORE_H

/* these headers are used by all bits of the library */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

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

#endif
