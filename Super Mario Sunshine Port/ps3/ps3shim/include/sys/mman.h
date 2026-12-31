#ifndef PS3SHIM_MMAN_H
#define PS3SHIM_MMAN_H
#include "ps3_compat.h"
#define PROT_NONE 0
#define PROT_READ 1
#define PROT_WRITE 2
#define PROT_EXEC 4
#define MAP_PRIVATE 2
#define MAP_ANONYMOUS 0x20
#define MAP_ANON MAP_ANONYMOUS
#define MAP_FIXED 0x10
#define MAP_FAILED ((void *)-1)
/* LV2 hands out its own addresses (below 4 GiB): the address hint is ignored,
 * callers that need an exact address compare the result with it. Protection
 * changes are not supported by LV2 userland memory and are accepted as no-ops. */
static inline void *mmap(void *addr, size_t len, int prot, int flags, int fd, long off) {
	(void)addr; (void)prot; (void)flags; (void)fd; (void)off;
	void *p = ps3_mem_alloc(len); return p ? p : MAP_FAILED; }
static inline int munmap(void *addr, size_t len) { (void)len; return ps3_mem_free(addr) == 0 ? 0 : -1; }
static inline int mprotect(void *addr, size_t len, int prot) { (void)addr; (void)len; (void)prot; return 0; }
#endif
