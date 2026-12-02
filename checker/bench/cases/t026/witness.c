/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t026: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"
#include <stdlib.h>
#include <string.h>

/* A double written by tld_json_dump must read back as the same double. */
static int roundtrip(const char *text, double expect)
{
        tld_json_obj *o = JSON_OBJ(JS("x", text));
        tld_strbuf *b = NULL;
        int bad = 1;
        if(o == NULL || o->v[0]->type != TLD_JSON_DBL || tld_strbuf_alloc(&b, 256) != OK){
                return 3;
        }
        if(tld_json_dump(o, b, 0) == OK){
                char *p = strstr(TLD_STR(b), "\"x\": ");
                if(p){
                        bad = strtod(p + 5, NULL) != expect;
                }
        }
        tld_strbuf_free(b);
        tld_json_obj_free(o);
        return bad;
}

int main(void)
{
        if(roundtrip("1e-7", 1e-7)){
                return 1;
        }
        if(roundtrip("0.1", 0.1)){
                return 2;
        }
        if(roundtrip("123456.789012345", 123456.789012345)){
                return 4;
        }
        return 0;
}
