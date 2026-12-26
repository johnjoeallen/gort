/* Appended to the C gortc emits for `item.gort`, so it calls the same allocator a Gort program does. Built twice: as is, and with
 * -DGORT_LIBC_ALLOC. These cases need threads or a controlled mix of sizes, which a short Gort program does not give. */
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>

static long hz_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000 + t.tv_nsec / 1000; }
static long hz_peak_kb(void) {
    char line[256]; long kb = 0; FILE *f = fopen("/proc/self/status", "r");
    while (f && fgets(line, sizeof line, f)) if (sscanf(line, "VmHWM: %ld", &kb) == 1) break;
    if (f) fclose(f);
    return kb;
}

#define ROUNDS 3000000
/* each thread makes and drops its own: an object and a 24-byte string-sized piece */
static void *own(void *u) {
    for (long i = 0; i < ROUNDS; i++) {
        G_Item_h *h = G_Item_new(); G_Item_body(h)->f_n = i;
        char *s = (char *)gort_pool_alloc(24); s[0] = (char)i;
        __asm__ __volatile__("" : : "r"(h), "r"(s) : "memory");
        gort_pool_free(s, 24); G_Item_free(h);
    }
    return u;
}

/* one thread makes, another drops, with at most RING pieces in flight */
#define RING 1024
#define SENT 3000000
static struct { G_Item_h *h; char *s; } ring[RING];
static _Atomic long head, tail;
static void *producer(void *u) {
    for (long i = 0; i < SENT; i++) {
        while (i - atomic_load_explicit(&tail, memory_order_acquire) >= RING) sched_yield();
        G_Item_h *h = G_Item_new(); G_Item_body(h)->f_n = i;
        char *s = (char *)gort_pool_alloc(100); s[0] = (char)i;
        ring[i % RING].h = h; ring[i % RING].s = s;
        atomic_store_explicit(&head, i + 1, memory_order_release);
    }
    return u;
}
static void *consumer(void *u) {
    for (long i = 0; i < SENT; i++) {
        while (atomic_load_explicit(&head, memory_order_acquire) <= i) sched_yield();
        gort_pool_free(ring[i % RING].s, 100); G_Item_free(ring[i % RING].h);
        atomic_store_explicit(&tail, i + 1, memory_order_release);
    }
    return u;
}

/* 100k live pieces; a random one is replaced by one of a random size */
#define LIVE 100000
static void churn(size_t max) {
    static char *p[LIVE]; static size_t n[LIVE];
    unsigned long long x = 88172645463325252ull;
    for (long i = 0; i < 5000000; i++) {
        x ^= x << 13; x ^= x >> 7; x ^= x << 17;
        size_t k = x % LIVE, z = 1 + (x >> 32) % max;
        if (p[k]) gort_pool_free(p[k], n[k]);
        p[k] = (char *)gort_pool_alloc(z); n[k] = z; memset(p[k], 1, z);
    }
}

int main(int argc, char **argv) {
    const char *w = argv[1];
    pthread_t t[64];
    long t0 = hz_us();
    if (!strcmp(w, "own")) {
        int k = atoi(argv[2]);
        for (int i = 0; i < k; i++) pthread_create(&t[i], NULL, own, NULL);
        for (int i = 0; i < k; i++) pthread_join(t[i], NULL);
    } else if (!strcmp(w, "handoff")) {
        pthread_create(&t[0], NULL, producer, NULL); pthread_create(&t[1], NULL, consumer, NULL);
        pthread_join(t[0], NULL); pthread_join(t[1], NULL);
    } else churn((size_t)atol(argv[2]));
    printf("%ld %ld\n", hz_us() - t0, hz_peak_kb());
    return 0;
}
