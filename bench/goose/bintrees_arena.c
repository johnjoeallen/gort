/* Hand-written C for bench/goose/bintrees.gort with the handle-is-the-count layout (see docs discussion): a handle is the address of
 * the object's count entry; counts and bodies live in separate arrays inside one 64 KB-aligned chunk per type:
 *     [64-byte header][N count entries (16 B each)][N bodies (sizeof(Body) each)]
 * The body is computed from the handle by arithmetic alone (no memory read), so a field access costs a few ALU operations and touches only the
 * body's cache line; retain/release touch only the count line. Control flow, retains and releases mirror what gortc emits for the Gort program
 * (g_make / g_check / g_treeCheck), so only the allocation scheme differs. Free slots are linked through the count entries.
 * build: gcc -O2 -o bintrees_arena bintrees_arena.c      prints the same lines as the gortc build, then "ms N" */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct Ctl { size_t strong; uint32_t weak; uint32_t lock; } Ctl;    /* the same 16-byte control block gortc uses */
typedef struct Body { Ctl *l, *r; } Body;                                   /* struct Node { l: ref Node?, r: ref Node? } */

#define CHUNK 65536u
#define HDR 64u
#define N ((CHUNK - HDR) / (sizeof(Ctl) + sizeof(Body)))
#define BODY_OFF (HDR + N * sizeof(Ctl))

static size_t live;
static Ctl *free_head, *cur, *cur_end;

static inline Body *body(Ctl *h) {
    uintptr_t a = (uintptr_t)h, base = a & ~(uintptr_t)(CHUNK - 1);
    return (Body *)(base + BODY_OFF + ((a - base - HDR) / sizeof(Ctl)) * sizeof(Body));
}
static inline Ctl *new_node(void) {
    Ctl *h;
    if (free_head) { h = free_head; free_head = (Ctl *)h->strong; }
    else {
        if (cur == cur_end) { char *c = aligned_alloc(CHUNK, CHUNK); if (!c) abort(); cur = (Ctl *)(c + HDR); cur_end = cur + N; }
        h = cur++;
    }
    h->strong = 1; h->weak = 0; h->lock = 0; live++;
    return h;
}
static inline Ctl *retain(Ctl *h) { h->strong++; return h; }
static void release(Ctl *h) {
    if (--h->strong == 0) {
        Body *b = body(h);
        if (b->r) release(b->r);
        if (b->l) release(b->l);
        h->strong = (size_t)free_head; free_head = h; live--;
    }
}
static inline Body *nn(Ctl *h) { if (!h) { fputs("gort: runtime error: null value used\n", stderr); exit(101); } return body(h); }

static Ctl *make(size_t depth) {
    if (depth == 0) { Ctl *t = new_node(); Body *b = body(t); b->l = 0; b->r = 0; return t; }
    Ctl *l = make(depth - 1);
    Ctl *r = make(depth - 1);
    Ctl *t7 = l ? retain(l) : 0, *t8 = r ? retain(r) : 0;
    Ctl *t = new_node(); Body *b = body(t); b->l = t7; b->r = t8;
    release(r); release(l);
    return t;
}
static int64_t check(Ctl *n) {
    int64_t t = 1;
    Body *nb = nn(n);
    Ctl *a = nb->l; if (a) retain(a);
    if (a) t += check(a);
    Ctl *b = nb->r; if (b) retain(b);
    if (b) t += check(b);
    if (b) release(b);
    if (a) release(a);
    return t;
}
static int64_t treeCheck(size_t depth) {
    Ctl *root = make(depth);
    int64_t r = check(root);
    release(root);
    return r;
}
int main(void) {
    struct timespec t0, t1; clock_gettime(CLOCK_MONOTONIC, &t0);
    size_t maxDepth = 17;
    printf("%lld\n", (long long)treeCheck(maxDepth + 1));
    Ctl *lng = make(maxDepth);
    for (size_t d = 4; d <= maxDepth; d += 2) {
        size_t iters = 1; for (size_t k = 0; k < maxDepth - d + 4; k++) iters *= 2;
        int64_t sum = 0;
        for (size_t i = 0; i < iters; i++) sum += treeCheck(d);
        printf("%zu\n%zu\n%lld\n", iters, d, (long long)sum);
    }
    printf("%lld\n", (long long)check(lng));
    release(lng);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    printf("ms %lld\n", (long long)((t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000));
    if (live) { fprintf(stderr, "gort: %zu object(s) still live at exit (leak)\n", live); return 70; }
    return 0;
}
