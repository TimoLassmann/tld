/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t025: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"

/* JS() guesses the type of a value given as text: only whole numbers and the exact
   words true/false change type; "2024-11" and "truex" stay strings. */
int main(void)
{
        tld_json_obj *o = JSON_OBJ(JS("date", "2024-11"), JS("word", "truex"), JS("n", "42"), JS("t", "true"));
        if(o == NULL || o->n != 4){
                return 3;
        }
        if(o->v[0]->type != TLD_JSON_STR){
                return 1;
        }
        if(o->v[1]->type != TLD_JSON_STR){
                return 2;
        }
        if(o->v[2]->type != TLD_JSON_INT || o->v[2]->value.i_num != 42){
                return 4;
        }
        if(o->v[3]->type != TLD_JSON_BOOL_TRUE){
                return 5;
        }
        tld_json_obj_free(o);
        return 0;
}
