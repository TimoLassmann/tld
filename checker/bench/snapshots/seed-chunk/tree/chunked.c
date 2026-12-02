/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d */
#include "chunked.h"

#include <string.h>

enum { SIZE, SIZE_EXT, SIZE_LF, DATA, DATA_CR, DATA_LF, LAST_CR, LAST_LF, DONE };

void chunked_init(struct chunked *d, char *out, uint32_t cap)
{
        d->out = out;
        d->cap = cap;
        d->len = 0;
        d->left = 0;
        d->state = SIZE;
}

static int hexval(char c)
{
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
}

/* A chunk of size bytes is announced: check it fits after what is already decoded. */
static int chunk_fits(const struct chunked *d, uint32_t size)
{
        return d->len + size <= d->cap;
}

int chunked_feed(struct chunked *d, const char *in, size_t n)
{
        size_t i = 0;
        while (i < n) {
                char c = in[i];
                switch (d->state) {
                case SIZE: {
                        int v = hexval(c);
                        if (v >= 0) {
                                if (d->left > (UINT32_MAX >> 4)) return CHUNKED_ERROR;
                                d->left = (d->left << 4) | (uint32_t)v;
                        } else if (c == ';') {
                                d->state = SIZE_EXT;
                        } else if (c == '\r') {
                                d->state = SIZE_LF;
                        } else {
                                return CHUNKED_ERROR;
                        }
                        i++;
                        break;
                }
                case SIZE_EXT:
                        if (c == '\r') d->state = SIZE_LF;
                        i++;
                        break;
                case SIZE_LF:
                        if (c != '\n') return CHUNKED_ERROR;
                        i++;
                        if (d->left == 0) {
                                d->state = LAST_CR;
                        } else if (!chunk_fits(d, d->left)) {
                                return CHUNKED_ERROR;
                        } else {
                                d->state = DATA;
                        }
                        break;
                case DATA: {
                        size_t k = n - i < d->left ? n - i : d->left;
                        memcpy(d->out + d->len, in + i, k);
                        d->len += (uint32_t)k;
                        d->left -= (uint32_t)k;
                        i += k;
                        if (d->left == 0) d->state = DATA_CR;
                        break;
                }
                case DATA_CR:
                        if (c != '\r') return CHUNKED_ERROR;
                        d->state = DATA_LF;
                        i++;
                        break;
                case DATA_LF:
                        if (c != '\n') return CHUNKED_ERROR;
                        d->state = SIZE;
                        i++;
                        break;
                case LAST_CR:
                        if (c != '\r') return CHUNKED_ERROR;
                        d->state = LAST_LF;
                        i++;
                        break;
                case LAST_LF:
                        if (c != '\n') return CHUNKED_ERROR;
                        d->state = DONE;
                        i++;
                        break;
                case DONE:
                        return CHUNKED_ERROR; /* bytes after the end */
                }
        }
        return d->state == DONE ? CHUNKED_DONE : CHUNKED_OK;
}
