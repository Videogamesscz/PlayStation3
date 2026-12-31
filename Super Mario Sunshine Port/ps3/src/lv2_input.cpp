// Controller 1 on the PS3: libpad port 0 turned into the SDL game controller events that
// platform/pad/pad.cpp reads on the PC (its sms_gx_* hooks), as the 360 port does with XInput.
// Cross = A, Circle = B, Square = X, Triangle = Y (the SDL positions; pad.cpp maps them to the GameCube).
#include <string.h>
#include "../pik/backend/ps3_backend.h"

union SDL_Event;
namespace {
enum { CAXIS = 0x650, CBUTTONDOWN = 0x651, CBUTTONUP = 0x652 };
struct AxisEvent { unsigned type, timestamp; int which; unsigned char axis, p1, p2, p3; short value; unsigned short p4; };
struct ButtonEvent { unsigned type, timestamp; int which; unsigned char button, state, p1, p2; };
enum { A, B, X, Y, BACK, GUIDE, START, LSTICK, RSTICK, LSHOULDER, RSHOULDER, DUP, DDOWN, DLEFT, DRIGHT, NBUTTONS };
void (*g_cb)(const SDL_Event*);
unsigned g_buttons;
short g_axes[6];
void axis(int n, short v)
{
	if (v == g_axes[n]) return;
	g_axes[n] = v;
	AxisEvent e; memset(&e, 0, sizeof e);
	e.type = CAXIS; e.axis = (unsigned char)n; e.value = v;
	g_cb((const SDL_Event*)&e);
}
short stick(unsigned v)  // 0..255, 128 centre
{
	int s = ((int)v - 128) * 256;
	if (s > 32767) s = 32767;
	if (s < -32768) s = -32768;
	return (short)s;
}
}  // namespace

extern "C" {
void sms_gx_set_event_callback(void (*cb)(const SDL_Event*)) { g_cb = cb; }
void sms_gx_pump_events(void)
{
	if (!g_cb) return;
	Ps3bPad p;
	ps3b_pad_read(0, &p);
	const bool ok = p.connected != 0;
	unsigned b = 0;
	if (ok) {
		const unsigned k = p.buttons;
		b |= (k & PS3B_BTN_CROSS ? 1u : 0u) << A | (k & PS3B_BTN_CIRCLE ? 1u : 0u) << B | (k & PS3B_BTN_SQUARE ? 1u : 0u) << X | (k & PS3B_BTN_TRIANGLE ? 1u : 0u) << Y;
		b |= (k & PS3B_BTN_SELECT ? 1u : 0u) << BACK | (k & PS3B_BTN_START ? 1u : 0u) << START | (k & PS3B_BTN_L3 ? 1u : 0u) << LSTICK | (k & PS3B_BTN_R3 ? 1u : 0u) << RSTICK;
		b |= (k & PS3B_BTN_L1 ? 1u : 0u) << LSHOULDER | (k & PS3B_BTN_R1 ? 1u : 0u) << RSHOULDER;
		b |= (k & PS3B_BTN_UP ? 1u : 0u) << DUP | (k & PS3B_BTN_DOWN ? 1u : 0u) << DDOWN | (k & PS3B_BTN_LEFT ? 1u : 0u) << DLEFT | (k & PS3B_BTN_RIGHT ? 1u : 0u) << DRIGHT;
	}
	const unsigned changed = b ^ g_buttons;
	for (int i = 0; i < NBUTTONS; i++)
		if ((changed >> i) & 1) {
			ButtonEvent e; memset(&e, 0, sizeof e);
			e.type = (b >> i) & 1 ? CBUTTONDOWN : CBUTTONUP;
			e.button = (unsigned char)i;
			e.state = (b >> i) & 1;
			g_cb((const SDL_Event*)&e);
		}
	g_buttons = b;
	axis(0, ok ? stick(p.lx) : 0);
	axis(1, ok ? stick(p.ly) : 0);
	axis(2, ok ? stick(p.rx) : 0);
	axis(3, ok ? stick(p.ry) : 0);
	axis(4, ok && (p.buttons & PS3B_BTN_L2) ? 32767 : 0);  // L2/R2 as the GameCube's L/R (FLUDD)
	axis(5, ok && (p.buttons & PS3B_BTN_R2) ? 32767 : 0);
}
int sms_gx_rumble(unsigned short strength)
{
	(void)strength;
	return 0;  // (no rumble yet)
}
void sms_gx_rumble_shutdown(void) { sms_gx_rumble(0); }
}
