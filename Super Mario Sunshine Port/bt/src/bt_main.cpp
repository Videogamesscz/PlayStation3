// Test bench: the PS3 build's game + platform, on ppc64 big-endian Linux under qemu, no GPU.
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <malloc.h>
#include <time.h>
#include <signal.h>
#include <ucontext.h>
extern "C" int port_init(int argc, char** argv);
extern void SMS_main(void);
extern "C" unsigned ps3_frames_shown(void);
extern "C" int port_ps3_threads(char* b, int size);
extern "C" unsigned int port_vi_retraces_raw(void);
static double now_s() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static void* game(void*)
{
	static char a0[] = "sms"; static char* argv[] = {a0, NULL};
	port_init(1, argv);
	fprintf(stderr, "[bt] SMS_main\n");
	SMS_main();
	fprintf(stderr, "[bt] SMS_main returned\n");
	exit(0);
}
// SIGBUS from the Cell-like qemu: a floating-point load or store not word-aligned. Emulated here (so the run
// goes on) and each site counted once.
static unsigned long g_sites[512]; static unsigned g_nsites;
static bool fixup(ucontext_t* u)
{
	unsigned long nip = u->uc_mcontext.regs->nip;
	unsigned insn = *(unsigned*)nip;
	unsigned op = insn >> 26, rt = (insn >> 21) & 31, ra = (insn >> 16) & 31, rb = (insn >> 11) & 31;
	unsigned long* g = u->uc_mcontext.regs->gpr;
	double* f = (double*)u->uc_mcontext.fp_regs;
	unsigned long ea; int kind = -1; bool upd = false;  // kind: 0 lfs 1 lfd 2 stfs 3 stfd
	if (op >= 48 && op <= 55) { ea = (ra ? g[ra] : 0) + (long)(short)(insn & 0xFFFF); kind = (op - 48) / 2; upd = op & 1; }
	else if (op == 31) {
		unsigned xo = (insn >> 1) & 1023; ea = (ra ? g[ra] : 0) + g[rb];
		switch (xo) { case 535: kind = 0; break; case 567: kind = 0; upd = 1; break; case 599: kind = 1; break; case 631: kind = 1; upd = 1; break;
		case 663: kind = 2; break; case 695: kind = 2; upd = 1; break; case 727: kind = 3; break; case 759: kind = 3; upd = 1; break; }
	}
	if (kind < 0) return false;
	if (kind == 0) { float v; memcpy(&v, (void*)ea, 4); f[rt] = v; }
	else if (kind == 1) memcpy(&f[rt], (void*)ea, 8);
	else if (kind == 2) { float v = (float)f[rt]; memcpy((void*)ea, &v, 4); }
	else memcpy((void*)ea, &f[rt], 8);
	if (upd) g[ra] = ea;
	u->uc_mcontext.regs->nip = nip + 4;
	bool seen = false;
	for (unsigned i = 0; i < g_nsites; i++) if (g_sites[i] == nip) seen = true;
	if (!seen && g_nsites < 512) {
		g_sites[g_nsites++] = nip;
		unsigned long* sp = (unsigned long*)g[1];
		unsigned long c1 = 0, c2 = 0;
		if (sp && sp[0]) { c1 = ((unsigned long*)sp[0])[2]; unsigned long* s2 = (unsigned long*)sp[0]; if (s2[0]) c2 = ((unsigned long*)s2[0])[2]; }
		fprintf(stderr, "[bt] MISALIGNED FP %s at nip 0x%lx ea 0x%lx (lr 0x%lx, callers 0x%lx 0x%lx)\n", kind == 0 ? "lfs" : kind == 1 ? "lfd" : kind == 2 ? "stfs" : "stfd", nip, ea, u->uc_mcontext.regs->link, c1, c2);
	}
	return true;
}
static void crash(int sig, siginfo_t* si, void* uc)
{
	if (sig == SIGBUS && fixup((ucontext_t*)uc)) return;
	ucontext_t* u = (ucontext_t*)uc;
	unsigned long nip = u->uc_mcontext.regs->nip, lr = u->uc_mcontext.regs->link;
	fprintf(stderr, "[bt] CRASH signal %d addr %p nip 0x%lx lr 0x%lx r1 0x%lx\n", sig, si->si_addr, nip, lr, u->uc_mcontext.regs->gpr[1]);
	unsigned long* sp = (unsigned long*)u->uc_mcontext.regs->gpr[1];
	for (int i = 0; i < 24 && sp; i++) { unsigned long* next = (unsigned long*)sp[0]; if (!next || next <= sp) break; fprintf(stderr, "[bt]   frame lr 0x%lx\n", next[2]); sp = next; }
	_exit(3);
}
int main(int argc, char** argv)
{
	mallopt(M_MMAP_THRESHOLD, 32 << 20); mallopt(M_TOP_PAD, 64 << 20);  // everything from brk: below 4 GiB, as on the PS3
	struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = crash; sa.sa_flags = SA_SIGINFO;
	sigaction(SIGSEGV, &sa, 0); sigaction(SIGBUS, &sa, 0); sigaction(SIGILL, &sa, 0); sigaction(SIGFPE, &sa, 0); sigaction(SIGABRT, &sa, 0); sigaction(SIGTRAP, &sa, 0);
	setenv("SMS_MEM_MB", "56", 0);
	setenv("SMS_XE_GX_THREAD", "0", 1);
	setenv("SMS_DISC_IMAGE", getenv("BT_ISO") ? getenv("BT_ISO") : "/home/claude/ngage/bt/GMSE01.iso", 1);
	setenv("HOME", "/home/claude/ngage/bt/home", 1);
	setenv("XDG_DATA_HOME", "/home/claude/ngage/bt/home", 1);
	setenv("XDG_CONFIG_HOME", "/home/claude/ngage/bt/home", 1);
	setenv("SMS_DATA_DIR", "/home/claude/ngage/bt/home", 1);
	const double limit = getenv("BT_SECONDS") ? atof(getenv("BT_SECONDS")) : 120;
	pthread_attr_t a; pthread_attr_init(&a);
	size_t ss = 8 << 20; void* stk = memalign(65536, ss);
	pthread_attr_setstack(&a, stk, ss);
	pthread_t t; pthread_create(&t, &a, game, NULL);
	const double t0 = now_s();
	unsigned last = 0; int still = 0;
	for (int s = 1;; s++) {
		sleep(1);
		unsigned f = ps3_frames_shown();
		fprintf(stderr, "[bt] t=%.0f s frames %u retraces %u\n", now_s() - t0, f, port_vi_retraces_raw());
		if (f == last) { if (++still == 15) { static char b[8192]; port_ps3_threads(b, sizeof b); fputs(b, stderr); } } else { still = 0; last = f; }
		if (now_s() - t0 > limit) { fprintf(stderr, "[bt] time limit\n"); static char b[8192]; port_ps3_threads(b, sizeof b); fputs(b, stderr); _exit(0); }
	}
}
