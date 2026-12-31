#!/bin/bash
# PS3 edits to the staged tree (after the 360 port patches).
set -e; cd /home/claude/ngage/ps3stage
sed -i 's/lt\.tm_gmtoff/0L/' platform/os/os_core.cpp
sed -i 's/(uintptr_t)map->l_addr/0/' platform/port_runtime.cpp
sed -i 's/pthread_threadid_np(nullptr, &thread_id);/thread_id = 0;/' platform/port_runtime.cpp
python3 - <<'PY'
p='platform/port_runtime.cpp'; t=open(p).read()
if 'PS3: no crash handler' not in t:
    a=t.index('void port_crash_thread_init()'); b=t.index('// Emulated MEM1: the game')
    t=t[:a]+'// PS3: no crash handler (LV2 has no signals)\nvoid port_crash_thread_init() {}\nvoid port_install_crash_handlers() { port_crash_prepare_info(); }\n\n'+t[b:]
    open(p,'w').write(t)
PY
python3 - <<'PY'
p='platform/port_runtime.cpp'; t=open(p).read()
t=t.replace('void* p = XPhysicalAlloc(port_mem1_size, MAXULONG_PTR, 0, PAGE_READWRITE | MEM_LARGE_PAGES);',
            'void* p = ps3_mem_alloc(port_mem1_size); // PS3: LV2 user memory (64 KiB pages, below 4 GiB)')
t=t.replace('xe_mem1_base = (u32)p;','xe_mem1_base = (u32)(uintptr_t)p;')
open(p,'w').write(t)
PY
python3 - <<'PY'
# PS3: before the game makes its heaps (static constructors of the port's own units), the global
# operator new returns NULL on the GameCube's terms; take those few blocks from malloc instead.
p='game/libs/JSystem/src/JKernel/JKRHeap.cpp'; t=open(p).read()
if 'PS3: no heap yet' not in t:
    t=t.replace('''void* operator new(size_t byteCount)
{
	return JKRHeap::alloc(byteCount, 4, nullptr);
}''','''extern "C" void* malloc(size_t);
void* operator new(size_t byteCount)
{
	if (!JKRHeap::sCurrentHeap) return malloc(byteCount); // PS3: no heap yet (static constructors)
	return JKRHeap::alloc(byteCount, 4, nullptr);
}''')
    t=t.replace('''void* operator new[](size_t byteCount)
{
	return JKRHeap::alloc(byteCount, 4, nullptr);
}''','''void* operator new[](size_t byteCount)
{
	if (!JKRHeap::sCurrentHeap) return malloc(byteCount); // PS3: no heap yet
	return JKRHeap::alloc(byteCount, 4, nullptr);
}''')
    open(p,'w').write(t)
PY
python3 - <<'PY'
# PS3: every address is below 4 GiB, so none of the 64-bit hosts' low-memory machinery is needed:
# guest threads take plain detached LV2 threads (no unused 1 MiB stack each, never freed), and
# port_low_alloc is malloc (no 128 MiB pool reserved up front: the PS3 has 213 MiB in all).
p='platform/os/os_thread.cpp'; t=open(p).read()
t=t.replace('#if UINTPTR_MAX > 0xFFFFFFFFu\n','#if UINTPTR_MAX > 0xFFFFFFFFu && !defined(SMS_PS3)\n')
open(p,'w').write(t)
p='platform/port_runtime.cpp'; t=open(p).read()
if 'PS3: everything is below 4 GiB' not in t:
    t=t.replace('void* port_low_alloc(unsigned long size)\n{\n','void* port_low_alloc(unsigned long size)\n{\n#ifdef SMS_PS3\n\treturn memalign(128, size); // PS3: everything is below 4 GiB\n#endif\n',1)
    if '#include <malloc.h>' not in t: t='#include <malloc.h>\n'+t
    open(p,'w').write(t)
PY
python3 - <<'PY'
# PS3: pointers outside MEM1 (the port's own buffers) given to GX as GPU addresses get handles above
# the game's MEM1 (ps3_gx_pik.cpp), which the renderer resolves back.
p='platform/gx/src/gx_fifo.cpp'; t=open(p).read()
if 'ps3GxHandle' not in t:
    t=t.replace('''void* physToPtr(uint32_t phys) {
    phys &= 0x3FFFFFFF;''','''#ifdef SMS_PS3
}  // namespace gx
extern "C" uint32_t ps3GxHandle(const void* p);
extern "C" void* ps3GxHandlePtr(uint32_t h);
namespace gx {
#endif
void* physToPtr(uint32_t phys) {
    phys &= 0x3FFFFFFF;
#ifdef SMS_PS3
    if (phys >= s_memSize) return ps3GxHandlePtr(phys);
#endif''')
    t=t.replace('''    uintptr_t off = reinterpret_cast<uintptr_t>(p) - reinterpret_cast<uintptr_t>(s_memBase);
    return static_cast<uint32_t>(off);''','''    uintptr_t off = reinterpret_cast<uintptr_t>(p) - reinterpret_cast<uintptr_t>(s_memBase);
#ifdef SMS_PS3
    if (off >= s_memSize) return ps3GxHandle(p);
#endif
    return static_cast<uint32_t>(off);''')
    open(p,'w').write(t)
PY
python3 - <<'PY'
# PS3: the port's log lines go to sms.log, the TTY and the boot console (lv2_backend.cpp)
p='platform/port_runtime.cpp'; t=open(p).read()
if 'ps3b_log_write' not in t:
    t=t.replace('''extern "C" void port_log(const char* fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	std::vfprintf(stderr, fmt, ap);
	va_end(ap);
	std::fflush(stderr);
}''','''extern "C" void ps3b_log_write(const char* text);
extern "C" void port_log(const char* fmt, ...)
{
	char buf[1024];
	va_list ap;
	va_start(ap, fmt);
	std::vsnprintf(buf, sizeof buf, fmt, ap);
	va_end(ap);
	ps3b_log_write(buf);
}''')
    open(p,'w').write(t)
p='platform/gx/src/gx_fifo.cpp'; t=open(p).read()
if 'ps3b_log_write' not in t:
    t=t.replace('''void logmsg(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "[sms_gx] ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\\n");
    va_end(ap);
}''','''}  // namespace gx
extern "C" void ps3b_log_write(const char* text);
namespace gx {
void logmsg(const char* fmt, ...) {
    char buf[1024];
    int n = snprintf(buf, sizeof buf, "[sms_gx] ");
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf + n, sizeof buf - n - 2, fmt, ap);
    va_end(ap);
    strcat(buf, "\\n");
    ps3b_log_write(buf);
}''')
    open(p,'w').write(t)
PY
python3 - <<'PY'
# trace markers in the THP decoder (v3.16)
p='platform/thp/thp_decode.cpp'; t=open(p).read()
if 'ps3_trace' not in t:
    t=t.replace('s32 decode(void** a)\n{','extern "C" void ps3_trace(const char* what);\ns32 decode(void** a)\n{\n\tps3_trace("[trace] thp: decoding a video frame");',1)
    t=t.replace('\td.frames++;\n\treturn r;','\td.frames++;\n\tps3_trace("[trace] thp: video frame decoded");\n\treturn r;',1)
    t=t.replace('extern "C" s32 THPVideoDecode(void* file, void* tileY, void* tileU, void* tileV, void* work)\n{','extern "C" s32 THPVideoDecode(void* file, void* tileY, void* tileU, void* tileV, void* work)\n{\n\tps3_trace("[trace] thp: THPVideoDecode");',1)
    open(p,'w').write(t)
PY
python3 - <<'PY'
# the retrace count without delivering interrupts (for the PS3 watchdog, on a thread that is not the game's)
p='platform/vi/vi.cpp'; t=open(p).read()
if 'port_vi_retraces_raw' not in t:
    t=t.replace('extern "C" u32 VIGetNextField(void) { return 1; }','extern "C" u32 port_vi_retraces_raw(void) { return g_retrace_count; }\nextern "C" u32 VIGetNextField(void) { return 1; }',1)
    open(p,'w').write(t)
PY
# v3.18: interrupts (and the scheduler's preemption) only on a game thread that owns the emulated
# CPU. VIGetRetraceCount/OSGetTime/DCFlushRange from the main or audio thread used to run them there.
python3 - <<'PY'
p='platform/os/os_thread.cpp'; t=open(p).read()
if 't_guest' not in t:
    t=t.replace("bool g_in_irq;\n","bool g_in_irq;\nthread_local bool t_guest; // a host thread that runs an OSThread\n",1)
    t=t.replace("\tg_irq_enabled = true;\n\tvoid* ret = h->func(h->arg);","\tt_guest = true;\n\tg_irq_enabled = true;\n\tvoid* ret = h->func(h->arg);",1)
    t=t.replace("\tg_cur            = t;\n\tg_cur_spin.store(t);\n\t__gCurrentThread = t;\n}","\tg_cur            = t;\n\tg_cur_spin.store(t);\n\t__gCurrentThread = t;\n\tt_guest = true;\n}",1)
    t=t.replace("extern \"C\" void port_irq_check(void)\n{\n\tif (!g_irq_enabled || g_in_irq)","extern \"C\" void port_irq_check(void)\n{\n\tif (!t_guest || !g_irq_enabled || g_in_irq)",1)
    assert t.count('t_guest')==4, t.count('t_guest')
    open(p,'w').write(t)
PY
# v3.19: the retrace clock from wall time (a starved timer thread made it run at ~4 Hz: game 2 fps, audio dry),
# the timer thread above the game's, and a report of the emulated threads when frames stop.
python3 - <<'PY'
p='platform/vi/vi.cpp'; t=open(p).read()
if 'SMS_PS3 retrace clock' not in t:
    old="void retrace_irq()\n{\n\tu32 n = g_pending.exchange(0);\n\tif (n == 0)\n\t\treturn;\n"
    new=("void retrace_irq()\n{\n#ifdef SMS_PS3 // SMS_PS3 retrace clock: retraces due by wall time, not by the timer thread's kicks\n"
         "\tstatic double t0;\n\tstatic unsigned long long delivered;\n\tg_pending.exchange(0);\n"
         "\tconst double now_s = seconds_now();\n\tif (t0 == 0)\n\t\tt0 = now_s;\n"
         "\tconst unsigned long long due_n = (unsigned long long)((now_s - t0) / (g_period_ns * 1e-9));\n"
         "\tu32 n = due_n > delivered ? (u32)(due_n - delivered) : 0;\n\tdelivered = due_n;\n\tif (n == 0)\n\t\treturn;\n"
         "#else\n\tu32 n = g_pending.exchange(0);\n\tif (n == 0)\n\t\treturn;\n#endif\n")
    assert old in t; t=t.replace(old,new,1)
    old2="void* timer_thread(void*)\n{\n"
    assert old2 in t
    t=t.replace(old2,"#ifdef SMS_PS3\nextern \"C\" void ps3_thread_set_self_prio(int prio);\n#endif\n"+old2+"#ifdef SMS_PS3\n\tps3_thread_set_self_prio(950); // above the game's threads (1001)\n#endif\n",1)
    open(p,'w').write(t)
p='platform/os/os_thread.cpp'; t=open(p).read()
if 'port_ps3_threads' not in t:
    old="extern \"C\" void port_irq_check(void)\n{\n"
    assert old in t
    t=t.replace(old,"void* volatile g_ps3_last_ra; // where the game last checked for interrupts (PS3 watchdog)\n"+old+"\tif (t_guest)\n\t\tg_ps3_last_ra = __builtin_return_address(0);\n",1)
    t+='''
// PS3 watchdog (main thread, read without the CPU lock): the emulated threads.
#include <stdio.h>
extern "C" int port_ps3_threads(char* b, int size)
{
	int n = snprintf(b, size, "[threads] %u, CPU owner %p, in irq %d, irqs %s, kicks %d, idle %.1f s, last irq check from %p\\n",
	                 (unsigned)g_threads.size(), (void*)g_cur, (int)g_in_irq, g_irq_enabled ? "on" : "off", g_irq_kicks.load(), g_idle_seconds, g_ps3_last_ra);
	for (size_t i = 0; i < g_threads.size() && i < 24 && n < size - 160; i++) {
		OSThread* t = g_threads[i];
		const char* st = t->state == OS_THREAD_STATE_READY ? "ready" : t->state == OS_THREAD_STATE_RUNNING ? "running"
		               : t->state == OS_THREAD_STATE_WAITING ? "waiting" : t->state == OS_THREAD_STATE_MORIBUND ? "exited" : "unused";
		n += snprintf(b + n, size - n, "[threads]   %p prio %d %s%s%s\\n", (void*)t, (int)t->priority, st,
		              t->suspend > 0 ? " suspended" : "", t == g_cur ? " <- CPU" : "");
	}
	return n;
}
'''
    open(p,'w').write(t)
PY
python3 - <<'PY'
p='game/src/System/Application.cpp'; t=open(p).read()
if 'ps3 app state' not in t:
    old="void TApplication::proc()\n{\n\twhile (mAppState != APP_STATE_QUIT) {\n\t\tu8 nextState = APP_STATE_DEFAULT;\n\t\tint iVar9    = 0;\n"
    assert old in t
    t=t.replace(old,"#ifdef SMS_PS3\nextern \"C\" void port_log(const char*, ...);\n#endif\n"+old+
      "#ifdef SMS_PS3 // ps3 app state\n\t\tport_log(\"[app] state %d, stage %d scenario %d\\n\", (int)mAppState, (int)mCurrArea.getStage(), (int)mCurrArea.getScenario());\n#endif\n",1)
    open(p,'w').write(t)
PY
# v3.21: where each waiting thread went to sleep (the watchdog's thread report)
python3 - <<'PY'
p='platform/os/os_thread.cpp'; t=open(p).read()
if 'sleep_lr' not in t:
    t=t.replace("\tbool irq_enabled; // saved interrupt-enable state while switched out\n","\tbool irq_enabled; // saved interrupt-enable state while switched out\n\tvoid* sleep_lr[6]; // PS3 watchdog: the call chain of its last OSSleepThread\n",1)
    old="\tself->state = OS_THREAD_STATE_WAITING;\n\tqueue_push(queue, self);\n\treschedule(false);\n}"
    assert old in t
    t=t.replace(old,"""#ifdef SMS_PS3
	if (Host* hh = host_of(self)) {
		void** sp = (void**)__builtin_frame_address(0);
		for (int i = 0; i < 6; i++) {
			hh->sleep_lr[i] = sp ? sp[2] : NULL;
			void** up = sp ? (void**)sp[0] : NULL;
			if (!up || up <= sp) { for (int j = i + 1; j < 6; j++) hh->sleep_lr[j] = NULL; break; }
			sp = up;
		}
	}
#endif
"""+old,1)
    t=t.replace('''		n += snprintf(b + n, size - n, "[threads]   %p prio %d %s%s%s\\n", (void*)t, (int)t->priority, st,
		              t->suspend > 0 ? " suspended" : "", t == g_cur ? " <- CPU" : "");''','''		n += snprintf(b + n, size - n, "[threads]   %p prio %d %s%s%s", (void*)t, (int)t->priority, st,
		              t->suspend > 0 ? " suspended" : "", t == g_cur ? " <- CPU" : "");
		std::map<OSThread*, Host*>::iterator it = g_hosts.find(t);
		if (it != g_hosts.end())
			n += snprintf(b + n, size - n, " entry %p%s%s", (void*)it->second->func, it->second->started ? "" : " (not started)", it->second->cancelled ? " (cancelled)" : "");
		if (it != g_hosts.end() && t->state == OS_THREAD_STATE_WAITING)
			for (int j = 0; j < 6 && it->second->sleep_lr[j]; j++)
				n += snprintf(b + n, size - n, " %p", it->second->sleep_lr[j]);
		n += snprintf(b + n, size - n, "\\n");''')
    assert 'sleep_lr[j]' in t
    open(p,'w').write(t)
PY
# v3.21: the draw-sync thread told FIFO pointers from its quit message (0x10000) by >= 0x80000000 (the
# GameCube's addresses); the PS3's MEM1 is at 0x70000000, so the first break point ended the thread and the
# game then waited on its full queue for ever (the stage load).
python3 - <<'PY'
p='game/src/System/DrawSyncManager.cpp'; t=open(p).read()
old="\t\tif ((size_t)msg >= 0x80000000) {"
if old in t:
    t=t.replace(old,"#ifdef SMS_PS3 // MEM1 below 0x80000000: a pointer is any message above the quit message\n\t\tif ((size_t)msg > 0x10000) {\n#else\n"+old+"\n#endif",1)
    open(p,'w').write(t)
PY
