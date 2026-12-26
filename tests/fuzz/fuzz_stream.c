/* A streamed reply (ai_opts.on_text) through the whole client path. The first two bytes of the
 * input choose the call and how the reads are cut, the rest is what the server sends as its
 * reply to POST /api/chat; other requests get a proper answer. Whatever the bytes are:
 *   - a piece is never NULL or empty, and none comes after one that cancelled;
 *   - a success returns the pieces joined, a cancel is AI_ECANCEL, a failure has a status;
 *   - read whole or cut anywhere, the reply gives the same pieces, status and text. */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
static size_t most; /* the most bytes one read of the client gives, 0: no limit */
static ssize_t cut_recv(int fd, void *b, size_t n, int flags) {
        return recv(fd, b, most && n > most ? most : n, flags);
}
#define recv(fd, b, n, flags) cut_recv(fd, b, n, flags)
#define TLD_IMPLEMENTATION
#include "tld.h"
#undef recv
#define ARGS(X) X(str, city, "")
AI_STRUCT(fz, ARGS)
static int lfd = -1;
static const uint8_t *rep; static size_t repn;
static pthread_mutex_t busy = PTHREAD_MUTEX_INITIALIZER; /* held while the server uses rep */
static void put(int c, const void *p, size_t n) {
        const char *s = p;
        while (n) { ssize_t k = send(c, s, n, MSG_NOSIGNAL); if (k <= 0) return; s += k; n -= (size_t)k; }
}
static void answer(int c) {
        static const char tags[] = "{\"models\":[{\"name\":\"inkling-2-mini:latest\",\"digest\":\"sha256:0\"}]}";
        static char buf[65536]; size_t got = 0;
        struct timeval tv = {2, 0}; setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        for (;;) {                                  /* read the request: headers + Content-Length body */
                ssize_t k = recv(c, buf + got, sizeof buf - 1 - got, 0);
                if (k <= 0) break;
                got += (size_t)k; buf[got] = 0;
                char *e = strstr(buf, "\r\n\r\n");
                if (e) { char *cl = strcasestr(buf, "content-length:"); long L = cl ? atol(cl + 15) : 0;
                         if ((size_t)(e + 4 - buf) + (size_t)L <= got) break; }
        }
        if (!strncmp(buf, "GET", 3)) {              /* no length: the reply ends with the connection */
                put(c, "HTTP/1.1 200 OK\r\n\r\n", 19); put(c, tags, sizeof tags - 1);
        } else put(c, rep, repn);
        close(c);
}
static void *serve(void *a) {
        (void)a;
        for (;;) { int c = accept(lfd, NULL, NULL); if (c < 0) continue;
                   pthread_mutex_lock(&busy); answer(c); pthread_mutex_unlock(&busy); }
        return NULL;
}
int LLVMFuzzerInitialize(int *argc, char ***argv) {
        (void)argc; (void)argv;
        struct sockaddr_in a = {0}; socklen_t al = sizeof a; pthread_t t;
        a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        lfd = socket(AF_INET, SOCK_STREAM, 0);
        if (lfd < 0 || bind(lfd, (struct sockaddr *)&a, sizeof a) || listen(lfd, 16) ||
            getsockname(lfd, (struct sockaddr *)&a, &al) || pthread_create(&t, NULL, serve, NULL)) abort();
        pthread_detach(t);
        char host[64]; snprintf(host, sizeof host, "http://127.0.0.1:%d", ntohs(a.sin_port));
        setenv("TLD_AI_HOST", host, 1); setenv("TLD_AI_TIMEOUT", "5", 1); setenv("TLD_AI_DB", "off", 1);
        setenv("TLD_VERBOSE", "0", 1);
        return 0;
}
struct got { char *text; size_t len; int n, stop, st; };
static int on_text(void *arg, const char *piece) {
        struct got *g = arg;
        if (!piece || !*piece || (g->stop && g->n >= g->stop)) abort();
        size_t k = strlen(piece);
        if (!(g->text = realloc(g->text, g->len + k + 1))) abort();
        memcpy(g->text + g->len, piece, k + 1);
        g->len += k;
        return ++g->n == g->stop;
}
static struct got call(int chat, int stop, size_t cut) {
        struct got g = {.stop = stop};
        const ai_opts o = {.on_text = on_text, .on_text_arg = &g, .max_retries = AI_I(0)};
        const char *r;
        most = cut;
        if (chat) {
                ai_chat *c = ai_chat_new(&o);
                if (!c || ai_chat_tool(c, "fz", "", fz) != TLD_OK || ai_chat_user(c, "hi") != TLD_OK) abort();
                r = ai_chat_run(c);
                g.st = ai_status();
                if (ai_chat_len(c) != (r ? 2 : 1) || (!r && ai_chat_calls(c))) abort();
                ai_chat_free(c);
        } else {
                r = ai_text_with(&o, "hi");
                g.st = ai_status();
        }
        if ((r != NULL) != (g.st == AI_OK) || (!r && !ai_error()[0])) abort();
        if (r && strcmp(r, g.text ? g.text : "")) abort();
        if ((g.st == AI_ECANCEL) != (stop && g.n == stop)) abort();
        ai__idle_close(0);
        ai_reset();
        /* the client may have hung up before the server had sent everything */
        pthread_mutex_lock(&busy); pthread_mutex_unlock(&busy);
        return g;
}
/* Do the status line and every Content-Length line hold a number? Without one tld.h reads on into
 * what has arrived after the line (whole replies too), so the outcome depends on the cuts. */
static int has_numbers(void) {
        size_t i = 8; /* after HTTP/1.1 */
        while (i < repn && rep[i] == ' ') i++;
        if (i >= repn || !isdigit(rep[i])) return 0;
        for (; i + 15 < repn; i++) {
                if (strncasecmp((const char *)rep + i, "content-length:", 15)) continue;
                for (i += 15; i < repn && rep[i] == ' '; i++) {}
                if (i >= repn || !isdigit(rep[i])) return 0;
        }
        return 1;
}
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n) {
        if (n < 2 || n > 1 << 14) return 0;
        int chat = d[0] & 1, stop = d[0] >> 1 & 3;
        size_t cut = 1 + d[1] % 64;
        rep = d + 2; repn = n - 2;
        struct got a = call(chat, stop, 0), b = call(chat, stop, cut);
        /* thousands of connections a second can use up the ports: no connection, no comparison */
        if (a.st == AI_ENOSERVER || b.st == AI_ENOSERVER) goto out;
        /* a NUL byte fails the read it is in, and with it what came before in the same read */
        if (!memchr(rep, 0, repn) && has_numbers() &&
            (a.st != b.st || a.n != b.n || a.len != b.len || (a.len && memcmp(a.text, b.text, a.len)))) abort();
out:
        free(a.text); free(b.text);
        return 0;
}
