#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <sys/mman.h>
#include <pthread.h>
#include <unistd.h>
#include <time.h>
#include <math.h>
#include "gpu/gpu_cp.h"
namespace ps3pik {
gpu::Listener* startRenderer(gpu::CommandProcessor&, gpu::Memory&) { return nullptr; }
bool readEfb(uint32_t* out, uint32_t, uint32_t) { *out = 0; return false; }
}
extern "C" {
char g_ps3LastLine[200];
volatile unsigned g_ps3LogLines;
int gPs3Trace;
void ps3b_log_write(const char* s) { fputs(s, stderr); g_ps3LogLines++; }
void ps3b_log_flush(void) {}
void ps3_trace(const char*) {}
void ps3_watchdog_file(const char*) {}
void ps3_trace_ring_dump(const char*) {}
int ps3_rsx_report(char* b, int) { b[0] = 0; return 0; }
void* ps3_mem_alloc(size_t n) { void* p = mmap((void*)0x70000000, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0); if (p == MAP_FAILED) { fprintf(stderr, "[bt] MEM1 mmap failed\n"); abort(); } return p; }
void ps3_thread_set_self_prio(int) {}
static void (*g_fill)(void*, uint8_t*, int);
static void* audio(void*)
{
	static uint8_t buf[480 * 4];
	for (;;) { usleep(10000); if (g_fill) g_fill(NULL, buf, sizeof buf); }
	return NULL;
}
int xe_audio_open(void (*fill)(void*, uint8_t*, int), int)
{
	g_fill = fill; pthread_t t; pthread_create(&t, NULL, audio, NULL); return 1;
}
// pad: A pressed now and then (BT_PRESS: seconds of the first press; again every 6 s)
union SDL_Event;
static void (*g_cb)(const SDL_Event*);
struct ButtonEvent { unsigned type, timestamp; int which; unsigned char button, state, p1, p2; };
void sms_gx_set_event_callback(void (*cb)(const SDL_Event*)) { g_cb = cb; }
void sms_gx_pump_events(void)
{
	static double t0; timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); double t = ts.tv_sec + ts.tv_nsec * 1e-9;
	if (!t0) t0 = t;
	const double first = getenv("BT_PRESS") ? atof(getenv("BT_PRESS")) : 20;
	double e = t - t0 - first;
	bool down = e >= 0 && fmod(e, 6.0) < 0.3;
	static bool was;
	if (down != was && g_cb) {
		ButtonEvent b; memset(&b, 0, sizeof b); b.type = down ? 0x651 : 0x652; b.button = 0; b.state = down;
		g_cb((const SDL_Event*)&b);
		fprintf(stderr, "[bt] A %s at %.1f s\n", down ? "down" : "up", t - t0);
	}
	was = down;
}
int sms_gx_rumble(unsigned short) { return 0; }
void sms_gx_rumble_shutdown(void) {}
}
extern "C" {
static pthread_mutex_t g_mt[64]; static unsigned g_nm;
int ps3b_mutex_create(unsigned int* out) { pthread_mutex_init(&g_mt[g_nm], 0); *out = g_nm++; return 0; }
void ps3b_mutex_lock(unsigned int m) { pthread_mutex_lock(&g_mt[m]); }
void ps3b_mutex_unlock(unsigned int m) { pthread_mutex_unlock(&g_mt[m]); }
void ps3b_sleep_us(unsigned int us) { usleep(us); }
struct BtT { void (*e)(void*); void* a; };
static void* btt(void* p) { BtT b = *(BtT*)p; delete (BtT*)p; b.e(b.a); return 0; }
int ps3b_thread_create(void (*e)(void*), void* a, int, unsigned int, const char*) { pthread_t t; return pthread_create(&t, 0, btt, new BtT{e, a}); }
}
