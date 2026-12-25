#include <stddef.h>
#include <stdint.h>
typedef struct gort_arr gort_arr;
void gort_rt_arr_release(gort_arr *a);
static const volatile uint8_t *kept;
static size_t kept_n;
void gort_x_stash(void *p, size_t n) { kept = p; kept_n = n; }
/* reads memory ASan has poisoned: the wipe is what is being looked at */
__attribute__((no_sanitize_address)) int64_t gort_x_peek(void) {
    int64_t s = 0;
    for (size_t i = 0; i < kept_n; i++) s += kept[i];
    return s;
}
