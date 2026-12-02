/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t001: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"
#include <math.h>

int main(void)
{
        double one[1] = {3.0};
        double x[3] = {1.0, 2.0, 3.0};
        double r = 0.0;
        if(tld_sample_variance(one, 1, &r) != FAIL){
                return 1;
        }
        if(tld_sample_variance(x, 3, &r) != OK || fabs(r - 1.0) > 1e-12){
                return 2;
        }
        return 0;
}
