// The PS3 back end's internal header: what the 360 port's GX queue (xe_gx_queue.cpp, reused
// as it is) needs from the renderer, without Direct3D.
#ifndef XE_GX_H
#define XE_GX_H
#include "ps3_win.h"
#include "gx_internal.h"
#include <stdlib.h>
namespace gx {
namespace xe {

enum { EFB_W = 640, EFB_H = 528 };


// Constant registers the generated shaders read (xe_gx_hlsl.cpp writes them into the code).
enum {
	VC_XF = 0,        // c0-63 matrices, c64-95 normal matrix rows, c96-159 post matrices
	VC_NRM = 64,
	VC_POST = 96,
	VC_LIGHT = 160,   // 8 lights x 5: colour, A, K, position, direction
	VC_PROJ = 200,    // 2
	VC_VP = 202,      // 2
	VC_EFB = 204,
	VC_CHAN = 205,    // amb0, amb1, mat0, mat1
	VC_DEFMTX = 209,  // 3: the batch's default matrix indices, bytes 0-11
	VC_COUNT = 212,
	PC_TEVREG = 0,    // 4
	PC_KONST = 4,     // 4
	PC_TEXSCALE = 8,  // 8 (.xy)
	PC_TEXSIZE = 16,  // 8 (.xy)
	PC_ALPHAREF = 24,
	PC_FOG = 25,
	PC_FOGCOLOR = 26,
	PC_INDMTX = 27,   // 6
	PC_COUNT = 33,
};

extern double g_xeWait, g_xeTex, g_xeExec, g_xePresent;
extern double g_xeTexCreate, g_xeTexDecode, g_xeTexStore, g_xeTexMips;  // parts of uploads (spike lines)
struct XeClock {
	double* acc;
	double t0;
	explicit XeClock(double& a) : acc(&a), t0(monoSeconds()) {}
	~XeClock() { *acc += monoSeconds() - t0; }
};
// Adds its scope's time to `acc`, less what went to GPU waits, textures and packets meanwhile.
struct OwnClock {
	double* acc;
	double t0, w0, x0, e0;
	explicit OwnClock(double& a) : acc(&a), t0(monoSeconds()), w0(g_xeWait), x0(g_xeTex), e0(g_xeExec) {}
	~OwnClock() { *acc += monoSeconds() - t0 - (g_xeWait - w0) - (g_xeTex - x0) - (g_xeExec - e0); }
};
// Whether n bytes (4-byte aligned, a multiple of 4) are the same: the XDK's memcmp took 1.6 us for
// a 460-byte shader key on the console, a third of a draw's state work.
inline bool sameWords(const void* a, const void* b, size_t n)
{
	const uint32_t* x = (const uint32_t*)a;
	const uint32_t* y = (const uint32_t*)b;
	for (size_t i = 0; i < n / 4; i++)
		if (x[i] != y[i]) return false;
	return true;
}
// A growing buffer of plain data: std::vector's resize writes each new element one at a time on
// this compiler (12% of a Delfino frame on the console in the batch buffers).
template <class T> struct PodBuf {
	T* p;
	size_t n, cap;
	PodBuf() : p(NULL), n(0), cap(0) {}
	void resize(size_t want)
	{
		if (want > cap) {
			cap = want > 2 * cap ? want : 2 * cap;
			p = (T*)realloc(p, cap * sizeof(T));
		}
		n = want;
	}
	size_t size() const { return n; }
	bool empty() const { return n == 0; }
	void clear() { n = 0; }
	T& operator[](size_t i) { return p[i]; }
};
}  // namespace xe
// The render thread (xe_gx_queue.cpp; SMS_XE_GX_THREAD=0: none): where the GX core and everything below
// it runs. Without it, the game's thread.
bool xeGxThreaded();
extern double g_xeGameWait;  // seconds the game's thread waited for the render thread
double xeRenderIdleSeconds();  // the render thread's time waiting for commands
bool xeOnRenderThread();
uint32_t xeGameFrames();  // display copies the game has made
void xeGxStart(void (*init)(void*), void* arg);  // init runs where the core will
void xeCoreCall(void (*fn)(void*), void* arg);  // runs it there, after what came before; waits
void xeCorePostData(void (*fn)(const void*), const void* args, uint32_t n);  // the same, not waiting
void xeRenderShown(uint32_t frames);
void xeBenchFrame();
double xeSpikeMs();  // SMS_XE_SPIKES: frames longer than this are logged (0: none)
void xeApiMemoryWritten(const void* p, size_t n);  // the game wrote memory GX may have cached
// Threaded: what draw-sync callbacks read (xe_gx_render.cpp's snapshots, a frame old) and the
// write-backs the game's thread stores at its display copy.
void xeSnapPeek(int group, bool depth);
bool xeSnapPeekRead(uint32_t frame, int group, bool depth, int x, int y, uint32_t* v);
void xeSnapMetric(int slot);
bool xeSnapMetricRead(uint32_t frame, int slot, uint32_t* v);
bool xeSnapMetricLast(uint32_t frame, int slot, uint32_t* v);  // the render thread drained
void xeStoreWriteBacks(uint32_t frame);  // the bench's frame (xe_gx_render.cpp), on the game's thread  // the render thread showed a display copy
// gx_texture.cpp's arbitrary-mip test (carved into xe_gx_codec.cpp): how far a level is from a
// reduction of the one above it; a mean above kArbitraryMipThreshold marks levels drawn as an effect
float mipLevelDiff(const uint8_t* prev, uint32_t pw, uint32_t ph, const uint8_t* cur, uint32_t w, uint32_t h);
extern const float kArbitraryMipThreshold;
namespace xe {

}  // namespace xe
}  // namespace gx

#endif
