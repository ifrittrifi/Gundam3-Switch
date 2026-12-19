// Xenos GPU front end (HLE): Vd* kernel imports + PM4 command processor on a host thread.
// For now it parses the ring buffer, honours the synchronisation packets (fences, waits, interrupts) so the game keeps running,
// records register writes and counts draws / swaps. Rendering (shader translation -> Vulkan) is not implemented yet.
#include <new>
#include "guest.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include "platform.h"

#define R3 ctx.r3.u32
#define R4 ctx.r4.u32
#define R5 ctx.r5.u32
#define R6 ctx.r6.u32
#define R7 ctx.r7.u32
#define R8 ctx.r8.u32
#define R9 ctx.r9.u32
#define RET(v) do { ctx.r3.u64 = (uint32_t)(v); } while (0)

static constexpr uint32_t kMmio = 0x7FC80000, kWptrReg = 0x7FC80714;
static uint32_t gRingBase = 0, gRingSize = 0, gRptrWriteback = 0, gCbFn = 0, gCbCtx = 0;
static std::atomic<bool> gCpRunning{false};
static std::atomic<uint64_t> gDraws{0}, gSwaps{0}, gPackets{0}, gWaitTimeouts{0};
static uint32_t gRegs[0x6000];
static std::map<uint32_t, uint64_t> gOpHist;
static std::atomic<uint32_t> gVsyncCount{0};

static uint32_t phys(uint32_t a) { return 0x80000000u | (a & 0x1FFFFFFFu); }   // physical -> guest view (pool lives at 0x80000000 + P)

static void fire_interrupt(uint32_t source);
static void cp_thread();
static void vsync_thread();
void gpu_stats(uint64_t* draws, uint64_t* swaps, uint64_t* packets) { *draws = gDraws; *swaps = gSwaps; *packets = gPackets; }

static void start_cp() {
    if (gCpRunning.exchange(true)) return;
    g3_spawn([](void*) -> void* { g3_set_thread_name("gpu-cp"); cp_thread(); return nullptr; }, nullptr, 2u << 20);
    g3_spawn([](void*) -> void* { vsync_thread(); return nullptr; }, nullptr, 2u << 20);
}

// ---- Vd* imports ----
PPC_FUNC(__imp__VdInitializeEngines) { RET(1); }
PPC_FUNC(__imp__VdShutdownEngines) {}
PPC_FUNC(__imp__VdEnableDisableClockGating) {}
PPC_FUNC(__imp__VdRetrainEDRAM) { RET(0); }
PPC_FUNC(__imp__VdRetrainEDRAMWorker) { RET(0); }
PPC_FUNC(__imp__VdIsHSIOTrainingSucceeded) { RET(1); }
PPC_FUNC(__imp__VdPersistDisplay) { RET(1); }
PPC_FUNC(__imp__VdSetDisplayMode) { RET(0); }
PPC_FUNC(__imp__VdInitializeScalerCommandBuffer) { RET(0); }
PPC_FUNC(__imp__VdSetSystemCommandBufferGpuIdentifierAddress) { RET(0); }
PPC_FUNC(__imp__VdQueryVideoFlags) { RET(0x7); }
PPC_FUNC(__imp__VdGetCurrentDisplayGamma) { wr32(R3, 2); wr32(R4, 0x3F800000); RET(0); }
PPC_FUNC(__imp__VdCallGraphicsNotificationRoutines) {}
PPC_FUNC(__imp__VdQueryVideoMode) {   // VIDEO_MODE: width, height, interlaced, widescreen, hidef, refresh(float), standard, ...
    memset(gBase + R3, 0, 0x30);
    wr32(R3, 1280); wr32(R3 + 4, 720); wr32(R3 + 8, 0); wr32(R3 + 12, 1); wr32(R3 + 16, 1);
    wr32(R3 + 20, 0x42700000 /* 60.0f */); wr32(R3 + 24, 1); RET(0);
}
PPC_FUNC(__imp__VdGetCurrentDisplayInformation) {   // approximate: front buffer size / refresh
    memset(gBase + R3, 0, 0x58); wr32(R3 + 0x10, 1280); wr32(R3 + 0x14, 720); wr32(R3 + 0x28, 60); RET(0);
}
PPC_FUNC(__imp__VdGetSystemCommandBuffer) { static uint32_t cb = 0; if (!cb) cb = guest_alloc_physical(0x10000, 0x1000); wr32(R3, cb); wr32(R4, 0xBEEF0001); RET(0); }
PPC_FUNC(__imp__VdSetGraphicsInterruptCallback) { IMPORT_ENTER(VdSetGraphicsInterruptCallback); gCbFn = R3; gCbCtx = R4; fprintf(stderr, "[gpu] interrupt callback %08X ctx %08X\n", gCbFn, gCbCtx); start_cp(); }
PPC_FUNC(__imp__VdInitializeRingBuffer) {
    IMPORT_ENTER(VdInitializeRingBuffer);
    gRingBase = phys(R3); gRingSize = 1u << (R4 + 3);
    fprintf(stderr, "[gpu] ring buffer base=%08X size=%u bytes\n", gRingBase, gRingSize);
}
PPC_FUNC(__imp__VdEnableRingBufferRPtrWriteBack) { gRptrWriteback = phys(R3); fprintf(stderr, "[gpu] rptr writeback at %08X\n", gRptrWriteback); }
// VdSwap(buffer_ptr, fetch_ptr, write_ptr, unk, frontbuffer_ptr, ...): appends an XE_SWAP packet (64 dwords) at buffer_ptr
PPC_FUNC(__imp__VdSwap) {
    IMPORT_ENTER(VdSwap);
    uint32_t p = R3;
    wr32(p, (3u << 30) | (62u << 16) | (0x64u << 8));   // type3 XE_SWAP, 63 dwords
    wr32(p + 4, 0x50415753);                            // 'SWAP'
    wr32(p + 8, R7);                                    // front buffer
    wr32(p + 12, 1280); wr32(p + 16, 720);
    for (int i = 5; i < 64; ++i) wr32(p + i * 4, 0);
    RET(0);
}

// ---- interrupt delivery: guest callback(source, context) on its own guest thread context ----
static std::mutex gIntM;
static void fire_interrupt(uint32_t source) {
    if (!gCbFn || !getenv("GUNDAM3_VSYNC")) return;   // guest interrupt callback is opt-in (GUNDAM3_VSYNC=1): it crashed on the Switch
    { static int shown = 0; if (shown < 3) { ++shown; fprintf(stderr, "[gpu] firing interrupt %d: cb %08X ctx %08X\n", shown, gCbFn, gCbCtx); } }
    std::lock_guard<std::mutex> g(gIntM);
    // The context is heap-allocated: a 64-byte-aligned thread_local object overran the TLS block on the Switch (data abort at the end of the region).
    static thread_local PPCContext* pctx = nullptr;
    if (!pctx) { void* m = aligned_alloc(64, (sizeof(PPCContext) + 63) & ~size_t(63)); pctx = new (m) PPCContext{}; init_thread_ctx(*pctx, 0x40000); }
    PPCContext& ctx = *pctx;
    uint8_t* base = gBase;
    ctx.r3.u64 = source; ctx.r4.u64 = gCbCtx;
    PPC_CALL_INDIRECT_FUNC(gCbFn);
}
static void vsync_thread() {
    g3_set_thread_name("vsync");
    for (;;) {
        g3_sleep_us(16667);
        ++gVsyncCount; fire_interrupt(0);
    }
}

// ---- PM4 ----
static bool wait_cmp(uint32_t func, uint32_t v, uint32_t ref) {
    switch (func & 7) { case 0: return false; case 1: return v < ref; case 2: return v <= ref; case 3: return v == ref;
        case 4: return v != ref; case 5: return v >= ref; case 6: return v > ref; default: return true; }
}
static void exec_ib(uint32_t addr, uint32_t dwords, int depth);
static void exec_packet(const uint32_t* d, uint32_t op, uint32_t n, int depth) {
    switch (op) {
    case 0x3C: {   // WAIT_REG_MEM
        uint32_t info = d[0], func = info & 7, memSpace = (info >> 4) & 1, addr = d[1], ref = d[2], mask = d[3];
        auto t0 = std::chrono::steady_clock::now();
        for (;;) {
            uint32_t v = memSpace ? rd32(phys(addr & ~3u)) : gRegs[addr & 0x5FFF];
            if (wait_cmp(func, v & mask, ref)) break;
            if (std::chrono::steady_clock::now() - t0 > std::chrono::seconds(2)) { if (++gWaitTimeouts <= 5) fprintf(stderr, "[gpu] WAIT_REG_MEM timeout addr=%08X ref=%08X mask=%08X func=%u\n", addr, ref, mask, func); break; }
            g3_yield();
        }
        break; }
    case 0x3D: if (n >= 2) wr32(phys(d[0] & ~3u), d[1]); break;                    // MEM_WRITE
    case 0x58: {   // EVENT_WRITE_SHD: fence / timestamp write
        uint32_t addr = phys(d[1] & ~3u), sel = (d[0] >> 29) & 3;
        if (sel == 1) wr32(addr, d[2]); else if (sel == 2) wr64(addr, d[2]); else wr32(addr, (uint32_t)gVsyncCount);
        break; }
    case 0x5A: case 0x46: break;                                                    // EVENT_WRITE(_EXT): ignored
    case 0x54: fire_interrupt(1); break;                                           // INTERRUPT (CPU)
    case 0x45: if (n >= 6) { /* COND_WRITE */ uint32_t info = d[0], func = info & 7; bool mem = (info >> 4) & 1;
        uint32_t v = mem ? rd32(phys(d[1] & ~3u)) : gRegs[d[1] & 0x5FFF];
        if (wait_cmp(func, v & d[3], d[2])) { if ((info >> 8) & 1) wr32(phys(d[4] & ~3u), d[5]); else gRegs[d[4] & 0x5FFF] = d[5]; } } break;
    case 0x21: if (n >= 3) { uint32_t r = d[0] & 0x1FFF; gRegs[r] = (gRegs[r] & d[1]) | d[2]; } break;   // REG_RMW (approx.)
    case 0x3F: case 0x37: if (n >= 2 && depth < 4) exec_ib(phys(d[0]), d[1] & 0xFFFFF, depth + 1); break;   // INDIRECT_BUFFER
    case 0x22: case 0x36: ++gDraws; break;                                          // DRAW_INDX(_2)
    case 0x64: ++gSwaps; if (gSwaps <= 3 || gSwaps % 600 == 0) fprintf(stderr, "[gpu] swap #%llu front=%08X\n", (unsigned long long)gSwaps.load(), d[1]); break;   // XE_SWAP
    case 0x2D: case 0x55: if (n >= 1) { uint32_t type = (d[0] >> 16) & 0xFF, off = d[0] & 0x7FF; (void)type; for (uint32_t i = 1; i < n; ++i) gRegs[(0x4000 + off + i - 1) & 0x5FFF] = d[i]; } break;  // SET_CONSTANT (approx.)
    default: break;
    }
}
static void run_stream(const uint32_t* (*get)(uint32_t), uint32_t) {}
static void exec_ib(uint32_t addr, uint32_t dwords, int depth) {
    uint32_t i = 0;
    while (i < dwords) {
        uint32_t h = rd32(addr + i * 4); ++i;
        uint32_t type = h >> 30;
        if (type == 3) {
            uint32_t n = ((h >> 16) & 0x3FFF) + 1, op = (h >> 8) & 0x7F; uint32_t buf[0x4001];
            for (uint32_t k = 0; k < n && k < 0x4000; ++k) buf[k] = rd32(addr + (i + k) * 4);
            ++gPackets; gOpHist[op]++; exec_packet(buf, op, n, depth); i += n;
        } else if (type == 0) {
            uint32_t n = ((h >> 16) & 0x3FFF) + 1, reg = h & 0x7FFF; bool one = (h >> 15) & 1;
            for (uint32_t k = 0; k < n; ++k) { uint32_t v = rd32(addr + (i + k) * 4); gRegs[(one ? reg : reg + k) & 0x5FFF] = v; }
            i += n; ++gPackets;
        } else if (type == 1) i += 2; /* type 1 */
    }
}
static void cp_thread() {
    uint32_t rptr = 0;
    uint64_t lastReport = 0;
    for (;;) {
        if (!gRingBase) { g3_sleep_us(1000); continue; }
        const uint32_t sizeDw = gRingSize / 4, wptr = rd32(kWptrReg) & (sizeDw - 1);
        if (rptr == wptr) { g3_sleep_us(200); continue; }
        while (rptr != wptr) {
            uint32_t h = rd32(gRingBase + rptr * 4);
            uint32_t type = h >> 30, n = 1, op = 0; uint32_t buf[0x4001];
            auto at = [&](uint32_t k) { return rd32(gRingBase + (((rptr + 1 + k) & (sizeDw - 1)) * 4)); };
            if (type == 3) {
                n = ((h >> 16) & 0x3FFF) + 1; op = (h >> 8) & 0x7F;
                for (uint32_t k = 0; k < n && k < 0x4000; ++k) buf[k] = at(k);
                ++gPackets; gOpHist[op]++; exec_packet(buf, op, n, 0);
            } else if (type == 0) {
                n = ((h >> 16) & 0x3FFF) + 1; uint32_t reg = h & 0x7FFF; bool one = (h >> 15) & 1;
                for (uint32_t k = 0; k < n; ++k) gRegs[(one ? reg : reg + k) & 0x5FFF] = at(k);
                ++gPackets;
            } else if (type == 1) n = 2;
            rptr = (rptr + 1 + n) & (sizeDw - 1);
            if (gRptrWriteback) wr32(gRptrWriteback, rptr);
        }
        if (gPackets - lastReport > 50000) { lastReport = gPackets; fprintf(stderr, "[gpu] packets=%llu draws=%llu swaps=%llu\n", (unsigned long long)gPackets.load(), (unsigned long long)gDraws.load(), (unsigned long long)gSwaps.load()); }
    }
}
void gpu_dump_opcodes() { for (auto& kv : gOpHist) fprintf(stderr, "  op 0x%02X: %llu\n", kv.first, (unsigned long long)kv.second); }
