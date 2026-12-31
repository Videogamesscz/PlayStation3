// Starts Pikmin-PS3-Port's RSX renderer (pik/rsx) for the GX stream of ps3_gx_pik.cpp: the device
// takes the display over from the boot console, checks itself, and draws from then on.
#include "rsx/device_rsx.h"
#include "rsx/renderer.h"
#include "backend/ps3_backend.h"
#include <stdio.h>

namespace {
gfx::RsxDevice* s_dev;
gfx::Renderer* s_renderer;
void logLine(const char* text) { ps3b_log_write(text); }
void outOfMemory(size_t bytes)
{
	char b[128];
	snprintf(b, sizeof b, "[rsx] FAILED: out of memory (%u bytes)\n", (unsigned)bytes);
	ps3b_log_write(b);
}
}  // namespace

namespace ps3pik {
gpu::Listener* startRenderer(gpu::CommandProcessor& cp, gpu::Memory& memory)
{
	gfx::allocFailedHook() = outOfMemory;
	s_dev = gfx::create<gfx::RsxDevice>();
	if (!s_dev->init()) return NULL;
	s_dev->selfTest();
	s_renderer = gfx::create<gfx::Renderer>(cp, memory, *s_dev);
	s_renderer->setLogger(logLine);
	ps3b_log_write(s_renderer->gpuTransform() ? "[rsx] vertices transformed and lit by the RSX\n" : "[rsx] vertices transformed on the CPU\n");
	s_renderer->begin();
	return s_renderer;
}
bool readEfb(uint32_t* out, uint32_t x, uint32_t y) { return s_renderer && s_renderer->readEfb(out, x, y, 1, 1); }
}  // namespace ps3pik
