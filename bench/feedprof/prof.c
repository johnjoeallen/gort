#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <time.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/types.h>
typedef unsigned long long u64;
static inline u64 now(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC_RAW,&t); return (u64)t.tv_sec*1000000000ull+t.tv_nsec; }
static u64 calls[64], ns[64]; static const char *names[64]; static int nf;
static ssize_t (*real_recv)(int a,void*b,size_t c,int d);
ssize_t recv(int a,void*b,size_t c,int d) { if(!real_recv) real_recv=dlsym(RTLD_NEXT,"recv"); u64 t=now(); ssize_t v=real_recv(a,b,c,d); __atomic_fetch_add(&ns[0],now()-t,__ATOMIC_RELAXED); __atomic_fetch_add(&calls[0],1,__ATOMIC_RELAXED); return v; }
static ssize_t (*real_send)(int a,const void*b,size_t c,int d);
ssize_t send(int a,const void*b,size_t c,int d) { if(!real_send) real_send=dlsym(RTLD_NEXT,"send"); u64 t=now(); ssize_t v=real_send(a,b,c,d); __atomic_fetch_add(&ns[1],now()-t,__ATOMIC_RELAXED); __atomic_fetch_add(&calls[1],1,__ATOMIC_RELAXED); return v; }
static int (*real_accept4)(int a,void*b,void*c,int d);
int accept4(int a,void*b,void*c,int d) { if(!real_accept4) real_accept4=dlsym(RTLD_NEXT,"accept4"); u64 t=now(); int v=real_accept4(a,b,c,d); __atomic_fetch_add(&ns[2],now()-t,__ATOMIC_RELAXED); __atomic_fetch_add(&calls[2],1,__ATOMIC_RELAXED); return v; }
static int (*real_close)(int a);
int close(int a) { if(!real_close) real_close=dlsym(RTLD_NEXT,"close"); u64 t=now(); int v=real_close(a); __atomic_fetch_add(&ns[3],now()-t,__ATOMIC_RELAXED); __atomic_fetch_add(&calls[3],1,__ATOMIC_RELAXED); return v; }
static int (*real_epoll_ctl)(int a,int b,int c,void*d);
int epoll_ctl(int a,int b,int c,void*d) { if(!real_epoll_ctl) real_epoll_ctl=dlsym(RTLD_NEXT,"epoll_ctl"); u64 t=now(); int v=real_epoll_ctl(a,b,c,d); __atomic_fetch_add(&ns[4],now()-t,__ATOMIC_RELAXED); __atomic_fetch_add(&calls[4],1,__ATOMIC_RELAXED); return v; }
static int (*real_setsockopt)(int a,int b,int c,const void*d,unsigned e);
int setsockopt(int a,int b,int c,const void*d,unsigned e) { if(!real_setsockopt) real_setsockopt=dlsym(RTLD_NEXT,"setsockopt"); u64 t=now(); int v=real_setsockopt(a,b,c,d,e); __atomic_fetch_add(&ns[5],now()-t,__ATOMIC_RELAXED); __atomic_fetch_add(&calls[5],1,__ATOMIC_RELAXED); return v; }
static int (*real_sqlite3_step)(void*a);
int sqlite3_step(void*a) { if(!real_sqlite3_step) real_sqlite3_step=dlsym(RTLD_NEXT,"sqlite3_step"); u64 t=now(); int v=real_sqlite3_step(a); __atomic_fetch_add(&ns[6],now()-t,__ATOMIC_RELAXED); __atomic_fetch_add(&calls[6],1,__ATOMIC_RELAXED); return v; }
static int (*real_sqlite3_reset)(void*a);
int sqlite3_reset(void*a) { if(!real_sqlite3_reset) real_sqlite3_reset=dlsym(RTLD_NEXT,"sqlite3_reset"); u64 t=now(); int v=real_sqlite3_reset(a); __atomic_fetch_add(&ns[7],now()-t,__ATOMIC_RELAXED); __atomic_fetch_add(&calls[7],1,__ATOMIC_RELAXED); return v; }
static int (*real_sqlite3_clear_bindings)(void*a);
int sqlite3_clear_bindings(void*a) { if(!real_sqlite3_clear_bindings) real_sqlite3_clear_bindings=dlsym(RTLD_NEXT,"sqlite3_clear_bindings"); u64 t=now(); int v=real_sqlite3_clear_bindings(a); __atomic_fetch_add(&ns[8],now()-t,__ATOMIC_RELAXED); __atomic_fetch_add(&calls[8],1,__ATOMIC_RELAXED); return v; }
static int (*real_sqlite3_bind_int64)(void*a,int b,long long c);
int sqlite3_bind_int64(void*a,int b,long long c) { if(!real_sqlite3_bind_int64) real_sqlite3_bind_int64=dlsym(RTLD_NEXT,"sqlite3_bind_int64"); u64 t=now(); int v=real_sqlite3_bind_int64(a,b,c); __atomic_fetch_add(&ns[9],now()-t,__ATOMIC_RELAXED); __atomic_fetch_add(&calls[9],1,__ATOMIC_RELAXED); return v; }
static int (*real_sqlite3_bind_text)(void*a,int b,const char*c,int d,void*e);
int sqlite3_bind_text(void*a,int b,const char*c,int d,void*e) { if(!real_sqlite3_bind_text) real_sqlite3_bind_text=dlsym(RTLD_NEXT,"sqlite3_bind_text"); u64 t=now(); int v=real_sqlite3_bind_text(a,b,c,d,e); __atomic_fetch_add(&ns[10],now()-t,__ATOMIC_RELAXED); __atomic_fetch_add(&calls[10],1,__ATOMIC_RELAXED); return v; }
static const void* (*real_sqlite3_column_text)(void*a,int b);
const void* sqlite3_column_text(void*a,int b) { if(!real_sqlite3_column_text) real_sqlite3_column_text=dlsym(RTLD_NEXT,"sqlite3_column_text"); u64 t=now(); const void* v=real_sqlite3_column_text(a,b); __atomic_fetch_add(&ns[11],now()-t,__ATOMIC_RELAXED); __atomic_fetch_add(&calls[11],1,__ATOMIC_RELAXED); return v; }
static long long (*real_sqlite3_column_int64)(void*a,int b);
long long sqlite3_column_int64(void*a,int b) { if(!real_sqlite3_column_int64) real_sqlite3_column_int64=dlsym(RTLD_NEXT,"sqlite3_column_int64"); u64 t=now(); long long v=real_sqlite3_column_int64(a,b); __atomic_fetch_add(&ns[12],now()-t,__ATOMIC_RELAXED); __atomic_fetch_add(&calls[12],1,__ATOMIC_RELAXED); return v; }
static int (*real_sqlite3_column_bytes)(void*a,int b);
int sqlite3_column_bytes(void*a,int b) { if(!real_sqlite3_column_bytes) real_sqlite3_column_bytes=dlsym(RTLD_NEXT,"sqlite3_column_bytes"); u64 t=now(); int v=real_sqlite3_column_bytes(a,b); __atomic_fetch_add(&ns[13],now()-t,__ATOMIC_RELAXED); __atomic_fetch_add(&calls[13],1,__ATOMIC_RELAXED); return v; }
static int (*real_sqlite3_exec)(void*a,const char*b,void*c,void*d,void*e);
int sqlite3_exec(void*a,const char*b,void*c,void*d,void*e) { if(!real_sqlite3_exec) real_sqlite3_exec=dlsym(RTLD_NEXT,"sqlite3_exec"); u64 t=now(); int v=real_sqlite3_exec(a,b,c,d,e); __atomic_fetch_add(&ns[14],now()-t,__ATOMIC_RELAXED); __atomic_fetch_add(&calls[14],1,__ATOMIC_RELAXED); return v; }
static void dump(int s){ (void)s; FILE*f=fopen(getenv("PROF_OUT")?getenv("PROF_OUT"):"/tmp/prof.txt","w"); struct rusage r; getrusage(RUSAGE_SELF,&r);
 fprintf(f,"cpu_user_us %lld\ncpu_sys_us %lld\n",(long long)r.ru_utime.tv_sec*1000000+r.ru_utime.tv_usec,(long long)r.ru_stime.tv_sec*1000000+r.ru_stime.tv_usec);
 fprintf(f,"recv %llu %llu\n",calls[0],ns[0]);
 fprintf(f,"send %llu %llu\n",calls[1],ns[1]);
 fprintf(f,"accept4 %llu %llu\n",calls[2],ns[2]);
 fprintf(f,"close %llu %llu\n",calls[3],ns[3]);
 fprintf(f,"epoll_ctl %llu %llu\n",calls[4],ns[4]);
 fprintf(f,"setsockopt %llu %llu\n",calls[5],ns[5]);
 fprintf(f,"sqlite3_step %llu %llu\n",calls[6],ns[6]);
 fprintf(f,"sqlite3_reset %llu %llu\n",calls[7],ns[7]);
 fprintf(f,"sqlite3_clear_bindings %llu %llu\n",calls[8],ns[8]);
 fprintf(f,"sqlite3_bind_int64 %llu %llu\n",calls[9],ns[9]);
 fprintf(f,"sqlite3_bind_text %llu %llu\n",calls[10],ns[10]);
 fprintf(f,"sqlite3_column_text %llu %llu\n",calls[11],ns[11]);
 fprintf(f,"sqlite3_column_int64 %llu %llu\n",calls[12],ns[12]);
 fprintf(f,"sqlite3_column_bytes %llu %llu\n",calls[13],ns[13]);
 fprintf(f,"sqlite3_exec %llu %llu\n",calls[14],ns[14]);
 fclose(f); }
__attribute__((constructor)) static void init(void){ signal(SIGUSR1,dump); }
