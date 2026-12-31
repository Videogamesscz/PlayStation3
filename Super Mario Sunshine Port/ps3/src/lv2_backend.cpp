// The ps3b_* system layer Pikmin-PS3-Port's console and RSX renderer use (pik/backend/ps3_backend.h),
// on PSL1GHT and lv2: locks, threads, time, memory, the log (stderr's sms.log and the boot console
// on screen), files and the controllers.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <ppu-types.h>
#include <ppu-lv2.h>
#include <sys/mutex.h>
#include <sys/cond.h>
#include <sys/thread.h>
#include <sys/systime.h>
#include <sys/file.h>
#include <sys/memory.h>
#include <io/pad.h>
#include "../pik/backend/ps3_backend.h"

extern volatile int g_ps3_exit;  // lv2_main.cpp

extern "C" {
void ps3b_console_append(const char* text);

int ps3b_mutex_create(unsigned int* out)
{
	sys_mutex_attr_t a;
	sysMutexAttrInitialize(a);
	a.attr_recursive = SYS_MUTEX_ATTR_RECURSIVE;
	sys_mutex_t m = 0;
	int r = sysMutexCreate(&m, &a);
	*out = (unsigned)m;
	return r;
}
void ps3b_mutex_lock(unsigned int m) { sysMutexLock((sys_mutex_t)m, 0); }
void ps3b_mutex_unlock(unsigned int m) { sysMutexUnlock((sys_mutex_t)m); }
int ps3b_cond_create(unsigned int* out, unsigned int mutex)
{
	sys_cond_attr_t a;
	sysCondAttrInitialize(a);
	sys_cond_t c = 0;
	int r = sysCondCreate(&c, (sys_mutex_t)mutex, &a);
	*out = (unsigned)c;
	return r;
}
int ps3b_cond_wait(unsigned int c, unsigned int timeout) { return sysCondWait((sys_cond_t)c, timeout) == 0 ? 0 : 1; }
void ps3b_cond_signal(unsigned int c) { sysCondSignal((sys_cond_t)c); }
void ps3b_cond_broadcast(unsigned int c) { sysCondBroadcast((sys_cond_t)c); }
int ps3b_thread_create(void (*entry)(void*), void* arg, int prio, unsigned int stack, const char* name)
{
	sys_ppu_thread_t t;
	return sysThreadCreate(&t, entry, arg, prio, stack ? stack : 0x10000, 0, (char*)name);
}
void ps3b_thread_exit(void)
{
	sysThreadExit(0);
	for (;;) {}
}
void ps3b_sleep_us(unsigned int us) { sysUsleep(us); }
unsigned long long ps3b_timebase(void)
{
	unsigned long long t;
	do {
		t = __builtin_ppc_get_timebase();
	} while ((unsigned)t == 0);
	return t;
}
unsigned long long ps3b_timebase_freq(void) { return sysGetTimebaseFrequency(); }
void* ps3b_memalign(unsigned int align, unsigned int size) { return memalign(align, size); }
void ps3b_free(void* p) { free(p); }

// The log: sms.log in the game folder (written straight through lv2, so the last lines before a crash
// are there), the TTY (RPCS3's log) and the boot console on screen.
static int s_logFd = -1;
static unsigned s_logLock;
extern int gPs3Trace;
char g_ps3LastLine[200];  // the last line logged (the watchdog's file shows it)
volatile unsigned g_ps3LogLines;
// Trace ring (PS3 Sunshine): with gPs3TraceRing on, "[trace]" lines are kept in memory (the last 1024) and
// written out only when the RSX is stuck (ps3_trace_ring_dump), so tracing every draw costs no disk writes.
int gPs3TraceRing = 0;
static char s_ring[1024][176];
static unsigned s_ringNext;
void ps3_trace_ring_dump(const char* why);
void ps3b_log_write(const char* text)
{
	if (gPs3TraceRing && !strncmp(text, "[trace]", 7)) {
		strncpy(s_ring[s_ringNext % 1024], text, 175);
		s_ringNext++;
		return;
	}
	strncpy(g_ps3LastLine, text, sizeof g_ps3LastLine - 1);
	g_ps3LogLines++;
	if (!s_logLock) ps3b_mutex_create(&s_logLock);
	ps3b_mutex_lock(s_logLock);
	if (s_logFd < 0) {
		s32 fd;
		if (sysLv2FsOpen("/dev_hdd0/game/SMSP00001/USRDIR/sms.log", SYS_O_WRONLY | SYS_O_CREAT | SYS_O_APPEND, &fd, 0666, NULL, 0) == 0) s_logFd = fd;
	}
	const size_t n = strlen(text);
	if (s_logFd >= 0) {
		u64 w;
		sysLv2FsWrite(s_logFd, text, n, &w);
		if (gPs3Trace > 0) sysLv2FsFsync(s_logFd);  // (tracing: each line on the disk at once)
	}
	ps3b_mutex_unlock(s_logLock);
	fputs(text, stderr);
	ps3b_console_append(text);
}
int ps3_file_exists(const char* path)
{
	sysFSStat st;
	return sysLv2FsStat(path, &st) == 0;
}
void ps3_trace_ring_dump(const char* why)
{
	static int dumped;
	if (dumped++ || !gPs3TraceRing) return;
	gPs3TraceRing = 0;
	char b[200];
	const unsigned n = s_ringNext < 1024 ? s_ringNext : 1024;
	snprintf(b, sizeof b, "[trace] ---- the last %u trace lines (%s) ----\n", n, why);
	ps3b_log_write(b);
	for (unsigned i = s_ringNext - n; i != s_ringNext; i++) ps3b_log_write(s_ring[i % 1024]);
	ps3b_log_write("[trace] ---- end ----\n");
	ps3b_log_flush();
}
// The watchdog's own file, written without any lock (another thread may hold the log's): overwritten
// each time, synced at once.
void ps3_watchdog_file(const char* text)
{
	s32 fd;
	if (sysLv2FsOpen("/dev_hdd0/game/SMSP00001/USRDIR/watchdog.txt", SYS_O_WRONLY | SYS_O_CREAT | SYS_O_TRUNC, &fd, 0666, NULL, 0) != 0) return;
	u64 w;
	sysLv2FsWrite(fd, text, strlen(text), &w);
	sysLv2FsFsync(fd);
	sysLv2FsClose(fd);
}
// To the disk (lv2's file cache is lost on a hard power-off): once a second from the main thread.
void ps3b_log_flush(void)
{
	if (s_logFd >= 0) sysLv2FsFsync(s_logFd);
}
void ps3b_log_memory(const char* when)
{
	struct { u32 total, available; } m __attribute__((aligned(8)));
	lv2syscall1(352, (u64)(uintptr_t)&m);  // sys_memory_get_user_memory_size
	{
		char b[128];
		snprintf(b, sizeof b, "[mem] %s: %u KB free of %u KB\n", when, (unsigned)(m.available >> 10), (unsigned)(m.total >> 10));
		ps3b_log_write(b);
	}
}
int ps3b_file_exists(const char* path)
{
	sysFSStat st;
	return sysLv2FsStat(path, &st) == 0;
}
int ps3b_file_open_rw(const char* path, int create)
{
	s32 fd;
	return sysLv2FsOpen(path, SYS_O_RDWR | (create ? SYS_O_CREAT : 0), &fd, 0666, NULL, 0) == 0 ? fd : -1;
}
int ps3b_file_pwrite(int fd, const void* buf, unsigned long long off, unsigned int len)
{
	u64 pos, n = 0;
	if (sysLv2FsLSeek64(fd, off, 0, &pos) != 0 || sysLv2FsWrite(fd, buf, len, &n) != 0) return -1;
	return (int)n;
}
void ps3b_file_close(int fd) { sysLv2FsClose(fd); }
const char* ps3b_work_dir(void) { return "/dev_hdd0/game/SMSP00001/USRDIR"; }
int ps3b_exit_requested(void) { return g_ps3_exit; }
void ps3b_exit(int code)
{
	fflush(stderr);
	exit(code);
}

static bool s_padInit;
void ps3b_pad_init(void)
{
	if (!s_padInit) {
		ioPadInit(7);
		s_padInit = true;
	}
}
void ps3b_pad_read(int port, Ps3bPad* out)
{
	memset(out, 0, sizeof *out);
	out->lx = out->ly = out->rx = out->ry = 128;
	ps3b_pad_init();
	padInfo info;
	padData d;
	if (ioPadGetInfo(&info) != 0 || !info.status[port]) return;
	memset(&d, 0, sizeof d);
	if (ioPadGetData(port, &d) != 0) return;
	static Ps3bPad last[7];
	if (d.len == 0) {  // nothing new since the last read
		*out = last[port];
		out->connected = 1;
		return;
	}
	unsigned b = 0;
	if (d.BTN_LEFT) b |= PS3B_BTN_LEFT;
	if (d.BTN_DOWN) b |= PS3B_BTN_DOWN;
	if (d.BTN_RIGHT) b |= PS3B_BTN_RIGHT;
	if (d.BTN_UP) b |= PS3B_BTN_UP;
	if (d.BTN_START) b |= PS3B_BTN_START;
	if (d.BTN_R3) b |= PS3B_BTN_R3;
	if (d.BTN_L3) b |= PS3B_BTN_L3;
	if (d.BTN_SELECT) b |= PS3B_BTN_SELECT;
	if (d.BTN_SQUARE) b |= PS3B_BTN_SQUARE;
	if (d.BTN_CROSS) b |= PS3B_BTN_CROSS;
	if (d.BTN_CIRCLE) b |= PS3B_BTN_CIRCLE;
	if (d.BTN_TRIANGLE) b |= PS3B_BTN_TRIANGLE;
	if (d.BTN_R1) b |= PS3B_BTN_R1;
	if (d.BTN_L1) b |= PS3B_BTN_L1;
	if (d.BTN_R2) b |= PS3B_BTN_R2;
	if (d.BTN_L2) b |= PS3B_BTN_L2;
	out->connected = 1;
	out->buttons = b;
	out->lx = d.ANA_L_H;
	out->ly = d.ANA_L_V;
	out->rx = d.ANA_R_H;
	out->ry = d.ANA_R_V;
	out->l2 = d.BTN_L2 ? 255 : 0;
	out->r2 = d.BTN_R2 ? 255 : 0;
	last[port] = *out;
}
}
extern "C" void ps3_trace(const char* what)
{
	if (gPs3Trace <= 0) return;
	char b[200];
	snprintf(b, sizeof b, "%s\n", what);
	ps3b_log_write(b);
}
