#include "tld-string.h"

#include "../core/tld-core.h"
#include "../alloc/tld-alloc.h"
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static int tld__strbuf_resize(tld_strbuf *b, int new_size);
static int tld__strbuf_ensure_size(tld_strbuf *b, size_t size);
static ptrdiff_t tld__strbuf_offset(const tld_strbuf *b, const char *p);

int tld_strbuf_alloc(tld_strbuf **buffer, int size)
{
        tld_strbuf* b = NULL;
        TLD__ASSERT(buffer != NULL, "No output pointer");
        TLD__ASSERT(size >= 0, "Negative buffer size: %d", size);
        TLD__MMALLOC(b,sizeof(tld_strbuf));
        if(size == 0){
                size = 1024;
        }
        b->alloc_len = size;
        b->len = 0;
        b->str = NULL;
        TLD__RUN(tld_galloc(&b->str, b->alloc_len));
        b->str[0] = 0;

        *buffer = b;
        return TLD_OK;
ERROR:
        tld_strbuf_free(b);
        return TLD_FAIL;
}

void tld_strbuf_free(tld_strbuf *b)
{
        if(b){
                if(b->str){
                        tld_gfree(b->str);
                }
                TLD__MFREE(b);
        }
}

int tld_strbuf_clear(tld_strbuf *b)
{
        TLD__ASSERT(b != NULL,"No buffer");
        b->len = 0;
        b->str[b->len] = 0;

        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld__strbuf_resize(tld_strbuf *b, int new_size)
{
        uint8_t* tmp = NULL;
        if (new_size > b->alloc_len){
                TLD__RUN(tld_galloc(&tmp , new_size));
                memcpy(tmp,b->str,b->len);
                tmp[b->len] = 0;

                tld_gfree(b->str);
                b->str = tmp;
                b->alloc_len = new_size;
        }
        return TLD_OK;
ERROR:
        if(tmp){
                tld_gfree(tmp);
        }
        return TLD_FAIL;
}

/* Make room for size more bytes and the NUL. Sizes are size_t so nothing wraps; a
   buffer cannot grow past INT32_MAX bytes (len and alloc_len are int32_t). */
int tld__strbuf_ensure_size(tld_strbuf *b, size_t size)
{
        TLD__ASSERT(b->len >= 0 && size <= (size_t)INT32_MAX - (size_t)b->len - 1,
               "String buffer would exceed %d bytes", INT32_MAX);
        size_t need = (size_t)b->len + size + 1;
        if(need > (size_t)b->alloc_len){
                size_t grow = (size_t)b->alloc_len * 2;
                if(grow < need){
                        grow = need;
                }
                if(grow > (size_t)INT32_MAX){
                        grow = (size_t)INT32_MAX;
                }
                TLD__RUN(tld__strbuf_resize(b, (int)grow));
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* The offset of p in b's bytes, or -1 when p points elsewhere. Text passed to an
   append can come from the buffer itself (TLD_STR(b)), and growing the buffer moves
   it, so callers re-derive the pointer from the offset after growing. */
ptrdiff_t tld__strbuf_offset(const tld_strbuf *b, const char *p)
{
        uintptr_t start = (uintptr_t) b->str;
        uintptr_t q = (uintptr_t) p;
        if(q >= start && q < start + (uintptr_t) b->alloc_len){
                return (ptrdiff_t) (q - start);
        }
        return -1;
}

int tld_strbuf_copy(tld_strbuf *t, tld_strbuf *s)
{
        TLD__ASSERT(t != NULL, "No buffer");
        TLD__ASSERT(s != NULL, "No buffer");
        if(t == s){
                return TLD_OK;
        }
        /* room for s->len bytes in total; t is unchanged if this fails */
        TLD__RUN(tld__strbuf_ensure_size(t, s->len > t->len ? (size_t)(s->len - t->len) : 0));

        memcpy(t->str, s->str, s->len);
        t->len = s->len;
        t->str[t->len] = 0;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_strbuf_append(tld_strbuf *b, const char *content)
{
        TLD__ASSERT(content != NULL, "No text");
        return tld_strbuf_append_n(b, content, strlen(content));
ERROR:
        return TLD_FAIL;
}

int tld_strbuf_append_n(tld_strbuf *b, const char *s, size_t n)
{
        ptrdiff_t off = 0;
        TLD__ASSERT(b != NULL, "No buffer");
        TLD__ASSERT(s != NULL || n == 0, "No text");
        off = tld__strbuf_offset(b, s);

        TLD__RUN(tld__strbuf_ensure_size(b, n));
        if(off >= 0){
                s = TLD_STR(b) + off;
        }
        if(n){
                memmove(b->str + b->len, s, n);
        }
        b->len += (int32_t)n;
        b->str[b->len] = 0;

        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_strbuf_append_char(tld_strbuf *b, char c)
{
        TLD__ASSERT(b != NULL, "No buffer");
        TLD__RUN(tld__strbuf_ensure_size(b, 1));
        b->str[b->len] = c;
        b->len++;
        b->str[b->len] = 0;

        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int tld_strbuf_prepend(tld_strbuf *b, const char *content)
{
        size_t size = 0;
        ptrdiff_t off = 0;
        TLD__ASSERT(b != NULL, "No buffer");
        TLD__ASSERT(content != NULL, "No text");
        size = strlen(content);
        off = tld__strbuf_offset(b, content);

        TLD__RUN(tld__strbuf_ensure_size(b, size));
        memmove(b->str + size, b->str, b->len);
        if(off >= 0){
                /* the text came from b and has just moved size bytes right */
                content = TLD_STR(b) + off + size;
        }
        memmove(b->str, content, size);
        b->len += (int32_t)size;
        b->str[b->len] = 0;
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}
