/* tld_gfree of an address (not the pointer itself): a hard compile error. */
#include "tld.h"
int f(void);
int f(void)
{
        double *d = NULL;
        if (tld_galloc(&d, 10) != TLD_OK) return TLD_FAIL;
        tld_gfree(&d);
        return TLD_OK;
}
