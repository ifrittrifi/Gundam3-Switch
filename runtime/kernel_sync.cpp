// Threads, events, semaphores, timers (stub), waits. One global mutex + condition variable: simple and correct.
// Dispatcher objects are keyed by guest address; handle-created objects get a shadow header in guest memory.
#include "guest.h"
#include <atomic>
#include <chrono>
#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include "platform.h"
#include <pthread.h>
#include <unordered_map>

#define R3 ctx.r3.u32
#define R4 ctx.r4.u32
#define R5 ctx.r5.u32
#define R6 ctx.r6.u32
#define R7 ctx.r7.u32
#define R8 ctx.r8.u32
#define R9 ctx.r9.u32
#define RET(v) do { ctx.r3.u64 = (uint32_t)(v); } while (0)

enum { T_NOTIF_EVENT = 0, T_SYNC_EVENT = 1, T_MUTANT = 2, T_SEMAPHORE = 5, T_THREAD = 6, T_TIMER = 8 };
static const uint32_t STATUS_TIMEOUT = 0x102, STATUS_SUCCESS = 0, STATUS_INVALID_HANDLE = 0xC0000008u;

struct Obj {
    int type = T_NOTIF_EVENT;
    int signal = 0;          // events / semaphore count / mutant (1 = free)
    int limit = 0x7FFFFFFF;
    uint32_t addr = 0;       // guest shadow / embedded address
    bool done = false;       // thread finished
    int suspend = 0;
    uint32_t tid = 0;
    uint32_t exitCode = 0;
    uint32_t refs = 1;
};

static std::mutex gM;
static std::condition_variable gCv;
static std::unordered_map<uint32_t, Obj*> gByAddr;
static std::unordered_map<uint32_t, Obj*> gHandles;
static uint32_t gNextHandle = 0x1000;
static std::atomic<uint32_t> gNextTid{2};
static thread_local uint32_t tKThread = 0;
uint32_t g3_current_guest_tid() { return (tKThread && gBase) ? rd32(tKThread + 0x14C) : 0; }

extern "C" void g3_trace_target() __attribute__((weak));
extern "C" void dump_func_trace() __attribute__((weak));

static Obj* obj_at(uint32_t a) {            // gM held
    auto it = gByAddr.find(a);
    if (it != gByAddr.end()) return it->second;
    Obj* o = new Obj(); o->addr = a;
    o->type = rd8(a) & 0x7F; o->signal = (int)rd32(a + 4);   // game-initialised KEVENT / KSEMAPHORE header
    if (o->type == T_SEMAPHORE) o->limit = (int)rd32(a + 0x10);
    gByAddr[a] = o; return o;
}
static Obj* new_obj(int type, int signal) {  // gM held; creates a shadow object
    Obj* o = new Obj(); o->type = type; o->signal = signal;
    o->addr = guest_alloc(0x40, 16); wr8(o->addr, (uint8_t)type); wr32(o->addr + 4, signal);
    gByAddr[o->addr] = o; return o;
}
static uint32_t new_handle(Obj* o) { uint32_t h = gNextHandle; gNextHandle += 4; gHandles[h] = o; return h; }
static Obj* by_handle(uint32_t h) { auto it = gHandles.find(h); return it == gHandles.end() ? nullptr : it->second; }

static bool signaled(Obj* o) {
    if (o->type == T_THREAD) return o->done;
    if (o->type == T_MUTANT) return o->signal > 0;
    return o->signal > 0;
}
static void consume(Obj* o) {
    if (o->type == T_SYNC_EVENT) o->signal = 0;
    else if (o->type == T_SEMAPHORE) o->signal--;
    else if (o->type == T_MUTANT) o->signal = 0;
    else if (o->type == T_TIMER) { /* sync timers: not modelled */ }
}
static void sync_hdr(Obj* o) { if (o->addr) wr32(o->addr + 4, (uint32_t)o->signal); }

// timeout: guest pointer to LARGE_INTEGER (100 ns units; negative = relative). 0 pointer = infinite.
static uint32_t wait_one_locked(std::unique_lock<std::mutex>& lk, Obj* o, uint32_t pTimeout) {
    auto ok = [&] { return signaled(o); };
    if (!pTimeout && !ok() && getenv("GUNDAM3_TRACE_WAITS"))
        fprintf(stderr, "[wait] thread %u blocks on obj addr=%08X type=%d signal=%d\n", tKThread ? rd32(tKThread + 0x14C) : 0, o->addr, o->type, o->signal);
    if (!pTimeout) { gCv.wait(lk, ok); }
    else {
        int64_t t = (int64_t)__builtin_bswap64(*(uint64_t*)(gBase + pTimeout));
        if (t == 0) { if (!ok()) return STATUS_TIMEOUT; }
        else {
            int64_t us = (t < 0 ? -t : t) / 10;
            if (!gCv.wait_for(lk, std::chrono::microseconds(us), ok)) return STATUS_TIMEOUT;
        }
    }
    consume(o); sync_hdr(o);
    return STATUS_SUCCESS;
}
static uint32_t wait_any_locked(std::unique_lock<std::mutex>& lk, Obj** os, int n, bool all, uint32_t pTimeout) {
    auto pick = [&]() -> int {
        if (all) { for (int i = 0; i < n; ++i) if (!signaled(os[i])) return -1; return 0; }
        for (int i = 0; i < n; ++i) if (signaled(os[i])) return i; return -1; };
    int idx = -1;
    auto ok = [&] { idx = pick(); return idx >= 0; };
    if (!pTimeout) gCv.wait(lk, ok);
    else {
        int64_t t = (int64_t)__builtin_bswap64(*(uint64_t*)(gBase + pTimeout));
        if (t == 0) { if (!ok()) return STATUS_TIMEOUT; }
        else if (!gCv.wait_for(lk, std::chrono::microseconds((t < 0 ? -t : t) / 10), ok)) return STATUS_TIMEOUT;
    }
    if (all) for (int i = 0; i < n; ++i) { consume(os[i]); sync_hdr(os[i]); }
    else { consume(os[idx]); sync_hdr(os[idx]); }
    return all ? 0 : (uint32_t)idx;
}

// ---- per-thread guest context ----
void init_thread_ctx(PPCContext& ctx, uint32_t stackSize) {
    const uint32_t stack = guest_alloc(stackSize, 0x1000);
    const uint32_t tls = guest_alloc(0x4000, 0x1000), pcr = guest_alloc(0x1000, 0x1000);
    const uint32_t kthread = guest_alloc(0x400, 16);   // fake KTHREAD: r13+0x100 -> thread, thread+0x14C = thread id
    wr32(pcr + 0x00, tls); wr32(pcr + 0x70, tls); wr32(pcr + 0x100, kthread);   // [r13+0] = static TLS block
    wr32(kthread + 0x14C, gNextTid.fetch_add(1));
    wr32(kthread + 0x14C, rd32(kthread + 0x14C));
    ctx.r1.u64 = stack + stackSize - 0x100;
    ctx.r13.u64 = pcr;
    tKThread = kthread;
}

// ---- events ----
// NtCreateEvent(PHANDLE, POBJECT_ATTRIBUTES, EVENT_TYPE (0 notification / 1 sync), BOOLEAN initial)
PPC_FUNC(__imp__NtCreateEvent) {
    IMPORT_ENTER(NtCreateEvent);
    std::lock_guard<std::mutex> g(gM);
    Obj* o = new_obj(R5 ? T_SYNC_EVENT : T_NOTIF_EVENT, R6 & 0xFF ? 1 : 0);
    wr32(R3, new_handle(o)); RET(0);
}
PPC_FUNC(__imp__NtSetEvent) {
    std::lock_guard<std::mutex> g(gM); Obj* o = by_handle(R3);
    if (!o) { RET(STATUS_INVALID_HANDLE); return; }
    if (R4) wr32(R4, o->signal); o->signal = 1; sync_hdr(o); gCv.notify_all(); RET(0);
}
PPC_FUNC(__imp__NtClearEvent) { std::lock_guard<std::mutex> g(gM); Obj* o = by_handle(R3); if (o) { o->signal = 0; sync_hdr(o); } RET(0); }
PPC_FUNC(__imp__KeSetEvent) {   // (PKEVENT, increment, wait) -> previous state
    std::lock_guard<std::mutex> g(gM); Obj* o = obj_at(R3);
    uint32_t prev = o->signal ? 1 : 0; o->signal = 1; sync_hdr(o); gCv.notify_all(); RET(prev);
}
PPC_FUNC(__imp__KeResetEvent) {
    std::lock_guard<std::mutex> g(gM); Obj* o = obj_at(R3);
    uint32_t prev = o->signal ? 1 : 0; o->signal = 0; sync_hdr(o); RET(prev);
}

// ---- semaphores ----
// NtCreateSemaphore(PHANDLE, POBJECT_ATTRIBUTES, initial, max)
PPC_FUNC(__imp__NtCreateSemaphore) {
    IMPORT_ENTER(NtCreateSemaphore);
    std::lock_guard<std::mutex> g(gM);
    Obj* o = new_obj(T_SEMAPHORE, (int)R5); o->limit = (int)R6; wr32(R3, new_handle(o)); RET(0);
}
PPC_FUNC(__imp__NtReleaseSemaphore) {   // (handle, count, PLONG prev)
    std::lock_guard<std::mutex> g(gM); Obj* o = by_handle(R3);
    if (!o) { RET(STATUS_INVALID_HANDLE); return; }
    if (R5) wr32(R5, o->signal);
    o->signal = std::min(o->limit, o->signal + (int)R4); sync_hdr(o); gCv.notify_all(); RET(0);
}
PPC_FUNC(__imp__KeReleaseSemaphore) {   // (PKSEMAPHORE, increment, adjustment, wait) -> previous
    std::lock_guard<std::mutex> g(gM); Obj* o = obj_at(R3);
    uint32_t prev = (uint32_t)o->signal; o->signal = std::min(o->limit, o->signal + (int)R5); sync_hdr(o); gCv.notify_all(); RET(prev);
}

// ---- timers: objects exist but never fire yet ----
PPC_FUNC(__imp__NtCreateTimer) { IMPORT_ENTER(NtCreateTimer); std::lock_guard<std::mutex> g(gM); Obj* o = new_obj(T_TIMER, 0); wr32(R3, new_handle(o)); RET(0); }
PPC_FUNC(__imp__NtSetTimerEx) { IMPORT_ENTER(NtSetTimerEx); RET(0); }
PPC_FUNC(__imp__NtCancelTimer) { RET(0); }

// ---- waits ----
PPC_FUNC(__imp__KeWaitForSingleObject) {   // (obj, reason, mode, alertable, timeout*)
    std::unique_lock<std::mutex> lk(gM); Obj* o = obj_at(R3);
    uint32_t r = wait_one_locked(lk, o, R7); RET(r);
}
PPC_FUNC(__imp__NtWaitForSingleObjectEx) {  // (handle, mode, alertable, timeout*)
    std::unique_lock<std::mutex> lk(gM); Obj* o = by_handle(R3);
    if (!o) { RET(STATUS_INVALID_HANDLE); return; }
    uint32_t r = wait_one_locked(lk, o, R6); RET(r);
}
// KeWaitForMultipleObjects(count, objs**, waitType (0 all / 1 any), reason, mode, alertable, timeout*, waitblock*)
PPC_FUNC(__imp__KeWaitForMultipleObjects) {
    std::unique_lock<std::mutex> lk(gM); Obj* os[64]; uint32_t n = std::min(R3, 64u);
    for (uint32_t i = 0; i < n; ++i) os[i] = obj_at(rd32(R4 + i * 4));
    RET(wait_any_locked(lk, os, (int)n, R5 == 0, ctx.r9.u32));
}
// NtWaitForMultipleObjectsEx(count, handles*, waitType, mode, alertable, timeout*)
PPC_FUNC(__imp__NtWaitForMultipleObjectsEx) {
    std::unique_lock<std::mutex> lk(gM); Obj* os[64]; uint32_t n = std::min(R3, 64u);
    for (uint32_t i = 0; i < n; ++i) { os[i] = by_handle(rd32(R4 + i * 4)); if (!os[i]) { RET(STATUS_INVALID_HANDLE); return; } }
    RET(wait_any_locked(lk, os, (int)n, R5 == 0, ctx.r8.u32));
}
PPC_FUNC(__imp__KeDelayExecutionThread) {   // (mode, alertable, interval*)
    int64_t t = R5 ? (int64_t)__builtin_bswap64(*(uint64_t*)(gBase + R5)) : 0;
    g3_sleep_us((unsigned)(t < 0 ? -t / 10 : 0)); RET(0);
}

// ---- handles / objects ----
void signal_event_handle(uint32_t h) { std::lock_guard<std::mutex> g(gM); Obj* o = by_handle(h); if (o) { o->signal = 1; sync_hdr(o); gCv.notify_all(); } }
bool file_close(uint32_t h);
PPC_FUNC(__imp__NtClose) { if (file_close(R3)) { RET(0); return; } std::lock_guard<std::mutex> g(gM); gHandles.erase(R3); RET(0); }
PPC_FUNC(__imp__NtDuplicateObject) {   // (handle, *newHandle, options)
    std::lock_guard<std::mutex> g(gM); Obj* o = by_handle(R3);
    if (!o) { RET(STATUS_INVALID_HANDLE); return; }
    if (R4) wr32(R4, new_handle(o)); RET(0);
}
PPC_FUNC(__imp__ObReferenceObjectByHandle) {   // (handle, objectType, void** out)
    std::lock_guard<std::mutex> g(gM); Obj* o = by_handle(R3);
    if (!o) { RET(STATUS_INVALID_HANDLE); return; }
    wr32(R5, o->addr); RET(0);
}
PPC_FUNC(__imp__ObReferenceObject) {}
PPC_FUNC(__imp__ObDereferenceObject) {}
PPC_FUNC(__imp__ObIsTitleObject) { RET(1); }

// ---- spin locks: serialise on a host mutex keyed by the guest lock word ----
static std::mutex gSpinMapM; static std::unordered_map<uint32_t, std::mutex*> gSpin;
static std::mutex& spin_of(uint32_t a) { std::lock_guard<std::mutex> g(gSpinMapM); auto& p = gSpin[a]; if (!p) p = new std::mutex(); return *p; }
PPC_FUNC(__imp__KfAcquireSpinLock) { spin_of(R3).lock(); RET(0); }
PPC_FUNC(__imp__KfReleaseSpinLock) { spin_of(R3).unlock(); }
PPC_FUNC(__imp__KeAcquireSpinLockAtRaisedIrql) { spin_of(R3).lock(); }
PPC_FUNC(__imp__KeReleaseSpinLockFromRaisedIrql) { spin_of(R3).unlock(); }
PPC_FUNC(__imp__KeLockL2) {}
PPC_FUNC(__imp__KeUnlockL2) {}

// ---- threads ----
struct ThreadArgs { Obj* o; uint32_t apiStartup, start, startCtx, stackSize; };
static thread_local Obj* tCurObj = nullptr;
static void finish_thread(Obj* o, uint32_t code) {
    std::lock_guard<std::mutex> g(gM);
    o->exitCode = code; o->done = true; o->signal = 1; sync_hdr(o);
    wr32(o->addr + 0x140, code);   // the game reads signal (+4) and exit code (+0x140)
    gCv.notify_all();
}
static void* thread_entry(void* arg) {
    ThreadArgs* a = (ThreadArgs*)arg;
    PPCContext ctx = {};
    init_thread_ctx(ctx, a->stackSize);
    uint8_t* base = gBase;
    tCurObj = a->o;
    g3_set_thread_name("guest-thread");
    {   // wait while created suspended
        std::unique_lock<std::mutex> lk(gM);
        gCv.wait(lk, [&] { return a->o->suspend == 0; });
    }
    const bool traced = getenv("G3_TRACE_TID") && (uint32_t)atoi(getenv("G3_TRACE_TID")) == a->o->tid && g3_trace_target;
    if (traced) g3_trace_target();
    if (a->apiStartup) { ctx.r3.u64 = a->start; ctx.r4.u64 = a->startCtx; PPC_CALL_INDIRECT_FUNC(a->apiStartup); }
    else { ctx.r3.u64 = a->startCtx; PPC_CALL_INDIRECT_FUNC(a->start); }
    if (traced) { fprintf(stderr, "[thread %u] finished, exit code %u\n", a->o->tid, ctx.r3.u32); if (dump_func_trace) dump_func_trace(); }
    fprintf(stderr, "[thread %u] returned, exit code %u (thread parked)\n", a->o->tid, ctx.r3.u32);
    finish_thread(a->o, ctx.r3.u32);
    // Park instead of returning: on the Switch a detached thread that exits can fault with pc=0 while libnx frees its stack.
    for (;;) g3_sleep_us(1000000);
}
// ExCreateThread(PHANDLE, stackSize, PDWORD tid, apiThreadStartup, startRoutine, startContext, flags)
PPC_FUNC(__imp__ExCreateThread) {
    IMPORT_ENTER(ExCreateThread);
    std::lock_guard<std::mutex> g(gM);
    Obj* o = new_obj(T_THREAD, 0);
    o->tid = gNextTid.fetch_add(1);
    o->suspend = (R9 & 1) ? 1 : 0;
    auto* a = new ThreadArgs{o, R6, R7, R8, R4 ? R4 : 0x40000};
    if (a->stackSize < 0x10000) a->stackSize = 0x10000;
    fprintf(stderr, "[thread] create id=%u start=%08X ctx=%08X flags=%X\n", o->tid, R7, R8, R9);
    if (!g3_spawn(thread_entry, a, 2u << 20)) { fprintf(stderr, "[thread] pthread_create failed\n"); RET(0xC0000017u); return; }
    if (R3) wr32(R3, new_handle(o));
    if (R5) wr32(R5, o->tid);
    RET(0);
}
PPC_FUNC(__imp__ExTerminateThread) {
    fprintf(stderr, "[thread %u] ExTerminateThread code %u (thread parked)\n", tCurObj ? tCurObj->tid : 0, R3);
    if (tCurObj) finish_thread(tCurObj, R3);
    for (;;) g3_sleep_us(1000000);
}
PPC_FUNC(__imp__NtResumeThread) {   // (handle, *prevCount)
    std::lock_guard<std::mutex> g(gM); Obj* o = by_handle(R3);
    if (!o) { RET(STATUS_INVALID_HANDLE); return; }
    if (R4) wr32(R4, o->suspend);
    if (o->suspend > 0) o->suspend--; gCv.notify_all(); RET(0);
}
PPC_FUNC(__imp__NtSuspendThread) { std::lock_guard<std::mutex> g(gM); Obj* o = by_handle(R3); if (o) { if (R4) wr32(R4, o->suspend); o->suspend++; } RET(0); }
PPC_FUNC(__imp__KeSetBasePriorityThread) { RET(0); }
PPC_FUNC(__imp__KeQueryBasePriorityThread) { RET(0); }
PPC_FUNC(__imp__KeSetAffinityThread) { RET(0); }
PPC_FUNC(__imp__ObLookupThreadByThreadId) { RET(0xC000000Bu); }

// ---- time ----
PPC_FUNC(__imp__KeQuerySystemTime) {   // (PLARGE_INTEGER) 100 ns since 1601
    using namespace std::chrono;
    uint64_t t = (uint64_t)duration_cast<microseconds>(system_clock::now().time_since_epoch()).count() * 10 + 116444736000000000ull;
    wr64(R3, t);
}
static uint32_t gProcType = 1;
PPC_FUNC(__imp__KeSetCurrentProcessType) { gProcType = R3; }
PPC_FUNC(__imp__KeGetCurrentProcessType) { RET(gProcType); }
PPC_FUNC(__imp__KeEnterCriticalRegion) {}
PPC_FUNC(__imp__KeLeaveCriticalRegion) {}
