/* single-header test, TU 2 of 2: declarations only. Plain C, as a program uses tld.h. */
#include "tld.h"

int single_use(void)
{
        tld_hash *h = NULL;
        const char *v = NULL;
        if (tld_hash_alloc(&h, 16) != TLD_OK) goto fail;
        if (tld_hash_add(&h, "key", "value") != TLD_OK) goto fail;
        if (tld_hash_get(h, "key", &v) != TLD_OK) goto fail;
        if (v == NULL || strcmp(v, "value") != 0) {
                tld_error("hash lookup failed");
                goto fail;
        }
        tld_hash_free(h);
        return TLD_OK;
fail:
        tld_hash_free(h);
        return TLD_FAIL;
}
