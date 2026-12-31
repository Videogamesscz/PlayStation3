/* Test bench: the LV2 primitives ps3_win.h uses, on pthreads (no pthread renames). */
#ifndef BT_PS3_COMPAT_H
#define BT_PS3_COMPAT_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
uint32_t ps3_mutex_create(int recursive);
void ps3_mutex_destroy(uint32_t m);
int ps3_mutex_lock(uint32_t m, uint64_t timeout_us);
int ps3_mutex_trylock(uint32_t m);
int ps3_mutex_unlock(uint32_t m);
uint32_t ps3_cond_create(uint32_t mutex);
void ps3_cond_destroy(uint32_t c);
int ps3_cond_wait(uint32_t c, uint64_t timeout_us);
int ps3_cond_signal(uint32_t c);
int ps3_cond_broadcast(uint32_t c);
int ps3_thread_create(uint64_t *id, void (*entry)(void *), void *arg, uint64_t stack, int joinable);
uint64_t ps3_thread_self(void);
void ps3_thread_exit(uint64_t ret);
void ps3_thread_yield(void);
void ps3_usleep_raw(uint32_t us);
void *ps3_mem_alloc(size_t size);
#ifdef __cplusplus
}
#endif
#endif
