// Minimal kernel/xam HLE: critical sections, TLS, memory, strings, misc. Everything else stays a weak stub
// (import_unimplemented) until the boot log shows it is needed.
#include "guest.h"
#include <atomic>
#include <unistd.h>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

#define R3 ctx.r3.u32
#define R4 ctx.r4.u32
#define R5 ctx.r5.u32
#define R6 ctx.r6.u32
#define RET(v) do { ctx.r3.u64 = (uint32_t)(v); } while (0)

// ---- critical sections: host recursive mutex keyed by guest address ----
static std::mutex gCsMapMutex;
static std::unordered_map<uint32_t, std::recursive_mutex*> gCs;
static std::recursive_mutex& cs_of(uint32_t a) {
    std::lock_guard<std::mutex> g(gCsMapMutex);
    auto& p = gCs[a];
    if (!p) p = new std::recursive_mutex();
    return *p;
}
PPC_FUNC(__imp__RtlInitializeCriticalSection) { IMPORT_ENTER(RtlInitializeCriticalSection); cs_of(R3); }
PPC_FUNC(__imp__RtlInitializeCriticalSectionAndSpinCount) { IMPORT_ENTER(RtlInitializeCriticalSectionAndSpinCount); cs_of(R3); }
PPC_FUNC(__imp__RtlEnterCriticalSection) { cs_of(R3).lock(); }
PPC_FUNC(__imp__RtlLeaveCriticalSection) { cs_of(R3).unlock(); }
PPC_FUNC(__imp__RtlTryEnterCriticalSection) { RET(cs_of(R3).try_lock() ? 1 : 0); }

// ---- TLS (per host thread) ----
static std::mutex gTlsMutex;
static uint32_t gTlsNext = 0;
static thread_local std::unordered_map<uint32_t, uint32_t> tTls;
PPC_FUNC(__imp__KeTlsAlloc) { IMPORT_ENTER(KeTlsAlloc); std::lock_guard<std::mutex> g(gTlsMutex); RET(gTlsNext++); }
PPC_FUNC(__imp__KeTlsFree) { RET(1); }
PPC_FUNC(__imp__KeTlsGetValue) { RET(tTls[R3]); }
PPC_FUNC(__imp__KeTlsSetValue) { tTls[R3] = R4; RET(1); }

// ---- memory ----
PPC_FUNC(__imp__ExAllocatePoolTypeWithTag) { IMPORT_ENTER(ExAllocatePoolTypeWithTag); RET(guest_alloc(R3, 16)); }
PPC_FUNC(__imp__ExFreePool) {}
PPC_FUNC(__imp__XamAlloc) { IMPORT_ENTER(XamAlloc); RET(guest_alloc(R4, 16)); }   // (flags, size)
PPC_FUNC(__imp__XamFree) {}
// NtAllocateVirtualMemory(PVOID* base, SIZE_T* size, type, protect)  -- r3, r4, r5, r6 (xbox360 adds nothing before)
PPC_FUNC(__imp__NtAllocateVirtualMemory) {
    IMPORT_ENTER(NtAllocateVirtualMemory);
    uint32_t pBase = R3, pSize = R4;
    uint32_t size = rd32(pSize), want = rd32(pBase);
    uint32_t a = want ? want : guest_alloc((size + 0xFFF) & ~0xFFFu, 0x1000);
    if (want && !guest_commit(want, size)) a = 0;
    if (!a) { RET(0xC0000017u); return; }
    wr32(pBase, a); wr32(pSize, (size + 0xFFF) & ~0xFFFu);
    RET(0);
}
PPC_FUNC(__imp__NtFreeVirtualMemory) { RET(0); }
// MmAllocatePhysicalMemoryEx(type, size, protect, minAddr, maxAddr, alignment)
PPC_FUNC(__imp__MmAllocatePhysicalMemoryEx) {
    IMPORT_ENTER(MmAllocatePhysicalMemoryEx);
    uint32_t align = ctx.r8.u32 ? ctx.r8.u32 : 0x1000;
    RET(guest_alloc_physical(R4, align));
}
PPC_FUNC(__imp__MmFreePhysicalMemory) {}
PPC_FUNC(__imp__MmGetPhysicalAddress) { RET(R3 & 0x1FFFFFFF); }

// ---- strings / memory helpers ----
PPC_FUNC(__imp__RtlInitAnsiString) {   // (ANSI_STRING*, const char*)
    uint32_t len = 0; if (R4) while (rd8(R4 + len)) ++len;
    wr16(R3, len); wr16(R3 + 2, R4 ? len + 1 : 0); wr32(R3 + 4, R4);
}
PPC_FUNC(__imp__RtlInitUnicodeString) {
    uint32_t len = 0; if (R4) while (rd16(R4 + len * 2)) ++len;
    wr16(R3, len * 2); wr16(R3 + 2, R4 ? len * 2 + 2 : 0); wr32(R3 + 4, R4);
}
PPC_FUNC(__imp__RtlFillMemoryUlong) { for (uint32_t i = 0; i < R4 / 4; ++i) wr32(R3 + i * 4, R5); }
PPC_FUNC(__imp__RtlCompareMemoryUlong) {
    uint32_t i = 0; for (; i < R4 / 4; ++i) if (rd32(R3 + i * 4) != R5) break;
    RET(i * 4);
}

// ---- misc ----
PPC_FUNC(__imp__KeQueryPerformanceFrequency) { RET(50000000); }
PPC_FUNC(__imp__XGetGameRegion) { RET(0xFF); }       // region-free
PPC_FUNC(__imp__DbgPrint) { IMPORT_ENTER(DbgPrint); if (R3) fprintf(stderr, "[DbgPrint] %s\n", (const char*)(gBase + R3)); }

// ---- variable imports: each slot receives a pointer to zeroed guest memory ----
struct VarSlot { const char* name; uint32_t slot; };
static const VarSlot kVars[] = {
#include "import_vars.inc"
};
void init_import_variables() {
    for (auto& v : kVars) {
        uint32_t p = guest_alloc(0x100, 16);
        wr32(v.slot, p);
        if (!strcmp(v.name, "VdGpuClockInMHz")) wr32(p, 500);
        if (!strcmp(v.name, "KeTimeStampBundle")) wr32(p + 0x10, 1000);   // TickCount stub
        if (!strcmp(v.name, "XboxKrnlVersion")) { wr16(p, 2); wr16(p + 2, 0); wr16(p + 4, 17559); wr16(p + 6, 0x8000); }
    }
}

// ---- dynamic module loading: xam.xex etc. are HLE'd, so XexGetProcedureAddress hands out host thunks ----
static uint32_t gOrdinal[64];
static uint32_t gThunkAddr[64];
static int gThunkCount = 0;
template <int N> static void ordinal_thunk(PPCContext& ctx, uint8_t* base) {
    (void)base;
    static bool once = false;
    if (!once) { once = true; fprintf(stderr, "[UNIMPLEMENTED] dynamic ordinal %u (via XexGetProcedureAddress) r3=%08X\n", gOrdinal[N], ctx.r3.u32); }
    ctx.r3.u64 = 0;
}
template <int... I> static void fill_thunks(std::integer_sequence<int, I...>, PPCFunc** out) { ((out[I] = ordinal_thunk<I>), ...); }
PPC_FUNC(__imp__XexLoadImage) {
    IMPORT_ENTER(XexLoadImage);
    if (R6) wr32(R6, guest_alloc(0x100, 16));   // the game dereferences the handle (module record)
    RET(0);
}
PPC_FUNC(__imp__XexGetProcedureAddress) {
    IMPORT_ENTER(XexGetProcedureAddress);
    static PPCFunc* fns[64]; static bool init = false;
    if (!init) { fill_thunks(std::make_integer_sequence<int, 64>{}, fns); init = true; }
    if (gThunkCount >= 64) { RET(0xC0000001u); return; }
    const int i = gThunkCount++;
    gOrdinal[i] = R4;
    gThunkAddr[i] = guest_register_thunk(fns[i]);
    wr32(R5, gThunkAddr[i]);
    RET(0);
}

extern "C" void dump_func_trace() __attribute__((weak));
PPC_FUNC(__imp__XamLoaderTerminateTitle) {
    fprintf(stderr, "[boot] XamLoaderTerminateTitle called\n");
    if (dump_func_trace) dump_func_trace();
    fflush(stderr); _exit(0);
}
