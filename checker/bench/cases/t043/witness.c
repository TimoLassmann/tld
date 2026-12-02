/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t043: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"

/* A nested JSON_OBJ / JSON_ARR returns NULL only when it failed. An entry that holds that
   NULL must make the outer build fail, not be skipped with the build reported as done. */
int main(void)
{
        int status = 0;
        tld_json_obj *o = JSON_OBJ(JS("a", "1"), JO("child", NULL));
        if(o != NULL){
                status |= 1;
                tld_json_obj_free(o);
        }
        tld_json_arr *a = JSON_ARR(JS("x", "1"), JA("y", NULL));
        if(a != NULL){
                status |= 2;
                tld_json_arr_free(a);
        }
        return status ? 1 : 0;
}
