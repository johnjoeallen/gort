#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
static uintptr_t first;                    /* the first unit of the first block's arena */
void gort_x_mark(void *p, size_t n) { (void)n; if (!first) first = (uintptr_t)p & ~(uintptr_t)65535; }
/* how many times the marker is in the 256 units from there. Read through /proc/self/mem, which neither faults nor trips ASan. */
int64_t gort_x_found(void) {
    static unsigned char unit[65536];
    int64_t found = 0;
    int fd = open("/proc/self/mem", O_RDONLY);
    if (fd < 0) return -1;
    for (int u = 0; u < 256; u++) {
        if (pread(fd, unit, sizeof unit, (off_t)(first + (uintptr_t)u * 65536)) != (ssize_t)sizeof unit) continue;
        for (size_t i = 0; i + 8 <= sizeof unit; i++) found += memcmp(unit + i, "SECRETXY", 8) == 0;
    }
    close(fd);
    memset(unit, 0, sizeof unit);
    return found;
}
