/* tests/ai/conn.c - connections that are kept open between requests.
 *
 * Runs its own server on a free port of 127.0.0.1, one thread per connection, which counts
 * connections and embedding requests and answers the next one as `script` says: whole,
 * cut in the middle, not at all, and so on. It needs no other server and never asks one. */
#define TLD_IMPLEMENTATION
#include "tld.h"
#include "test.h"
#include "status_name.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>

enum reply {
    WHOLE,       /* Content-Length, the connection stays open */
    CHUNKED,     /* in chunks, in two writes */
    TRAILERS,    /* in chunks, with a trailer after the last one */
    ERROR_500,   /* a whole reply with status 500 */
    SAYS_CLOSE,  /* "Connection: close", but the server leaves it open */
    HTTP_1_0,    /* an HTTP/1.0 reply with Content-Length, left open */
    TOO_LONG,    /* more bytes than Content-Length says */
    UNTIL_CLOSE, /* no length: the body ends when the server closes */
    THEN_CLOSES, /* whole, then the server closes without saying so */
    /* no whole reply; the server closes */
    NOTHING,     /* after reading the request */
    ONE_BYTE,
    CUT,         /* in the middle of the body */
    CUT_CHUNK,
    BAD_CHUNK,   /* not a chunk size; left open */
    SILENT       /* no reply, left open */
};

struct server {
    int fd;
    char host[64];
    atomic_int conns, posts;
    atomic_int script; /* the reply to the next embedding request only, then WHOLE */
    atomic_int style;  /* what WHOLE means: WHOLE or CHUNKED */
};

static int bad;

static void expect(int cond, const char *what) {
    printf("%s  %s", cond ? "ok  " : "BAD ", what);
    if (!cond) printf("  [status %s: %s]", status_name(ai_status()), ai_error());
    printf("\n");
    if (!cond) bad = 1;
}

static void put(int c, const char *s) {
    size_t n = strlen(s);
    while (n > 0) {
        ssize_t k = send(c, s, n, MSG_NOSIGNAL);
        if (k <= 0) return;
        s += k;
        n -= (size_t)k;
    }
}

static void nap(int ms) { nanosleep(&(struct timespec){ms / 1000, ms % 1000 * 1000000L}, NULL); }

/* Send body as r says; 0 when the server is to close the connection. */
static int respond(int c, enum reply r, const char *body) {
    char out[2048];
    int n = (int)strlen(body), half = n / 2;
    const char *head = r == HTTP_1_0 ? "HTTP/1.0 200 OK" : r == ERROR_500 ? "HTTP/1.1 500 Oops" : "HTTP/1.1 200 OK";
    switch (r) {
    case CHUNKED:
    case TRAILERS:
    case CUT_CHUNK:
        snprintf(out, sizeof out, "%s\r\nTransfer-Encoding: chunked\r\n\r\n%x\r\n%.*s\r\n%x;e=1\r\n", head, half, half, body,
                 n - half);
        put(c, out);
        if (r == CUT_CHUNK) return 0;
        nap(1);
        snprintf(out, sizeof out, "%s\r\n0\r\n%s\r\n", body + half, r == TRAILERS ? "X-Sum: 1\r\nX-More: 2\r\n" : "");
        put(c, out);
        return 1;
    case BAD_CHUNK:
        put(c, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nzz\r\n");
        return 1;
    case UNTIL_CLOSE:
        snprintf(out, sizeof out, "%s\r\n\r\n%s", head, body);
        put(c, out);
        return 0;
    case NOTHING:
        return 0;
    case ONE_BYTE:
        put(c, "H");
        return 0;
    case SILENT:
        return 1;
    default:
        snprintf(out, sizeof out, "%s\r\n%sContent-Length: %d\r\n\r\n%.*s%s", head,
                 r == SAYS_CLOSE ? "Connection: close\r\n" : "", n, r == CUT ? half : n, body, r == TOO_LONG ? "junk" : "");
        put(c, out);
        return r != CUT && r != THEN_CLOSES;
    }
}

struct client {
    struct server *s;
    int c;
};

/* The requests of one connection. An embedding of "text N" is [N, 1]. */
static void *serve_one(void *arg) {
    struct client cl = *(struct client *)arg;
    struct server *s = cl.s;
    static const char tags[] = "{\"models\":[{\"name\":\"embeddinggemma-2:latest\",\"digest\":\"sha256:c\"}]}";
    char buf[8192], body[256];
    free(arg);
    for (int open = 1; open;) {
        size_t got = 0, want = 0;
        while (!want || got < want) {
            ssize_t k = recv(cl.c, buf + got, sizeof buf - 1 - got, 0);
            if (k <= 0) goto done;
            got += (size_t)k;
            buf[got] = 0;
            const char *e = strstr(buf, "\r\n\r\n"), *l = strstr(buf, "Content-Length: ");
            if (e) want = (size_t)(e + 4 - buf) + (l && l < e ? (size_t)atol(l + 16) : 0);
        }
        if (strncmp(buf, "POST /api/embed ", 16)) {
            open = respond(cl.c, WHOLE, strncmp(buf, "GET /api/tags ", 14) ? "{\"version\":\"0\"}" : tags);
            continue;
        }
        atomic_fetch_add(&s->posts, 1);
        const char *t = strstr(buf, "\"text ");
        enum reply r = (enum reply)atomic_exchange(&s->script, WHOLE);
        snprintf(body, sizeof body, r == ERROR_500 ? "{\"error\":\"boom %d\"}" : "{\"embeddings\":[[%d,1]]}",
                 t ? atoi(t + 6) : -1);
        open = respond(cl.c, r == WHOLE ? (enum reply)atomic_load(&s->style) : r, body);
    }
done:
    close(cl.c);
    return NULL;
}

static void *serve(void *arg) {
    struct server *s = arg;
    for (;;) {
        int c = accept(s->fd, NULL, NULL);
        if (c < 0) continue;
        int on = 1; /* a reply in two writes must not wait 40 ms for a delayed ACK */
        setsockopt(c, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
        atomic_fetch_add(&s->conns, 1);
        struct client *cl = malloc(sizeof *cl);
        pthread_t t;
        if (!cl) abort();
        *cl = (struct client){s, c};
        if (pthread_create(&t, NULL, serve_one, cl)) abort();
        pthread_detach(t);
    }
    return NULL;
}

static void start(struct server *s) {
    struct sockaddr_in a;
    socklen_t al = sizeof a;
    pthread_t t;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    s->fd = socket(AF_INET, SOCK_STREAM, 0);
    if (s->fd < 0 || bind(s->fd, (struct sockaddr *)&a, sizeof a) || listen(s->fd, 64) ||
        getsockname(s->fd, (struct sockaddr *)&a, &al) || pthread_create(&t, NULL, serve, s)) {
        perror("conn: server");
        exit(1);
    }
    pthread_detach(t);
    snprintf(s->host, sizeof s->host, "http://127.0.0.1:%d", ntohs(a.sin_port));
}

static int embed(int n) { /* 1 when the reply is the one to this request */
    char t[32];
    snprintf(t, sizeof t, "text %d", n);
    ai_vec v = ai_embed(t);
    return v.x && v.dim == 2 && v.x[0] == (float)n;
}

static struct server A, B;

/* One request answered as r says, on a kept connection (reused) or a new one: does it
 * succeed (else AI_EHTTP), how often does the server get it, how many connections does it
 * open, and does the next request need a new one? */
static void one(const char *what, enum reply r, int reused, int ok, int sent, int opened, int next_opened) {
    char name[160];
    ai__idle_close(0);
    if (reused && !embed(1)) bad = 1;
    int p = A.posts, c = A.conns;
    A.script = (int)r;
    int got = embed(2);
    snprintf(name, sizeof name, "%s, %s connection", what, reused ? "kept" : "new");
    expect(got == ok && (ok || ai_status() == AI_EHTTP) && A.posts - p == sent && A.conns - c == opened, name);
    if (r == THEN_CLOSES) nap(20);
    c = A.conns;
    snprintf(name, sizeof name, "%s, the request after it", what);
    expect(embed(3) && A.conns - c == next_opened, name);
}

static atomic_int job_fail;

static void job(int i, void *ctx) {
    (void)ctx;
    if (!embed(i)) atomic_store(&job_fail, 1);
}

static void many(const char *what) {
    char name[96];
    struct timespec t0, t1;
    ai__idle_close(0);
    int c = A.conns, ok = 1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int i = 0; i < 1000 && ok; i++) ok = embed(i);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    ai_reset();
    snprintf(name, sizeof name, "1000 requests in a row, %s: one connection", what);
    expect(ok && A.conns - c == 1, name);
    printf("      %.2f s\n", (double)(t1.tv_sec - t0.tv_sec) + (double)(t1.tv_nsec - t0.tv_nsec) / 1e9);
    ai__idle_close(0);
    c = A.conns;
    ai_parallel(1000, 8, job, NULL);
    snprintf(name, sizeof name, "1000 requests on 8 threads, %s: at most 8 connections, each its own reply", what);
    expect(!job_fail && A.conns - c <= 8, name);
    ai_reset();
}

int main(int argc, char **argv) {
    test_init_keep(&argc, argv, "", "Connections kept open between requests, against a scripted server of its own.");
    static const char *const vars[] = {"TLD_AI_HOST",    "TLD_AI_DB",    "TLD_AI_EMBEDDER", "TLD_AI_NUM_CTX",
                                       "TLD_AI_TIMEOUT", "TLD_AI_FRESH"};
    for (size_t i = 0; i < sizeof vars / sizeof vars[0]; i++) unsetenv(vars[i]);
    start(&A);
    start(&B);
    if (ai_defaults(AI_CONFIG(.host = A.host)) != TLD_OK || !embed(0)) {
        expect(0, "the first request");
        return 1;
    }
    many("Content-Length");
    A.style = CHUNKED;
    many("chunked");
    A.style = WHOLE;

    /*                                                      sent, opened, opened by the next */
    one("a whole reply", WHOLE, 1, 1, 1, 0, 0);
    one("chunks", CHUNKED, 1, 1, 1, 0, 0);
    one("chunks with trailers", TRAILERS, 1, 1, 1, 0, 0);
    one("a whole reply with status 500", ERROR_500, 1, 0, 1, 0, 0);
    one("Connection: close", SAYS_CLOSE, 1, 1, 1, 0, 1);
    one("an HTTP/1.0 reply", HTTP_1_0, 1, 1, 1, 0, 1);
    one("bytes after the reply", TOO_LONG, 1, 1, 1, 0, 1);
    one("a reply that ends with the connection", UNTIL_CLOSE, 1, 1, 1, 0, 1);
    one("the server closes an idle connection", THEN_CLOSES, 1, 1, 1, 0, 1);
    one("closed without a reply: sent once more", NOTHING, 1, 1, 2, 1, 0);
    one("closed without a reply: not sent again", NOTHING, 0, 0, 1, 1, 1);
    one("closed after one byte: not sent again", ONE_BYTE, 1, 0, 1, 0, 1);
    one("cut in the middle: not sent again", CUT, 1, 0, 1, 0, 1);
    one("cut in the middle: not sent again", CUT, 0, 0, 1, 1, 1);
    one("cut in a chunk: not sent again", CUT_CHUNK, 1, 0, 1, 0, 1);
    one("a malformed chunk", BAD_CHUNK, 1, 0, 1, 0, 1);

    expect(ai_defaults(AI_CONFIG(.host = A.host, .timeout = AI_I(1))) == TLD_OK, "timeout 1 s");
    double t0 = ai__now();
    one("no reply in time: not sent again", SILENT, 1, 0, 1, 0, 1);
    expect(ai__now() - t0 < 1.9, "the timeout is not doubled");
    expect(ai_defaults(AI_CONFIG(.host = A.host)) == TLD_OK, "the default timeout");

    expect(ai__idle && fcntl(ai__idle->fd, F_GETFD) & FD_CLOEXEC, "a kept connection is close-on-exec");
    int c = A.conns;
    ai__idle->since -= 60; /* as if a minute had passed */
    expect(embed(4) && A.conns - c == 1 && ai__idle && !ai__idle->next, "one idle for too long is closed, not used");

    expect(ai_defaults(AI_CONFIG(.host = B.host)) == TLD_OK && embed(5) && embed(6) && B.conns == 1,
           "another host has its own connection");
    c = A.conns;
    expect(ai_defaults(AI_CONFIG(.host = A.host)) == TLD_OK && embed(7) && A.conns == c, "the first host's was kept");

    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) _exit(embed(8) && embed(9) ? 0 : 1);
    int st = -1;
    expect(pid > 0 && waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0 && A.conns - c == 1,
           "a child opens its own connection");
    expect(embed(10) && A.conns - c == 1, "the parent goes on with its own");
    return bad;
}
