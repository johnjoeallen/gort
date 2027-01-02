/* gort_rt0.h - the slice-0 runtime: counted objects, strings and arrays for generated code.
 *
 * Single-threaded, non-atomic counts, no scheduler. This is NOT c/runtime/rt.h (tasks, pools, sockets); slice 0 has no
 * parking, so it needs none of that.
 *
 * Where a counted object's control block lives is still open (D18 item 11, benchmark B18). Generated code reaches it
 * only through GORT_CTL, gort_new, gort_retain, gort_release_last and gort_free, so the layout can change in one place.
 * Slice 0 keeps the control block in a 16-byte header just before the body; a Ref<T> is the address of the body. */
#ifndef GORT_RT0_H
#define GORT_RT0_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdio.h>
#include <sched.h>
#include <sys/mman.h>
#include <pthread.h>
#include <time.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

typedef struct { size_t strong; uint32_t weak; uint32_t lock; } gort_ctl;   /* `lock`: the sync/mutate word, 0 free, bit 31 writer, else the reader count */
#define GORT_CTL(p) (((gort_ctl *)(p)) - 1)
typedef uint32_t gort_pcount;   /* the whole count entry of a `ref` (unshared) object of an ordinary struct: see "plain layout" below */

/* live heap objects (counted objects, heap strings, arrays); main() checks that it is zero at exit */

static void gort_trap(const char *msg) __attribute__((noreturn));
static void gort_trap(const char *msg) {
    fflush(stdout);
    fprintf(stderr, "gort: runtime error: %s\n", msg);
    exit(101);
}
/* Leak check (opt-in): with -DGORT_LEAKCHECK (gortc --leak-check, and every --sanitize build) live objects (counted objects, strings,
 * arrays) are counted per thread, so no cache line is shared between workers, and the check at exit adds the counters up. Without it
 * the counting compiles away, as in any release runtime. */
#ifdef GORT_LEAKCHECK
static size_t gort_live = 0;   /* unused now: kept so the exit check below has one place to add */
typedef struct gort_tlc { long n; struct gort_tlc *next; } gort_tlc;
static gort_tlc *gort_tlc_head;
static __thread gort_tlc *gort_tlc_me;
static gort_tlc *gort_tlc_reg(void) {
    gort_tlc *c = (gort_tlc *)calloc(1, sizeof *c);
    if (!c) gort_trap("out of memory");
    c->next = __atomic_load_n(&gort_tlc_head, __ATOMIC_RELAXED);
    while (!__atomic_compare_exchange_n(&gort_tlc_head, &c->next, c, 1, __ATOMIC_RELEASE, __ATOMIC_RELAXED)) {}
    gort_tlc_me = c;
    return c;
}
static inline void gort_tlc_add(long d) {
    gort_tlc *c = gort_tlc_me ? gort_tlc_me : gort_tlc_reg();
    __atomic_store_n(&c->n, c->n + d, __ATOMIC_RELAXED);
}
static size_t gort_live_total(void) {
    long t = (long)__atomic_load_n(&gort_live, __ATOMIC_RELAXED);
    for (gort_tlc *c = __atomic_load_n(&gort_tlc_head, __ATOMIC_ACQUIRE); c; c = c->next) t += __atomic_load_n(&c->n, __ATOMIC_RELAXED);
    return (size_t)t;
}
#else
#define gort_tlc_add(d) ((void)0)
static size_t gort_live_total(void) { return 0; }
#endif
#define GORT_NZ(b) ((b) ? 0 : (gort_trap("division by zero"), 0))

static inline size_t gort_chk(size_t i, size_t len) {
    if (i >= len) gort_trap("index out of bounds");
    return i;
}

/* ---- private arenas: `secured { }` and `heap { }` (D21): a heap of its own for every allocation made in the block's dynamic extent --------
 * All arena memory comes from one reserved range of address space, so "was this allocated in an arena" is one compare on any pointer, and
 * every free path asks it. An arena has its own free lists (size classes, array headers, typed slots), so memory dropped inside the block
 * is used again there; nothing is shared with the rest of the program, and the lists die with the arena. Leaving the block gives back all of
 * its units at once; a `secured` arena (`wipe`) also zeroes them then (not on each free). A `stack` arena only bumps: a drop gives nothing back and
 * Strings are not even counted; memory comes back at the end, or when a loop is rewound. A `heap` or `stack` arena inside a
 * `secured` one is wiped too. Compiled only for programs that have such a block (-D from the generated code); otherwise constants. */
/* Free lists (see gort_cache_put below) and the record of one object type on one thread (see gort_anew). `shared` and `batch` are set by its
 * initialiser; `slot` is where a private arena last kept this type, checked before it is believed. */
typedef struct { void *head, *full; int n, limit; } gort_cache;    /* this thread's: the list in use, a spare full batch; `limit` is 0 until the thread has enrolled */
typedef struct { void *batches; } gort_shared;
typedef struct gort_arena {
    gort_cache c; char *cur, *end; gort_shared *shared; int batch; bool listed; struct gort_arena *next;
    uint32_t off, stride;                     /* plain layout only (see gort_pnew): where the bodies start and how far apart they are; 0 for the shared layout */
    uint32_t slot;
} gort_arena;
#if defined(__SANITIZE_ADDRESS__)
/* a free body of the plain layout is poisoned whole, links included: only these may look */
static __attribute__((noinline, no_sanitize_address)) void *gort_link(void *p, int i) { return ((void **)p)[i]; }
static __attribute__((noinline, no_sanitize_address)) void gort_link_set(void *p, int i, void *v) { ((void **)p)[i] = v; }
#else
static inline void *gort_link(void *p, int i) { return ((void **)p)[i]; }
static inline void gort_link_set(void *p, int i, void *v) { ((void **)p)[i] = v; }
#endif
#ifdef GORT_SECURED
#if defined(__SANITIZE_ADDRESS__)
#include <sanitizer/asan_interface.h>
#define GORT_SEC_POISON(p, n) ASAN_POISON_MEMORY_REGION((p), (n))
#define GORT_SEC_UNPOISON(p, n) ASAN_UNPOISON_MEMORY_REGION((p), (n))
#else
#define GORT_SEC_POISON(p, n) ((void)0)
#define GORT_SEC_UNPOISON(p, n) ((void)0)
#endif
#define GORT_SEC_UNIT 65536u           /* the chunk size: typed and region chunks are found by masking an address */
#define GORT_SEC_UNITS 65536u          /* 4 GiB of address space, shared by every arena live at once */
#define GORT_SEC_CLASSES 12            /* 32 B, 64 B, ... 64 KB; anything larger takes units of its own */
#define GORT_SEC_INLINE 8
#define GORT_SEC_CACHE 64              /* units a thread keeps for its next arena, so entering a block takes no lock */
enum { GORT_ARENA_SECURED, GORT_ARENA_HEAP, GORT_ARENA_STACK };
typedef struct { uint32_t first, n; } gort_sec_run;
typedef struct { const void *key; char *cur, *end; void *freeh; size_t n, size, esz; char *high; } gort_sec_typed;  /* `esz`: bytes per count entry; `high`: how far `cur` got before a rewind */
typedef struct gort_sec {
    char *cur, *end;                                       /* the bump chunk for everything that is not a typed or region chunk */
    struct gort_sec *up;                                   /* the arena around this one, or NULL for the ordinary heap */
    bool wipe;
    bool stack;                                           /* bump only: nothing is taken back before the block ends */
    long live;                                             /* counted objects alive in it (leak check) */
    size_t pinned;                                         /* copies `reveal` has put in it: a rewind must not cross one */
    void *pc[GORT_SEC_CLASSES];                            /* free blocks by size class */
    void *as_free;                                         /* free array headers */
    gort_sec_run *runs; size_t nruns, cruns;               /* every unit this arena holds (bookkeeping only: nothing secret) */
    gort_sec_typed *typed; size_t ntyped, ctyped;          /* one open chunk and one free list per object type */
    gort_sec_run runs0[GORT_SEC_INLINE];
    gort_sec_typed typed0[GORT_SEC_INLINE];
} gort_sec;
static __thread gort_sec *gort_sec_cur;                    /* the innermost arena of the running vthread */
static char *gort_sec_base;
static size_t gort_sec_size;                               /* 0 until the range is reserved, so nothing tests as in an arena before then */
static pthread_mutex_t gort_sec_mu = PTHREAD_MUTEX_INITIALIZER;
static unsigned char gort_sec_used[GORT_SEC_UNITS];
static size_t gort_sec_low;                                /* no free unit below this one */
static gort_sec *gort_sec_owner[GORT_SEC_UNITS];
static unsigned char gort_sec_locked[GORT_SEC_UNITS];      /* already `mlock`ed: nothing unlocks a unit, so once is enough */
static uint32_t gort_sec_high[GORT_SEC_UNITS];             /* how much of a single unit its holder wrote: all a wipe has to zero */
static __thread uint32_t gort_sec_cache[GORT_SEC_CACHE];
static __thread unsigned gort_sec_ncache;
static pthread_key_t gort_sec_key;
static pthread_once_t gort_sec_once = PTHREAD_ONCE_INIT;
static inline bool gort_is_sec(const void *p) { return (uintptr_t)p - (uintptr_t)__atomic_load_n(&gort_sec_base, __ATOMIC_RELAXED) < __atomic_load_n(&gort_sec_size, __ATOMIC_RELAXED); }
static inline size_t gort_sec_unit_of(const void *p) { return (size_t)((const char *)p - gort_sec_base) / GORT_SEC_UNIT; }
/* "current" is per vthread: the scheduler (rt/posix.c) swaps it as it does the current region */
void *gort_rt_sec_swap(void *s) { void *old = gort_sec_cur; gort_sec_cur = (gort_sec *)s; return old; }
static void gort_sec_give(size_t first, size_t n) {
    pthread_mutex_lock(&gort_sec_mu);
    memset(gort_sec_used + first, 0, n);
    if (first < gort_sec_low) gort_sec_low = first;
    pthread_mutex_unlock(&gort_sec_mu);
}
static void gort_sec_thread_exit(void *unused) {
    (void)unused;
    while (gort_sec_ncache) gort_sec_give(gort_sec_cache[--gort_sec_ncache], 1);
}
static void gort_sec_init(void) { pthread_key_create(&gort_sec_key, gort_sec_thread_exit); }
/* n consecutive free units, readable and writable; their contents are not defined */
static char *gort_sec_units(gort_sec *s, size_t n) {
    size_t first = 0;
    bool cached = n == 1 && gort_sec_ncache;
    if (cached) first = gort_sec_cache[--gort_sec_ncache];
    else {
        pthread_mutex_lock(&gort_sec_mu);
        if (!gort_sec_base) {
            size_t len = (size_t)GORT_SEC_UNITS * GORT_SEC_UNIT;
            char *m = (char *)mmap(NULL, len + GORT_SEC_UNIT, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
            if (m == MAP_FAILED) gort_trap("cannot reserve memory for private arenas");
#ifdef MADV_DONTDUMP
            madvise(m, len + GORT_SEC_UNIT, MADV_DONTDUMP);            /* not in a core dump */
#endif
            char *b = (char *)(((uintptr_t)m + GORT_SEC_UNIT - 1) & ~(uintptr_t)(GORT_SEC_UNIT - 1));
            __atomic_store_n(&gort_sec_base, b, __ATOMIC_RELAXED);
            __atomic_store_n(&gort_sec_size, len, __ATOMIC_RELEASE);
        }
        size_t got = 0;
        for (size_t i = gort_sec_low; i < GORT_SEC_UNITS && got < n; i++) {
            if (gort_sec_used[i]) got = 0;
            else if (got++ == 0) first = i;
        }
        if (got < n) gort_trap("out of memory in a private arena");
        memset(gort_sec_used + first, 1, n);
        if (first == gort_sec_low) gort_sec_low = first + n;
        pthread_mutex_unlock(&gort_sec_mu);
    }
    char *p = gort_sec_base + first * GORT_SEC_UNIT;
    if (!cached && mprotect(p, n * GORT_SEC_UNIT, PROT_READ | PROT_WRITE)) gort_trap("out of memory in a private arena");
    if (s->wipe && (n > 1 || !gort_sec_locked[first])) {
        if (mlock(p, n * GORT_SEC_UNIT) == 0) gort_sec_locked[first] = 1;   /* best effort (RLIMIT_MEMLOCK): keeps it out of swap */
    }
    if (s->nruns == s->cruns) {
        size_t c = s->cruns * 2;
        gort_sec_run *r = (gort_sec_run *)(s->runs == s->runs0 ? malloc(c * sizeof *r) : realloc(s->runs, c * sizeof *r));
        if (!r) gort_trap("out of memory");
        if (s->runs == s->runs0) memcpy(r, s->runs0, sizeof s->runs0);
        s->runs = r; s->cruns = c;
    }
    s->runs[s->nruns].first = (uint32_t)first; s->runs[s->nruns].n = (uint32_t)n; s->nruns++;
    for (size_t i = 0; i < n; i++) gort_sec_owner[first + i] = s;
    gort_sec_high[first] = GORT_SEC_UNIT;                          /* the whole of it, until its holder knows better */
    GORT_SEC_UNPOISON(p, n * GORT_SEC_UNIT);                       /* poisoned when the last holder gave it back */
    return p;
}
/* a plain memset before the memory is given up may be deleted by the C compiler; this one may not */
static inline void gort_sec_zero(void *p, size_t n) { memset(p, 0, n); __asm__ __volatile__("" : : "r"(p) : "memory"); }
/* the arena is done with run `r` */
static void gort_sec_drop_run(gort_sec *s, gort_sec_run r) {
    char *p = gort_sec_base + (size_t)r.first * GORT_SEC_UNIT;
    size_t len = (size_t)r.n * GORT_SEC_UNIT;
    GORT_SEC_UNPOISON(p, len);
    if (s->wipe) gort_sec_zero(p, r.n == 1 ? gort_sec_high[r.first] : len);
    else if (r.n > 1) (void)madvise(p, len, MADV_DONTNEED);              /* a large block goes back to the system */
    GORT_SEC_POISON(p, len);                                       /* a handle that outlived its block is an ASan report */
    if (r.n == 1 && gort_sec_ncache < GORT_SEC_CACHE) {
        pthread_once(&gort_sec_once, gort_sec_init);
        pthread_setspecific(gort_sec_key, (void *)1);
        gort_sec_cache[gort_sec_ncache++] = r.first;
    } else gort_sec_give(r.first, r.n);
}
/* give back, before the block ends, the run that starts at `p` */
static void gort_sec_release_units(gort_sec *s, const void *p) {
    if (s->stack) return;                      /* a stack arena gives units back by rewinding, or at its end: a mark counts on their order */
    size_t u = gort_sec_unit_of(p);
    for (size_t i = s->nruns; i-- > 0;) if (s->runs[i].first == u) {
        gort_sec_run r = s->runs[i];
        s->runs[i] = s->runs[--s->nruns];
        gort_sec_drop_run(s, r);
        return;
    }
}
/* the bump chunk has been written up to `s->cur` */
static inline void gort_sec_mark(gort_sec *s) {
    if (!s->cur) return;
    size_t u = gort_sec_unit_of(s->end - GORT_SEC_UNIT);
    uint32_t used = (uint32_t)(s->cur - (s->end - GORT_SEC_UNIT));
    if (used > gort_sec_high[u]) gort_sec_high[u] = used;
}
/* what does not fit in the current chunk */
static __attribute__((noinline)) void *gort_sec_bump_slow(size_t n) {
    gort_sec *s = gort_sec_cur;
    if (n > SIZE_MAX - GORT_SEC_UNIT) gort_trap("out of memory");
    n = (n + 15) & ~(size_t)15;
    void *p;
    if (n > GORT_SEC_UNIT) p = gort_sec_units(s, (n + GORT_SEC_UNIT - 1) / GORT_SEC_UNIT);
    else {
        if (!s->cur || (size_t)(s->end - s->cur) < n) {
            gort_sec_mark(s);
            s->cur = gort_sec_units(s, 1); s->end = s->cur + GORT_SEC_UNIT;
            gort_sec_high[gort_sec_unit_of(s->cur)] = 0;           /* counted by gort_sec_mark */
        }
        p = s->cur; s->cur += n;
    }
    return p;
}
/* n bytes, 16-byte aligned; their contents are not defined */
static inline void *gort_sec_bump(size_t n) {
    gort_sec *s = gort_sec_cur;
    size_t r = (n + 15) & ~(size_t)15;
    char *p = s->cur;
    if (__builtin_expect(r - 1 < (size_t)(s->end - p) && n <= GORT_SEC_UNIT, 1)) {
        s->cur = p + r;
        GORT_SEC_UNPOISON(p, r);                                   /* a stack arena may have rewound over it */
        return p;
    }
    return gort_sec_bump_slow(n);
}
/* the same, zeroed */
static void *gort_sec_alloc(size_t n) {
    void *p = gort_sec_bump(n);
    memset(p, 0, n);
    return p;
}
static inline int gort_sec_class(size_t n) { return n <= 32 ? 0 : 64 - __builtin_clzll((unsigned long long)(n - 1)) - 5; }
/* the pool of an arena: string data and array runs */
static void *gort_sec_pool_alloc(size_t n) {
    if (n > GORT_SEC_UNIT) return gort_sec_bump(n);                /* not zeroed, as gort_pool_alloc: every caller fills it */
    gort_sec *s = gort_sec_cur;
    if (s->stack) return gort_sec_bump(n);
    int c = gort_sec_class(n);
    void *p = s->pc[c];
    if (!p) return gort_sec_bump((size_t)32 << c);
    GORT_SEC_UNPOISON(p, (size_t)32 << c);
    s->pc[c] = *(void **)p;
    return p;
}
/* `p` of the arena pool is free again. Only the running arena reuses it: a block of an arena further out waits for that arena to end. */
static void gort_sec_pool_free(void *p, size_t n) {
    gort_sec *s = gort_sec_owner[gort_sec_unit_of(p)];
    if (s != gort_sec_cur) return;
    if (s->stack) return;                                          /* nothing comes back before the block ends */
    if (n > GORT_SEC_UNIT) { gort_sec_release_units(s, p); return; }
    int c = gort_sec_class(n);
    size_t sz = (size_t)32 << c;
    *(void **)p = s->pc[c]; s->pc[c] = p;
    GORT_SEC_POISON((char *)p + sizeof(void *), sz - sizeof(void *));
}
static __attribute__((noinline)) gort_sec_typed *gort_sec_type_find(gort_sec *s, gort_arena *key) {
    for (size_t i = 0; i < s->ntyped; i++) if (s->typed[i].key == key) { key->slot = (uint32_t)i; return &s->typed[i]; }
    if (s->ntyped == s->ctyped) {
        size_t c = s->ctyped * 2;
        gort_sec_typed *t = (gort_sec_typed *)(s->typed == s->typed0 ? malloc(c * sizeof *t) : realloc(s->typed, c * sizeof *t));
        if (!t) gort_trap("out of memory");
        if (s->typed == s->typed0) memcpy(t, s->typed0, sizeof s->typed0);
        s->typed = t; s->ctyped = c;
    }
    key->slot = (uint32_t)s->ntyped;
    gort_sec_typed *t = &s->typed[s->ntyped++];
    t->key = key; t->cur = t->end = t->high = NULL; t->freeh = NULL;
    return t;
}
/* Allocating and dropping in an arena must cost no more than in the ordinary heap, so the hit is inline: one comparison. */
static inline gort_sec_typed *gort_sec_type(gort_sec *s, gort_arena *key) {
    size_t i = key->slot;
    if (__builtin_expect(i < s->ntyped && s->typed[i].key == key, 1)) return &s->typed[i];
    return gort_sec_type_find(s, key);
}
/* a count entry in this arena's chunk of the type whose ordinary arena is `key`; `hdr` and `n` give the chunk layout (see gort_abody) */
static inline __attribute__((always_inline)) gort_ctl *gort_sec_entry(gort_arena *key, size_t hdr, size_t n, size_t size) {
    gort_sec *s = gort_sec_cur;
    gort_sec_typed *t = gort_sec_type(s, key);
    gort_ctl *h = (gort_ctl *)t->freeh;
    if (h) { t->freeh = (void *)h->strong; return h; }
    if (t->cur == t->end) {
        char *c = gort_sec_units(s, 1);
        t->cur = c + hdr; t->end = t->cur + n * sizeof(gort_ctl);
        t->n = n; t->size = size; t->esz = sizeof(gort_ctl); t->high = t->cur;
    }
    h = (gort_ctl *)t->cur; t->cur += sizeof(gort_ctl);
    return h;
}
static inline __attribute__((always_inline)) void gort_sec_efree(gort_arena *key, gort_ctl *h, void *body, size_t size) {
    gort_sec *s = gort_sec_owner[gort_sec_unit_of(h)];
    if (s != gort_sec_cur || s->stack) return;
    gort_sec_typed *t = gort_sec_type(s, key);
    h->strong = (size_t)t->freeh; t->freeh = h;
}
/* the same two for the plain layout: entries of 4 bytes, and a free slot is linked through its body (`freeh` is a body) */
static inline __attribute__((always_inline)) gort_pcount *gort_sec_pentry(gort_arena *key, size_t hdr, size_t n, size_t off, size_t stride) {
    gort_sec *s = gort_sec_cur;
    gort_sec_typed *t = gort_sec_type(s, key);
    char *b = (char *)t->freeh;
    if (b) {
        t->freeh = gort_link(b, 0);
        char *c = (char *)((uintptr_t)b & ~(uintptr_t)(GORT_SEC_UNIT - 1));
        return (gort_pcount *)(c + hdr) + (size_t)(b - c - off) / stride;
    }
    if (t->cur == t->end) {
        char *c = gort_sec_units(s, 1);
        t->cur = c + hdr; t->end = t->cur + n * sizeof(gort_pcount);
        t->n = n; t->size = stride; t->esz = sizeof(gort_pcount); t->high = t->cur;
    }
    gort_pcount *h = (gort_pcount *)t->cur; t->cur += sizeof(gort_pcount);
    return h;
}
static inline __attribute__((always_inline)) void gort_sec_pefree(gort_arena *key, void *h, void *body) {
    gort_sec *s = gort_sec_owner[gort_sec_unit_of(h)];
    if (s != gort_sec_cur || s->stack) return;
    gort_sec_typed *t = gort_sec_type(s, key);
    gort_link_set(body, 0, t->freeh); t->freeh = body;
}
/* is `p` in a stack arena? Only programs with a `stack` block ask. */
#ifdef GORT_STACKS
static inline bool gort_is_stack(const void *p) { return gort_is_sec(p) && gort_sec_owner[gort_sec_unit_of(p)]->stack; }
#else
#define gort_is_stack(p) 0
#endif
/* does `p` belong to this arena (not merely to some arena)? */
static bool gort_sec_owns(const gort_sec *s, const void *p) { return gort_is_sec(p) && gort_sec_owner[gort_sec_unit_of(p)] == s; }
/* an open typed chunk: the header, the count entries handed out, and as many bodies; the rest was never written */
static void gort_sec_wipe_typed(gort_sec_typed *t) {
    if (!t->cur) return;
    char *bodies = (char *)(((uintptr_t)t->end + 15) & ~(uintptr_t)15), *entries = t->end - t->n * t->esz;
    char *chunk = (char *)gort_sec_base + gort_sec_unit_of(entries) * GORT_SEC_UNIT;
    size_t used = (size_t)((t->cur > t->high ? t->cur : t->high) - entries);
    GORT_SEC_UNPOISON(chunk, GORT_SEC_UNIT);
    gort_sec_zero(chunk, (size_t)(entries - chunk) + used);
    gort_sec_zero(bodies, used / t->esz * t->size);
    gort_sec_high[gort_sec_unit_of(chunk)] = 0;
}
static void gort_sec_end(gort_sec *s) {
    if (s->wipe) {
        gort_sec_mark(s);
        for (size_t i = 0; i < s->ntyped; i++) gort_sec_wipe_typed(&s->typed[i]);
    }
    for (size_t i = 0; i < s->nruns; i++) gort_sec_drop_run(s, s->runs[i]);
    if (s->runs != s->runs0) free(s->runs);
    if (s->typed != s->typed0) free(s->typed);
}
#ifdef GORT_LEAKCHECK
/* counted objects per arena, so that an exit that skips their drops can still settle the leak count */
#define GORT_SEC_COUNT(p, d) do { if (gort_is_sec(p)) gort_sec_owner[gort_sec_unit_of(p)]->live += (d); } while (0)
#else
#define GORT_SEC_COUNT(p, d) ((void)0)
#endif
/* for work that is not the block's own: the cleanup() of an object that was made outside, and `reveal`, whose copy goes one arena out */
static inline gort_sec *gort_sec_outside(const void *p) { gort_sec *s = gort_sec_cur; if (s && !gort_is_sec(p)) gort_sec_cur = NULL; return s; }
static inline gort_sec *gort_sec_up(void) { gort_sec *s = gort_sec_cur; if (s) { if (s->up) s->up->pinned++; gort_sec_cur = s->up; } return s; }
static inline void gort_sec_resume(gort_sec *s) { gort_sec_cur = s; }
#define GORT_IN_SEC __builtin_expect(gort_sec_cur != NULL, 0)
#else
#define GORT_IN_SEC 0
#define gort_is_sec(p) 0
#define gort_sec_alloc(n) NULL
#define gort_sec_pool_alloc(n) NULL
#define gort_sec_pool_free(p, n) ((void)0)
#define gort_sec_entry(key, hdr, n, size) NULL
#define gort_sec_pentry(key, hdr, n, off, stride) NULL
#define gort_sec_pefree(key, h, body) ((void)0)
#define gort_is_stack(p) 0
#define gort_sec_efree(key, h, body, size) ((void)0)
#define GORT_SEC_COUNT(p, d) ((void)0)
#endif

/* ---- counted objects ---- */
/* ---- sync blocks: a reader-writer lock in the object header, re-entrant within one call tree, FIFO, and parking.
 *
 * Lock word: bit 31 a writer holds it, bit 30 somebody is queued, bits 0-29 the number of readers.
 *
 * A block never parks while it holds the lock (the compiler checks), so the OS thread that holds a lock is the only code running on it until
 * the block ends: the thread is the identity of "this call tree". Every block pushes an entry on a thread-local stack saying what it did, and
 * the lock is released only when the entry that actually took it is popped (the outermost block):
 *   not held yet                    -> take it (READ or WRITE), released on pop
 *   a block, already held (any mode)-> nothing to do, nothing to release (NOOP)
 *   writes, held for reads only     -> UPGRADE in place (waits until this thread is the only reader); pop drops back to a plain read
 *
 * Waiting. A busy lock is spun on briefly, then the acquirer queues FIFO (per lock, in a hashed table of buckets). A release with waiters queued
 * WAKES the head of the queue (a writer alone, or the run of readers at the head); the woken waiter takes the lock itself when it runs, keeping its
 * place in the queue if a newcomer got there first. The lock is never owned by a waiter that is not running. A vthread that holds no lock
 * PARKS: the worker runs other vthreads until it is woken. A wait made while the thread already holds a lock (a nested block, the
 * second object of a group) blocks the OS thread instead, since yielding would run other vthreads while this one still holds its locks; so does a
 * wait made off a worker. Blocked waits give up after a while with a trap: that is two threads taking two objects in opposite orders, or two
 * threads upgrading the same object. ---- */
#define GORT_WRBIT 0x80000000u
#define GORT_WAITBIT 0x40000000u
#define GORT_PRIOBIT 0x20000000u   /* the oldest waiter has waited too long: newcomers must queue behind it */
#define GORT_CNTMASK 0x0fffffffu
#ifndef GORT_STARVE_NS
#define GORT_STARVE_NS 1000000     /* 1 ms */
#endif
enum { GORT_H_READ, GORT_H_WRITE, GORT_H_NOOP, GORT_H_UP };
typedef struct { void *obj; unsigned char kind; } gort_held;
#define GORT_HELD_MAX 256
static __thread gort_held gort_held_stk[GORT_HELD_MAX];
static __thread unsigned gort_held_n;

/* the runtime's side of parking (rt/posix.c); absent in a plain program, whose waits then block the thread */
extern void *gort_rt_vt_self(void) __attribute__((weak));                  /* the vthread running now, or NULL off a worker */
extern void gort_rt_vt_park(void *vt) __attribute__((weak));               /* return when gort_rt_vt_unpark(vt) has been called */
extern void gort_rt_scope_join(void) __attribute__((weak));                 /* leaving a `scope`: park until every child vthread it started has finished */
extern void gort_rt_vt_unpark(void *vt) __attribute__((weak));             /* callable from any thread; a wake before the park is not lost */

typedef struct gort_waiter { void *obj; int write; int signaled; uint64_t since; void *vt; struct gort_waiter *next; pthread_cond_t cv; } gort_waiter;
typedef struct { pthread_mutex_t m; gort_waiter *head, *tail; } gort_bucket;
static gort_bucket gort_buckets[64];       /* all zero is a valid unlocked mutex on glibc */
static size_t gort_stat_parked, gort_stat_blocked, gort_stat_prio;
static inline gort_bucket *gort_bucket_of(void *p) { return &gort_buckets[((uintptr_t)p >> 4) % 64]; }

/* what this call tree holds on p: 0 nothing, 1 read, 2 write */
static inline int gort_held_mode(void *p) {
    int m = 0;
    for (unsigned i = 0; i < gort_held_n; i++)
        if (gort_held_stk[i].obj == p) { if (gort_held_stk[i].kind == GORT_H_WRITE || gort_held_stk[i].kind == GORT_H_UP) return 2; m = 1; }
    return m;
}
static inline void gort_held_push(void *p, unsigned char kind) {
    if (gort_held_n == GORT_HELD_MAX) gort_trap("sync blocks nested too deeply");
    gort_held_stk[gort_held_n].obj = p; gort_held_stk[gort_held_n].kind = kind; gort_held_n++;
}
static inline unsigned char gort_held_pop(void *p) {
    if (gort_held_n == 0 || gort_held_stk[gort_held_n - 1].obj != p) gort_trap("internal error: sync block released out of order");
    return gort_held_stk[--gort_held_n].kind;
}

static inline uint64_t gort_lk_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec; }
static bool gort_queued(gort_bucket *b, void *p) {
    for (gort_waiter *x = b->head; x; x = x->next) if (x->obj == p) return true;
    return false;
}
/* ---- the queue (bucket mutex held in all of these) ---- */
/* Is x first in line for its lock? A writer: no other waiter for the object is ahead of it. A reader: no writer is ahead of it. */
static bool gort_at_head(gort_bucket *b, gort_waiter *x) {
    for (gort_waiter *w = b->head; w; w = w->next) {
        if (w->obj != x->obj) continue;
        if (w == x) return true;
        if (w->write || x->write) return false;
    }
    return false;
}
static void gort_unqueue(gort_bucket *b, gort_waiter *x) {
    gort_waiter **pp = &b->head, *prev = NULL;
    while (*pp && *pp != x) { prev = *pp; pp = &(*pp)->next; }
    if (*pp) { *pp = x->next; if (b->tail == x) b->tail = prev; }
}
/* A woken waiter takes the lock itself, if it is still free and it is first in line. It does NOT own the lock while it waits to be scheduled:
 * a descheduled owner would stall every other worker. A newcomer may take a free lock first; the waiter then goes back to sleep and is woken
 * again by the next release, still at the head of the queue. */
static bool gort_try_take(gort_bucket *b, gort_waiter *x) {
    void *p = x->obj;
    uint32_t *l = &((gort_ctl *)(p))->lock;
    if (!gort_at_head(b, x)) return false;
    for (;;) {
        uint32_t v = __atomic_load_n(l, __ATOMIC_RELAXED);
        if (x->write ? (v & (GORT_WRBIT | GORT_CNTMASK)) != 0 : (v & GORT_WRBIT) != 0) return false;
        if (__atomic_compare_exchange_n(l, &v, x->write ? (v | GORT_WRBIT) : v + 1, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) break;
    }
    gort_unqueue(b, x);
    bool more = false;
    for (gort_waiter *w = b->head; w; w = w->next) if (w->obj == p) { more = true; break; }
    __atomic_fetch_and(l, more ? ~GORT_PRIOBIT : ~(GORT_PRIOBIT | GORT_WAITBIT), __ATOMIC_ACQ_REL);   /* the starved waiter has its turn */
    return true;
}
static void gort_signal(gort_waiter *x) {
    if (x->signaled) return;
    x->signaled = 1;
    if (x->vt) gort_rt_vt_unpark(x->vt); else pthread_cond_signal(&x->cv);
}
/* the lock was released with waiters queued: wake the head (a writer alone, or the run of readers at the head) */
static void gort_wake_head(gort_bucket *b, void *p) {
    gort_waiter *w = b->head;
    while (w && w->obj != p) w = w->next;
    if (!w) { __atomic_fetch_and(&((gort_ctl *)(p))->lock, ~(GORT_WAITBIT | GORT_PRIOBIT), __ATOMIC_ACQ_REL); return; }
    if (w->write) { gort_signal(w); return; }
    for (; w; w = w->next) { if (w->obj != p) continue; if (w->write) break; gort_signal(w); }
}

/* Spin before queueing: hold times are short (a body cannot park), so a lock that is busy now is usually free within a few hundred cycles, and a
 * park-and-wake costs system calls. */
#ifndef GORT_SPIN
#define GORT_SPIN 2000
#endif
static inline void gort_cpu_relax(void) {
#if defined(__x86_64__) || defined(__i386__)
    __asm__ __volatile__("pause");
#elif defined(__aarch64__)
    __asm__ __volatile__("yield");
#endif
}
/* Bounded overtaking: if the oldest waiter for p has waited over GORT_STARVE_NS, set the priority bit. Newcomers (fast path and spin alike) then
 * queue behind it, the holders drain, and it takes the lock next. Only newcomers that find waiters queued come here, so the common path is untouched. */
static void gort_check_starved(gort_bucket *b, void *p) {
    for (gort_waiter *w = b->head; w; w = w->next)
        if (w->obj == p) {
            if (gort_lk_now() - w->since > GORT_STARVE_NS &&
                !(__atomic_fetch_or(&((gort_ctl *)(p))->lock, GORT_PRIOBIT, __ATOMIC_ACQ_REL) & GORT_PRIOBIT)) __atomic_fetch_add(&gort_stat_prio, 1, __ATOMIC_RELAXED);
            return;
        }
}
static void gort_lock_slow(void *p, int w) {
    gort_bucket *b = gort_bucket_of(p);
    uint32_t *l = &((gort_ctl *)(p))->lock;
    if (__atomic_load_n(l, __ATOMIC_RELAXED) & GORT_WAITBIT) {
        pthread_mutex_lock(&b->m);
        gort_check_starved(b, p);
        pthread_mutex_unlock(&b->m);
    }
    for (int i = 0; i < GORT_SPIN; i++) {
        uint32_t v = __atomic_load_n(l, __ATOMIC_RELAXED);
        if (v & GORT_PRIOBIT) break;
        if ((w ? (v & (GORT_WRBIT | GORT_CNTMASK)) == 0 : (v & GORT_WRBIT) == 0) &&
            __atomic_compare_exchange_n(l, &v, w ? (v | GORT_WRBIT) : v + 1, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return;
        gort_cpu_relax();
    }
    gort_waiter x; x.obj = p; x.write = w; x.signaled = 0; x.next = NULL; x.since = gort_lk_now();
    void *vt = (gort_held_n == 0 && gort_rt_vt_self) ? gort_rt_vt_self() : NULL;   /* park only while holding nothing */
    x.vt = vt;
    pthread_cond_init(&x.cv, NULL);
    pthread_mutex_lock(&b->m);
    if (b->tail) b->tail->next = &x; else b->head = &x;
    b->tail = &x;
    __atomic_fetch_or(l, GORT_WAITBIT, __ATOMIC_ACQ_REL);
    bool counted = false;
    struct timespec dl; clock_gettime(CLOCK_REALTIME, &dl); dl.tv_sec += 5;
    while (!gort_try_take(b, &x)) {                        /* (also covers: it was released before the bit was set) */
        x.signaled = 0;
        if (vt) {
            if (!counted) { __atomic_fetch_add(&gort_stat_parked, 1, __ATOMIC_RELAXED); counted = true; }
            pthread_mutex_unlock(&b->m);
            while (!__atomic_load_n(&x.signaled, __ATOMIC_ACQUIRE)) gort_rt_vt_park(vt);
            pthread_mutex_lock(&b->m);
        } else {
            if (!counted) { __atomic_fetch_add(&gort_stat_blocked, 1, __ATOMIC_RELAXED); counted = true; }
            if (pthread_cond_timedwait(&x.cv, &b->m, &dl) != 0 && !x.signaled) {
                gort_unqueue(b, &x);                       /* give up: leave the queue, then say why */
                pthread_mutex_unlock(&b->m);
                gort_trap("lock wait too long (another thread holds this object, two threads upgrade the same lock, or two objects are locked in opposite orders)");
            }
        }
    }
    pthread_mutex_unlock(&b->m);
    pthread_cond_destroy(&x.cv);
}
static void gort_release_slow(void *p) {
    gort_bucket *b = gort_bucket_of(p);
    pthread_mutex_lock(&b->m);
    uint32_t v = __atomic_load_n(&((gort_ctl *)(p))->lock, __ATOMIC_ACQUIRE);
    if (!(v & (GORT_WRBIT | GORT_CNTMASK))) gort_wake_head(b, p);   /* still free (a newcomer may have taken it already) */
    pthread_mutex_unlock(&b->m);
}

static inline void gort_rd_lock(void *p) {
    if (gort_held_mode(p)) { gort_held_push(p, GORT_H_NOOP); return; }
    uint32_t *l = &((gort_ctl *)(p))->lock;
    uint32_t v = __atomic_load_n(l, __ATOMIC_RELAXED);
    if (!(v & (GORT_WRBIT | GORT_PRIOBIT | GORT_WAITBIT)) && __atomic_compare_exchange_n(l, &v, v + 1, 1, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) { gort_held_push(p, GORT_H_READ); return; }
    gort_lock_slow(p, 0);                       /* returns holding it */
    gort_held_push(p, GORT_H_READ);
}
static inline void gort_rd_unlock(void *p) {
    if (gort_held_pop(p) != GORT_H_READ) return;
    uint32_t v = __atomic_fetch_sub(&((gort_ctl *)(p))->lock, 1, __ATOMIC_RELEASE);
    if (((v - 1) & (GORT_CNTMASK | GORT_WAITBIT)) == GORT_WAITBIT) gort_release_slow(p);
}
static inline void gort_wr_lock(void *p) {
    int m = gort_held_mode(p);
    if (m == 2) { gort_held_push(p, GORT_H_NOOP); return; }
    uint32_t *l = &((gort_ctl *)(p))->lock;
    if (m == 1) {                               /* held for reading by this thread: upgrade when it is the only reader */
        unsigned spins = 0;
        for (;;) {
            uint32_t v = __atomic_load_n(l, __ATOMIC_RELAXED);
            if (!(v & GORT_WRBIT) && (v & GORT_CNTMASK) == 1 && __atomic_compare_exchange_n(l, &v, (v & (GORT_WAITBIT | GORT_PRIOBIT)) | GORT_WRBIT, 1, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) break;
            if (++spins > 100000000u) gort_trap("lock wait too long (two threads upgrade the same lock)");
            if ((spins & 1023) == 0) sched_yield();
        }
        gort_held_push(p, GORT_H_UP);
        return;
    }
    uint32_t v = __atomic_load_n(l, __ATOMIC_RELAXED);
    if (!(v & (GORT_WRBIT | GORT_CNTMASK | GORT_PRIOBIT | GORT_WAITBIT)) && __atomic_compare_exchange_n(l, &v, v | GORT_WRBIT, 1, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) { gort_held_push(p, GORT_H_WRITE); return; }
    gort_lock_slow(p, 1);
    gort_held_push(p, GORT_H_WRITE);
}
static inline void gort_wr_unlock(void *p) {
    unsigned char k = gort_held_pop(p);
    uint32_t *l = &((gort_ctl *)(p))->lock;
    if (k == GORT_H_WRITE) {
        uint32_t v = __atomic_fetch_and(l, ~GORT_WRBIT, __ATOMIC_RELEASE);
        if (v & GORT_WAITBIT) gort_release_slow(p);
    } else if (k == GORT_H_UP) {                /* back to the plain read it was (one reader: this thread) */
        for (;;) {
            uint32_t v = __atomic_load_n(l, __ATOMIC_RELAXED);
            if (__atomic_compare_exchange_n(l, &v, (v & (GORT_WAITBIT | GORT_PRIOBIT)) | 1, 1, __ATOMIC_RELEASE, __ATOMIC_RELAXED)) break;
        }
    }
}

/* several objects in one block, each with its own mode: lock them in address order, so two threads naming the same objects in different
 * orders cannot deadlock; unlock in the reverse order. `w[i]` is 1 for an object that is written. */
static inline void gort_lock_group(void **a, unsigned char *w, size_t n) {
    for (size_t i = 1; i < n; i++) {
        void *k = a[i]; unsigned char km = w[i]; size_t j = i;
        while (j > 0 && (uintptr_t)a[j - 1] > (uintptr_t)k) { a[j] = a[j - 1]; w[j] = w[j - 1]; j--; }
        a[j] = k; w[j] = km;
    }
    for (size_t i = 0; i < n; i++) { if (w[i]) gort_wr_lock(a[i]); else gort_rd_lock(a[i]); }
}
static inline void gort_unlock_group(void **a, unsigned char *w, size_t n) {
    for (size_t i = n; i-- > 0;) { if (w[i]) gort_wr_unlock(a[i]); else gort_rd_unlock(a[i]); }
}

static inline void *gort_new(size_t size) {
    gort_ctl *c = GORT_IN_SEC ? (gort_ctl *)gort_sec_alloc(sizeof(gort_ctl) + size) : (gort_ctl *)calloc(1, sizeof(gort_ctl) + size);
    if (!c) gort_trap("out of memory");
    c->strong = 1;
    gort_tlc_add(1);
    GORT_SEC_COUNT(c, 1);
    return c + 1;
}
static inline void *gort_retain(void *p) { if (p) __atomic_fetch_add(&GORT_CTL(p)->strong, 1, __ATOMIC_RELAXED); return p; }
/* a `ref` object (plain layout): one thread holds every handle, so the count needs no atomic and the lock word is never touched */
#ifdef GORT_ATOMIC_REFS   /* gortc --atomic-refs: measure a program as if every ref were shared */
#define gort_retain_p gort_retain
#define gort_release_last_p gort_release_last
#else
static inline void *gort_retain_p(void *p) { if (p) GORT_CTL(p)->strong++; return p; }
static inline bool gort_release_last_p(void *p) { return --GORT_CTL(p)->strong == 0; }
#endif
static inline bool gort_release_last(void *p) { return __atomic_sub_fetch(&GORT_CTL(p)->strong, 1, __ATOMIC_ACQ_REL) == 0; }
static inline void gort_free(void *p) { GORT_SEC_COUNT(p, -1); if (!gort_is_sec(p)) free(GORT_CTL(p)); gort_tlc_add(-1); }

/* ---- typed chunk arenas (D18) -------------------------------------------------------------------------------------------------------------
 * A counted object of an ordinary struct lives in a 64 KB-aligned chunk that holds only objects of its own type:
 *     [64-byte header][N count entries, 16 bytes each][N bodies, sizeof(T) each]
 * A HANDLE IS THE ADDRESS OF THE OBJECT'S COUNT ENTRY. The body is found from it by arithmetic alone (gort_abody: mask to the chunk, take the
 * entry's index, scale by the body size: no memory read), so counts and bodies are separate arrays, a field access touches only the body's cache
 * line and retain/release only the count's, and n adjacent bodies are a C array. Free slots are linked through their count entries. Allocation
 * is thread-local (no lock): a thread keeps a bounded list of free slots per type, and the surplus moves to a list all threads share (see
 * gort_cache), so a slot freed on another thread finds its way back. Chunks are never returned to the system.
 * `extern` structs keep the old layout (the handle is the body, the count sits just before it) because C reads their bodies directly. */
#define GORT_CHUNK 65536u
#define GORT_CHDR 64u
#if defined(__SANITIZE_ADDRESS__)
#include <sanitizer/asan_interface.h>
#define GORT_POISON(p, n) ASAN_POISON_MEMORY_REGION((p), (n))
#define GORT_UNPOISON(p, n) ASAN_UNPOISON_MEMORY_REGION((p), (n))
#else
#define GORT_POISON(p, n) ((void)0)
#define GORT_UNPOISON(p, n) ((void)0)
#endif
/* A 64 KB-aligned chunk for typed objects or a region. Chunks are cut from 4 MB blocks: aligned_alloc puts its own bookkeeping between two aligned
 * chunks, which costs up to two more resident pages for each. The unused rest of a block is address space only, never touched; the blocks opt out
 * of transparent huge pages so that stays true. Never returned to the system. */
#define GORT_BLOCK (64 * (size_t)GORT_CHUNK)
static __attribute__((noinline)) char *gort_chunk_new(void) {
    char *c;
#if defined(__SANITIZE_ADDRESS__) || defined(GORT_LIBC_ALLOC)
    c = (char *)aligned_alloc(GORT_CHUNK, GORT_CHUNK);              /* the leak checker looks for pointers only in memory it gave out */
    if (!c) gort_trap("out of memory");
#else
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    static char *cur, *end;
    pthread_mutex_lock(&mu);
    if (cur == end) {
        char *m = (char *)mmap(NULL, GORT_BLOCK + GORT_CHUNK, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (m == MAP_FAILED) { pthread_mutex_unlock(&mu); gort_trap("out of memory"); }
        cur = (char *)(((uintptr_t)m + GORT_CHUNK - 1) & ~(uintptr_t)(GORT_CHUNK - 1)); end = cur + GORT_BLOCK;
        if (cur > m) munmap(m, (size_t)(cur - m));
        if (m + GORT_CHUNK > cur) munmap(end, (size_t)(m + GORT_CHUNK - cur));
#ifdef MADV_NOHUGEPAGE
        madvise(cur, GORT_BLOCK, MADV_NOHUGEPAGE);
#endif
    }
    c = cur; cur += GORT_CHUNK;
    pthread_mutex_unlock(&mu);
#endif
    return c;
}
/* ---- free lists ----------------------------------------------------------------------------------------------------------------------------
 * The thread that drops the last handle is often not the one that allocated: a handle passed to another worker, or a value in a shared object that
 * another worker overwrites. A freed piece goes on the freeing thread's list, and one that only frees would keep every piece while the allocating
 * thread took new memory for ever. So a thread holds at most two batches of each kind (about 64 KB each); a third goes to a list that every thread
 * takes from before carving more. A free or an allocation takes no lock: a whole batch moves at a time.
 * A free piece holds the link to the next one in its first word; the first piece of a shared batch links to the next batch in its second. */
static pthread_mutex_t gort_shared_mu = PTHREAD_MUTEX_INITIALIZER;
static void gort_shared_put(gort_shared *sh, void *batch) {
    pthread_mutex_lock(&gort_shared_mu);
    gort_link_set(batch, 1, sh->batches);
    __atomic_store_n(&sh->batches, batch, __ATOMIC_RELAXED);
    pthread_mutex_unlock(&gort_shared_mu);
}
static void gort_thread_enroll(void);                               /* runs gort_thread_exit when this thread ends */
static void gort_arena_list(gort_arena *a);
/* the first free of a kind on this thread, or a full list */
static __attribute__((noinline)) void gort_cache_slow(gort_cache *c, gort_shared *sh, int batch, gort_arena *a) {
    if (!c->limit) {                                                /* a thread may only ever free */
        c->limit = batch;
        if (a) gort_arena_list(a); else gort_thread_enroll();
        if (c->n < batch) return;
    }
    if (c->full) gort_shared_put(sh, c->full);
    c->full = c->head; c->head = NULL; c->n = 0;
}
/* One comparison, and the rest a tail call: this is inlined into the recursive release of a list, where a larger frame limits its length. */
static inline void gort_cache_put(gort_cache *c, gort_shared *sh, int batch, gort_arena *a, void *p) {
    gort_link_set(p, 0, c->head); c->head = p;
    if (__builtin_expect(++c->n >= c->limit, 0)) gort_cache_slow(c, sh, batch, a);
}
/* the list in use is empty: the spare, or a shared batch, or NULL. A batch from a thread that exited may be short; `n` is then high, which only
 * makes the next spill early. */
static __attribute__((noinline)) void *gort_cache_refill(gort_cache *c, gort_shared *sh, int batch) {
    void *p = c->full;
    if (p) c->full = NULL;
    else if (__atomic_load_n(&sh->batches, __ATOMIC_RELAXED)) {
        pthread_mutex_lock(&gort_shared_mu);
        p = sh->batches;
        if (p) __atomic_store_n(&sh->batches, gort_link(p, 1), __ATOMIC_RELAXED);
        pthread_mutex_unlock(&gort_shared_mu);
    }
    if (p) { c->head = gort_link(p, 0); c->n = batch; }
    return p;
}
static inline void *gort_cache_get(gort_cache *c, gort_shared *sh, int batch) {
    void *p = c->head;
    if (__builtin_expect(p != NULL, 1)) { c->head = gort_link(p, 0); c->n--; return p; }
    return gort_cache_refill(c, sh, batch);
}
/* a thread that exits gives everything it holds to the others */
static void gort_cache_flush(gort_cache *c, gort_shared *sh) {
    if (c->full) gort_shared_put(sh, c->full);
    if (c->head) gort_shared_put(sh, c->head);
    c->full = c->head = NULL; c->n = c->limit = 0;
}
static __thread int gort_enrolled;

static __thread gort_arena *gort_arenas;                            /* those this thread has used, for its exit */
static void gort_arena_list(gort_arena *a) {
    if (a->listed) return;
    a->listed = true; a->next = gort_arenas; gort_arenas = a;
    gort_thread_enroll();
}
#ifdef GORT_LIBC_ALLOC   /* a measurement switch (bench/alloc): every object, String, array run and array header is its own malloc and free */
static inline void *gort_anew(gort_arena *a, size_t n, size_t size) {
    gort_ctl *h = (gort_ctl *)malloc(sizeof(gort_ctl) + size);
    if (!h) gort_trap("out of memory");
    h->strong = 1; h->weak = 0; h->lock = 0;
    gort_tlc_add(1);
    return h;
}
static inline void gort_afree(gort_arena *a, void *h, void *body, size_t size) { free(h); gort_tlc_add(-1); }
static inline void *gort_abody(void *h, size_t off, size_t size) { return (gort_ctl *)h + 1; }
#else
static inline void *gort_anew(gort_arena *a, size_t n, size_t size) {
    gort_ctl *h;
    if (GORT_IN_SEC) h = gort_sec_entry(a, GORT_CHDR, n, size);
    else if (!(h = (gort_ctl *)gort_cache_get(&a->c, a->shared, a->batch))) {
        if (a->cur == a->end) {
            gort_arena_list(a);
            a->cur = gort_chunk_new() + GORT_CHDR; a->end = a->cur + n * sizeof(gort_ctl);
        }
        h = (gort_ctl *)a->cur; a->cur += sizeof(gort_ctl);
    }
    h->strong = 1; h->weak = 0; h->lock = 0;
    gort_tlc_add(1);
    GORT_SEC_COUNT(h, 1);
    return h;
}
static inline void gort_afree(gort_arena *a, void *h, void *body, size_t size) {
    gort_ctl *c = (gort_ctl *)h;
    GORT_SEC_COUNT(c, -1);
    GORT_POISON(body, size);
    gort_tlc_add(-1);
    if (gort_is_sec(c)) { gort_sec_efree(a, c, body, size); return; }
    gort_cache_put(&a->c, a->shared, a->batch, a, c);
}
static inline void *gort_abody(void *h, size_t off, size_t size) {
    uintptr_t x = (uintptr_t)h, base = x & ~(uintptr_t)(GORT_CHUNK - 1);
    return (char *)base + off + ((x - base - GORT_CHDR) / sizeof(gort_ctl)) * size;
}
#endif
/* counts on an arena handle (the handle is the count entry) */
static inline void *gort_cretain(void *h) { if (h) __atomic_fetch_add(&((gort_ctl *)h)->strong, 1, __ATOMIC_RELAXED); return h; }
static inline bool gort_crelease_last(void *h) { return __atomic_sub_fetch(&((gort_ctl *)h)->strong, 1, __ATOMIC_ACQ_REL) == 0; }
#ifdef GORT_ATOMIC_REFS
#define gort_cretain_p gort_cretain
#define gort_crelease_last_p gort_crelease_last
#else
/* ---- plain layout: a `ref` object of an ordinary struct ----
 * One thread holds every handle and there is no lock, so the count entry is a 4-byte count and nothing else:
 *     [64-byte header][N counts, 4 bytes each][padding to 16][N bodies]
 * The handle is the address of the count, as above, but it has its own C type (G_T_h_p): the compiler knows at every use which layout it has.
 * A free slot is linked through its body, so bodies are at least 16 bytes apart and 8-byte aligned (GORT_PSTRIDE); `gort_cache` holds bodies.
 * A count that reaches GORT_PCOUNT_MAX stays there: the object is never freed (and a warning says so), since a wrapped count would free it in use. */
#ifndef GORT_PCOUNT_MAX
#define GORT_PCOUNT_MAX UINT32_MAX
#endif
#define GORT_PSTRIDE(size) ((size) < 16 ? (size_t)16 : ((size_t)(size) + 7) & ~(size_t)7)
#define GORT_PSTRIDE_A(size, align) ((GORT_PSTRIDE(size) + (align) - 1) & ~((size_t)(align) - 1))
#define GORT_PN(stride) ((GORT_CHUNK - GORT_CHDR - 12) / (sizeof(gort_pcount) + (stride)))
#define GORT_POFF(n) ((GORT_CHDR + (n) * sizeof(gort_pcount) + 15) & ~(size_t)15)
static __attribute__((noinline, cold)) void gort_pcount_stick(gort_pcount *c) {
    static int warned;
    *c = GORT_PCOUNT_MAX;
    if (!__atomic_exchange_n(&warned, 1, __ATOMIC_RELAXED))
        fprintf(stderr, "gort: warning: an object reached %lu refs, the most a `ref` object can count: it will never be freed\n", (unsigned long)GORT_PCOUNT_MAX);
}
static inline void *gort_cretain_p(void *h) {
    if (h) {
        gort_pcount *c = (gort_pcount *)h, n = *c;
        if (__builtin_expect(n >= GORT_PCOUNT_MAX - 1, 0)) gort_pcount_stick(c); else *c = n + 1;
    }
    return h;
}
static inline bool gort_crelease_last_p(void *h) {
    gort_pcount *c = (gort_pcount *)h, n = *c;
    if (__builtin_expect(n == GORT_PCOUNT_MAX, 0)) return false;
    *c = n - 1;
    return n == 1;
}
#ifdef GORT_LIBC_ALLOC
static inline void *gort_pbody(void *h, size_t off, size_t stride) { return (char *)h + 16; }
static inline void *gort_pnew(gort_arena *a, size_t n, size_t off, size_t stride, size_t size, void **body) {
    gort_pcount *h = (gort_pcount *)malloc(16 + size);
    if (!h) gort_trap("out of memory");
    *h = 1; *body = (char *)h + 16;
    gort_tlc_add(1);
    return h;
}
static inline void gort_pfree(gort_arena *a, void *h, void *body, size_t size) { free(h); gort_tlc_add(-1); }
#else
static inline void *gort_pbody(void *h, size_t off, size_t stride) {
    uintptr_t x = (uintptr_t)h, base = x & ~(uintptr_t)(GORT_CHUNK - 1);
    return (char *)base + off + ((x - base - GORT_CHDR) / sizeof(gort_pcount)) * stride;
}
/* a new object: its handle, and its body (not zeroed) in `*body` */
static inline void *gort_pnew(gort_arena *a, size_t n, size_t off, size_t stride, size_t size, void **body) {
    gort_pcount *h; char *b;
    if (GORT_IN_SEC) { h = gort_sec_pentry(a, GORT_CHDR, n, off, stride); b = (char *)gort_pbody(h, off, stride); }
    else if ((b = (char *)gort_cache_get(&a->c, a->shared, a->batch))) {
        char *c = (char *)((uintptr_t)b & ~(uintptr_t)(GORT_CHUNK - 1));
        h = (gort_pcount *)(c + GORT_CHDR) + (size_t)(b - c - off) / stride;
    } else {
        if (a->cur == a->end) {
            gort_arena_list(a);
            a->cur = gort_chunk_new() + GORT_CHDR; a->end = a->cur + n * sizeof(gort_pcount);
        }
        h = (gort_pcount *)a->cur; a->cur += sizeof(gort_pcount);
        b = (char *)gort_pbody(h, off, stride);
    }
    GORT_UNPOISON(b, size);
    *h = 1; *body = b;
    gort_tlc_add(1);
    GORT_SEC_COUNT(h, 1);
    return h;
}
static inline void gort_pfree(gort_arena *a, void *h, void *body, size_t size) {
    GORT_SEC_COUNT(h, -1);
    gort_tlc_add(-1);
    GORT_POISON(body, size);
    if (gort_is_sec(h)) { gort_sec_pefree(a, h, body); return; }
    gort_cache_put(&a->c, a->shared, a->batch, a, body);
}
#endif
#endif

/* ---- String: immutable bytes, counted. A literal is permanent: its count is never touched. ---- */
/* ---- size-class pool for string data and array runs ----
 * Blocks of 32 B, 64 B, ... 16 KB (ten power-of-two classes) come from thread-local free lists, carved from 64 KB chunks that are never returned.
 * The caller says how big the block was when it frees it, so a block carries no header: a string knows its length, an array its `cap * esize`.
 * A block freed on another thread joins that thread's list. Anything over 16 KB is a plain malloc. */
#define GORT_PC_N 10
#define GORT_PC_BATCH(c) (65536 >> ((c) + 5))
static __thread gort_cache gort_pc_free[GORT_PC_N];
static __thread char *gort_pc_cur[GORT_PC_N], *gort_pc_end[GORT_PC_N];
static gort_shared gort_pc_shared[GORT_PC_N];
static inline int gort_pc_class(size_t n) {
    if (n <= 32) return 0;
    if (n > ((size_t)32 << (GORT_PC_N - 1))) return -1;
    return 64 - __builtin_clzll((unsigned long long)(n - 1)) - 5;
}
static void *gort_pool_alloc(size_t n) {       /* n > 0; the block is not zeroed */
#ifdef GORT_LIBC_ALLOC
    { void *m = malloc(n); if (!m) gort_trap("out of memory"); return m; }
#endif
    if (GORT_IN_SEC) return gort_sec_pool_alloc(n);
    int c = gort_pc_class(n);
    if (c < 0) {
        void *p = malloc(n);
        if (!p) gort_trap("out of memory");
        return p;
    }
    size_t sz = (size_t)32 << c;
    void *p = gort_cache_get(&gort_pc_free[c], &gort_pc_shared[c], GORT_PC_BATCH(c));
    if (p) { GORT_UNPOISON(p, sz); return p; }
    if (!gort_enrolled) gort_thread_enroll();
    if (gort_pc_cur[c] + sz > gort_pc_end[c]) {
        char *ch = (char *)malloc(65536);
        if (!ch) gort_trap("out of memory");
        gort_pc_cur[c] = ch; gort_pc_end[c] = ch + (65536 / sz) * sz;
    }
    p = gort_pc_cur[c]; gort_pc_cur[c] += sz;
    return p;
}
static inline void gort_pool_free(void *p, size_t n) {   /* n is the size it was allocated with */
#ifdef GORT_LIBC_ALLOC
    free(p); return;
#endif
    if (!p) return;
    if (gort_is_sec(p)) { gort_sec_pool_free(p, n); return; }
    int c = gort_pc_class(n);
    if (c < 0) { free(p); return; }
    GORT_POISON((char *)p + 2 * sizeof(void *), ((size_t)32 << c) - 2 * sizeof(void *));
    gort_cache_put(&gort_pc_free[c], &gort_pc_shared[c], GORT_PC_BATCH(c), NULL, p);
}

typedef struct gort_str { size_t strong; size_t len; const uint8_t *data; bool perm; } gort_str;

/* A String is shared freely between threads, so its count is atomic, except in a private arena: nothing made in an arena block can leave it, and the
 * compiler refuses a block that spawns, calls a function value or gives C something to keep, directly or through a callee (src/secure.rs). So only
 * the vthread in the block ever holds a handle to such a String, and a vthread that parks does not run in two places. */
static inline gort_str *gort_str_retain(gort_str *s) {
    if (s->perm || gort_is_stack(s)) return s;
    if (gort_is_sec(s)) s->strong++; else __atomic_fetch_add(&s->strong, 1, __ATOMIC_RELAXED);
    return s;
}
static inline void gort_str_release(gort_str *s) {
    if (s->perm || gort_is_stack(s)) return;                       /* a stack arena's: nothing to count, the block takes it */
    if ((gort_is_sec(s) ? --s->strong : __atomic_sub_fetch(&s->strong, 1, __ATOMIC_ACQ_REL)) == 0) { GORT_SEC_COUNT(s, -1); gort_pool_free(s, sizeof(gort_str) + s->len + 1); gort_tlc_add(-1); }
}
static gort_str *gort_str_make(const uint8_t *data, size_t len) {
    gort_str *s = (gort_str *)gort_pool_alloc(sizeof(gort_str) + len + 1);
    uint8_t *d = (uint8_t *)(s + 1);
    if (len) memcpy(d, data, len);
    d[len] = 0;
    s->strong = 1; s->len = len; s->data = d; s->perm = false;
    gort_tlc_add(1);
    GORT_SEC_COUNT(s, 1);
    return s;
}
static gort_str *gort_str_concat(const gort_str *a, const gort_str *b) {
    gort_str *s = (gort_str *)gort_pool_alloc(sizeof(gort_str) + a->len + b->len + 1);
    uint8_t *d = (uint8_t *)(s + 1);
    if (a->len) memcpy(d, a->data, a->len);
    if (b->len) memcpy(d + a->len, b->data, b->len);
    d[a->len + b->len] = 0;
    s->strong = 1; s->len = a->len + b->len; s->data = d; s->perm = false;
    gort_tlc_add(1);
    GORT_SEC_COUNT(s, 1);
    return s;
}
static inline bool gort_str_eq(const gort_str *a, const gort_str *b) {
    return a->len == b->len && (a->len == 0 || memcmp(a->data, b->data, a->len) == 0);
}
/* decimal digits by hand: snprintf was about a third of the time of a request that formats numbers */
static gort_str *gort_str_from_dec(unsigned long long u, bool neg) {
    char b[24], *e = b + sizeof b, *p = e;
    do *--p = (char)('0' + u % 10); while (u /= 10);
    if (neg) *--p = '-';
    return gort_str_make((const uint8_t *)p, (size_t)(e - p));
}
static gort_str *gort_str_from_i(long long v) { return gort_str_from_dec(v < 0 ? 0 - (unsigned long long)v : (unsigned long long)v, v < 0); }
static gort_str *gort_str_from_u(unsigned long long v) { return gort_str_from_dec(v, false); }
static gort_str *gort_str_from_f(double v) { char b[40]; int n = snprintf(b, sizeof b, "%g", v); return gort_str_make((const uint8_t *)b, (size_t)n); }
static gort_str *gort_str_from_b(bool v) { return gort_str_make((const uint8_t *)(v ? "true" : "false"), v ? 4 : 5); }

/* ---- Array<T> (slice 0: scalar elements, fixed length): the control block is separate from the element run ---- */
/* a view (slice) has `parent`: the array whose run it shares; it counts the parent, never the run */
/* ---- regions (D20) ----
 * A `region { }` block makes a region: 64 KB-aligned chunks of bodies, bump allocation, no per-object count or header (a handle to a `region struct`
 * is the body address). The region keeps ONE count, of the holds that are not fields of a region struct (locals, results, the block itself); the
 * hold that takes it to 0 gives every chunk back at once, with no walk over the objects. Fields of a region struct are uncounted. A region and its
 * handles belong to one thread. The chunk header is found by masking the address, which is why chunks are aligned. */
typedef struct gort_region gort_region;
typedef struct gort_rchunk { gort_region *rg; struct gort_rchunk *next; } gort_rchunk;
struct gort_region { size_t count; char *cur, *end; gort_rchunk *head, *tail; gort_region *nextfree; };
static __thread gort_rchunk *gort_rg_chunks;      /* chunks of freed regions, ready for the next one */
static __thread gort_region *gort_rg_pool;
static __thread gort_region *gort_rg_cur;         /* the region `new` of a region struct allocates in: the innermost `region { }` of the running vthread */
#define GORT_RCHUNK(p) ((gort_rchunk *)((uintptr_t)(p) & ~(uintptr_t)(GORT_CHUNK - 1)))
#define GORT_RPAYLOAD (GORT_CHUNK - sizeof(gort_rchunk))

/* "current" is per vthread: the scheduler (rt/posix.c) swaps it in before it resumes one and takes it back when the vthread parks or ends */
void *gort_rt_region_swap(void *r) { void *old = gort_rg_cur; gort_rg_cur = (gort_region *)r; return old; }
static gort_region *gort_rg_enter(gort_region **saved) {
    gort_region *r = gort_rg_pool;
    if (r) gort_rg_pool = r->nextfree; else { r = (gort_region *)malloc(sizeof *r); if (!r) gort_trap("out of memory"); }
    r->count = 1;                                  /* the block's own hold: the region cannot die while the block runs */
    r->cur = r->end = NULL; r->head = r->tail = NULL;
    gort_tlc_add(1);
    *saved = gort_rg_cur; gort_rg_cur = r;
    return r;
}
static void gort_rg_free(gort_region *r) {
#ifdef GORT_SECURED
    if (r->head && gort_is_sec(r->head)) {
        for (gort_rchunk *c = r->head, *next; c; c = next) {
            next = c->next;
            gort_sec *s = gort_sec_owner[gort_sec_unit_of(c)];
            if (c == r->tail) gort_sec_high[gort_sec_unit_of(c)] = (uint32_t)(r->cur - (char *)c);   /* the others are full */
            if (s == gort_sec_cur) gort_sec_release_units(s, c);
        }
    }
#endif
    if (r->head && !gort_is_sec(r->head)) {
        for (gort_rchunk *c = r->head; c; c = c->next) GORT_POISON((char *)c + sizeof(gort_rchunk), GORT_RPAYLOAD);
        r->tail->next = gort_rg_chunks; gort_rg_chunks = r->head;            /* O(1): the whole chunk list goes back at once */
    }
    r->nextfree = gort_rg_pool; gort_rg_pool = r;
    gort_tlc_add(-1);
}
static inline void gort_rg_release(void *p) {
    if (!p) return;
    gort_region *r = GORT_RCHUNK(p)->rg;
    if (--r->count == 0) gort_rg_free(r);
}
static inline void *gort_rg_hold(void *p) {
    if (p) GORT_RCHUNK(p)->rg->count++;
    return p;
}
/* the end of a `region { }` block: back to the enclosing region, and the block's hold goes */
static inline void gort_rg_leave(gort_region *r, gort_region *saved) {
    gort_rg_cur = saved;
    if (--r->count == 0) gort_rg_free(r);
}
/* a new object of `size` bytes (a multiple of its alignment, at most 16): zeroed, with one hold on its region */
static void *gort_rg_new_obj(size_t size) {
    gort_region *r = gort_rg_cur;
    if (!r) gort_trap("new of a region struct outside a `region { }` block");
    if (size > GORT_RPAYLOAD) gort_trap("a region struct is larger than a region chunk");
    size = (size + 15) & ~(size_t)15;
    if (r->cur == NULL || r->cur + size > r->end) {
        gort_rchunk *c = gort_rg_chunks;
#ifdef GORT_SECURED
        if (gort_sec_cur) c = (gort_rchunk *)gort_sec_units(gort_sec_cur, 1);
        else
#endif
        if (c) gort_rg_chunks = c->next;
        else c = (gort_rchunk *)gort_chunk_new();
        c->rg = r; c->next = NULL;
        if (r->tail) r->tail->next = c; else r->head = c;
        r->tail = c;
        r->cur = (char *)c + sizeof(gort_rchunk); r->end = (char *)c + GORT_CHUNK;
    }
    void *p = r->cur; r->cur += size;
    GORT_UNPOISON(p, size);
    memset(p, 0, size);
    r->count++;
    return p;
}
/* a store of a ref into a field of a region struct: both objects must be in the same region, since the field is not counted */
static inline void gort_rg_chk(const void *owner, const void *v) {
    if (v && GORT_RCHUNK(owner)->rg != GORT_RCHUNK(v)->rg) gort_trap("a region struct field was given a ref into another region");
}

#ifdef GORT_SECURED
/* ---- rewinding a stack arena: a loop whose iterations keep nothing outside themselves (proven by the compiler) starts each one where the
 * loop began. The mark is taken before the loop and rewound to at the top of every iteration; leaving the loop just leaves it. ------------ */
typedef struct { gort_sec *s; size_t nruns, ntyped, pinned; char *cur, *end; char *tcur[GORT_SEC_INLINE], *tend[GORT_SEC_INLINE]; } gort_mark;
static inline void gort_mark_take(gort_mark *m) {
    gort_sec *s = gort_sec_cur;
    m->s = NULL; m->cur = m->end = NULL;
    if (!s || !s->stack || s->ntyped > GORT_SEC_INLINE) return;
    m->s = s; m->nruns = s->nruns; m->ntyped = s->ntyped; m->pinned = s->pinned; m->cur = s->cur; m->end = s->end;
    for (size_t i = 0; i < s->ntyped; i++) { m->tcur[i] = s->typed[i].cur; m->tend[i] = s->typed[i].end; }
}
static void gort_mark_back(gort_mark *m) {
    gort_sec *s = m->s;
    /* a region open around the loop may have taken a chunk in the iteration, and still holds it */
    if (s != gort_sec_cur || gort_rg_cur || s->pinned != m->pinned) return;
    gort_sec_mark(s);                                              /* a wipe still has to reach what is rewound over */
    for (size_t i = 0; i < s->ntyped; i++) {
        gort_sec_typed *t = &s->typed[i];
        if (i < m->ntyped && m->tcur[i] && m->tend[i] == t->end) { if (t->cur > t->high) t->high = t->cur; t->cur = m->tcur[i]; }
        else if (i < m->ntyped && m->tcur[i]) { t->cur = m->tcur[i]; t->end = m->tend[i]; t->high = t->end; }  /* that chunk was filled */
        else if (t->cur) { if (t->cur > t->high) t->high = t->cur; t->cur = t->end - t->n * t->esz; } /* new since the mark: empty it */
    }
    if (m->cur && m->end == s->end) { GORT_SEC_POISON(m->cur, (size_t)(s->cur - m->cur)); s->cur = m->cur; }
    else if (m->cur) { s->cur = m->cur; s->end = m->end; }
    else if (s->cur) { GORT_SEC_POISON(s->end - GORT_SEC_UNIT, (size_t)(s->cur - (s->end - GORT_SEC_UNIT))); s->cur = s->end - GORT_SEC_UNIT; }
    /* give back the units taken since, but not the ones still open (a chunk that was new in the first iteration serves the next) */
    size_t kept = m->nruns;
    for (size_t i = m->nruns; i < s->nruns; i++) {
        gort_sec_run r = s->runs[i];
        size_t u = r.first;
        bool open = s->cur && u == gort_sec_unit_of(s->end - GORT_SEC_UNIT);
        for (size_t k = 0; k < s->ntyped && !open; k++) open = s->typed[k].cur && u == gort_sec_unit_of(s->typed[k].end - 1);
        if (open) s->runs[kept++] = r; else gort_sec_drop_run(s, r);
    }
    s->nruns = kept;
}
static inline void gort_mark_rewind(gort_mark *m) {
    gort_sec *s = m->s;
    if (!s) return;
    /* no unit and no type since the mark: every chunk is the one it was, so only the pointers into them move back */
    if (__builtin_expect(s == gort_sec_cur && !gort_rg_cur && s->pinned == m->pinned && s->nruns == m->nruns && s->ntyped == m->ntyped && !s->wipe, 1)) {
        for (size_t i = 0; i < m->ntyped; i++) s->typed[i].cur = m->tcur[i];
        if (m->cur) { GORT_SEC_POISON(m->cur, (size_t)(s->cur - m->cur)); s->cur = m->cur; }
        return;
    }
    gort_mark_back(m);
    gort_mark_take(m);       /* a chunk that was new is kept: from here on it is part of the mark, so the next rewind is short */
}
/* `secured { }` and `heap { }`. The current region is set aside too: an object made in a region from outside would not be in the arena. */
typedef struct { gort_sec s; gort_sec *outer; gort_region *region; } gort_secblock;
static inline void gort_sec_enter(gort_secblock *b, int kind) {
    gort_sec *s = &b->s;
    memset(s, 0, offsetof(gort_sec, runs0));
    s->up = gort_sec_cur;
    s->wipe = kind == GORT_ARENA_SECURED || (s->up && s->up->wipe);
    s->stack = kind == GORT_ARENA_STACK;
    s->runs = s->runs0; s->cruns = GORT_SEC_INLINE; s->typed = s->typed0; s->ctyped = GORT_SEC_INLINE;
    b->outer = gort_sec_cur; b->region = gort_rg_cur;
    gort_sec_cur = s; gort_rg_cur = NULL;
}
static inline void gort_sec_leave(gort_secblock *b) {
    gort_sec_cur = b->outer; gort_rg_cur = b->region;
    if (b->s.stack) { gort_tlc_add(-b->s.live); b->s.live = 0; }   /* its Strings were never released */
    gort_sec_end(&b->s);
}
/* leaving a block whose objects were not dropped one by one (all of them were its own): the leak count forgets them here */
static inline void gort_sec_leave_bulk(gort_secblock *b) {
    if (!b->s.stack) gort_tlc_add(-b->s.live);
    gort_sec_leave(b);
}
#endif

typedef struct gort_arr { size_t strong; size_t len; size_t cap; void *data; struct gort_arr *parent; size_t esize; void (*edrop)(void *); } gort_arr;

/* An array header sits after a gort_ctl, so the object lock (`sync (reads xs)`) works on it like on a struct. A view locks its root. */
/* Array headers (and the headers of every slice `a[i..j]`) are fixed-size: `[gort_ctl | gort_arr]` slots from a thread-local free list, carved from
 * 64 KB chunks that are never returned. The slot keeps the old layout (the pointer is the header, the count entry sits just before it). A slot freed by
 * another thread comes back through the shared list (see gort_cache). The element run is separate (its size varies). */
#define GORT_ASLOT (sizeof(gort_ctl) + sizeof(gort_arr))
static __thread char *gort_as_cur, *gort_as_end;
#define GORT_AS_BATCH ((int)(65536 / GORT_ASLOT))
static __thread gort_cache gort_as_free;
static gort_shared gort_as_shared;
static gort_arr *gort_arr_alloc(void) {
    char *s;
#ifdef GORT_LIBC_ALLOC
    s = (char *)calloc(1, GORT_ASLOT); if (!s) gort_trap("out of memory"); return (gort_arr *)(s + sizeof(gort_ctl));
#endif
#ifdef GORT_SECURED
    if (GORT_IN_SEC) {
        s = (char *)gort_sec_cur->as_free;
        if (s) { GORT_SEC_UNPOISON(s, GORT_ASLOT); gort_sec_cur->as_free = *(void **)s; memset(s, 0, GORT_ASLOT); }
        else s = (char *)gort_sec_alloc(GORT_ASLOT);
        return (gort_arr *)(s + sizeof(gort_ctl));
    }
#endif
    s = (char *)gort_cache_get(&gort_as_free, &gort_as_shared, GORT_AS_BATCH);
    if (s) GORT_UNPOISON(s, GORT_ASLOT);
    else {
        if (!gort_enrolled) gort_thread_enroll();
        if (gort_as_cur + GORT_ASLOT > gort_as_end) {
            gort_as_cur = (char *)malloc(65536);
            if (!gort_as_cur) gort_trap("out of memory");
            gort_as_end = gort_as_cur + (65536 / GORT_ASLOT) * GORT_ASLOT;
        }
        s = gort_as_cur; gort_as_cur += GORT_ASLOT;
    }
    memset(s, 0, GORT_ASLOT);
    return (gort_arr *)(s + sizeof(gort_ctl));
}
static inline void gort_arr_slot_free(gort_arr *a) {
    char *s = (char *)GORT_CTL(a);
#ifdef GORT_LIBC_ALLOC
    free(s); return;
#endif
#ifdef GORT_SECURED
    if (gort_is_sec(s)) {
        gort_sec *o = gort_sec_owner[gort_sec_unit_of(s)];
        if (o != gort_sec_cur) return;
        if (o->stack) return;
        *(void **)s = o->as_free; o->as_free = s;
        GORT_SEC_POISON(s + sizeof(void *), GORT_ASLOT - sizeof(void *));
        return;
    }
#endif
    GORT_POISON(s + 2 * sizeof(void *), GORT_ASLOT - 2 * sizeof(void *));
    gort_cache_put(&gort_as_free, &gort_as_shared, GORT_AS_BATCH, NULL, s);
}
static void gort_thread_exit(void *unused) {
    (void)unused;
    for (int c = 0; c < GORT_PC_N; c++) {                            /* with the unused rest of its chunks */
        size_t sz = (size_t)32 << c;
        for (char *p = gort_pc_cur[c]; p && p + sz <= gort_pc_end[c]; p += sz) gort_cache_put(&gort_pc_free[c], &gort_pc_shared[c], GORT_PC_BATCH(c), NULL, p);
        gort_pc_cur[c] = gort_pc_end[c] = NULL;
        gort_cache_flush(&gort_pc_free[c], &gort_pc_shared[c]);
    }
    for (; gort_as_cur && gort_as_cur + GORT_ASLOT <= gort_as_end; gort_as_cur += GORT_ASLOT) gort_cache_put(&gort_as_free, &gort_as_shared, GORT_AS_BATCH, NULL, gort_as_cur);
    gort_cache_flush(&gort_as_free, &gort_as_shared);
    for (gort_arena *a = gort_arenas; a; a = a->next) {
#ifndef GORT_ATOMIC_REFS
        if (a->stride) for (; a->cur != a->end; a->cur += sizeof(gort_pcount)) gort_cache_put(&a->c, a->shared, a->batch, a, gort_pbody(a->cur, a->off, a->stride));
        else
#endif
        for (; a->cur != a->end; a->cur += sizeof(gort_ctl)) gort_cache_put(&a->c, a->shared, a->batch, a, a->cur);
        gort_cache_flush(&a->c, a->shared);
        a->listed = false;
    }
    gort_arenas = NULL;
    gort_enrolled = 0;
}
static pthread_key_t gort_thread_key;
static pthread_once_t gort_thread_once = PTHREAD_ONCE_INIT;
static void gort_thread_key_init(void) { pthread_key_create(&gort_thread_key, gort_thread_exit); }
static void gort_thread_enroll(void) {
    if (gort_enrolled) return;
    pthread_once(&gort_thread_once, gort_thread_key_init);
    pthread_setspecific(gort_thread_key, (void *)1);
    gort_enrolled = 1;
}
static inline void *gort_arr_lockobj(gort_arr *a) { return GORT_CTL(a->parent ? (void *)a->parent : (void *)a); }   /* the lock functions take the count entry */
static gort_arr *gort_arr_new(size_t esize, size_t len) {
    gort_arr *a = gort_arr_alloc();
    if (len) {
        if (len > SIZE_MAX / esize) gort_trap("out of memory");
        a->data = gort_pool_alloc(len * esize);
        memset(a->data, 0, len * esize);
    }
    a->strong = 1; a->len = len; a->cap = len; a->esize = esize;
    gort_tlc_add(1);
    GORT_SEC_COUNT(a, 1);
    return a;
}
/* elements that hold counts (an array of optional handles): `edrop` releases one element */
static gort_arr *gort_arr_new_d(size_t esize, size_t len, void (*edrop)(void *)) {
    gort_arr *a = gort_arr_new(esize, len);
    a->edrop = edrop;
    return a;
}
/* a copy of an array of optional handles: every element gets a count of its own */
static gort_arr *gort_arr_copy_h(gort_arr *a, void *(*retain)(void *)) {
    gort_arr *t = gort_arr_new(a->esize, a->len);
    t->edrop = (a->parent ? a->parent : a)->edrop;
    void **d = (void **)t->data, **s = (void **)a->data;
    for (size_t i = 0; i < a->len; i++) d[i] = s[i] ? retain(s[i]) : NULL;
    return t;
}
static inline gort_arr *gort_arr_retain(gort_arr *a) { __atomic_fetch_add(&a->strong, 1, __ATOMIC_RELAXED); return a; }
/* an unshared array (`Array<T>`, `ref`): one thread holds every handle, so no atomic count. A view of an unshared array is unshared. */
#ifdef GORT_ATOMIC_REFS
#define gort_arr_retain_p gort_arr_retain
#define gort_arr_release_p gort_arr_release
#else
static inline gort_arr *gort_arr_retain_p(gort_arr *a) { a->strong++; return a; }
static inline void gort_arr_release_p(gort_arr *a) {
    if (--a->strong == 0) {
        if (a->parent) gort_arr_release_p(a->parent);
        else {
            if (a->edrop) for (size_t i = 0; i < a->cap; i++) a->edrop((char *)a->data + i * a->esize);
            gort_pool_free(a->data, a->cap * a->esize);
        }
        GORT_SEC_COUNT(a, -1); gort_arr_slot_free(a); gort_tlc_add(-1);
    }
}
#endif
static inline void gort_arr_release(gort_arr *a) {
    if (__atomic_sub_fetch(&a->strong, 1, __ATOMIC_ACQ_REL) == 0) {
        if (a->parent) gort_arr_release(a->parent);
        else {
            if (a->edrop) for (size_t i = 0; i < a->cap; i++) a->edrop((char *)a->data + i * a->esize);
            gort_pool_free(a->data, a->cap * a->esize);
        }
        GORT_SEC_COUNT(a, -1); gort_arr_slot_free(a); gort_tlc_add(-1);
    }
}
static gort_arr *gort_arr_slice(gort_arr *a, size_t esize, size_t lo, size_t hi) {
    if (lo > hi || hi > a->cap) gort_trap("slice out of range");
    gort_arr *v = gort_arr_alloc();
    gort_arr *root = a->parent ? a->parent : a;
    v->strong = 1; v->len = v->cap = hi - lo; v->data = (char *)a->data + lo * esize; v->parent = gort_arr_retain(root); v->esize = esize;
    gort_tlc_add(1);
    GORT_SEC_COUNT(v, 1);
    return v;
}
/* growable arrays: the run is replaced by one twice as long (the first growth is to 256); nothing may be viewing it */
static void gort_arr_grow(gort_arr *a) {
    if (a->parent || a->strong > 1) gort_trap("grow while the array is shared or viewed");
    size_t n = a->cap ? a->cap * 2 : 256;
    void *d = gort_pool_alloc(n * a->esize);
    if (a->cap) memcpy(d, a->data, a->cap * a->esize);
    memset((char *)d + a->cap * a->esize, 0, (n - a->cap) * a->esize);
    gort_pool_free(a->data, a->cap * a->esize);
    a->data = d; a->cap = n;
}
/* appends n scalar elements after the used length, growing the run as needed (not while shared or viewed) */
static void gort_arr_append(gort_arr *a, const void *src, size_t n) {
    if (a->parent || a->strong > 1) gort_trap("append while the array is shared or viewed");
    while (a->len + n > a->cap) gort_arr_grow(a);
    if (n) memcpy((char *)a->data + a->len * a->esize, src, n * a->esize);
    a->len += n;
}
/* appends one element of `size` bytes (the array's element size, a constant where this is called): inline while there is room, so that the copy is
 * one store and not a call to memcpy */
static inline __attribute__((always_inline)) void gort_arr_append1(gort_arr *a, const void *src, size_t size) {
    size_t n = a->len;
    if (__builtin_expect(n < a->cap && !a->parent && a->strong == 1, 1)) {
        memcpy((char *)a->data + n * size, src, size);
        a->len = n + 1;
    } else gort_arr_append(a, src, 1);
}
static void gort_arr_move(gort_arr *a, size_t lo, size_t hi, size_t to) {
    if (lo > hi || hi > a->cap || to > a->cap - (hi - lo)) gort_trap("moveWithin out of range");
    memmove((char *)a->data + to * a->esize, (char *)a->data + lo * a->esize, (hi - lo) * a->esize);
}

/* An extern function sees an array as a raw pointer and a length, and gives one back as a `gort_xarr`. What it returns is either (part of) an
 * array it was given, which is then that same array (or a view of it), or memory it allocated with malloc, which is copied into a new array and
 * freed. `args` are the handles that were passed. */
typedef struct { void *p; size_t n; } gort_xarr;
static gort_arr *gort_arr_from_c(gort_xarr r, size_t esize, gort_arr **args, size_t nargs) {
    if (!r.p) {
        if (r.n) gort_trap("extern returned a null array with a length");
        return gort_arr_new(esize, 0);
    }
    for (size_t i = 0; i < nargs; i++) {
        gort_arr *a = args[i];
        char *d = (char *)a->data;
        if (!d || (char *)r.p < d || (char *)r.p > d + a->cap * esize) continue;
        size_t off = (size_t)((char *)r.p - d);
        if (off % esize) gort_trap("extern returned a pointer into an argument array that is not an element boundary");
        size_t lo = off / esize;
        if (lo + r.n > a->cap) gort_trap("extern returned an array that runs past its argument");
        if (lo == 0 && r.n == a->len) return gort_arr_retain(a);
        return gort_arr_slice(a, esize, lo, lo + r.n);
    }
    gort_arr *v = gort_arr_new(esize, r.n);
    if (r.n) memcpy(v->data, r.p, r.n * esize);
#ifdef GORT_SECURED
    if (gort_sec_cur && gort_sec_cur->wipe) gort_sec_zero(r.p, r.n * esize);      /* C's own copy */
#endif
    free(r.p);
    return v;
}

/* ---- json.parse<T>: a small strict parser; the compiler writes one decoder per struct on top of these ---- */
typedef struct { const uint8_t *s, *p, *end; long depth, maxdepth, maxstr; char err[96]; } gort_jp;
static int gort_jp_fail(gort_jp *j, const char *m) {
    if (!j->err[0]) snprintf(j->err, sizeof j->err, "%.60s at byte %ld", m, (long)(j->p - j->s));
    return 1;
}
static void gort_jp_init(gort_jp *j, const gort_arr *a, long maxdepth, long maxstr) {
    j->s = j->p = (const uint8_t *)a->data; j->end = j->p + a->len; j->depth = 0; j->maxdepth = maxdepth; j->maxstr = maxstr; j->err[0] = 0;
}
static void gort_jp_ws(gort_jp *j) { while (j->p < j->end && (*j->p == ' ' || *j->p == '\t' || *j->p == '\n' || *j->p == '\r')) j->p++; }
static int gort_jp_peek(gort_jp *j) { gort_jp_ws(j); return j->p < j->end ? *j->p : -1; }
static int gort_jp_expect(gort_jp *j, char c) {
    gort_jp_ws(j);
    if (j->p < j->end && *j->p == (uint8_t)c) { j->p++; return 0; }
    char m[24]; snprintf(m, sizeof m, "expected '%c'", c); return gort_jp_fail(j, m);
}
static int gort_jp_end(gort_jp *j) { gort_jp_ws(j); return j->p == j->end ? 0 : gort_jp_fail(j, "unexpected text after the value"); }
static int gort_jp_isnull(gort_jp *j) {
    gort_jp_ws(j);
    if (j->end - j->p >= 4 && !memcmp(j->p, "null", 4)) { j->p += 4; return 1; }
    return 0;
}
static int gort_jp_num_tok(gort_jp *j, const uint8_t **a, size_t *n) {
    gort_jp_ws(j);
    const uint8_t *q = j->p;
    while (q < j->end && ((*q >= '0' && *q <= '9') || *q == '-' || *q == '+' || *q == '.' || *q == 'e' || *q == 'E')) q++;
    if (q == j->p) return gort_jp_fail(j, "expected a number");
    *a = j->p; *n = (size_t)(q - j->p); j->p = q; return 0;
}
static int gort_jp_int(gort_jp *j, int64_t *out, int64_t lo, int64_t hi) {
    const uint8_t *a; size_t n; if (gort_jp_num_tok(j, &a, &n)) return 1;
    size_t i = 0; int neg = 0; if (a[0] == '-') { neg = 1; i = 1; }
    if (i == n) return gort_jp_fail(j, "bad number");
    int64_t v = 0;
    for (; i < n; i++) {
        if (a[i] < '0' || a[i] > '9') return gort_jp_fail(j, "expected an integer");
        if (__builtin_mul_overflow(v, 10, &v) || __builtin_sub_overflow(v, a[i] - '0', &v)) return gort_jp_fail(j, "integer out of range");
    }
    if (!neg) { if (v == INT64_MIN) return gort_jp_fail(j, "integer out of range"); v = -v; }
    if (v < lo || v > hi) return gort_jp_fail(j, "integer out of range");
    *out = v; return 0;
}
static int gort_jp_uint(gort_jp *j, uint64_t *out, uint64_t hi) {
    const uint8_t *a; size_t n; if (gort_jp_num_tok(j, &a, &n)) return 1;
    uint64_t v = 0;
    for (size_t i = 0; i < n; i++) {
        if (a[i] < '0' || a[i] > '9') return gort_jp_fail(j, "expected an unsigned integer");
        if (__builtin_mul_overflow(v, (uint64_t)10, &v) || __builtin_add_overflow(v, (uint64_t)(a[i] - '0'), &v)) return gort_jp_fail(j, "integer out of range");
    }
    if (v > hi) return gort_jp_fail(j, "integer out of range");
    *out = v; return 0;
}
static int gort_jp_f64(gort_jp *j, double *out) {
    const uint8_t *a; size_t n; if (gort_jp_num_tok(j, &a, &n)) return 1;
    char b[64]; if (n >= sizeof b) return gort_jp_fail(j, "number too long");
    memcpy(b, a, n); b[n] = 0; char *e; *out = strtod(b, &e);
    return *e ? gort_jp_fail(j, "bad number") : 0;
}
static int gort_jp_bool(gort_jp *j, bool *out) {
    gort_jp_ws(j);
    if (j->end - j->p >= 4 && !memcmp(j->p, "true", 4)) { j->p += 4; *out = true; return 0; }
    if (j->end - j->p >= 5 && !memcmp(j->p, "false", 5)) { j->p += 5; *out = false; return 0; }
    return gort_jp_fail(j, "expected true or false");
}
static int gort_jp_hex4(gort_jp *j, unsigned *u) {
    if (j->end - j->p < 4) return gort_jp_fail(j, "bad \\u escape");
    unsigned v = 0;
    for (int i = 0; i < 4; i++) { int c = j->p[i]; v <<= 4;
        if (c >= '0' && c <= '9') v |= c - '0'; else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10; else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10; else return gort_jp_fail(j, "bad \\u escape"); }
    j->p += 4; *u = v; return 0;
}
static int gort_jp_str(gort_jp *j, gort_str **out) {
    if (gort_jp_expect(j, '"')) return 1;
    {   /* fast path: no escape and no control byte before the closing quote, so the string is the bytes in place and is copied once. Anything else
           (an escape, a control byte, no closing quote) runs the general loop below from the same start, so its answers and messages are unchanged */
        const uint8_t *q = j->p;
        while (q < j->end && *q != '"' && *q != '\\' && *q >= 0x20) q++;
        if (q < j->end && *q == '"') {
            size_t len = (size_t)(q - j->p);
            if (len > (size_t)j->maxstr) { j->p += (size_t)j->maxstr + 1; return gort_jp_fail(j, "string too long"); }   /* the offset the general loop reports */
            *out = gort_str_make(j->p, len); j->p = q + 1; return 0;
        }
    }
    size_t cap = 16, n = 0; uint8_t *b = (uint8_t *)gort_pool_alloc(cap);   /* pooled, so in a secured block the scratch is wiped too */
    for (;;) {
        if (j->p >= j->end) { gort_pool_free(b, cap); return gort_jp_fail(j, "unterminated string"); }
        uint8_t c = *j->p++;
        if (c == '"') break;
        if (c < 0x20) { gort_pool_free(b, cap); return gort_jp_fail(j, "control character in string"); }
        uint8_t tmp[4]; size_t tn = 0;
        if (c == '\\') {
            if (j->p >= j->end) { gort_pool_free(b, cap); return gort_jp_fail(j, "unterminated string"); }
            uint8_t e = *j->p++;
            switch (e) {
                case '"': case '\\': case '/': tmp[tn++] = e; break;
                case 'b': tmp[tn++] = 8; break; case 'f': tmp[tn++] = 12; break; case 'n': tmp[tn++] = 10; break;
                case 'r': tmp[tn++] = 13; break; case 't': tmp[tn++] = 9; break;
                case 'u': {
                    unsigned u; if (gort_jp_hex4(j, &u)) { gort_pool_free(b, cap); return 1; }
                    if (u >= 0xD800 && u < 0xDC00 && j->end - j->p >= 6 && j->p[0] == '\\' && j->p[1] == 'u') {
                        unsigned lo; j->p += 2; if (gort_jp_hex4(j, &lo)) { gort_pool_free(b, cap); return 1; }
                        u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    if (u < 0x80) tmp[tn++] = (uint8_t)u;
                    else if (u < 0x800) { tmp[tn++] = 0xC0 | (u >> 6); tmp[tn++] = 0x80 | (u & 0x3F); }
                    else if (u < 0x10000) { tmp[tn++] = 0xE0 | (u >> 12); tmp[tn++] = 0x80 | ((u >> 6) & 0x3F); tmp[tn++] = 0x80 | (u & 0x3F); }
                    else { tmp[tn++] = 0xF0 | (u >> 18); tmp[tn++] = 0x80 | ((u >> 12) & 0x3F); tmp[tn++] = 0x80 | ((u >> 6) & 0x3F); tmp[tn++] = 0x80 | (u & 0x3F); }
                    break; }
                default: gort_pool_free(b, cap); return gort_jp_fail(j, "bad escape");
            }
        } else tmp[tn++] = c;
        if (n + tn > (size_t)j->maxstr) { gort_pool_free(b, cap); return gort_jp_fail(j, "string too long"); }
        if (n + tn > cap) { uint8_t *d = (uint8_t *)gort_pool_alloc(cap * 2); memcpy(d, b, n); gort_pool_free(b, cap); b = d; cap *= 2; }
        memcpy(b + n, tmp, tn); n += tn;
    }
    *out = gort_str_make(b, n); gort_pool_free(b, cap); return 0;
}
/* an object key, left in place: no escapes are interpreted, a key with a backslash never matches a field */
static int gort_jp_key(gort_jp *j, const uint8_t **k, size_t *n) {
    if (gort_jp_expect(j, '"')) return 1;
    const uint8_t *q = j->p;
    while (q < j->end && *q != '"') { if (*q == '\\') q++; q++; }
    if (q >= j->end) return gort_jp_fail(j, "unterminated string");
    *k = j->p; *n = (size_t)(q - j->p); j->p = q + 1; return 0;
}
static int gort_jp_skip(gort_jp *j) {
    int c = gort_jp_peek(j);
    if (c == '"') { const uint8_t *k; size_t n; return gort_jp_key(j, &k, &n); }
    if (c == '{' || c == '[') {
        char close = c == '{' ? '}' : ']'; j->p++;
        if (++j->depth > j->maxdepth) return gort_jp_fail(j, "nesting too deep");
        if (gort_jp_peek(j) == close) { j->p++; j->depth--; return 0; }
        for (;;) {
            if (c == '{') { const uint8_t *k; size_t n; if (gort_jp_key(j, &k, &n) || gort_jp_expect(j, ':')) return 1; }
            if (gort_jp_skip(j)) return 1;
            int d = gort_jp_peek(j);
            if (d == ',') { j->p++; continue; }
            if (d == close) { j->p++; j->depth--; return 0; }
            return gort_jp_fail(j, "expected ',' or a closing bracket");
        }
    }
    if (c == 't' || c == 'f') { bool b; return gort_jp_bool(j, &b); }
    if (c == 'n') return gort_jp_isnull(j) ? 0 : gort_jp_fail(j, "bad value");
    const uint8_t *a; size_t n; return gort_jp_num_tok(j, &a, &n);
}

/* ---- hash(x) for Map keys ---- */
static uint64_t gort_hash_u(uint64_t x) { x += 0x9e3779b97f4a7c15ULL; x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL; x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL; return x ^ (x >> 31); }
static uint64_t gort_hash_str(const gort_str *s) { uint64_t h = 1469598103934665603ULL; for (size_t i = 0; i < s->len; i++) { h ^= s->data[i]; h *= 1099511628211ULL; } return gort_hash_u(h); }

/* ASCII case-insensitive equality of two byte runs */
static bool gort_mem_eqi(const uint8_t *a, size_t an, const uint8_t *b, size_t bn) {
    if (an != bn) return false;
    for (size_t i = 0; i < an; i++) {
        uint8_t x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return false;
    }
    return true;
}
/* is the run well-formed UTF-8 (no overlong forms, no surrogates, nothing above U+10FFFF)? */
static bool gort_utf8_ok(const uint8_t *s, size_t n) {
    size_t i = 0;
    while (i < n) {
        uint8_t c = s[i];
        if (c < 0x80) { i++; continue; }
        size_t len; uint32_t cp;
        if (c >= 0xC2 && c <= 0xDF) { len = 2; cp = c & 0x1F; }
        else if (c >= 0xE0 && c <= 0xEF) { len = 3; cp = c & 0x0F; }
        else if (c >= 0xF0 && c <= 0xF4) { len = 4; cp = c & 0x07; }
        else return false;
        if (i + len > n) return false;
        for (size_t k = 1; k < len; k++) { if ((s[i + k] & 0xC0) != 0x80) return false; cp = (cp << 6) | (s[i + k] & 0x3F); }
        if ((len == 3 && cp < 0x800) || (len == 4 && cp < 0x10000) || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
        i += len;
    }
    return true;
}
static long gort_mem_find(const uint8_t *h, size_t hn, const uint8_t *n, size_t nn) {
    if (nn == 0) return 0;
    if (nn > hn) return -1;
    for (size_t i = 0; i + nn <= hn; i++) if (h[i] == n[0] && memcmp(h + i, n, nn) == 0) return (long)i;
    return -1;
}

/* ---- output ---- */
static void gort_print_str(const gort_str *s) { fwrite(s->data, 1, s->len, stdout); }
static void gort_print_i(long long v) { printf("%lld", v); }
static void gort_print_u(unsigned long long v) { printf("%llu", v); }
static void gort_print_f(double v) { printf("%g", v); }
static void gort_print_b(bool v) { fputs(v ? "true" : "false", stdout); }
static void gort_nl(void) { putchar('\n'); }
/* ---- time: Duration and Instant are signed nanoseconds ---- */
#include <time.h>
#include <errno.h>
static int64_t gort_now_ns(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec; }
#endif

/* the exception in flight: set by `throw`, taken by a matching `catch` */
typedef struct { void* obj; int id; const char* name; void (*rel)(void*); } gort_exc_t;
static __thread gort_exc_t gort_exc;   /* one per OS thread: workers throw and catch concurrently */
static void gort_exc_release(gort_exc_t* e) {
    if (e->obj) { e->rel(e->obj); e->obj = NULL; }
}

/* optionals: a null handle, or a flag test that traps */
static void* gort_nn(void* p) { if (!p) gort_trap("null value used"); return p; }
static void gort_has(bool h) { if (!h) gort_trap("null value used"); }

/* ---- command line: `main(cfg: Config)` fills the fields of cfg from --name=value or --name value ---- */
static void gort_arg_fail(const char *a, size_t n, const char *msg, const char *usage) {
    fprintf(stderr, "gort: --%.*s: %s\n%s", (int)n, a, msg, usage);
    exit(2);
}
static unsigned long long gort_arg_int(const char *a, size_t n, const char *v, int is_signed, int bits, const char *usage) {
    if (!v || !*v) gort_arg_fail(a, n, "needs a value", usage);
    char *end; errno = 0;
    if (is_signed) {
        long long x = strtoll(v, &end, 10);
        if (*end || errno || (bits < 64 && (x < -(1LL << (bits - 1)) || x >= (1LL << (bits - 1))))) gort_arg_fail(a, n, "not a number in range", usage);
        return (unsigned long long)x;
    }
    if (*v == '-') gort_arg_fail(a, n, "not a number in range", usage);
    unsigned long long x = strtoull(v, &end, 10);
    if (*end || errno || (bits < 64 && x >= (1ULL << bits))) gort_arg_fail(a, n, "not a number in range", usage);
    return x;
}
static double gort_arg_f64(const char *a, size_t n, const char *v, const char *usage) {
    if (!v || !*v) gort_arg_fail(a, n, "needs a value", usage);
    char *end; double x = strtod(v, &end);
    if (*end) gort_arg_fail(a, n, "not a number", usage);
    return x;
}
static bool gort_arg_bool(const char *a, size_t n, const char *v, const char *usage) {
    if (!v || !strcmp(v, "true")) return true;
    if (!strcmp(v, "false")) return false;
    gort_arg_fail(a, n, "expected true or false", usage);
    return false;
}

/* ---- the runtime's view (see rt/posix.c): non-static entry points for a separately compiled C runtime ---- */
void *gort_rt_new(size_t n) { return gort_new(n); }                       /* a counted object of n bytes, for an extern struct */
void *gort_rt_arr_data(gort_arr *a) { return a->data; }
size_t gort_rt_arr_len(gort_arr *a) { return a->len; }
size_t gort_rt_arr_cap(gort_arr *a) { return a->cap; }
void gort_rt_arr_release(gort_arr *a) { gort_arr_release(a); }              /* an array argument arrives owned: the extern function releases it */
void gort_rt_exit_hook(void) __attribute__((weak));                        /* run after main returns: the runtime joins its threads here */
