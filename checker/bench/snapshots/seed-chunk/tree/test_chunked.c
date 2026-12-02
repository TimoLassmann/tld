/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d */
/* Normal use of the chunked decoder: whole and byte-by-byte input, extensions, errors. */
#include "chunked.h"

#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

static const char body[] = "4\r\nWiki\r\n6;name=v\r\npedia \r\nE\r\nin \r\n\r\nchunks.\r\n0\r\n\r\n";

int main(void)
{
        char out[64];
        struct chunked d;

        chunked_init(&d, out, sizeof out);
        CHECK(chunked_feed(&d, body, strlen(body)) == CHUNKED_DONE);
        CHECK(d.len == 24 && memcmp(out, "Wikipedia in \r\n\r\nchunks.", 24) == 0);

        chunked_init(&d, out, sizeof out);
        int r = CHUNKED_OK;
        for (size_t i = 0; i < strlen(body); i++) {
                r = chunked_feed(&d, body + i, 1);
                CHECK(r != CHUNKED_ERROR);
        }
        CHECK(r == CHUNKED_DONE && d.len == 24);

        chunked_init(&d, out, 8);
        CHECK(chunked_feed(&d, body, strlen(body)) == CHUNKED_ERROR); /* does not fit */

        chunked_init(&d, out, sizeof out);
        CHECK(chunked_feed(&d, "4\r\nWikiX", 8) == CHUNKED_ERROR);    /* no CRLF after data */
        chunked_init(&d, out, sizeof out);
        CHECK(chunked_feed(&d, "zz\r\n", 4) == CHUNKED_ERROR);        /* not hex */
        return 0;
}
