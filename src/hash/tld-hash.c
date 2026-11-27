#include "tld-hash.h"
#include <limits.h>
#include "../core/tld-core.h"
#include "../alloc/tld-alloc.h"
#include "../string/tld-string.h"

#include <stdio.h>

#define LOAD_FACTOR_THRESHOLD 0.75

#include "tld-hash_struct.h"

static  int tld__hash_entry_alloc(tld_hash_entry **entry);
static void tld__hash_entry_free(tld_hash_entry *n);

static unsigned int tld__hash_fnv1a(const char *str, int table_size);
static int tld__hash_resize(tld_hash *h);

/* The smallest table size in the prime list that is larger than size; 0 if none is. */
static int tld__hash_next_size(int size)
{
        static const int prime_sizes[] = {
                53, 97, 193, 389, 769, 1543, 3079, 6151,
                12289, 24593, 49157, 98317, 196613, 393241,
                786433, 1572869, 3145739, 6291469, 12582917,
                25165843, 50331653, 100663319, 201326611,
                402653189, 805306457, 1610612741
        };
        for (size_t i = 0; i < sizeof(prime_sizes) / sizeof(prime_sizes[0]); i++) {
                if (prime_sizes[i] > size) {
                        return prime_sizes[i];
                }
        }
        return 0;
}

int tld_hash_alloc(tld_hash **hash, int size)
{
        tld_hash* h = NULL;
        int new_size = 0;
        TLD__ASSERT(hash != NULL, "No output pointer");
        TLD__MMALLOC(h, sizeof(tld_hash));

        new_size = tld__hash_next_size(size);
        TLD__ASSERT(new_size > 0, "Requested hash size %d is too large", size);

        /* table_size stays 0 until the table exists, so tld_hash_free on the
           error path never walks a missing table */
        h->table_size = 0;
        h->table = NULL;

        h->n = 0;

        h->cur_index = 0;
        h->cur_entry = NULL;

        TLD__MMALLOC(h->table, sizeof(tld_hash_entry*) * new_size);
        h->table_size = new_size;
        for (int i = 0; i < h->table_size; i++) {
                h->table[i] = NULL;
        }
        *hash = h;
        return TLD_OK;
ERROR:
        if(h){
                tld_hash_free(h);
        }
        return TLD_FAIL;
}

void tld__hash_entry_free(tld_hash_entry *n)
{
        if(n){
                tld_strbuf_free(n->key);
                tld_strbuf_free(n->value);
                TLD__MFREE(n);
        }
}

void tld_hash_free(tld_hash *h)
{
        if(h){
                for(int i = 0; i < h->table_size; i++){
                        tld_hash_entry* entry = h->table[i];
                        while(entry){
                                tld_hash_entry* next = entry->next;
                                tld__hash_entry_free(entry);
                                entry = next;
                        }
                }

                TLD__MFREE(h->table);
                TLD__MFREE(h);
        }
}

static unsigned int tld__hash_fnv1a(const char *str, int table_size)
{
        unsigned int hash = 2166136261u;
        int c;
        while ((c = *str++)) {
                hash ^= c;
                hash *= 16777619;
        }
        return hash % table_size;
}

int tld__hash_entry_alloc(tld_hash_entry **entry)
{
        tld_hash_entry* e = NULL;
        TLD__MMALLOC(e, sizeof(tld_hash_entry));
        e->key = NULL;
        e->value = NULL;
        TLD__RUN(tld_strbuf_alloc(&e->key, 64));
        TLD__RUN(tld_strbuf_alloc(&e->value, 64));
        e->next = NULL;
        *entry = e;
        return TLD_OK;
ERROR:
        tld__hash_entry_free(e);
        return TLD_FAIL;
}

int tld__hash_resize(tld_hash *h)
{
        tld_hash_entry **new_table = NULL;

        int new_size = tld__hash_next_size(h->table_size);
        if (new_size == 0) {
                /* past the prime list: double the size, if that still fits in an int */
                TLD__ASSERT(h->table_size <= (INT_MAX - 1) / 2, "Hash table is too large to grow");
                new_size = h->table_size * 2 + 1;
        }

        TLD__MMALLOC(new_table, sizeof(tld_hash_entry*) * new_size);
        if (!new_table) return TLD_FAIL;

        /* Initialize new table */
        for (int i = 0; i < new_size; i++) {
                new_table[i] = NULL;
        }

        /* Rehash all existing entries */
        for (int i = 0; i < h->table_size; i++) {
                tld_hash_entry *entry = h->table[i];
                while (entry) {
                        tld_hash_entry *next = entry->next;
                        unsigned int new_index = tld__hash_fnv1a(TLD_STR(entry->key), new_size);
                        entry->next = new_table[new_index];
                        new_table[new_index] = entry;
                        entry = next;
                }
        }

        /* Replace old table with new table */
        TLD__MFREE(h->table);
        h->table = new_table;
        h->table_size = new_size;
        h->n_rep++;
        return TLD_OK;
ERROR:
        return TLD_FAIL;

}

/* Replace the stored value v with val. val may point into v itself (a value from
   tld_hash_get passed back in): then it is moved to the front instead of being cleared
   away before it is copied. */
static int tld__hash_set_value(tld_strbuf *v, const char *val)
{
        uintptr_t start = (uintptr_t) v->str;
        uintptr_t p = (uintptr_t) val;
        if(p >= start && p <= start + (uintptr_t) v->len){
                size_t n = strlen(val);
                memmove(v->str, val, n + 1);
                v->len = (int32_t) n;
                return TLD_OK;
        }
        TLD__RUN(tld_strbuf_clear(v));
        TLD__RUN(tld_strbuf_append(v, val));
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_hash_add(tld_hash **hash, const char *key, const char *val)
{
        tld_hash* h = NULL;
        tld_hash_entry* new_entry = NULL;
        int allocated = 0;
        TLD__ASSERT(hash != NULL, "No Map pointer");
        TLD__ASSERT(key != NULL, "No key");
        TLD__ASSERT(val != NULL, "No value");
        if(*hash){
                h = *hash;
        }else{
                TLD__RUN(tld_hash_alloc(&h, 1024));
                allocated = 1;
        }

        TLD__ASSERT(h != NULL, "No Map");

        double load_factor = (double)h->n / (double)h->table_size;

        if (load_factor > LOAD_FACTOR_THRESHOLD) {
                TLD__RUN(tld__hash_resize(h));
        }

        unsigned int index = tld__hash_fnv1a(key, h->table_size);

        /* Check if key already exists */
        tld_hash_entry* current = h->table[index];
        while (current) {
                if (strcmp(TLD_STR(current->key), key) == 0) {
                        TLD__RUN(tld__hash_set_value(current->value, val));
                        return TLD_OK;
                }
                current = current->next;
        }

        /* Key does not exist, create a new entry */
        TLD__RUN(tld__hash_entry_alloc(&new_entry));

        TLD__RUN(tld_strbuf_append(new_entry->key, key));
        TLD__RUN(tld_strbuf_append(new_entry->value, val));
        new_entry->next = h->table[index];
        h->table[index] = new_entry;
        h->n++;

        *hash = h;
        return TLD_OK;
ERROR:
        tld__hash_entry_free(new_entry);
        /* a table allocated by this call is not handed back on failure */
        if(allocated){
                tld_hash_free(h);
        }
        return TLD_FAIL;
}

int tld_hash_get(tld_hash *h, const char *key, const char **val)
{
        TLD__ASSERT(h != NULL, "No hash");
        TLD__ASSERT(key != NULL, "No key");
        TLD__ASSERT(val != NULL, "No output pointer");

        unsigned int index = tld__hash_fnv1a(key, h->table_size);
        tld_hash_entry* entry = h->table[index];

        while (entry) {
                if (strcmp(TLD_STR(entry->key), key) == 0) {
                        *val = TLD_STR(entry->value);
                        return TLD_OK;
                }
                entry = entry->next;
        }

        *val = NULL;
        return TLD_FAIL;
ERROR:
        return TLD_FAIL;
}

int tld_hash_del(tld_hash *h, const char *key)
{
        TLD__ASSERT(h != NULL, "No hash");
        TLD__ASSERT(key != NULL, "No key");

        unsigned int index = tld__hash_fnv1a(key, h->table_size);
        tld_hash_entry* entry = h->table[index];
        tld_hash_entry* prev = NULL;

        while(entry){
                if(strcmp(TLD_STR(entry->key), key) == 0){
                        if(prev){
                                prev->next = entry->next;
                        }else{
                                h->table[index] = entry->next;
                        }
                        tld__hash_entry_free(entry);
                        h->n--;
                        return TLD_OK;
                }
                prev = entry;
                entry = entry->next;
        }

        return TLD_FAIL;
ERROR:
        return TLD_FAIL;
}

int tld_hash_rename(tld_hash *h, const char *key, const char *new_key) {
        tld_strbuf* tmp = NULL;
        TLD__ASSERT(h != NULL, "No hash");
        TLD__ASSERT(key != NULL, "No key");
        TLD__ASSERT(new_key != NULL, "No new key");

        unsigned int index = tld__hash_fnv1a(key, h->table_size);
        tld_hash_entry* entry = h->table[index];

        while (entry) {
                if (strcmp(TLD_STR(entry->key), key) == 0) {
                        if(strcmp(key, new_key) == 0){
                                return TLD_OK;
                        }
                        TLD__RUN(tld_strbuf_alloc(&tmp, 64));
                        TLD__RUN(tld_strbuf_copy(tmp, entry->value));
                        /* Add the new key first so a failure leaves the old
                           entry in place, then remove the old key. */
                        TLD__RUN(tld_hash_add(&h, new_key, TLD_STR(tmp)));
                        TLD__RUN(tld_hash_del(h, key));
                        tld_strbuf_free(tmp);
                        return TLD_OK;
                }
                entry = entry->next;
        }

        return TLD_FAIL;
ERROR:
        tld_strbuf_free(tmp);
        return TLD_FAIL;
}

int tld_hash_iter_init(tld_hash *h)
{
        TLD__ASSERT(h != NULL, "No Map");
        h->cur_index = 0;
        h->cur_entry = NULL;
        while(h->cur_index < h->table_size && h->table[h->cur_index] == NULL){
                h->cur_index++;
        }

        /* Set current_entry to the first non-null entry if found. */
        if(h->cur_index < h->table_size){
                h->cur_entry = h->table[h->cur_index];
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_hash_iter_next(tld_hash* h, const char **key, const char **value)
{
        TLD__ASSERT(h != NULL, "Iterator is NULL");
        TLD__ASSERT(key != NULL, "Key pointer is NULL");
        TLD__ASSERT(value != NULL, "Value pointer is NULL");

        /* If there is no current entry, return 0 (no more entries). */
        if (h->cur_entry == NULL) {
                return TLD_FAIL;
        }

        *key = TLD_STR(h->cur_entry->key);
        *value = TLD_STR(h->cur_entry->value);

        /* Move to the next entry in the current linked list. */
        h->cur_entry = h->cur_entry->next;

        /* If the current entry is NULL, move to the next index in the table. */
        while(h->cur_entry == NULL && h->cur_index + 1 < h->table_size){
                h->cur_index++;
                h->cur_entry = h->table[h->cur_index];
        }

        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

#undef LOAD_FACTOR_THRESHOLD
