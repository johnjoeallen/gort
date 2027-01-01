/* The system calls the Blood server needs, the counterpart of the I/O half of gortc/rt/posix.c. No server logic lives here. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/ioctl.h>
#include <sys/sendfile.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

/* recv/send results: n >= 0, -1 would block, -2 the connection failed */
static int64_t io_result(ssize_t n) { return n >= 0 ? n : (errno == EAGAIN || errno == EWOULDBLOCK) ? -1 : -2; }

void bl_init(uint64_t threads) {
    char n[24];
    snprintf(n, sizeof n, "%llu", (unsigned long long)threads);
    setenv("BLOOD_THREADS", n, 1);          /* one pool thread per worker; read when the pool starts, after this */
    signal(SIGPIPE, SIG_IGN);
}
void bl_pin(uint64_t core) {
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(core % (uint64_t)sysconf(_SC_NPROCESSORS_ONLN), &set);
    pthread_setaffinity_np(pthread_self(), sizeof set, &set);
}

int32_t bl_listen(uint16_t port) {
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0), one = 1;
    if (fd < 0) return -1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &one, sizeof one);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons(port);
    if (bind(fd, (struct sockaddr *)&a, sizeof a) < 0 || listen(fd, 1024) < 0) { close(fd); return -1; }
    return fd;
}
/* -1: nothing waiting. Out of descriptors: a spare one is given up to accept the waiting connection and close it, as Gort's runtime does. */
static __thread int spare = -1;
int32_t bl_accept(int32_t lfd) {
    if (spare < 0) spare = open("/dev/null", O_RDONLY | O_CLOEXEC);
    for (;;) {
        int fd = accept4(lfd, NULL, NULL, SOCK_NONBLOCK), one = 1;
        if (fd >= 0) { setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one); return fd; }
        if (errno == EINTR || errno == ECONNABORTED) continue;
        if ((errno == EMFILE || errno == ENFILE) && spare >= 0) {
            close(spare);
            fd = accept4(lfd, NULL, NULL, SOCK_NONBLOCK);
            if (fd >= 0) close(fd);
            spare = open("/dev/null", O_RDONLY | O_CLOEXEC);
        }
        return -1;
    }
}
int64_t bl_recv(int32_t fd, uint8_t *b, size_t n) { ssize_t r; do r = recv(fd, b, n, 0); while (r < 0 && errno == EINTR); return io_result(r); }
int64_t bl_send(int32_t fd, const uint8_t *b, size_t n) { ssize_t r; do r = send(fd, b, n, MSG_NOSIGNAL); while (r < 0 && errno == EINTR); return io_result(r); }
int64_t bl_sendfile(int32_t fd, int32_t file, uint64_t off, uint64_t count) {
    off_t o = (off_t)off;
    ssize_t r;
    if (count > (1u << 20)) count = 1u << 20;
    do r = sendfile(fd, file, &o, (size_t)count); while (r < 0 && errno == EINTR);
    return io_result(r);
}
bool bl_has_unread(int32_t fd) { int n = 0; return ioctl(fd, FIONREAD, &n) == 0 && n > 0; }
void bl_shutdown_write(int32_t fd) { shutdown(fd, SHUT_WR); }
void bl_close(int32_t fd) { close(fd); }

/* interest and events: 1 readable, 2 writable, 4 error or hang-up */
int32_t bl_poll_new(void) { return epoll_create1(EPOLL_CLOEXEC); }
void bl_poll_set(int32_t ep, int32_t fd, uint32_t interest, bool add) {
    struct epoll_event e = { .events = (interest & 1 ? EPOLLIN : 0u) | (interest & 2 ? EPOLLOUT : 0u), .data.fd = fd };
    epoll_ctl(ep, add ? EPOLL_CTL_ADD : EPOLL_CTL_MOD, fd, &e);
}
/* fills out with (fd << 8 | events) */
uint64_t bl_poll_wait(int32_t ep, uint64_t *out, size_t max, int32_t timeout_ms) {
    struct epoll_event ev[256];
    int n = epoll_wait(ep, ev, max < 256 ? (int)max : 256, timeout_ms);
    for (int i = 0; i < n; i++) {
        uint32_t e = ev[i].events;
        out[i] = (uint64_t)ev[i].data.fd << 8 | (e & EPOLLIN ? 1u : 0u) | (e & EPOLLOUT ? 2u : 0u) | (e & (EPOLLERR | EPOLLHUP) ? 4u : 0u);
    }
    return n > 0 ? (uint64_t)n : 0;
}
uint64_t bl_now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000; }

static char *cstr(const uint8_t *s, size_t n) { char *p = malloc(n + 1); memcpy(p, s, n); p[n] = 0; return p; }
int32_t bl_open_temp(const uint8_t *dir, size_t n) { char *d = cstr(dir, n); int fd = open(d, O_TMPFILE | O_RDWR | O_CLOEXEC, 0644); free(d); return fd; }
/* -1: no such file, -2: another failure */
int32_t bl_open_read(const uint8_t *path, size_t n) {
    char *p = cstr(path, n);
    int fd = open(p, O_RDONLY | O_CLOEXEC), err = errno;
    free(p);
    return fd >= 0 ? fd : (err == ENOENT || err == ENOTDIR) ? -1 : -2;
}
uint64_t bl_size(int32_t fd) { struct stat st; return fstat(fd, &st) == 0 ? (uint64_t)st.st_size : 0; }
bool bl_write_all(int32_t fd, const uint8_t *b, size_t n) {
    while (n > 0) {
        ssize_t w = write(fd, b, n);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return false;
        b += w;
        n -= (size_t)w;
    }
    return true;
}
bool bl_link_as(int32_t fd, const uint8_t *path, size_t n) {
    char proc[48], *p = cstr(path, n), *tmp = malloc(n + 48);
    snprintf(proc, sizeof proc, "/proc/self/fd/%d", fd);
    snprintf(tmp, n + 48, "%s.up%ld.tmp", p, (long)syscall(SYS_gettid));
    int rc = linkat(AT_FDCWD, proc, AT_FDCWD, tmp, AT_SYMLINK_FOLLOW);
    if (rc == 0) rc = rename(tmp, p);
    if (rc != 0) unlink(tmp);
    free(p);
    free(tmp);
    return rc == 0;
}
bool bl_unlink(const uint8_t *path, size_t n) { char *p = cstr(path, n); int rc = unlink(p); free(p); return rc == 0; }
void bl_log(const uint8_t *msg, size_t n) { fprintf(stderr, "blood: %.*s", (int)n, (const char *)msg); }
void bl_exit(int32_t code) { exit(code); }
