/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t015: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"
#include <math.h>

int main(void)
{
        /* adjacent floats are nearly equal; 1 and 1.001 are not */
        if(nearly_equal_float(1.0F, nextafterf(1.0F, 2.0F)) != 1){
                return 1;
        }
        if(nearly_equal_float(1000.0F, nextafterf(1000.0F, 0.0F)) != 1){
                return 2;
        }
        if(nearly_equal_float(1.0F, 1.001F) != 0){
                return 3;
        }
        return 0;
}
