/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t029: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"
#include <string.h>

/* With a set and b unset, the inner IF is false and has no ELSE of its own: nothing
   is rendered. The ELSE belongs to the outer IF, which is true. */
int main(void)
{
        tld_strbuf *t = NULL;
        tld_hash *h = NULL;
        if(tld_strbuf_alloc(&t, 256) != OK ||
           tld_append(t, "{{IF a}}{{IF b}}B{{ENDIF}}{{ELSE}}E{{ENDIF}}") != OK){
                return 3;
        }
        if(tld_hash_add(&h, "a", "1") != OK){
                return 3;
        }
        if(tld_template_apply(t, h) != OK){
                return 2;
        }
        int bad = strcmp(TLD_STR(t), "") != 0;
        tld_hash_free(h);
        tld_strbuf_free(t);
        return bad;
}
