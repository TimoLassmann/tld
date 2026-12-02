/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t008: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"
#include <math.h>

/* col0 = [1,1,2], col1 = [1,2,3]: reference quantiles [1,1.5,2.5]. The tie in
   col0 covers positions 0 and 1, so both get (1 + 1.5) / 2 = 1.25. */
int main(void)
{
        double **d = NULL;
        galloc(&d, 3, 2);
        d[0][0] = 1.0; d[1][0] = 1.0; d[2][0] = 2.0;
        d[0][1] = 1.0; d[1][1] = 2.0; d[2][1] = 3.0;
        if(norm_quantile(d, 3, 2) != OK){
                return 1;
        }
        if(fabs(d[0][0] - 1.25) > 1e-12 || fabs(d[1][0] - 1.25) > 1e-12 || fabs(d[2][0] - 2.5) > 1e-12){
                return 2;
        }
        if(fabs(d[0][1] - 1.0) > 1e-12 || fabs(d[1][1] - 1.5) > 1e-12 || fabs(d[2][1] - 2.5) > 1e-12){
                return 3;
        }
        gfree(d);
        return 0;
ERROR:
        return 4;
}
