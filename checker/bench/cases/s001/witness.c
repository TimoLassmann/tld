/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case s001: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "textbuf.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* Grow a buffer towards INT_MAX bytes in 256 MiB pieces. The append that would pass
   INT_MAX must fail and leave the buffer unchanged (about 2.3 GB of memory). */
int main(void)
{
        const int piece = 1 << 28;
        char *p = malloc((size_t)piece);
        struct textbuf *b = NULL;
        if (p == NULL || textbuf_alloc(&b) != TEXTBUF_OK) {
                return 3;
        }
        memset(p, 'a', (size_t)piece);
        while (b->len <= INT_MAX - 1 - piece) {
                if (textbuf_append_n(b, p, piece) != TEXTBUF_OK) {
                        return 3; /* out of memory on this machine: not a verdict */
                }
        }
        int len = b->len;
        int r = textbuf_append_n(b, p, piece);
        int bad = r != TEXTBUF_FAIL || b->len != len || b->str[len] != '\0';
        textbuf_free(b);
        free(p);
        return bad;
}
