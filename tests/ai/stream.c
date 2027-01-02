/* tests/ai/stream.c [GROUP...] - replies delivered while the model writes them (ai_opts.on_text).
 *
 * Every check names the rule it is about:
 *   R1 where on_text works        R2 the pieces              R3 delivered at once
 *   R4 the request                R5 the lines on the wire   R6 the joined reply
 *   R7 errors                     R8 cancelling              R9 retries
 *   R10 the cache                 R11 ai_config.send         R12 threads
 *   R13 memory and time           R14 nothing else changes
 *
 * A server of its own on a free port of 127.0.0.1 plays scripts: bytes of a reply, and
 * between them "wait until the program has got N pieces" or "wait until the client closes the
 * connection". So a test can prove that a piece came while the rest was held back, and
 * nothing depends on sleeps. To split a reply at an exact byte, the recv that tld.h
 * calls is replaced below by one that returns no more than the test allows.
 *
 * Each group runs in a child process with a time limit, so that a crash or a hang fails that
 * group and the others still run. Nothing here ever asks another server. */
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* How this thread's next reads are cut: at most `most` bytes each (0: no limit), and none
 * across byte `cut` of what is read from here on (0: no cut); with `dice`, a random 1 to
 * `most` bytes each. */
static _Thread_local struct {
    size_t most, cut, pos;
    unsigned dice;
    long calls;
} cuts;

static ssize_t cut_recv(int fd, void *b, size_t n, int flags) {
    if (flags & MSG_PEEK) return recv(fd, b, n, flags);
    if (cuts.most && n > cuts.most) n = cuts.most;
    if (cuts.dice) {
        cuts.dice = cuts.dice * 1103515245u + 12345u;
        size_t k = 1 + (cuts.dice >> 16) % cuts.most;
        if (n > k) n = k;
    }
    if (cuts.pos < cuts.cut && n > cuts.cut - cuts.pos) n = cuts.cut - cuts.pos;
    ssize_t k = recv(fd, b, n, flags);
    if (k > 0) cuts.pos += (size_t)k;
    cuts.calls++;
    return k;
}
#define recv(fd, b, n, flags) cut_recv(fd, b, n, flags)
#define TLD_IMPLEMENTATION
#include "tld.h"
#undef recv
#include "test.h"
#include "status_name.h"

#define WAIT_S 20   /* a wait that takes longer is a failure, seconds */
#define GROUP_S 280 /* and so is a group, seconds */

#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define SANITIZED 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
#define SANITIZED 1
#endif
#endif
#ifndef SANITIZED
#define SANITIZED 0
#endif

static int bad;

static void expect(int cond, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void expect(int cond, const char *fmt, ...) {
    va_list ap;
    printf("%s  ", cond ? "ok  " : "BAD ");
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    if (!cond) printf("  [status %s: %s]", status_name(ai_status()), ai_error());
    printf("\n");
    fflush(stdout);
    if (!cond) bad = 1;
}

static int eq(const char *a, const char *b) { return a == b || (a && b && !strcmp(a, b)); }
static int has(const char *s, const char *want) { return s && strstr(s, want) != NULL; }

/* ---- the replies --------------------------------------------------------------------- */

/* one line of a streamed reply, with the members m in "message" */
#define MSG(m, rest) "{\"model\":\"m\",\"created_at\":\"2026-01-01T00:00:00Z\",\"message\":{\"role\":\"assistant\"" m "}," rest "}"
#define LINE(text) MSG(",\"content\":\"" text "\"", "\"done\":false") "\n"
#define THINK(text) MSG(",\"content\":\"\",\"thinking\":\"" text "\"", "\"done\":false") "\n"
#define END "\"done_reason\":\"stop\",\"done\":true,\"total_duration\":5,\"prompt_eval_count\":40,\"eval_count\":12"
#define LAST_TEXT(text) MSG(",\"content\":\"" text "\"", END) /* no newline */
#define LAST LAST_TEXT("") "\n"
#define WHOLE(m) MSG(m, END) /* the reply without streaming, members in Ollama's order */

/* ---- the server ---------------------------------------------------------------------- */

enum framing {
    CHUNKED,  /* each SEND is a chunk */
    ONE_CHUNK,/* the whole body is one chunk */
    BYTES,    /* every byte is a chunk */
    LENGTH,   /* Content-Length */
    TO_CLOSE, /* no length: the body ends when the server closes */
    BARE      /* the script holds everything, the HTTP header too */
};
static const char *const framing_name[] = {"chunked", "one chunk", "a chunk per byte", "Content-Length", "until close", "bare"};

enum op {
    SEND,  /* s, a part of the body */
    RAW,   /* s as it is, outside any chunk */
    AWAIT, /* until the program has got n pieces of this call */
    HOLD,  /* until the client closes the connection */
    CUT    /* close the connection here */
};
struct step { enum op op; const char *s; size_t n; };
struct script {
    enum framing f;
    int status, n;
    size_t split; /* a second chunk begins at this byte of the body */
    struct step at[12];
};

static struct {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int fd;
    char host[64];
    struct script q[64];          /* the replies to the next POST /api/chat requests */
    int qhead, qtail;
    int busy;                     /* replies of q being played: their strings are in use */
    int conns, closed;            /* connections opened, and seen closed by the client */
    int posts, chats, gets;       /* requests; chats: POST /api/chat only */
    int pieces;                   /* the program has got in this call */
    int call;                     /* counts the calls, see got_reset() */
    int late;                     /* a wait of the server ran out: something never came */
    char *body[256];              /* of the POST requests, in order, since forget() */
    int nbody;
} S = {.mu = PTHREAD_MUTEX_INITIALIZER, .cv = PTHREAD_COND_INITIALIZER, .fd = -1};

/* Wait until *v is at least n, or the program has gone on to another call than the one it was
 * in; 0 when that takes too long. The caller holds S.mu. */
static int until(const int *v, int n, int call) {
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_sec += WAIT_S;
    while (*v < n && S.call == call)
        if (pthread_cond_timedwait(&S.cv, &S.mu, &t) == ETIMEDOUT) return *v >= n;
    return 1;
}
static int wait_for(const int *v, int n) {
    pthread_mutex_lock(&S.mu);
    int ok = until(v, n, S.call);
    pthread_mutex_unlock(&S.mu);
    return ok;
}
static int read_of(const int *v) {
    pthread_mutex_lock(&S.mu);
    int k = *v;
    pthread_mutex_unlock(&S.mu);
    return k;
}
static void bump(int *v) {
    pthread_mutex_lock(&S.mu);
    ++*v;
    pthread_cond_broadcast(&S.cv);
    pthread_mutex_unlock(&S.mu);
}

/* Add a reply for the next POST /api/chat that has none yet; the steps end at one without s, n
 * and op. The server sends the strings from where they are: they must stay as they are until
 * forget() has returned. That the client has its reply, or has given up, is not enough. */
static struct script *reply(enum framing f, int status, const struct step *at, int n) {
    pthread_mutex_lock(&S.mu);
    struct script *r = &S.q[S.qtail++ % 64];
    memset(r, 0, sizeof *r);
    r->f = f;
    r->status = status;
    for (r->n = 0; r->n < n; r->n++) r->at[r->n] = at[r->n];
    pthread_mutex_unlock(&S.mu);
    return r;
}
#define STEPS(...) (const struct step[]){__VA_ARGS__}, (int)(sizeof((const struct step[]){__VA_ARGS__}) / sizeof(struct step))
#define REPLY(f, ...) reply((f), 200, STEPS(__VA_ARGS__))
#define WHOLE_REPLY(json) REPLY(LENGTH, {SEND, json, 0})

/* Wait until the server is done with the replies it plays, then drop those nobody asked for and
 * the bodies; returns how many replies were left. Not for use during a call. */
static int forget(void) {
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_sec += 2 * WAIT_S; /* a step of the server takes at most WAIT_S */
    pthread_mutex_lock(&S.mu);
    while (S.busy > 0)
        if (pthread_cond_timedwait(&S.cv, &S.mu, &t) == ETIMEDOUT && S.busy > 0) {
            printf("BAD  the server does not finish a reply\n");
            fflush(stdout);
            _exit(3); /* its strings are in use: the group cannot go on */
        }
    int left = S.qtail - S.qhead;
    S.qhead = S.qtail = 0;
    for (int i = 0; i < S.nbody; i++) free(S.body[i]);
    S.nbody = 0;
    S.late = 0;
    pthread_mutex_unlock(&S.mu);
    return left;
}

static int put_n(int c, const char *s, size_t n) {
    while (n > 0) {
        ssize_t k = send(c, s, n, MSG_NOSIGNAL);
        if (k <= 0) return -1;
        s += k;
        n -= (size_t)k;
    }
    return 0;
}
static int put(int c, const char *s) { return put_n(c, s, strlen(s)); }

static int put_chunk(int c, const char *s, size_t n) {
    char h[32];
    int k = snprintf(h, sizeof h, "%zx\r\n", n);
    if (n == 0) return 0;
    if (n > 4096) return put(c, h) || put_n(c, s, n) || put(c, "\r\n") ? -1 : 0;
    char b[4096 + 64];
    memcpy(b, h, (size_t)k);
    memcpy(b + k, s, n);
    memcpy(b + k + n, "\r\n", 2);
    return put_n(c, b, (size_t)k + n + 2);
}

static size_t step_len(const struct step *s) { return s->n ? s->n : strlen(s->s); }

/* Play r on connection c; 0 when the server is to close it, -1 when the client has. */
static int play(int c, const struct script *r) {
    char h[256];
    size_t total = 0, at = 0;
    int call = read_of(&S.call);
    for (int i = 0; i < r->n; i++)
        if (r->at[i].op == SEND) total += step_len(&r->at[i]);
    if (r->f != BARE) {
        int k = snprintf(h, sizeof h, "HTTP/1.1 %d %s\r\nContent-Type: application/x-ndjson\r\n", r->status,
                         r->status == 200 ? "OK" : "Oops");
        if (r->f == LENGTH) k += snprintf(h + k, sizeof h - (size_t)k, "Content-Length: %zu\r\n", total);
        if (r->f <= BYTES) k += snprintf(h + k, sizeof h - (size_t)k, "Transfer-Encoding: chunked\r\n");
        k += snprintf(h + k, sizeof h - (size_t)k, "\r\n");
        if (r->f == ONE_CHUNK && total) snprintf(h + k, sizeof h - (size_t)k, "%zx\r\n", total);
        if (put(c, h)) return -1;
    }
    for (int i = 0; i < r->n; i++) {
        const struct step *s = &r->at[i];
        char junk[64];
        size_t n;
        ssize_t k;
        switch (s->op) {
        case SEND:
            n = step_len(s);
            if (r->f == BYTES) {
                char *b = malloc(6 * n + 1);
                if (!b) abort();
                for (size_t j = 0; j < n; j++) memcpy(b + 6 * j, (const char[]){'1', '\r', '\n', s->s[j], '\r', '\n'}, 6);
                int failed_put = put_n(c, b, 6 * n);
                free(b);
                if (failed_put) return -1;
            } else if (r->f == CHUNKED) {
                size_t first = r->split > at && r->split < at + n ? r->split - at : n;
                if (put_chunk(c, s->s, first) || put_chunk(c, s->s + first, n - first)) return -1;
            } else if (put_n(c, s->s, n)) {
                return -1;
            }
            at += n;
            break;
        case RAW:
            if (put_n(c, s->s, step_len(s))) return -1;
            break;
        case AWAIT:
            pthread_mutex_lock(&S.mu);
            if (!until(&S.pieces, (int)s->n, call)) S.late++;
            pthread_mutex_unlock(&S.mu);
            break;
        case HOLD:
            errno = 0;
            k = recv(c, junk, sizeof junk, 0);
            if (k < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                bump(&S.late);
                return 0;
            }
            return -1;
        case CUT:
            return 0;
        }
    }
    if (r->f == ONE_CHUNK && total && put(c, "\r\n")) return -1;
    if (r->f <= BYTES && put(c, "0\r\n\r\n")) return -1;
    return r->f != TO_CLOSE;
}

/* The reply to a chat request that has no script: "Echo: " and the last message. */
static int echo(int c, const char *body) {
    char out[2048], last[512] = "";
    for (const char *p = body; (p = strstr(p, "\"content\":\"")); p++) {
        size_t n = strcspn(p + 11, "\"");
        snprintf(last, sizeof last, "%.*s", (int)TLD_MIN(n, sizeof last - 1), p + 11);
    }
    struct script r = {.status = 200, .n = 1, .at = {{SEND, out, 0}}};
    if (strstr(body, "\"format\":")) {
        snprintf(out, sizeof out, "%s", WHOLE(",\"content\":\"{\\\"title\\\":\\\"t\\\",\\\"n\\\":3}\""));
        r.f = LENGTH;
    } else if (strstr(body, "\"stream\":true")) {
        snprintf(out, sizeof out, LINE("Echo") LINE(": ") LINE("%s") LAST, last);
        r.f = CHUNKED;
    } else {
        snprintf(out, sizeof out, WHOLE(",\"content\":\"Echo: %s\""), last);
        r.f = LENGTH;
    }
    return play(c, &r);
}

static int answer(int c, const char *head, const char *body) {
    static const char tags[] = "{\"models\":[{\"name\":\"inkling-2-mini:latest\",\"digest\":\"sha256:aaa\"},"
                               "{\"name\":\"autotrust-jev:latest\",\"digest\":\"sha256:bbb\"},"
                               "{\"name\":\"embeddinggemma-2:latest\",\"digest\":\"sha256:ccc\"}]}";
    struct script r = {.f = LENGTH, .status = 200, .n = 1, .at = {{SEND, "{\"version\":\"0\"}", 0}}};
    if (!strncmp(head, "GET ", 4)) {
        bump(&S.gets);
        if (!strncmp(head, "GET /api/tags ", 14)) r.at[0].s = tags;
        return play(c, &r);
    }
    int chat = !strncmp(head, "POST /api/chat ", 15), scripted = 0;
    pthread_mutex_lock(&S.mu);
    S.posts++;
    S.chats += chat;
    if (S.nbody < 256) S.body[S.nbody++] = strdup(body);
    if (chat && S.qhead < S.qtail) {
        r = S.q[S.qhead++ % 64];
        S.busy++;
        scripted = 1;
    }
    pthread_cond_broadcast(&S.cv);
    pthread_mutex_unlock(&S.mu);
    if (scripted) {
        int open = play(c, &r);
        pthread_mutex_lock(&S.mu);
        S.busy--;
        pthread_cond_broadcast(&S.cv);
        pthread_mutex_unlock(&S.mu);
        return open;
    }
    if (chat) return echo(c, body);
    if (!strncmp(head, "POST /api/embed ", 16)) r.at[0].s = "{\"embeddings\":[[1,0]]}";
    if (!strncmp(head, "POST /v1/systemone ", 19))
        r.at[0].s = strstr(body, "\"noul\"") ? "{\"answers\":{\"q\":{\"type\":\"noul\",\"noul\":0.9}}}"
                    : strstr(body, "\"score\"")
                        ? "{\"answers\":{\"urg\":{\"type\":\"score\",\"score\":1,\"confidence\":0.7,\"probabilities\":"
                          "{\"0\":0,\"1\":1,\"2\":0,\"3\":0,\"4\":0,\"5\":0}}}}"
                        : "{\"answers\":{\"team\":{\"type\":\"choice\",\"choice\":\"bug\",\"confidence\":0.9,"
                          "\"probabilities\":{\"bug\":0.9,\"billing\":0.1}}}}";
    return play(c, &r);
}

static void *serve_one(void *arg) {
    int c = (int)(intptr_t)arg, open = 1;
    size_t cap = 65536, got = 0;
    char *buf = malloc(cap);
    if (!buf) abort();
    while (open > 0) {
        size_t want = 0, head = 0;
        got = 0;
        while (!want || got < want) {
            if (got + 1 == cap && !(buf = realloc(buf, cap *= 2))) abort();
            ssize_t k = recv(c, buf + got, cap - 1 - got, 0);
            if (k <= 0) {
                open = -1;
                break;
            }
            got += (size_t)k;
            buf[got] = 0;
            const char *e = head ? NULL : strstr(buf, "\r\n\r\n"), *l = strstr(buf, "Content-Length: ");
            if (e) {
                head = (size_t)(e + 4 - buf);
                want = head + (l && l < e ? (size_t)atol(l + 16) : 0);
            }
        }
        if (open > 0) open = answer(c, buf, buf + head);
    }
    close(c);
    free(buf);
    if (open < 0) bump(&S.closed);
    return NULL;
}

static void *serve(void *arg) {
    (void)arg;
    for (;;) {
        int c = accept(S.fd, NULL, NULL);
        if (c < 0) continue;
        int on = 1; /* small writes leave at once */
        struct timeval tv = {WAIT_S, 0};
        pthread_t t;
        setsockopt(c, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
        setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
#ifdef SO_NOSIGPIPE
        setsockopt(c, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
        bump(&S.conns);
        if (pthread_create(&t, NULL, serve_one, (void *)(intptr_t)c)) abort();
        pthread_detach(t);
    }
    return NULL;
}

static void start(void) {
    struct sockaddr_in a;
    socklen_t al = sizeof a;
    pthread_t t;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    S.fd = socket(AF_INET, SOCK_STREAM, 0);
    if (S.fd < 0 || bind(S.fd, (struct sockaddr *)&a, sizeof a) || listen(S.fd, 64) ||
        getsockname(S.fd, (struct sockaddr *)&a, &al) || pthread_create(&t, NULL, serve, NULL)) {
        perror("stream: server");
        exit(1);
    }
    pthread_detach(t);
    snprintf(S.host, sizeof S.host, "http://127.0.0.1:%d", ntohs(a.sin_port));
}

/* ---- the program's side -------------------------------------------------------------- */

/* What on_text got in one call. */
struct got {
    char *text;           /* the pieces joined */
    size_t len, cap;
    int n;                /* how many */
    size_t end[32];       /* where the first of them end in text */
    int stop_at, stop_rc; /* piece stop_at (from 1) is answered with stop_rc */
    int wrong;            /* a NULL or empty piece, one from another thread or after stop_at */
    pthread_t thread;
};

static struct got *got_reset(struct got *g) {
    free(g->text);
    *g = (struct got){.thread = pthread_self(), .cap = 256, .text = calloc(1, 256)};
    if (!g->text) abort();
    pthread_mutex_lock(&S.mu);
    S.pieces = 0;
    S.call++;
    pthread_cond_broadcast(&S.cv);
    pthread_mutex_unlock(&S.mu);
    return g;
}

static int collect(void *arg, const char *piece) {
    struct got *g = arg;
    if (!g || !piece || !*piece || !pthread_equal(g->thread, pthread_self()) || (g->stop_at && g->n >= g->stop_at)) {
        if (g) g->wrong++;
        if (!g || !piece) return 0;
    }
    size_t k = strlen(piece);
    if (g->len + k + 1 > g->cap) {
        while (g->len + k + 1 > g->cap) g->cap *= 2;
        if (!(g->text = realloc(g->text, g->cap))) abort();
    }
    memcpy(g->text + g->len, piece, k + 1);
    g->len += k;
    if (g->n < 32) g->end[g->n] = g->len;
    g->n++;
    bump(&S.pieces);
    return g->stop_at && g->n >= g->stop_at ? g->stop_rc : 0;
}

/* the returned text r is want, and the pieces joined are too */
static int whole(const struct got *g, const char *r, const char *want) {
    return r && !g->wrong && !strcmp(r, want) && !strcmp(g->text, want) && ai_status() == AI_OK && !ai_error()[0] &&
           (*want ? g->n > 0 : g->n == 0);
}
/* the pieces are exactly these, up to a NULL */
static int pieces_are(const struct got *g, const char *const *p) {
    size_t at = 0;
    int i = 0;
    for (; p[i]; at = g->end[i++])
        if (i >= g->n || g->end[i] - at != strlen(p[i]) || memcmp(g->text + at, p[i], strlen(p[i]))) return 0;
    return i == g->n && !g->wrong;
}
#define PIECES(...) ((const char *const[]){__VA_ARGS__, NULL})
/* the call failed with status st, after these pieces joined */
static int failed(const struct got *g, const char *r, int st, const char *pieces) {
    return !r && ai_status() == st && ai_error()[0] && !g->wrong && !strcmp(g->text, pieces);
}

static const char *ask(struct got *g) { return ai_text_with(AI_OPTS(.on_text = collect, .on_text_arg = got_reset(g)), "Hi"); }
static const char *ask_stop(struct got *g, int at, int rc) {
    got_reset(g);
    g->stop_at = at;
    g->stop_rc = rc;
    return ai_text_with(AI_OPTS(.on_text = collect, .on_text_arg = g), "Hi");
}

/* a call without a script, answered by echo() */
static int works(struct got *g) { return whole(g, ask(g), "Echo: Hi"); }

/* the settings of a group: the server, no cache, a timeout that is not the point of the test */
static void use_server(void) {
    if (ai_defaults(AI_CONFIG(.host = S.host, .db = "off", .timeout = AI_I(4 * WAIT_S))) != TLD_OK || !ai_text("warm up")) {
        expect(0, "the first request");
        exit(1);
    }
    forget();
}

/* the i-th body since forget(), or "" */
static const char *body(int i) {
    pthread_mutex_lock(&S.mu);
    const char *b = i < S.nbody ? S.body[i] : "";
    pthread_mutex_unlock(&S.mu);
    return b;
}

/* streamed is plain with "stream":true in place of "stream":false, and nothing else */
static int only_stream_differs(const char *streamed, const char *plain) {
    const char *p = strstr(plain, "\"stream\":false");
    size_t n = p ? (size_t)(p - plain) + 9 : 0;
    return p && !strncmp(streamed, plain, n) && !strncmp(streamed + n, "true", 4) && !strcmp(streamed + n + 4, plain + n + 5);
}

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

#define TEAM(X) X(bug, "A software defect") X(billing, "Payments and refunds")
AI_CHOICE(team, "Which team should handle this ticket?", TEAM)
#define URG(X) X(l0, "none") X(l1, "someday") X(l2, "routine") X(l3, "soon") X(l4, "urgent") X(l5, "critical")
AI_SCALE(urg, "How urgent is this ticket?", URG)
#define FIX(X) X(str, title, "One-line summary") X(int, n, "Steps")
AI_STRUCT(fix, FIX)
#define WEATHER(X) X(str, city, "The city name")
AI_STRUCT(weather, WEATHER)
#define PLAY(X) X(bool, stream, "Play while loading")
AI_STRUCT(play, PLAY)

/* a conversation with the tool weather and one user message */
static ai_chat *talk_with(const ai_opts *o) {
    ai_chat *c = ai_chat_new(o);
    if (!c || ai_chat_tool(c, "weather", "The weather now", weather) != TLD_OK ||
        ai_chat_user(c, "%s", "Weather in Perth?") != TLD_OK) {
        expect(0, "a conversation");
        exit(1);
    }
    return c;
}
#define talk(g, retries) talk_with(AI_OPTS(.on_text = collect, .on_text_arg = (g), .max_retries = AI_I(retries)))
#define CALL(city) "{\"id\":\"call_" city "\",\"function\":{\"index\":0,\"name\":\"weather\",\"arguments\":{\"city\":\"" city "\"}}}"
#define CALLS(...) MSG(",\"content\":\"\",\"tool_calls\":[" __VA_ARGS__ "]", "\"done\":false") "\n"

/* ---- R1, R4, R14: where on_text works, and the requests ------------------------------ */

static int never_calls;
static int never(void *arg, const char *piece) {
    (void)arg, (void)piece;
    never_calls++;
    return 1; /* would cancel, so that a call that asks it cannot succeed */
}

static void g_request(void) {
    struct got g = {0};
    expect(AI_ECANCEL == AI_EARG + 1, "API AI_ECANCEL follows AI_EARG");
    expect(offsetof(ai_opts, on_text) > offsetof(ai_opts, max_retries) &&
               offsetof(ai_opts, on_text_arg) == offsetof(ai_opts, on_text) + sizeof(ai_text_fn) &&
               offsetof(ai_opts, on_text_arg) + sizeof(void *) == offsetof(ai_opts, prompt_cache),
           "API on_text and on_text_arg follow max_retries in ai_opts");
    use_server();

    ai_text("Hi");
    expect(!strcmp(body(0), "{\"model\":\"inkling-2-mini:latest\",\"messages\":[{\"role\":\"user\",\"content\":\"Hi\"}],"
                            "\"stream\":false}"),
           "R14 the body of a call without on_text is as it was");
    ask(&g);
    expect(!strcmp(body(1), "{\"model\":\"inkling-2-mini:latest\",\"messages\":[{\"role\":\"user\",\"content\":\"Hi\"}],"
                            "\"stream\":true}"),
           "R4 with on_text only \"stream\" differs");
    forget();

    /* every option, and a prompt that holds the text an implementation might replace */
    const char *stop[] = {"END", NULL};
    static const char *prompt = "\"stream\":false, \\\"stream\\\":false,\n\"stream\": true h\xc3\xa9llo \xf0\x9f\x98\x80 {}";
#define ALL .system = "\"stream\":false", .temperature = AI_F(0.5), .top_p = AI_F(0.9), .min_p = AI_F(0.1), .top_k = AI_I(3), \
            .seed = AI_I(7), .num_ctx = AI_I(512), .num_predict = AI_I(9), .stop = stop, .think = "high", .keep_alive = "10m", \
            .extra_options = "{\"stream\":false,\"mirostat\":1}"
    WHOLE_REPLY(WHOLE(",\"content\":\"a\""));
    REPLY(CHUNKED, {SEND, LINE("a") LAST, 0});
    expect(ai_text_with(AI_OPTS(ALL), "%s", prompt) &&
               ai_text_with(AI_OPTS(ALL, .on_text = collect, .on_text_arg = got_reset(&g)), "%s", prompt) &&
               only_stream_differs(body(1), body(0)),
           "R4 the same with every option and \"stream\":false in the prompt");
#undef ALL
    forget();

    /* a conversation holds the arguments of its calls as JSON: there "stream":false is no text */
    const char *next[2];
    for (int with = 0; with < 2; with++) {
        ai_chat *c = ai_chat_new(with ? AI_OPTS(.on_text = collect, .on_text_arg = got_reset(&g)) : NULL);
        WHOLE_REPLY(WHOLE(",\"content\":\"\",\"tool_calls\":[{\"function\":{\"name\":\"play\",\"arguments\":{\"stream\":false}}}]"));
        int ok = c && ai_chat_tool(c, "play", "Play a song", play) == TLD_OK && ai_chat_user(c, "%s", "Play") == TLD_OK &&
                 ai_chat_run(c) && ai_chat_result(c, 0, "%s", "done") == TLD_OK && ai_chat_run(c);
        expect(ok, "R4 a call with the argument \"stream\":false, %s on_text", with ? "with" : "without");
        ai_chat_free(c);
        next[with] = body(2 * with + 1);
    }
    /* the arguments come before the request's own member, which has "tools" after it */
    const char *own = strstr(next[0], "\"stream\":false,\"tools\"");
    size_t before = own ? (size_t)(own - next[0]) : 0;
    expect(own && has(next[0], "{\"stream\":false}") && !strncmp(next[0], next[1], before) &&
               !strncmp(next[1] + before, "\"stream\":true,", 14) && !strcmp(own + 15, next[1] + before + 14),
           "R4 only the request's own \"stream\" differs");
    forget();

    expect(ai_text_with(AI_OPTS(.on_text_arg = &g), "Hi") && ai_text("Hi") && !strcmp(body(0), body(1)) &&
               has(body(0), "\"stream\":false"),
           "R1 on_text_arg without on_text does nothing");
    forget();

    /* calls that ignore on_text: the same bodies with it and without */
    ai_field f[] = {{.name = "title", .kind = AI_T_str, .desc = "x"}};
    ai_type t = {.name = "dyn", .f = f, .n = 1};
    const char *texts[] = {"a"};
    never_calls = 0;
    for (int with = 0; with < 2; with++) {
        ai_opts o = {.on_text = with ? never : NULL};
        struct fix x;
        int ok = ai_fill_with(&o, &x, fix, "%s", "fill") == TLD_OK && !strcmp(x.title, "t") &&
                 ai_fill_dyn_with(&o, &t, "%s", "fill") && ai_yesno_with(&o, "q?", "s") == 0.9 &&
                 ai_choose_with(&o, team, "s").ok && ai_rate_with(&o, urg, "s").ok && ai_embed_all_with(&o, texts, 1).x;
        expect(ok, "R1 ai_fill, ai_fill_dyn, ai_yesno, ai_choose, ai_rate, ai_embed_all, %s on_text", with ? "with" : "without");
    }
    int same = read_of(&S.nbody) == 12;
    for (int i = 0; i < 6; i++) same = same && !strcmp(body(i), body(i + 6)) && !has(body(i + 6), "\"stream\":true");
    expect(same && never_calls == 0, "R1 they ignore on_text: the same requests, no piece");
    forget();

    /* on_text in the defaults */
    expect(ai_defaults(AI_CONFIG(.host = S.host, .db = "off",
                                 .opts = AI_OPTS(.on_text = never, .on_text_arg = &never_calls, .seed = AI_I(1)))) == TLD_OK,
           "ai_defaults with .opts.on_text");
    ai_chat *c = talk_with(NULL);
    expect(ai_text("Hi") && ai_text_with(AI_OPTS(.seed = AI_I(2)), "Hi") && ai_chat_run(c) && never_calls == 0 &&
               has(body(0), "\"stream\":false") && has(body(0), "\"seed\":1") && has(body(1), "\"stream\":false") &&
               has(body(2), "\"stream\":false"),
           "R1 on_text in ai_defaults is ignored, the other options there are not");
    ai_chat_free(c);
    forget();
    const char *r = ai_text_with(AI_OPTS(.on_text = collect, .on_text_arg = got_reset(&g)), "Hi");
    expect(whole(&g, r, "Echo: Hi") && never_calls == 0, "R1 a call's own on_text and on_text_arg are used");
    free(g.text);
}

static int arg_seen, arg_null;
static int see_arg(void *arg, const char *piece) {
    (void)piece;
    arg_seen++;
    arg_null += arg == NULL;
    return 0;
}

static void g_arg(void) { /* the defaults' on_text_arg must not reach a call that gives none */
    use_server();
    expect(ai_defaults(AI_CONFIG(.host = S.host, .db = "off", .opts = AI_OPTS(.on_text = never, .on_text_arg = &arg_seen))) ==
               TLD_OK, "ai_defaults with .opts.on_text_arg");
    ai_chat *c = talk_with(AI_OPTS(.on_text = see_arg));
    expect(ai_text_with(AI_OPTS(.on_text = see_arg), "Hi") && ai_chat_run(c) && arg_seen == 6 && arg_null == 6,
           "R1 on_text gets the call's on_text_arg, NULL when it gives none");
    ai_chat_free(c);
}

/* ---- R2, R3, R5: pieces, at once, whatever the wire looks like ------------------------ */

/* a header for BARE scripts */
#define HEAD(rest) "HTTP/1.1 200 OK\r\n" rest "\r\n"
#define CHUNKED_HEAD HEAD("Transfer-Encoding: chunked\r\n")

static void g_prompt(void) { /* the server holds the rest back until the piece has come */
    static const enum framing f[] = {CHUNKED, ONE_CHUNK, BYTES, LENGTH, TO_CLOSE};
    static const char two[] = LINE("one ") LINE("two ");
    const size_t one = strlen(LINE("one "));
    struct got g = {0};
    use_server();
    for (size_t i = 0; i < sizeof f / sizeof f[0]; i++) {
        REPLY(f[i], {SEND, LINE("one "), 0}, {AWAIT, 0, 1}, {SEND, LINE("two "), 0}, {AWAIT, 0, 2},
              {SEND, LINE("three"), 0}, {AWAIT, 0, 3}, {SEND, LAST, 0});
        const char *r = ask(&g);
        expect(whole(&g, r, "one two three") && !read_of(&S.late) && pieces_are(&g, PIECES("one ", "two ", "three")),
               "R3 a piece comes while the rest is held back, %s", framing_name[f[i]]);
        forget();
        REPLY(f[i], {SEND, two, one + 40}, {AWAIT, 0, 1}, {SEND, two + one + 40, 0}, {AWAIT, 0, 2}, {SEND, LAST, 0});
        r = ask(&g);
        expect(whole(&g, r, "one two ") && !read_of(&S.late), "R3 also when the next line has begun, %s", framing_name[f[i]]);
        forget();
        REPLY(f[i], {SEND, LINE("one"), 0}, {AWAIT, 0, 1}, {SEND, LAST_TEXT("!") "\n", 0}, {AWAIT, 0, 2}, {SEND, "\n", 0});
        r = ask(&g);
        expect(whole(&g, r, "one!") && !read_of(&S.late), "R3 the text of the last line, before the body has ended, %s",
               framing_name[f[i]]);
        forget();
    }
    /* the line is complete, its chunk is not: the line end after the data is missing */
    char size[16];
    snprintf(size, sizeof size, "%zx\r\n", one);
    REPLY(BARE, {RAW, CHUNKED_HEAD, 0}, {RAW, size, 0}, {RAW, LINE("one "), 0}, {AWAIT, 0, 1}, {RAW, "\r\n", 0}, {RAW, size, 0},
          {RAW, LINE("two "), 0}, {AWAIT, 0, 2}, {RAW, "\r\n", 0}, {RAW, size, 0}, {RAW, LAST_TEXT("") "\n", 0}, {CUT, 0, 0});
    ask(&g);
    expect(!read_of(&S.late) && !strcmp(g.text, "one two "), "R3 before the line end that closes the chunk");
    forget();

    /* the request of the next call goes out only after this one: pieces are never mixed */
    char seen[64] = "";
    for (int i = 0; i < 3; i++) {
        REPLY(CHUNKED, {SEND, i == 0 ? LINE("a") : i == 1 ? LINE("b") : LINE("c"), 0}, {SEND, LAST, 0});
        const char *r = ask(&g);
        strcat(seen, r ? r : "?");
        strcat(seen, g.text);
    }
    expect(!strcmp(seen, "aabbcc"), "R2 every call gets its own pieces, before it returns");
    forget();
    free(g.text);
}

/* A reply with everything that can be cut in a bad place: characters of 2, 3 and 4 bytes, as
 * they are and as \u escapes (one a surrogate pair), other escapes, text that looks like the
 * end of a line, of a reply or of a chunk. */
#define TRICKY_1 "Zo\xc3\xab \xe2\x82\xac \xf0\x9f\x98\x80 "
#define TRICKY_2 "Zo\\u00eb \\u20ac \\ud83d\\ude00 "
#define TRICKY_3 "\\\"}\\n{\\\"done\\\":true}\\r\\n0\\r\\n\\r\\n\\\\ \\/\\t"
#define TRICKY_LINES THINK("hm\\u00eb ") LINE(TRICKY_1) THINK("\xe2\x82\xac.") LINE(TRICKY_2) LINE(TRICKY_3)
static const char tricky[] = "Zo\xc3\xab \xe2\x82\xac \xf0\x9f\x98\x80 Zo\xc3\xab \xe2\x82\xac \xf0\x9f\x98\x80 "
                             "\"}\n{\"done\":true}\r\n0\r\n\r\n\\ /\t.";
static const char tricky_think[] = "hm\xc3\xab \xe2\x82\xac.";
static const char body_lf[] = TRICKY_LINES LAST_TEXT(".") "\n";
/* "\r\n" line ends, blank lines, and lines after the last one that must not count */
static char body_crlf[4 * sizeof body_lf];
/* the last line without its end */
static const char body_open[] = "\n" TRICKY_LINES "\r\n" LAST_TEXT(".");

static void make_crlf(void) {
    size_t n = 0;
    n += (size_t)snprintf(body_crlf, sizeof body_crlf, "\r\n\n");
    for (const char *p = body_lf; *p; p++) {
        if (*p == '\n') body_crlf[n++] = '\r';
        body_crlf[n++] = *p;
        if (*p == '\n') n += (size_t)snprintf(body_crlf + n, sizeof body_crlf - n, "\r\n");
    }
    snprintf(body_crlf + n, sizeof body_crlf - n, "%s", LINE("never") "{\"error\":\"never\"}\r\nnot JSON\r\n");
}

static int tricky_ok(const struct got *g, const char *r) {
    int ok = whole(g, r, tricky) && g->n == 4 && eq(ai_last()->thinking, tricky_think) && ai_last()->prompt_tokens == 40 &&
           ai_last()->output_tokens == 12 && !ai_last()->from_cache;
    ai_reset(); /* there are thousands of these calls */
    return ok;
}

static void g_split(void) {
    static const enum framing f[] = {CHUNKED, ONE_CHUNK, BYTES, LENGTH, TO_CLOSE};
    const char *const bodies[] = {body_lf, body_crlf, body_open};
    static const char *const names[] = {"lines", "\\r\\n, blank lines, lines after the last", "no end of the last line"};
    struct got g = {0};
    use_server();
    make_crlf();
    for (size_t i = 0; i < sizeof f / sizeof f[0]; i++)
        for (int b = 0; b < 3; b++) {
            char what[128];
            size_t first_bad = 0, total;
            int fails = 0;
            snprintf(what, sizeof what, "%s, %s", framing_name[f[i]], names[b]);

            memset(&cuts, 0, sizeof cuts);
            REPLY(f[i], {SEND, bodies[b], 0});
            int ok = tricky_ok(&g, ask(&g));
            total = cuts.pos;
            expect(ok, "R5 in one go: %s", what);
            expect(cuts.calls > 0, "     (the client reads with recv, so that this test can cut the reply)");
            if (!ok || !cuts.calls) continue;

            /* a reply that ends with its connection needs a new one each time, and the ports of
             * the closed ones stay taken for a while: fewer of those */
            size_t step = f[i] == TO_CLOSE && b > 0 ? 7 : 1;
            for (size_t k = 1; k < total; k += step) {
                memset(&cuts, 0, sizeof cuts);
                cuts.cut = k;
                REPLY(f[i], {SEND, bodies[b], 0});
                if (!tricky_ok(&g, ask(&g)) && !fails++) first_bad = k;
            }
            expect(!fails, "R5 cut in two at %s of its %zu bytes: %s (%d failed, the first at %zu)",
                   step == 1 ? "each" : "every 7th", total, what, fails, first_bad);

            for (size_t most = 1; most <= 3; most++) {
                memset(&cuts, 0, sizeof cuts);
                cuts.most = most;
                REPLY(f[i], {SEND, bodies[b], 0});
                expect(tricky_ok(&g, ask(&g)), "R5 at most %zu byte(s) at a time: %s", most, what);
            }
            fails = 0;
            for (unsigned seed = 1; seed <= 100; seed++) {
                memset(&cuts, 0, sizeof cuts);
                cuts.dice = seed;
                cuts.most = seed % 2 ? 7 : 90;
                REPLY(f[i], {SEND, bodies[b], 0});
                if (!tricky_ok(&g, ask(&g)) && !fails++) first_bad = seed;
            }
            expect(!fails, "R5 in random parts: %s (%d of 100 failed, the first with seed %zu)", what, fails, first_bad);
        }
    memset(&cuts, 0, sizeof cuts);
    for (int b = 0; b < 3; b++) { /* two chunks that meet at every byte of the body */
        size_t first_bad = 0;
        int fails = 0;
        for (size_t k = 1; k < strlen(bodies[b]); k++) {
            struct script *s = REPLY(CHUNKED, {SEND, bodies[b], 0});
            s->split = k; /* nobody has asked for it yet */
            if (!tricky_ok(&g, ask(&g)) && !fails++) first_bad = k;
        }
        expect(!fails, "R5 a chunk ends at each byte of the body: %s (%d failed, the first at %zu)", names[b], fails, first_bad);
    }
    forget();
    free(g.text);
}

static void g_lines(void) { /* lines and members out of the ordinary */
    struct got g = {0};
    use_server();
#define SAYS(what, text, ...)                                                       \
    do {                                                                            \
        REPLY(CHUNKED, __VA_ARGS__);                                                \
        const char *r_ = ask(&g);                                                   \
        expect(whole(&g, r_, text), "%s", what);                                    \
        forget();                                                                   \
    } while (0)
    SAYS("R2 an empty reply: no piece, \"\"", "", {SEND, LAST, 0});
    SAYS("R2 only empty contents: no piece, \"\"", "", {SEND, LINE("") LINE("") LAST, 0});
    SAYS("R2 empty contents between others give no piece", "ab", {SEND, LINE("") LINE("a") LINE("") LINE("b") LAST, 0});
    SAYS("R2 a reply of one line", "all", {SEND, LAST_TEXT("all"), 0});
    SAYS("R2 white space is text", " \n ", {SEND, LINE(" ") LINE("\\n") LINE(" ") LAST, 0});
    SAYS("R6 a line without content", "ab",
         {SEND, LINE("a") MSG("", "\"done\":false") "\n{\"model\":\"m\",\"done\":false}\n" LINE("b") LAST, 0});
    SAYS("R6 a last line without a message", "ab", {SEND, LINE("a") LINE("b") "{\"model\":\"m\"," END "}\n", 0});
    SAYS("R7 \"error\" that is not a string is no error", "ab", {SEND, "{\"error\":null," "\"message\":{\"content\":\"a\"}}\n" LINE("b") LAST, 0});
    SAYS("R5 lines after the last one are ignored, here in chunks of their own", "a",
         {SEND, LINE("a") LAST, 0}, {SEND, LINE("b"), 0}, {SEND, "{\"error\":\"no\"}\n", 0}, {SEND, "junk\n[]", 0});
    SAYS("R5 members in another order, spaces around", "a",
         {SEND, " { \"done\" : false , \"message\" : { \"content\" : \"a\" , \"role\" : \"assistant\" } } \n" LAST, 0});
    SAYS("R5 \"done\" that is not true is not the end", "abcde",
         {SEND, MSG(",\"content\":\"a\"", "\"done\":null") "\n" MSG(",\"content\":\"b\"", "\"done\":\"true\"") "\n", 0},
         {SEND, MSG(",\"content\":\"c\"", "\"done\":1") "\n" MSG(",\"content\":\"d\"", "\"x\":1") "\n" LINE("e") LAST, 0});
    SAYS("R6 members that are null are as if they were not there", "ab",
         {SEND, MSG(",\"content\":\"a\",\"thinking\":null,\"tool_calls\":null", "\"done\":false") "\n", 0},
         {SEND, MSG(",\"content\":null", "\"done\":false") "\n" "{\"message\":null}\n" LINE("b") LAST, 0});
    SAYS("R2 \"done\" inside the message is not the end", "ab",
         {SEND, MSG(",\"done\":true,\"content\":\"a\"", "\"done\":false") "\n" LINE("b") LAST, 0});
#undef SAYS
    REPLY(CHUNKED, {SEND, THINK("x ") THINK("y") LINE("a") LAST, 0});
    const char *r = ask(&g);
    expect(whole(&g, r, "a") && eq(ai_last()->thinking, "x y"), "R2 thinking is in ai_last(), not in a piece");
    REPLY(CHUNKED, {SEND, LINE("a") LAST, 0});
    r = ask(&g);
    expect(whole(&g, r, "a") && !ai_last()->thinking, "R6 no thinking when no line had any");
    REPLY(CHUNKED, {SEND, THINK("x ") MSG(",\"content\":\"a\",\"thinking\":\"y\"", END) "\n", 0});
    r = ask(&g);
    expect(whole(&g, r, "a") && eq(ai_last()->thinking, "x y"), "R6 the thinking of the last line counts too");
    /* the counts are those of the last line, also when another line has some */
    REPLY(CHUNKED, {SEND, MSG(",\"content\":\"a\"", "\"done\":false,\"prompt_eval_count\":1,\"eval_count\":2") "\n" LAST, 0});
    r = ask(&g);
    expect(whole(&g, r, "a") && ai_last()->prompt_tokens == 40 && ai_last()->output_tokens == 12,
           "R6 the token counts are those of the last line");
    /* a whole reply on one line, as a server that does not stream would send it */
    int c = read_of(&S.conns);
    REPLY(LENGTH, {SEND, WHOLE(",\"content\":\"all\""), 0});
    r = ask(&g);
    expect(whole(&g, r, "all") && works(&g) && read_of(&S.conns) == c, "R5 a reply that is one line without an end; the connection is kept");
    for (int f = CHUNKED; f <= LENGTH; f++) {
        c = read_of(&S.conns);
        REPLY((enum framing)f, {SEND, LINE("a") LAST, 0});
        r = ask(&g);
        expect(whole(&g, r, "a") && works(&g) && ai_text("Hi") && read_of(&S.conns) == c,
               "R14 after a whole streamed reply the connection is used again, %s", framing_name[f]);
    }
    forget();
    free(g.text);
}

/* ---- R7: errors ---------------------------------------------------------------------- */

static void g_errors(void) {
    static const char half[] = "{\"model\":\"m\",\"message\":{\"role\":\"assistant\",\"content\":\"nev";
    static const struct {
        const char *what;
        int st, st2;        /* the status, and another that will do (0: none) */
        const char *want;   /* in ai_error() */
        int f;              /* framings: bits */
        struct step at[3];  /* after the first pieces, or instead of them */
    } cases[] = {
#define F(x) (1 << (x))
#define EVERY (F(CHUNKED) | F(ONE_CHUNK) | F(BYTES) | F(LENGTH) | F(TO_CLOSE))
#define SIZED (F(ONE_CHUNK) | F(LENGTH))
        {"an error line", AI_EHTTP, 0, "boom 7", EVERY, {{SEND, "{\"error\":\"boom 7\"}\n", 0}}},
        {"an error line without an end", AI_EHTTP, 0, "boom 7", EVERY, {{SEND, "{\"error\":\"boom 7\"}", 0}}},
        {"an error line, then more", AI_EHTTP, 0, "boom 7", EVERY, {{SEND, "{\"error\":\"boom 7\"}\n" LINE("never") LAST, 0}}},
        {"an error in a line with text and \"done\"", AI_EHTTP, 0, "boom 7", EVERY,
         {{SEND, "{\"error\":\"boom 7\",\"message\":{\"content\":\"never\"},\"done\":true}\n", 0}}},
        {"an error line with an empty text", AI_EHTTP, 0, "", EVERY, {{SEND, "{\"error\":\"\"}\n" LINE("never") LAST, 0}}},
        {"no last line", AI_EHTTP, 0, "", EVERY, {{SEND, LINE("") "\n", 0}}},
        {"no last line, blank lines", AI_EHTTP, 0, "", EVERY, {{SEND, "\n\r\n\n", 0}}},
        {"\"done\": false only", AI_EHTTP, 0, "", EVERY, {{SEND, "{\"done\":false}\n", 0}}},
        {"a line that is not JSON", AI_EPARSE, 0, "", EVERY, {{SEND, "<html>\n" LINE("never") LAST, 0}}},
        {"a line that is an array", AI_EPARSE, 0, "", EVERY, {{SEND, "[{\"done\":true}]\n" LINE("never") LAST, 0}}},
        {"a line that is a string", AI_EPARSE, 0, "", EVERY, {{SEND, "\"x\"\n" LINE("never") LAST, 0}}},
        {"a line that is a number", AI_EPARSE, 0, "", EVERY, {{SEND, "7\n" LINE("never") LAST, 0}}},
        {"a line that ends too early", AI_EPARSE, 0, "", EVERY, {{SEND, half, 0}, {SEND, "\n" LINE("never") LAST, 0}}},
        {"two objects on one line", AI_EPARSE, 0, "", EVERY, {{SEND, "{\"done\":false}{\"done\":true}\n", 0}}},
        {"the connection closes in a line", AI_EHTTP, 0, "", F(CHUNKED) | F(BYTES), {{SEND, half, 0}, {CUT, 0, 0}}},
        /* the contract has two answers for a rest that is no line and no end either */
        {"the body ends in a line", AI_EHTTP, AI_EPARSE, "", EVERY, {{SEND, half, 0}}},
        {"the connection closes after a line", AI_EHTTP, 0, "", F(CHUNKED) | F(BYTES) | F(TO_CLOSE), {{CUT, 0, 0}}},
        {"closed before Content-Length or the chunk's size is there", AI_EHTTP, 0, "", SIZED, {{SEND, half, 0}, {CUT, 0, 0}, {SEND, LAST, 0}}},
        /* the last line ends the reply, not the body, and that must arrive whole as without on_text */
        {"closed after the last line, the body has not ended", AI_EHTTP, 0, "", F(CHUNKED) | F(BYTES) | SIZED,
         {{SEND, LAST, 0}, {CUT, 0, 0}, {SEND, "\n", 0}}},
        {"a chunk size that is none after the last line", AI_EHTTP, 0, "", F(CHUNKED), {{SEND, LAST, 0}, {RAW, "zz\r\n", 0}}},
        {"a NUL byte", AI_EHTTP, 0, "NUL byte", EVERY, {{SEND, "\0\n", 2}, {SEND, LINE("never") LAST, 0}}},
        {"a chunk size that is none", AI_EHTTP, 0, "", F(CHUNKED), {{RAW, "zz\r\n", 0}, {SEND, LINE("never") LAST, 0}}},
        {"a chunk longer than its size", AI_EHTTP, 0, "", F(CHUNKED), {{RAW, "2\r\n\n\nxx\r\n", 0}, {SEND, LINE("never") LAST, 0}}},
    };
    struct got g = {0};
    use_server();
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++)
        for (int after = 0; after < 2; after++) {
            char wrong[160] = "";
            for (int f = CHUNKED; f <= TO_CLOSE; f++) {
                if (!(cases[i].f & F(f))) continue;
                struct step at[6] = {{SEND, THINK("hm") LINE("one "), 0}, {SEND, LINE("two"), 0}, {AWAIT, 0, 2}};
                int n = after ? 2 : 0;
                /* a NUL byte may spoil all that is read with it: it comes when the pieces are there */
                if (after && has(cases[i].what, "NUL")) n = 3;
                for (int k = 0; k < 3 && (cases[i].at[k].s || cases[i].at[k].op); k++) at[n++] = cases[i].at[k];
                reply((enum framing)f, 200, at, n);
                int posts = read_of(&S.posts);
                const char *r = ask(&g);
                if (!(failed(&g, r, cases[i].st, after ? "one two" : "") ||
                      (cases[i].st2 && failed(&g, r, cases[i].st2, after ? "one two" : ""))) ||
                    !has(ai_error(), cases[i].want) || read_of(&S.posts) != posts + 1)
                    snprintf(wrong + strlen(wrong), sizeof wrong - strlen(wrong), " %s: status %s, pieces \"%.20s\";", framing_name[f],
                             status_name(ai_status()), g.text);
                if (!works(&g)) snprintf(wrong + strlen(wrong), sizeof wrong - strlen(wrong), " %s: the next call;", framing_name[f]);
            }
            expect(!wrong[0], "R7 %s, %s%s", cases[i].what, after ? "after two pieces" : "before any piece", wrong);
            forget();
        }
#undef F
#undef EVERY
#undef SIZED

    /* what follows after Content-Length bytes is not the body, though it would complete the reply */
    char more[1024];
    snprintf(more, sizeof more, HEAD("Content-Length: %zu\r\n") "%s", strlen(LINE("a")), LINE("a") LAST);
    REPLY(BARE, {RAW, more, 0}, {CUT, 0, 0});
    const char *got = ask(&g);
    expect(failed(&g, got, AI_EHTTP, "a") && works(&g), "R7 R5 the last line comes after Content-Length bytes: no last line");
    forget();
    /* nor is a chunk after the one that ends the body */
    snprintf(more, sizeof more, CHUNKED_HEAD "%zx\r\n%s\r\n0\r\n\r\n%zx\r\n%s\r\n", strlen(LINE("a")), LINE("a"),
             strlen(LINE("never") LAST), LINE("never") LAST);
    REPLY(BARE, {RAW, more, 0}, {CUT, 0, 0});
    got = ask(&g);
    expect(failed(&g, got, AI_EHTTP, "a") && works(&g), "R7 R5 the last line comes after the end of a chunked body: no last line");
    forget();

    /* members of the wrong type: the same answer, status and message as without on_text */
    static const char *const odd[] = {
        ",\"content\":\"hi\",\"tool_calls\":{}", ",\"content\":\"hi\",\"tool_calls\":7", ",\"content\":7", ",\"content\":{}"};
    for (size_t i = 0; i < sizeof odd / sizeof odd[0]; i++) {
        char line[512], plain[64], error[512];
        snprintf(line, sizeof line, MSG("%s", END) "\n", odd[i]);
        WHOLE_REPLY(line);
        got = ai_text("Hi");
        int st = ai_status(), none = !got;
        snprintf(plain, sizeof plain, "%s", got ? got : "");
        snprintf(error, sizeof error, "%s", ai_error());
        REPLY(CHUNKED, {SEND, line, 0});
        got = ask(&g);
        expect((none ? failed(&g, got, st, "") : whole(&g, got, plain)) && ai_status() == st && !strcmp(error, ai_error()) && works(&g),
               "R6 a message with %s: as without on_text", odd[i] + 1);
        forget();
    }

    static const struct { const char *what; int status, st; const char *body, *want; } http[] = {
        {"status 500 with an error", 500, AI_EHTTP, "{\"error\":\"no memory left\"}", "HTTP 500: no memory left"},
        {"status 404, not found", 404, AI_ENOMODEL, "{\"error\":\"model 'x' not found\"}", "model 'x' not found"},
        {"status 503 with text", 503, AI_EHTTP, "busy", "HTTP 503: busy"},
        {"status 500 with lines that would be a reply", 500, AI_EHTTP, LINE("never") LAST, "HTTP 500"},
        {"status 201 with lines that would be a reply", 201, AI_EHTTP, LINE("never") LAST, "HTTP 201"},
        {"status 500 without a body", 500, AI_EHTTP, "", "HTTP 500"},
    };
    for (size_t i = 0; i < sizeof http / sizeof http[0]; i++)
        for (int f = CHUNKED; f <= TO_CLOSE; f++) {
            const struct step at = {SEND, http[i].body, 0};
            char plain[512];
            reply((enum framing)f, http[i].status, &at, 1);
            (void)!ai_text("Hi");
            snprintf(plain, sizeof plain, "%s", ai_error());
            reply((enum framing)f, http[i].status, &at, 1);
            const char *r = ask(&g);
            expect(failed(&g, r, http[i].st, "") && has(ai_error(), http[i].want) && !strcmp(plain, ai_error()) && works(&g),
                   "R7 %s, %s: no piece, the message as without on_text", http[i].what, framing_name[f]);
        }
    forget();
    free(g.text);
}

/* ---- R7: the timeout ------------------------------------------------------------------ */

static int slow(void *arg, const char *piece) { /* the time a program spends in on_text */
    double end = now() + 0.3;
    while (now() < end) nanosleep(&(struct timespec){0, 5000000}, NULL);
    return collect(arg, piece);
}

static void g_timeout(void) {
    struct got g = {0};
    use_server();
    expect(ai_defaults(AI_CONFIG(.host = S.host, .db = "off", .timeout = AI_I(1))) == TLD_OK, "timeout 1 s");
    for (int f = CHUNKED; f <= TO_CLOSE; f += f == CHUNKED ? LENGTH - CHUNKED : 1)
        for (int after = 0; after < 3; after++) {
            static const char *const when[] = {"before a piece", "after one", "after the last line, before the end of the body"};
            struct step at[] = {{SEND, after == 2 ? LINE("one") LAST : after ? LINE("one") : "\n", 0}, {HOLD, 0, 0}, {SEND, LAST, 0}};
            int closed = read_of(&S.closed);
            reply((enum framing)f, 200, at, 3);
            double t = now();
            const char *r = ask(&g);
            t = now() - t;
            expect(failed(&g, r, AI_EHTTP, after ? "one" : "") && has(ai_error(), "timed out") && t > 0.9 && t < 1.9 &&
                       wait_for(&S.closed, closed + 1) && !read_of(&S.late),
                   "R7 the server stops %s, %s: a timeout after 1 s, the connection is closed", when[after],
                   framing_name[f]);
        }
    /* each piece comes in time, the whole reply does not: the server sends the next line when
     * the program is done with the last, 0.3 s each */
    struct step at[12];
    for (int i = 0; i < 6; i++) {
        at[2 * i] = (struct step){SEND, LINE("x"), 0};
        at[2 * i + 1] = (struct step){AWAIT, 0, (size_t)i + 1};
    }
    at[11] = (struct step){SEND, LAST, 0};
    reply(CHUNKED, 200, at, 12);
    double t = now();
    const char *r = ai_text_with(AI_OPTS(.on_text = slow, .on_text_arg = got_reset(&g)), "Hi");
    t = now() - t;
    expect(!r && ai_status() == AI_EHTTP && has(ai_error(), "timed out") && g.n >= 1 && g.n <= 5 && t < 1.75,
           "R7 the timeout covers the whole request, the time in on_text too (%d pieces, %.2f s)", g.n, t);
    /* and when the whole reply has arrived before the first piece is handled */
    for (int f = CHUNKED; f <= TO_CLOSE; f += f == CHUNKED ? LENGTH - CHUNKED : 1) {
        REPLY((enum framing)f, {SEND, LINE("x") LINE("x") LINE("x") LINE("x") LINE("x") LINE("x") LAST, 0});
        t = now();
        r = ai_text_with(AI_OPTS(.on_text = slow, .on_text_arg = got_reset(&g)), "Hi");
        t = now() - t;
        expect(!r && ai_status() == AI_EHTTP && has(ai_error(), "timed out") && g.n >= 1 && g.n <= 5 && t < 1.75,
               "R7 the time in on_text counts when the whole reply is there, %s (%d pieces, %.2f s)", framing_name[f], g.n, t);
    }
    free(g.text);
}

/* ---- R8: cancelling ------------------------------------------------------------------- */

static void g_cancel(void) {
    static const enum framing f[] = {CHUNKED, ONE_CHUNK, BYTES, LENGTH, TO_CLOSE};
    static const char *const sofar[] = {"", "a", "ab", "abc"};
    static const int rcs[] = {1, -1, 256};
    struct got g = {0};
    use_server();
    for (size_t i = 0; i < sizeof f / sizeof f[0]; i++)
        for (int k = 1; k <= 3; k++)
            for (int hold = 0; hold < 2; hold++) {
                /* hold: the server has more to say and waits for the client to hang up; else the
                 * whole reply is there already */
                struct step held[5] = {{SEND, LINE("a"), 0}, {SEND, LINE("b"), 0}, {SEND, LAST_TEXT("c") "\n", 0}};
                held[k] = (struct step){HOLD, 0, 0};
                held[k + 1] = (struct step){SEND, LINE("never") LAST, 0};
                struct step all[] = {{SEND, LINE("a") LINE("b") LAST_TEXT("c") "\n", 0}};
                works(&g); /* the cancelled call uses a connection that was kept */
                int conns = read_of(&S.conns), closed = read_of(&S.closed), posts = read_of(&S.posts);
                if (hold) reply(f[i], 200, held, k + 2);
                else reply(f[i], 200, all, 1);
                const char *r = ask_stop(&g, k, rcs[k - 1]);
                int ok = failed(&g, r, AI_ECANCEL, sofar[k]) && g.n == k;
                ok = ok && (f[i] == TO_CLOSE && !hold ? 1 : wait_for(&S.closed, closed + 1)) && !read_of(&S.late);
                int next = works(&g);
                expect(ok && next && read_of(&S.conns) == conns + 1 && read_of(&S.posts) == posts + 2,
                       "R8 cancel at piece %d of 3, %s, %s: closed, not asked again, the next call has a new connection", k,
                       framing_name[f[i]], hold ? "the rest held back" : "the whole reply there");
                forget();
            }

    /* in the middle of what one read brings, one byte at a time */
    memset(&cuts, 0, sizeof cuts);
    cuts.most = 1;
    REPLY(CHUNKED, {SEND, LINE("a") LINE("b") LAST_TEXT("c") "\n", 0});
    const char *r = ask_stop(&g, 2, 1);
    expect(failed(&g, r, AI_ECANCEL, "ab"), "R8 cancel, read one byte at a time");
    memset(&cuts, 0, sizeof cuts);
    REPLY(CHUNKED, {SEND, LINE("a") "{\"error\":\"boom\"}\n", 0});
    r = ask_stop(&g, 1, 1);
    expect(failed(&g, r, AI_ECANCEL, "a"), "R8 an error after the piece that cancelled does not count");
    forget();

    /* a conversation */
    ai_chat *c = talk(&g, 2);
    got_reset(&g);
    r = ai_chat_run(c);
    expect(whole(&g, r, "Echo: Weather in Perth?") && ai_chat_len(c) == 2 && ai_chat_user(c, "%s", "And now?") == TLD_OK,
           "R1 a conversation streams");
    forget();
    for (int k = 1; k <= 3; k++) {
        REPLY(CHUNKED, {SEND, THINK("t") LINE("a") CALLS(CALL("Oslo")) LINE("b") LAST_TEXT("c") "\n", 0});
        got_reset(&g);
        g.stop_at = k;
        g.stop_rc = 1;
        r = ai_chat_run(c);
        expect(failed(&g, r, AI_ECANCEL, sofar[k]) && ai_chat_len(c) == 3 && ai_chat_calls(c) == 0 && read_of(&S.nbody) == k,
               "R8 R9 a run cancelled at piece %d: the conversation as it was, one request", k);
    }
    got_reset(&g);
    r = ai_chat_run(c);
    expect(whole(&g, r, "Echo: And now?") && ai_chat_len(c) == 4 && !strcmp(body(0), body(3)),
           "R8 the next run sends the same request and works");
    ai_chat_free(c);
    forget();
    free(g.text);
}

/* ---- R9: retries ---------------------------------------------------------------------- */

static void g_retry(void) {
    struct got g = {0};
    use_server();
    static const struct {
        const char *what;
        int status;
        const char *body;
        int st, requests;   /* of a run with .max_retries = 2 that gets this reply every time */
        const char *pieces;
    } cases[] = {
        {"an error line first", 200, "{\"error\":\"boom\"}\n", AI_EHTTP, 3, ""},
        {"thinking, then an error", 200, THINK("hm") "{\"error\":\"boom\"}\n", AI_EHTTP, 3, ""},
        {"empty contents, then an error", 200, LINE("") LINE("") "{\"error\":\"boom\"}\n", AI_EHTTP, 3, ""},
        {"a tool call, then an error", 200, CALLS(CALL("Oslo")) "{\"error\":\"boom\"}\n", AI_EHTTP, 3, ""},
        {"a piece, then an error", 200, LINE("a") "{\"error\":\"boom\"}\n", AI_EHTTP, 1, "a"},
        {"a piece, then no end", 200, LINE("a"), AI_EHTTP, 1, "a"},
        {"a piece, then no JSON", 200, LINE("a") "junk\n", AI_EPARSE, 1, "a"},
        {"no end", 200, "\n", AI_EHTTP, 3, ""},
        {"no JSON", 200, "junk\n", AI_EPARSE, 3, ""},
        {"status 500", 500, "{\"error\":\"boom\"}", AI_EHTTP, 3, ""},
        {"a tool that is not there", 200, CALLS("{\"function\":{\"name\":\"nope\",\"arguments\":{}}}") LAST, AI_ESCHEMA, 3, ""},
        {"arguments that do not fit", 200, CALLS("{\"function\":{\"name\":\"weather\",\"arguments\":{}}}") LAST, AI_ESCHEMA, 3, ""},
        {"tool_calls that are no array", 200, MSG(",\"content\":\"\",\"tool_calls\":{}", "\"done\":false") "\n" LAST, AI_ESCHEMA, 3, ""},
        {"text, then arguments that do not fit", 200, LINE("a") CALLS("{\"function\":{\"name\":\"weather\",\"arguments\":{}}}") LAST,
         AI_ESCHEMA, 1, "a"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        const struct step at = {SEND, cases[i].body, 0};
        for (int k = 0; k < 4; k++) reply(CHUNKED, cases[i].status, &at, 1);
        ai_chat *c = talk(&g, 2);
        got_reset(&g);
        const char *r = ai_chat_run(c);
        int n = read_of(&S.nbody);
        expect(failed(&g, r, cases[i].st, cases[i].pieces) && n == cases[i].requests && ai_chat_len(c) == 1 && ai_chat_calls(c) == 0,
               "R9 %s: %d request(s) (%d)", cases[i].what, cases[i].requests, n);
        forget();
        got_reset(&g);
        r = ai_chat_run(c);
        expect(whole(&g, r, "Echo: Weather in Perth?"), "     and the conversation goes on");
        ai_chat_free(c);
        forget();
    }

    ai_chat *c = talk(&g, 0);
    REPLY(CHUNKED, {SEND, "{\"error\":\"boom\"}\n", 0});
    got_reset(&g);
    expect(!ai_chat_run(c) && read_of(&S.nbody) == 1, "R9 no retry with .max_retries = 0");
    ai_chat_free(c);
    forget();

    c = talk(&g, 2);
    REPLY(CHUNKED, {SEND, THINK("no") "{\"error\":\"boom\"}\n", 0});
    REPLY(CHUNKED, {SEND, "junk\n", 0});
    REPLY(CHUNKED, {SEND, THINK("yes") LINE("a") LINE("b") LAST, 0});
    got_reset(&g);
    const char *r = ai_chat_run(c);
    expect(whole(&g, r, "ab") && read_of(&S.nbody) == 3 && eq(ai_last()->thinking, "yes") && !strcmp(body(0), body(1)) &&
               !strcmp(body(1), body(2)),
           "R9 the third attempt succeeds: its pieces only, the same request each time");
    ai_chat_free(c);
    forget();

    c = talk(&g, 2);
    REPLY(CHUNKED, {SEND, "{\"error\":\"first\"}\n", 0});
    REPLY(CHUNKED, {SEND, LINE("a") "{\"error\":\"second\"}\n", 0});
    got_reset(&g);
    r = ai_chat_run(c);
    expect(failed(&g, r, AI_EHTTP, "a") && has(ai_error(), "second") && read_of(&S.nbody) == 2,
           "R9 the second attempt delivers a piece and fails: that failure, no third attempt");
    ai_chat_free(c);
    forget();

    REPLY(CHUNKED, {SEND, "{\"error\":\"boom\"}\n", 0});
    r = ask(&g);
    expect(failed(&g, r, AI_EHTTP, "") && read_of(&S.nbody) == 1, "R9 ai_text_with is not retried");
    forget();

    /* a connection that was kept and turns out to be closed */
#define NOTHING {CUT, 0, 0}
    int conns, kept;
    for (kept = 1; kept >= 0; kept--) {
        if (kept) works(&g);
        else ai__idle_close(0);
        forget();
        conns = read_of(&S.conns);
        REPLY(BARE, NOTHING);
        REPLY(CHUNKED, {SEND, LINE("a") LINE("b") LAST, 0});
        r = ask(&g);
        if (kept)
            expect(whole(&g, r, "ab") && read_of(&S.nbody) == 2 && read_of(&S.conns) == conns + 1 && !strcmp(body(0), body(1)),
                   "R9 a kept connection closed without a reply: sent once more, each piece once");
        else
            expect(failed(&g, r, AI_EHTTP, "") && read_of(&S.nbody) == 1, "R9 a new connection closed without a reply: not sent again");
        forget();
    }
    static const struct { const char *what; struct step at; const char *pieces; } cut[] = {
        {"after one byte", {RAW, "H", 0}, ""},
        {"after the header", {RAW, CHUNKED_HEAD, 0}, ""},
        {"after a blank line", {RAW, HEAD("Content-Length: 900\r\n") "\n", 0}, ""},
        {"after a piece", {RAW, HEAD("Content-Length: 900\r\n") LINE("a"), 0}, "a"},
    };
    for (size_t i = 0; i < sizeof cut / sizeof cut[0]; i++) {
        works(&g);
        forget();
        conns = read_of(&S.conns);
        reply(BARE, 200, (const struct step[]){cut[i].at, NOTHING}, 2);
        r = ask(&g);
        expect(failed(&g, r, AI_EHTTP, cut[i].pieces) && read_of(&S.nbody) == 1 && read_of(&S.conns) == conns && works(&g) &&
                   read_of(&S.conns) == conns + 1,
               "R9 a kept connection closed %s: not sent again", cut[i].what);
        forget();
    }
    free(g.text);
}

/* ---- R6: the joined reply is the reply without streaming ------------------------------ */

struct turn { const char *what, *whole, *lines; };
static const struct turn turns[] = {
    {"thinking, text and calls over several lines",
     WHOLE(",\"content\":\"I will \xe2\x82\xac look.\",\"thinking\":\"Two cities, then.\",\"tool_calls\":[" CALL("Perth") ","
           CALL("Z\xc3\xbcrich") "," CALL("Oslo") "]"),
     THINK("Two ") THINK("cities") THINK(", then.") LINE("I will ") LINE("\\u20ac look.") CALLS(CALL("Perth") "," CALL("Z\xc3\xbcrich"))
         MSG(",\"tool_calls\":[" CALL("Oslo") "]", "\"done\":false") "\n" LAST},
    {"calls only", WHOLE(",\"content\":\"\",\"tool_calls\":[" CALL("Perth") "]"), CALLS(CALL("Perth")) LAST},
    {"a call on the last line", WHOLE(",\"content\":\"Hm\",\"tool_calls\":[" CALL("Perth") "," CALL("Oslo") "]"),
     LINE("Hm") CALLS(CALL("Perth")) MSG(",\"content\":\"\",\"tool_calls\":[" CALL("Oslo") "]", END) "\n"},
    {"text around and after a call",
     WHOLE(",\"content\":\"One two.\",\"thinking\":\"AB\",\"tool_calls\":[{\"function\":{\"name\":\"weather\",\"arguments\":"
           "{\"city\":\"Oslo\",\"extra\":[1.5,-2,true,null,{\"k\":\"v\\n\"}]}}}]"),
     THINK("A") LINE("One ") CALLS("{\"function\":{\"name\":\"weather\",\"arguments\":{\"city\":\"Oslo\",\"extra\":"
                                   "[1.5,-2,true,null,{\"k\":\"v\\n\"}]}}}") THINK("B") LINE("two.") LAST},
    {"thinking and text", WHOLE(",\"content\":\"Fine.\",\"thinking\":\"Hm.\""), THINK("Hm.") LINE("Fi") LINE("ne.") LAST},
    {"text only", WHOLE(",\"content\":\"Fine.\""), LINE("Fi") LINE("ne.") LAST},
    {"another role", "{\"model\":\"m\",\"message\":{\"role\":\"model\",\"content\":\"Fine.\"}," END "}",
     "{\"message\":{\"role\":\"model\",\"content\":\"Fi\"},\"done\":false}\n{\"message\":{\"role\":\"model\",\"content\":\"ne.\"}," END "}\n"},
    {"nothing", WHOLE(",\"content\":\"\""), LAST},
};
#define NTURNS ((int)(sizeof turns / sizeof turns[0]))

/* what a conversation shows after one reply, and the request that follows it */
static char *story(const ai_opts *o, struct got *g, int *ok) {
    char *out = calloc(1, 16384);
    size_t n = 0;
    if (!out) abort();
#define TELL(...) n += (size_t)snprintf(out + n, 16384 - n, __VA_ARGS__)
    ai_chat *c = talk_with(o);
    if (g) got_reset(g);
    const char *r = ai_chat_run(c);
    *ok = r && (!g || whole(g, r, r));
    TELL("text %s\ntokens %ld %ld\nthinking %s\n", r ? r : ai_error(), ai_last()->prompt_tokens, ai_last()->output_tokens,
         ai_last()->thinking ? ai_last()->thinking : "(none)");
    int calls = ai_chat_calls(c);
    for (int i = 0; i < calls; i++) TELL("call %s %s\n", ai_chat_call(c, i).name, ai_chat_call(c, i).args);
    for (int i = 0; i < calls; i++) ai_chat_result(c, i, "result %d", i);
    if (!calls) ai_chat_user(c, "%s", "And then?");
    for (int i = 0; i < ai_chat_len(c); i++) {
        ai_msg m = ai_chat_msg(c, i);
        TELL("%s | %s | %s | %s\n", m.role, m.text, m.calls ? m.calls : "-", m.tool ? m.tool : "-");
    }
    if (g) got_reset(g);
    *ok = *ok && ai_chat_run(c);
#undef TELL
    ai_chat_free(c);
    return out;
}

static void g_joined(void) {
    struct got g = {0};
    use_server();
    for (int i = 0; i < NTURNS; i++) {
        int ok1, ok2;
        const struct turn *t = &turns[i];
        WHOLE_REPLY(t->whole);
        char *plain = story(AI_OPTS(.max_retries = AI_I(0)), NULL, &ok1);
        REPLY(CHUNKED, {SEND, t->lines, 0});
        char *streamed = story(AI_OPTS(.max_retries = AI_I(0), .on_text = collect, .on_text_arg = &g), &g, &ok2);
        expect(ok1 && ok2 && !strcmp(plain, streamed), "R6 %s: the same text, tokens, thinking, calls and messages", t->what);
        if (strcmp(plain, streamed)) printf("---- without on_text\n%s---- with\n%s", plain, streamed);
        expect(read_of(&S.nbody) == 4 && only_stream_differs(body(2), body(0)) && only_stream_differs(body(3), body(1)),
               "R6 R4 %s: the same first and next request", t->what);
        if (!only_stream_differs(body(3), body(1))) printf("---- without on_text\n%s\n---- with\n%s\n", body(1), body(3));
        expect(has(body(3), "\"thinking\"") == has(t->whole, "\"thinking\"") && has(body(3), "\"tool_calls\"") == has(t->whole, "\"tool_calls\""),
               "R6 %s: \"thinking\" and \"tool_calls\" only when there were any", t->what);
        free(plain);
        free(streamed);
        forget();
    }
    free(g.text);
}

/* ---- R10: the cache ------------------------------------------------------------------- */

/* Each step is a process of its own, as each run of a program is: the cache is read when a
 * process first uses it, and occurrences are counted from there. The server stays in this one. */
static char dir[256], db[300]; /* main makes the directory */
static void use_db(const char *name) { snprintf(db, sizeof db, "%s/%s", dir, name); }
static struct got G;

static int run_of(void (*fn)(void)) {
    int st = -1;
    fflush(stdout);
    pthread_mutex_lock(&S.mu); /* else a thread of the server could hold it for ever in the child */
    pid_t p = fork();
    pthread_mutex_unlock(&S.mu);
    if (p == 0) {
        alarm(4 * WAIT_S);
        bad = 0;
        ai__idle_close(0);
        if (ai_defaults(AI_CONFIG(.host = S.host, .db = db, .timeout = AI_I(2 * WAIT_S))) != TLD_OK) expect(0, "ai_defaults");
        fn();
        fflush(stdout);
        _exit(bad); /* no exit handlers: the server's threads are the parent's */
    }
    while (p > 0 && waitpid(p, &st, 0) < 0 && errno == EINTR) {}
    int ok = p > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0;
    if (!ok) {
        expect(0, "     that run of the program (wait status %d)", st);
    }
    return ok;
}
/* fn runs, and sends n chat requests */
static void run(void (*fn)(void), int n, const char *what) {
    int before = read_of(&S.chats);
    int ok = run_of(fn);
    int sent = read_of(&S.chats) - before;
    expect(ok && sent == n, "R10 %s: %d request(s) (%d)", what, n, sent);
}
static void new_db(void) {
    unlink(db);
    forget();
}
/* the cache file, or "" */
static char *file(void) {
    static char buf[65536];
    FILE *f = fopen(db, "r");
    size_t n = f ? fread(buf, 1, sizeof buf - 1, f) : 0;
    if (f) fclose(f);
    buf[n] = 0;
    return buf;
}
static int nlines(const char *s) {
    int n = 0;
    for (; *s; s++) n += *s == '\n';
    return n;
}

#define SOME_LINES THINK("h") THINK("m") LINE("Hi ") LINE("the") LINE("re") LAST
#define SOME_WHOLE WHOLE(",\"content\":\"Hi there\",\"thinking\":\"hm\"")
static int is_some(int cached) {
    return eq(ai_last()->thinking, "hm") && ai_last()->prompt_tokens == 40 && ai_last()->output_tokens == 12 &&
           ai_last()->from_cache == cached;
}
static void live_stream(void) {
    const char *r = ask(&G);
    expect(whole(&G, r, "Hi there") && G.n == 3 && is_some(0), "     streamed from the server");
}
static void live_plain(void) {
    const char *r = ai_text("Hi");
    expect(eq(r, "Hi there") && is_some(0), "     from the server, without on_text");
}
static void replay_stream(void) {
    const char *r = ask(&G);
    expect(whole(&G, r, "Hi there") && G.n == 1 && is_some(1), "     replayed with on_text: one piece, the whole text");
}
static void replay_plain(void) {
    const char *r = ai_text("Hi");
    expect(eq(r, "Hi there") && is_some(1), "     replayed without on_text");
}
static void replay_arg_only(void) {
    const char *r = ai_text_with(AI_OPTS(.on_text_arg = &G), "Hi");
    expect(eq(r, "Hi there") && is_some(1), "     replayed with on_text_arg alone");
}
static void replay_empty(void) {
    const char *r = ask(&G);
    expect(whole(&G, r, "") && G.n == 0 && ai_last()->from_cache, "     replayed: \"\" and no piece");
}
static void live_empty(void) {
    const char *r = ask(&G);
    expect(whole(&G, r, "") && !ai_last()->from_cache, "     streamed: \"\"");
}
static void failures_then_answer(void) {
    const char *r = ask_stop(&G, 2, 1);
    expect(failed(&G, r, AI_ECANCEL, "Hi the"), "     cancelled");
    r = ask(&G);
    expect(failed(&G, r, AI_EHTTP, "a"), "     an error after a piece");
    r = ask(&G);
    expect(failed(&G, r, AI_EHTTP, "a"), "     no end after a piece");
    live_stream();
}
static void cancel_replays(void) {
    for (int i = 0; i < 2; i++) {
        const char *r = ask_stop(&G, 1, 1);
        expect(failed(&G, r, AI_ECANCEL, "Hi there") && G.n == 1, "     a replay cancelled");
    }
    replay_stream();
}
static void two_answers(void) {
    const char *a = ask(&G), *b = ask(&G);
    expect(eq(a, "first") && eq(b, "second"), "     the same call twice, two answers");
}
static void two_replays(void) {
    const char *a = ai_text("Hi"), *b = ask(&G);
    expect(eq(a, "first") && whole(&G, b, "second") && G.n == 1, "     replayed in order, one of each kind");
}
static void fresh_stream(void) {
    got_reset(&G);
    const char *r = ai_text_with(AI_OPTS(.on_text = collect, .on_text_arg = &G, .fresh = 1), "Hi");
    expect(whole(&G, r, "Hi there") && G.n == 3 && is_some(0), "     .fresh = 1: from the server");
}

/* a conversation of two runs, with a tool call; what it said goes to a file to compare */
static void talk_to(const char *name, const ai_opts *o, struct got *g) {
    char path[400];
    int ok;
    char *s = story(o, g, &ok);
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "w");
    expect(ok && f && fputs(s, f) >= 0 && !fclose(f), "     a conversation of two runs, %s", name);
    free(s);
}
static void talk_stream(void) { talk_to("streamed", AI_OPTS(.on_text = collect, .on_text_arg = &G), &G); }
static void talk_plain(void) { talk_to("plain", NULL, NULL); }
static int same_talk(void) {
    static char t[2][20000];
    static const char *const names[] = {"streamed", "plain"};
    for (int i = 0; i < 2; i++) {
        char path[400];
        snprintf(path, sizeof path, "%s/%s", dir, names[i]);
        FILE *f = fopen(path, "r");
        t[i][f ? fread(t[i], 1, sizeof t[i] - 1, f) : 0] = 0;
        if (f) fclose(f);
        unlink(path);
    }
    return t[0][0] && !strcmp(t[0], t[1]);
}

/* the text of member name of the entry (one cache line) up to the next member, "" if none */
static void part(const char *entry, const char *from, const char *to, char *out, size_t n) {
    const char *a = strstr(entry, from), *b = a ? strstr(a, to) : NULL;
    snprintf(out, n, "%.*s", b ? (int)(b - a) : 0, b ? a : "");
}

static void g_cache(void) {
    char a[4][4096], b[4][4096];
    static const char *const from[] = {"{\"key\":", "\"request\":", "\"response\":", "\"message\":"};
    static const char *const to[] = {",\"request\":", ",\"response\":", ",\"seconds\":", "},"};
    use_db("cache");

    REPLY(CHUNKED, {SEND, SOME_LINES, 0});
    run(live_stream, 1, "a streamed call is stored");
    for (int i = 0; i < 4; i++) part(file(), from[i], to[i], a[i], sizeof a[i]);
    run(replay_plain, 0, "replayed without on_text");
    run(replay_stream, 0, "replayed with on_text");
    run(replay_arg_only, 0, "replayed with on_text_arg alone");
    new_db();
    WHOLE_REPLY(SOME_WHOLE);
    run(live_plain, 1, "a call without on_text is stored");
    for (int i = 0; i < 4; i++) part(file(), from[i], to[i], b[i], sizeof b[i]);
    run(replay_stream, 0, "replayed with on_text");
    run(replay_plain, 0, "replayed without on_text");
    expect(a[0][0] && !strcmp(a[0], b[0]) && has(a[1], "\"stream\":false") && !strcmp(a[1], b[1]),
           "R10 both entries have the same key, model, digest and request, with \"stream\":false");
    static const char *const kept[] = {"\"model\":\"m\"", "\"created_at\":\"2026-01-01T00:00:00Z\"", "\"done_reason\":\"stop\"",
                                       "\"done\":true", "\"total_duration\":5", "\"prompt_eval_count\":40", "\"eval_count\":12"};
    int all = 1;
    for (size_t i = 0; i < sizeof kept / sizeof kept[0]; i++) all = all && has(a[2], kept[i]) && has(b[2], kept[i]);
    expect(a[3][0] && !strcmp(a[3], b[3]) && all, "R10 R6 both have the same message and the other members of the last line");
    if (strcmp(a[3], b[3])) printf("---- streamed\n%s\n---- plain\n%s\n", a[3], b[3]);

    /* an entry as tld wrote it before on_text: key = FNV-1a 64 of endpoint, digest and body, each
     * followed by a zero byte, and the occurrence */
    new_db();
    static const char *old_body = "{\"model\":\"inkling-2-mini:latest\",\"messages\":[{\"role\":\"user\",\"content\":\"Hi\"}],"
                                  "\"stream\":false}";
    const char *parts[] = {"/api/chat", "sha256:aaa", old_body};
    uint64_t h = 1469598103934665603ULL;
    for (int i = 0; i < 3; i++)
        for (const char *p = parts[i];; p++) {
            h = (h ^ (unsigned char)*p) * 1099511628211ULL;
            if (!*p) break;
        }
    FILE *f = fopen(db, "w");
    if (!f) abort();
    fprintf(f, "{\"key\":\"%016llx#1\",\"endpoint\":\"/api/chat\",\"model\":\"inkling-2-mini:latest\",\"digest\":\"sha256:aaa\","
               "\"request\":%s,\"response\":%s,\"seconds\":1.5,\"created\":\"2026-01-01T00:00:00Z\"}\n",
            (unsigned long long)h, old_body, SOME_WHOLE);
    fclose(f);
    run(replay_plain, 0, "an entry written by hand in the old format, without on_text");
    run(replay_stream, 0, "an entry written by hand in the old format, with on_text");
    run(cancel_replays, 0, "a cancelled replay gives its occurrence back");
    expect(nlines(file()) == 1, "R10 and stores nothing");
    REPLY(CHUNKED, {SEND, SOME_LINES, 0});
    run(fresh_stream, 1, ".fresh = 1 skips the lookup");
    expect(nlines(file()) == 2, "R10 its answer is stored");

    new_db();
    REPLY(CHUNKED, {SEND, SOME_LINES, 0});
    REPLY(CHUNKED, {SEND, LINE("a") "{\"error\":\"boom\"}\n", 0});
    REPLY(CHUNKED, {SEND, LINE("a"), 0});
    REPLY(CHUNKED, {SEND, SOME_LINES, 0});
    run(failures_then_answer, 4, "cancelled, failed, answered");
    expect(nlines(file()) == 1 && has(file(), "#1\""), "R10 only the answer is stored, as the first occurrence");
    run(replay_stream, 0, "and it is replayed at once");

    new_db();
    REPLY(CHUNKED, {SEND, LINE("fi") LINE("rst") LAST, 0});
    REPLY(CHUNKED, {SEND, LINE("second") LAST, 0});
    run(two_answers, 2, "the same call twice");
    run(two_replays, 0, "each occurrence has its answer");

    new_db();
    REPLY(CHUNKED, {SEND, LAST, 0});
    run(live_empty, 1, "an empty reply");
    run(replay_empty, 0, "an empty reply replayed");

    for (int first = 0; first < 2; first++) {
        new_db();
        if (first) WHOLE_REPLY(turns[0].whole);
        else REPLY(CHUNKED, {SEND, turns[0].lines, 0});
        run(first ? talk_plain : talk_stream, 2, first ? "a conversation without on_text" : "a streamed conversation");
        run(first ? talk_stream : talk_plain, 0, first ? "replayed with on_text" : "replayed without on_text");
        expect(same_talk(), "R10 R6 the same text, thinking, calls and messages");
    }
    unlink(db);
    forget();
}

/* ---- R11: ai_config.send --------------------------------------------------------------- */

struct program {
    const char *emit[8];   /* what it emits, in order; "(null)" is NULL */
    int nemit;
    const char *reply;
    int rc, status;
    int heed;              /* stop when emit says so */
    /* what it saw */
    int posts, chats, with_emit, wrong;
    int got[8];            /* what emit returned */
    int n[8];              /* pieces that on_text had got when emit returned */
    struct got *g;
    char *body[16];
    int nbody;
};

static int give(char **reply, const char *s) {
    if (!s) return 0;
    *reply = strdup(s);
    return *reply ? 0 : 1;
}

static int program(void *arg, const char *method, const char *path, const char *body, double timeout, ai_text_fn emit,
                   void *emit_arg, int *status, char **reply) {
    struct program *p = arg;
    if (*status || *reply || timeout <= 0) p->wrong++;
    *status = 200;
    if (!strcmp(method, "GET")) {
        if (emit) p->wrong++;
        return give(reply, "{\"models\":[{\"name\":\"inkling-2-mini:latest\",\"digest\":\"sha256:aaa\"},"
                           "{\"name\":\"autotrust-jev:latest\",\"digest\":\"sha256:bbb\"},"
                           "{\"name\":\"embeddinggemma-2:latest\",\"digest\":\"sha256:ccc\"}]}");
    }
    p->posts++;
    if (p->nbody < 16) p->body[p->nbody++] = strdup(body);
    if (strcmp(path, "/api/chat")) {
        if (emit) p->wrong++;
        return give(reply, strcmp(path, "/api/embed") ? "{\"answers\":{\"q\":{\"noul\":0.9}}}" : "{\"embeddings\":[[1,0]]}");
    }
    p->chats++;
    if (emit) p->with_emit++;
    if (strstr(body, "\"format\":")) return give(reply, WHOLE(",\"content\":\"{\\\"title\\\":\\\"t\\\",\\\"n\\\":3}\""));
    for (int i = 0; emit && i < p->nemit; i++) {
        p->got[i] = emit(emit_arg, eq(p->emit[i], "(null)") ? NULL : p->emit[i]);
        p->n[i] = p->g->n;
        if (p->got[i] && p->heed) break;
    }
    *status = p->status ? p->status : 200;
    int rc = give(reply, p->reply);
    return p->rc ? p->rc : rc;
}

static void use_program(struct program *p) {
    if (ai_defaults(AI_CONFIG(.send = program, .send_arg = p, .db = "off")) != TLD_OK) expect(0, "ai_defaults with .send");
}
static struct program *renew(struct program *p, struct got *g) {
    for (int i = 0; i < p->nbody; i++) free(p->body[i]);
    *p = (struct program){.g = g, .heed = 1, .reply = WHOLE(",\"content\":\"abc\",\"thinking\":\"hm\"")};
    return p;
}
static struct program *emits(struct program *p, struct got *g, const char *const *what) {
    renew(p, g);
    for (; what[p->nemit]; p->nemit++) p->emit[p->nemit] = what[p->nemit];
    return p;
}

static void g_send(void) {
    struct got g = {0};
    struct program p = {0};
    const char *r;
    use_program(renew(&p, &g));

    /* NULL where nothing streams */
    ai_opts o = {.on_text = never};
    struct fix x;
    const char *texts[] = {"a"};
    never_calls = 0;
    expect(ai_text("Hi") && ai_fill_with(&o, &x, fix, "%s", "f") == TLD_OK && ai_yesno_with(&o, "q", "s") == 0.9 &&
               ai_embed_all_with(&o, texts, 1).x && p.posts == 4 && p.with_emit == 0 && !p.wrong && !never_calls,
           "R11 R1 emit is NULL for GET, ai_text, ai_fill, ai_yesno and ai_embed_all");
    renew(&p, &g);
    expect(ai_text("Hi") && ask(&g) && p.with_emit == 1 && p.nbody == 2 && !strcmp(p.body[0], p.body[1]) &&
               has(p.body[0], "\"stream\":false"),
           "R11 the body is the same with on_text, \"stream\":false");

    emits(&p, &g, PIECES("a", "b", "c"));
    r = ask(&g);
    expect(whole(&g, r, "abc") && pieces_are(&g, PIECES("a", "b", "c")) && p.n[0] == 1 && p.n[1] == 2 && p.n[2] == 3 &&
               !p.got[0] && !p.got[1] && !p.got[2] && eq(ai_last()->thinking, "hm") && ai_last()->output_tokens == 12,
           "R11 each piece is delivered when it is emitted, and nothing after");
    emits(&p, &g, PIECES("(null)", "a", "", "(null)", "bc", ""));
    r = ask(&g);
    expect(whole(&g, r, "abc") && pieces_are(&g, PIECES("a", "bc")) && !p.got[0] && !p.got[2] && !p.got[3] && !p.got[5],
           "R11 emit ignores NULL and \"\" and returns 0");
    renew(&p, &g);
    r = ask(&g);
    expect(whole(&g, r, "abc") && g.n == 1, "R11 a function that emits nothing: its reply is one piece");
    emits(&p, &g, PIECES("", "(null)"));
    r = ask(&g);
    expect(whole(&g, r, "abc") && g.n == 1, "R11 one that emits only NULL and \"\" too");
    renew(&p, &g)->reply = WHOLE(",\"content\":\"\"");
    r = ask(&g);
    expect(whole(&g, r, ""), "R11 an empty reply: no piece");
    emits(&p, &g, PIECES("other"))->reply = WHOLE(",\"content\":\"abc\"");
    r = ask(&g);
    expect(eq(r, "abc") && !strcmp(g.text, "other") && g.n == 1, "R11 the reply counts for the result, not what was emitted");

    /* cancelling */
    for (int heed = 0; heed < 2; heed++)
        for (int k = 1; k <= 3; k++) {
            static const char *const sofar[] = {"", "a", "ab", "abc"};
            emits(&p, &g, PIECES("a", "b", "c", "d"))->heed = heed;
            r = ask_stop(&g, k, k == 2 ? -1 : 256);
            int ok = failed(&g, r, AI_ECANCEL, sofar[k]) && g.n == k && p.posts == 1;
            for (int i = 0; i < 4; i++) ok = ok && (i < k - 1 ? p.got[i] == 0 : heed && i >= k ? 1 : p.got[i] != 0);
            expect(ok, "R11 R8 cancel at piece %d, the function %s: emit says so from then on", k, heed ? "stops" : "goes on");
        }
    static const struct { const char *what; int rc, status; const char *reply; } after[] = {
        {"a complete reply", 0, 200, WHOLE(",\"content\":\"abc\"")}, {"no reply", 0, 200, NULL},
        {"a failure", 1, 0, "stopped"}, {"status 500", 0, 500, "{\"error\":\"boom\"}"}, {"no JSON", 0, 200, "junk"},
        {"status 404, not found", 0, 404, "{\"error\":\"not found\"}"},
    };
    for (size_t i = 0; i < sizeof after / sizeof after[0]; i++) {
        emits(&p, &g, PIECES("a"));
        p.rc = after[i].rc;
        p.status = after[i].status;
        p.reply = after[i].reply;
        r = ask_stop(&g, 1, 1);
        expect(failed(&g, r, AI_ECANCEL, "a"), "R11 cancelled, then the function returns %s: AI_ECANCEL", after[i].what);
    }
    renew(&p, &g);
    r = ask_stop(&g, 1, 1);
    expect(failed(&g, r, AI_ECANCEL, "abc"), "R11 R8 cancel at the piece that is the whole reply");
    renew(&p, &g);
    expect(whole(&g, ask(&g), "abc"), "R8 the next call works");

    /* failures, of a call and of a conversation */
    static const struct { const char *what; int rc, status; const char *reply; int st; const char *want; } fails[] = {
        {"a failure with a message", 1, 0, "cannot go on", AI_EHTTP, "cannot go on"},
        {"status 500", 0, 500, "{\"error\":\"boom\"}", AI_EHTTP, "HTTP 500: boom"},
        {"status 500 with a reply", 0, 500, WHOLE(",\"content\":\"never\""), AI_EHTTP, "HTTP 500"},
        {"no reply", 0, 200, NULL, AI_EHTTP, "without a reply"},
        {"no JSON", 0, 200, "junk", AI_EPARSE, "not a JSON object"},
    };
    for (size_t i = 0; i < sizeof fails / sizeof fails[0]; i++)
        for (int emitted = 0; emitted < 2; emitted++) {
            if (emitted) emits(&p, &g, PIECES("a", "b"));
            else renew(&p, &g);
            p.rc = fails[i].rc;
            p.status = fails[i].status;
            p.reply = fails[i].reply;
            r = ask(&g);
            expect(failed(&g, r, fails[i].st, emitted ? "ab" : "") && has(ai_error(), fails[i].want), "R11 %s, %s: that failure",
                   fails[i].what, emitted ? "after two pieces" : "nothing emitted");
            p.posts = 0;
            ai_chat *c = talk(&g, 2);
            got_reset(&g);
            r = ai_chat_run(c);
            expect(failed(&g, r, fails[i].st, emitted ? "ab" : "") && p.posts == (emitted ? 1 : 3) && ai_chat_len(c) == 1,
                   "R11 R9 %s, %s: %s", fails[i].what, emitted ? "after two pieces" : "nothing emitted",
                   emitted ? "no retry" : "three attempts");
            ai_chat_free(c);
        }
    emits(&p, &g, PIECES("a"))->reply = WHOLE(",\"content\":\"a\",\"tool_calls\":[{\"function\":{\"name\":\"nope\",\"arguments\":{}}}]");
    ai_chat *c = talk(&g, 2);
    got_reset(&g);
    r = ai_chat_run(c);
    expect(failed(&g, r, AI_ESCHEMA, "a") && p.posts == 1 && ai_chat_len(c) == 1, "R11 R9 a reply that does not fit, after a piece: no retry");
    ai_chat_free(c);
    renew(&p, &g)->reply = WHOLE(",\"content\":\"a\",\"tool_calls\":[{\"function\":{\"name\":\"nope\",\"arguments\":{}}}]");
    c = talk(&g, 2);
    got_reset(&g);
    r = ai_chat_run(c);
    expect(failed(&g, r, AI_ESCHEMA, "a") && p.posts == 1, "R11 R9 the same when the reply was delivered as one piece");
    ai_chat_free(c);
    emits(&p, &g, PIECES("a"));
    c = talk(&g, 2);
    got_reset(&g);
    g.stop_at = 1;
    g.stop_rc = 1;
    r = ai_chat_run(c);
    expect(failed(&g, r, AI_ECANCEL, "a") && p.posts == 1 && ai_chat_len(c) == 1, "R11 R9 a cancelled run is not retried");
    ai_chat_free(c);

    /* the same conversation as with a server that does not stream */
    for (int i = 0; i < NTURNS; i++) {
        char *s[2];
        int ok[2];
        for (int with = 0; with < 2; with++) {
            renew(&p, &g)->reply = turns[i].whole;
            /* the next reply answers in text: the conversation then ends */
            s[with] = with ? story(AI_OPTS(.max_retries = AI_I(0), .on_text = collect, .on_text_arg = &g), &g, &ok[with])
                           : story(AI_OPTS(.max_retries = AI_I(0)), NULL, &ok[with]);
        }
        expect(ok[0] && ok[1] && !strcmp(s[0], s[1]), "R11 R6 a conversation, %s", turns[i].what);
        free(s[0]);
        free(s[1]);
    }
    renew(&p, &g);
    free(g.text);
}

static struct program P;
static void as_program(void) {
    renew(&P, &G)->reply = SOME_WHOLE;
    if (ai_defaults(AI_CONFIG(.send = program, .send_arg = &P, .db = db)) != TLD_OK) expect(0, "ai_defaults with .send");
}
static void program_stream(void) {
    as_program();
    P.emit[0] = "Hi ", P.emit[1] = "there", P.nemit = 2;
    expect(whole(&G, ask(&G), "Hi there") && G.n == 2 && P.posts == 1, "     answered by the function, with on_text");
}
static void program_plain(void) {
    as_program();
    expect(eq(ai_text("Hi"), "Hi there") && P.posts == 1, "     answered by the function, without on_text");
}
static void program_replays(void) {
    as_program();
    replay_stream();
    expect(P.posts == 0, "     the function was not asked");
}
static void program_replays_plain(void) {
    as_program();
    replay_plain();
    expect(P.posts == 0, "     the function was not asked");
}
static void program_cancels(void) {
    as_program();
    P.emit[0] = "Hi ", P.nemit = 1;
    expect(failed(&G, ask_stop(&G, 1, 1), AI_ECANCEL, "Hi ") && P.posts == 1, "     cancelled");
    P.nemit = 0;
    expect(failed(&G, ask_stop(&G, 1, 1), AI_ECANCEL, "Hi there") && P.posts == 2, "     cancelled at the whole reply");
    expect(whole(&G, ask(&G), "Hi there") && P.posts == 3, "     and answered");
}

static void g_send_cache(void) { /* the digests are the server's, so entries can be exchanged with it too */
    use_db("cache-send");
    run(program_stream, 0, "a function's streamed reply is stored");
    run(program_replays_plain, 0, "replayed without on_text");
    run(program_replays, 0, "replayed with on_text");
    run(replay_stream, 0, "replayed for a call to the server with the same digest");
    new_db();
    run(program_plain, 0, "a function's reply is stored");
    run(program_replays, 0, "replayed with on_text");
    new_db();
    REPLY(CHUNKED, {SEND, SOME_LINES, 0});
    run(live_stream, 1, "a server's streamed reply is stored");
    run(program_replays, 0, "replayed for a function with the same digest");
    new_db();
    run(program_cancels, 0, "a cancelled call to a function");
    expect(nlines(file()) == 1 && has(file(), "#1\""), "R10 only the answer is stored, as the first occurrence");
    unlink(db);
}

/* ---- R12: threads ---------------------------------------------------------------------- */

#define NT 8
static struct {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int in, want, out; /* threads that are in on_text for the first time; how many must be; waits that ran out */
    int inside, leave; /* for one stream that stays in on_text */
} M = {.mu = PTHREAD_MUTEX_INITIALIZER, .cv = PTHREAD_COND_INITIALIZER};

static int m_until(const int *v, int n) {
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_sec += WAIT_S;
    while (*v < n)
        if (pthread_cond_timedwait(&M.cv, &M.mu, &t) == ETIMEDOUT) return *v >= n;
    return 1;
}

struct stream { int i, ok, first; struct got g; };

/* the first piece of each stream waits until every stream has got its first piece */
static int meet(void *arg, const char *piece) {
    struct stream *s = arg;
    if (s->first++ == 0) {
        pthread_mutex_lock(&M.mu);
        M.in++;
        pthread_cond_broadcast(&M.cv);
        if (!m_until(&M.in, M.want)) M.out++;
        pthread_mutex_unlock(&M.mu);
    }
    return collect(&s->g, piece);
}

static void *stream_job(void *arg) {
    struct stream *s = arg;
    char want[64];
    snprintf(want, sizeof want, "Echo: job %d", s->i);
    got_reset(&s->g);
    const char *r = ai_text_with(AI_OPTS(.on_text = meet, .on_text_arg = s), "job %d", s->i);
    s->ok = whole(&s->g, r, want);
    return NULL;
}

static int streams_meet(void) {
    static struct stream s[NT];
    pthread_t t[NT];
    int ok = 1;
    pthread_mutex_lock(&M.mu);
    M.in = M.out = 0;
    M.want = NT;
    pthread_mutex_unlock(&M.mu);
    for (int i = 0; i < NT; i++) {
        s[i].i = i;
        s[i].first = 0;
        if (pthread_create(&t[i], NULL, stream_job, &s[i])) abort();
    }
    for (int i = 0; i < NT; i++) {
        pthread_join(t[i], NULL);
        ok = ok && s[i].ok;
        free(s[i].g.text);
        s[i].g.text = NULL;
    }
    pthread_mutex_lock(&M.mu);
    ok = ok && M.out == 0;
    pthread_mutex_unlock(&M.mu);
    return ok;
}

static int echo_program(void *arg, const char *method, const char *path, const char *body, double timeout, ai_text_fn emit,
                        void *emit_arg, int *status, char **reply) {
    char out[512], text[128] = "";
    (void)arg, (void)timeout;
    *status = 200;
    if (*method == 'G') return give(reply, "{\"models\":[{\"name\":\"inkling-2-mini:latest\",\"digest\":\"sha256:p\"}]}");
    const char *p = strstr(body, "\"content\":\"");
    if (strcmp(path, "/api/chat") || !p) return 1;
    snprintf(text, sizeof text, "%.*s", (int)strcspn(p + 11, "\""), p + 11);
    if (emit && (emit(emit_arg, "Echo: ") || emit(emit_arg, text))) return 1;
    snprintf(out, sizeof out, WHOLE(",\"content\":\"Echo: %s\""), text);
    return give(reply, out);
}

/* on_text that stays inside until it is let go */
static int stay(void *arg, const char *piece) {
    pthread_mutex_lock(&M.mu);
    M.inside++;
    pthread_cond_broadcast(&M.cv);
    if (!m_until(&M.leave, 1)) M.out++;
    pthread_mutex_unlock(&M.mu);
    return collect(arg, piece);
}
static void *stay_job(void *arg) {
    struct got *g = got_reset(arg);
    const char *r = ai_text_with(AI_OPTS(.on_text = stay, .on_text_arg = g), "Hi");
    return whole(g, r, "Echo: Hi") ? arg : NULL;
}
static void *others_job(void *arg) { /* every part of tld.h with a lock of its own */
    const ai_config *c = arg;
    struct got g = {0};
    const char *t = "a";
    int server = c->send == NULL;
    int ok = ai_text("Hi") && ai_defaults(c) == TLD_OK && works(&g) && ai_fmt("%d", 1) &&
             (!server || (ai_embed(t).x && ai_yesno("q?", "s") >= 0));
    ai_chat *k = talk(&g, 0);
    got_reset(&g);
    ok = ok && ai_chat_run(k) && ai_status() == AI_OK;
    ai_chat_free(k);
    free(g.text);
    return ok ? arg : NULL;
}
static int others_go_on(const ai_config *c) {
    static struct got g;
    pthread_t a, b;
    void *ra = NULL, *rb = NULL;
    pthread_mutex_lock(&M.mu);
    M.inside = M.leave = M.out = 0;
    pthread_mutex_unlock(&M.mu);
    if (pthread_create(&a, NULL, stay_job, &g)) abort();
    pthread_mutex_lock(&M.mu);
    int in = m_until(&M.inside, 1);
    pthread_mutex_unlock(&M.mu);
    if (pthread_create(&b, NULL, others_job, (void *)(uintptr_t)c)) abort();
    /* were a lock held, b could not end before a leaves, which it does by itself after WAIT_S */
    pthread_join(b, &rb);
    pthread_mutex_lock(&M.mu);
    M.leave = 1;
    int out = M.out;
    pthread_cond_broadcast(&M.cv);
    pthread_mutex_unlock(&M.mu);
    pthread_join(a, &ra);
    free(g.text);
    g.text = NULL;
    return in && ra && rb && out == 0;
}

static void in_threads(const ai_config *c, const char *how) {
    expect(ai_defaults(c) == TLD_OK, "%s", how);
    expect(streams_meet(), "R12 %d streams, all in on_text at once, %s", NT, how);
    expect(others_go_on(c), "R12 other calls and ai_defaults go on while a stream is in on_text, %s", how);
}

static void g_threads(void) {
    use_server();
    in_threads(AI_CONFIG(.host = S.host, .db = "off", .timeout = AI_I(4 * WAIT_S)), "from the server");
    in_threads(AI_CONFIG(.send = echo_program, .db = "off"), "from a function of the program");
}

/* Runs twice, in two processes, since the cache is read when a process first uses it. */
static void g_threads_cache(void) {
    use_db("cache-threads");
    int replay = access(db, F_OK) == 0, before = read_of(&S.chats);
    in_threads(AI_CONFIG(.host = S.host, .db = db, .timeout = AI_I(4 * WAIT_S)), replay ? "replayed" : "stored in the cache");
    expect((read_of(&S.chats) == before) == replay, "R10 the requests are sent once");
    if (replay) unlink(db);
}

/* ---- R13: large replies ------------------------------------------------------------------ */

/* The text of one line, 100 bytes: long enough that copying all the text for every piece takes
 * far longer than reading it. */
#define TEN "ten bytes "
#define WORDS TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN

static double parse_time(int n) { /* of n lines, by the parser tld.h uses */
    static const char line[] = MSG(",\"content\":\"" WORDS "\"", "\"done\":false");
    double t = now();
    for (int i = 0; i < n; i++) {
        tld_json_obj *o = NULL;
        if (tld_json_parse_n(line, sizeof line - 1, &o) != TLD_OK) abort();
        tld_json_obj_free(o);
    }
    return now() - t;
}

/* The time a streamed reply may take is measured, not fixed: a multiple of what the same text
 * takes without streaming, read in as small parts, and of parsing its lines one by one. Work
 * that grows with the square of the reply takes far longer. */
static void big(const char *what, enum framing f, const char *lines, size_t nl, const char *plain, size_t np, size_t most,
                int parse, const char *want, size_t nw) {
    struct got g = {0};
    memset(&cuts, 0, sizeof cuts);
    cuts.most = most;
    REPLY(LENGTH, {SEND, plain, np});
    double t0 = now();
    const char *r = ai_text("Hi");
    double t1 = now();
    int ok = r && strlen(r) == nw && !memcmp(r, want, nw);
    double limit = 4 + 12 * ((t1 - t0) * ((double)nl / (double)np > 1 ? (double)nl / (double)np : 1) + parse_time(parse));
    REPLY(f, {SEND, lines, nl});
    t0 = now();
    r = ask(&g);
    double t = now() - t0;
    memset(&cuts, 0, sizeof cuts);
    ok = ok && r && g.len == nw && !memcmp(r, want, nw + 1) && !memcmp(g.text, want, nw + 1) && !g.wrong;
    expect(ok, "R13 %s, %s, at most %zu bytes at a time: %zu MB, every byte", what, framing_name[f], most, nl >> 20);
    expect(t < limit, "R13 in linear time (%.2f s, less than %.2f s)", t, limit);
    free(g.text);
    forget();
    ai_reset();
}

static void g_large(void) {
    const int n = SANITIZED ? 60000 : 200000;
    const size_t long_line = SANITIZED ? 6u << 20 : 16u << 20;
    static const char a[] = MSG(",\"content\":\"" WORDS "\"", "\"done\":false") "\n", last[] = LAST;
    static const char p1[] = "{\"model\":\"m\",\"message\":{\"role\":\"assistant\",\"content\":\"", p2[] = "\"}," END "}";
    use_server();

    size_t nl = (size_t)n * (sizeof a - 1) + sizeof last - 1, nw = (size_t)n * (sizeof WORDS - 1);
    char *lines = malloc(nl + 1), *plain = malloc(nw + sizeof p1 + sizeof p2), *want = malloc(nw + 1);
    if (!lines || !plain || !want) abort();
    for (int i = 0; i < n; i++) {
        memcpy(lines + (size_t)i * (sizeof a - 1), a, sizeof a - 1);
        memcpy(want + (size_t)i * (sizeof WORDS - 1), WORDS, sizeof WORDS - 1);
    }
    strcpy(lines + (size_t)n * (sizeof a - 1), last);
    want[nw] = 0;
    int np = sprintf(plain, "%s%s%s", p1, want, p2);
    big("many short lines", ONE_CHUNK, lines, nl, plain, (size_t)np, 512, n, want, nw);
    big("many short lines", LENGTH, lines, nl, plain, (size_t)np, 16384, n, want, nw);
    big("many short lines", TO_CLOSE, lines, nl, plain, (size_t)np, 512, n, want, nw);
    /* as Ollama sends them, each in a chunk of its own */
    char *chunks = malloc((size_t)n * (sizeof a + 16) + sizeof last + 256);
    if (!chunks) abort();
    size_t at = (size_t)sprintf(chunks, "%s", CHUNKED_HEAD);
    for (int i = 0; i <= n; i++) {
        const char *s = i < n ? a : last;
        at += (size_t)sprintf(chunks + at, "%zx\r\n%s\r\n", strlen(s), s);
    }
    at += (size_t)sprintf(chunks + at, "0\r\n\r\n");
    big("many short lines, a chunk each", BARE, chunks, at, plain, (size_t)np, 4096, n, want, nw);
    free(chunks);
    free(lines);
    free(plain);
    free(want);

    /* one long line, read in many parts: it must not be searched from its start each time */
    lines = malloc(long_line + sizeof p1 + sizeof p2 + 2);
    want = malloc(long_line + 1);
    if (!lines || !want) abort();
    memset(want, 'x', long_line);
    want[long_line] = 0;
    np = sprintf(lines, "%s%s%s\n", p1, want, p2);
    big("one long line", LENGTH, lines, (size_t)np, lines, (size_t)np - 1, SANITIZED ? 256 : 128, 0, want, long_line);
    big("one long line", ONE_CHUNK, lines, (size_t)np, lines, (size_t)np - 1, SANITIZED ? 256 : 128, 0, want, long_line);
    free(lines);
    free(want);
}

/* A reply over the limit, 512 MB (AI__MAX_BODY in tld.h), most of them blank lines, which nobody has to
 * keep. Half a gigabyte: a group of its own that runs only when it is named. */
static void g_limit(void) {
    struct got g = {0};
    struct step at[12] = {{SEND, LINE("one"), 0}};
    size_t part = (512u << 20) / 11 + 1;
    char *blank = malloc(part);
    if (!blank) abort();
    memset(blank, '\n', part);
    use_server();
    for (int i = 1; i < 12; i++) at[i] = (struct step){SEND, blank, part};
    for (int f = ONE_CHUNK; f <= TO_CLOSE; f++) {
        if (f == BYTES) continue;
        reply((enum framing)f, 200, at, 12);
        const char *r = ask(&g);
        expect(failed(&g, r, AI_EHTTP, "one") && has(ai_error(), "larger than") && works(&g), "R7 a reply over the size limit, %s",
               framing_name[f]);
    }
    forget(); /* the client hangs up in the middle: the server may still be sending */
    free(blank);
    free(g.text);
}

/* ---- the groups ------------------------------------------------------------------------- */

enum { NAMED = 1 /* runs only when it is named */, NOISY = 2 /* tld's ERROR lines are expected */ };
static const struct { const char *name; void (*fn)(void); int flags; const char *about; } groups[] = {
    {"request", g_request, 0, "R1 R4 R14: the requests, calls that ignore on_text"},
    {"arg", g_arg, 0, "R1: on_text_arg"},
    {"prompt", g_prompt, 0, "R3: a piece comes while the rest is held back"},
    {"split", g_split, 0, "R5: replies cut at every byte"},
    {"lines", g_lines, 0, "R2 R5 R6: lines and members out of the ordinary"},
    {"errors", g_errors, NOISY, "R7: errors before and after a piece"},
    {"timeout", g_timeout, 0, "R7: the timeout"},
    {"cancel", g_cancel, NOISY, "R8: cancelling"},
    {"retry", g_retry, NOISY, "R9: retries and the resend"},
    {"joined", g_joined, 0, "R6: conversations, compared with and without on_text"},
    {"cache", g_cache, 0, "R10: the cache"},
    {"send", g_send, NOISY, "R11: ai_config.send"},
    {"send-cache", g_send_cache, 0, "R10 R11: ai_config.send with the cache"},
    {"threads", g_threads, 0, "R12: streams at the same time"},
    {"threads-cache", g_threads_cache, 0, "R12 R10: the same, stored in the cache"},
    {"threads-cache", g_threads_cache, 0, "R12 R10: the same, replayed"},
    {"large", g_large, 0, "R13: large replies"},
    {"limit", g_limit, NAMED, "R7: a reply over the size limit (512 MB; only when named)"},
};
#define NGROUPS ((int)(sizeof groups / sizeof groups[0]))

static void too_long(int sig) {
    static const char msg[] = "BAD  the group hangs: time limit\n";
    (void)sig;
    if (write(STDOUT_FILENO, msg, sizeof msg - 1) < 0) _exit(3);
    _exit(3);
}

/* one group in a process of its own */
static int run_group(int i) {
    int st = -1;
    double t = now();
    printf("---- %s, %s\n", groups[i].name, groups[i].about);
    fflush(stdout);
    pid_t p = fork();
    if (p == 0) {
        signal(SIGALRM, too_long);
        alarm(GROUP_S);
        start();
        if (groups[i].flags & NOISY) test_expect_errors();
        groups[i].fn();
        test_expect_errors_end();
        free(G.text);
        fflush(stdout);
        exit(bad);
    }
    while (p > 0 && waitpid(p, &st, 0) < 0 && errno == EINTR) {}
    int ok = p > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0;
    if (p > 0 && WIFSIGNALED(st)) printf("BAD  %s: killed by signal %d\n", groups[i].name, WTERMSIG(st));
    printf("---- %s: %s, %.1f s\n", groups[i].name, ok ? "ok" : "FAILED", now() - t);
    fflush(stdout);
    return ok;
}

int main(int argc, char **argv) {
    char help[2048];
    size_t n = (size_t)snprintf(help, sizeof help, "Replies delivered while the model writes them, against a scripted server of its own.\n"
                                                   "\nGroups (default: all but limit):\n");
    for (int i = 0; i < NGROUPS; i++) n += (size_t)snprintf(help + n, sizeof help - n, "  %-14s %s\n", groups[i].name, groups[i].about);
    test_init_keep(&argc, argv, "[GROUP...]", help);
    static const char *const vars[] = {"TLD_AI_HOST",    "TLD_AI_LLM",     "TLD_AI_DECIDER", "TLD_AI_EMBEDDER", "TLD_AI_DB",
                                       "TLD_AI_NUM_CTX", "TLD_AI_TIMEOUT", "TLD_AI_FRESH"};
    for (size_t i = 0; i < sizeof vars / sizeof vars[0]; i++) unsetenv(vars[i]);
    signal(SIGPIPE, SIG_IGN);
    snprintf(dir, sizeof dir, "%s/ai-stream.XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    if (!mkdtemp(dir)) {
        perror("stream: a directory for the cache");
        return 1;
    }
    int fails = 0, ran = 0;
    for (int i = 0; i < NGROUPS; i++) {
        int want = argc == 1 && !(groups[i].flags & NAMED);
        for (int k = 1; k < argc; k++) want = want || !strcmp(argv[k], groups[i].name);
        if (!want) continue;
        ran++;
        fails += !run_group(i);
    }
    static const char *const files[] = {"cache", "cache-send", "cache-threads", "streamed", "plain"};
    for (size_t i = 0; i < sizeof files / sizeof files[0]; i++) { /* a group that failed may leave some */
        char path[300];
        snprintf(path, sizeof path, "%s/%s", dir, files[i]);
        unlink(path);
    }
    rmdir(dir);
    if (!ran) {
        fprintf(stderr, "stream: no such group (see -h)\n");
        return 2;
    }
    printf("%s\n", fails ? "stream: FAILED" : "stream: ok");
    return fails ? 1 : 0;
}
