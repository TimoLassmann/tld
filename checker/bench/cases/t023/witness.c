/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t023: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"
#include <string.h>

/* Five nested objects hold the key "x": the search must return all five. */
int main(void)
{
        const char *text = "{\"a\":{\"x\":1},\"b\":{\"x\":2},\"c\":{\"x\":3},\"d\":{\"x\":4},\"e\":{\"x\":5},\"f\":{\"x\":6}}";
        tld_strbuf *t = NULL;
        tld_json_obj *o = NULL;
        tld_json_obj *r = NULL;
        if(tld_strbuf_alloc(&t, 256) != OK || tld_append(t, (char *) text) != OK){
                return 3;
        }
        if(tld_json_parse(t, &o) != OK || o == NULL){
                return 3;
        }
        if(tld_json_search(o, "x", &r) != OK){
                return 1;
        }
        if(r->n != 6){
                return 2;
        }
        tld_json_obj_free(r);
        tld_json_obj_free(o);
        tld_strbuf_free(t);
        return 0;
}
