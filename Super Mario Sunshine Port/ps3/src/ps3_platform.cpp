// The 360 port's platform hooks (port patches) on the PS3: guest threads as host threads (no
// fibers yet), the retrace timer of vi.cpp, no thread pinning, the language from SMS_LANGUAGE.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
extern "C" {
int xe_vi_start_vblank(void) { return 0; }
void xe_pin_thread(int) {}
const char* xe_language_pick(void) { return NULL; }
}
