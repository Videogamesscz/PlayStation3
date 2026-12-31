#include <stdint.h>
#include <stdlib.h>
#include <ppu-types.h>
#include <ppu-lv2.h>
#include <sys/thread.h>
#include <sys/mutex.h>
#include <sys/cond.h>
#include <sys/systime.h>
#include <errno.h>
extern "C" {
typedef struct { void *(*fn)(void *); void *arg; } start_t;
uint32_t ps3_mutex_create(int recursive) {
	sys_mutex_attr_t a; sysMutexAttrInitialize(a); a.attr_protocol = SYS_MUTEX_PROTOCOL_FIFO;
	if (recursive) a.attr_recursive = SYS_MUTEX_ATTR_RECURSIVE;
	sys_mutex_t m = 0; return sysMutexCreate(&m, &a) == 0 ? (uint32_t)m : 0; }
void ps3_mutex_destroy(uint32_t m) { sysMutexDestroy((sys_mutex_t)m); }
int ps3_mutex_lock(uint32_t m, uint64_t t) { return sysMutexLock((sys_mutex_t)m, t); }
int ps3_mutex_trylock(uint32_t m) { return sysMutexTryLock((sys_mutex_t)m); }
int ps3_mutex_unlock(uint32_t m) { return sysMutexUnlock((sys_mutex_t)m); }
uint32_t ps3_cond_create(uint32_t mutex) { sys_cond_attr_t a; sysCondAttrInitialize(a); sys_cond_t c = 0;
	return sysCondCreate(&c, (sys_mutex_t)mutex, &a) == 0 ? (uint32_t)c : 0; }
void ps3_cond_destroy(uint32_t c) { sysCondDestroy((sys_cond_t)c); }
int ps3_cond_wait(uint32_t c, uint64_t t) { return sysCondWait((sys_cond_t)c, t); }
int ps3_cond_signal(uint32_t c) { return sysCondSignal((sys_cond_t)c); }
int ps3_cond_broadcast(uint32_t c) { return sysCondBroadcast((sys_cond_t)c); }
void ps3_thread_exit(uint64_t r) { lv2syscall1(41, r); for (;;) {} }
void ps3_thread_trampoline(void *p) { start_t s = *(start_t *)p; free(p); void *r = s.fn(s.arg); ps3_thread_exit((uint64_t)(uintptr_t)r); }
int ps3_pthread_create(uint64_t *t, const void *attr, void *(*fn)(void *), void *arg) {
	/* attr is ps3_pthread_attr_t { size_t stacksize; int detached; } */
	struct A { size_t st; int det; }; const A *a = (const A *)attr;
	start_t *s = (start_t *)malloc(sizeof *s); if (!s) return EAGAIN; s->fn = fn; s->arg = arg;
	u64 stack = a && a->st ? a->st : 0x100000; u64 flags = a && a->det ? 0 : THREAD_JOINABLE;
	sys_ppu_thread_t id = 0;
	if (sysThreadCreate(&id, ps3_thread_trampoline, s, 1001, stack, flags, (char *)"sms")) { free(s); return EAGAIN; }
	*t = id; return 0; }
int ps3_pthread_join(uint64_t t, void **ret) { u64 v = 0; int rc = sysThreadJoin((sys_ppu_thread_t)t, &v); if (ret) *ret = (void *)(uintptr_t)v; return rc; }
int ps3_thread_detach(uint64_t id) { return sysThreadDetach((sys_ppu_thread_t)id); }
uint64_t ps3_thread_self(void) { u64 id = 0; lv2syscall1(48, (u64)&id); return id; }
void ps3_thread_yield(void) { sysThreadYield(); }
void ps3_usleep_raw(uint32_t us) { sysUsleep(us); }
void ps3_time_now(uint64_t *s, uint64_t *n) { u64 a = 0, b = 0; sysGetCurrentTime(&a, &b); *s = a; *n = b; }
}
#include <sys/memory.h>
extern "C" {
/* Anonymous memory from LV2 (addresses are below 4 GiB, as the game needs). */
void *ps3_mem_alloc(size_t size) {
	sys_mem_addr_t a = 0;
	u64 page = size >= (1u << 20) ? SYS_MEMORY_PAGE_SIZE_1M : SYS_MEMORY_PAGE_SIZE_64K;
	size_t unit = size >= (1u << 20) ? (1u << 20) : (64u << 10);
	size = (size + unit - 1) & ~(unit - 1);
	if (sysMemoryAllocate(size, page, &a) != 0) return 0;
	return (void *)(uintptr_t)a;
}
int ps3_mem_free(void *p) { return sysMemoryFree((sys_mem_addr_t)(uintptr_t)p); }
}
