// Platform-independent boot: bring up the guest address space and run the title's entry point. Also the import log / trace helpers.
#include "guest.h"
#include "platform.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <set>
#include <string>
#include <atomic>

extern void init_import_variables();

bool gTrace = false;
static std::mutex gLogMutex;
static std::deque<std::string> gRecent;
static std::set<std::string> gSeen;

void import_trace(const char* name, PPCContext& ctx) {
    (void)ctx;
    std::lock_guard<std::mutex> g(gLogMutex);
    if (gTrace) fprintf(stderr, "[import] %s r3=%08X r4=%08X\n", name, ctx.r3.u32, ctx.r4.u32);
    gRecent.push_back(name); if (gRecent.size() > 24) gRecent.pop_front();
}
void import_unimplemented(const char* name, PPCContext& ctx) {
    std::lock_guard<std::mutex> g(gLogMutex);
    if (gSeen.insert(name).second)
        fprintf(stderr, "[UNIMPLEMENTED] %s (r3=%08X r4=%08X r5=%08X) -> returning 0\n", name, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32);
    gRecent.push_back(std::string(name) + " (unimpl)"); if (gRecent.size() > 24) gRecent.pop_front();
    ctx.r3.u64 = 0;
}
void dump_recent_imports() {
    fprintf(stderr, "[recent imports, oldest first]\n");
    for (auto& s : gRecent) fprintf(stderr, "  %s\n", s.c_str());
}


int g3_boot(const char* imagePath) {
    g3_set_thread_name("boot");
    gTrace = getenv("GUNDAM3_TRACE") != nullptr;
    if (!guest_init(imagePath)) return 1;
    init_import_variables();
    PPCContext ctx = {};
    init_thread_ctx(ctx, 0x100000);
    fprintf(stderr, "[boot] entry 0x82419308 sp=%08X\n", (uint32_t)ctx.r1.u64);
    { uint8_t* base = gBase; PPC_CALL_INDIRECT_FUNC(0x82419308); }
    fprintf(stderr, "[boot] entry returned r3=%08X\n", ctx.r3.u32);
    dump_recent_imports();
    return 0;
}

// Debug build only (generated header patched to call this): order in which the main thread first enters each guest function.
#include <atomic>
extern "C" void dump_func_trace();
static const char* gSeenTab[1 << 16]; static const char* gOrder[30000]; static unsigned gOrderN = 0;
static thread_local bool tIsMain = false;
extern "C" void g3_trace_target() { tIsMain = true; }
extern "C" void g3_trace_enter(const char* n) {
    if (!tIsMain) return;
    unsigned h = (unsigned)(((uintptr_t)n >> 3) * 2654435761u) & 0xFFFF;
    while (gSeenTab[h]) { if (gSeenTab[h] == n) return; h = (h + 1) & 0xFFFF; }
    gSeenTab[h] = n; if (gOrderN < 30000) gOrder[gOrderN++] = n;
}
extern "C" void dump_func_trace() {
    fprintf(stderr, "[trace] main thread: %u distinct guest functions entered; all first-entries:\n", gOrderN);
    for (unsigned i = 0; i < gOrderN; ++i) fprintf(stderr, "  %s\n", gOrder[i] + 7);
}
