// The renderer side of gx_internal.h for the SMS port's own GX core (gx_fifo.cpp), which the PS3
// build links but does not drive: GX goes to the RSX through ps3_gx_pik.cpp. Also the port's
// GXPC_ extras (window, HUD layout, settings) as "not there".
#include "xe_gx.h"
#include <stdio.h>
#include <string.h>
extern "C" void GXPC_SetDefaultArrayBigEndian(int bigEndian);
struct PortSetting;
struct PortRadarMap;
extern "C" unsigned int sms_mod_generation;
unsigned int sms_mod_generation;
extern "C" unsigned char lbl_80004600[1];
unsigned char lbl_80004600[1];

namespace gx {
double g_flushSeconds = 0;
bool g_gxStats = false;
uint32_t g_traceLastVat = 0;
FILE* traceFile() { return NULL; }
void traceNoteBegin() {}
void traceNoteProjection(const float*) {}
bool platformGeometryShaders() { return false; }
namespace {
bool s_ready;
float s_wide = 1.0f;
xe::PodBuf<uint8_t> s_bdata;
uint32_t s_draws, s_verts;
}
bool rendererReady() { return s_ready; }
float efbScale() { return 1.0f; }
void onStateChange() {}
void flushBatch() {}
void textureInvalidateAll() {}
uint32_t peekColor(int, int) { return 0; }
uint32_t peekZ(int, int) { return 0xFFFFFF; }
void pixMetricClear() {}
uint32_t pixMetricRead() { return 0; }
void markXfMemDirty(uint32_t) {}
PrimClass primClass(uint8_t op) { return op >= 0xB8 ? PRIM_POINTS : op >= 0xA8 ? PRIM_LINES : PRIM_TRIS; }
uint8_t* primitiveBegin(uint8_t, uint32_t n, uint32_t, uint32_t stride)
{
	s_bdata.resize(size_t(n) * stride);
	return &s_bdata[0];
}
uint32_t primitiveIndices(uint8_t op, uint32_t n, uint32_t base, uint32_t* w)
{
	uint32_t* const w0 = w;
	switch (op & 0xF8) {
	case 0x80: case 0x88:
		for (uint32_t i = 0; i + 3 < n; i += 4) { *w++ = base + i; *w++ = base + i + 1; *w++ = base + i + 2; *w++ = base + i; *w++ = base + i + 2; *w++ = base + i + 3; }
		break;
	case 0x90:
		for (uint32_t i = 0; i + 2 < n; i += 3) { *w++ = base + i; *w++ = base + i + 1; *w++ = base + i + 2; }
		break;
	case 0x98:
		for (uint32_t i = 2; i < n; i++) {
			if (i & 1) { *w++ = base + i - 1; *w++ = base + i - 2; } else { *w++ = base + i - 2; *w++ = base + i - 1; }
			*w++ = base + i;
		}
		break;
	case 0xA0:
		for (uint32_t i = 2; i < n; i++) { *w++ = base; *w++ = base + i - 1; *w++ = base + i; }
		break;
	case 0xA8:
		for (uint32_t i = 0; i + 1 < n; i += 2) { *w++ = base + i; *w++ = base + i + 1; }
		break;
	case 0xB0:
		for (uint32_t i = 1; i < n; i++) { *w++ = base + i - 1; *w++ = base + i; }
		break;
	default:
		for (uint32_t i = 0; i < n; i++) *w++ = base + i;
	}
	return uint32_t(w - w0);
}
void primitiveEnd(uint8_t, uint32_t n) { s_draws++; s_verts += n; }
void appendDecoded(PrimClass, uint32_t, uint32_t, const uint8_t*, uint32_t n, const uint32_t*, uint32_t) { s_draws++; s_verts += n; }
bool arenaEnabled() { return false; }
uint32_t arenaGeneration() { return 1; }
bool arenaUpload(const uint8_t*, uint32_t, uint32_t, const uint32_t*, uint32_t, ArenaRef&) { return false; }
void appendArena(PrimClass, uint32_t, uint32_t, const ArenaRef&, uint32_t n, uint32_t, const uint8_t*) { s_draws++; s_verts += n; }
bool batchUsesArena() { return false; }
void executeCopy(uint32_t) {}
uint32_t g_displayFrames = 0;
double xeRenderSeconds() { return 0; }
double xeSpikeMs() { return 0; }
void xeBenchFrame() {}
void xeStoreWriteBacks(uint32_t) {}
void xeSnapPeek(int, bool) {}
bool xeSnapPeekRead(uint32_t, int, bool, int, int, uint32_t*) { return false; }
void xeSnapMetric(int) {}
bool xeSnapMetricRead(uint32_t, int, uint32_t*) { return false; }
bool xeSnapMetricLast(uint32_t, int, uint32_t* v) { *v = 0; return true; }
}  // namespace gx

using namespace gx;
extern "C" {
int GXPC_ReadXFB(const void*, uint8_t*, int*, int*) { return 0; }
int GXPC_ParseArgs(int*, char**) { return 0; }
void GXPC_SetHeadless(int) {}
int GXPC_IsHeadless(void) { return 0; }
double GXPC_LastPresentSeconds(void) { return 0; }
int GXPC_GameInputBlocked(void) { return 0; }
int GXPC_MouseCaptured(void) { return 0; }
int GXPC_RequestQuit(void) { return 0; }
int GXPC_SettingsMenuIsOpen(void) { return 0; }
void GXPC_SettingsMenuOpen(int) {}
void GXPC_SkipNextPresent(int) {}
void GXPC_SetWidescreen(float w) { s_wide = w > 1.0f ? w : 1.0f; }
float GXPC_GetWidescreen(void) { return s_wide; }
float GXPC_ApplyWidescreen(void) { return s_wide; }
void GXPC_SetWide2D(int) {}
void GXPC_SetStretch2D(int) {}
void GXPC_SetHud(int) {}
void GXPC_HudPaneBegin(float, float) {}
void GXPC_HudPaneEnd(void) {}
void GXPC_HudPieceBegin(float, float) {}
void GXPC_HudPieceEnd(void) {}
void GXPC_PrefetchResource(const void*, uint32_t, const char*) {}
void GXPC_PrepareStage(int) {}
void GXPC_SetIdleClock(double (*)(void)) {}
void GXPC_SetNativeCopy(const void*, int, int) {}
void GXPC_AutoSaveIndicator(int) {}
int GXPC_GetSpeed(void) { return 1; }
const void* port_button_glyph(int) { return NULL; }
int port_radar_map(unsigned long long, struct PortRadarMap*) { return 0; }
}
extern "C" {
const PortSetting* gx_port_settings(int* count) { *count = 0; return NULL; }
const PortSetting* gx_port_settings_extra(int* count) { *count = 0; return NULL; }
void port_gfx_describe(char* out, int size)
{
	if (size > 0) snprintf(out, size, "RSX (PS3)");
}
}
