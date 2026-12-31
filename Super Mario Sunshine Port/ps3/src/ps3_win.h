/* The handful of Win32/XDK calls the 360 port's portable PowerPC code uses (GX queue, log),
 * on LV2 through ps3_compat.h. Events are auto-reset, as the 360 code creates them. */
#ifndef PS3_WIN_H
#define PS3_WIN_H
#include "ps3_compat.h"
#include <stdlib.h>
#include <malloc.h>
typedef int32_t LONG; typedef uint32_t DWORD; typedef uint16_t WORD; typedef int BOOL; typedef void* LPVOID;
#define WINAPI
#define INFINITE 0xFFFFFFFFu
#define WAIT_OBJECT_0 0
#define WAIT_TIMEOUT 258
#define CREATE_SUSPENDED 4
#define MAXULONG_PTR (~(uintptr_t)0)
#define PAGE_READWRITE 4
#define MEM_LARGE_PAGES 0
#define FALSE 0
#define TRUE 1
struct ps3_event { uint32_t m, c; volatile int set; int is_thread; uint64_t tid;
	DWORD (*fn)(void*); void* arg; uint32_t stack; };
typedef ps3_event* HANDLE;
static inline HANDLE CreateEvent(void*, BOOL, BOOL init, void*) {
	HANDLE h = (HANDLE)calloc(1, sizeof(ps3_event)); h->m = ps3_mutex_create(0); h->c = ps3_cond_create(h->m); h->set = init; return h; }
static inline BOOL SetEvent(HANDLE h) { ps3_mutex_lock(h->m, 0); h->set = 1; ps3_cond_signal(h->c); ps3_mutex_unlock(h->m); return 1; }
static inline DWORD WaitForSingleObject(HANDLE h, DWORD ms) {
	ps3_mutex_lock(h->m, 0);
	while (!h->set) {
		if (ms == INFINITE) ps3_cond_wait(h->c, 0);
		else if (ps3_cond_wait(h->c, (uint64_t)(ms ? ms : 1) * 1000) != 0 && !h->set) { ps3_mutex_unlock(h->m); return WAIT_TIMEOUT; }
	}
	h->set = 0; ps3_mutex_unlock(h->m); return WAIT_OBJECT_0; }
static inline BOOL CloseHandle(HANDLE) { return 1; }
static inline void ps3_win_thread_entry(void* p) { HANDLE h = (HANDLE)p; h->fn(h->arg); ps3_thread_exit(0); }
static inline HANDLE CreateThread(void*, size_t stack, DWORD (*fn)(void*), void* arg, DWORD flags, DWORD* id) {
	HANDLE h = (HANDLE)calloc(1, sizeof(ps3_event)); h->is_thread = 1; h->fn = fn; h->arg = arg; h->stack = stack ? stack : 256 << 10;
	if (!(flags & CREATE_SUSPENDED)) ps3_thread_create(&h->tid, ps3_win_thread_entry, h, h->stack, 0);
	if (id) *id = (DWORD)(uintptr_t)h; /* the id is set by the thread itself: see GetCurrentThreadId */
	return h; }
static inline DWORD ResumeThread(HANDLE h) { ps3_thread_create(&h->tid, ps3_win_thread_entry, h, h->stack, 0); return 0; }
static inline void XSetThreadProcessor(HANDLE, int) {}
static inline BOOL SetThreadPriority(HANDLE, int) { return 1; }
static inline DWORD GetCurrentThreadId(void) { return (DWORD)ps3_thread_self(); }
static inline void SwitchToThread(void) { ps3_thread_yield(); }
static inline void Sleep(DWORD ms) { ps3_usleep_raw(ms * 1000); }
typedef struct { uint32_t m; } CRITICAL_SECTION;
static inline void InitializeCriticalSection(CRITICAL_SECTION* c) { c->m = ps3_mutex_create(1); }
static inline void EnterCriticalSection(CRITICAL_SECTION* c) { ps3_mutex_lock(c->m, 0); }
static inline void LeaveCriticalSection(CRITICAL_SECTION* c) { ps3_mutex_unlock(c->m); }
static inline LONG InterlockedIncrement(volatile LONG* p) { return __sync_add_and_fetch(p, 1); }
static inline LONG InterlockedDecrement(volatile LONG* p) { return __sync_sub_and_fetch(p, 1); }
static inline LONG InterlockedExchange(volatile LONG* p, LONG v) { return __sync_lock_test_and_set(p, v); }
static inline LONG InterlockedCompareExchange(volatile LONG* p, LONG x, LONG c) { return __sync_val_compare_and_swap(p, c, x); }
#define __lwsync() __asm__ volatile("lwsync" ::: "memory")
#define __sync() __asm__ volatile("sync" ::: "memory")
typedef struct { size_t dwAvailPhys, dwTotalPhys; } MEMORYSTATUS;
static inline void GlobalMemoryStatus(MEMORYSTATUS* m) { m->dwAvailPhys = 0; m->dwTotalPhys = 256u << 20; }
static inline void* XPhysicalAlloc(size_t n, uintptr_t, size_t align, int) { return memalign(align ? align : 128, n); }
#endif
