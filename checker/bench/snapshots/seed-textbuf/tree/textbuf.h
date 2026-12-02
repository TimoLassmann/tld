/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d */
#ifndef TEXTBUF_H
#define TEXTBUF_H

/* A growing, NUL-terminated text buffer.

   The fields are public so that callers can read the text and its length without a
   function call; only the functions below change them. str always holds len bytes of
   text followed by a NUL, in a block of alloc bytes. */
struct textbuf {
        char *str;
        int len;
        int alloc;
};

#define TEXTBUF_OK 0
#define TEXTBUF_FAIL 1

/* A new, empty buffer in *out. TEXTBUF_FAIL when out of memory. */
int textbuf_alloc(struct textbuf **out);

/* Append the n bytes at s (which need not be NUL-terminated) to the buffer, growing it
   as needed. TEXTBUF_FAIL when the buffer cannot hold the result; the buffer is then
   unchanged. */
int textbuf_append_n(struct textbuf *b, const char *s, int n);

/* Append the NUL-terminated string s. Same result as textbuf_append_n. */
int textbuf_append(struct textbuf *b, const char *s);

/* Append one character. Same result as textbuf_append_n. */
int textbuf_putc(struct textbuf *b, char c);

/* Remove the text, keep the memory. */
void textbuf_clear(struct textbuf *b);

/* Free the buffer and its text. Accepts NULL. */
void textbuf_free(struct textbuf *b);

#endif
