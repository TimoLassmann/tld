/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d */
#include "textbuf.h"

#include <stdlib.h>
#include <string.h>

#define TEXTBUF_START 64

int textbuf_alloc(struct textbuf **out)
{
        struct textbuf *b = malloc(sizeof *b);
        if (b == NULL) {
                return TEXTBUF_FAIL;
        }
        b->str = malloc(TEXTBUF_START);
        if (b->str == NULL) {
                free(b);
                return TEXTBUF_FAIL;
        }
        b->str[0] = '\0';
        b->len = 0;
        b->alloc = TEXTBUF_START;
        *out = b;
        return TEXTBUF_OK;
}

/* Make room for add more bytes of text plus the NUL. */
static int textbuf_reserve(struct textbuf *b, int add)
{
        int need = b->len + add + 1;
        if (need <= b->alloc) {
                return TEXTBUF_OK;
        }
        int alloc = b->alloc;
        while (alloc < need) {
                alloc = alloc < (1 << 29) ? alloc * 2 : need;
        }
        char *t = realloc(b->str, (size_t)alloc);
        if (t == NULL) {
                return TEXTBUF_FAIL;
        }
        b->str = t;
        b->alloc = alloc;
        return TEXTBUF_OK;
}

int textbuf_append_n(struct textbuf *b, const char *s, int n)
{
        if (n < 0) {
                return TEXTBUF_FAIL;
        }
        if (textbuf_reserve(b, n) != TEXTBUF_OK) {
                return TEXTBUF_FAIL;
        }
        memcpy(b->str + b->len, s, (size_t)n);
        b->len += n;
        b->str[b->len] = '\0';
        return TEXTBUF_OK;
}

int textbuf_append(struct textbuf *b, const char *s)
{
        size_t n = strlen(s);
        if (n > (size_t)0x7fffffff) {
                return TEXTBUF_FAIL;
        }
        return textbuf_append_n(b, s, (int)n);
}

int textbuf_putc(struct textbuf *b, char c)
{
        return textbuf_append_n(b, &c, 1);
}

void textbuf_clear(struct textbuf *b)
{
        b->len = 0;
        b->str[0] = '\0';
}

void textbuf_free(struct textbuf *b)
{
        if (b == NULL) {
                return;
        }
        free(b->str);
        free(b);
}
