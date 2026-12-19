// Host (x86-64 Linux) boot test: load the decrypted image, call the entry point, report the first problem.
#include "guest.h"
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <set>
#include <string>
#include <ucontext.h>
#include <unistd.h>

extern void init_import_variables();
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
    struct sigaction sa = {}; sa.sa_sigaction = on_segv; sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, nullptr); sigaction(SIGBUS, &sa, nullptr); sigaction(SIGILL, &sa, nullptr);
    init_import_variables();

    const uint32_t stackSize = 0x100000, stack = guest_alloc(stackSize, 0x1000);
    const uint32_t tls = guest_alloc(0x4000, 0x1000), pcr = guest_alloc(0x1000, 0x1000);
    PPCContext ctx = {};
    ctx.r1.u64 = stack + stackSize - 0x100;
    ctx.r13.u64 = pcr;
    wr32(pcr + 0x70, tls);
    const uint32_t kthread = guest_alloc(0x400, 16);   // fake KTHREAD: r13+0x100 -> thread, thread+0x14C = thread id
    wr32(pcr + 0x100, kthread);
    wr32(kthread + 0x14C, 1);
    fprintf(stderr, "[boot] entry 0x82419308 sp=%08X\n", (uint32_t)ctx.r1.u64);
    { uint8_t* base = gBase; PPC_CALL_INDIRECT_FUNC(0x82419308); }
    fprintf(stderr, "[boot] entry returned r3=%08X\n", ctx.r3.u32);
    dump_recent_imports();
    return 0;
}
