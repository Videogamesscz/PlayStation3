#ifndef PS3SHIM_SIG
#define PS3SHIM_SIG
#define siginfo_t ps3_newlib_siginfo_t
#include <signal.h>
#undef siginfo_t
typedef struct { int si_signo; int si_code; int si_errno; void* si_addr; } siginfo_t;
/* LV2 does not deliver faults as POSIX signals; newlib supplies the declarations,
 * these are the codes the port's (inert) crash handler names. */
#ifndef SEGV_MAPERR
#define SEGV_MAPERR 1
#define SEGV_ACCERR 2
#endif
#ifndef FPE_INTDIV
#define FPE_INTDIV 1
#endif
#ifndef BUS_ADRALN
#define BUS_ADRALN 1
#define BUS_ADRERR 2
#endif
#ifndef SIGBUS
#define SIGBUS 7
#endif
#ifndef SA_ONSTACK
#define SA_ONSTACK 0x08000000
#endif
#ifndef SA_RESETHAND
#define SA_RESETHAND 0x80000000
#endif
#endif
