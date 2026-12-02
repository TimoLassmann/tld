/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t041: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"
#include <string.h>

/* 1 when tld_json_parse accepts text: it returns OK and hands back an object. */
static int accepts(const char *text)
{
        tld_strbuf *t = NULL;
        tld_json_obj *o = NULL;
        int ok = 0;
        if(tld_strbuf_alloc(&t, (int) strlen(text) + 16) != OK || tld_append(t, (char *) text) != OK){
                return -1;
        }
        ok = tld_json_parse(t, &o) == OK;
        if(o){
                tld_json_obj_free(o);
        }
        tld_strbuf_free(t);
        return ok;
}

/* RFC 8259 text that is malformed must be rejected, never reported as parsed. */
int main(void)
{
        static const char *bad[] = {
                "{\"a\":1,}",        /* trailing comma */
                "{\"a\" 1}",         /* missing colon */
                "{\"a\":nope}",      /* bare word */
                "[1 2]",             /* missing comma */
                "{\"a\":1} x",       /* text after the value */
                "{\"a\":01}",        /* leading zero */
                "{'a':1}",           /* single quotes */
                "{\"a\":\"x",        /* unterminated string */
                "{\"a\":1",          /* unterminated object */
        };
        int n = (int) (sizeof bad / sizeof *bad);
        int status = 0;
        for(int i = 0; i < n; i++){
                int r = accepts(bad[i]);
                if(r < 0){
                        return 3;
                }
                if(r){
                        status |= 1 << i;
                }
        }
        return status ? 1 : 0;
}
