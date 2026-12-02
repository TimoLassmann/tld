/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t010: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"
#include <stdint.h>

/* White-box: struct rng_state is private to tld-rng.c; this mirror copies its layout
   at this snapshot so the witness can put the generator into a chosen state. */
struct rng_state_mirror {
        uint64_t s[4];
        uint8_t gen;
        double z1;
        int has_gauss;
        double gauss;
} __attribute__((aligned(64)));

static uint64_t inv64(uint64_t a)
{
        uint64_t x = a;
        for(int i = 0; i < 6; i++){
                x *= 2 - a * x;
        }
        return x;
}

static uint64_t rotr64(uint64_t x, unsigned k)
{
        return (x >> k) | (x << (64U - k));
}

/* the next raw draw of xoshiro256** is target (its output depends on s[1] only) */
static void force_next(struct rng_state *rng, uint64_t target)
{
        struct rng_state_mirror *m = (struct rng_state_mirror *) rng;
        m->s[0] = 0x0123456789abcdefULL;
        m->s[1] = inv64(5) * rotr64(target * inv64(9), 7);
        m->s[2] = 0xfedcba9876543210ULL;
        m->s[3] = 0x0f1e2d3c4b5a6978ULL;
}

int main(void)
{
        struct rng_state *rng = NULL;
        double r;
        int v;
        if(init_rng(&rng, 1) != OK){
                return 3;
        }
        /* a uniform double is documented as lying in (0,1) */
        force_next(rng, UINT64_MAX);
        r = tl_random_double(rng);
        if(!(r > 0.0 && r < 1.0)){
                return 1;
        }
        /* tl_random_int(rng, n) lies in [0, n) */
        force_next(rng, UINT64_MAX);
        v = tl_random_int(rng, 10);
        if(v < 0 || v >= 10){
                return 2;
        }
        free_rng(rng);
        return 0;
}
