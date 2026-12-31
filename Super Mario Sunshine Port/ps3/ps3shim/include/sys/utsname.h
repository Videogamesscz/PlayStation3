#ifndef PS3SHIM_UTSNAME
#define PS3SHIM_UTSNAME
struct utsname { char sysname[32]; char nodename[32]; char release[32]; char version[32]; char machine[32]; };
static inline int uname(struct utsname* u) { __builtin_memset(u, 0, sizeof *u); __builtin_memcpy(u->sysname, "LV2", 4); __builtin_memcpy(u->machine, "ppc64", 6); return 0; }
#endif
