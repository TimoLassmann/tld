/* unit-tpool: the checks and the benchmark of the thread pool (the tpool module of tld.h).
 *
 *   unit-tpool                                    every check at CI size ("check 4 1")
 *   unit-tpool check THREADS SCALE [NAME...]      the checks, or only the named ones
 *   unit-tpool list                               the check and workload names
 *   unit-tpool bench THREADS SCALE [WORKLOAD...]  the benchmark: TSV on stdout
 *
 * A check verifies exact results (job counts, every index covered exactly once,
 * checksums against a serial computation) and fails with a message naming it. Checks
 * are "existing" (behaviour today's pool has, which must not change) or "new" (a clause
 * of the groups specification: the changed calls C2 to C5, groups G1 to G8 and the
 * parallel for F1 to F4, quoted next to each check). When more than one check runs, each
 * runs in a child process of its own, so a crash or a hang fails that check and the
 * others still run. A hang is a failure: SIGALRM names the running check and exits 1.
 *
 * The benchmark workloads also check their results against the serial computation, so a
 * benchmark run is a correctness run too: a wrong checksum prints a FAIL row. */
#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE             /* pthread_getattr_np: the stack size of a worker */
#endif
#include "tld.h"
#include "test.h"

#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <mach/mach.h>          /* task_threads: the threads of the process */
#endif

#define USAGE_ARGS "[check THREADS SCALE [NAME...] | list | bench THREADS SCALE [WORKLOAD...]]"

#define USAGE_HELP                                                                      \
        "The checks and the benchmark of the thread pool (tpool).\n"                    \
        "\n"                                                                            \
        "  (no arguments)                     every check at CI size, the same as\n"    \
        "                                     \"check 4 1\" (what ctest runs)\n"        \
        "  check THREADS SCALE [NAME...]      the checks, or only the named ones (in\n" \
        "                                     list order), on pools of THREADS workers\n" \
        "                                     (the fork-join and parallel-for checks also\n" \
        "                                     on 2), with every size multiplied by SCALE\n" \
        "  list                               the check and workload names, one line\n" \
        "                                     each with what it covers\n"               \
        "  bench THREADS SCALE [WORKLOAD...]  the benchmark, or only the named workloads:\n" \
        "                                     one TSV row per workload and thread count\n" \
        "                                     on stdout; THREADS is a comma list\n"     \
        "                                     (1,2,4,192), \"max\" (the online CPUs) or\n" \
        "                                     \"sweep\" (1, the powers of two and the\n" \
        "                                     online CPUs)\n"                           \
        "\n"                                                                            \
        "Checks are \"existing\" (behaviour today's pool has, which must not change) or\n" \
        "\"new\" (a clause of the groups specification: the changed calls C2 to C5,\n"  \
        "groups G1 to G8, the parallel for F1 to F4). When more than one check runs, each\n" \
        "runs in a child process of its own: a crash or a hang fails that check and the\n" \
        "rest still run. A check or a benchmark point that does not finish within\n"   \
        "30 s x SCALE (at least 30 s) is a hang: the program names it and exits 1.\n"   \
        "SCALE may be below 1 (0.05) for a quick run.\n"                                \
        "\n"                                                                            \
        "Benchmark: every workload checks its result against the serial computation\n"  \
        "(a mismatch prints a FAIL row and the benchmark goes on; the exit status is 1).\n" \
        "Each point runs 3 times; threads=1 is the serial computation in the calling\n" \
        "thread (a pool has at least 2 workers), and speedup is against it (for\n"      \
        "flat-empty and ping that is a loop of direct calls, so speedup is the cost of\n" \
        "the plain calls over the pool's). At SCALE 1 a point takes 0.1 to 1 s on one\n" \
        "thread; sizes grow linearly with SCALE.\n"                                     \
        "Columns: workload threads scale reps wall_median_s wall_min_s cpu_s jobs\n"   \
        "jobs_per_s speedup imbalance csw_per_job check (imbalance: the largest\n"      \
        "per-thread_id share of the jobs over the mean; csw_per_job: the context\n"     \
        "switches of the process (getrusage) per job, which shows how many workers one\n" \
        "add wakes, C1).\n"                                                             \
        "\n"                                                                            \
        "Examples:\n"                                                                   \
        "  unit-tpool                                the CI run, about 5 s\n"           \
        "  unit-tpool list\n"                                                           \
        "  unit-tpool check 16 4                     every check on 16 workers, 4x sizes\n" \
        "  unit-tpool check 2 1 tree-chain tree-wide two checks on 2 workers\n"         \
        "  unit-tpool bench sweep 1 > tpool.tsv      a laptop: about a minute\n"        \
        "  unit-tpool bench 1,2,4 0.1 ping sleep     two workloads, small\n"            \
        "  On a 192-core machine (e.g. an AMD Threadripper):\n"                         \
        "  unit-tpool check 192 20                   every check on 192 workers, 20x sizes\n" \
        "  unit-tpool bench sweep 20 > tpool.tsv     1, 2, 4, ..., 128, 192 workers\n"  \
        "  unit-tpool bench 1,96,192 100 tree for-uneven"

/* ---- small helpers -------------------------------------------------------------------- */

static double now_s(void)
{
        struct timespec t;
        clock_gettime(CLOCK_MONOTONIC, &t);
        return (double) t.tv_sec + (double) t.tv_nsec / 1e9;
}

/* CPU seconds (user + system) of the whole process so far. */
static double cpu_s(void)
{
        struct rusage u;
        getrusage(RUSAGE_SELF, &u);
        return (double) u.ru_utime.tv_sec + (double) u.ru_utime.tv_usec / 1e6 +
               (double) u.ru_stime.tv_sec + (double) u.ru_stime.tv_usec / 1e6;
}

static void sleep_ms(double ms)
{
        struct timespec t;
        t.tv_sec = (time_t) (ms / 1000.0);
        t.tv_nsec = (long) ((ms - (double) t.tv_sec * 1000.0) * 1e6);
        while(nanosleep(&t, &t) != 0 && errno == EINTR){
        }
}

/* Sleep until time() has moved past t0: a pool made at or before t0 with a time limit of
   1e-9 minutes is then past its limit. */
static void wait_past(time_t t0)
{
        while(time(NULL) <= t0){
                sleep_ms(5);
        }
}

/* base * scale, rounded, at least 1. */
static int64_t scaled(int64_t base, double scale)
{
        double v = (double) base * scale;
        return v < 1.0 ? 1 : (int64_t) (v + 0.5);
}

/* The workers a pool asked for n has (tld_thread_pool_alloc makes n < 2 into 2). */
static int pool_threads(int n)
{
        return n < 2 ? 2 : n;
}

static double root(double x)            /* square root by Newton's method (no libm) */
{
        double r = x > 1.0 ? x : 1.0;
        for(int i = 0; i < 100; i++){
                r = 0.5 * (r + x / r);
        }
        return r;
}

static uint64_t mix(uint64_t x)         /* splitmix64 */
{
        x += 0x9e3779b97f4a7c15ULL;
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
        return x ^ (x >> 31);
}

/* CPU work: iters rounds of xorshift, a dependency chain the compiler cannot shorten. */
static uint64_t spin(uint64_t seed, int64_t iters)
{
        uint64_t x = mix(seed) | 1;
        for(int64_t i = 0; i < iters; i++){
                x ^= x << 13;
                x ^= x >> 7;
                x ^= x << 17;
        }
        return x;
}

/* A gate jobs block on until it is opened. */
struct gate {
        pthread_mutex_t m;
        pthread_cond_t c;
        int open;
};

static void gate_init(struct gate *g)
{
        pthread_mutex_init(&g->m, NULL);
        pthread_cond_init(&g->c, NULL);
        g->open = 0;
}

static void gate_wait(struct gate *g)
{
        pthread_mutex_lock(&g->m);
        while(!g->open){
                pthread_cond_wait(&g->c, &g->m);
        }
        pthread_mutex_unlock(&g->m);
}

static void gate_open(struct gate *g)
{
        pthread_mutex_lock(&g->m);
        g->open = 1;
        pthread_cond_broadcast(&g->c);
        pthread_mutex_unlock(&g->m);
}

static void gate_destroy(struct gate *g)
{
        pthread_mutex_destroy(&g->m);
        pthread_cond_destroy(&g->c);
}

/* Sleep until *n reaches want (the alarm ends a wait that never does). */
static void await_count(atomic_int *n, int want)
{
        while(atomic_load(n) < want){
                sleep_ms(1);
        }
}

/* Sleep until *n reaches want or secs pass: 1 when it did, 0 when the time ran out. */
static int await_count_for(atomic_int *n, int want, double secs)
{
        double t0 = now_s();
        while(atomic_load(n) < want){
                if(now_s() - t0 > secs){
                        return 0;
                }
                sleep_ms(1);
        }
        return 1;
}

/* Context switches (voluntary and involuntary) of the whole process so far. */
static long csw_now(void)
{
        struct rusage u;
        getrusage(RUSAGE_SELF, &u);
        return u.ru_nvcsw + u.ru_nivcsw;
}

/* The threads of the process; -1 when the system does not tell. */
static int threads_now(void)
{
#if defined(__APPLE__)
        thread_act_array_t list;
        mach_msg_type_number_t n = 0;
        if(task_threads(mach_task_self(), &list, &n) != KERN_SUCCESS){
                return -1;
        }
        for(mach_msg_type_number_t i = 0; i < n; i++){
                mach_port_deallocate(mach_task_self(), list[i]);
        }
        vm_deallocate(mach_task_self(), (vm_address_t) list, sizeof *list * n);
        return (int) n;
#elif defined(__linux__)
        FILE *f = fopen("/proc/self/status", "r");
        char line[256];
        int n = -1;
        while(f && fgets(line, sizeof line, f)){
                if(sscanf(line, "Threads: %d", &n) == 1){
                        break;
                }
        }
        if(f){
                fclose(f);
        }
        return n;
#else
        return -1;
#endif
}

/* 1 when the process is back to want threads within 2 s (joined threads can take a
   moment to disappear from the count), or when the count is unknown; 0 when not. */
static int threads_back_to(int want)
{
        double t0 = now_s();
        int n = threads_now();
        while(want >= 0 && n != want){
                if(now_s() - t0 > 2.0){
                        return 0;
                }
                sleep_ms(1);
                n = threads_now();
        }
        return 1;
}

/* ---- hangs ------------------------------------------------------------------------------ */

static const char *volatile hang_kind = "check";
static const char *volatile hang_name = "-";
static volatile unsigned hang_secs;

static void put_err(const char *s)      /* async-signal-safe */
{
        size_t n = 0;
        while(s[n]){
                n++;
        }
        if(write(STDERR_FILENO, s, n) < 0){
        }
}

static void on_alarm(int sig)
{
        char num[24];
        int i = (int) sizeof num - 1;
        unsigned v = hang_secs;
        (void) sig;
        num[i] = 0;
        do {
                num[--i] = (char) ('0' + v % 10);
                v /= 10;
        } while(v && i > 0);
        test_err_dump_();               /* stderr back, with what a capture held */
        put_err("unit-tpool: ");
        put_err(hang_kind);
        put_err(" ");
        put_err(hang_name);
        put_err(" hung: no result after ");
        put_err(num + i);
        put_err(" s\n");
        _exit(1);
}

static void hang_install(void)
{
        struct sigaction sa;
        memset(&sa, 0, sizeof sa);
        sa.sa_handler = on_alarm;
        sigemptyset(&sa.sa_mask);
        sigaction(SIGALRM, &sa, NULL);
}

/* From now on, name has secs seconds to finish. */
static void hang_arm(const char *kind, const char *name, double secs)
{
        hang_kind = kind;
        hang_name = name;
        hang_secs = (unsigned) secs;
        alarm(hang_secs);
}

/* The time a check or a benchmark point has: 30 s at CI size, growing with SCALE. */
static double hang_limit(double scale)
{
        return 30.0 * (scale > 1.0 ? scale : 1.0);
}

/* ---- what jobs report ------------------------------------------------------------------- */

/* A job cannot jump to ERROR: it counts its failures here (the first few print). */
static atomic_int job_errors;
#define JOB_FAIL(...) do {                                              \
                if(atomic_fetch_add(&job_errors, 1) < 5){               \
                        tld_error(__VA_ARGS__);                         \
                }                                                       \
        } while(0)

/* thread_id: in [0, n) and one per OS thread (each worker keeps its own). */
struct tids {
        pthread_mutex_t lock;
        int n;
        unsigned gen;
        pthread_t *who;
        char *seen;
};

static atomic_uint tids_gen;
static _Thread_local unsigned tl_gen;   /* the registry this thread has reported to */
static _Thread_local int tl_tid;        /* and the thread_id it reported */

static int tids_alloc(struct tids *t, int n)
{
        t->n = n;
        t->gen = atomic_fetch_add(&tids_gen, 1) + 1;
        t->who = calloc((size_t) n, sizeof *t->who);
        t->seen = calloc((size_t) n, 1);
        pthread_mutex_init(&t->lock, NULL);
        TEST_ASSERT(t->who && t->seen, "out of memory");
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

static void tids_free(struct tids *t)
{
        if(t->who || t->seen){
                pthread_mutex_destroy(&t->lock);
        }
        TEST_FREE(t->who);
        TEST_FREE(t->seen);
}

static void tid_note(struct tids *t, int thread_id)
{
        if(t == NULL){
                return;
        }
        if(thread_id < 0 || thread_id >= t->n){
                JOB_FAIL("a job got thread_id %d, outside [0, %d)", thread_id, t->n);
                return;
        }
        if(tl_gen == t->gen){
                if(tl_tid != thread_id){
                        JOB_FAIL("one OS thread ran jobs as thread_id %d and %d", tl_tid, thread_id);
                }
                return;
        }
        tl_gen = t->gen;
        tl_tid = thread_id;
        pthread_mutex_lock(&t->lock);
        if(t->seen[thread_id] && !pthread_equal(t->who[thread_id], pthread_self())){
                JOB_FAIL("two OS threads ran jobs as thread_id %d", thread_id);
        }
        t->seen[thread_id] = 1;
        t->who[thread_id] = pthread_self();
        pthread_mutex_unlock(&t->lock);
}

/* Index coverage: job [start, end) marks each index once; count_exact compares with the
   serial sum. */
struct count {
        int64_t n;
        atomic_int *hits;
        atomic_llong done;
        atomic_ullong sum;
        struct tids *tids;
        int64_t sleep_every;            /* jobs whose start is a multiple sleep */
        double sleep_ms;
};

static int count_alloc(struct count *c, int64_t n, struct tids *tids)
{
        memset(c, 0, sizeof *c);
        c->n = n;
        c->tids = tids;
        c->hits = malloc(sizeof *c->hits * (size_t) n);
        TEST_ASSERT(c->hits != NULL, "out of memory");
        for(int64_t i = 0; i < n; i++){
                atomic_init(&c->hits[i], 0);
        }
        atomic_init(&c->done, 0);
        atomic_init(&c->sum, 0);
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

static void count_reset(struct count *c)
{
        for(int64_t i = 0; i < c->n; i++){
                atomic_store(&c->hits[i], 0);
        }
        atomic_store(&c->done, 0);
        atomic_store(&c->sum, 0);
}

static void count_free(struct count *c)
{
        TEST_FREE(c->hits);
}

static void count_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct count *c = data;
        (void) p;
        tid_note(c->tids, thread_id);
        for(int64_t i = start; i < end; i++){
                if(i < 0 || i >= c->n){
                        JOB_FAIL("a job got index %lld, outside [0, %lld)", (long long) i, (long long) c->n);
                        return;
                }
                atomic_fetch_add(&c->hits[i], 1);
                atomic_fetch_add(&c->sum, mix((uint64_t) i));
        }
        if(c->sleep_every && start % c->sleep_every == 0){
                sleep_ms(c->sleep_ms);
        }
        atomic_fetch_add(&c->done, 1);
}

/* want jobs ran, every index exactly once, and the checksum is the serial one. */
static int count_exact(struct count *c, int64_t want, const char *what)
{
        uint64_t sum = 0;
        long long done = (long long) atomic_load(&c->done);
        TEST_ASSERT(atomic_load(&job_errors) == 0, "%s: a job reported an error", what);
        TEST_ASSERT(done == want, "%s: %lld of %lld jobs ran", what, done, (long long) want);
        for(int64_t i = 0; i < c->n; i++){
                int h = atomic_load(&c->hits[i]);
                TEST_ASSERT(h == 1, "%s: index %lld ran %d times", what, (long long) i, h);
                sum += mix((uint64_t) i);
        }
        TEST_ASSERT(atomic_load(&c->sum) == sum, "%s: the checksum differs from the serial sum", what);
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

static int add_range(tld_thread_pool *p, struct count *c, int64_t from, int64_t to)
{
        for(int64_t i = from; i < to; i++){
                TEST_RUN(tld_thread_pool_add(p, count_job, c, i, i + 1));
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

static int group_add_range(tld_thread_group *g, struct count *c, int64_t from, int64_t to)
{
        for(int64_t i = from; i < to; i++){
                TEST_RUN(tld_thread_group_add(g, count_job, c, i, i + 1));
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* ==== checks: existing behaviour ======================================================= */

/* Any signal disposition the pool might touch, before and after a pool's whole life. */
static int ck_no_signal_handlers(int nt, double scale)
{
        static const int sigs[] = {SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGABRT, SIGSEGV, SIGBUS,
                                   SIGFPE, SIGPIPE, SIGUSR1, SIGUSR2, SIGCHLD};
        enum { NS = sizeof sigs / sizeof sigs[0] };
        struct sigaction before[NS];
        struct sigaction after;
        tld_thread_pool *p = NULL;
        struct count c;
        const int64_t n = scaled(64, scale);
        memset(&c, 0, sizeof c);
        for(int i = 0; i < NS; i++){
                TEST_ASSERT(sigaction(sigs[i], NULL, &before[i]) == 0, "sigaction failed");
        }
        TEST_RUN(count_alloc(&c, n, NULL));
        TEST_RUN(tld_thread_pool_alloc(&p, 0, nt));
        TEST_RUN(add_range(p, &c, 0, n));
        TEST_RUN(tld_thread_pool_wait(p));
        tld_thread_pool_free(p);
        p = NULL;
        for(int i = 0; i < NS; i++){
                TEST_ASSERT(sigaction(sigs[i], NULL, &after) == 0, "sigaction failed");
                TEST_ASSERT(after.sa_handler == before[i].sa_handler,
                            "the pool changed the handler of signal %d", sigs[i]);
        }
        TEST_RUN(count_exact(&c, n, "jobs"));
        count_free(&c);
        return TLD_OK;
ERROR:
        tld_thread_pool_free(p);
        count_free(&c);
        return TLD_FAIL;
}

/* Rounds of jobs (some sleep) on one pool: after each wait every job has run once. */
static int ck_wait_rounds(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        struct count c;
        struct tids t;
        const int64_t n = scaled(1024, scale);
        memset(&c, 0, sizeof c);
        memset(&t, 0, sizeof t);
        TEST_RUN(tids_alloc(&t, pool_threads(nt)));
        TEST_RUN(count_alloc(&c, n, &t));
        c.sleep_every = 16;
        c.sleep_ms = 1;
        TEST_RUN(tld_thread_pool_alloc(&p, 0, nt));
        for(int round = 0; round < 5; round++){
                count_reset(&c);
                TEST_RUN(add_range(p, &c, 0, n));
                TEST_RUN(tld_thread_pool_wait(p));
                TEST_RUN(count_exact(&c, n, "a round of jobs, then wait"));
        }
        tld_thread_pool_free(p);
        count_free(&c);
        tids_free(&t);
        return TLD_OK;
ERROR:
        tld_thread_pool_free(p);
        count_free(&c);
        tids_free(&t);
        return TLD_FAIL;
}

/* wait on a pool with nothing to do returns TLD_OK at once, also twice in a row. */
static int ck_wait_idle(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        struct count c;
        double t0;
        const int64_t n = scaled(16, scale);
        memset(&c, 0, sizeof c);
        TEST_RUN(count_alloc(&c, n, NULL));
        TEST_RUN(tld_thread_pool_alloc(&p, 0, nt));
        t0 = now_s();
        TEST_RUN(tld_thread_pool_wait(p));
        TEST_RUN(tld_thread_pool_wait(p));
        TEST_ASSERT(now_s() - t0 < 1.0, "wait on a new pool took %.2f s", now_s() - t0);
        TEST_RUN(add_range(p, &c, 0, n));
        TEST_RUN(tld_thread_pool_wait(p));
        t0 = now_s();
        TEST_RUN(tld_thread_pool_wait(p));
        TEST_ASSERT(now_s() - t0 < 1.0, "wait on an idle pool took %.2f s", now_s() - t0);
        TEST_RUN(count_exact(&c, n, "jobs"));
        tld_thread_pool_free(p);
        count_free(&c);
        return TLD_OK;
ERROR:
        tld_thread_pool_free(p);
        count_free(&c);
        return TLD_FAIL;
}

/* free with jobs still queued runs every one of them first. */
static int ck_free_drains(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        struct count c;
        const int64_t n = scaled(64, scale);
        memset(&c, 0, sizeof c);
        TEST_RUN(count_alloc(&c, n, NULL));
        c.sleep_every = 1;
        c.sleep_ms = 1;
        for(int round = 0; round < 3; round++){
                count_reset(&c);
                TEST_RUN(tld_thread_pool_alloc(&p, 0, nt));
                TEST_RUN(add_range(p, &c, 0, n));
                tld_thread_pool_free(p);
                p = NULL;
                TEST_RUN(count_exact(&c, n, "free with queued jobs"));
        }
        count_free(&c);
        return TLD_OK;
ERROR:
        tld_thread_pool_free(p);
        count_free(&c);
        return TLD_FAIL;
}

struct past {
        time_t t0;
        struct gate *gate;              /* NULL: no gate */
        double long_ms;                 /* the job with start 1 sleeps this long after t0 */
        atomic_int started;
        atomic_int ran;
        atomic_int long_done;
};

static void past_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct past *x = data;
        (void) p;
        (void) end;
        (void) thread_id;
        atomic_fetch_add(&x->started, 1);
        if(x->gate){
                gate_wait(x->gate);
        }
        wait_past(x->t0);
        if(start == 1 && x->long_ms > 0){
                sleep_ms(x->long_ms);
                atomic_store(&x->long_done, 1);
        }
        atomic_fetch_add(&x->ran, 1);
}

/* A time limit of 1e-9 minutes passes during the first job that outlasts the second the
   pool was made in. A pool without a limit (max_time 0) made before that second keeps
   working after it. */
static int ck_time_limit(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        tld_thread_pool *z = NULL;
        struct gate gate;
        struct past x;
        struct count c;
        struct count cz;
        int rc_add, rc_wait, n_err;
        const int64_t n = scaled(50, scale);
        memset(&c, 0, sizeof c);
        memset(&cz, 0, sizeof cz);
        memset(&x, 0, sizeof x);
        gate_init(&gate);
        TEST_RUN(count_alloc(&c, n, NULL));
        TEST_RUN(count_alloc(&cz, 3, NULL));
        TEST_RUN(tld_thread_pool_alloc(&z, 0, nt));

        /* the limit passes during the only job: nothing was lost, so TLD_OK */
        TEST_RUN(tld_thread_pool_alloc(&p, 1e-9, nt));
        x.t0 = time(NULL);
        TEST_RUN(tld_thread_pool_add(p, past_job, &x, 0, 1));
        TEST_RUN(tld_thread_pool_wait(p));
        TEST_ASSERT(atomic_load(&x.ran) == 1, "the job did not run");
        /* a stopped pool refuses jobs without a message, and wait reports the refusal */
        test_expect_errors();
        rc_add = tld_thread_pool_add(p, count_job, &c, 0, 1);
        rc_wait = tld_thread_pool_wait(p);
        n_err = test_expect_errors_end();
        TEST_ASSERT(rc_add == TLD_FAIL, "a stopped pool accepted a job");
        TEST_ASSERT(rc_wait == TLD_FAIL, "wait hid a refused job");
        TEST_ASSERT(n_err == 0, "refusing a job printed %d ERROR lines", n_err);
        TEST_ASSERT(atomic_load(&c.done) == 0, "a job ran on a stopped pool");
        tld_thread_pool_free(p);
        p = NULL;

        /* max_time 0 is no limit: z, made before x.t0, runs jobs one by one after it */
        for(int64_t i = 0; i < 3; i++){
                TEST_ASSERT(tld_thread_pool_add(z, count_job, &cz, i, i + 1) == TLD_OK,
                            "a pool with max_time 0 refused a job once a second had passed");
                TEST_ASSERT(tld_thread_pool_wait(z) == TLD_OK,
                            "a pool with max_time 0 stopped once a second had passed");
        }
        TEST_RUN(count_exact(&cz, 3, "jobs on a pool without a time limit"));
        tld_thread_pool_free(z);
        z = NULL;

        /* jobs queued when the limit passes are dropped, and wait says so once the running
           job (start 1, 200 ms longer) has finished */
        memset(&x, 0, sizeof x);
        x.gate = &gate;
        x.long_ms = 200;
        TEST_RUN(tld_thread_pool_alloc(&p, 1e-9, 2));
        x.t0 = time(NULL);
        TEST_RUN(tld_thread_pool_add(p, past_job, &x, 0, 1));
        TEST_RUN(tld_thread_pool_add(p, past_job, &x, 1, 2));
        await_count(&x.started, 2);
        TEST_RUN(add_range(p, &c, 0, n));
        gate_open(&gate);
        test_expect_errors();
        rc_wait = tld_thread_pool_wait(p);
        n_err = test_expect_errors_end();
        TEST_ASSERT(atomic_load(&x.long_done) == 1,
                    "wait returned after the stop while a job was still running");
        TEST_ASSERT(rc_wait == TLD_FAIL, "wait hid jobs dropped by the time limit");
        TEST_ASSERT(n_err == 0, "wait printed %d ERROR lines", n_err);
        TEST_ASSERT(atomic_load(&x.ran) == 2, "%d of the 2 running jobs finished", atomic_load(&x.ran));
        TEST_ASSERT(atomic_load(&c.done) == 0, "%lld queued jobs ran after the time limit",
                    (long long) atomic_load(&c.done));
        tld_thread_pool_free(p);
        gate_destroy(&gate);
        count_free(&c);
        count_free(&cz);
        return TLD_OK;
ERROR:
        gate_open(&gate);
        tld_thread_pool_free(p);
        tld_thread_pool_free(z);
        gate_destroy(&gate);
        count_free(&c);
        count_free(&cz);
        return TLD_FAIL;
}

/* Jobs that add jobs (a binary tree of tld_thread_pool_add calls): wait covers them. */
struct addtree {
        tld_thread_pool *p;
        struct count c;
};

static void addtree_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct addtree *x = data;
        count_job(p, &x->c, start, end, thread_id);
        for(int64_t k = 2 * start + 1; k <= 2 * start + 2 && k < x->c.n; k++){
                if(tld_thread_pool_add(p, addtree_job, x, k, k + 1) != TLD_OK){
                        JOB_FAIL("tld_thread_pool_add failed in a job");
                }
        }
}

static int ck_jobs_add_jobs(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        struct addtree x;
        struct tids t;
        const int64_t n = scaled(16383, scale);
        memset(&x, 0, sizeof x);
        memset(&t, 0, sizeof t);
        TEST_RUN(tids_alloc(&t, pool_threads(nt)));
        TEST_RUN(count_alloc(&x.c, n, &t));
        TEST_RUN(tld_thread_pool_alloc(&p, 0, nt));
        for(int round = 0; round < 3; round++){
                count_reset(&x.c);
                TEST_RUN(tld_thread_pool_add(p, addtree_job, &x, 0, 1));
                TEST_RUN(tld_thread_pool_wait(p));
                TEST_RUN(count_exact(&x.c, n, "a tree of jobs adding jobs"));
        }
        tld_thread_pool_free(p);
        count_free(&x.c);
        tids_free(&t);
        return TLD_OK;
ERROR:
        tld_thread_pool_free(p);
        count_free(&x.c);
        tids_free(&t);
        return TLD_FAIL;
}

/* Threads that are not workers add jobs at the same time (to a pool, or to a group). */
struct adder {
        tld_thread_pool *p;
        tld_thread_group *g;            /* non-NULL: add to this group */
        struct count *c;
        int64_t from;
        int64_t to;
        int rc;
};

static void *adder_main(void *arg)
{
        struct adder *a = arg;
        a->rc = TLD_OK;
        for(int64_t i = a->from; i < a->to && a->rc == TLD_OK; i++){
                a->rc = a->g ? tld_thread_group_add(a->g, count_job, a->c, i, i + 1)
                             : tld_thread_pool_add(a->p, count_job, a->c, i, i + 1);
        }
        return NULL;
}

/* n_adders threads each add per jobs; joins them. */
static int run_adders(tld_thread_pool *p, tld_thread_group *g, struct count *c, int n_adders, int64_t per)
{
        pthread_t *th = calloc((size_t) n_adders, sizeof *th);
        struct adder *a = calloc((size_t) n_adders, sizeof *a);
        int started = 0;
        int bad = 0;
        TEST_ASSERT(th && a, "out of memory");
        for(int i = 0; i < n_adders; i++){
                a[i] = (struct adder){p, g, c, i * per, (i + 1) * per, TLD_OK};
                TEST_ASSERT(pthread_create(&th[i], NULL, adder_main, &a[i]) == 0, "pthread_create failed");
                started++;
        }
        for(int i = 0; i < started; i++){
                pthread_join(th[i], NULL);
                bad += a[i].rc != TLD_OK;
        }
        started = 0;
        TEST_ASSERT(bad == 0, "%d of %d adding threads had a job refused", bad, n_adders);
        free(th);
        free(a);
        return TLD_OK;
ERROR:
        for(int i = 0; i < started; i++){
                pthread_join(th[i], NULL);
        }
        free(th);
        free(a);
        return TLD_FAIL;
}

static int ck_external_adders(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        struct count c;
        struct tids t;
        const int n_adders = pool_threads(nt);
        const int64_t per = (scaled(8000, scale) + n_adders - 1) / n_adders;    /* 8000 x SCALE in all */
        memset(&c, 0, sizeof c);
        memset(&t, 0, sizeof t);
        TEST_RUN(tids_alloc(&t, pool_threads(nt)));
        TEST_RUN(count_alloc(&c, n_adders * per, &t));
        TEST_RUN(tld_thread_pool_alloc(&p, 0, nt));
        TEST_RUN(run_adders(p, NULL, &c, n_adders, per));
        TEST_RUN(tld_thread_pool_wait(p));
        TEST_RUN(count_exact(&c, n_adders * per, "jobs added by several threads at once"));
        tld_thread_pool_free(p);
        count_free(&c);
        tids_free(&t);
        return TLD_OK;
ERROR:
        tld_thread_pool_free(p);
        count_free(&c);
        tids_free(&t);
        return TLD_FAIL;
}

/* Many jobs that do almost nothing. */
static int ck_tiny_jobs(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        struct count c;
        const int64_t n = scaled(100000, scale);
        memset(&c, 0, sizeof c);
        TEST_RUN(count_alloc(&c, n, NULL));
        TEST_RUN(tld_thread_pool_alloc(&p, 0, nt));
        TEST_RUN(add_range(p, &c, 0, n));
        TEST_RUN(tld_thread_pool_wait(p));
        TEST_RUN(count_exact(&c, n, "tiny jobs"));
        tld_thread_pool_free(p);
        count_free(&c);
        return TLD_OK;
ERROR:
        tld_thread_pool_free(p);
        count_free(&c);
        return TLD_FAIL;
}

/* thread_id is in [0, n_threads) and one OS thread keeps one thread_id. */
static int ck_thread_ids(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        struct count c;
        struct tids t;
        const int64_t n = scaled(2000, scale);
        int used = 0;
        memset(&c, 0, sizeof c);
        memset(&t, 0, sizeof t);
        TEST_RUN(tids_alloc(&t, pool_threads(nt)));
        TEST_RUN(count_alloc(&c, n, &t));
        c.sleep_every = 1;
        c.sleep_ms = 0.05;
        TEST_RUN(tld_thread_pool_alloc(&p, 0, nt));
        TEST_RUN(add_range(p, &c, 0, n));
        TEST_RUN(tld_thread_pool_wait(p));
        TEST_RUN(count_exact(&c, n, "jobs"));
        tld_thread_pool_free(p);
        p = NULL;
        for(int i = 0; i < t.n; i++){
                used += t.seen[i];
        }
        tld_log("%d of %d thread_ids ran jobs", used, t.n);
        TEST_ASSERT(used >= 1, "no thread_id was seen");
        count_free(&c);
        tids_free(&t);
        return TLD_OK;
ERROR:
        tld_thread_pool_free(p);
        count_free(&c);
        tids_free(&t);
        return TLD_FAIL;
}

/* wait called while the queue is empty and a job still runs: it returns after the job. */
struct running {
        atomic_int started;
        atomic_int done;
};

static void running_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct running *x = data;
        (void) p;
        (void) start;
        (void) end;
        (void) thread_id;
        atomic_store(&x->started, 1);
        sleep_ms(30);
        atomic_store(&x->done, 1);
}

static int ck_wait_running(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        struct running x;
        (void) scale;
        TEST_RUN(tld_thread_pool_alloc(&p, 0, nt));
        for(int round = 0; round < 3; round++){
                atomic_init(&x.started, 0);
                atomic_init(&x.done, 0);
                TEST_RUN(tld_thread_pool_add(p, running_job, &x, 0, 1));
                await_count(&x.started, 1);
                TEST_RUN(tld_thread_pool_wait(p));
                TEST_ASSERT(atomic_load(&x.done) == 1, "wait returned while a job was still running");
        }
        tld_thread_pool_free(p);
        return TLD_OK;
ERROR:
        tld_thread_pool_free(p);
        return TLD_FAIL;
}

/* Rounds of one job, then wait: every add finds the workers asleep and must wake one (a
   lost wake-up leaves the job queued and the wait hangs). */
static int ck_ping(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        struct count c;
        const int64_t n = scaled(2000, scale);
        memset(&c, 0, sizeof c);
        TEST_RUN(count_alloc(&c, n, NULL));
        TEST_RUN(tld_thread_pool_alloc(&p, 0, nt));
        for(int64_t i = 0; i < n; i++){
                TEST_RUN(tld_thread_pool_add(p, count_job, &c, i, i + 1));
                TEST_RUN(tld_thread_pool_wait(p));
                TEST_ASSERT(atomic_load(&c.done) == i + 1, "wait returned before the job of round %lld ran",
                            (long long) i);
        }
        TEST_RUN(count_exact(&c, n, "one job per round"));
        tld_thread_pool_free(p);
        count_free(&c);
        return TLD_OK;
ERROR:
        tld_thread_pool_free(p);
        count_free(&c);
        return TLD_FAIL;
}

/* FIFO order: all workers but one are held on a gate and the last on a second one (the
   plug) while n jobs are queued; then the plug opens and that worker alone runs the n
   jobs, which must come in the order they were added. With a group, every other job is a
   job of the group (G2: one FIFO queue for both). */
struct fifo {
        struct gate hold;               /* the first k - 1 workers (start 0) */
        struct gate plug;               /* the last worker (start 1) */
        atomic_int started;
        atomic_int next;                /* the next run position */
        int64_t *order;                 /* order[r]: the job that ran r-th */
        int64_t n;
};

static void fifo_hold(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct fifo *x = data;
        (void) p;
        (void) end;
        (void) thread_id;
        atomic_fetch_add(&x->started, 1);
        gate_wait(start == 0 ? &x->hold : &x->plug);
}

static void fifo_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct fifo *x = data;
        int r = atomic_fetch_add(&x->next, 1);
        (void) p;
        (void) end;
        (void) thread_id;
        if(r < x->n){
                x->order[r] = start;
        }
}

static int fifo_run(int nt, double scale, int with_group)
{
        tld_thread_pool *p = NULL;
        tld_thread_group *g = NULL;
        struct fifo x;
        const int k = pool_threads(nt);
        memset(&x, 0, sizeof x);
        gate_init(&x.hold);
        gate_init(&x.plug);
        x.n = scaled(200, scale);
        x.order = malloc(sizeof *x.order * (size_t) x.n);
        TEST_ASSERT(x.order != NULL, "out of memory");
        TEST_RUN(tld_thread_pool_alloc(&p, 0, nt));
        if(with_group){
                TEST_RUN(tld_thread_group_alloc(&g, p));
        }
        for(int i = 0; i < k - 1; i++){
                TEST_RUN(tld_thread_pool_add(p, fifo_hold, &x, 0, 1));
        }
        await_count(&x.started, k - 1);
        TEST_RUN(tld_thread_pool_add(p, fifo_hold, &x, 1, 2));
        await_count(&x.started, k);
        for(int64_t i = 0; i < x.n; i++){
                if(with_group && i % 2){
                        TEST_RUN(tld_thread_group_add(g, fifo_job, &x, i, i + 1));
                }else{
                        TEST_RUN(tld_thread_pool_add(p, fifo_job, &x, i, i + 1));
                }
        }
        gate_open(&x.plug);
        await_count(&x.next, (int) x.n);
        gate_open(&x.hold);
        TEST_RUN(tld_thread_pool_wait(p));
        if(g){
                TEST_RUN(tld_thread_group_wait(g));
        }
        TEST_ASSERT(atomic_load(&x.next) == x.n, "%d of %lld jobs ran", atomic_load(&x.next), (long long) x.n);
        for(int64_t r = 0; r < x.n; r++){
                TEST_ASSERT(x.order[r] == r, "job %lld ran as number %lld: the queue is not FIFO%s",
                            (long long) x.order[r], (long long) r, with_group ? " for group and plain jobs (G2)" : "");
        }
        tld_thread_group_free(g);
        tld_thread_pool_free(p);
        gate_destroy(&x.hold);
        gate_destroy(&x.plug);
        free(x.order);
        return TLD_OK;
ERROR:
        gate_open(&x.plug);
        gate_open(&x.hold);
        tld_thread_group_free(g);
        tld_thread_pool_free(p);
        gate_destroy(&x.hold);
        gate_destroy(&x.plug);
        free(x.order);
        return TLD_FAIL;
}

static int ck_fifo(int nt, double scale)
{
        return fifo_run(nt, scale, 0);
}

/* Jobs that run at once: each waits (5 s at most) until all want of them have started. */
struct meet {
        pthread_mutex_t m;
        pthread_cond_t c;
        int arrived;
        int want;
        int short_of;                   /* jobs that gave up waiting */
};

static void meet_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct meet *x = data;
        struct timespec until;
        int rc = 0;
        (void) p;
        (void) start;
        (void) end;
        (void) thread_id;
        clock_gettime(CLOCK_REALTIME, &until);
        until.tv_sec += 5;
        pthread_mutex_lock(&x->m);
        x->arrived++;
        pthread_cond_broadcast(&x->c);
        while(x->arrived < x->want && rc != ETIMEDOUT){
                rc = pthread_cond_timedwait(&x->c, &x->m, &until);
        }
        if(x->arrived < x->want){
                x->short_of++;
        }
        pthread_mutex_unlock(&x->m);
}

/* Add want jobs that meet to a pool asked for nt workers; *arrived: how many met. */
static int meet_round(tld_thread_pool *p, int want, int *arrived)
{
        struct meet x;
        pthread_mutex_init(&x.m, NULL);
        pthread_cond_init(&x.c, NULL);
        x.arrived = 0;
        x.want = want;
        x.short_of = 0;
        for(int i = 0; i < want; i++){
                if(tld_thread_pool_add(p, meet_job, &x, i, i + 1) != TLD_OK){
                        break;
                }
        }
        (void) tld_thread_pool_wait(p);
        pthread_mutex_destroy(&x.m);
        pthread_cond_destroy(&x.c);
        *arrived = x.arrived;
        return x.short_of == 0 && x.arrived == want ? TLD_OK : TLD_FAIL;
}

/* A pool of k workers runs k jobs at once, round after round; pools asked for 1, 0 or -3
   workers have 2 and run 2 jobs at once. */
static int ck_parallel(int nt, double scale)
{
        static const int asks[] = {1, 0, -3};
        tld_thread_pool *p = NULL;
        const int k = pool_threads(nt);
        const int64_t rounds = scaled(10, scale);
        int arrived = 0;
        TEST_RUN(tld_thread_pool_alloc(&p, 0, nt));
        for(int64_t r = 0; r < rounds; r++){
                TEST_ASSERT(meet_round(p, k, &arrived) == TLD_OK,
                            "round %lld: only %d of %d jobs ran at once on %d workers", (long long) r, arrived, k, k);
        }
        tld_thread_pool_free(p);
        p = NULL;
        for(int i = 0; i < 3; i++){
                TEST_RUN(tld_thread_pool_alloc(&p, 0, asks[i]));
                TEST_ASSERT(meet_round(p, 2, &arrived) == TLD_OK,
                            "a pool asked for %d workers did not run 2 jobs at once (n_threads < 2 means 2)", asks[i]);
                tld_thread_pool_free(p);
                p = NULL;
        }
        return TLD_OK;
ERROR:
        tld_thread_pool_free(p);
        return TLD_FAIL;
}

/* A job of pool A makes pool B, runs jobs on it, waits for it and frees it: no error,
   the jobs ran and B's workers are gone (C3 and C4 concern the job's own pool only). */
struct otherp {
        struct count c;
        int rc_wait;
        int threads_ok;
};

static void otherp_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct otherp *x = data;
        tld_thread_pool *b = NULL;
        int before = threads_now();
        (void) p;
        (void) start;
        (void) end;
        (void) thread_id;
        if(tld_thread_pool_alloc(&b, 0, 2) != TLD_OK){
                JOB_FAIL("tld_thread_pool_alloc failed in a job");
                return;
        }
        for(int64_t i = 0; i < x->c.n; i++){
                if(tld_thread_pool_add(b, count_job, &x->c, i, i + 1) != TLD_OK){
                        JOB_FAIL("tld_thread_pool_add to another pool failed in a job");
                        break;
                }
        }
        x->rc_wait = tld_thread_pool_wait(b);
        tld_thread_pool_free(b);
        x->threads_ok = threads_back_to(before);
}

static int ck_other_pool(int nt, double scale)
{
        tld_thread_pool *a = NULL;
        struct otherp x;
        int rc, n_err;
        const int64_t n = scaled(64, scale);
        memset(&x, 0, sizeof x);
        x.rc_wait = -1;
        TEST_RUN(count_alloc(&x.c, n, NULL));
        TEST_RUN(tld_thread_pool_alloc(&a, 0, nt));
        test_expect_errors();
        rc = tld_thread_pool_add(a, otherp_job, &x, 0, 1);
        if(rc == TLD_OK){
                rc = tld_thread_pool_wait(a);
        }
        n_err = test_expect_errors_end();
        TEST_ASSERT(rc == TLD_OK, "pool A failed");
        TEST_ASSERT(n_err == 0, "waiting for and freeing pool B in a job of pool A printed %d ERROR lines", n_err);
        TEST_ASSERT(x.rc_wait == TLD_OK, "tld_thread_pool_wait on pool B in a job of pool A returned %d", x.rc_wait);
        TEST_RUN(count_exact(&x.c, n, "jobs of pool B added in a job of pool A"));
        TEST_ASSERT(x.threads_ok, "tld_thread_pool_free of pool B in a job of pool A left its workers running");
        tld_thread_pool_free(a);
        count_free(&x.c);
        return TLD_OK;
ERROR:
        tld_thread_pool_free(a);
        count_free(&x.c);
        return TLD_FAIL;
}

/* tld_thread_pool_stop_all: permanent for the process, so this runs last. */
static int ck_stop_all(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        struct count c;
        int rc_add, rc_wait, n_err;
        (void) scale;
        memset(&c, 0, sizeof c);
        TEST_RUN(count_alloc(&c, 4, NULL));
        TEST_RUN(tld_thread_pool_alloc(&p, 0, nt));
        TEST_RUN(add_range(p, &c, 0, 4));
        TEST_RUN(tld_thread_pool_wait(p));
        tld_thread_pool_stop_all();
        test_expect_errors();
        rc_add = tld_thread_pool_add(p, count_job, &c, 0, 1);
        rc_wait = tld_thread_pool_wait(p);
        n_err = test_expect_errors_end();
        TEST_ASSERT(rc_add == TLD_FAIL, "a job was accepted after tld_thread_pool_stop_all");
        TEST_ASSERT(rc_wait == TLD_FAIL, "wait hid a refused job");
        TEST_ASSERT(n_err == 0, "the refusal printed %d ERROR lines", n_err);
        TEST_ASSERT(atomic_load(&c.done) == 4, "a job ran after tld_thread_pool_stop_all");
        tld_thread_pool_free(p);
        count_free(&c);
        return TLD_OK;
ERROR:
        tld_thread_pool_free(p);
        count_free(&c);
        return TLD_FAIL;
}

/* ==== checks: the specification ======================================================== */

/* C2: worker threads get 8 MB stacks (or the system default when that is larger). */
#define STACK_FRAME (64 * 1024)
#define STACK_LEVELS 96                 /* 6 MiB of stack in one job */
#define STACK_WANT ((size_t) 8 * 1024 * 1024)

static uint64_t deep_stack(int depth)
{
        volatile unsigned char buf[STACK_FRAME];
        uint64_t r;
        for(size_t i = 0; i < sizeof buf; i += 4096){
                buf[i] = (unsigned char) (depth + (int) i);
        }
        buf[sizeof buf - 1] = (unsigned char) depth;
        r = depth > 0 ? deep_stack(depth - 1) : 0;
        return r + buf[0] + buf[sizeof buf - 1];
}

/* The stack size of the calling thread, when the system tells it; 0 when not. */
static size_t own_stack_size(void)
{
#if defined(__APPLE__)
        return pthread_get_stacksize_np(pthread_self());
#elif defined(__linux__)
        pthread_attr_t a;
        size_t s = 0;
        if(pthread_getattr_np(pthread_self(), &a) == 0){
                pthread_attr_getstacksize(&a, &s);
                pthread_attr_destroy(&a);
        }
        return s;
#else
        return 0;
#endif
}

struct stackx {
        size_t size;
        uint64_t got;
        atomic_int ran;
};

static void stack_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct stackx *x = data;
        (void) p;
        (void) start;
        (void) end;
        (void) thread_id;
        x->size = own_stack_size();
        /* a stack known to be too small would crash: the check reports it instead */
        if(x->size == 0 || x->size >= STACK_WANT - 64 * 1024){
                x->got = deep_stack(STACK_LEVELS - 1);
        }
        atomic_store(&x->ran, 1);
}

static int ck_stack_8mb(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        struct stackx x;
        uint64_t want = 0;
        (void) scale;
        memset(&x, 0, sizeof x);
        for(int d = 0; d < STACK_LEVELS; d++){
                want += 2 * (uint64_t) (d & 255);
        }
        TEST_RUN(tld_thread_pool_alloc(&p, 0, nt));
        TEST_RUN(tld_thread_pool_add(p, stack_job, &x, 0, 1));
        TEST_RUN(tld_thread_pool_wait(p));
        tld_thread_pool_free(p);
        p = NULL;
        TEST_ASSERT(atomic_load(&x.ran) == 1, "the job did not run");
        tld_log("worker stack: %zu KiB", x.size / 1024);
        TEST_ASSERT(x.size == 0 || x.size >= STACK_WANT - 64 * 1024,
                    "a worker has a %zu KiB stack, not 8 MiB (C2)", x.size / 1024);
        TEST_ASSERT(x.got == want, "a job using 6 MiB of stack computed %llu, not %llu",
                    (unsigned long long) x.got, (unsigned long long) want);
#if defined(__GLIBC__)
        /* glibc's default is RLIMIT_STACK, usually 8 MiB; make it 16 MiB: workers get that */
        {
                pthread_attr_t old, big;
                int set = 0;
                TEST_ASSERT(pthread_getattr_default_np(&old) == 0, "pthread_getattr_default_np failed");
                pthread_attr_init(&big);
                pthread_attr_setstacksize(&big, 2 * STACK_WANT);
                set = pthread_setattr_default_np(&big) == 0;
                pthread_attr_destroy(&big);
                memset(&x, 0, sizeof x);
                if(set && tld_thread_pool_alloc(&p, 0, nt) == TLD_OK){
                        if(tld_thread_pool_add(p, stack_job, &x, 0, 1) == TLD_OK){
                                (void) tld_thread_pool_wait(p);
                        }
                        tld_thread_pool_free(p);
                        p = NULL;
                }
                pthread_setattr_default_np(&old);
                pthread_attr_destroy(&old);
                TEST_ASSERT(set, "pthread_setattr_default_np failed");
                TEST_ASSERT(atomic_load(&x.ran) == 1, "the job did not run");
                tld_log("worker stack with a 16 MiB default: %zu KiB", x.size / 1024);
                TEST_ASSERT(x.size >= 2 * STACK_WANT - 64 * 1024,
                            "the default stack is 16 MiB, but a worker has %zu KiB (C2: the larger of 8 MiB and the default)",
                            x.size / 1024);
        }
#endif
        return TLD_OK;
ERROR:
        tld_thread_pool_free(p);
        return TLD_FAIL;
}

/* C3, C4: wait or free called from a job of the same pool errors at once. Another job
   holds a worker on a gate that only the calling job opens, so a call that waited for the
   pool would never return (the alarm ends the check). */
struct injob {
        struct gate gate;
        atomic_int started;
        int rc;
        double secs;
};

static void gated_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct injob *x = data;
        (void) p;
        (void) start;
        (void) end;
        (void) thread_id;
        atomic_fetch_add(&x->started, 1);
        gate_wait(&x->gate);
}

static void wait_in_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct injob *x = data;
        double t0 = now_s();
        (void) start;
        (void) end;
        (void) thread_id;
        x->rc = tld_thread_pool_wait(p);
        x->secs = now_s() - t0;
        gate_open(&x->gate);
}

static void free_in_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct injob *x = data;
        double t0 = now_s();
        (void) start;
        (void) end;
        (void) thread_id;
        tld_thread_pool_free(p);
        x->secs = now_s() - t0;
        gate_open(&x->gate);
}

static int run_in_job(int nt, tld_thread_job *fn, struct injob *x, tld_thread_pool **pp, int *n_err)
{
        int rc;
        gate_init(&x->gate);
        atomic_init(&x->started, 0);
        x->rc = -1;
        TEST_RUN(tld_thread_pool_alloc(pp, 0, nt));
        TEST_RUN(tld_thread_pool_add(*pp, gated_job, x, 0, 1));
        await_count(&x->started, 1);
        test_expect_errors();
        rc = tld_thread_pool_add(*pp, fn, x, 0, 1);
        if(rc == TLD_OK){
                rc = tld_thread_pool_wait(*pp);
        }
        *n_err = test_expect_errors_end();
        TEST_ASSERT(rc == TLD_OK, "adding the job or waiting for the pool failed");
        return TLD_OK;
ERROR:
        gate_open(&x->gate);
        return TLD_FAIL;
}

static int ck_wait_in_job(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        struct injob x;
        int n_err = 0;
        (void) scale;
        memset(&x, 0, sizeof x);
        TEST_RUN(run_in_job(pool_threads(nt), wait_in_job, &x, &p, &n_err));
        TEST_ASSERT(x.rc == TLD_FAIL, "tld_thread_pool_wait inside a job returned %d, not TLD_FAIL (C3)", x.rc);
        TEST_ASSERT(n_err >= 1, "tld_thread_pool_wait inside a job printed no ERROR line (C3)");
        TEST_ASSERT(x.secs < 1.0, "tld_thread_pool_wait inside a job took %.2f s (C3: at once)", x.secs);
        tld_thread_pool_free(p);
        gate_destroy(&x.gate);
        return TLD_OK;
ERROR:
        tld_thread_pool_free(p);
        gate_destroy(&x.gate);
        return TLD_FAIL;
}

static int ck_free_in_job(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        struct injob x;
        struct count c;
        int n_err = 0;
        const int64_t n = scaled(64, scale);
        memset(&x, 0, sizeof x);
        memset(&c, 0, sizeof c);
        TEST_RUN(count_alloc(&c, n, NULL));
        TEST_RUN(run_in_job(pool_threads(nt), free_in_job, &x, &p, &n_err));
        TEST_ASSERT(n_err >= 1, "tld_thread_pool_free inside a job printed no ERROR line (C4)");
        /* the pool is still there and works */
        TEST_RUN(add_range(p, &c, 0, n));
        TEST_RUN(tld_thread_pool_wait(p));
        TEST_RUN(count_exact(&c, n, "jobs after tld_thread_pool_free was refused in a job"));
        tld_thread_pool_free(p);
        gate_destroy(&x.gate);
        count_free(&c);
        return TLD_OK;
ERROR:
        tld_thread_pool_free(p);
        gate_destroy(&x.gate);
        count_free(&c);
        return TLD_FAIL;
}

/* C5: tld_thread_pool_free with a group still allocated prints an ERROR line and frees
   the pool: its workers are gone (the threads of the process are counted before and
   after; a first pool made and freed beforehand starts any helper threads the system
   adds, and its own workers are let go first). The group is left dangling, so this runs in a child that leaves with _exit (no
   leak report). Exit codes: 0 ok, 3 pool, 4 group alloc, 5 group use, 6 no ERROR, 7 the
   workers still run. */
static int ck_free_live_groups(int nt, double scale)
{
        pid_t pid;
        int status = 0;
        (void) scale;
        fflush(NULL);
        pid = fork();
        if(pid == 0){
                tld_thread_pool *p = NULL;
                tld_thread_group *g = NULL;
                struct count c;
                int n_err, before;
                int at_start = threads_now();
                alarm(hang_secs);
                if(count_alloc(&c, 8, NULL) != TLD_OK || tld_thread_pool_alloc(&p, 0, nt) != TLD_OK){
                        _exit(3);
                }
                tld_thread_pool_free(p);
                (void) threads_back_to(at_start);       /* joined workers can linger a moment */
                before = threads_now();
                if(tld_thread_pool_alloc(&p, 0, nt) != TLD_OK){
                        _exit(3);
                }
                if(tld_thread_group_alloc(&g, p) != TLD_OK){
                        _exit(4);
                }
                if(group_add_range(g, &c, 0, 8) != TLD_OK || tld_thread_group_wait(g) != TLD_OK){
                        _exit(5);
                }
                test_expect_errors();
                tld_thread_pool_free(p);
                n_err = test_expect_errors_end();
                if(n_err < 1){
                        _exit(6);
                }
                _exit(threads_back_to(before) ? 0 : 7);
        }
        TEST_ASSERT(pid > 0, "fork failed");
        TEST_ASSERT(waitpid(pid, &status, 0) == pid, "waitpid failed");
        TEST_ASSERT(!WIFSIGNALED(status), "freeing a pool with a live group killed the process (signal %d)",
                    WTERMSIG(status));
        TEST_ASSERT(WIFEXITED(status), "the child did not exit");
        TEST_ASSERT(WEXITSTATUS(status) != 3, "the child could not make a pool");
        TEST_ASSERT(WEXITSTATUS(status) != 4, "tld_thread_group_alloc failed");
        TEST_ASSERT(WEXITSTATUS(status) != 5, "the group's jobs did not run");
        TEST_ASSERT(WEXITSTATUS(status) != 6, "tld_thread_pool_free with a live group printed no ERROR line (C5)");
        TEST_ASSERT(WEXITSTATUS(status) != 7, "tld_thread_pool_free with a live group left the workers running (C5: it still frees the pool)");
        TEST_ASSERT(WEXITSTATUS(status) == 0, "the child exited with %d", WEXITSTATUS(status));
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* G1: alloc from the main thread, another thread and inside a job; NULL arguments fail. */
struct galloc {
        tld_thread_pool *p;
        struct count c;
        int rc;
};

/* Make a group, run c's jobs in it, wait and free it. */
static int group_round(tld_thread_pool *p, struct count *c)
{
        tld_thread_group *g = NULL;
        TEST_RUN(tld_thread_group_alloc(&g, p));
        TEST_RUN(group_add_range(g, c, 0, c->n));
        TEST_RUN(tld_thread_group_wait(g));
        tld_thread_group_free(g);
        return TLD_OK;
ERROR:
        tld_thread_group_free(g);
        return TLD_FAIL;
}

static void *galloc_thread(void *arg)
{
        struct galloc *x = arg;
        x->rc = group_round(x->p, &x->c);
        return NULL;
}

static void galloc_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct galloc *x = data;
        (void) start;
        (void) end;
        (void) thread_id;
        x->rc = group_round(p, &x->c);
}

static int ck_group_alloc(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        tld_thread_group *g = NULL;
        tld_thread_group *g2 = NULL;
        struct galloc x;
        pthread_t th;
        int r[5];
        int n_err;
        const int64_t n = scaled(32, scale);
        memset(&x, 0, sizeof x);
        TEST_RUN(count_alloc(&x.c, n, NULL));
        TEST_RUN(tld_thread_pool_alloc(&p, 0, nt));
        x.p = p;
        /* the main thread */
        TEST_RUN(group_round(p, &x.c));
        TEST_RUN(count_exact(&x.c, n, "a group made on the main thread"));
        /* another thread */
        count_reset(&x.c);
        x.rc = TLD_FAIL;
        TEST_ASSERT(pthread_create(&th, NULL, galloc_thread, &x) == 0, "pthread_create failed");
        pthread_join(th, NULL);
        TEST_ASSERT(x.rc == TLD_OK, "a group made on another thread failed (G1)");
        TEST_RUN(count_exact(&x.c, n, "a group made on another thread"));
        /* inside a job */
        count_reset(&x.c);
        x.rc = TLD_FAIL;
        TEST_RUN(tld_thread_pool_add(p, galloc_job, &x, 0, 1));
        TEST_RUN(tld_thread_pool_wait(p));
        TEST_ASSERT(x.rc == TLD_OK, "a group made inside a job failed (G1)");
        TEST_RUN(count_exact(&x.c, n, "a group made inside a job"));
        /* NULL arguments */
        TEST_RUN(tld_thread_group_alloc(&g, p));
        test_expect_errors();
        r[0] = tld_thread_group_alloc(NULL, p);
        r[1] = tld_thread_group_alloc(&g2, NULL);
        r[2] = tld_thread_group_add(NULL, count_job, &x.c, 0, 1);
        r[3] = tld_thread_group_add(g, NULL, &x.c, 0, 1);
        r[4] = tld_thread_group_wait(NULL);
        tld_thread_group_free(NULL);
        n_err = test_expect_errors_end();
        for(int i = 0; i < 5; i++){
                TEST_ASSERT(r[i] == TLD_FAIL, "NULL case %d returned TLD_OK (G1)", i);
        }
        TEST_ASSERT(g2 == NULL, "tld_thread_group_alloc with no pool made a group");
        TEST_ASSERT(n_err >= 5, "the 5 NULL cases printed %d ERROR lines (G1)", n_err);
        TEST_RUN(tld_thread_group_wait(g));
        tld_thread_group_free(g);
        tld_thread_pool_free(p);
        count_free(&x.c);
        return TLD_OK;
ERROR:
        tld_thread_group_free(g);
        tld_thread_pool_free(p);
        count_free(&x.c);
        return TLD_FAIL;
}

/* G2: jobs of a group add jobs to it (children, and a chain in which each job adds the
   next and returns); the group's wait covers them all. tld_thread_pool_wait waits for
   group jobs. Threads that are not workers add to one group at once. */
struct g2 {
        tld_thread_group *g;
        struct count *c;
        int64_t parents;
        int64_t kids;                   /* per parent */
        int64_t chain_from;
        int64_t chain_to;
};

static void g2_parent(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct g2 *x = data;
        int64_t first = x->parents + start * x->kids;
        count_job(p, x->c, start, end, thread_id);
        sleep_ms(0.2);
        for(int64_t k = first; k < first + x->kids; k++){
                if(tld_thread_group_add(x->g, count_job, x->c, k, k + 1) != TLD_OK){
                        JOB_FAIL("tld_thread_group_add failed in a job of the group");
                }
        }
}

static void g2_chain(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct g2 *x = data;
        count_job(p, x->c, start, end, thread_id);
        if(start + 1 < x->chain_to && tld_thread_group_add(x->g, g2_chain, x, start + 1, start + 2) != TLD_OK){
                JOB_FAIL("tld_thread_group_add failed in a job of the group");
        }
}

static int ck_group_add_from_jobs(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        tld_thread_group *g = NULL;
        struct count c;
        struct tids t;
        struct g2 x;
        const int64_t parents = scaled(256, scale);
        const int64_t kids = 8;
        const int64_t chain = scaled(200, scale);
        const int64_t n = parents + parents * kids + chain;
        const int n_adders = 4;
        const int64_t per = scaled(2000, scale);
        memset(&c, 0, sizeof c);
        memset(&t, 0, sizeof t);
        TEST_RUN(tids_alloc(&t, pool_threads(nt)));
        TEST_RUN(count_alloc(&c, n > n_adders * per ? n : n_adders * per, &t));
        TEST_RUN(tld_thread_pool_alloc(&p, 0, nt));
        TEST_RUN(tld_thread_group_alloc(&g, p));
        x = (struct g2){g, &c, parents, kids, parents + parents * kids, n};
        /* children and a chain added by the group's own jobs */
        for(int64_t i = 0; i < parents; i++){
                TEST_RUN(tld_thread_group_add(g, g2_parent, &x, i, i + 1));
        }
        TEST_RUN(tld_thread_group_add(g, g2_chain, &x, x.chain_from, x.chain_from + 1));
        TEST_RUN(tld_thread_group_wait(g));
        TEST_ASSERT(atomic_load(&c.done) == n, "the group's wait returned with %lld of %lld jobs done (G2)",
                    (long long) atomic_load(&c.done), (long long) n);
        for(int64_t i = n; i < c.n; i++){       /* the indices this part did not use */
                atomic_store(&c.hits[i], 1);
                atomic_fetch_add(&c.sum, mix((uint64_t) i));
        }
        TEST_RUN(count_exact(&c, n, "jobs added by the group's own jobs"));
        /* tld_thread_pool_wait waits for a group's jobs too */
        count_reset(&c);
        c.sleep_every = 8;
        c.sleep_ms = 1;
        TEST_RUN(group_add_range(g, &c, 0, c.n));
        TEST_RUN(tld_thread_pool_wait(p));
        TEST_RUN(count_exact(&c, c.n, "group jobs, then tld_thread_pool_wait (G2)"));
        TEST_RUN(tld_thread_group_wait(g));
        /* several threads that are not workers add to one group at once */
        count_reset(&c);
        c.sleep_every = 0;
        for(int64_t i = n_adders * per; i < c.n; i++){
                atomic_store(&c.hits[i], 1);
                atomic_fetch_add(&c.sum, mix((uint64_t) i));
        }
        TEST_RUN(run_adders(p, g, &c, n_adders, per));
        TEST_RUN(tld_thread_group_wait(g));
        TEST_RUN(count_exact(&c, n_adders * per, "jobs added to one group by several threads"));
        tld_thread_group_free(g);
        tld_thread_pool_free(p);
        count_free(&c);
        tids_free(&t);
        return TLD_OK;
ERROR:
        tld_thread_group_free(g);
        tld_thread_pool_free(p);
        count_free(&c);
        tids_free(&t);
        return TLD_FAIL;
}

/* G3: one group's wait returns while another group's jobs are blocked on a gate. A
   watchdog opens the gate after 10 s x SCALE (at least 10 s), so a wait that waits for
   the other group too returns late and the check says so, instead of hanging. */
struct g3 {
        struct gate gate;
        atomic_int a_started;
        atomic_int a_done;
        atomic_int b_running;
        atomic_int b_done;
        pthread_mutex_t m;
        pthread_cond_t c;
        int cancel;
        int fired;
        int secs;                       /* the watchdog's delay */
};

static void g3_a(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct g3 *x = data;
        (void) p;
        (void) start;
        (void) end;
        (void) thread_id;
        atomic_fetch_add(&x->a_started, 1);
        gate_wait(&x->gate);
        atomic_fetch_add(&x->a_done, 1);
}

static void g3_b(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct g3 *x = data;
        (void) p;
        (void) start;
        (void) end;
        (void) thread_id;
        atomic_fetch_add(&x->b_running, 1);
        sleep_ms(0.2);
        atomic_fetch_add(&x->b_done, 1);
        atomic_fetch_sub(&x->b_running, 1);
}

static void *g3_watchdog(void *arg)
{
        struct g3 *x = arg;
        struct timespec until;
        int rc = 0;
        clock_gettime(CLOCK_REALTIME, &until);
        until.tv_sec += x->secs;
        pthread_mutex_lock(&x->m);
        while(!x->cancel && rc != ETIMEDOUT){
                rc = pthread_cond_timedwait(&x->c, &x->m, &until);
        }
        x->fired = !x->cancel;
        pthread_mutex_unlock(&x->m);
        gate_open(&x->gate);
        return NULL;
}

static int ck_group_per_wait(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        tld_thread_group *a = NULL;
        tld_thread_group *b = NULL;
        struct g3 x;
        pthread_t dog;
        int dog_on = 0;
        int fired;
        const int k = pool_threads(nt) - 1;     /* gated jobs: one worker stays free */
        const int64_t nb = scaled(50, scale);
        memset(&x, 0, sizeof x);
        gate_init(&x.gate);
        pthread_mutex_init(&x.m, NULL);
        pthread_cond_init(&x.c, NULL);
        x.secs = (int) (hang_limit(scale) / 3);
        TEST_RUN(tld_thread_pool_alloc(&p, 0, nt));
        TEST_RUN(tld_thread_group_alloc(&a, p));
        TEST_RUN(tld_thread_group_alloc(&b, p));
        TEST_ASSERT(pthread_create(&dog, NULL, g3_watchdog, &x) == 0, "pthread_create failed");
        dog_on = 1;
        for(int i = 0; i < k; i++){
                TEST_RUN(tld_thread_group_add(a, g3_a, &x, i, i + 1));
        }
        await_count(&x.a_started, k);
        for(int64_t i = 0; i < nb; i++){
                TEST_RUN(tld_thread_group_add(b, g3_b, &x, i, i + 1));
        }
        TEST_RUN(tld_thread_group_wait(b));
        TEST_ASSERT(atomic_load(&x.b_done) == nb, "group B's wait returned with %d of %lld jobs done (G3)",
                    atomic_load(&x.b_done), (long long) nb);
        TEST_ASSERT(atomic_load(&x.b_running) == 0, "a job of group B was running after its wait (G3)");
        pthread_mutex_lock(&x.m);
        fired = x.fired;
        pthread_mutex_unlock(&x.m);
        TEST_ASSERT(!fired && atomic_load(&x.a_done) == 0,
                    "group B's wait waited for group A's blocked jobs (G3)");
        gate_open(&x.gate);
        TEST_RUN(tld_thread_group_wait(a));
        TEST_ASSERT(atomic_load(&x.a_done) == k, "group A's wait returned with %d of %d jobs done",
                    atomic_load(&x.a_done), k);
        TEST_ASSERT(atomic_load(&x.b_done) == nb, "a job of group B ran after its wait (G3)");
        pthread_mutex_lock(&x.m);
        x.cancel = 1;
        pthread_cond_signal(&x.c);
        pthread_mutex_unlock(&x.m);
        pthread_join(dog, NULL);
        tld_thread_group_free(a);
        tld_thread_group_free(b);
        tld_thread_pool_free(p);
        gate_destroy(&x.gate);
        return TLD_OK;
ERROR:
        gate_open(&x.gate);
        if(dog_on){
                pthread_mutex_lock(&x.m);
                x.cancel = 1;
                pthread_cond_signal(&x.c);
                pthread_mutex_unlock(&x.m);
                pthread_join(dog, NULL);
        }
        tld_thread_group_free(a);
        tld_thread_group_free(b);
        tld_thread_pool_free(p);
        gate_destroy(&x.gate);
        return TLD_FAIL;
}

/* G4: recursive fork-join. Every node makes a group, adds its children, waits for them
   and frees the group (with free_only it frees the group without waiting first: G8, free
   waits as wait does). stack_note keeps the lowest and highest frame address each
   thread_id has seen, for the stack spread of tree-wide. Each thread also notes the group
   it waits on (tl_waiting) and how many jobs of other groups are nested in its waits
   (tl_nest); nest_max is the most seen (G4: at most 8). */
struct tctx {
        struct tids *tids;
        atomic_llong nodes;
        int n;                          /* thread_ids with a stack slot */
        atomic_uintptr_t *lo;
        atomic_uintptr_t *hi;
        atomic_int nest_max;
        int free_only;
};

struct tnode {
        struct tctx *x;
        int64_t lo;
        int64_t hi;
        uint64_t sum;
        tld_thread_group *grp;          /* the group this node is a job of */
};

static _Thread_local tld_thread_group *tl_waiting;
static _Thread_local int tl_nest;

/* At the start of a node's job: 1 when it runs inside a wait for another group. */
static int nest_enter(struct tnode *n)
{
        int other = tl_waiting != NULL && tl_waiting != n->grp;
        int v;
        tl_nest += other;
        v = atomic_load(&n->x->nest_max);
        while(tl_nest > v && !atomic_compare_exchange_weak(&n->x->nest_max, &v, tl_nest)){
        }
        return other;
}

static void nest_leave(int other)
{
        tl_nest -= other;
}

static void stack_note(struct tctx *x, int thread_id)
{
        uintptr_t a = (uintptr_t) __builtin_frame_address(0);
        uintptr_t v;
        if(x->lo == NULL || thread_id < 0 || thread_id >= x->n){
                return;
        }
        v = atomic_load(&x->lo[thread_id]);
        while(a < v && !atomic_compare_exchange_weak(&x->lo[thread_id], &v, a)){
        }
        v = atomic_load(&x->hi[thread_id]);
        while(a > v && !atomic_compare_exchange_weak(&x->hi[thread_id], &v, a)){
        }
}

static int tctx_alloc(struct tctx *x, struct tids *t, int n)
{
        memset(x, 0, sizeof *x);
        x->tids = t;
        x->n = n;
        atomic_init(&x->nodes, 0);
        atomic_init(&x->nest_max, 0);
        x->lo = malloc(sizeof *x->lo * (size_t) n);
        x->hi = malloc(sizeof *x->hi * (size_t) n);
        TEST_ASSERT(x->lo && x->hi, "out of memory");
        for(int i = 0; i < n; i++){
                atomic_init(&x->lo[i], UINTPTR_MAX);
                atomic_init(&x->hi[i], 0);
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

static void tctx_free(struct tctx *x)
{
        TEST_FREE(x->lo);
        TEST_FREE(x->hi);
}

/* The largest stack spread over the thread_ids, in bytes. */
static size_t tctx_spread(struct tctx *x)
{
        size_t s = 0;
        for(int i = 0; i < x->n; i++){
                uintptr_t lo = atomic_load(&x->lo[i]);
                uintptr_t hi = atomic_load(&x->hi[i]);
                if(hi >= lo && hi - lo > s){
                        s = hi - lo;
                }
        }
        return s;
}

static void leaf_body(struct tnode *n, int thread_id)
{
        tid_note(n->x->tids, thread_id);
        stack_note(n->x, thread_id);
        atomic_fetch_add(&n->x->nodes, 1);
        n->sum = 0;
        for(int64_t i = n->lo; i < n->hi; i++){
                n->sum += mix((uint64_t) i);
        }
}

static void leaf_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct tnode *n = data;
        int other = nest_enter(n);
        (void) p;
        (void) start;
        (void) end;
        leaf_body(n, thread_id);
        nest_leave(other);
}

/* Add the k jobs in kid to a new group, wait and free it; their sums go to n->sum. */
static void fork_join(tld_thread_pool *p, struct tnode *n, tld_thread_job **fn, struct tnode *kid, int k)
{
        tld_thread_group *g = NULL;
        tld_thread_group *outer = tl_waiting;
        int added = 0;
        n->sum = 0;
        if(tld_thread_group_alloc(&g, p) != TLD_OK){
                JOB_FAIL("tld_thread_group_alloc failed in a job (G1)");
                return;
        }
        for(int i = 0; i < k; i++){
                kid[i].grp = g;
                if(tld_thread_group_add(g, fn[i], &kid[i], 0, 0) != TLD_OK){
                        JOB_FAIL("tld_thread_group_add failed in a job");
                        break;
                }
                added++;
        }
        tl_waiting = g;
        if(!n->x->free_only && tld_thread_group_wait(g) != TLD_OK){
                JOB_FAIL("tld_thread_group_wait failed in a job");
        }
        tld_thread_group_free(g);
        tl_waiting = outer;
        for(int i = 0; i < added; i++){
                n->sum += kid[i].sum;
        }
}

/* Balanced: [lo, hi) is halved down to single indices. */
static void tree_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct tnode *n = data;
        struct tnode kid[2];
        tld_thread_job *fn[2] = {tree_job, tree_job};
        int64_t mid = n->lo + (n->hi - n->lo) / 2;
        int other = nest_enter(n);
        (void) start;
        (void) end;
        if(n->hi - n->lo <= 1){
                leaf_body(n, thread_id);
                nest_leave(other);
                return;
        }
        tid_note(n->x->tids, thread_id);
        stack_note(n->x, thread_id);
        atomic_fetch_add(&n->x->nodes, 1);
        kid[0] = (struct tnode){n->x, n->lo, mid, 0, NULL};
        kid[1] = (struct tnode){n->x, mid, n->hi, 0, NULL};
        fork_join(p, n, fn, kid, 2);
        nest_leave(other);
}

/* Degenerate: node d has a leaf (index d) and node d + 1; the last node (index hi) is a
   leaf itself. */
static void chain_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct tnode *n = data;
        struct tnode kid[2];
        tld_thread_job *fn[2] = {leaf_job, chain_job};
        int other = nest_enter(n);
        (void) start;
        (void) end;
        tid_note(n->x->tids, thread_id);
        stack_note(n->x, thread_id);
        atomic_fetch_add(&n->x->nodes, 1);
        if(n->lo == n->hi){
                n->sum = mix((uint64_t) n->lo);
                nest_leave(other);
                return;
        }
        kid[0] = (struct tnode){n->x, n->lo, n->lo + 1, 0, NULL};
        kid[1] = (struct tnode){n->x, n->lo + 1, n->hi, 0, NULL};
        fork_join(p, n, fn, kid, 2);
        nest_leave(other);
}

/* Wide: the root adds hi children; child c makes a group with the leaves 2c and 2c + 1. */
static void wide_child(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct tnode *n = data;
        struct tnode kid[2];
        tld_thread_job *fn[2] = {leaf_job, leaf_job};
        int other = nest_enter(n);
        (void) start;
        (void) end;
        tid_note(n->x->tids, thread_id);
        stack_note(n->x, thread_id);
        atomic_fetch_add(&n->x->nodes, 1);
        kid[0] = (struct tnode){n->x, 2 * n->lo, 2 * n->lo + 1, 0, NULL};
        kid[1] = (struct tnode){n->x, 2 * n->lo + 1, 2 * n->lo + 2, 0, NULL};
        fork_join(p, n, fn, kid, 2);
        nest_leave(other);
}

static void wide_root(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct tnode *n = data;
        struct tnode *kid = NULL;
        tld_thread_job **fn = NULL;
        int other = nest_enter(n);
        (void) start;
        (void) end;
        tid_note(n->x->tids, thread_id);
        stack_note(n->x, thread_id);
        atomic_fetch_add(&n->x->nodes, 1);
        kid = malloc(sizeof *kid * (size_t) n->hi);
        fn = malloc(sizeof *fn * (size_t) n->hi);
        if(kid == NULL || fn == NULL){
                JOB_FAIL("out of memory");
        }else{
                for(int64_t c = 0; c < n->hi; c++){
                        kid[c] = (struct tnode){n->x, c, c + 1, 0, NULL};
                        fn[c] = wide_child;
                }
                fork_join(p, n, fn, kid, (int) n->hi);
        }
        free(kid);
        free(fn);
        nest_leave(other);
}

/* Run root (a job of a group the calling thread waits on) on a pool of nt workers;
   *spread gets the stack spread. Checks the node count, the checksum and that jobs of
   other groups nested at most 8 deep in one thread's waits. */
static int run_tree(int nt, tld_thread_job *root, int64_t lo, int64_t hi, int64_t want_nodes,
                    uint64_t want_sum, size_t *spread, int free_only, const char *what)
{
        tld_thread_pool *p = NULL;
        tld_thread_group *g = NULL;
        struct tids t;
        struct tctx x;
        struct tnode top;
        memset(&t, 0, sizeof t);
        memset(&x, 0, sizeof x);
        TEST_RUN(tids_alloc(&t, pool_threads(nt)));
        TEST_RUN(tctx_alloc(&x, &t, pool_threads(nt)));
        x.free_only = free_only;
        TEST_RUN(tld_thread_pool_alloc(&p, 0, nt));
        TEST_RUN(tld_thread_group_alloc(&g, p));
        top = (struct tnode){&x, lo, hi, 0, g};
        TEST_RUN(tld_thread_group_add(g, root, &top, 0, 0));
        if(!free_only){
                TEST_RUN(tld_thread_group_wait(g));
        }
        tld_thread_group_free(g);
        g = NULL;
        tld_thread_pool_free(p);
        p = NULL;
        TEST_ASSERT(atomic_load(&job_errors) == 0, "%s, %d threads: a job reported an error", what, nt);
        TEST_ASSERT(atomic_load(&x.nodes) == want_nodes, "%s, %d threads: %lld of %lld nodes ran (G4)",
                    what, nt, (long long) atomic_load(&x.nodes), (long long) want_nodes);
        TEST_ASSERT(top.sum == want_sum, "%s, %d threads: the checksum differs from the serial sum (G4)", what, nt);
        tld_log("%s, %d threads: jobs of other groups nested up to %d deep in a wait", what, nt,
                atomic_load(&x.nest_max));
        TEST_ASSERT(atomic_load(&x.nest_max) <= 8,
                    "%s, %d threads: jobs of other groups nested %d deep in one thread's waits (G4: at most 8)",
                    what, nt, atomic_load(&x.nest_max));
        if(spread){
                *spread = tctx_spread(&x);
        }
        tctx_free(&x);
        tids_free(&t);
        return TLD_OK;
ERROR:
        tld_thread_group_free(g);
        tld_thread_pool_free(p);
        tctx_free(&x);
        tids_free(&t);
        return TLD_FAIL;
}

static uint64_t mix_sum(int64_t from, int64_t to)
{
        uint64_t s = 0;
        for(int64_t i = from; i < to; i++){
                s += mix((uint64_t) i);
        }
        return s;
}

/* The thread counts of the fork-join checks: 2 (enough, G4) and THREADS. */
static int fj_threads(int nt, int *out)
{
        out[0] = 2;
        out[1] = nt;
        return nt > 2 ? 2 : 1;
}

static int ck_tree_balanced(int nt, double scale)
{
        const int64_t leaves = scaled(8192, scale);
        int th[2];
        int k = fj_threads(nt, th);
        for(int i = 0; i < k; i++){
                TEST_RUN(run_tree(th[i], tree_job, 0, leaves, 2 * leaves - 1, mix_sum(0, leaves), NULL, 0,
                                  "a balanced fork-join tree"));
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* The chain is 1000 levels deep whatever SCALE says: each level keeps a frame on some
   worker's stack. SCALE repeats it. */
#define CHAIN_DEPTH 1000

static int ck_tree_chain(int nt, double scale)
{
        const int64_t reps = scaled(1, scale);
        int th[2];
        int k = fj_threads(nt, th);
        for(int i = 0; i < k; i++){
                for(int64_t r = 0; r < reps; r++){
                        TEST_RUN(run_tree(th[i], chain_job, 0, CHAIN_DEPTH, 2 * CHAIN_DEPTH + 1,
                                          mix_sum(0, CHAIN_DEPTH + 1), NULL, 0, "a chain (a degenerate tree)"));
                }
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* G4, the nesting cap: with W children queued at once, a wait that ran any queued job
   would nest the siblings in each other's waits, W deep. Jobs of other groups nest at
   most 8 deep: run_tree counts the depth, and the stack a thread_id uses stays small
   whatever W is. */
#define WIDE_SPREAD_MAX ((size_t) 256 * 1024)

static int ck_tree_wide(int nt, double scale)
{
        const int64_t w = scaled(4096, scale);
        size_t spread = 0;
        int th[2];
        int k = fj_threads(nt, th);
        for(int i = 0; i < k; i++){
                TEST_RUN(run_tree(th[i], wide_root, 0, w, 1 + 3 * w, mix_sum(0, 2 * w), &spread, 0,
                                  "a wide tree"));
                tld_log("%d threads: stack spread %zu KiB", th[i], spread / 1024);
                TEST_ASSERT(spread <= WIDE_SPREAD_MAX,
                            "%d threads: jobs used %zu KiB of one thread's stack, more than %zu KiB: "
                            "waits nest other groups' jobs without a cap (G4)",
                            th[i], spread / 1024, WIDE_SPREAD_MAX / 1024);
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* G8 with G4: a balanced tree whose nodes free their group without waiting for it
   first; free waits as wait does, so on a worker it runs queued jobs meanwhile. */
static int ck_tree_free(int nt, double scale)
{
        const int64_t leaves = scaled(2048, scale);
        int th[2];
        int k = fj_threads(nt, th);
        for(int i = 0; i < k; i++){
                TEST_RUN(run_tree(th[i], tree_job, 0, leaves, 2 * leaves - 1, mix_sum(0, leaves), NULL, 1,
                                  "a fork-join tree that frees its groups without waiting (G8)"));
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* G4, the pool never stalls: on 2 workers, job R (worker A) adds child C to group G,
   which starts on worker B and blocks on a gate, and then R waits for G. A plain job
   that opens the gate is queued next: only A, waiting below the cap, can run it. The
   check opens the gate itself after 5 s x SCALE, so a stall fails instead of hanging. */
struct stall {
        struct gate gate;
        atomic_int c_started;
        atomic_int r_ready;
        atomic_int opened;
        int rc;
};

static void stall_c(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct stall *x = data;
        (void) p;
        (void) start;
        (void) end;
        (void) thread_id;
        atomic_store(&x->c_started, 1);
        gate_wait(&x->gate);
}

static void stall_open(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct stall *x = data;
        (void) p;
        (void) start;
        (void) end;
        (void) thread_id;
        atomic_store(&x->opened, 1);
        gate_open(&x->gate);
}

static void stall_r(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct stall *x = data;
        tld_thread_group *g = NULL;
        (void) start;
        (void) end;
        (void) thread_id;
        if(tld_thread_group_alloc(&g, p) != TLD_OK){
                JOB_FAIL("tld_thread_group_alloc failed in a job");
        }else if(tld_thread_group_add(g, stall_c, x, 0, 1) != TLD_OK){
                JOB_FAIL("tld_thread_group_add failed in a job");
        }else if(!await_count_for(&x->c_started, 1, 5.0)){
                JOB_FAIL("the group's job did not start on the other worker");
        }else{
                atomic_store(&x->r_ready, 1);
                x->rc = tld_thread_group_wait(g);
        }
        atomic_store(&x->r_ready, 1);
        tld_thread_group_free(g);
}

static int ck_never_stalls(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        struct stall x;
        int opened;
        (void) nt;
        memset(&x, 0, sizeof x);
        gate_init(&x.gate);
        x.rc = -1;
        TEST_RUN(tld_thread_pool_alloc(&p, 0, 2));
        TEST_RUN(tld_thread_pool_add(p, stall_r, &x, 0, 1));
        await_count(&x.r_ready, 1);
        TEST_ASSERT(atomic_load(&job_errors) == 0, "a job reported an error");
        TEST_RUN(tld_thread_pool_add(p, stall_open, &x, 0, 1));
        opened = await_count_for(&x.opened, 1, hang_limit(scale) / 6);
        gate_open(&x.gate);
        TEST_RUN(tld_thread_pool_wait(p));
        TEST_ASSERT(opened, "a queued job did not run while one worker waited for a group and the other "
                    "was blocked: the pool stalled (G4)");
        TEST_ASSERT(x.rc == TLD_OK, "the group's wait returned %d", x.rc);
        tld_thread_pool_free(p);
        gate_destroy(&x.gate);
        return TLD_OK;
ERROR:
        gate_open(&x.gate);
        tld_thread_pool_free(p);
        gate_destroy(&x.gate);
        return TLD_FAIL;
}

/* G4, the nesting cap, at any size. On 12 workers, eleven are held: B1 to B9, jobs of
   groups H1 to H9, on a gate (hold), and two plain jobs on another (park). Job L1 runs on
   the last worker; Li adds the plain job L(i+1) and waits for Hi, whose one job is
   running, so L(i+1) can run only inside that wait: L2 to L9 nest 8 deep on one thread
   and L9 waits at the cap. (1) A plain job X queued now must wait: at the cap a waiter
   runs only its own group's jobs. (2) With park open, two workers are idle. Rounds of K
   (a job of H9) and J (a plain job) are added: K's add wakes L9's thread and J's an idle
   worker, which may take K first. L9's thread then cannot run J and must pass its
   wake-up on, or J waits while a worker sleeps; K waits for J, so that shows as K
   timing out. */
#define CAP_LEVELS 9                    /* L1 to L9: L9 runs 8 deep */

struct capx {
        tld_thread_group *h[CAP_LEVELS];
        struct gate hold;
        struct gate park;
        atomic_int held;                /* jobs blocked on hold or park */
        atomic_int level;               /* the deepest level started */
        atomic_int capped;              /* L9 is about to wait */
        atomic_int x_ran;
        atomic_int j_started;
        atomic_int round_done;
        atomic_int lost;
        int tid[CAP_LEVELS];
};

/* start 0: block on hold; 1: on park. */
static void cap_hold(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct capx *x = data;
        (void) p;
        (void) end;
        (void) thread_id;
        atomic_fetch_add(&x->held, 1);
        gate_wait(start ? &x->park : &x->hold);
}

/* Level start + 1. */
static void cap_level(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct capx *x = data;
        const int i = (int) start;
        (void) end;
        x->tid[i] = thread_id;
        atomic_store(&x->level, i + 1);
        if(i + 1 < CAP_LEVELS){
                if(tld_thread_pool_add(p, cap_level, x, i + 1, i + 2) != TLD_OK){
                        JOB_FAIL("tld_thread_pool_add failed in a job");
                        return;
                }
        }else{
                atomic_store(&x->capped, 1);
        }
        if(tld_thread_group_wait(x->h[i]) != TLD_OK){
                JOB_FAIL("the wait of level %d failed", i + 1);
        }
}

static void cap_x(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct capx *x = data;
        (void) p;
        (void) start;
        (void) end;
        (void) thread_id;
        atomic_store(&x->x_ran, 1);
}

static void cap_j(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct capx *x = data;
        (void) p;
        (void) start;
        (void) end;
        (void) thread_id;
        atomic_store(&x->j_started, 1);
        atomic_fetch_add(&x->round_done, 1);
}

static void cap_k(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct capx *x = data;
        (void) p;
        (void) start;
        (void) end;
        (void) thread_id;
        if(!await_count_for(&x->j_started, 1, 2.0)){
                atomic_store(&x->lost, 1);
        }
        atomic_fetch_add(&x->round_done, 1);
}

static int ck_nest_cap(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        struct capx x;
        const int64_t rounds = scaled(100, scale);
        int64_t r = 0;
        (void) nt;
        memset(&x, 0, sizeof x);
        gate_init(&x.hold);
        gate_init(&x.park);
        TEST_RUN(tld_thread_pool_alloc(&p, 0, CAP_LEVELS + 3));
        for(int i = 0; i < CAP_LEVELS; i++){
                TEST_RUN(tld_thread_group_alloc(&x.h[i], p));
                TEST_RUN(tld_thread_group_add(x.h[i], cap_hold, &x, 0, 1));
        }
        TEST_RUN(tld_thread_pool_add(p, cap_hold, &x, 1, 2));
        TEST_RUN(tld_thread_pool_add(p, cap_hold, &x, 1, 2));
        await_count(&x.held, CAP_LEVELS + 2);
        TEST_RUN(tld_thread_pool_add(p, cap_level, &x, 0, 1));
        TEST_ASSERT(await_count_for(&x.capped, 1, hang_limit(scale) / 6),
                    "jobs of other groups nested only %d deep in one thread's waits: the levels stopped "
                    "(tld.h nests them up to 8 deep)", atomic_load(&x.level) - 1);
        for(int i = 1; i < CAP_LEVELS; i++){
                TEST_ASSERT(x.tid[i] == x.tid[0], "level %d ran as thread_id %d, not nested on thread_id %d",
                            i + 1, x.tid[i], x.tid[0]);
        }
        /* (1) */
        TEST_RUN(tld_thread_pool_add(p, cap_x, &x, 0, 1));
        sleep_ms(100);
        TEST_ASSERT(atomic_load(&x.x_ran) == 0,
                    "a waiter with 8 jobs of other groups nested in its thread's waits ran a queued "
                    "plain job: no nesting cap (G4: at most 8)");
        gate_open(&x.park);
        await_count(&x.x_ran, 1);
        /* (2) */
        for(r = 0; r < rounds && atomic_load(&x.lost) == 0; r++){
                atomic_store(&x.j_started, 0);
                atomic_store(&x.round_done, 0);
                TEST_RUN(tld_thread_group_add(x.h[CAP_LEVELS - 1], cap_k, &x, 0, 1));
                TEST_RUN(tld_thread_pool_add(p, cap_j, &x, 0, 1));
                await_count(&x.round_done, 2);
        }
        tld_log("%lld rounds of a job of the capped waiter's group and a plain job", (long long) r);
        TEST_ASSERT(atomic_load(&x.lost) == 0,
                    "round %lld: a plain job stayed queued for 2 s while a worker slept: the waiter at the "
                    "cap, woken for its group's job that another worker took, did not pass the wake-up on "
                    "(G4: the pool never stalls)", (long long) r);
        gate_open(&x.hold);
        TEST_RUN(tld_thread_pool_wait(p));
        for(int i = 0; i < CAP_LEVELS; i++){
                tld_thread_group_free(x.h[i]);
        }
        tld_thread_pool_free(p);
        gate_destroy(&x.hold);
        gate_destroy(&x.park);
        return TLD_OK;
ERROR:
        /* every job ends before a group is freed: a level may still be leaving its wait */
        gate_open(&x.hold);
        gate_open(&x.park);
        (void) tld_thread_pool_wait(p);
        for(int i = 0; i < CAP_LEVELS; i++){
                tld_thread_group_free(x.h[i]);
        }
        tld_thread_pool_free(p);
        gate_destroy(&x.hold);
        gate_destroy(&x.park);
        return TLD_FAIL;
}

/* G5: a wait on a thread that is not a worker of the pool sleeps and runs no jobs. */
struct sleeper {
        pthread_t forbidden;            /* the waiting thread */
        atomic_int on_forbidden;
        atomic_int ran;
        double ms;
        struct tids *tids;
};

static void sleep_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct sleeper *s = data;
        (void) p;
        (void) start;
        (void) end;
        tid_note(s->tids, thread_id);
        if(pthread_equal(pthread_self(), s->forbidden)){
                atomic_fetch_add(&s->on_forbidden, 1);
        }
        sleep_ms(s->ms);
        atomic_fetch_add(&s->ran, 1);
}

struct cross {
        tld_thread_pool *b;
        struct sleeper s;
        int n;
        int rc;
};

/* A job of pool A waits for a group of pool B: to B it is any other thread. */
static void cross_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct cross *x = data;
        tld_thread_group *g = NULL;
        (void) p;
        (void) start;
        (void) end;
        (void) thread_id;
        x->s.forbidden = pthread_self();
        x->rc = TLD_FAIL;
        if(tld_thread_group_alloc(&g, x->b) != TLD_OK){
                return;
        }
        for(int i = 0; i < x->n; i++){
                if(tld_thread_group_add(g, sleep_job, &x->s, i, i + 1) != TLD_OK){
                        tld_thread_group_free(g);
                        return;
                }
        }
        x->rc = tld_thread_group_wait(g);
        tld_thread_group_free(g);
}

/* The CPU time and the context switches of the process while a thread that is not a
   worker of the pool waits 200 ms for sleeping jobs: a wait that spins or yields shows
   CPU time, one that polls with short sleeps shows hundreds of context switches. */
#define SLEEP_WAIT_MS 200

static int quiet_wait(double t0, double c0, long s0, const char *what)
{
        double wall = now_s() - t0;
        double cpu = cpu_s() - c0;
        long sw = csw_now() - s0;
        tld_log("%s: %.3f s, %.3f s of CPU, %ld context switches", what, wall, cpu, sw);
        TEST_ASSERT(cpu <= 0.25 * wall + 0.02, "%s: waiting %.3f s for sleeping jobs used %.3f s of CPU: "
                    "the wait spins (G5)", what, wall, cpu);
        TEST_ASSERT(sw <= 100, "%s: waiting %.3f s for sleeping jobs took %ld context switches: "
                    "the wait polls instead of sleeping on a condition variable (G5)", what, wall, sw);
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

static int ck_wait_sleeps(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        tld_thread_pool *q = NULL;
        tld_thread_pool *a = NULL;
        tld_thread_group *g = NULL;
        struct sleeper s;
        struct cross x;
        struct tids t;
        double t0, c0;
        long s0;
        const int k = pool_threads(nt);
        (void) scale;
        memset(&s, 0, sizeof s);
        memset(&x, 0, sizeof x);
        memset(&t, 0, sizeof t);

        /* the main thread waits for a group, then for a parallel for, of 2 sleeping jobs
           on 2 workers */
        TEST_RUN(tids_alloc(&t, 2));
        s.forbidden = pthread_self();
        s.ms = SLEEP_WAIT_MS;
        s.tids = &t;
        TEST_RUN(tld_thread_pool_alloc(&q, 0, 2));
        TEST_RUN(tld_thread_group_alloc(&g, q));
        t0 = now_s();
        c0 = cpu_s();
        s0 = csw_now();
        TEST_RUN(tld_thread_group_add(g, sleep_job, &s, 0, 1));
        TEST_RUN(tld_thread_group_add(g, sleep_job, &s, 1, 2));
        TEST_RUN(tld_thread_group_wait(g));
        TEST_RUN(quiet_wait(t0, c0, s0, "a group's wait on the main thread"));
        TEST_ASSERT(atomic_load(&s.ran) == 2, "%d of 2 jobs ran", atomic_load(&s.ran));
        tld_thread_group_free(g);
        g = NULL;
        t0 = now_s();
        c0 = cpu_s();
        s0 = csw_now();
        TEST_RUN(tld_thread_pool_for(q, 0, 2, sleep_job, &s));
        TEST_RUN(quiet_wait(t0, c0, s0, "tld_thread_pool_for on the main thread (F3)"));
        TEST_ASSERT(atomic_load(&s.ran) == 4, "%d of 2 chunks ran", atomic_load(&s.ran) - 2);
        TEST_ASSERT(atomic_load(&s.on_forbidden) == 0, "the waiting main thread ran %d jobs (G5)",
                    atomic_load(&s.on_forbidden));

        /* a worker of another pool waits for a group of q: to q it is any other thread */
        x.b = q;
        x.n = 2;
        x.s.ms = SLEEP_WAIT_MS;
        x.s.tids = &t;
        TEST_RUN(tld_thread_pool_alloc(&a, 0, 2));
        t0 = now_s();
        c0 = cpu_s();
        s0 = csw_now();
        TEST_RUN(tld_thread_pool_add(a, cross_job, &x, 0, 1));
        TEST_RUN(tld_thread_pool_wait(a));
        TEST_RUN(quiet_wait(t0, c0, s0, "a group's wait in a job of another pool"));
        TEST_ASSERT(x.rc == TLD_OK, "a job of another pool could not wait for a group (G5)");
        TEST_ASSERT(atomic_load(&x.s.ran) == x.n, "%d of %d jobs ran", atomic_load(&x.s.ran), x.n);
        TEST_ASSERT(atomic_load(&x.s.on_forbidden) == 0,
                    "a worker of another pool ran %d jobs while it waited (G5)", atomic_load(&x.s.on_forbidden));
        tld_thread_pool_free(a);
        a = NULL;
        tld_thread_pool_free(q);
        q = NULL;
        tids_free(&t);

        /* THREADS workers busy with short jobs: the main thread's wait runs none of them */
        memset(&s, 0, sizeof s);
        TEST_RUN(tids_alloc(&t, k));
        s.forbidden = pthread_self();
        s.ms = 5;
        s.tids = &t;
        TEST_RUN(tld_thread_pool_alloc(&p, 0, nt));
        TEST_RUN(tld_thread_group_alloc(&g, p));
        for(int i = 0; i < 4 * k; i++){
                TEST_RUN(tld_thread_group_add(g, sleep_job, &s, i, i + 1));
        }
        TEST_RUN(tld_thread_group_wait(g));
        TEST_ASSERT(atomic_load(&s.ran) == 4 * k, "%d of %d jobs ran", atomic_load(&s.ran), 4 * k);
        TEST_ASSERT(atomic_load(&s.on_forbidden) == 0, "the waiting main thread ran %d jobs (G5)",
                    atomic_load(&s.on_forbidden));
        TEST_ASSERT(atomic_load(&job_errors) == 0, "a job reported an error");
        tld_thread_group_free(g);
        tld_thread_pool_free(p);
        tids_free(&t);
        return TLD_OK;
ERROR:
        tld_thread_group_free(g);
        tld_thread_pool_free(a);
        tld_thread_pool_free(q);
        tld_thread_pool_free(p);
        tids_free(&t);
        return TLD_FAIL;
}

/* G6: a time limit stops the pool while a group has jobs running and queued. */
struct g6 {
        time_t t0;
        struct gate gate;
        atomic_int started;
        atomic_int long_done;
        atomic_int ran;                 /* queued jobs that ran */
        atomic_int late;                /* jobs that started after the wait returned */
        atomic_int after_wait;
};

static void g6_first(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct g6 *x = data;
        (void) p;
        (void) start;
        (void) end;
        (void) thread_id;
        atomic_fetch_add(&x->started, 1);
        gate_wait(&x->gate);
        wait_past(x->t0);
}

static void g6_long(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct g6 *x = data;
        g6_first(p, data, start, end, thread_id);
        sleep_ms(200);
        atomic_store(&x->long_done, 1);
}

static void g6_rest(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct g6 *x = data;
        (void) p;
        (void) start;
        (void) end;
        (void) thread_id;
        if(atomic_load(&x->after_wait)){
                atomic_fetch_add(&x->late, 1);
        }
        atomic_fetch_add(&x->ran, 1);
}

static int ck_stop_group(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        tld_thread_group *g = NULL;
        struct g6 x;
        int rc_wait, rc_add, rc_pool, n1, n2;
        const int64_t m = scaled(100, scale);
        (void) nt;
        memset(&x, 0, sizeof x);
        gate_init(&x.gate);
        TEST_RUN(tld_thread_pool_alloc(&p, 1e-9, 2));
        x.t0 = time(NULL);
        TEST_RUN(tld_thread_group_alloc(&g, p));
        TEST_RUN(tld_thread_group_add(g, g6_first, &x, 0, 1));
        TEST_RUN(tld_thread_group_add(g, g6_long, &x, 1, 2));
        await_count(&x.started, 2);
        for(int64_t i = 0; i < m; i++){
                TEST_RUN(tld_thread_group_add(g, g6_rest, &x, i, i + 1));
        }
        gate_open(&x.gate);
        test_expect_errors();
        rc_wait = tld_thread_group_wait(g);
        atomic_store(&x.after_wait, 1);
        n1 = test_expect_errors_end();
        TEST_ASSERT(rc_wait == TLD_FAIL, "the group's wait returned TLD_OK after a stop dropped its jobs (G6)");
        TEST_ASSERT(n1 == 0, "the group's wait printed %d ERROR lines after a stop (G6: no message)", n1);
        TEST_ASSERT(atomic_load(&x.long_done) == 1, "the group's wait returned before its running job finished (G6)");
        sleep_ms(50);
        TEST_ASSERT(atomic_load(&x.late) == 0, "%d jobs of the group started after its wait returned (G3, G6)",
                    atomic_load(&x.late));
        /* both workers were busy when the limit passed, so no queued job could start */
        TEST_ASSERT(atomic_load(&x.ran) == 0, "%d queued jobs ran although the pool had stopped (G6)",
                    atomic_load(&x.ran));
        test_expect_errors();
        rc_add = tld_thread_group_add(g, g6_rest, &x, 0, 1);
        rc_pool = tld_thread_pool_wait(p);
        n2 = test_expect_errors_end();
        TEST_ASSERT(rc_add == TLD_FAIL, "a stopped pool's group accepted a job (G6)");
        TEST_ASSERT(rc_pool == TLD_FAIL, "tld_thread_pool_wait hid the dropped group jobs (G6)");
        TEST_ASSERT(n2 == 0, "the refusal printed %d ERROR lines (G6: no message)", n2);
        tld_thread_group_free(g);
        tld_thread_pool_free(p);
        gate_destroy(&x.gate);
        return TLD_OK;
ERROR:
        gate_open(&x.gate);
        tld_thread_group_free(g);
        tld_thread_pool_free(p);
        gate_destroy(&x.gate);
        return TLD_FAIL;
}

/* G7: a group takes more jobs after a wait and is waited for again. */
static int ck_group_reuse(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        tld_thread_group *g = NULL;
        struct count c;
        struct tids t;
        const int64_t n = scaled(200, scale);
        memset(&c, 0, sizeof c);
        memset(&t, 0, sizeof t);
        TEST_RUN(tids_alloc(&t, pool_threads(nt)));
        TEST_RUN(count_alloc(&c, n, &t));
        c.sleep_every = 16;
        c.sleep_ms = 1;
        TEST_RUN(tld_thread_pool_alloc(&p, 0, nt));
        TEST_RUN(tld_thread_group_alloc(&g, p));
        TEST_RUN(tld_thread_group_wait(g));     /* an empty group */
        for(int round = 0; round < 5; round++){
                count_reset(&c);
                TEST_RUN(group_add_range(g, &c, 0, n));
                TEST_RUN(tld_thread_group_wait(g));
                TEST_RUN(count_exact(&c, n, "a round of group jobs, then the group's wait (G7)"));
                TEST_RUN(tld_thread_group_wait(g));
        }
        tld_thread_group_free(g);
        tld_thread_pool_free(p);
        count_free(&c);
        tids_free(&t);
        return TLD_OK;
ERROR:
        tld_thread_group_free(g);
        tld_thread_pool_free(p);
        count_free(&c);
        tids_free(&t);
        return TLD_FAIL;
}

/* G8: free waits for the group's jobs; free from one of the group's jobs is an error. */
struct g8 {
        tld_thread_group *g;
        atomic_int done;
};

static void g8_free_own(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct g8 *x = data;
        (void) p;
        (void) start;
        (void) end;
        (void) thread_id;
        tld_thread_group_free(x->g);
        atomic_store(&x->done, 1);
}

static int ck_group_free_waits(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        tld_thread_group *g = NULL;
        struct count c;
        struct g8 x;
        int n_err, rc;
        const int64_t n = 4 * pool_threads(nt) * scaled(1, scale);
        memset(&c, 0, sizeof c);
        memset(&x, 0, sizeof x);
        TEST_RUN(count_alloc(&c, n, NULL));
        c.sleep_every = 1;
        c.sleep_ms = 5;
        TEST_RUN(tld_thread_pool_alloc(&p, 0, nt));
        TEST_RUN(tld_thread_group_alloc(&g, p));
        TEST_RUN(group_add_range(g, &c, 0, n));
        tld_thread_group_free(g);
        g = NULL;
        TEST_RUN(count_exact(&c, n, "tld_thread_group_free with jobs queued (G8)"));
        test_expect_errors();
        tld_thread_group_free(NULL);
        n_err = test_expect_errors_end();
        TEST_ASSERT(n_err == 0, "tld_thread_group_free(NULL) printed an ERROR line (G8)");
        /* free from one of the group's own jobs */
        TEST_RUN(tld_thread_group_alloc(&g, p));
        x.g = g;
        test_expect_errors();
        rc = tld_thread_group_add(g, g8_free_own, &x, 0, 1);
        if(rc == TLD_OK){
                rc = tld_thread_group_wait(g);
        }
        n_err = test_expect_errors_end();
        TEST_ASSERT(rc == TLD_OK, "the group failed after a job tried to free it (G8: nothing freed)");
        TEST_ASSERT(atomic_load(&x.done) == 1, "the job that frees its own group did not finish");
        TEST_ASSERT(n_err >= 1, "tld_thread_group_free from the group's own job printed no ERROR line (G8)");
        count_reset(&c);
        c.sleep_every = 0;
        TEST_RUN(group_add_range(g, &c, 0, n));     /* the group still works */
        TEST_RUN(tld_thread_group_wait(g));
        TEST_RUN(count_exact(&c, n, "jobs of the group after the refused free"));
        tld_thread_group_free(g);
        tld_thread_pool_free(p);
        count_free(&c);
        return TLD_OK;
ERROR:
        tld_thread_group_free(g);
        tld_thread_pool_free(p);
        count_free(&c);
        return TLD_FAIL;
}

/* G8, and the same for wait: tld_thread_group_wait or _free called inside a job of the
   group would wait for itself, so it prints an ERROR line and returns at once (wait gives
   TLD_FAIL, free frees nothing). (1) From a job of the group. (2) From a plain job B that
   runs inside the wait of job A of the group: on 2 workers, A adds child C to another
   group, C starts on the other worker and blocks on a gate, A adds B and waits for C's
   group, so only A's thread can run B, inside that wait. B opens the gate. A call that
   waited would never return (the alarm ends the check). */
struct selfw {
        tld_thread_group *g0;           /* the group B waits for and frees */
        tld_thread_group *g1;           /* C's group */
        struct gate gate;
        atomic_int c_started;
        atomic_int b_done;
        int a_tid;
        int b_tid;
        int wait_rc;
        double secs;
};

static void selfw_c(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct selfw *x = data;
        (void) p;
        (void) start;
        (void) end;
        (void) thread_id;
        atomic_store(&x->c_started, 1);
        gate_wait(&x->gate);
}

static void selfw_b(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct selfw *x = data;
        double t0 = now_s();
        (void) p;
        (void) start;
        (void) end;
        x->b_tid = thread_id;
        x->wait_rc = tld_thread_group_wait(x->g0);
        tld_thread_group_free(x->g0);
        x->secs = now_s() - t0;
        atomic_store(&x->b_done, 1);
        gate_open(&x->gate);
}

static void selfw_a(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct selfw *x = data;
        (void) start;
        (void) end;
        x->a_tid = thread_id;
        if(tld_thread_group_add(x->g1, selfw_c, x, 0, 1) != TLD_OK){
                JOB_FAIL("tld_thread_group_add failed in a job");
        }else if(!await_count_for(&x->c_started, 1, 5.0)){
                JOB_FAIL("the child did not start on the other worker");
        }else if(tld_thread_pool_add(p, selfw_b, x, 0, 1) != TLD_OK){
                JOB_FAIL("tld_thread_pool_add failed in a job");
        }else if(tld_thread_group_wait(x->g1) != TLD_OK){
                JOB_FAIL("the wait for the child's group failed");
        }
        gate_open(&x->gate);
}

/* Run job fn of a new group x->g0 (and x->g1 when two) on p and wait for x->g0; the
   ERROR lines printed meanwhile go to *n_err. */
static int selfw_run(tld_thread_pool *p, struct selfw *x, tld_thread_job *fn, int two, int *n_err)
{
        int rc;
        x->wait_rc = -1;
        x->a_tid = -1;
        x->b_tid = -2;
        TEST_RUN(tld_thread_group_alloc(&x->g0, p));
        if(two){
                TEST_RUN(tld_thread_group_alloc(&x->g1, p));
        }
        test_expect_errors();
        rc = tld_thread_group_add(x->g0, fn, x, 0, 1);
        if(rc == TLD_OK){
                rc = tld_thread_group_wait(x->g0);
        }
        *n_err = test_expect_errors_end();
        TEST_ASSERT(rc == TLD_OK, "the group failed after a job tried to wait for it and free it");
        TEST_ASSERT(atomic_load(&x->b_done) == 1, "the job that waits for and frees the group did not run");
        TEST_ASSERT(x->wait_rc == TLD_FAIL, "the wait returned %d, not TLD_FAIL", x->wait_rc);
        TEST_ASSERT(x->secs < 1.0, "the wait and the free took %.2f s (at once)", x->secs);
        return TLD_OK;
ERROR:
        gate_open(&x->gate);
        return TLD_FAIL;
}

static void selfw_free(struct selfw *x)
{
        gate_open(&x->gate);
        tld_thread_group_free(x->g1);
        tld_thread_group_free(x->g0);
        gate_destroy(&x->gate);
}

static int ck_group_self_wait(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        struct selfw own;
        struct selfw nested;
        int n_err = 0;
        (void) nt;
        (void) scale;
        memset(&own, 0, sizeof own);
        memset(&nested, 0, sizeof nested);
        gate_init(&own.gate);
        gate_init(&nested.gate);
        TEST_RUN(tld_thread_pool_alloc(&p, 0, 2));
        TEST_RUN(selfw_run(p, &own, selfw_b, 0, &n_err));
        TEST_ASSERT(n_err >= 2, "wait and free from a job of the group printed %d ERROR lines, not one each", n_err);
        TEST_RUN(selfw_run(p, &nested, selfw_a, 1, &n_err));
        TEST_ASSERT(nested.b_tid == nested.a_tid,
                    "job B ran as thread_id %d, not inside the wait of job A (thread_id %d)",
                    nested.b_tid, nested.a_tid);
        TEST_ASSERT(n_err >= 2, "wait and free from a job run inside the wait of a job of the group printed "
                    "%d ERROR lines, not one each", n_err);
        selfw_free(&own);
        selfw_free(&nested);
        tld_thread_pool_free(p);
        return TLD_OK;
ERROR:
        gate_open(&own.gate);
        gate_open(&nested.gate);
        (void) tld_thread_pool_wait(p);
        selfw_free(&own);
        selfw_free(&nested);
        tld_thread_pool_free(p);
        return TLD_FAIL;
}

/* F1, F2, F4: the chunks of tld_thread_pool_for. */
struct fcov {
        int64_t base;
        int64_t n;                      /* 0: no per-index count */
        atomic_int *hits;
        int64_t (*ch)[2];
        int cap;
        atomic_int nch;
        struct tids *tids;
};

static void for_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct fcov *f = data;
        int k = atomic_fetch_add(&f->nch, 1);
        (void) p;
        tid_note(f->tids, thread_id);
        if(k < f->cap){
                f->ch[k][0] = start;
                f->ch[k][1] = end;
        }
        for(int64_t i = start; f->n && i < end; i++){
                if(i - f->base < 0 || i - f->base >= f->n){
                        JOB_FAIL("a chunk holds index %lld, outside the range", (long long) i);
                        return;
                }
                atomic_fetch_add(&f->hits[i - f->base], 1);
        }
}

static int cmp_chunk(const void *a, const void *b)
{
        const int64_t *x = a;
        const int64_t *y = b;
        return (x[0] > y[0]) - (x[0] < y[0]);
}

/* tld_thread_pool_for over [start, end) on p (k workers): the chunks are consecutive,
   disjoint, cover the range exactly, number min(4k, length), and (with hits) every index
   is called once. */
static int for_case(tld_thread_pool *p, int k, struct tids *t, int64_t start, int64_t end, int hits)
{
        struct fcov f;
        int rc;
        int64_t len = end > start ? end - start : 0;
        int64_t want = len < 4 * (int64_t) k ? len : 4 * (int64_t) k;
        memset(&f, 0, sizeof f);
        f.base = start;
        f.tids = t;
        f.cap = 4 * k + 16;
        f.ch = malloc(sizeof *f.ch * (size_t) f.cap);
        atomic_init(&f.nch, 0);
        TEST_ASSERT(f.ch != NULL, "out of memory");
        if(hits && len){
                f.n = len;
                f.hits = calloc((size_t) len, sizeof *f.hits);
                TEST_ASSERT(f.hits != NULL, "out of memory");
        }
        rc = tld_thread_pool_for(p, start, end, for_job, &f);
        TEST_ASSERT(rc == TLD_OK, "tld_thread_pool_for over [%lld, %lld) failed (F1)", (long long) start, (long long) end);
        TEST_ASSERT(atomic_load(&f.nch) == want, "[%lld, %lld) on %d workers: %d chunks, not %lld (F1, F2)",
                    (long long) start, (long long) end, k, atomic_load(&f.nch), (long long) want);
        qsort(f.ch, (size_t) want, sizeof *f.ch, cmp_chunk);
        for(int64_t i = 0; i < want; i++){
                int64_t s = f.ch[i][0];
                int64_t e = f.ch[i][1];
                TEST_ASSERT(e > s, "[%lld, %lld): an empty chunk [%lld, %lld) (F1)",
                            (long long) start, (long long) end, (long long) s, (long long) e);
                TEST_ASSERT(s == (i == 0 ? start : f.ch[i - 1][1]),
                            "[%lld, %lld): chunk %lld starts at %lld: a gap or an overlap (F1)",
                            (long long) start, (long long) end, (long long) i, (long long) s);
        }
        TEST_ASSERT(want == 0 || f.ch[want - 1][1] == end, "[%lld, %lld): the chunks end at %lld (F1)",
                    (long long) start, (long long) end, (long long) f.ch[want - 1][1]);
        for(int64_t i = 0; i < f.n; i++){
                int h = atomic_load(&f.hits[i]);
                TEST_ASSERT(h == 1, "[%lld, %lld): index %lld was called %d times (F1)",
                            (long long) start, (long long) end, (long long) (start + i), h);
        }
        free(f.ch);
        free(f.hits);
        return TLD_OK;
ERROR:
        free(f.ch);
        free(f.hits);
        return TLD_FAIL;
}

static int ck_for_cover(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        struct tids t;
        const int64_t big = scaled(1000000, scale);
        int th[2];
        int n_th = fj_threads(nt, th);
        memset(&t, 0, sizeof t);
        for(int i = 0; i < n_th; i++){
                const int k = pool_threads(th[i]);
                const int64_t cases[][3] = {    /* start, end, count every index */
                        {0, 0, 1}, {5, 3, 1}, {-7, -7, 1},                      /* F2: empty */
                        {7, 8, 1}, {-1, 0, 1},                                  /* one index */
                        {100, 100 + k - 1, 1}, {0, 4 * k - 1, 1}, {0, 4 * k, 1}, {0, 4 * k + 1, 1},
                        {0, big, 1}, {-big / 2, big - big / 2, 1},              /* F4: negative start */
                        {(int64_t) INT32_MAX - 5000, (int64_t) INT32_MAX + 5000, 1},   /* F4 */
                        {(int64_t) INT32_MAX * 3, (int64_t) INT32_MAX * 3 + 4 * k + 3, 1},
                        {-3000000000LL, 6000000000LL, 0},                       /* F4: long */
                        {-(1LL << 40), 1LL << 40, 0},
                        {INT64_MIN / 2, INT64_MAX / 2, 0},                      /* length INT64_MAX */
                        {INT64_MAX - 5, INT64_MAX, 1}, {INT64_MIN, INT64_MIN + 3, 1},
                };
                TEST_RUN(tids_alloc(&t, k));
                TEST_RUN(tld_thread_pool_alloc(&p, 0, th[i]));
                for(size_t c = 0; c < sizeof cases / sizeof cases[0]; c++){
                        TEST_RUN(for_case(p, k, &t, cases[c][0], cases[c][1], (int) cases[c][2]));
                }
                tld_thread_pool_free(p);
                p = NULL;
                tids_free(&t);
                TEST_ASSERT(atomic_load(&job_errors) == 0, "a chunk reported an error");
        }
        return TLD_OK;
ERROR:
        tld_thread_pool_free(p);
        tids_free(&t);
        return TLD_FAIL;
}

/* F3: tld_thread_pool_for inside jobs, inside another tld_thread_pool_for, and from
   several threads that are not workers at once; a grid of R x C cells, each once. */
struct grid {
        int64_t rows;
        int64_t cols;
        atomic_int *hits;
        struct tids *tids;
};

struct row {
        struct grid *g;
        int64_t r;
};

static void cell_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct row *rw = data;
        (void) p;
        tid_note(rw->g->tids, thread_id);
        for(int64_t c = start; c < end; c++){
                atomic_fetch_add(&rw->g->hits[rw->r * rw->g->cols + c], 1);
        }
}

/* Rows [start, end): one inner tld_thread_pool_for over the columns of each row. data is
   the array of rows. */
static void rows_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct row *rows = data;
        tid_note(rows[0].g->tids, thread_id);
        for(int64_t r = start; r < end; r++){
                if(tld_thread_pool_for(p, 0, rows[r].g->cols, cell_job, &rows[r]) != TLD_OK){
                        JOB_FAIL("tld_thread_pool_for failed inside a job (F3)");
                }
        }
}

struct forthread {
        tld_thread_pool *p;
        struct row *rows;
        int64_t from;
        int64_t to;
        int rc;
};

static void *for_thread(void *arg)
{
        struct forthread *f = arg;
        f->rc = tld_thread_pool_for(f->p, f->from, f->to, rows_job, f->rows);
        return NULL;
}

static int grid_exact(struct grid *g, const char *what, int nt)
{
        TEST_ASSERT(atomic_load(&job_errors) == 0, "%s, %d threads: a job reported an error", what, nt);
        for(int64_t i = 0; i < g->rows * g->cols; i++){
                int h = atomic_load(&g->hits[i]);
                TEST_ASSERT(h == 1, "%s, %d threads: cell (%lld, %lld) was called %d times (F3)", what, nt,
                            (long long) (i / g->cols), (long long) (i % g->cols), h);
                atomic_store(&g->hits[i], 0);
        }
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

static int ck_for_nested(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        tld_thread_group *grp = NULL;
        struct tids t;
        struct grid g;
        struct row *rows = NULL;
        struct forthread ft[2];
        pthread_t th2[2];
        int th[2];
        int n_th = fj_threads(nt, th);
        memset(&t, 0, sizeof t);
        memset(&g, 0, sizeof g);
        g.rows = scaled(128, scale);
        g.cols = 500;
        g.hits = calloc((size_t) (g.rows * g.cols), sizeof *g.hits);
        rows = malloc(sizeof *rows * (size_t) g.rows);
        TEST_ASSERT(g.hits && rows, "out of memory");
        for(int64_t r = 0; r < g.rows; r++){
                rows[r] = (struct row){&g, r};
        }
        for(int i = 0; i < n_th; i++){
                const int64_t half = g.rows / 2;
                TEST_RUN(tids_alloc(&t, pool_threads(th[i])));
                g.tids = &t;
                TEST_RUN(tld_thread_pool_alloc(&p, 0, th[i]));
                /* inside another tld_thread_pool_for */
                TEST_RUN(tld_thread_pool_for(p, 0, g.rows, rows_job, rows));
                TEST_RUN(grid_exact(&g, "tld_thread_pool_for inside tld_thread_pool_for", th[i]));
                /* inside plain jobs */
                for(int64_t r = 0; r < g.rows; r += 4){
                        TEST_RUN(tld_thread_pool_add(p, rows_job, rows, r, r + 4 < g.rows ? r + 4 : g.rows));
                }
                TEST_RUN(tld_thread_pool_wait(p));
                TEST_RUN(grid_exact(&g, "tld_thread_pool_for inside jobs", th[i]));
                /* inside the jobs of a group */
                TEST_RUN(tld_thread_group_alloc(&grp, p));
                for(int64_t r = 0; r < g.rows; r += 4){
                        TEST_RUN(tld_thread_group_add(grp, rows_job, rows, r, r + 4 < g.rows ? r + 4 : g.rows));
                }
                TEST_RUN(tld_thread_group_wait(grp));
                tld_thread_group_free(grp);
                grp = NULL;
                TEST_RUN(grid_exact(&g, "tld_thread_pool_for inside a group's jobs", th[i]));
                /* two threads that are not workers at once */
                ft[0] = (struct forthread){p, rows, 0, half, TLD_FAIL};
                ft[1] = (struct forthread){p, rows, half, g.rows, TLD_FAIL};
                TEST_ASSERT(pthread_create(&th2[0], NULL, for_thread, &ft[0]) == 0, "pthread_create failed");
                if(pthread_create(&th2[1], NULL, for_thread, &ft[1]) != 0){
                        pthread_join(th2[0], NULL);
                        TEST_FAIL("pthread_create failed");
                }
                pthread_join(th2[0], NULL);
                pthread_join(th2[1], NULL);
                TEST_ASSERT(ft[0].rc == TLD_OK && ft[1].rc == TLD_OK, "tld_thread_pool_for from another thread failed (F3)");
                TEST_RUN(grid_exact(&g, "tld_thread_pool_for from two threads at once", th[i]));
                tld_thread_pool_free(p);
                p = NULL;
                tids_free(&t);
        }
        free(g.hits);
        free(rows);
        return TLD_OK;
ERROR:
        tld_thread_group_free(grp);
        tld_thread_pool_free(p);
        tids_free(&t);
        free(g.hits);
        free(rows);
        return TLD_FAIL;
}

/* F3: a stop drops chunks: TLD_FAIL without a message. */
struct fstop {
        time_t t0;
        atomic_int ran;
};

static void fstop_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct fstop *x = data;
        (void) p;
        (void) start;
        (void) end;
        (void) thread_id;
        wait_past(x->t0);
        atomic_fetch_add(&x->ran, 1);
}

static int ck_for_stop(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        struct fstop x;
        int rc, rc2, n_err;
        (void) nt;
        (void) scale;
        memset(&x, 0, sizeof x);
        TEST_RUN(tld_thread_pool_alloc(&p, 1e-9, 2));
        x.t0 = time(NULL);
        test_expect_errors();
        rc = tld_thread_pool_for(p, 0, 1000, fstop_job, &x);
        rc2 = tld_thread_pool_for(p, 0, 10, fstop_job, &x);
        n_err = test_expect_errors_end();
        TEST_ASSERT(atomic_load(&x.ran) >= 1, "no chunk ran before the time limit (F1)");
        TEST_ASSERT(rc == TLD_FAIL, "tld_thread_pool_for returned TLD_OK although the stop dropped chunks (F3)");
        TEST_ASSERT(atomic_load(&x.ran) <= 2, "%d of 8 chunks ran although the pool stopped after the first "
                    "(2 workers: at most 2 had started) (F3)", atomic_load(&x.ran));
        TEST_ASSERT(rc2 == TLD_FAIL, "tld_thread_pool_for on a stopped pool returned TLD_OK (F3)");
        TEST_ASSERT(n_err == 0, "the stop printed %d ERROR lines (F3: no message)", n_err);
        tld_thread_pool_free(p);
        return TLD_OK;
ERROR:
        tld_thread_pool_free(p);
        return TLD_FAIL;
}

/* G6, F3 with tld_thread_pool_stop_all: running jobs of the group finish, queued ones are
   dropped, new ones refused, all without a message. The stop is permanent for the
   process: in a run of several checks each has a process of its own, and run alone it is
   the only one. */
static int ck_stop_all_groups(int nt, double scale)
{
        tld_thread_pool *p = NULL;
        tld_thread_group *g = NULL;
        struct injob x;
        struct fcov f;
        int rc_add, rc_wait, rc_for, rc_pool, n_err;
        const int k = pool_threads(nt);
        (void) scale;
        memset(&x, 0, sizeof x);
        memset(&f, 0, sizeof f);
        gate_init(&x.gate);
        atomic_init(&x.started, 0);
        atomic_init(&f.nch, 0);
        TEST_RUN(tld_thread_pool_alloc(&p, 0, nt));
        TEST_RUN(tld_thread_group_alloc(&g, p));
        for(int i = 0; i < 3 * k; i++){
                TEST_RUN(tld_thread_group_add(g, gated_job, &x, i, i + 1));
        }
        await_count(&x.started, k);
        tld_thread_pool_stop_all();
        test_expect_errors();
        rc_add = tld_thread_group_add(g, gated_job, &x, 0, 1);
        gate_open(&x.gate);
        rc_wait = tld_thread_group_wait(g);
        rc_for = tld_thread_pool_for(p, 0, 100, for_job, &f);
        rc_pool = tld_thread_pool_wait(p);
        n_err = test_expect_errors_end();
        TEST_ASSERT(rc_add == TLD_FAIL, "a group took a job after tld_thread_pool_stop_all (G6)");
        TEST_ASSERT(rc_wait == TLD_FAIL, "the group's wait returned TLD_OK after tld_thread_pool_stop_all (G6)");
        TEST_ASSERT(atomic_load(&x.started) == k, "%d jobs started; the %d running at the stop should be all (G6)",
                    atomic_load(&x.started), k);
        TEST_ASSERT(rc_for == TLD_FAIL && atomic_load(&f.nch) == 0,
                    "tld_thread_pool_for ran after tld_thread_pool_stop_all (F3)");
        TEST_ASSERT(rc_pool == TLD_FAIL, "tld_thread_pool_wait hid the dropped jobs");
        TEST_ASSERT(n_err == 0, "the stop printed %d ERROR lines (G6: no message)", n_err);
        tld_thread_group_free(g);
        tld_thread_pool_free(p);
        gate_destroy(&x.gate);
        return TLD_OK;
ERROR:
        gate_open(&x.gate);
        tld_thread_group_free(g);
        tld_thread_pool_free(p);
        gate_destroy(&x.gate);
        return TLD_FAIL;
}

/* G2: group jobs and plain jobs share the pool's one FIFO queue (see ck_fifo). */
static int ck_group_fifo(int nt, double scale)
{
        return fifo_run(nt, scale, 1);
}

/* ---- the check table ------------------------------------------------------------------ */

struct check {
        const char *name;
        const char *kind;               /* "existing" or "new" */
        const char *covers;
        int (*fn)(int nt, double scale);
};

/* In run order; stop-all is last (the stop is permanent for its process). */
static const struct check checks[] = {
        {"no-signal-handlers", "existing", "the pool installs and changes no signal handler", ck_no_signal_handlers},
        {"wait-rounds", "existing", "rounds of jobs on one pool: after each wait every job ran once (reuse after wait)", ck_wait_rounds},
        {"wait-idle", "existing", "wait on a new or idle pool returns TLD_OK at once", ck_wait_idle},
        {"wait-running", "existing", "wait with the queue empty and a job running returns after the job", ck_wait_running},
        {"ping", "existing", "rounds of one job, then wait: every add wakes a sleeping worker (a lost wake-up hangs)", ck_ping},
        {"fifo", "existing", "one worker runs queued jobs in the order they were added", ck_fifo},
        {"parallel", "existing", "k workers run k jobs at once; a pool asked for 1, 0 or -3 workers has 2", ck_parallel},
        {"free-drains", "existing", "free runs every queued job first", ck_free_drains},
        {"time-limit", "existing", "the time limit stops the pool, drops queued jobs, refuses new ones; wait reports it after the running jobs; max_time 0 is no limit", ck_time_limit},
        {"jobs-add-jobs", "existing", "jobs that add jobs (a tree of tld_thread_pool_add); wait covers them", ck_jobs_add_jobs},
        {"external-adders", "existing", "several threads that are not workers add jobs at once", ck_external_adders},
        {"tiny-jobs", "existing", "many tiny jobs: exact counts and checksum", ck_tiny_jobs},
        {"thread-ids", "existing", "thread_id in [0, n_threads), one per OS thread", ck_thread_ids},
        {"other-pool", "existing", "a job of one pool waits for and frees another pool: no error, its workers gone", ck_other_pool},
        {"stack-8mb", "new", "C2: a job uses 6 MiB of stack (workers have 8 MiB; on glibc also a larger default)", ck_stack_8mb},
        {"wait-in-job", "new", "C3: tld_thread_pool_wait inside a job fails at once with an ERROR line", ck_wait_in_job},
        {"free-in-job", "new", "C4: tld_thread_pool_free inside a job: an ERROR line, the pool stays", ck_free_in_job},
        {"free-live-groups", "new", "C5: tld_thread_pool_free with a live group: an ERROR line, the pool and its workers are gone", ck_free_live_groups},
        {"group-alloc", "new", "G1: groups made on the main thread, another thread and in a job; NULL arguments fail", ck_group_alloc},
        {"group-add-from-jobs", "new", "G2: the group's jobs add to it; pool wait covers group jobs; adds from several threads", ck_group_add_from_jobs},
        {"group-fifo", "new", "G2: group jobs and plain jobs run in the order they were added (one FIFO queue)", ck_group_fifo},
        {"group-per-wait", "new", "G3: one group's wait returns while another group's jobs are blocked", ck_group_per_wait},
        {"tree-balanced", "new", "G4: balanced recursive fork-join, 2 and THREADS workers; node count, checksum, nesting depth", ck_tree_balanced},
        {"tree-chain", "new", "G4: a chain 1000 deep (degenerate tree), 2 and THREADS workers", ck_tree_chain},
        {"tree-wide", "new", "G4: a wide tree; other groups' jobs nest at most 8 deep and the stack spread stays small", ck_tree_wide},
        {"tree-free", "new", "G8, G4: a fork-join tree that frees its groups without waiting first", ck_tree_free},
        {"never-stalls", "new", "G4: a waiting worker runs a queued job of another group that the pool needs", ck_never_stalls},
        {"nest-cap", "new", "G4: 8 deep a waiter runs only its group's jobs; a wake-up it cannot use is passed on", ck_nest_cap},
        {"wait-sleeps", "new", "G5, F3: a wait on another thread sleeps (CPU time and context switches) and runs no jobs", ck_wait_sleeps},
        {"stop-group", "new", "G6: a time limit with group jobs running and queued: wait fails silently after the running ones", ck_stop_group},
        {"group-reuse", "new", "G7: a group takes jobs after its wait and is waited for again", ck_group_reuse},
        {"group-free-waits", "new", "G8: free waits for the jobs; NULL ignored; free from the group's own job errors", ck_group_free_waits},
        {"group-self-wait", "new", "G8: wait or free inside a job of the group, also nested in a wait of one: an ERROR line, no hang", ck_group_self_wait},
        {"for-cover", "new", "F1, F2, F4: chunks cover the range once: empty, one index, short, beyond INT32_MAX, negative, INT64 extremes", ck_for_cover},
        {"for-nested", "new", "F3: tld_thread_pool_for in jobs, in group jobs, in another for, from two threads", ck_for_nested},
        {"for-stop", "new", "F3: a stop drops chunks: TLD_FAIL without a message", ck_for_stop},
        {"stop-all-groups", "new", "G6, F3: after tld_thread_pool_stop_all groups and for drop and refuse jobs silently", ck_stop_all_groups},
        {"stop-all", "existing", "tld_thread_pool_stop_all: jobs refused, wait reports it (permanent: runs last)", ck_stop_all},
};

#define N_CHECKS ((int) (sizeof checks / sizeof checks[0]))

/* Run check c in this process: TLD_OK when it passed. */
static int run_one(const struct check *c, int nt, double scale)
{
        int rc;
        atomic_store(&job_errors, 0);
        hang_arm("check", c->name, hang_limit(scale));
        rc = c->fn(nt, scale);
        alarm(0);
        test_err_dump_();               /* a check that failed inside a capture */
        if(rc == TLD_OK && atomic_load(&job_errors)){
                tld_error("a job reported an error");
                rc = TLD_FAIL;
        }
        return rc;
}

/* Every selected check in list order. With more than one, each runs in a child process
   of its own (a crash, a hang or a sanitizer report there fails only that check). */
static int run_checks(int nt, double scale, char **names, int n_names)
{
        int failed = 0;
        int ran = 0;
        int n_sel = 0;
        char failed_names[2048] = "";
        for(int i = 0; i < n_names; i++){
                int found = 0;
                for(int c = 0; c < N_CHECKS; c++){
                        found |= strcmp(names[i], checks[c].name) == 0;
                }
                if(!found){
                        fprintf(stderr, "unit-tpool: no check named %s (unit-tpool list)\n", names[i]);
                        return 2;
                }
        }
        for(int c = 0; c < N_CHECKS; c++){
                int selected = n_names == 0;
                for(int i = 0; i < n_names; i++){
                        selected |= strcmp(names[i], checks[c].name) == 0;
                }
                n_sel += selected;
        }
        hang_install();
        for(int c = 0; c < N_CHECKS; c++){
                const struct check *ck = &checks[c];
                int selected = n_names == 0;
                double t0;
                int rc;
                for(int i = 0; i < n_names; i++){
                        selected |= strcmp(names[i], ck->name) == 0;
                }
                if(!selected){
                        continue;
                }
                ran++;
                tld_section("%s (%s): %s", ck->name, ck->kind, ck->covers);
                t0 = now_s();
                if(n_sel == 1){
                        rc = run_one(ck, nt, scale);
                }else{
                        pid_t pid;
                        int status = 0;
                        fflush(NULL);
                        pid = fork();
                        if(pid == 0){
                                rc = run_one(ck, nt, scale);
                                fflush(NULL);
                                exit(rc == TLD_OK ? 0 : 1);     /* exit: sanitizers report leaks */
                        }
                        rc = TLD_FAIL;
                        if(pid < 0){
                                tld_error("fork failed");
                        }else if(waitpid(pid, &status, 0) != pid){
                                tld_error("waitpid failed");
                        }else if(WIFSIGNALED(status)){
                                tld_error("check %s died of signal %d", ck->name, WTERMSIG(status));
                        }else if(WIFEXITED(status) && WEXITSTATUS(status) == 0){
                                rc = TLD_OK;
                        }else if(WIFEXITED(status) && WEXITSTATUS(status) != 1){
                                tld_error("check %s exited with %d (a sanitizer report?)", ck->name, WEXITSTATUS(status));
                        }
                }
                if(rc == TLD_OK){
                        tld_success("%s  %.2f s", ck->name, now_s() - t0);
                }else{
                        tld_error("check %s (%s) failed", ck->name, ck->kind);
                        failed++;
                        if(strlen(failed_names) + strlen(ck->name) + 2 < sizeof failed_names){
                                strcat(failed_names, " ");
                                strcat(failed_names, ck->name);
                        }
                }
        }
        if(failed){
                fprintf(stderr, "unit-tpool: %d of %d checks failed:%s\n", failed, ran, failed_names);
                return 1;
        }
        return 0;
}

/* ==== benchmark ========================================================================== */

/* Per-thread_id counts, a cache line each. */
struct slot {
        atomic_llong jobs;
        atomic_ullong sum;
        char pad[64 - sizeof(atomic_llong) - sizeof(atomic_ullong)];
};

struct bench {
        int threads;                    /* 1: the serial computation, no pool */
        double scale;
        tld_thread_pool *p;
        struct slot *slots;             /* threads entries */
        atomic_int bad;                 /* a call failed or a thread_id was out of range */
        int64_t n;                      /* the size, per workload */
        int64_t work;                   /* spin iterations per unit of work */
        int64_t jobs_want;              /* jobs one run makes */
};

static void slot_add(struct bench *b, int thread_id, uint64_t v)
{
        if(thread_id < 0 || thread_id >= b->threads){
                atomic_store(&b->bad, 1);
                return;
        }
        atomic_fetch_add_explicit(&b->slots[thread_id].jobs, 1, memory_order_relaxed);
        atomic_fetch_add_explicit(&b->slots[thread_id].sum, v, memory_order_relaxed);
}

/* Add n jobs fn(start = i) and wait, or call them in turn when serial. */
static int flat_run(struct bench *b, tld_thread_job *fn)
{
        if(b->p == NULL){
                for(int64_t i = 0; i < b->n; i++){
                        fn(NULL, b, i, i + 1, 0);
                }
                return TLD_OK;
        }
        for(int64_t i = 0; i < b->n; i++){
                if(tld_thread_pool_add(b->p, fn, b, i, i + 1) != TLD_OK){
                        (void) tld_thread_pool_wait(b->p);
                        return TLD_FAIL;
                }
        }
        return tld_thread_pool_wait(b->p);
}

/* flat-empty: jobs that do nothing: the cost of queueing and waking. */
static void empty_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        (void) p;
        (void) end;
        slot_add(data, thread_id, (uint64_t) start);
}

static void flat_empty_size(struct bench *b)
{
        b->n = scaled(200000, b->scale);
        b->jobs_want = b->n;
}

static int flat_empty_run(struct bench *b)
{
        return flat_run(b, empty_job);
}

/* ping: one job at a time, each waited for: every add finds the workers idle (C1). */
static void ping_size(struct bench *b)
{
        b->n = scaled(20000, b->scale);
        b->jobs_want = b->n;
}

static int ping_run(struct bench *b)
{
        for(int64_t i = 0; i < b->n; i++){
                if(b->p == NULL){
                        empty_job(NULL, b, i, i + 1, 0);
                        continue;
                }
                if(tld_thread_pool_add(b->p, empty_job, b, i, i + 1) != TLD_OK){
                        return TLD_FAIL;
                }
                if(tld_thread_pool_wait(b->p) != TLD_OK){
                        return TLD_FAIL;
                }
        }
        return TLD_OK;
}

/* flat-uneven: job i spins 1 + 2 * work * i / n rounds (work on average). */
static void uneven_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct bench *b = data;
        (void) p;
        (void) end;
        slot_add(b, thread_id, spin((uint64_t) start, 1 + 2 * b->work * start / b->n));
}

static void flat_uneven_size(struct bench *b)
{
        b->n = scaled(1000, b->scale);
        b->work = 150000;
        b->jobs_want = b->n;
}

static int flat_uneven_run(struct bench *b)
{
        return flat_run(b, uneven_job);
}

/* sleep: jobs that sleep 2 ms, like I/O. */
#define SLEEP_MS 2.0

static void sleepy_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        (void) p;
        (void) end;
        sleep_ms(SLEEP_MS);
        slot_add(data, thread_id, mix((uint64_t) start));
}

static void sleep_size(struct bench *b)
{
        b->n = scaled(200, b->scale);
        b->jobs_want = b->n;
}

static int sleep_run(struct bench *b)
{
        return flat_run(b, sleepy_job);
}

/* for-uneven: row i pairs with every j > i (a triangle, as in pairwise distances). The
   rows grow with the square root of SCALE, so the work grows linearly. */
static uint64_t pair_row(int64_t i, int64_t n)
{
        uint64_t acc = 0;
        for(int64_t j = i + 1; j < n; j++){
                uint64_t x = ((uint64_t) i * 0x9e3779b97f4a7c15ULL) ^ ((uint64_t) j * 0xc2b2ae3d27d4eb4fULL);
                acc += x ^ (x >> 29);
        }
        return acc;
}

static void pairs_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct bench *b = data;
        uint64_t acc = 0;
        (void) p;
        for(int64_t i = start; i < end; i++){
                acc += pair_row(i, b->n);
        }
        slot_add(b, thread_id, acc);
}

static void for_uneven_size(struct bench *b)
{
        b->n = (int64_t) (50000.0 * root(b->scale));
        if(b->n < 2){
                b->n = 2;
        }
        b->jobs_want = b->p == NULL ? 1 : (b->n < 4 * b->threads ? b->n : 4 * b->threads);
}

static int for_uneven_run(struct bench *b)
{
        if(b->p == NULL){
                pairs_job(NULL, b, 0, b->n, 0);
                return TLD_OK;
        }
        return tld_thread_pool_for(b->p, 0, b->n, pairs_job, b);
}

/* tree, tree-deep: fork-join over groups; serially the same recursion without them. */
struct bnode {
        struct bench *b;
        int64_t lo;
        int64_t hi;
};

/* Run the two children: as jobs of a new group, or directly when serial. */
static void bench_fork(tld_thread_pool *p, struct bench *b, tld_thread_job *f0, struct bnode *k0,
                       tld_thread_job *f1, struct bnode *k1, int thread_id)
{
        tld_thread_group *g = NULL;
        if(p == NULL){
                f0(NULL, k0, 0, 0, thread_id);
                f1(NULL, k1, 0, 0, thread_id);
                return;
        }
        if(tld_thread_group_alloc(&g, p) != TLD_OK){
                atomic_store(&b->bad, 1);
                return;
        }
        if(tld_thread_group_add(g, f0, k0, 0, 0) != TLD_OK){
                atomic_store(&b->bad, 1);
        }else if(tld_thread_group_add(g, f1, k1, 0, 0) != TLD_OK){
                atomic_store(&b->bad, 1);
        }
        if(tld_thread_group_wait(g) != TLD_OK){
                atomic_store(&b->bad, 1);
        }
        tld_thread_group_free(g);
}

static void bleaf_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct bnode *n = data;
        (void) p;
        (void) start;
        (void) end;
        slot_add(n->b, thread_id, spin((uint64_t) n->lo, n->b->work));
}

static void btree_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct bnode *n = data;
        struct bnode k0, k1;
        int64_t mid = n->lo + (n->hi - n->lo) / 2;
        if(n->hi - n->lo <= 1){
                bleaf_job(p, data, start, end, thread_id);
                return;
        }
        slot_add(n->b, thread_id, 0);
        k0 = (struct bnode){n->b, n->lo, mid};
        k1 = (struct bnode){n->b, mid, n->hi};
        bench_fork(p, n->b, btree_job, &k0, btree_job, &k1, thread_id);
}

/* A chain from lo to hi: node d has a leaf d and the node d + 1; the last is a leaf. */
static void bchain_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct bnode *n = data;
        struct bnode k0, k1;
        if(n->lo == n->hi){
                bleaf_job(p, data, start, end, thread_id);
                return;
        }
        slot_add(n->b, thread_id, 0);
        k0 = (struct bnode){n->b, n->lo, n->lo + 1};
        k1 = (struct bnode){n->b, n->lo + 1, n->hi};
        bench_fork(p, n->b, bleaf_job, &k0, bchain_job, &k1, thread_id);
}

/* Run root(s) on [lo, hi) each, as jobs of one group of the calling thread. */
static int bench_roots(struct bench *b, tld_thread_job *root, struct bnode *nodes, int64_t n_roots)
{
        tld_thread_group *g = NULL;
        int rc = TLD_OK;
        if(b->p == NULL){
                for(int64_t i = 0; i < n_roots; i++){
                        root(NULL, &nodes[i], 0, 0, 0);
                }
                return TLD_OK;
        }
        if(tld_thread_group_alloc(&g, b->p) != TLD_OK){
                return TLD_FAIL;
        }
        for(int64_t i = 0; i < n_roots && rc == TLD_OK; i++){
                rc = tld_thread_group_add(g, root, &nodes[i], 0, 0);
        }
        if(tld_thread_group_wait(g) != TLD_OK){
                rc = TLD_FAIL;
        }
        tld_thread_group_free(g);
        return rc;
}

static void tree_size(struct bench *b)
{
        b->n = scaled(4096, b->scale);  /* leaves */
        b->work = 50000;
        b->jobs_want = 2 * b->n - 1;
}

static int tree_run(struct bench *b)
{
        struct bnode top = {b, 0, b->n};
        return bench_roots(b, btree_job, &top, 1);
}

#define DEEP_DEPTH 200

static void tree_deep_size(struct bench *b)
{
        b->n = scaled(16, b->scale);    /* chains */
        b->work = 50000;
        b->jobs_want = b->n * (2 * DEEP_DEPTH + 1);
}

static int tree_deep_run(struct bench *b)
{
        struct bnode *chains = malloc(sizeof *chains * (size_t) b->n);
        int rc;
        if(chains == NULL){
                return TLD_FAIL;
        }
        for(int64_t c = 0; c < b->n; c++){
                chains[c] = (struct bnode){b, c * (DEEP_DEPTH + 1), c * (DEEP_DEPTH + 1) + DEEP_DEPTH};
        }
        rc = bench_roots(b, bchain_job, chains, b->n);
        free(chains);
        return rc;
}

/* groups-external: 4 threads that are not workers share the jobs; each runs rounds of
   its own group (alloc, 2 x THREADS jobs, wait, free), so every round can keep all
   workers busy. */
#define EXT_THREADS 4

static void ext_job(tld_thread_pool *p, void *data, int64_t start, int64_t end, int thread_id)
{
        struct bench *b = data;
        (void) p;
        (void) end;
        slot_add(b, thread_id, spin((uint64_t) start, b->work));
}

struct ext {
        struct bench *b;
        int64_t from;                   /* this thread's jobs */
        int64_t to;
        int rc;
};

static void *ext_main(void *arg)
{
        struct ext *e = arg;
        struct bench *b = e->b;
        const int64_t per_group = 2 * (int64_t) b->threads;
        int64_t idx = e->from;
        e->rc = TLD_OK;
        while(idx < e->to && e->rc == TLD_OK){
                tld_thread_group *g = NULL;
                int64_t last = idx + per_group < e->to ? idx + per_group : e->to;
                if(tld_thread_group_alloc(&g, b->p) != TLD_OK){
                        e->rc = TLD_FAIL;
                        break;
                }
                for(; idx < last && e->rc == TLD_OK; idx++){
                        e->rc = tld_thread_group_add(g, ext_job, b, idx, idx + 1);
                }
                if(tld_thread_group_wait(g) != TLD_OK){
                        e->rc = TLD_FAIL;
                }
                tld_thread_group_free(g);
        }
        return NULL;
}

static void groups_external_size(struct bench *b)
{
        b->n = scaled(6400, b->scale);  /* jobs in all */
        b->work = 30000;
        b->jobs_want = b->n;
}

static int groups_external_run(struct bench *b)
{
        pthread_t th[EXT_THREADS];
        struct ext e[EXT_THREADS];
        int started = 0;
        int rc = TLD_OK;
        if(b->p == NULL){
                for(int64_t i = 0; i < b->n; i++){
                        ext_job(NULL, b, i, i + 1, 0);
                }
                return TLD_OK;
        }
        for(int t = 0; t < EXT_THREADS; t++){
                e[t] = (struct ext){b, b->n * t / EXT_THREADS, b->n * (t + 1) / EXT_THREADS, TLD_FAIL};
                if(pthread_create(&th[t], NULL, ext_main, &e[t]) != 0){
                        rc = TLD_FAIL;
                        break;
                }
                started++;
        }
        for(int t = 0; t < started; t++){
                pthread_join(th[t], NULL);
                if(e[t].rc != TLD_OK){
                        rc = TLD_FAIL;
                }
        }
        return rc;
}

struct workload {
        const char *name;
        const char *api;
        const char *what;
        void (*size)(struct bench *b);
        int (*run)(struct bench *b);
};

static const struct workload workloads[] = {
        {"flat-empty", "old", "200000 x SCALE jobs that do nothing: queue and wake-up cost", flat_empty_size, flat_empty_run},
        {"ping", "old", "20000 x SCALE rounds of add one job, wait: wakes on an idle pool (C1); CPU shows the cost", ping_size, ping_run},
        {"flat-uneven", "old", "1000 x SCALE CPU jobs whose cost grows with the index", flat_uneven_size, flat_uneven_run},
        {"sleep", "old", "200 x SCALE jobs sleeping 2 ms (like I/O): ideal wall = jobs x 0.002 / threads; CPU = waiting cost", sleep_size, sleep_run},
        {"for-uneven", "new", "tld_thread_pool_for over a triangular pairwise loop, 50000 x sqrt(SCALE) rows", for_uneven_size, for_uneven_run},
        {"tree", "new", "balanced recursive fork-join with groups, 4096 x SCALE leaves of CPU work", tree_size, tree_run},
        {"tree-deep", "new", "16 x SCALE chains 200 deep (degenerate trees) with a leaf at each level", tree_deep_size, tree_deep_run},
        {"groups-external", "new", "4 threads that are not workers share 6400 x SCALE CPU jobs, each in rounds of its own group of 2 x THREADS jobs", groups_external_size, groups_external_run},
};

#define N_WORKLOADS ((int) (sizeof workloads / sizeof workloads[0]))
#define BENCH_REPS 3

static int cmp_double(const void *a, const void *b)
{
        double x = *(const double *) a;
        double y = *(const double *) b;
        return (x > y) - (x < y);
}

static int cmp_int(const void *a, const void *b)
{
        int x = *(const int *) a;
        int y = *(const int *) b;
        return (x > y) - (x < y);
}

/* One run of w on b: TLD_OK when it worked and its checksum is want_sum. */
static int bench_once(const struct workload *w, struct bench *b, uint64_t *sum, int64_t *jobs)
{
        int rc;
        for(int t = 0; t < b->threads; t++){
                atomic_store(&b->slots[t].jobs, 0);
                atomic_store(&b->slots[t].sum, 0);
        }
        atomic_store(&b->bad, 0);
        rc = w->run(b);
        *sum = 0;
        *jobs = 0;
        for(int t = 0; t < b->threads; t++){
                *sum += atomic_load(&b->slots[t].sum);
                *jobs += atomic_load(&b->slots[t].jobs);
        }
        return rc == TLD_OK && !atomic_load(&b->bad) ? TLD_OK : TLD_FAIL;
}

/* THREADS: a comma list, "max" or "sweep"; sorted, without repeats. */
static int parse_threads(const char *arg, int **out, int *n_out)
{
        long cpus = sysconf(_SC_NPROCESSORS_ONLN);
        int *l = NULL;
        int n = 0;
        if(cpus < 1){
                cpus = 1;
        }
        l = malloc(sizeof *l * 64);
        TEST_ASSERT(l != NULL, "out of memory");
        if(strcmp(arg, "max") == 0){
                l[n++] = (int) cpus;
        }else if(strcmp(arg, "sweep") == 0){
                for(long t = 1; t < cpus && n < 62; t *= 2){
                        l[n++] = (int) t;
                }
                l[n++] = (int) cpus;
        }else{
                const char *s = arg;
                while(*s){
                        char *e = NULL;
                        long v = strtol(s, &e, 10);
                        TEST_ASSERT(e != s && v >= 1 && v <= 65536 && (*e == ',' || *e == 0) && n < 64,
                                    "THREADS is a comma list of numbers from 1 to 65536, \"max\" or \"sweep\", not %s", arg);
                        l[n++] = (int) v;
                        s = *e ? e + 1 : e;
                }
        }
        qsort(l, (size_t) n, sizeof *l, cmp_int);
        {
                int m = 0;
                for(int i = 0; i < n; i++){
                        if(m == 0 || l[m - 1] != l[i]){
                                l[m++] = l[i];
                        }
                }
                n = m;
        }
        TEST_ASSERT(n > 0, "THREADS names no thread count");
        *out = l;
        *n_out = n;
        return TLD_OK;
ERROR:
        free(l);
        return TLD_FAIL;
}

static int run_bench(const char *threads_arg, double scale, char **names, int n_names)
{
        int *tl = NULL;
        int n_tl = 0;
        int any_fail = 0;
        long cpus = sysconf(_SC_NPROCESSORS_ONLN);
        for(int i = 0; i < n_names; i++){
                int found = 0;
                for(int w = 0; w < N_WORKLOADS; w++){
                        found |= strcmp(names[i], workloads[w].name) == 0;
                }
                if(!found){
                        fprintf(stderr, "unit-tpool: no workload named %s (unit-tpool list)\n", names[i]);
                        return 2;
                }
        }
        if(parse_threads(threads_arg, &tl, &n_tl) != TLD_OK){
                return 2;
        }
        hang_install();
        {
                struct utsname u;
                char date[64] = "?";
                time_t t = time(NULL);
                struct tm tm;
                if(gmtime_r(&t, &tm)){
                        strftime(date, sizeof date, "%Y-%m-%dT%H:%M:%SZ", &tm);
                }
                printf("# unit-tpool bench: the thread pool (tpool) of tld.h %s\n", TLD_VERSION);
                printf("# date: %s\n", date);
                if(uname(&u) == 0){
                        printf("# host: %s, %s %s %s\n", u.nodename, u.sysname, u.release, u.machine);
                }
        }
        printf("# online CPUs: %ld\n", cpus);
        printf("# compiler: %s\n", __VERSION__);
#ifdef __OPTIMIZE__
        printf("# optimised: yes\n");
#else
        printf("# optimised: no\n");
#endif
        printf("# scale %g, %d reps per point; threads=1 is the serial computation in the calling thread\n",
               scale, BENCH_REPS);
        printf("# sleep: each job sleeps %.0f ms, so the ideal wall time is jobs * %.3f / threads\n",
               SLEEP_MS, SLEEP_MS / 1000.0);
        printf("# a point that does not finish within %.0f s is a hang: the program names it and exits 1\n",
               hang_limit(scale));
        printf("workload\tthreads\tscale\treps\twall_median_s\twall_min_s\tcpu_s\tjobs\tjobs_per_s\tspeedup\timbalance\tcsw_per_job\tcheck\n");
        fflush(stdout);
        for(int w = 0; w < N_WORKLOADS; w++){
                const struct workload *wl = &workloads[w];
                struct bench b;
                struct slot one;
                uint64_t want_sum = 0;
                int64_t jobs = 0;
                double serial_median = 0;
                int selected = n_names == 0;
                for(int i = 0; i < n_names; i++){
                        selected |= strcmp(names[i], wl->name) == 0;
                }
                if(!selected){
                        continue;
                }
                /* the serial computation: the reference checksum */
                memset(&b, 0, sizeof b);
                memset(&one, 0, sizeof one);
                b.threads = 1;
                b.scale = scale;
                b.slots = &one;
                wl->size(&b);
                hang_arm("workload", wl->name, hang_limit(scale));
                if(bench_once(wl, &b, &want_sum, &jobs) != TLD_OK || jobs != b.jobs_want){
                        tld_error("workload %s: the serial computation failed", wl->name);
                        any_fail = 1;
                        continue;
                }
                for(int i = 0; i < n_tl; i++){
                        const int t = tl[i];
                        double wall[BENCH_REPS];
                        double cpu = 0;
                        long csw = 0;
                        int64_t *per_thread = calloc((size_t) t, sizeof *per_thread); /* jobs over the reps */
                        int64_t most = 0;
                        int64_t total = 0;
                        int ok = 1;
                        memset(&b, 0, sizeof b);
                        b.threads = t;
                        b.scale = scale;
                        b.slots = calloc((size_t) t, sizeof *b.slots);
                        if(b.slots == NULL || per_thread == NULL){
                                tld_error("out of memory");
                                return 1;
                        }
                        if(t > 1 && tld_thread_pool_alloc(&b.p, 0, t) != TLD_OK){
                                ok = 0;
                        }
                        wl->size(&b);
                        hang_arm("workload", wl->name, hang_limit(scale));
                        for(int r = 0; r < BENCH_REPS && ok; r++){
                                uint64_t sum = 0;
                                double t0 = now_s();
                                double c0 = cpu_s();
                                long s0 = csw_now();
                                int rc = bench_once(wl, &b, &sum, &jobs);
                                wall[r] = now_s() - t0;
                                cpu += cpu_s() - c0;
                                csw += csw_now() - s0;
                                if(rc != TLD_OK){
                                        tld_error("workload %s, %d threads: a call failed or a thread_id was out of range", wl->name, t);
                                        ok = 0;
                                }else if(sum != want_sum){
                                        tld_error("workload %s, %d threads: the checksum differs from the serial computation", wl->name, t);
                                        ok = 0;
                                }else if(jobs != b.jobs_want){
                                        tld_error("workload %s, %d threads: %lld jobs ran, not %lld", wl->name, t,
                                                  (long long) jobs, (long long) b.jobs_want);
                                        ok = 0;
                                }
                                for(int s = 0; s < t; s++){
                                        int64_t j = atomic_load(&b.slots[s].jobs);
                                        per_thread[s] += j;
                                        total += j;
                                }
                        }
                        alarm(0);
                        for(int s = 0; s < t; s++){
                                most = per_thread[s] > most ? per_thread[s] : most;
                        }
                        free(per_thread);
                        tld_thread_pool_free(b.p);
                        free(b.slots);
                        if(!ok){
                                printf("%s\t%d\t%g\t%d\t-\t-\t-\t%lld\t-\t-\t-\t-\tFAIL\n", wl->name, t, scale, BENCH_REPS,
                                       (long long) b.jobs_want);
                                any_fail = 1;
                        }else{
                                double med, min;
                                char speedup[32] = "-";
                                qsort(wall, BENCH_REPS, sizeof wall[0], cmp_double);
                                med = wall[BENCH_REPS / 2];
                                min = wall[0];
                                if(t == 1){
                                        serial_median = med;
                                }
                                if(serial_median > 0){
                                        snprintf(speedup, sizeof speedup, "%.2f", serial_median / med);
                                }
                                printf("%s\t%d\t%g\t%d\t%.6f\t%.6f\t%.6f\t%lld\t%.0f\t%s\t%.2f\t%.3f\tok\n", wl->name, t,
                                       scale, BENCH_REPS, med, min, cpu / BENCH_REPS, (long long) jobs, (double) jobs / med,
                                       speedup, total ? (double) most * t / (double) total : 0.0,
                                       total ? (double) csw / (double) total : 0.0);
                        }
                        fflush(stdout);
                }
        }
        free(tl);
        return any_fail ? 1 : 0;
}

/* ---- main ----------------------------------------------------------------------------------- */

static void list_all(void)
{
        for(int c = 0; c < N_CHECKS; c++){
                printf("check     %-20s %-9s %s\n", checks[c].name, checks[c].kind, checks[c].covers);
        }
        for(int w = 0; w < N_WORKLOADS; w++){
                printf("workload  %-20s %-9s %s\n", workloads[w].name, workloads[w].api, workloads[w].what);
        }
}

static int parse_scale(const char *s, double *scale)
{
        char *e = NULL;
        double v = strtod(s, &e);
        if(e == s || *e || !(v > 0) || v > 1e6){
                fprintf(stderr, "unit-tpool: SCALE must be a number above 0, not %s\n", s);
                return TLD_FAIL;
        }
        *scale = v;
        return TLD_OK;
}

int main(int argc, char *argv[])
{
        double scale = 1;
        test_init(&argc, argv, USAGE_ARGS, USAGE_HELP);
        if(argc == 1){
                return run_checks(4, 1.0, NULL, 0);
        }
        if(strcmp(argv[1], "list") == 0 && argc == 2){
                list_all();
                return 0;
        }
        if(strcmp(argv[1], "check") == 0 && argc >= 4){
                char *e = NULL;
                long nt = strtol(argv[2], &e, 10);
                if(e == argv[2] || *e || nt < 1 || nt > 65536){
                        fprintf(stderr, "unit-tpool: THREADS must be a number from 1 to 65536, not %s\n", argv[2]);
                        return 2;
                }
                if(parse_scale(argv[3], &scale) != TLD_OK){
                        return 2;
                }
                return run_checks((int) nt, scale, argv + 4, argc - 4);
        }
        if(strcmp(argv[1], "bench") == 0 && argc >= 4){
                if(parse_scale(argv[3], &scale) != TLD_OK){
                        return 2;
                }
                return run_bench(argv[2], scale, argv + 4, argc - 4);
        }
        fprintf(stderr, "unit-tpool: takes no arguments, check THREADS SCALE [NAME...], list, or\n"
                "bench THREADS SCALE [WORKLOAD...] (unit-tpool -h)\n");
        return 2;
}
