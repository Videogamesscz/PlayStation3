// Audio output on the PS3: Pikmin-PS3-Port's audio thread (pik/backend/ps3_audio.cpp), which loads the
// module loader and the audio module first (neither is loaded when a process starts on a real PS3:
// calling them before crashed build v3.6's game thread), pulls 48 kHz float stereo from here, which
// resamples platform/audio/ai.cpp's FIFO (16-bit stereo at the game's rate, port patch 07's
// xe_audio_open).
#include <stdint.h>
#include <string.h>
#include "../pik/backend/ps3_backend.h"

namespace {
void (*g_fill)(void*, uint8_t*, int);
double g_step;
const int kIn = 512;
int16_t g_in[kIn * 2];
int g_inPos = kIn;
double g_frac;
int16_t g_prev[2], g_cur[2];
bool g_primed;

void next(int16_t out[2])
{
	if (g_inPos >= kIn) {
		g_fill(NULL, (uint8_t*)g_in, sizeof g_in);
		g_inPos = 0;
	}
	out[0] = g_in[g_inPos * 2];
	out[1] = g_in[g_inPos * 2 + 1];
	g_inPos++;
}

unsigned int pull(float* dst, unsigned int frames)
{
	if (!g_primed) {
		next(g_prev);
		next(g_cur);
		g_primed = true;
	}
	for (unsigned i = 0; i < frames; i++) {
		const float t = (float)g_frac;
		dst[i * 2] = (g_prev[0] + (g_cur[0] - g_prev[0]) * t) * (1.0f / 32768.0f);
		dst[i * 2 + 1] = (g_prev[1] + (g_cur[1] - g_prev[1]) * t) * (1.0f / 32768.0f);
		g_frac += g_step;
		while (g_frac >= 1.0) {
			g_frac -= 1.0;
			g_prev[0] = g_cur[0];
			g_prev[1] = g_cur[1];
			next(g_cur);
		}
	}
	return frames;
}
}  // namespace

extern "C" int xe_audio_open(void (*fill)(void*, uint8_t*, int), int rate)
{
	g_fill = fill;
	g_step = (double)rate / 48000.0;
	ps3b_audio_start(pull);
	return 1;
}
