/* PS3 (PSL1GHT / LV2) compatibility shim for the SMS PC port: a POSIX subset
 * (pthread, clock_gettime, nanosleep, usleep) built on LV2 syscalls.
 * Included with -include by every PS3 translation unit. */
#ifndef SMS_PS3_COMPAT_H
#define SMS_PS3_COMPAT_H
#include <stdint.h>
#include <stddef.h>
#include <time.h>
#include <errno.h>
#include "sigshim.h"
#include <string.h>
#include <unistd.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Thin C API over LV2 (implemented in ps3_compat.cpp, which alone sees PSL1GHT headers). */
uint32_t ps3_mutex_create(int recursive);
void ps3_mutex_destroy(uint32_t m);
int ps3_mutex_lock(uint32_t m, uint64_t timeout_us);
int ps3_mutex_trylock(uint32_t m);
int ps3_mutex_unlock(uint32_t m);
uint32_t ps3_cond_create(uint32_t mutex);
void ps3_cond_destroy(uint32_t c);
int ps3_cond_wait(uint32_t c, uint64_t timeout_us);
int ps3_cond_signal(uint32_t c);
int ps3_cond_broadcast(uint32_t c);
int ps3_thread_create(uint64_t *id, void (*entry)(void *), void *arg, uint64_t stack, int joinable);
int ps3_thread_join(uint64_t id, uint64_t *ret);
int ps3_thread_detach(uint64_t id);
uint64_t ps3_thread_self(void);
void ps3_thread_exit(uint64_t ret);
void ps3_thread_yield(void);
void ps3_usleep_raw(uint32_t us);
void ps3_time_now(uint64_t *sec, uint64_t *nsec);
void *ps3_mem_alloc(size_t size);
int ps3_mem_free(void *p);

#ifndef CLOCK_MONOTONIC
#define CLOCK_MONOTONIC 1
#define CLOCK_REALTIME 0
#endif
#define clock_gettime ps3_clock_gettime
#define nanosleep ps3_nanosleep
#define usleep(x) ps3_usleep_raw((uint32_t)(x))
static inline int ps3_clock_gettime(int id, struct timespec *ts) {
	uint64_t s = 0, n = 0; (void)id; ps3_time_now(&s, &n);
	ts->tv_sec = (time_t)s; ts->tv_nsec = (long)n; return 0;
}
static inline int ps3_nanosleep(const struct timespec *r, struct timespec *m) {
	(void)m; ps3_usleep_raw((uint32_t)(r->tv_sec * 1000000ull + r->tv_nsec / 1000)); return 0;
}

/* ---- pthread subset ---- */
typedef struct { size_t stacksize; int detached; } ps3_pthread_attr_t;
typedef uint64_t ps3_pthread_t;
typedef struct { uint32_t m; int init; } ps3_pthread_mutex_t;
typedef struct { uint32_t c; uint32_t m; int init; } ps3_pthread_cond_t;
#define pthread_attr_t ps3_pthread_attr_t
#define pthread_t ps3_pthread_t
#define pthread_mutex_t ps3_pthread_mutex_t
#define pthread_cond_t ps3_pthread_cond_t

static inline int pthread_attr_init(pthread_attr_t *a) { a->stacksize = 0x100000; a->detached = 0; return 0; }
static inline int pthread_attr_destroy(pthread_attr_t *a) { (void)a; return 0; }
static inline int pthread_attr_setstacksize(pthread_attr_t *a, size_t s) { a->stacksize = s; return 0; }
#define PTHREAD_CREATE_JOINABLE 0
#define PTHREAD_CREATE_DETACHED 1
static inline int pthread_attr_setdetachstate(pthread_attr_t *a, int d) { a->detached = d; return 0; }
/* The caller's own stack memory is ignored: LV2 allocates thread stacks itself. */
static inline int pthread_attr_setstack(pthread_attr_t *a, void *p, size_t s) { (void)p; a->stacksize = s; return 0; }

typedef struct { void *(*fn)(void *); void *arg; } ps3_thread_start_t;
void ps3_thread_trampoline(void *p);
int ps3_pthread_create(pthread_t *t, const pthread_attr_t *a, void *(*fn)(void *), void *arg);
int ps3_pthread_join(pthread_t t, void **ret);
#define pthread_create ps3_pthread_create
#define pthread_join ps3_pthread_join
static inline int pthread_detach(pthread_t t) { return ps3_thread_detach(t); }
static inline pthread_t pthread_self(void) { return ps3_thread_self(); }
static inline int pthread_equal(pthread_t a, pthread_t b) { return a == b; }
static inline void pthread_exit(void *r) { ps3_thread_exit((uint64_t)(uintptr_t)r); }

static inline int pthread_mutex_init(pthread_mutex_t *m, const void *attr) { (void)attr; m->m = ps3_mutex_create(1); m->init = m->m != 0; return m->init ? 0 : EAGAIN; }
static inline int pthread_mutex_destroy(pthread_mutex_t *m) { if (m->init) ps3_mutex_destroy(m->m); m->init = 0; return 0; }
static inline int pthread_mutex_lock(pthread_mutex_t *m) { if (!m->init) pthread_mutex_init(m, 0); return ps3_mutex_lock(m->m, 0); }
static inline int pthread_mutex_unlock(pthread_mutex_t *m) { return ps3_mutex_unlock(m->m); }
#define PTHREAD_MUTEX_INITIALIZER {0, 0}
static inline int pthread_cond_init(pthread_cond_t *c, const void *attr) { (void)attr; c->init = 0; c->m = 0; c->c = 0; return 0; }
static inline int pthread_cond_signal(pthread_cond_t *c) { return c->init ? ps3_cond_signal(c->c) : 0; }
static inline int pthread_cond_broadcast(pthread_cond_t *c) { return c->init ? ps3_cond_broadcast(c->c) : 0; }
static inline int pthread_cond_wait(pthread_cond_t *c, pthread_mutex_t *m) {
	if (!m->init) pthread_mutex_init(m, 0);
	if (!c->init) { c->c = ps3_cond_create(m->m); if (!c->c) return EAGAIN; c->m = m->m; c->init = 1; }
	return ps3_cond_wait(c->c, 0);
}
#define PTHREAD_COND_INITIALIZER {0, 0, 0}

#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif
#ifndef TIMER_ABSTIME
#define TIMER_ABSTIME 1
#endif
static inline int ps3_clock_nanosleep(int id, int flags, const struct timespec *req, struct timespec *rem) {
	(void)rem; uint64_t us = req->tv_sec * 1000000ull + req->tv_nsec / 1000;
	if (flags & TIMER_ABSTIME) { uint64_t s, n; ps3_time_now(&s, &n); uint64_t now = s * 1000000ull + n / 1000; us = us > now ? us - now : 0; }
	(void)id; if (us) ps3_usleep_raw((uint32_t)us); return 0; }
#define clock_nanosleep ps3_clock_nanosleep
static inline int pthread_cond_timedwait(pthread_cond_t *c, pthread_mutex_t *m, const struct timespec *abs) {
	if (!m->init) pthread_mutex_init(m, 0);
	if (!c->init) { c->c = ps3_cond_create(m->m); if (!c->c) return EAGAIN; c->m = m->m; c->init = 1; }
	uint64_t s, n; ps3_time_now(&s, &n); uint64_t now = s * 1000000ull + n / 1000;
	uint64_t t = abs->tv_sec * 1000000ull + abs->tv_nsec / 1000; uint64_t us = t > now ? t - now : 1;
	return ps3_cond_wait(c->c, us) == 0 ? 0 : ETIMEDOUT; }


#ifdef __cplusplus
}
#endif
#endif
