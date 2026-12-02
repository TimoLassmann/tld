/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t014: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"
#include <math.h>

int main(void)
{
        /* adjacent doubles are nearly equal; 1 and 1 + 1e-9 are not */
        if(nearly_equal_double(1.0, nextafter(1.0, 2.0)) != 1){
                return 1;
        }
        if(nearly_equal_double(-1e10, nextafter(-1e10, 0.0)) != 1){
                return 2;
        }
        if(nearly_equal_double(1.0, 1.0 + 1e-9) != 0){
                return 3;
        }
        return 0;
}
