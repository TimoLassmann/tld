/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d */
/* Normal use of grid: a double matrix and an int matrix, filled, read flat, freed. */
#include "grid.h"

#include <stdint.h>
#include <stdio.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

int main(void)
{
        double **m = NULL;
        CHECK(grid_alloc((void ***)&m, 3, 4, sizeof(double)) == GRID_OK);
        for (int i = 0; i < 3; i++)
                for (int j = 0; j < 4; j++) {
                        CHECK(m[i][j] == 0.0);
                        m[i][j] = i * 10 + j;
                }
        double *flat = grid_data(m);
        CHECK(flat[0] == 0.0 && flat[5] == 11.0 && flat[11] == 23.0);
        grid_free(m);

        int **k = NULL;
        CHECK(grid_alloc((void ***)&k, 5, 7, sizeof(int)) == GRID_OK);
        for (int i = 0; i < 5; i++)
                for (int j = 0; j < 7; j++) k[i][j] = i * j;
        CHECK(k[4][6] == 24 && ((int *)grid_data(k))[34] == 24);
        grid_free(k);

        void **z = NULL;
        CHECK(grid_alloc(&z, 0, 4, 8) == GRID_FAIL);
        CHECK(grid_alloc(&z, SIZE_MAX / 2, 4, 8) == GRID_FAIL);
        grid_free(NULL);
        return 0;
}
