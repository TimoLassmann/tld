/* tld_galloc of an element type aligned beyond what malloc gives: a hard compile error. */
#include "tld.h"
struct wide {
        _Alignas(128) double x;
};
int f(void);
int f(void)
{
        struct wide *w = NULL;
        if (tld_galloc(&w, 10) != TLD_OK) return TLD_FAIL;
        tld_gfree(w);
        return TLD_OK;
}
