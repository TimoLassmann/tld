/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t003: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"
#include <math.h>

int main(void)
{
        double v[1] = {3.0};
        double r = 0.0;
        if(tld_mean(v, 0, &r) != FAIL){
                return 1;
        }
        if(tld_mean(v, 1, &r) != OK || r != 3.0){
                return 2;
        }
        return 0;
}
