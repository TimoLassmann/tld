/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t024: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"
#include <string.h>

/* A search key of 300 bytes must not match a stored key that is its 256-byte prefix. */
int main(void)
{
        char stored[257];
        char longer[301];
        tld_json_obj *o = NULL;
        tld_json_obj *r = NULL;
        memset(stored, 'k', 256);
        stored[256] = 0;
        memset(longer, 'k', 300);
        longer[300] = 0;
        o = JSON_OBJ(JS(stored, "1"));
        if(o == NULL){
                return 3;
        }
        if(tld_json_search(o, longer, &r) != OK){
                return 3;
        }
        if(r->n != 0){
                return 1;
        }
        tld_json_obj_free(r);
        r = NULL;
        if(tld_json_search(o, stored, &r) != OK || r->n != 1){
                return 2;
        }
        tld_json_obj_free(r);
        tld_json_obj_free(o);
        return 0;
}
