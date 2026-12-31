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
// ---- pthreads as reused lv2 threads (workers)
// On the GameCube a thread runs on a stack the game gives it, which outlives the thread: game code may
// still read what a thread left on its stack after it ended. On the PS3 an ended thread's stack is
// freed, and lv2 stops (freezes) a thread that reads it; Pikmin-PS3-Port met exactly that (its test 47).
// So a thread that ends here does not end: its lv2 thread waits for the next pthread_create and runs it
// on the same stack. pthread_t is the worker; pthread_exit returns to the worker's loop (longjmp).
#include <setjmp.h>
struct Worker {
	sys_ppu_thread_t tid;
	sys_mutex_t m;
	sys_cond_t c;
	void *(*fn)(void *);
	void *arg, *ret;
	volatile int state;  // 0 idle, 1 running, 2 finished (joinable, not joined yet)
	int joinable;
	u64 stack;
	jmp_buf exitTo;
	Worker *next;
};
static Worker *s_workers;
static sys_mutex_t s_poolLock;
static __thread Worker *t_self;
static void pool_lock() {
	if (!s_poolLock) { sys_mutex_attr_t a; sysMutexAttrInitialize(a); sysMutexCreate(&s_poolLock, &a); }
	sysMutexLock(s_poolLock, 0);
}
static void worker_main(void *p) {
	Worker *w = (Worker *)p;
	t_self = w;
	for (;;) {
		sysMutexLock(w->m, 0);
		while (w->state != 1) sysCondWait(w->c, 0);
		sysMutexUnlock(w->m);
		if (setjmp(w->exitTo) == 0) w->ret = w->fn(w->arg);
		sysMutexLock(w->m, 0);
		w->state = w->joinable ? 2 : 0;
		sysCondBroadcast(w->c);
		sysMutexUnlock(w->m);
	}
}
void ps3_thread_exit(uint64_t r) {
	if (t_self) { t_self->ret = (void *)(uintptr_t)r; longjmp(t_self->exitTo, 1); }
	lv2syscall1(41, r); for (;;) {}
}
void ps3_thread_trampoline(void *p) { start_t s = *(start_t *)p; free(p); void *r = s.fn(s.arg); ps3_thread_exit((uint64_t)(uintptr_t)r); }
int ps3_pthread_create(uint64_t *t, const void *attr, void *(*fn)(void *), void *arg) {
	struct A { size_t st; int det; }; const A *a = (const A *)attr;
	const u64 stack = a && a->st ? a->st : 0x100000;
	const int joinable = !(a && a->det);
	pool_lock();
	Worker *w = s_workers;
	while (w && !(w->state == 0 && w->stack >= stack)) w = w->next;
	bool fresh = !w;
	if (fresh) {
		w = (Worker *)calloc(1, sizeof(Worker));
		if (!w) { sysMutexUnlock(s_poolLock); return EAGAIN; }
		sys_mutex_attr_t ma; sysMutexAttrInitialize(ma); sysMutexCreate(&w->m, &ma);
		sys_cond_attr_t ca; sysCondAttrInitialize(ca); sysCondCreate(&w->c, w->m, &ca);
		w->stack = stack;
		w->next = s_workers;
		s_workers = w;
	}
	sysMutexLock(w->m, 0);
	w->fn = fn; w->arg = arg; w->ret = 0; w->joinable = joinable; w->state = 1;
	sysCondSignal(w->c);
	sysMutexUnlock(w->m);
	if (fresh && sysThreadCreate(&w->tid, worker_main, w, 1001, stack, 0, (char *)"sms")) {
		w->state = 0; sysMutexUnlock(s_poolLock); return EAGAIN;
	}
	sysMutexUnlock(s_poolLock);
	*t = (uint64_t)(uintptr_t)w;
	return 0; }
int ps3_pthread_join(uint64_t t, void **ret) {
	Worker *w = (Worker *)(uintptr_t)t;
	sysMutexLock(w->m, 0);
	while (w->state == 1) sysCondWait(w->c, 0);
	if (ret) *ret = w->ret;
	w->state = 0;
	sysMutexUnlock(w->m);
	return 0; }
int ps3_thread_detach(uint64_t t) {
	Worker *w = (Worker *)(uintptr_t)t;
	sysMutexLock(w->m, 0);
	w->joinable = 0;
	if (w->state == 2) w->state = 0;
	sysMutexUnlock(w->m);
	return 0; }
uint64_t ps3_thread_self(void) { if (t_self) return (uint64_t)(uintptr_t)t_self; u64 id = 0; lv2syscall1(48, (u64)&id); return id; }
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
extern "C" {
int ps3_thread_create(uint64_t *id, void (*entry)(void *), void *arg, uint64_t stack, int joinable) {
	sys_ppu_thread_t t = 0;
	if (sysThreadCreate(&t, entry, arg, 1001, stack ? stack : 0x40000, joinable ? THREAD_JOINABLE : 0, (char *)"sms_w")) return EAGAIN;
	*id = t; return 0; }
int ps3_thread_join(uint64_t id, uint64_t *ret) { u64 v = 0; int rc = sysThreadJoin((sys_ppu_thread_t)id, &v); if (ret) *ret = v; return rc; }
}
#include <unistd.h>
#include <sys/types.h>
extern "C" {
ssize_t pread(int fd, void *buf, size_t n, off_t off) {
	off_t cur = lseek(fd, 0, SEEK_CUR); if (lseek(fd, off, SEEK_SET) < 0) return -1;
	ssize_t r = read(fd, buf, n); lseek(fd, cur, SEEK_SET); return r; }
ssize_t readlink(const char *, char *, size_t) { errno = EINVAL; return -1; }
}
extern "C" void ps3_thread_set_self_prio(int prio)
{
	u64 me = 0;
	lv2syscall1(48, (u64)&me);  // sys_ppu_thread_get_id
	if (me) sysThreadSetPriority((sys_ppu_thread_t)me, prio);
}
