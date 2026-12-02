/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d */
#include "grid.h"

#include <stdint.h>
#include <stdlib.h>

int grid_alloc(void ***out, size_t rows, size_t cols, size_t elem_size)
{
        if (rows == 0 || cols == 0 || elem_size == 0) {
                return GRID_FAIL;
        }
        if (rows > SIZE_MAX / cols || rows * cols > SIZE_MAX / elem_size) {
                return GRID_FAIL;
        }
        void **g = malloc(rows * sizeof(void *));
        if (g == NULL) {
                return GRID_FAIL;
        }
        char *data = calloc(rows * cols, sizeof(void *));
        if (data == NULL) {
                free(g);
                return GRID_FAIL;
        }
        for (size_t i = 0; i < rows; i++) {
                g[i] = data + i * cols * elem_size;
        }
        *out = g;
        return GRID_OK;
}

void *grid_data(void *grid)
{
        return ((void **)grid)[0];
}

void grid_free(void *grid)
{
        if (grid == NULL) {
                return;
        }
        free(((void **)grid)[0]);
        free(grid);
}
