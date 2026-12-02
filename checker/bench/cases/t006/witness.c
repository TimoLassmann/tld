/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t006: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"
#include <math.h>

int main(void)
{
        double pos[3] = {1, 1, 1};
        double neg[3] = {0, 0, 0};
        double s[3] = {0.1, 0.5, 0.9};
        double y[4] = {1, 1, 0, 0};
        double s4[4] = {0.9, 0.8, 0.2, 0.1};
        double t = 0.0;
        double auc = 0.0;
        if(tld_auc(pos, s, 3, &t, &auc) != FAIL){
                return 1;
        }
        if(tld_auc(neg, s, 3, &t, &auc) != FAIL){
                return 2;
        }
        if(tld_auc(y, s4, 4, &t, &auc) != OK || fabs(auc - 1.0) > 1e-12){
                return 3;
        }
        return 0;
}
