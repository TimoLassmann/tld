/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t037: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"

/* A search of an empty tree has no answer: it must fail. */
int main(void)
{
        kdtree *t = NULL;
        double x[2] = {0.5, 0.5};
        double p[2] = {0.25, 0.75};
        uint32_t id = 12345;
        if(kdtree_alloc(&t, 2) != OK){
                return 3;
        }
        if(kdtree_bf_search(t, x, &id) != FAIL){
                return 1;
        }
        if(kdtree_insert(t, p, 7, 2) != OK){
                return 3;
        }
        if(kdtree_bf_search(t, x, &id) != OK || id != 7){
                return 2;
        }
        kdtree_free(t);
        return 0;
}
