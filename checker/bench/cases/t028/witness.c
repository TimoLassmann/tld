/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t028: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"
#include <string.h>

/* tld_json_dump indents each level by 4 spaces; the key at nesting depth 10 must be
   indented by 40 spaces. */
int main(void)
{
        const char *text = "{\"a\":{\"a\":{\"a\":{\"a\":{\"a\":{\"a\":{\"a\":{\"a\":{\"a\":{\"z\":1}}}}}}}}}}";
        tld_strbuf *t = NULL;
        tld_strbuf *b = NULL;
        tld_json_obj *o = NULL;
        if(tld_strbuf_alloc(&t, 256) != OK || tld_append(t, (char *) text) != OK ||
           tld_json_parse(t, &o) != OK || o == NULL){
                return 3;
        }
        if(tld_strbuf_alloc(&b, 1024) != OK || tld_json_dump(o, b, 0) != OK){
                return 3;
        }
        char *p = strstr(TLD_STR(b), "\"z\"");
        if(p == NULL){
                return 3;
        }
        int spaces = 0;
        while(p - spaces - 1 >= TLD_STR(b) && p[-spaces - 1] == ' '){
                spaces++;
        }
        tld_strbuf_free(b);
        tld_strbuf_free(t);
        tld_json_obj_free(o);
        return spaces == 40 ? 0 : 1;
}
