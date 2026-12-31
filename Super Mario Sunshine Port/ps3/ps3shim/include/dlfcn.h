#ifndef PS3SHIM_DLFCN_H
#define PS3SHIM_DLFCN_H
#define RTLD_NOW 0
#define RTLD_LAZY 0
#define RTLD_GLOBAL 0
#define RTLD_DEFAULT ((void*)0)
typedef struct { const char* dli_fname; void* dli_fbase; const char* dli_sname; void* dli_saddr; } Dl_info;
static inline void* dlopen(const char*, int) { return 0; }
static inline void* dlsym(void*, const char*) { return 0; }
static inline int dlclose(void*) { return 0; }
static inline char* dlerror(void) { return (char*)"no dynamic loading on PS3"; }
static inline int dladdr(const void*, Dl_info*) { return 0; }
#endif
