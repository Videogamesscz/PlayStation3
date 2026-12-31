#ifndef PS3SHIM_LINK_H
#define PS3SHIM_LINK_H
#include <stddef.h>
struct dl_phdr_info { unsigned long dlpi_addr; const char* dlpi_name; };
static inline int dl_iterate_phdr(int (*)(struct dl_phdr_info*, size_t, void*), void*) { return 0; }
#endif
