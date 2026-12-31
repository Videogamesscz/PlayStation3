// The GX API's way to the RSX on the PS3. gx_api.cpp (with the 360 port's patch 17) encodes every
// GX call into the register writes the SDK sends, and reaches the hardware only through the xeApi*
// functions here; the game's direct pipe writes (GXBegin data, J3D's packets) collect in the
// write-gather buffer (patch 18). Here all of it becomes the GameCube's own command stream (BP, CP
// and XF loads, display list calls, primitives) for Pikmin-PS3-Port's command processor
// (pik/gpu/gpu_cp.cpp), whose RSX renderer (pik/rsx) draws it: TEV set-ups become RSX fragment
// programs, the XF set-up vertex programs, EFB copies textures, and display copies frames.
//
// Addresses in the stream: MEM1 (the game's memory, port patch 04) as offsets from its base, as the
// GameCube's physical addresses; display lists and vertex arrays set from the API as the PS3's own
// (32-bit) pointers.
#include "xe_gx.h"
#include "port_os.h"
#include "gpu/gpu_cp.h"
#include "backend/ps3_backend.h"
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern "C" {
unsigned int port_vi_retraces_raw(void);  // (VIGetRetraceCount delivers interrupts: only on the game's thread)
extern unsigned ps3_gx_api_calls;
extern uint8_t* GXPC_PipeBuf;
extern uint32_t GXPC_PipeLen, GXPC_PipeFast;
int port_audio_dsp_reply_ready(void);
void port_irq_check(void);
void ps3b_log_write(const char* text);
}
namespace ps3pik {
gpu::Listener* startRenderer(gpu::CommandProcessor& cp, gpu::Memory& memory);  // pik_start.cpp
bool readEfb(uint32_t* out, uint32_t x, uint32_t y);
}

extern int gPs3Trace;
namespace gx {
State g_api;
double g_xeGameWait;
extern bool g_xePipeOwn;  // gx_fifo.cpp (patch 18)
extern void (*drawSyncCallback)(uint16_t);

namespace {
enum { kGamePipeBytes = 32 << 10 };
uint8_t s_gamePipe[kGamePipeBytes];
gpu::CommandProcessor s_cp;
gpu::Listener* s_renderer;
bool s_ready;
uint32_t s_frames;
void (*s_apiDrawSync)(uint16_t);

uint8_t* s_mem1;     // MEM1 as the renderer sees it (taken at GXPC_InitAuto)
uint32_t s_mem1Size;
// a pointer as the GameCube's physical address when it is in MEM1, else as itself
uint32_t gcAddr(const void* p)
{
	const uintptr_t a = (uintptr_t)p, b = (uintptr_t)s_mem1;
	if (b && a >= b && a < b + s_mem1Size) return uint32_t(a - b);
	return uint32_t(a);
}

// ------------------------------------------------------------------ handles
// GX addresses of 26 bits (textures, TLUTs, copies) cannot name memory outside MEM1. MEM1 is kept to
// 56 MiB (SMS_MEM_MB, lv2_main.cpp); a pointer outside it gets a handle in the 8 MiB above (one per
// 32 bytes, reused in turn), and reads at a handle go to its pointer.
enum : uint32_t { kHandleBase = 56u << 20, kHandleEnd = 64u << 20, kSlots = (kHandleEnd - kHandleBase) >> 5, kHash = 1u << 16 };
const void* s_handlePtr[kSlots];
uint32_t s_hashKey[kHash], s_hashSlot[kHash];  // pointer (32-bit) -> slot + 1
uint32_t s_nextSlot;
volatile int s_handleLock;
void lockH() { while (__sync_lock_test_and_set(&s_handleLock, 1)) {} }
void unlockH() { __sync_lock_release(&s_handleLock); }
const uint8_t* handlePtr(uint32_t a)
{
	if (a < kHandleBase || a >= kHandleEnd || (a & 31)) return NULL;
	return (const uint8_t*)s_handlePtr[(a - kHandleBase) >> 5];
}

class GameMemory : public gpu::Memory {
public:
	const gpu::u8* read(gpu::u32 a, gpu::u32 size, gpu::MemKind kind) override
	{
		const uint8_t* base = s_mem1;
		const uint32_t msize = s_mem1Size;
		if (kind == gpu::MEM_TEXTURE || kind == gpu::MEM_TLUT) {
			a &= 0x3FFFFFF;
			if (a >= kHandleBase) return handlePtr(a);
			if (!a || uint64_t(a) + size > msize) return NULL;
			return base + a;
		}
		if (a >= kHandleBase && a < kHandleEnd) return handlePtr(a);
		if (a < msize) return uint64_t(a) + size <= msize ? base + a : NULL;
		if ((a & 0xC0000000u) == 0x80000000u && (a & 0x3FFFFFFu) < msize) return base + (a & 0x3FFFFFFu);  // a GameCube cached address
		return (const gpu::u8*)(uintptr_t)a;  // the PS3's own pointer (all below 4 GiB)
	}
} s_memory;

class Events : public gpu::Listener {
public:
	gpu::VertexDetail vertexDetail() override { return s_renderer ? s_renderer->vertexDetail() : gpu::VERTICES_NONE; }
	bool drawRuns() override { return s_renderer && s_renderer->drawRuns(); }
	void draw(const gpu::DrawCall& c) override
	{
		if (s_renderer) s_renderer->draw(c);
	}
	void copy(const gpu::CopyInfo& info) override
	{
		if (s_renderer) s_renderer->copy(info);
		if (!info.toXfb) return;
		s_frames++;
		g_displayFrames = s_frames;
		gpu::Stats& st = s_cp.stats();
		static gpu::u64 d0, v0;
		if (s_frames == 1 || s_frames % 300 == 0) {
			char b[160];
			snprintf(b, sizeof b, "[gx] frame %u: %u draws, %u vertices this frame\n", s_frames, unsigned(st.draws - d0), unsigned(st.vertices - v0));
			ps3b_log_write(b);
		}
		d0 = st.draws;
		v0 = st.vertices;
	}
	void badCommand(gpu::u8 op, const gpu::u8*, gpu::u32 avail, bool inDl) override
	{
		static int n;
		if (n++ < 10) {
			char b[128];
			snprintf(b, sizeof b, "[gx] bad command 0x%02x (%u bytes left%s)\n", op, avail, inDl ? ", in a display list" : "");
			ps3b_log_write(b);
		}
	}
	void memoryFailed(gpu::u32 a, gpu::u32 size, gpu::MemKind kind) override
	{
		static int n;
		if (n++ < 20) {
			char b[128];
			snprintf(b, sizeof b, "[gx] unreadable memory 0x%08x (%u bytes, kind %d)\n", a, size, int(kind));
			ps3b_log_write(b);
		}
	}
} s_events;


// ------------------------------------------------------------------ the graphics thread (as Pikmin-PS3-Port)
// The game's thread only puts the command stream in a ring; a thread of its own (the PPU's second hardware
// thread) runs the command processor and the RSX renderer on it, so game logic and drawing run side by side.
// The game waits for it only at GXDrawDone and EFB reads (and when the ring is full).
enum : uint32_t { kRing = 8u << 20 };
uint8_t* s_ring;
volatile uint64_t s_wr, s_pub, s_rd;  // written, published, consumed (bytes, counting up)
volatile int s_gfxBusy;
bool s_threaded;
uint32_t s_lockCp;  // ps3b mutex: the CP and the renderer, one thread at a time
void gfxThread(void*)
{
	for (;;) {
		const uint64_t pub = s_pub;
		__asm__ volatile("lwsync" ::: "memory");
		if (pub == s_rd) { ps3b_sleep_us(20); continue; }
		ps3b_mutex_lock(s_lockCp);
		s_gfxBusy = 1;
		uint64_t rd = s_rd;
		while (rd != pub) {
			const uint32_t off = uint32_t(rd % kRing);
			uint64_t n = pub - rd;
			if (n > kRing - off) n = kRing - off;
			if (n > (64u << 10)) n = 64u << 10;
			s_cp.write(s_ring + off, uint32_t(n));
			rd += n;
			__asm__ volatile("lwsync" ::: "memory");
			s_rd = rd;
		}
		s_gfxBusy = 0;
		ps3b_mutex_unlock(s_lockCp);
	}
}
void publish()
{
	__asm__ volatile("lwsync" ::: "memory");
	s_pub = s_wr;
}
void rput(const void* data, uint32_t n)
{
	if (!s_threaded) { s_cp.write((const gpu::u8*)data, n); return; }
	const uint8_t* p = (const uint8_t*)data;
	while (n) {
		const uint64_t used = s_wr - s_rd;
		if (used >= kRing) { publish(); ps3b_sleep_us(20); continue; }
		const uint32_t off = uint32_t(s_wr % kRing);
		uint64_t c = kRing - used;
		if (c > kRing - off) c = kRing - off;
		if (c > n) c = n;
		memcpy(s_ring + off, p, size_t(c));
		s_wr += c;
		p += c;
		n -= uint32_t(c);
		if (s_wr - s_pub >= (16u << 10)) publish();
	}
}
void rput8(uint8_t v) { rput(&v, 1); }
void rput32(uint32_t v) { rput(&v, 4); }  // (big-endian host: the stream's own order)
// Everything sent so far drawn (the RSX may still be finishing it); the CP and renderer are then the caller's
// until unlockGfx.
void lockGfx()
{
	if (!s_threaded) return;
	publish();
	while (s_rd != s_wr) ps3b_sleep_us(20);
	ps3b_mutex_lock(s_lockCp);
}
void unlockGfx()
{
	if (s_threaded) ps3b_mutex_unlock(s_lockCp);
}

void flushGamePipe()
{
	if (!GXPC_PipeLen) return;
	const uint32_t n = GXPC_PipeLen;
	GXPC_PipeLen = 0;
	rput(s_gamePipe, n);
}
// before every command: the pipe's bytes so far, and a DSP reply that is ready (as the 360 queue)
void pre()
{
	ps3_gx_api_calls++;
	if (port_audio_dsp_reply_ready()) port_irq_check();
	flushGamePipe();
}
void put32(uint32_t v) { rput32(v); }

void shadowBP(uint32_t v)
{
	const uint32_t reg = v >> 24;
	uint32_t data = v & 0xFFFFFF;
	if (reg == BP_MASK) { g_api.bpMask = data; return; }
	if (g_api.bpMask != 0xFFFFFF) {
		data = (g_api.bp[reg] & ~g_api.bpMask) | (data & g_api.bpMask);
		g_api.bpMask = 0xFFFFFF;
	}
	if (reg >= BP_TEV_REG && reg < BP_TEV_REG + 8 && (data & 0x800000)) { g_api.kreg[reg & 7] = data; return; }
	g_api.bp[reg] = data;
	if (reg == BP_PE_TOKEN || reg == BP_PE_TOKEN_INT) g_api.drawSyncToken = uint16_t(data & 0xFFFF);
}
void shadowCP(uint8_t reg, uint32_t v)
{
	switch (reg & 0xF0) {
	case CP_MATIDX_A: g_api.cpMatA = v; break;
	case CP_MATIDX_B: g_api.cpMatB = v; break;
	case CP_VCD_LO: g_api.cpVcdLo = v; break;
	case CP_VCD_HI: g_api.cpVcdHi = v; break;
	case CP_VAT_A: g_api.cpVatA[reg & 7] = v; break;
	case CP_VAT_B: g_api.cpVatB[reg & 7] = v; break;
	case CP_VAT_C: g_api.cpVatC[reg & 7] = v; break;
	default: break;
	}
}
void shadowXF(uint16_t addr, uint32_t n, const uint32_t* w)
{
	for (uint32_t i = 0; i < n; i++, addr++) {
		if (addr < XF_MEM_WORDS) g_api.xfMem[addr] = w[i];
		else if (addr >= XF_REG_BASE && addr < XF_REG_BASE + XF_REG_COUNT) g_api.xfReg[addr - XF_REG_BASE] = w[i];
	}
}
void bp(uint32_t v)
{
	pre();
	rput8(0x61);
	put32(v);
}
void cp(uint8_t reg, uint32_t v)
{
	pre();
	rput8(0x08);
	rput8(reg);
	put32(v);
}
}  // namespace

// ------------------------------------------------------------------ the game's pipe (patch 18)
void xeGamePipePut(const uint8_t* bytes, uint32_t n)
{
	if (GXPC_PipeLen + n > kGamePipeBytes) flushGamePipe();
	if (n > kGamePipeBytes) { flushGamePipe(); rput(bytes, n); return; }
	memcpy(s_gamePipe + GXPC_PipeLen, bytes, n);
	GXPC_PipeLen += n;
}
void xeGamePipeRedirect(bool on) { GXPC_PipeFast = on ? 0 : kGamePipeBytes; }

// ------------------------------------------------------------------ gx_api.cpp's calls
void xeApiBP(uint32_t v)
{
	shadowBP(v);
	bp(v);
	if ((v >> 24) == BP_PE_TOKEN_INT && s_apiDrawSync) s_apiDrawSync(uint16_t(v & 0xFFFF));
}
void xeApiCP(uint8_t reg, uint32_t v)
{
	shadowCP(reg, v);
	cp(reg, v);
}
void xeApiXF(uint16_t addr, uint32_t n, const uint32_t* w)
{
	shadowXF(addr, n, w);
	pre();
	while (n) {
		const uint32_t k = n > 16 ? 16 : n;  // (one load: up to 16 words)
		rput8(0x10);
		put32(((k - 1) << 16) | addr);
		for (uint32_t i = 0; i < k; i++) put32(w[i]);
		addr = uint16_t(addr + k);
		w += k;
		n -= k;
	}
}
void xeApiFlush() { pre(); publish(); }
void xeApiDrawDone() { pre(); lockGfx(); unlockGfx(); }
void xeApiCallDisplayList(const uint8_t* data, uint32_t size)
{
	if (gPs3Trace > 0) { char b[96]; snprintf(b, sizeof b, "[trace] display list %p, %u bytes\n", (const void*)data, size); ps3b_log_write(b); }
	pre();
	rput8(0x40);
	put32(gcAddr(data));
	put32(size);
}
uint32_t xeApiPeekColor(int x, int y)
{
	pre();
	uint32_t v = 0;
	if (x < 0 || y < 0 || x >= 640 || y >= 528) return 0;
	lockGfx();
	const bool ok = ps3pik::readEfb(&v, uint32_t(x), uint32_t(y));
	unlockGfx();
	return ok ? v : 0;
}
uint32_t xeApiPeekZ(int, int) { return 0xFFFFFF; }  // (the RSX's depth is not read back yet: far)
void xeApiPixMetricClear() {}
uint32_t xeApiPixMetricRead() { return 0; }
void xeApiTextureInvalidateAll() {}  // (the renderer checks texture memory itself)
void xeApiResetState()
{
	memset(&g_api, 0, sizeof g_api);
	g_api.bpMask = 0xFFFFFF;
	const float ident[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
	for (int i = 0; i < 12; i++) {
		memcpy(&g_api.xfMem[60 * 4 + i], &ident[i], 4);
		memcpy(&g_api.xfMem[0x500 + 61 * 4 + i], &ident[i], 4);
	}
}
void xeApiSetArray(int slot, const void* base, uint32_t stride)
{
	if (slot < 0 || slot >= 16) return;
	cp(uint8_t(0xA0 + slot), gcAddr(base));
	cp(uint8_t(0xB0 + slot), stride);
}
void xeApiLoadTlut(uint32_t off, const void* data, uint32_t bytes)
{
	if (!data) return;
	const uint32_t a = gcAddr(data);
	bp((uint32_t(BP_LOADTLUT0) << 24) | ((a >> 5) & 0xFFFFFF));
	bp((uint32_t(BP_LOADTLUT1) << 24) | ((off >> 9) & 0x3FF) | (((bytes + 31) / 32) & 0x7FF) << 10);
}
void xeApiTexCoordManual(int, bool) {}
void (*xeApiSetDrawSyncCallback(void (*cb)(uint16_t)))(uint16_t)
{
	void (*old)(uint16_t) = s_apiDrawSync;
	s_apiDrawSync = cb;
	return old;
}
void xeApiMemoryWritten(const void*, size_t) {}

// what the unused GX core (gx_fifo.cpp) and the boot renderer name
bool xeGxThreaded() { return false; }
bool xeOnRenderThread() { return true; }
uint32_t xeGameFrames() { return s_frames; }
void xeRenderShown(uint32_t) {}
void xeCoreCall(void (*fn)(void*), void* arg) { fn(arg); }
void xeCorePostData(void (*fn)(const void*), const void* args, uint32_t) { fn(args); }
void xeGxStart(void (*init)(void*), void* arg) { init(arg); }
}  // namespace gx

using namespace gx;
extern "C" {
uint32_t ps3GxHandle(const void* p)
{
	if (!p) return 0;
	const uint32_t key = (uint32_t)(uintptr_t)p;
	lockH();
	uint32_t h = (key * 2654435761u) >> 16;
	uint32_t slot = 0;
	for (int i = 0; i < 64; i++, h = (h + 1) & (kHash - 1)) {
		if (s_hashKey[h] == key && s_hashSlot[h] && s_handlePtr[s_hashSlot[h] - 1] == p) { slot = s_hashSlot[h]; break; }
		if (!s_hashKey[h] || i == 63) {
			slot = s_nextSlot % kSlots + 1;
			s_nextSlot++;
			s_handlePtr[slot - 1] = p;
			s_hashKey[h] = key;
			s_hashSlot[h] = slot;
			break;
		}
	}
	unlockH();
	return kHandleBase + ((slot - 1) << 5);
}
void* ps3GxHandlePtr(uint32_t h) { return (void*)handlePtr(h); }
void GXPC_MemoryWritten(const void*, uint32_t) {}
void GXPC_AddBigEndianRange(const void*, uint32_t) {}  // (the PS3 is big-endian: all of it is)
void GXPC_RemoveBigEndianRange(const void*) {}
void GXPC_SetArrayBigEndian(int, int) {}
void GXPC_SetDefaultArrayBigEndian(int) {}
void GXPC_InvalidateRange(const void*, uint32_t) {}

int GXPC_InitAuto(float)
{
	if (s_ready) return 1;
	ps3GfxPhaseSince = gpu::gfxClock();
	s_mem1 = port_mem1_base;
	s_mem1Size = port_mem1_size;
	if (!s_mem1Size) s_mem1Size = (getenv("SMS_MEM_MB") ? (uint32_t)atoi(getenv("SMS_MEM_MB")) : 56u) << 20;  // (port_mem1_size reads 0 here)
	{
		char b[128];
		snprintf(b, sizeof b, "[gx] MEM1 for the GPU: %u MiB at %p (port_mem1_size %u)\n", unsigned(s_mem1Size >> 20), (void*)s_mem1, unsigned(port_mem1_size));
		ps3b_log_write(b);
	}
	s_cp.setMemory(&s_memory);
	s_cp.setListener(&s_events);
	s_renderer = ps3pik::startRenderer(s_cp, s_memory);
	s_cp.setRegisterListener(s_renderer);
	// the graphics thread (SMS_GX_THREAD=0: drawing on the game's thread, as before)
	{
		const char* e = getenv("SMS_GX_THREAD");
		s_ring = (uint8_t*)memalign(128, kRing);
		if ((s_renderer || getenv("SMS_GX_THREAD_FORCE")) && s_ring && !(e && e[0] == '0') && ps3b_mutex_create(&s_lockCp) == 0
		    && ps3b_thread_create(gfxThread, NULL, 1000, 1 << 20, "sms_gfx") == 0)
			s_threaded = true;
		ps3b_log_write(s_threaded ? "[gx] drawing on a graphics thread of its own (the PPU's second thread)\n" : "[gx] drawing on the game's thread\n");
	}
	g_xePipeOwn = true;
	GXPC_PipeBuf = s_gamePipe;
	GXPC_PipeLen = 0;
	GXPC_PipeFast = kGamePipeBytes;
	s_ready = true;
	char b[128];
	snprintf(b, sizeof b, "[gx] GX -> RSX: %s; MEM1 %u MiB at %p\n", s_renderer ? "renderer started" : "NO RENDERER (nothing is drawn)",
	         unsigned(s_mem1Size >> 20), (void*)s_mem1);
	ps3b_log_write(b);
	return 1;
}
uint32_t GXPC_FrameCount(void) { return s_frames; }
unsigned ps3_frames_shown(void) { return s_frames; }
extern volatile unsigned int ps3GfxPhase;
unsigned ps3_gx_api_calls;  // GX commands from the game (watchdog)
unsigned ps3_watch_dsp(void);
int port_ps3_threads(char* b, int size);
void ps3_trace_ring_dump(const char* why);
int ps3_rsx_report(char* b, int size);
void ps3_watchdog_report(unsigned seconds)
{
	char b[256];
	const unsigned ph = ps3GfxPhase;
	snprintf(b, sizeof b, "[watchdog] no new frame for %u s: frames %u, retraces %u, graphics phase %s, GX commands so far %u, game pipe %u bytes\n",
	         seconds, s_frames, (unsigned)port_vi_retraces_raw(), ph < gpu::GFX_PHASE_COUNT ? gpu::kGfxPhaseNames[ph] : "?", ps3_gx_api_calls, GXPC_PipeLen);
	ps3b_log_write(b);
	static char t[4096];
	port_ps3_threads(t, sizeof t);
	ps3b_log_write(t);
	ps3_trace_ring_dump("no new frame");
	static char r[1024];
	ps3_rsx_report(r, sizeof r);
	ps3b_log_write(r);
}
extern char g_ps3LastLine[200];
extern volatile unsigned g_ps3LogLines;
void ps3_watchdog_file(const char* text);
unsigned int port_vi_retraces_raw(void);  // (VIGetRetraceCount delivers interrupts: only on the game's thread)
// Every second, from the main thread: a status file of its own (works even when the log is stuck).
void ps3_watchdog_tick(unsigned seconds, unsigned still)
{
	char b[700];
	const unsigned ph = ps3GfxPhase;
	snprintf(b, sizeof b, "uptime %u s, frames %u (no new frame for %u s), retraces %u, graphics phase %s, GX commands %u, log lines %u\nlast log line: %s\n",
	         seconds, s_frames, still, (unsigned)port_vi_retraces_raw(), ph < gpu::GFX_PHASE_COUNT ? gpu::kGfxPhaseNames[ph] : "?", ps3_gx_api_calls, g_ps3LogLines, g_ps3LastLine);
	ps3_watchdog_file(b);
}
}
