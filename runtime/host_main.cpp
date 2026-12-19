// Host (x86-64 Linux) boot test: load the decrypted image, call the entry point, report the first problem.
#include "guest.h"
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <thread>
#include <mutex>
#include <set>
#include <string>
#include <ucontext.h>
#include <unistd.h>

extern void init_import_variables();
extern "C" void g3_trace_target();
extern "C" void dump_func_trace() __attribute__((weak));
static bool gTrace = false;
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

static void on_segv(int sig, siginfo_t* si, void*) {
    uintptr_t a = (uintptr_t)si->si_addr, b = (uintptr_t)gBase;
    if (a >= b && a < b + 0x100000000ull) fprintf(stderr, "\n[FAULT] signal %d, guest address 0x%08X\n", sig, (uint32_t)(a - b));
    else fprintf(stderr, "\n[FAULT] signal %d, host address %p\n", sig, si->si_addr);
    dump_recent_imports();
    _exit(2);
}

int main(int argc, char** argv) {
    const char* image = argc > 1 ? argv[1] : "image.bin";
    gTrace = getenv("GUNDAM3_TRACE") != nullptr;
    if (!guest_init(image)) return 1;
    if (const char* t = getenv("G3_TRACE_TID")) { if (atoi(t) == 1) g3_trace_target(); }
    struct sigaction sa = {}; sa.sa_sigaction = on_segv; sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, nullptr); sigaction(SIGBUS, &sa, nullptr); sigaction(SIGILL, &sa, nullptr);
    init_import_variables();
    if (const char* d = getenv("G3_DUMP_AFTER")) { const int secs = atoi(d); std::thread([secs] { sleep(secs); fprintf(stderr, "[dump] after %d s\n", secs); dump_func_trace(); _exit(3); }).detach(); }

    PPCContext ctx = {};
    init_thread_ctx(ctx, 0x100000);
    if (const char* t = getenv("GUNDAM3_RUN_SECONDS")) { extern void gpu_dump_opcodes(); const int secs = atoi(t); static int s2; s2 = secs; }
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
