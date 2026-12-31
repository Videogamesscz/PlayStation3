// Start-up canary: the first code to run in the process (a constructor of the highest priority),
// before the C++ runtime's other constructors and main. It writes boot_ok.txt in the game folder:
// when that file is missing after a start, the console never ran the program (or the C runtime
// died before constructors); when it is there but sms.log is not, a static constructor crashed.
#include <ppu-types.h>
#include <sys/file.h>
#include <string.h>

static void put(s32 fd, const char* s)
{
	u64 w;
	sysLv2FsWrite(fd, s, strlen(s), &w);
}

__attribute__((constructor(101))) static void ps3_canary(void)
{
	s32 fd;
	if (sysLv2FsOpen("/dev_hdd0/game/SMSP00001/USRDIR/boot_ok.txt", SYS_O_WRONLY | SYS_O_CREAT | SYS_O_TRUNC, &fd, 0666, NULL, 0) == 0) {
		put(fd, "1 process started, first constructor ran\n");
		sysLv2FsClose(fd);
	}
}

extern "C" void ps3_canary_step(const char* what)
{
	s32 fd;
	if (sysLv2FsOpen("/dev_hdd0/game/SMSP00001/USRDIR/boot_ok.txt", SYS_O_WRONLY | SYS_O_CREAT | SYS_O_APPEND, &fd, 0666, NULL, 0) == 0) {
		put(fd, what);
		put(fd, "\n");
		sysLv2FsClose(fd);
	}
}
