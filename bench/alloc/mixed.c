/* A server-like mix, appended to the C gortc emits (like harness.c), so it calls the allocator a Gort program does. Run by mixed.py.
 *
 * Items are objects of 40 struct types, Strings and byte arrays, sizes skewed small with a long tail. Each thread serves "requests" that allocate
 * 100 items and drop them all, and replaces random entries of one long-lived cache shared by all threads. In each of 6 phases a different set of
 * types is popular and Strings and arrays change length. Then 90% of the cache is evicted, the process idles, and the cache is filled again. */
#include <pthread.h>
#include <unistd.h>

#define NT 40
#define SLOTS 400000
#define PHASES 6
#define REPL 800000          /* cache replacements per phase, over all threads */
#define TIMED 1000000

static const uint32_t sizes[NT] = { 16, 24, 32, 40, 48, 56, 64, 72, 80, 88, 96, 104, 112, 120, 128, 136, 144, 160, 176, 192,
                                    208, 224, 240, 256, 272, 288, 304, 320, 336, 352, 368, 384, 400, 416, 432, 448, 464, 480, 496, 512 };
static const double str_scale[PHASES] = { 1, 4, 0.5, 2, 0.25, 3 };
static gort_shared T_sh[NT];
static __thread gort_arena T_ar[NT];

typedef struct { uint32_t req; uint8_t kind, type; void *h; } item;
typedef struct { uint64_t x; long long live; int id; } ctx;
static item cache[SLOTS], timed[TIMED];
static uint32_t order[TIMED];
static uint8_t text[1 << 17];
static pthread_mutex_t stripe[1024];
static pthread_barrier_t bar;
static int nthreads, cycles, steady;
static ctx th[64];

static uint64_t rnd(ctx *c) { c->x ^= c->x << 13; c->x ^= c->x >> 7; c->x ^= c->x << 17; return c->x; }
/* between lo and hi, each doubling equally likely */
static size_t spread(ctx *c, size_t lo, size_t hi) {
    int d = 0; while ((lo << (d + 1)) <= hi) d++;
    size_t b = lo << (rnd(c) % (d + 1));
    return b + rnd(c) % b;
}
static size_t per_chunk(uint32_t size) { return (GORT_CHUNK - GORT_CHDR) / (sizeof(gort_ctl) + size); }

static item make(ctx *c, int phase, int touch) {
    item it = { 0 };
    unsigned k = rnd(c) % 100;
    if (k < 50) {
        int t = rnd(c) % 100 < 80 ? (int)((phase * 7 + rnd(c) % 10) % NT) : (int)(rnd(c) % NT);
        size_t n = per_chunk(sizes[t]);
        it.kind = 0; it.type = (uint8_t)t; it.h = gort_anew(&T_ar[t], n, sizes[t]);
        void *body = gort_abody(it.h, GORT_CHDR + n * sizeof(gort_ctl), sizes[t]);
        GORT_UNPOISON(body, sizes[t]);
        if (touch) memset(body, 1, sizes[t]);
        it.req = (uint32_t)(sizeof(gort_ctl) + sizes[t]);
    } else if (k < 90) {
        size_t len = rnd(c) % 100 ? spread(c, 4, 511) : spread(c, 512, 4095);
        len = (size_t)(len * str_scale[phase]) + 1;
        it.kind = 1; it.h = gort_str_make(text, len);
        it.req = (uint32_t)(sizeof(gort_str) + len + 1);
    } else {
        size_t len = rnd(c) % 100 < 97 ? spread(c, 16, 1023) : spread(c, 1024, 65535);
        len = (size_t)(len * str_scale[phase]) + 1;
        if (len > sizeof text) len = sizeof text;
        gort_arr *a = gort_arr_new(1, len);
        if (touch) memset(a->data, 1, len);
        it.kind = 2; it.h = a;
        it.req = (uint32_t)(GORT_ASLOT + len);
    }
    return it;
}
static void drop(item it) {
    if (!it.h) return;
    if (it.kind == 1) gort_str_release((gort_str *)it.h);
    else if (it.kind == 2) gort_arr_release((gort_arr *)it.h);
    else {
        size_t n = per_chunk(sizes[it.type]);
        gort_afree(&T_ar[it.type], it.h, gort_abody(it.h, GORT_CHDR + n * sizeof(gort_ctl), sizes[it.type]), sizes[it.type]);
    }
}
static void put(ctx *c, size_t k, item it) {
    pthread_mutex_lock(&stripe[k % 1024]);
    item old = cache[k]; cache[k] = it;
    pthread_mutex_unlock(&stripe[k % 1024]);
    c->live += (long long)it.req - (long long)old.req;
    drop(old);
}
static void request(ctx *c, int phase) {
    item r[100];
    for (int i = 0; i < 100; i++) r[i] = make(c, phase, 1);
    for (int i = 100; i-- > 0;) drop(r[i]);
}

static long now_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000 + t.tv_nsec / 1000; }
static long rss_kb(void) {
    char line[256]; long kb = 0; FILE *f = fopen("/proc/self/status", "r");
    while (f && fgets(line, sizeof line, f)) if (sscanf(line, "VmRSS: %ld", &kb) == 1) break;
    if (f) fclose(f);
    return kb;
}
static long base_kb;
/* every thread calls it; thread 0 prints: stage, live KB asked for, resident KB above the start */
static void checkpoint(ctx *c, const char *name) {
    pthread_barrier_wait(&bar);
    if (c->id == 0) {
        long long live = 0; for (int i = 0; i < nthreads; i++) live += th[i].live;
        printf("%s %lld %ld\n", name, live / 1024, rss_kb() - base_kb);
    }
    pthread_barrier_wait(&bar);
}

static void *worker(void *p) {
    ctx *c = p;
    for (int t = 0; t < NT; t++) { T_ar[t].shared = &T_sh[t]; T_ar[t].batch = (int)per_chunk(sizes[t]); }
    pthread_barrier_wait(&bar);
    for (size_t k = c->id; k < SLOTS; k += nthreads) put(c, k, make(c, 0, 1));
    checkpoint(c, "filled");
    long t0 = now_us();
    for (int cy = 0; cy < (cycles ? cycles : 1); cy++) {
        for (int p = 0; p < PHASES; p++) {
            int ph = steady ? 1 : p;
            for (long i = 0; i < REPL / nthreads; i++) {
                put(c, rnd(c) % SLOTS, make(c, ph, 1));
                if (i % 80 == 0) request(c, ph);
            }
            char name[16]; snprintf(name, sizeof name, "phase%d", p + 1);
            if (!cycles) checkpoint(c, name);
        }
        char name[16]; snprintf(name, sizeof name, "cycle%d", cy + 1);
        if (cycles) checkpoint(c, name);
    }
    if (c->id == 0) printf("churn_ms %ld 0\n", (now_us() - t0) / 1000);
    if (cycles) return NULL;
    for (size_t k = c->id; k < SLOTS; k += nthreads) if (rnd(c) % 10) put(c, k, (item){ 0 });
    checkpoint(c, "evicted");
    sleep(11);                                   /* jemalloc returns freed pages over about 10 s, and only when it is called */
    for (int i = 0; i < 2000 / nthreads; i++) request(c, 0);
    checkpoint(c, "idle");
    for (size_t k = c->id; k < SLOTS; k += nthreads) if (!cache[k].h) put(c, k, make(c, 1, 1));
    checkpoint(c, "refilled");
    return NULL;
}

int main(int argc, char **argv) {
    nthreads = atoi(argv[1]);
    cycles = argc > 2 ? atoi(argv[2]) : 0;
    steady = argc > 3;
    memset(text, 'a', sizeof text);
    if (nthreads == 0) {                          /* allocation and freeing timed apart, one thread, contents untouched */
        ctx c = { 88172645463325252ull, 0, 0 };
        for (int t = 0; t < NT; t++) { T_ar[t].shared = &T_sh[t]; T_ar[t].batch = (int)per_chunk(sizes[t]); }
        memset(timed, 0, sizeof timed);
        for (uint32_t i = 0; i < TIMED; i++) order[i] = i;
        for (uint32_t i = TIMED; i-- > 1;) { uint32_t j = (uint32_t)(rnd(&c) % (i + 1)), t = order[i]; order[i] = order[j]; order[j] = t; }
        /* the first round takes memory from the system, the later ones reuse it */
        for (int round = 0; round < 3; round++) {
            long t0 = now_us();
            for (int i = 0; i < TIMED; i++) timed[i] = make(&c, 0, 0);
            long t1 = now_us();
            for (int i = 0; i < TIMED; i++) drop(timed[order[i]]);
            long t2 = now_us();
            printf("alloc%d %ld 0\nfree%d %ld 0\n", round, (t1 - t0) * 1000 / TIMED, round, (t2 - t1) * 1000 / TIMED);
        }
        return 0;
    }
    memset(cache, 0, sizeof cache);
    for (int i = 0; i < 1024; i++) pthread_mutex_init(&stripe[i], NULL);
    pthread_barrier_init(&bar, NULL, (unsigned)nthreads);
    pthread_t t[64];
    base_kb = rss_kb();
    for (int i = 0; i < nthreads; i++) { th[i].id = i; th[i].x = 88172645463325252ull * (2 * i + 1); pthread_create(&t[i], NULL, worker, &th[i]); }
    for (int i = 0; i < nthreads; i++) pthread_join(t[i], NULL);
    return 0;
}
