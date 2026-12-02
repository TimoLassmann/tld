/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d */
#ifndef CHUNKED_H
#define CHUNKED_H

#include <stddef.h>
#include <stdint.h>

/* Decoder for HTTP/1.1 chunked transfer coding (RFC 9112, section 7.1) into a buffer
   of fixed capacity. Input may arrive in pieces of any size. Chunk extensions are
   skipped; trailer fields are not supported (the body must end with "0\r\n\r\n"). */

#define CHUNKED_OK 0       /* input consumed; more may follow */
#define CHUNKED_DONE 1     /* the last chunk has been read */
#define CHUNKED_ERROR -1   /* malformed input, or the body does not fit in the buffer */

struct chunked {
        char *out;         /* decoded body */
        uint32_t cap;      /* capacity of out */
        uint32_t len;      /* bytes of body decoded so far */
        uint32_t left;     /* bytes left in the current chunk */
        int state;
};

/* Start decoding into out, which holds cap bytes. */
void chunked_init(struct chunked *d, char *out, uint32_t cap);

/* Decode n more bytes of input. CHUNKED_ERROR when the input is malformed or the
   decoded body would exceed cap; nothing is written past out + cap. */
int chunked_feed(struct chunked *d, const char *in, size_t n);

#endif
