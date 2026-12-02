/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t032: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"
#include <string.h>

/* Text from the buffer itself, when the buffer has to grow to hold it twice. */
int main(void)
{
        tld_strbuf *b = NULL;
        if(tld_strbuf_alloc(&b, 8) != OK || tld_append(b, "abcdefg") != OK){
                return 3;
        }
        if(tld_prepend(b, TLD_STR(b)) != OK){
                return 2;
        }
        int bad = strcmp(TLD_STR(b), "abcdefgabcdefg") != 0;
        tld_strbuf_free(b);
        return bad;
}
