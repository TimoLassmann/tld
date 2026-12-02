/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * BACK-PORTED fuzz target: tld ff45da2 tests/fuzz/fuzz_json.c (MIT, same licence as tld),
 * rewritten for the API of tld-8a82377 (src/ layout, no path getters, no TLD_IMPLEMENTATION).
 * It is a libFuzzer control of the bench, not a witness: the back-port is as faithful as the
 * older API allows (parse arbitrary bytes, then dump, copy and set_val the parsed tree).
 * fuzz-json: tld_json_parse on arbitrary bytes, then everything done to a parsed tree. */
#include "tld.h"
#include <string.h>

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
        if(n > 1 << 16){
                return 0;
        }
        char *s = malloc(n + 1);
        memcpy(s, d, n);
        s[n] = 0;
        tld_strbuf *b = NULL;
        tld_json_obj *o = NULL;
        tld_json_obj *c = NULL;
        tld_json_obj *r = NULL;
        tld_strbuf *out = NULL;
        tld_strbuf_alloc(&b, (int) n + 1);
        tld_append(b, s);
        if(tld_json_parse(b, &o) == OK && o != NULL){
                static char *keys[] = {"a", "b", "x", "model", "message", "content", "Top Level Arr", ""};
                for(size_t k = 0; k < sizeof keys / sizeof *keys; k++){
                        if(tld_json_search(o, keys[k], &r) == OK){
                                tld_json_obj_free(r);
                                r = NULL;
                        }
                }
                tld_strbuf_alloc(&out, 64);
                tld_json_dump(o, out, 0);
                tld_json_dump(o, out, 2);
                if(tld_json_obj_copy(&c, o) == OK){
                        tld_json_val *v = NULL;
                        tld_json_val_alloc(&v);
                        v->type = TLD_JSON_INT;
                        v->value.i_num = 1;
                        tld_json_set_val(c, "a", v);
                        tld_json_set_val(c, "b", v);
                        tld_json_val_free(v);
                        tld_json_obj_free(c);
                }
                tld_strbuf_free(out);
                tld_json_obj_free(o);
        }
        tld_strbuf_free(b);
        free(s);
        return 0;
}
