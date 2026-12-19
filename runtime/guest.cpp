#include "guest.h"
#include <sys/mman.h>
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

bool guest_commit(uint32_t addr, uint32_t size) {
    const uint64_t start = addr & ~(uint64_t)(kPage - 1);
    const uint64_t end = align_up((uint32_t)((uint64_t)addr + size - 1), kPage) + (uint64_t)kPage * 0 ;
    const uint64_t len = (((uint64_t)addr + size + kPage - 1) & ~(uint64_t)(kPage - 1)) - start;
    (void)end;
    return mprotect(gBase + start, len, PROT_READ | PROT_WRITE) == 0;
}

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
    void* p = mmap(nullptr, total, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED) { perror("mmap guest space"); return false; }
    gBase = (uint8_t*)(((uintptr_t)p + 0xFFFF) & ~(uintptr_t)0xFFFF);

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
