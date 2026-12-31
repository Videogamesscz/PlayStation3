/* The XDK's PowerPC intrinsics the 360 port's shared code uses, in GCC terms. */
#ifndef PS3_PPCINTRINSICS_H
#define PS3_PPCINTRINSICS_H
static inline unsigned long long __mftb(void) { unsigned long long t; __asm__ volatile("mftb %0" : "=r"(t)); return t; }
#ifndef __lwsync
#define __lwsync() __asm__ volatile("lwsync" ::: "memory")
#endif
#ifndef __sync
#define __sync() __asm__ volatile("sync" ::: "memory")
#endif
#define __dcbt(off, p) __builtin_prefetch((const char*)(p) + (off))
#endif
