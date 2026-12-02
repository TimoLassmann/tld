/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t009: exits 0 when the behaviour is correct, non-zero when it is not. */
/* The comparators are static: this witness compiles tld-sort.c into itself and is
   linked without the rest of the library (witness_link none in case.tsv). qsort
   requires cmp(x, x) == 0 and cmp(a, b) == -cmp(b, a) (C11 7.22.5). */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include "sort/tld-sort.c"

int main(void)
{
        int32_t x = 3, y = 7, z = 3;
        double dx = -1.5, dy = 2.5, dz = -1.5;
        if(cmp_asc_int32_t(&x, &z) != 0 || cmp_desc_int32_t(&x, &z) != 0){
                return 1;
        }
        if(cmp_asc_double(&dx, &dz) != 0 || cmp_desc_double(&dx, &dz) != 0){
                return 2;
        }
        if(!(cmp_asc_int32_t(&x, &y) < 0 && cmp_asc_int32_t(&y, &x) > 0)){
                return 3;
        }
        if(!(cmp_desc_double(&dx, &dy) > 0 && cmp_desc_double(&dy, &dx) < 0)){
                return 4;
        }
        return 0;
}
