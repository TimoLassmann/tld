/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t004: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"
#include <math.h>

int main(void)
{
        double p = 0.0;
        if(tld_normal_pdf(0.0, 0.0, -1.0, &p) != FAIL){
                return 1;
        }
        if(tld_normal_pdf(0.0, 0.0, 1.0, &p) != OK || fabs(p - 0.3989422804014327) > 1e-12){
                return 2;
        }
        return 0;
}
