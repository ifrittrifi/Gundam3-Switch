#include <atomic>
#include "guest.h"
#ifdef __SWITCH__
#include <switch.h>
#include <malloc.h>
#else
#include <sys/mman.h>
#endif
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>
#include "ppc_recomp_shared.h"

uint8_t* gBase = nullptr;
// Compact guest layout (the Switch cannot map arbitrary pages: svcMapPhysicalMemory needs SystemResourceSize, which homebrew lacks).
// The whole window [kWinLo, kWinHi) is ONE contiguous host block; gBase = block - kWinLo. Everything the game can touch must lie inside:
//   0x7FC80000  Xenos register page (the game writes the ring-buffer write pointer here with a hard-coded address)
//   0x82000000  decrypted image, then the function-pointer table (8 bytes per 4 bytes of code), then thunk slots
//   0x83600000+ pool for guest heap, stacks and "physical" memory. Physical address P = V & 0x1FFFFFFF, so V = 0x80000000 + P.
static constexpr uint32_t kWinLo = 0x7FC80000, kWinHi = 0xA0000000, kPoolStart = 0x83600000;
static std::mutex gAllocMutex;
static uint32_t gPoolNext = kPoolStart;
static constexpr uint32_t kPage = 0x1000;

static uint32_t align_up(uint32_t v, uint32_t a) { return (v + a - 1) & ~(a - 1); }
uint64_t guest_mapped_bytes() { return gPoolNext - kPoolStart; }   // pool bytes handed out so far

bool guest_commit(uint32_t addr, uint32_t size) {
    if (!size) size = 1;
    if (addr < kWinLo || (uint64_t)addr + size > kWinHi) {
        fprintf(stderr, "[guest] address range %08X+%X is outside the guest window [%08X, %08X)\n", addr, size, kWinLo, kWinHi);
        return false;
    }
#ifdef __SWITCH__
    return true;   // the whole window is already usable memory
#else
    const uint64_t start = addr & ~(uint64_t)(kPage - 1);
    const uint64_t len = (((uint64_t)addr + size + kPage - 1) & ~(uint64_t)(kPage - 1)) - start;
    return mprotect(gBase + start, len, PROT_READ | PROT_WRITE) == 0;
#endif
}

static uint32_t pool_alloc(uint32_t size, uint32_t align) {
    std::lock_guard<std::mutex> g(gAllocMutex);
    const uint32_t addr = align_up(gPoolNext, align < 16 ? 16 : align);
    if ((uint64_t)addr + size > kWinHi) { fprintf(stderr, "[guest] pool exhausted (request %u bytes, %u MB used)\n", size, (gPoolNext - kPoolStart) >> 20); return 0; }
    if (!guest_commit(addr, size ? size : 1)) return 0;
    gPoolNext = align_up(addr + size, 16);
    return addr;   // zeroed: the window starts zeroed and the pool never reuses memory
}
uint32_t guest_alloc(uint32_t size, uint32_t align) { return pool_alloc(size, align); }
uint32_t guest_alloc_physical(uint32_t size, uint32_t align) { return pool_alloc(size, align < kPage ? kPage : align); }

static void g3_bad_call(PPCContext& ctx, uint8_t* base) {
    static std::atomic<int> n{0};
    const int k = n++;
    if (k < 40) fprintf(stderr, "[bad-call #%d] no function for ctr=%08X lr=%08X r3=%08X r4=%08X r1=%08X -> returning 0\n", k, ctx.ctr.u32, (uint32_t)ctx.lr, ctx.r3.u32, ctx.r4.u32, ctx.r1.u32);
    ctx.r3.u64 = 0;
}

static thread_local const char* tName = "other";
void g3_set_thread_name(const char* n) { tName = n; }
const char* g3_thread_name() { return tName; }
// Ring of the last indirect calls (target, lr) per thread; printed by the crash handler of the faulting thread.
static thread_local uint32_t tRing[32][2]; static thread_local unsigned tRingN = 0;
extern "C" void g3_ring_push(uint32_t target, uint32_t lr) { tRing[tRingN & 31][0] = target; tRing[tRingN & 31][1] = lr; ++tRingN; }
static thread_local const char* tFn[64]; static thread_local unsigned tFnN = 0;
extern "C" void g3_fn_enter(const char* name) { tFn[tFnN++ & 63] = name; }
void g3_ring_dump() {
    // Written to be safe inside the crash handler: every pointer is checked before it is read.
    fprintf(stderr, "  functions entered by this thread: %u; last ones, newest last:", tFnN);
    for (unsigned i = tFnN > 24 ? tFnN - 24 : 0; i < tFnN; ++i) {
        const char* p = tFn[i & 63];
        bool ok = p != nullptr;
#ifdef __SWITCH__
        if (ok) { MemoryInfo mi; u32 pi; ok = R_SUCCEEDED(svcQueryMemory(&mi, &pi, (u64)p)) && (mi.perm & 1) && (u64)p + 32 <= mi.addr + mi.size; }
#endif
        if (!ok) { fprintf(stderr, " <bad:%p>", (const void*)p); continue; }
        fprintf(stderr, " %.24s", strncmp(p, "__imp__", 7) == 0 ? p + 7 : p);
    }
    fprintf(stderr, "\n");
    fprintf(stderr, "  last indirect calls (target<-lr), newest last:");
    for (unsigned i = tRingN > 16 ? tRingN - 16 : 0; i < tRingN; ++i) fprintf(stderr, " %08X<-%08X", tRing[i & 31][0], tRing[i & 31][1]);
    fprintf(stderr, "\n");
}
extern "C" void g3_bad_target(PPCContext& ctx, uint32_t target) {
    static std::atomic<int> n{0};
    const int k = n++;
    if (k < 40) fprintf(stderr, "[bad-target #%d] guest tid %u calls %08X from lr=%08X r3=%08X r4=%08X -> returning 0\n", k, g3_current_guest_tid(), target, (uint32_t)ctx.lr, ctx.r3.u32, ctx.r4.u32);
    ctx.r3.u64 = 0;
}

bool guest_init(const char* imagePath) {
#ifdef __SWITCH__
    {
        u64 info = 0;
        svcGetInfo(&info, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0); const u64 totalMem = info;
        svcGetInfo(&info, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
        fprintf(stderr, "[guest] app memory: total %llu MB, used %llu MB\n", (unsigned long long)(totalMem >> 20), (unsigned long long)(info >> 20));
        const size_t winSize = (size_t)(kWinHi - kWinLo);
        void* blk = aligned_alloc(0x10000, winSize);
        fprintf(stderr, "[guest] aligned_alloc(%zu MB) -> %p\n", winSize >> 20, blk);
        if (!blk) { fprintf(stderr, "[guest] not enough memory for the guest window (run through title override for the full memory budget)\n"); return false; }
        memset(blk, 0, winSize);
        gBase = (uint8_t*)blk - kWinLo;
    }
#else
    const size_t total = 0x100000000ull + 0x10000;
    void* p = mmap(nullptr, total, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED) { perror("mmap guest space"); return false; }
    gBase = (uint8_t*)(((uintptr_t)p + 0xFFFF) & ~(uintptr_t)0xFFFF);
#endif
    if (((uintptr_t)gBase & 0x1F) != 0) { fprintf(stderr, "[guest] base %p is not 32-byte aligned\n", (void*)gBase); return false; }

    // image (decrypted by tools/xex_dump) + function table + thunk slots (thunk addresses are 0x825E4000+4n, inside the code-range formula)
    const uint32_t tableEnd = (uint32_t)(PPC_IMAGE_BASE + PPC_IMAGE_SIZE + PPC_CODE_SIZE * 2);
    if (!guest_commit((uint32_t)PPC_IMAGE_BASE, kPoolStart - (uint32_t)PPC_IMAGE_BASE)) { fprintf(stderr, "[guest] cannot commit image/table\n"); return false; }
    (void)tableEnd;
    FILE* f = fopen(imagePath, "rb");
    if (!f) { fprintf(stderr, "[guest] cannot open %s\n", imagePath); return false; }
    const size_t n = fread(gBase + PPC_IMAGE_BASE, 1, (size_t)PPC_IMAGE_SIZE, f);
    fclose(f);
    if (n != PPC_IMAGE_SIZE) { fprintf(stderr, "[guest] image is %zu bytes, expected %llu\n", n, (unsigned long long)PPC_IMAGE_SIZE); return false; }

    size_t count = 0;
    for (PPCFuncMapping* m = PPCFuncMappings; m->guest; ++m, ++count)
        PPC_LOOKUP_FUNC(gBase, m->guest) = m->host;
    // Empty function-table slots (code range and the unused tail up to the pool) call a trap instead of a null pointer:
    // a null call is an instruction abort at pc=0 on the Switch with no information. The trap logs the target and returns 0.
    for (uint64_t y = PPC_CODE_BASE; y < 0x82690000ull; y += 4) { PPCFunc*& slot = PPC_LOOKUP_FUNC(gBase, (uint32_t)y); if (!slot) slot = g3_bad_call; }
    guest_commit(kWinLo, 0x10000);   // Xenos register page
    fprintf(stderr, "[guest] base=%p image=0x%llX functions=%zu\n", (void*)gBase, (unsigned long long)PPC_IMAGE_SIZE, count);
    return true;
}

// Thunks live at 0x825E4000+4n (just past the code); their table slots (8 bytes each) follow the real table.
static uint32_t gThunkNext = 0x825E4000;
uint32_t guest_register_thunk(PPCFunc* fn) {
    std::lock_guard<std::mutex> g(gAllocMutex);
    const uint32_t addr = gThunkNext;
    PPCFunc** slot = &PPC_LOOKUP_FUNC(gBase, addr);
    const uint32_t slotAddr = (uint32_t)((uint8_t*)slot - gBase);
    if (!guest_commit(slotAddr, 8)) return 0;
    *slot = fn;
    gThunkNext += 4;
    return addr;
}
