/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t042: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"
#include <string.h>

static tld_json_val *find(tld_json_obj *o, const char *key)
{
        for(int i = 0; i < o->n; i++){
                if(strcmp(TLD_STR(o->key[i]), key) == 0){
                        return o->v[i];
                }
        }
        return NULL;
}

/* A quoted JSON value is a string, whatever it looks like, and its escapes are decoded. */
int main(void)
{
        const char *text = "{\"n\":\"123\",\"b\":\"true\",\"f\":\"1.5\",\"nl\":\"x\\ny\",\"u\":\"\\u00e9\",\"q\":\"a\\\"b\"}";
        tld_strbuf *t = NULL;
        tld_json_obj *o = NULL;
        int status = 0;
        if(tld_strbuf_alloc(&t, 256) != OK || tld_append(t, (char *) text) != OK){
                return 3;
        }
        if(tld_json_parse(t, &o) != OK || o == NULL){
                return 3;
        }
        const char *keys[] = {"n", "b", "f"};
        for(int i = 0; i < 3; i++){
                tld_json_val *v = find(o, keys[i]);
                if(v == NULL || v->type != TLD_JSON_STR){
                        status |= 1 << i;
                }
        }
        tld_json_val *v = find(o, "nl");
        if(v == NULL || v->type != TLD_JSON_STR || strcmp(TLD_STR(v->value.str), "x\ny") != 0){
                status |= 8;
        }
        v = find(o, "u");
        if(v == NULL || v->type != TLD_JSON_STR || strcmp(TLD_STR(v->value.str), "\xc3\xa9") != 0){
                status |= 16;
        }
        v = find(o, "q");
        if(v == NULL || v->type != TLD_JSON_STR || strcmp(TLD_STR(v->value.str), "a\"b") != 0){
                status |= 32;
        }
        tld_json_obj_free(o);
        tld_strbuf_free(t);
        return status ? 1 : 0;
}
