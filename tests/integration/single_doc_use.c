/* single-header-doc test, TU 2 of 2: declarations only, of both headers. tld_doc.h
 * does not include tld.h here, so this file includes it for the names it uses. Plain C,
 * as a program uses the headers. */
#include "tld_doc.h"
#include "tld.h"

int single_doc_use(void)
{
        const tld_doc_entry *e = NULL;
        tld_hash *h = NULL;
        const char *v = NULL;
        if (tld_doc_n_entries() <= 0) {
                tld_error("empty corpus");
                goto fail;
        }
        e = tld_doc_entry_at(tld_doc_n_entries() - 1);
        if (e == NULL || strcmp(e->header, "tld_ai.h") != 0) {
                tld_error("last record is not from tld_ai.h");
                goto fail;
        }
        if (strlen(tld_doc_corpus_id()) <= 17 || tld_doc_corpus_id()[16] != '-') {
                tld_error("corpus id %s", tld_doc_corpus_id());
                goto fail;
        }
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
