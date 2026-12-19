#include "guest.h"
#ifdef __SWITCH__
#include <switch.h>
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
static std::mutex gAllocMutex;
static uint32_t gHeapNext = 0x10000000;
static uint32_t gPhysNext = 0xA0000000;
static constexpr uint32_t kPage = 0x1000;

static uint32_t align_up(uint32_t v, uint32_t a) { return (v + a - 1) & ~(a - 1); }

#ifdef __SWITCH__
// Switch: the 4 GB guest window is only address space; pages are mapped on demand with svcMapPhysicalMemory (zeroed, counted against the
// application's memory budget). A bitmap tracks mapped 4 KB pages.
static std::vector<uint64_t> gPageBits(((1ull << 32) / kPage + 63) / 64);
static uint64_t gMappedPages = 0;
static std::mutex gMapMutex;
uint64_t guest_mapped_bytes() { return gMappedPages * kPage; }
bool guest_commit(uint32_t addr, uint32_t size) {
    if (!size) size = 1;
    const uint64_t first = addr / kPage, last = ((uint64_t)addr + size - 1) / kPage;
    std::lock_guard<std::mutex> g(gMapMutex);
    uint64_t p = first;
    while (p <= last) {
        if (gPageBits[p / 64] >> (p % 64) & 1) { ++p; continue; }
        uint64_t q = p;
        while (q <= last && !(gPageBits[q / 64] >> (q % 64) & 1)) ++q;   // [p, q) unmapped
        const Result rc = svcMapPhysicalMemory(gBase + p * kPage, (q - p) * kPage);
        if (R_FAILED(rc)) { fprintf(stderr, "[guest] svcMapPhysicalMemory(guest %08llX, %llu KB) failed: 0x%X (mapped so far %llu MB)\n", (unsigned long long)(p * kPage), (unsigned long long)((q - p) * kPage / 1024), rc, (unsigned long long)(gMappedPages * kPage >> 20)); return false; }
        for (uint64_t k = p; k < q; ++k) gPageBits[k / 64] |= 1ull << (k % 64);
        gMappedPages += q - p; p = q;
    }
    return true;
}
#else
uint64_t guest_mapped_bytes() { return 0; }
bool guest_commit(uint32_t addr, uint32_t size) {
    const uint64_t start = addr & ~(uint64_t)(kPage - 1);
    const uint64_t len = (((uint64_t)addr + size + kPage - 1) & ~(uint64_t)(kPage - 1)) - start;
    return mprotect(gBase + start, len, PROT_READ | PROT_WRITE) == 0;
}
#endif

uint32_t guest_alloc(uint32_t size, uint32_t align) {
    std::lock_guard<std::mutex> g(gAllocMutex);
    const uint32_t addr = align_up(gHeapNext, align < 16 ? 16 : align);
    if (addr + (uint64_t)size >= 0x80000000ull) return 0;
    if (!guest_commit(addr, size ? size : 1)) return 0;
    gHeapNext = align_up(addr + size, 16);
    return addr;
}

uint32_t guest_alloc_physical(uint32_t size, uint32_t align) {
    std::lock_guard<std::mutex> g(gAllocMutex);
    const uint32_t addr = align_up(gPhysNext, align < kPage ? kPage : align);
    if (addr + (uint64_t)size >= 0xC0000000ull) return 0;
    if (!guest_commit(addr, size ? size : 1)) return 0;
    gPhysNext = align_up(addr + size, kPage);
    return addr;
}

bool guest_init(const char* imagePath) {
    const size_t total = 0x100000000ull + 0x10000;
#ifdef __SWITCH__
    {
        u64 info = 0;
        svcGetInfo(&info, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0); const u64 totalMem = info;
        svcGetInfo(&info, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
        fprintf(stderr, "[guest] app memory: total %llu MB, used %llu MB\n", (unsigned long long)(totalMem >> 20), (unsigned long long)(info >> 20));
        u64 aliasBase = 0, aliasSize = 0;
        svcGetInfo(&aliasBase, InfoType_AliasRegionAddress, CUR_PROCESS_HANDLE, 0);
        svcGetInfo(&aliasSize, InfoType_AliasRegionSize, CUR_PROCESS_HANDLE, 0);
        fprintf(stderr, "[guest] alias region %llX size %llu MB\n", (unsigned long long)aliasBase, (unsigned long long)(aliasSize >> 20));
        void* p = nullptr;
        // strategy 1: a free 4 GB window inside the alias region (svcMapPhysicalMemory requires the alias region on many firmware versions)
        for (u64 cand = (aliasBase + 0xFFFFull) & ~0xFFFFull; aliasSize && cand + total <= aliasBase + aliasSize; ) {
            MemoryInfo mi; u32 pi; svcQueryMemory(&mi, &pi, cand);
            if (mi.type == MemType_Unmapped && cand + total <= mi.addr + mi.size) { p = (void*)cand; break; }
            cand = mi.addr + mi.size;
        }
        if (p) fprintf(stderr, "[guest] using alias-region window at %p\n", p);
        else {   // strategy 2: libnx ASLR search
            virtmemLock(); p = virtmemFindAslr(total, 0x10000); if (p) virtmemAddReservation(p, total); virtmemUnlock();
            fprintf(stderr, "[guest] alias window not found; ASLR window %p\n", p);
        }
        if (!p) { fprintf(stderr, "[guest] no 4 GB address window\n"); return false; }
        gBase = (uint8_t*)(((uintptr_t)p + 0xFFFF) & ~(uintptr_t)0xFFFF);
        // probe: map and unmap one page so a failure is reported with its result code before anything else depends on it
        Result rc = svcMapPhysicalMemory(gBase + 0x82000000ull, 0x1000);
        fprintf(stderr, "[guest] probe svcMapPhysicalMemory -> 0x%X (module %u, desc %u)\n", rc, R_MODULE(rc), R_DESCRIPTION(rc));
        if (R_FAILED(rc)) return false;
        svcUnmapPhysicalMemory(gBase + 0x82000000ull, 0x1000);
    }
#else
    void* p = mmap(nullptr, total, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED) { perror("mmap guest space"); return false; }
    gBase = (uint8_t*)(((uintptr_t)p + 0xFFFF) & ~(uintptr_t)0xFFFF);
#endif

    // image (decrypted by tools/xex_dump) + function table that follows it
    const uint32_t tableSize = (uint32_t)(PPC_CODE_SIZE * 2);
    if (!guest_commit((uint32_t)PPC_IMAGE_BASE, (uint32_t)PPC_IMAGE_SIZE + tableSize)) { perror("commit image"); return false; }
    FILE* f = fopen(imagePath, "rb");
    if (!f) { perror(imagePath); return false; }
    const size_t n = fread(gBase + PPC_IMAGE_BASE, 1, (size_t)PPC_IMAGE_SIZE, f);
    fclose(f);
    if (n != PPC_IMAGE_SIZE) { fprintf(stderr, "image is %zu bytes, expected %llu\n", n, (unsigned long long)PPC_IMAGE_SIZE); return false; }

    size_t count = 0;
    for (PPCFuncMapping* m = PPCFuncMappings; m->guest; ++m, ++count)
        PPC_LOOKUP_FUNC(gBase, m->guest) = m->host;
    fprintf(stderr, "[guest] base=%p image=0x%llX functions=%zu\n", (void*)gBase, (unsigned long long)PPC_IMAGE_SIZE, count);
    return true;
}

// Thunks live at 0x90000000+4*n; their lookup-table slots (base + IMAGE_BASE + IMAGE_SIZE + (addr-CODE_BASE)*2) sit
// inside the 4 GB reservation, below the physical window.
static uint32_t gThunkNext = 0x90000000;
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
