/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d */
#ifndef GRID_H
#define GRID_H

#include <stddef.h>

/* Two-dimensional arrays of any element type, indexable as g[i][j]: one block of row
   pointers and one contiguous block of rows * cols elements, so a grid is freed with
   two calls and can be passed to code that wants a flat array (grid_data).

   Example:
       double **m = NULL;
       if (grid_alloc((void ***)&m, 3, 4, sizeof(double)) != GRID_OK) ...
       m[2][3] = 1.0;
       grid_free(m);
*/

#define GRID_OK 0
#define GRID_FAIL 1

/* A rows x cols grid of elements of elem_size bytes into *out, zero-filled.
   GRID_FAIL when rows or cols is 0, the size overflows, or memory runs out. */
int grid_alloc(void ***out, size_t rows, size_t cols, size_t elem_size);

/* The elements as one flat array of rows * cols elements, row by row. */
void *grid_data(void *grid);

/* Free a grid made by grid_alloc. Accepts NULL. */
void grid_free(void *grid);

#endif
