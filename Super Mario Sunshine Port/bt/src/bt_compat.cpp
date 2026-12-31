#include "ps3_compat.h"
#include <pthread.h>
#include <sched.h>
#include <unistd.h>
#include <time.h>
#include <errno.h>
#include <stdlib.h>
namespace { pthread_mutex_t* g_m[4096]; pthread_cond_t* g_c[4096]; uint32_t g_cm[4096]; unsigned g_nm = 1, g_nc = 1; pthread_mutex_t g_l = PTHREAD_MUTEX_INITIALIZER; }
extern "C" {
uint32_t ps3_mutex_create(int rec) { pthread_mutexattr_t a; pthread_mutexattr_init(&a); if (rec) pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
	pthread_mutex_t* m = new pthread_mutex_t; pthread_mutex_init(m, &a); pthread_mutex_lock(&g_l); uint32_t i = g_nm++; g_m[i] = m; pthread_mutex_unlock(&g_l); return i; }
void ps3_mutex_destroy(uint32_t) {}
int ps3_mutex_lock(uint32_t m, uint64_t) { return pthread_mutex_lock(g_m[m]); }
int ps3_mutex_trylock(uint32_t m) { return pthread_mutex_trylock(g_m[m]); }
int ps3_mutex_unlock(uint32_t m) { return pthread_mutex_unlock(g_m[m]); }
uint32_t ps3_cond_create(uint32_t m) { pthread_cond_t* c = new pthread_cond_t; pthread_cond_init(c, 0); pthread_mutex_lock(&g_l); uint32_t i = g_nc++; g_c[i] = c; g_cm[i] = m; pthread_mutex_unlock(&g_l); return i; }
void ps3_cond_destroy(uint32_t) {}
int ps3_cond_wait(uint32_t c, uint64_t us) {
	if (!us) return pthread_cond_wait(g_c[c], g_m[g_cm[c]]);
	timespec t; clock_gettime(CLOCK_REALTIME, &t); t.tv_sec += us / 1000000; t.tv_nsec += (us % 1000000) * 1000; if (t.tv_nsec >= 1000000000) { t.tv_sec++; t.tv_nsec -= 1000000000; }
	return pthread_cond_timedwait(g_c[c], g_m[g_cm[c]], &t) ? ETIMEDOUT : 0; }
int ps3_cond_signal(uint32_t c) { return pthread_cond_signal(g_c[c]); }
int ps3_cond_broadcast(uint32_t c) { return pthread_cond_broadcast(g_c[c]); }
struct St { void (*e)(void*); void* a; };
static void* tramp(void* p) { St s = *(St*)p; delete (St*)p; s.e(s.a); return 0; }
int ps3_thread_create(uint64_t* id, void (*e)(void*), void* a, uint64_t, int) { pthread_t t; St* s = new St{e, a}; int r = pthread_create(&t, 0, tramp, s); if (id) *id = (uint64_t)t; if (!r) pthread_detach(t); return r; }
uint64_t ps3_thread_self(void) { return (uint64_t)pthread_self(); }
void ps3_thread_exit(uint64_t) { pthread_exit(0); }
void ps3_thread_yield(void) { sched_yield(); }
void ps3_usleep_raw(uint32_t us) { usleep(us); }
unsigned ps3_watch_dsp(void) { return 0; }
}
