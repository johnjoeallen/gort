#include <stdint.h>
#include <stdio.h>
#include <unistd.h>
int64_t gort_x_rssKb(void) {
    long size = 0, rss = 0;
    FILE *f = fopen("/proc/self/statm", "r");
    if (!f) return 0;
    if (fscanf(f, "%ld %ld", &size, &rss) != 2) rss = 0;
    fclose(f);
    return (int64_t)rss * (sysconf(_SC_PAGESIZE) / 1024);
}
