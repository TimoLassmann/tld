/* tld_galloc whose result is not checked: rejected with -Wall -Werror. */
#include "tld.h"
void f(void);
void f(void)
{
        double *d = NULL;
        tld_galloc(&d, 10);
        tld_gfree(d);
}
