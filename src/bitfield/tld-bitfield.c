#include "../alloc/tld-alloc.h"
#include "tld-bitfield.h"

#define BITS_W 64
#define BIT_SHIFT 6
#define BIT_MASK 0x3F

static inline int tld__bitfield_popcount(uint64_t x);
/* Here is a piece of code to calculate the hamming distance
        between two bitfields using the popcount instruction
        available on most modern CPUs
 */

int tld_bitfield_alloc(tld_bitfield **bit_f, int32_t size)
{
        tld_bitfield* b = NULL;
        TLD__ASSERT(bit_f != NULL, "No output pointer");
        TLD__MMALLOC(b, sizeof(tld_bitfield));
        b->alloc_len = 1 + size / BITS_W;
        TLD__RUN(tld_galloc(&b->m, b->alloc_len));
        b->len = size;

        TLD__RUN(tld_bitfield_reset(b));
        *bit_f = b;
        return TLD_OK;
ERROR:
        tld_bitfield_free(b);
        return TLD_FAIL;
}

void tld_bitfield_free(tld_bitfield *b)
{
        if(b){
                if(b->m){
                        tld_gfree(b->m);
                }
                free(b);
        }
}

int tld_bitfield_reset(tld_bitfield *b)
{
        TLD__ASSERT(b != NULL, "No bitfield");
        memset(b->m, 0, b->alloc_len * sizeof(uint64_t));
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_bitfield_set(tld_bitfield *b, int32_t index)
{
        TLD__ASSERT(b != NULL, "No bitfield");
        if(index < 0 || index >= b->len){
                return TLD_FAIL;
        }
        b->m[index >> BIT_SHIFT] |= (1ULL << (index & BIT_MASK));
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_bitfield_get(tld_bitfield *b, int32_t index, uint8_t* bit)
{
        TLD__ASSERT(b != NULL, "No bitfield");
        TLD__ASSERT(bit != NULL, "No output pointer");
        if(index < 0 || index >= b->len){
                return TLD_FAIL;
        }
        *bit = (b->m[index >> BIT_SHIFT] & (1ULL << (index & BIT_MASK))) != 0;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_bitfield_clear(tld_bitfield *b, int32_t index)
{
        TLD__ASSERT(b != NULL, "No bitfield");
        if(index < 0 || index >= b->len){
                return TLD_FAIL;
        }
        b->m[index >> BIT_SHIFT] &= ~(1ULL << (index & BIT_MASK));
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_bitfield_copy(tld_bitfield *dst, tld_bitfield *src)
{
        TLD__ASSERT(dst != NULL, "No bitfield");
        TLD__ASSERT(src != NULL, "No bitfield");
        if(dst->len != src->len){
                TLD__ERROR_MSG("bitfields have different lengths");
        }
        memcpy(dst->m, src->m, src->alloc_len * sizeof(uint64_t));
        dst->len = src->len;
        dst->alloc_len = src->alloc_len;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_bitfield_or(tld_bitfield *b1, tld_bitfield *b2,tld_bitfield* ret)
{
        TLD__ASSERT(b1 != NULL, "No bitfield");
        TLD__ASSERT(b2 != NULL, "No bitfield");
        TLD__ASSERT(ret != NULL, "No bitfield");
        if(b1->len != b2->len){
                TLD__ERROR_MSG("bitfields have different lengths");
        }
        if(ret->len != b1->len){
                TLD__ERROR_MSG("bitfields have different lengths");
        }

        int32_t len = b1->alloc_len;

        for(int i = 0; i <  len; i++){
                ret->m[i] = b1->m[i] | b2->m[i];
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* here is an alternative implementation of popcountll using branchless code*/
int tld__bitfield_popcount(uint64_t x)
{
        x = x - ((x >> 1) & 0x5555555555555555ULL);
        x = (x & 0x3333333333333333ULL) + ((x >> 2) & 0x3333333333333333ULL);
        x = (x + (x >> 4)) & 0x0F0F0F0F0F0F0F0FULL;
        x = x + (x >> 8);
        x = x + (x >> 16);
        x = x + (x >> 32);
        return x & 0x7F;
}

int tld_bitfield_hamming(tld_bitfield *b1, tld_bitfield *b2,tld_bitfield* mask, int32_t* dist)
{
        /* making sure the bitfields have the same length */
        TLD__ASSERT(b1 != NULL, "No bitfield");
        TLD__ASSERT(b2 != NULL, "No bitfield");
        TLD__ASSERT(dist != NULL, "No output pointer");
        if(b1->len != b2->len || b2->alloc_len < b1->alloc_len){
                TLD__ERROR_MSG("bitfields have different lengths");
        }
        int32_t len = b1->alloc_len;
        int32_t count = 0;
        if(mask == NULL){
                for(int i = 0; i <  len; i++){
                        count += tld__bitfield_popcount(b1->m[i] ^ b2->m[i]);
                }
        }else{
                if(mask->len != b1->len || mask->alloc_len < len){
                        TLD__ERROR_MSG("mask and bitfields have different lengths");
                }
                for(int i = 0; i <  len; i++){
                        count += tld__bitfield_popcount((b1->m[i] ^ b2->m[i]) & mask->m[i]);
                }
        }
        *dist = count;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

#undef BIT_MASK
#undef BIT_SHIFT
#undef BITS_W
