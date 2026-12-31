// PS3 entry point for Super Mario Sunshine (port of the decomp on the 360 port's layer).
// Sets up the folders on the HDD, the environment the port reads, the XMB callback, and runs the
// game on a thread with a large stack (all LV2 stacks are below 4 GiB, as the game needs).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/process.h>
#include <sys/thread.h>
#include <sys/file.h>
#include <sysutil/sysutil.h>
#include <sys/systime.h>
#include <lv2/sysfs.h>

// Main thread: above the game's threads (900 < 1001), so the XMB's Quit and the watchdog always run.
SYS_PROCESS_PARAM(900, 0x100000);

#define SMS_DIR "/dev_hdd0/game/SMSP00001/USRDIR"   // the installed game's own folder: the disc image and the log
#define SMS_SAVE "/dev_hdd0/data/SunshinePS3"          // the memory card, kept when the game is deleted

extern "C" int port_init(int argc, char** argv);
extern void SMS_main(void);
extern "C" void ps3b_console_init(void);
extern "C" void ps3_canary_step(const char* what);
extern "C" unsigned ps3_frames_shown(void);
extern "C" void ps3_watchdog_report(unsigned seconds);
extern "C" void ps3_watchdog_tick(unsigned seconds, unsigned still);
extern "C" void ps3b_log_write(const char* text);
extern "C" void ps3b_log_flush(void);
extern int gPs3Trace;

volatile int g_ps3_exit = 0;
static void sysutil_cb(u64 status, u64, void*)
{
	if (status == SYSUTIL_EXIT_GAME) g_ps3_exit = 1;
}

static void game_thread(void*)
{
	static char arg0[] = "sms";
	static char* argv[] = {arg0, NULL};
	fprintf(stderr, "[ps3] game thread started\n");
	port_init(1, argv);
	fprintf(stderr, "[ps3] entering SMS_main\n");
	SMS_main();
	fprintf(stderr, "[ps3] SMS_main returned\n");
	sysThreadExit(0);
}

static bool exists(const char* p)
{
	sysFSStat st;
	return sysLv2FsStat(p, &st) == 0;
}

int main(int, char**)
{
	ps3_canary_step("2 main entered");
	sysLv2FsMkdir("/dev_hdd0/data", 0777);
	sysLv2FsMkdir(SMS_SAVE, 0777);
	{ FILE* f = fopen(SMS_DIR "/sms.log", "w"); if (f) fclose(f); }  // a new log each start (lv2_backend.cpp appends)
	ps3b_log_write("[ps3] Super Mario Sunshine PS3 - build v3.29 flip order (halo) (SMSP00001)\n");
	ps3_canary_step("3 log opened");
	// The draw trace (each draw waits for the RSX; slow): only with trace.txt in the game folder.
	gPs3Trace = exists(SMS_DIR "/trace.txt") ? 4000 : 0;  // (and from frame 160 on: renderer.cpp)
	ps3b_console_init();
	ps3_canary_step("4 console up");  // the boot log on screen until the renderer takes the display
	// The game: the user's own disc image (GMSE01), or its extracted files/ folder.
	// any .iso/.gcm in USRDIR (any name), else the usual places
	static char img[256];
	bool found = false;
	{
		s32 dfd;
		if (sysLv2FsOpenDir(SMS_DIR, &dfd) == 0) {
			sysFSDirent e;
			u64 n;
			while (!found && sysLv2FsReadDir(dfd, &e, &n) == 0 && n) {
				const size_t l = strlen(e.d_name);
				if (l > 4 && (!strcasecmp(e.d_name + l - 4, ".iso") || !strcasecmp(e.d_name + l - 4, ".gcm"))) {
					snprintf(img, sizeof img, "%s/%s", SMS_DIR, e.d_name);
					found = true;
				}
			}
			sysLv2FsCloseDir(dfd);
		}
	}
	const char* imgs[] = {"/dev_hdd0/GAMES/SunshinePS3/GMSE01.iso", "/dev_usb000/GMSE01.iso", "/dev_usb001/GMSE01.iso", NULL};
	for (int i = 0; !found && imgs[i]; i++)
		if (exists(imgs[i])) {
			snprintf(img, sizeof img, "%s", imgs[i]);
			found = true;
		}
	if (found) {
		setenv("SMS_DISC_IMAGE", img, 1);
		char b[300];
		snprintf(b, sizeof b, "[ps3] disc image: %s\n", img);
		ps3b_log_write(b);
	}
	if (!found && exists(SMS_DIR "/files")) {
		setenv("SMS_DISC_ROOT", SMS_DIR "/files", 1);
		fprintf(stderr, "[ps3] disc files: " SMS_DIR "/files\n");
		found = true;
	}
	if (!found) ps3b_log_write("[ps3] NO GAME DATA: copy your Super Mario Sunshine (USA) .iso to " SMS_DIR "/\n");
	setenv("HOME", SMS_SAVE, 1);
	setenv("XDG_DATA_HOME", SMS_SAVE, 1);
	setenv("XDG_CONFIG_HOME", SMS_SAVE, 1);
	setenv("SMS_DATA_DIR", SMS_SAVE, 1);
	setenv("SMS_MEM_MB", "56", 0);  // MEM1; GX handles live in the 8 MiB above (ps3_gx_pik.cpp)
	if (!getenv("SMS_XE_GX_THREAD")) setenv("SMS_XE_GX_THREAD", "0", 1);  // GX core inline at first
	sysUtilRegisterCallback(SYSUTIL_EVENT_SLOT0, sysutil_cb, NULL);
	sys_ppu_thread_t tid;
	if (sysThreadCreate(&tid, game_thread, NULL, 1001, 8 << 20, THREAD_JOINABLE, (char*)"sms_game")) {
		fprintf(stderr, "[ps3] cannot start the game thread\n");
		return 1;
	}
	// Watchdog: when no frame is shown for 3 s, the log says what the game and the graphics are doing
	// (and again every 10 s while it lasts). The XMB's Quit ends the process at once: the game's threads
	// are not stopped one by one (that hung build v3.6).
	unsigned lastFrames = 0, still = 0;
	for (int tick = 0; !g_ps3_exit; tick++) {
		sysUtilCheckCallback();
		sysUsleep(16000);
		if (tick % 62) continue;  // about once a second
		ps3_watchdog_tick(tick / 62, still);
		ps3b_log_flush();
		const unsigned f = ps3_frames_shown();
		if (f != lastFrames) {
			lastFrames = f;
			still = 0;
			continue;
		}
		still++;
		if (still == 3 || (still > 3 && still % 10 == 0)) ps3_watchdog_report(still);
	}
	ps3b_log_write("[ps3] quit from the XMB\n");
	sysProcessExit(0);
	return 0;
}
