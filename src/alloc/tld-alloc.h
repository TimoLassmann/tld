/* alloc: tld_galloc and tld_gfree, zeroed, typed 1D arrays and 2D matrices that remember
 * their dimensions. For any other memory use malloc, calloc, realloc and free. */
#ifndef TLD_ALLOC_H
#define TLD_ALLOC_H

#include <string.h>
#include <stdlib.h>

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

#endif
