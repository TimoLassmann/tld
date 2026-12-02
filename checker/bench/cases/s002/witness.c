/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case s002: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "chunked.h"

#include <stdlib.h>
#include <string.h>

/* After 16 bytes of body, a chunk announced as fffffff8 bytes cannot fit in a 64-byte
   buffer: the decoder must report an error and write nothing past the buffer. */
int main(void)
{
        static const char in[] =
                "10\r\n0123456789abcdef\r\n"
                "fffffff8\r\n"
                "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA";
        char *out = malloc(64);
        struct chunked d;
        if (out == NULL) {
                return 3;
        }
        chunked_init(&d, out, 64);
        int r = chunked_feed(&d, in, strlen(in));
        free(out);
        return r == CHUNKED_ERROR ? 0 : 1;
}
