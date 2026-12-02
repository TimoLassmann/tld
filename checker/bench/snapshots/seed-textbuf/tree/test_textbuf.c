/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d */
/* Normal use of textbuf: build text from pieces, grow past the first block, clear. */
#include "textbuf.h"

#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

int main(void)
{
        struct textbuf *b = NULL;
        CHECK(textbuf_alloc(&b) == TEXTBUF_OK);
        CHECK(b->len == 0 && strcmp(b->str, "") == 0);
        CHECK(textbuf_append(b, "hello") == TEXTBUF_OK);
        CHECK(textbuf_putc(b, ',') == TEXTBUF_OK);
        CHECK(textbuf_append_n(b, " world!!!", 6) == TEXTBUF_OK);
        CHECK(strcmp(b->str, "hello, world") == 0 && b->len == 12);
        for (int i = 0; i < 1000; i++) {
                CHECK(textbuf_append(b, "0123456789") == TEXTBUF_OK);
        }
        CHECK(b->len == 12 + 10000 && b->alloc > b->len);
        CHECK(b->str[b->len] == '\0' && b->str[b->len - 1] == '9');
        CHECK(textbuf_append_n(b, "x", -1) == TEXTBUF_FAIL);
        textbuf_clear(b);
        CHECK(b->len == 0 && b->str[0] == '\0');
        CHECK(textbuf_append(b, "again") == TEXTBUF_OK && strcmp(b->str, "again") == 0);
        textbuf_free(b);
        textbuf_free(NULL);
        return 0;
}
