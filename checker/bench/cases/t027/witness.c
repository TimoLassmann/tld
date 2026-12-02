/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t027: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"
#include <string.h>

/* tld_json_dump must write a string value as a valid JSON string (RFC 8259 section 7):
   '"', '\' and control characters escaped. The value is decoded back here. */
static int decode(const char *p, char *out, int max)
{
        int o = 0;
        if(*p != '"'){
                return -1;
        }
        p++;
        while(*p && *p != '"'){
                unsigned char c = (unsigned char) *p;
                if(c < 0x20 || o >= max - 1){
                        return -1;
                }
                if(c == '\\'){
                        p++;
                        switch(*p){
                        case '"': out[o++] = '"'; break;
                        case '\\': out[o++] = '\\'; break;
                        case 'n': out[o++] = '\n'; break;
                        case 't': out[o++] = '\t'; break;
                        default: return -1;
                        }
                }else{
                        out[o++] = (char) c;
                }
                p++;
        }
        if(*p != '"'){
                return -1;
        }
        out[o] = 0;
        return o;
}

int main(void)
{
        const char *value = "say \"hi\"\tand\\go\n";
        char back[64];
        tld_json_obj *o = JSON_OBJ(JS("k", value));
        tld_strbuf *b = NULL;
        if(o == NULL || tld_strbuf_alloc(&b, 256) != OK || tld_json_dump(o, b, 0) != OK){
                return 3;
        }
        char *p = strstr(TLD_STR(b), "\"k\": ");
        if(p == NULL){
                return 3;
        }
        if(decode(p + 5, back, (int) sizeof(back)) < 0 || strcmp(back, value) != 0){
                return 1;
        }
        tld_strbuf_free(b);
        tld_json_obj_free(o);
        return 0;
}
