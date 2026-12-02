/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case s003: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "grid.h"

#include <string.h>

/* A grid of 16-byte elements: every element must lie inside the data block, so the
   last row's elements must not reach past rows * cols elements from the start, and
   writing all of them must leave the others intact. */
struct cplx { double re, im; };

int main(void)
{
        enum { R = 3, C = 4 };
        struct cplx **m = NULL;
        if (grid_alloc((void ***)&m, R, C, sizeof(struct cplx)) != GRID_OK) {
                return 3;
        }
        for (int i = 0; i < R; i++)
                for (int j = 0; j < C; j++) {
                        m[i][j].re = i;
                        m[i][j].im = j;
                }
        int bad = 0;
        for (int i = 0; i < R; i++)
                for (int j = 0; j < C; j++)
                        if (m[i][j].re != i || m[i][j].im != j) bad = 1;
        grid_free(m);
        return bad;
}
