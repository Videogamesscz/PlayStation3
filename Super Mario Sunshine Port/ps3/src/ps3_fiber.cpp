// Fibers for the game's OS threads on the PS3 (as the Xbox 360 port, xenon/platform/xe_fiber.cpp): every
// OSThread runs on the game's lv2 thread and a switch is a user-mode register swap. With an lv2 thread per
// OSThread, lv2's strict priorities on two hardware threads starved the threads waiting their turn (and the
// clock), and a thread switch cost a kernel wake-up.
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <malloc.h>
#ifdef __linux__
#include <sys/mman.h>
#endif

extern "C" {
void ps3_fiber_swap(void** save_sp, void* next_sp);
extern char ps3_fiber_tramp_code[];
}
__asm__(R"ASM(
	.section ".text"
	.align 2
	.globl ps3_fiber_swap
	.section ".opd","aw"
	.align 3
ps3_fiber_swap:
	.quad .L.ps3_fiber_swap,.TOC.@tocbase,0
	.previous
	.type ps3_fiber_swap, @function
.L.ps3_fiber_swap:
	stdu 1,-640(1)
	mflr 0
	std 0,112(1)
	mfcr 0
	std 0,120(1)
	std 2,128(1)
	mfspr 0,256
	std 0,424(1)
	std 14,136(1)
	std 15,144(1)
	std 16,152(1)
	std 17,160(1)
	std 18,168(1)
	std 19,176(1)
	std 20,184(1)
	std 21,192(1)
	std 22,200(1)
	std 23,208(1)
	std 24,216(1)
	std 25,224(1)
	std 26,232(1)
	std 27,240(1)
	std 28,248(1)
	std 29,256(1)
	std 30,264(1)
	std 31,272(1)
	stfd 14,280(1)
	stfd 15,288(1)
	stfd 16,296(1)
	stfd 17,304(1)
	stfd 18,312(1)
	stfd 19,320(1)
	stfd 20,328(1)
	stfd 21,336(1)
	stfd 22,344(1)
	stfd 23,352(1)
	stfd 24,360(1)
	stfd 25,368(1)
	stfd 26,376(1)
	stfd 27,384(1)
	stfd 28,392(1)
	stfd 29,400(1)
	stfd 30,408(1)
	stfd 31,416(1)
	li 5,432
	stvx 20,1,5
	li 5,448
	stvx 21,1,5
	li 5,464
	stvx 22,1,5
	li 5,480
	stvx 23,1,5
	li 5,496
	stvx 24,1,5
	li 5,512
	stvx 25,1,5
	li 5,528
	stvx 26,1,5
	li 5,544
	stvx 27,1,5
	li 5,560
	stvx 28,1,5
	li 5,576
	stvx 29,1,5
	li 5,592
	stvx 30,1,5
	li 5,608
	stvx 31,1,5
	std 1,0(3)
	mr 1,4
	ld 14,136(1)
	ld 15,144(1)
	ld 16,152(1)
	ld 17,160(1)
	ld 18,168(1)
	ld 19,176(1)
	ld 20,184(1)
	ld 21,192(1)
	ld 22,200(1)
	ld 23,208(1)
	ld 24,216(1)
	ld 25,224(1)
	ld 26,232(1)
	ld 27,240(1)
	ld 28,248(1)
	ld 29,256(1)
	ld 30,264(1)
	ld 31,272(1)
	lfd 14,280(1)
	lfd 15,288(1)
	lfd 16,296(1)
	lfd 17,304(1)
	lfd 18,312(1)
	lfd 19,320(1)
	lfd 20,328(1)
	lfd 21,336(1)
	lfd 22,344(1)
	lfd 23,352(1)
	lfd 24,360(1)
	lfd 25,368(1)
	lfd 26,376(1)
	lfd 27,384(1)
	lfd 28,392(1)
	lfd 29,400(1)
	lfd 30,408(1)
	lfd 31,416(1)
	li 5,432
	lvx 20,1,5
	li 5,448
	lvx 21,1,5
	li 5,464
	lvx 22,1,5
	li 5,480
	lvx 23,1,5
	li 5,496
	lvx 24,1,5
	li 5,512
	lvx 25,1,5
	li 5,528
	lvx 26,1,5
	li 5,544
	lvx 27,1,5
	li 5,560
	lvx 28,1,5
	li 5,576
	lvx 29,1,5
	li 5,592
	lvx 30,1,5
	li 5,608
	lvx 31,1,5
	ld 0,424(1)
	mtspr 256,0
	ld 2,128(1)
	ld 0,120(1)
	mtcrf 0xff,0
	ld 0,112(1)
	mtlr 0
	addi 1,1,640
	blr
	.size ps3_fiber_swap,.-.L.ps3_fiber_swap
	.globl ps3_fiber_tramp_code
	.align 3
ps3_fiber_tramp_code:
	mr 3,15
	ld 0,0(14)
	ld 2,8(14)
	mtctr 0
	bctrl
	trap
)ASM");

namespace {
struct Fiber {
	void* sp;
	void* stack;
	unsigned size;
	Fiber* next;
};
Fiber* g_pool;  // ended fibers, their stacks kept
Fiber g_main;
Fiber* g_current;
}

extern "C" {
int xe_fibers_enabled(void)
{
	const char* e = getenv("SMS_OS_FIBERS");
	return !(e && e[0] == '0');
}
void* xe_fiber_from_thread(void)
{
	g_current = &g_main;
	return &g_main;
}
void* xe_fiber_current(void) { return g_current; }
void* xe_fiber_create(unsigned stack, void (*fn)(void*), void* arg)
{
	if (stack < (1u << 20)) stack = 1u << 20;
	Fiber* f = NULL;
	for (Fiber** pp = &g_pool; *pp; pp = &(*pp)->next)
		if ((*pp)->size >= stack) { f = *pp; *pp = f->next; break; }
	if (!f) {
		f = (Fiber*)calloc(1, sizeof(Fiber));
		char* s0 = (char*)memalign(65536, stack);
		if (!f || !s0) { free(f); free(s0); return NULL; }
		f->stack = s0;
		f->size = stack;
#ifdef __linux__  // test bench: a guard page under the stack (an overflow faults at once)
		mprotect(s0, 65536, PROT_NONE);
#endif
	}
	stack = f->size;
	char* s = (char*)f->stack;
	memset(s + stack - 4096, 0, 4096);
	uintptr_t top = ((uintptr_t)s + stack - 128) & ~(uintptr_t)15;  // the first function's caller frame
	uint64_t* fr = (uint64_t*)(top - 640);                          // the frame ps3_fiber_swap pops
	memset(fr, 0, 640);
	uint64_t toc;
	__asm__ volatile("mr %0,2" : "=r"(toc));
	fr[112 / 8] = (uint64_t)(uintptr_t)ps3_fiber_tramp_code;  // "returns" into the trampoline
	fr[128 / 8] = toc;
	fr[136 / 8] = (uint64_t)(uintptr_t)fn;   // r14: fn's descriptor
	fr[144 / 8] = (uint64_t)(uintptr_t)arg;  // r15
	*(uint64_t*)top = 0;                     // end of the back chain
	f->sp = fr;
	return f;
}
void xe_fiber_switch(void* to)
{
	Fiber* next = (Fiber*)to;
	Fiber* cur = g_current;
	if (!next || next == cur) return;
	g_current = next;
	ps3_fiber_swap(&cur->sp, next->sp);
}
void xe_fiber_delete(void* p)
{
	// The stack is kept and handed to a later fiber (as Pikmin-PS3-Port keeps its threads' stacks):
	// GameCube code may still use what an ended thread left on its stack, so freeing it to the heap
	// let the heap's own records be overwritten.
	Fiber* f = (Fiber*)p;
	if (!f || f == &g_main || f == g_current) return;
	f->sp = NULL;
	f->next = g_pool;
	g_pool = f;
}
}
