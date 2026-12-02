/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t040: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"

/* kdtree_build adds to the points the tree already holds: a point inserted before the
   build must still be found by a search. */
int main(void)
{
        kdtree *t = NULL;
        double a[2] = {0.0, 0.0};
        double p1[2] = {10.0, 10.0};
        double p2[2] = {20.0, 20.0};
        double *pts[2] = {p1, p2};
        uint32_t ids[2] = {2, 3};
        double q[2] = {0.1, 0.1};
        uint32_t id = 99;
        if(kdtree_alloc(&t, 2) != OK || kdtree_insert(t, a, 1, 2) != OK){
                return 3;
        }
        if(kdtree_build(t, pts, ids, 2, 2) != OK){
                return 3;
        }
        if(kdtree_nn_search(t, q, &id) != OK){
                return 1;
        }
        int bad = id != 1;
        kdtree_free(t);
        return bad;
}
