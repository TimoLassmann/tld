/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t005: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"
#include <math.h>

int main(void)
{
        double neg[2] = {1.0, -1.0};
        double v[4] = {1.0, 1.0, 1.0, 1.0};
        double e = 0.0;
        if(tld_shannon(neg, 2, &e) != FAIL){
                return 1;
        }
        if(tld_shannon(v, 4, &e) != OK || fabs(e - 2.0) > 1e-12){
                return 2;
        }
        return 0;
}
