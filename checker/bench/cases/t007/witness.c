/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t007: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"
#include <math.h>

/* Constant data: the density estimate must be a density (finite, not all zero). */
static int check(double value)
{
        double x[50];
        double **ladder = NULL;
        double max = 0.0;
        for(int i = 0; i < 50; i++){
                x[i] = value;
        }
        if(tld_kde_pdf(x, 50, 200, &ladder) != OK){
                return 1;
        }
        for(int i = 0; i < 200; i++){
                if(!isfinite(ladder[i][0]) || !isfinite(ladder[i][1]) || ladder[i][1] < 0.0){
                        return 1;
                }
                if(ladder[i][1] > max){
                        max = ladder[i][1];
                }
        }
        gfree(ladder);
        return max > 0.0 ? 0 : 1;
}

int main(void)
{
        if(check(7.0)){
                return 1;
        }
        if(check(0.0)){
                return 2;
        }
        return 0;
}
