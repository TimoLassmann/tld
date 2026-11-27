#include "tld-alloc.h"
#include <stdlib.h>

#define ALIGN16 16
typedef struct {
        uint32_t aligned : 1;
        uint32_t dim1 : 31;
        uint32_t dim2;
        void* ptr;
} __attribute__((aligned(ALIGN16))) tld__mem_info;
#undef ALIGN16

#define TLD__MEM_SHIFT sizeof(tld__mem_info)

int tld_galloc_dim1(void* ptr,uint32_t* d)
{
        tld__mem_info* h = NULL;
        TLD__ASSERT(ptr != NULL, "No galloc pointer");
        TLD__ASSERT(d != NULL, "No output pointer");
        h = (tld__mem_info*) ( (size_t)ptr - TLD__MEM_SHIFT);
        *d = h->dim1;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_galloc_dim2(void* ptr,uint32_t* d)
{
        tld__mem_info* h = NULL;
        TLD__ASSERT(ptr != NULL, "No galloc pointer");
        TLD__ASSERT(d != NULL, "No output pointer");
        h = (tld__mem_info*) ( (size_t)ptr - TLD__MEM_SHIFT);
        *d = h->dim2;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

void tld__gfree(void* p)
{
        tld__mem_info* h = NULL;
        if(p == NULL){
                return;
        }
        h = (tld__mem_info*) ( (size_t)p - TLD__MEM_SHIFT);
        if(h->ptr){
                TLD__MFREE(h->ptr);
        }
        TLD__MFREE(h);
}

int tld__galloc_too_few(void)
{
        tld_error("Too few parameters passed to tld_galloc.\nExpects at least 2");
        return TLD_FAIL;
}

int tld__galloc_set(void *out, size_t psize, size_t rsize, size_t tsize, int dim1, int dim2)
{
        tld__mem_info* h = NULL;
        void* tmp = NULL;
        void* rows = NULL;

        TLD__ASSERT(out != NULL, "No pointer to set");
        TLD__ASSERT(dim1 >= 1,"DIM1 is too small: %d",dim1);
        TLD__ASSERT(dim2 >= 0,"DIM2 is negative: %d",dim2);
        TLD__ASSERT(tsize > 0 && rsize > 0,"Element size is 0");
        /* The address is stored, and the rows of a matrix are filled, as void *. */
        TLD__ASSERT(psize == sizeof(void *) && (dim2 == 0 || rsize == sizeof(void *)),
               "Pointer size is not %zu", sizeof(void *));
        /* All sizes in size_t; refuse requests whose byte count does not fit. */
        TLD__ASSERT((size_t)dim1 <= (SIZE_MAX - TLD__MEM_SHIFT) / rsize,
               "Allocation of %d x %zu bytes is too large", dim1, rsize);
        if(dim2){
                TLD__ASSERT((size_t)dim1 <= SIZE_MAX / (size_t)dim2 / tsize,
                       "Allocation of %d x %d x %zu bytes is too large", dim1, dim2, tsize);
        }

        TLD__MMALLOC(tmp, (size_t)dim1 * rsize + TLD__MEM_SHIFT);

        h = (tld__mem_info*)(tmp);
        h->aligned = 0u;
        h->dim1  = dim1;
        h->dim2  = dim2;
        h->ptr = NULL;
        rows = (void *)((size_t)tmp + TLD__MEM_SHIFT);
        if(dim2){
                TLD__MMALLOC(h->ptr, (size_t)dim1 * (size_t)dim2 * tsize);
                for(size_t i = 0; i < (size_t)dim1; i++){
                        void* row = (char *)h->ptr + i * (size_t)dim2 * tsize;
                        memcpy((char *)rows + i * rsize, &row, sizeof row);
                }
        }
        memcpy(out, &rows, sizeof rows);
        return TLD_OK;
ERROR:
        TLD__MFREE(tmp);
        return TLD_FAIL;
}

#undef TLD__MEM_SHIFT
