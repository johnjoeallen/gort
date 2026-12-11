/* Hand-written C prototype of the "region arena" for one type (see the discussion in bench/results/goose.md):
 *  - an arena per tree: 64 KB-aligned chunks of 16-byte nodes, bump allocation, payload only (no per-object count; the handle is the node address)
 *  - a node's own fields (l, r) are INTERNAL refs: uncounted
 *  - the arena keeps ONE count, of the holds that are not node fields (locals, results, parameters kept past a call)
 *  - the hold that reaches 0 frees the whole arena: its chunk list is spliced onto a free-chunk cache in O(1), no walk over the nodes
 *  - a store of a handle into a node field checks that both are in the same arena (mask to the chunk, compare)
 * The traffic mirrors what gortc emits for bench/goose/bintrees.gort: `make` holds its two children and the new node, `check` loads each child into a
 * local (a hold) unless the borrow is read directly (-DBORROW=1, which stands for borrowed reads being uncounted).
 * Build: cc -O2 [-DBORROW=1] bintrees_region.c */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define CH 65536u
typedef struct Node { struct Node *l, *r; } Node;
typedef struct Arena Arena;
typedef struct Chunk { Arena *ar; struct Chunk *next; } Chunk;           /* 16-byte header, then 4095 nodes */
struct Arena { long count; char *cur, *end; Chunk *head, *tail; Arena *nextfree; };

static Chunk *chunk_cache; static Arena *arena_cache; static long live_arenas;
static Arena *cur_arena;

#define CHUNK_OF(p) ((Chunk *)((uintptr_t)(p) & ~(uintptr_t)(CH - 1)))
#define ARENA_OF(p) (CHUNK_OF(p)->ar)

static Arena *arena_new(void) {
    Arena *a = arena_cache;
    if (a) arena_cache = a->nextfree; else a = (Arena *)malloc(sizeof *a);
    a->count = 0; a->cur = a->end = NULL; a->head = a->tail = NULL; live_arenas++;
    return a;
}
static void arena_free(Arena *a) {
    if (a->head) { a->tail->next = chunk_cache; chunk_cache = a->head; }          /* O(1): the whole chunk list goes back at once */
    a->nextfree = arena_cache; arena_cache = a; live_arenas--;
}
static inline Node *node_new(Arena *a) {
    if (a->cur == a->end) {
        Chunk *c = chunk_cache;
        if (c) chunk_cache = c->next; else { c = (Chunk *)aligned_alloc(CH, CH); if (!c) abort(); }
        c->ar = a; c->next = NULL;
        if (a->tail) a->tail->next = c; else a->head = c;
        a->tail = c; a->cur = (char *)c + sizeof(Chunk); a->end = (char *)c + CH;
    }
    Node *n = (Node *)a->cur; a->cur += sizeof(Node);
    return n;
}
static inline void hold(Node *n) { ARENA_OF(n)->count++; }
static inline void unhold(Node *n) { Arena *a = ARENA_OF(n); if (--a->count == 0) arena_free(a); }

static Node *make(int depth) {                                  /* returns a node with one hold */
    Arena *a = cur_arena;
    if (depth == 0) { Node *n = node_new(a); n->l = n->r = NULL; a->count++; return n; }
    Node *l = make(depth - 1);
    Node *r = make(depth - 1);
    Node *n = node_new(a);
    if (ARENA_OF(l) != a || ARENA_OF(r) != a) { fprintf(stderr, "cross-arena store\n"); abort(); }
    n->l = l; n->r = r;                                          /* internal refs: uncounted */
    a->count++;                                                  /* the result's hold, taken before the child holds go */
    unhold(l); unhold(r);
    return n;
}
static long long check(const Node *n) {                         /* n is borrowed */
    long long t = 1;
#if BORROW
    if (n->l) t += check(n->l);
    if (n->r) t += check(n->r);
#else
    Node *a = n->l; if (a) { hold(a); t += check(a); unhold(a); }
    Node *b = n->r; if (b) { hold(b); t += check(b); unhold(b); }
#endif
    return t;
}
static long long tree_check(int depth) {
    cur_arena = arena_new();
    Node *root = make(depth);
    long long c = check(root);
    unhold(root);                                                /* the last hold: the arena goes */
    return c;
}
int main(void) {
    const int MAXD = 17, MIND = 4;
    printf("%lld\n", tree_check(MAXD + 1));
    cur_arena = arena_new();
    Node *lng = make(MAXD);
    for (int d = MIND; d <= MAXD; d += 2) {
        long long iters = 1LL << (MAXD - d + MIND), sum = 0;
        for (long long i = 0; i < iters; i++) sum += tree_check(d);
        printf("%lld\n%d\n%lld\n", iters, d, sum);
    }
    printf("%lld\n", check(lng));
    unhold(lng);
    if (live_arenas) { fprintf(stderr, "leak: %ld arenas live\n", live_arenas); return 70; }
    return 0;
}
