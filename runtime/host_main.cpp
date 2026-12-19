// Host (x86-64 Linux) boot test: load the decrypted image, call the entry point, report the first problem.
#include "guest.h"
#include "platform.h"
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>

int g3_boot(const char* imagePath);
extern "C" void g3_trace_target();
extern "C" void dump_func_trace() __attribute__((weak));
void dump_recent_imports();

void g3_on_terminate() {            // XamLoaderTerminateTitle
    fprintf(stderr, "[boot] XamLoaderTerminateTitle called\n");
    if (dump_func_trace) dump_func_trace();
    fflush(stderr); _exit(0);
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
    struct sigaction sa = {}; sa.sa_sigaction = on_segv; sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, nullptr); sigaction(SIGBUS, &sa, nullptr); sigaction(SIGILL, &sa, nullptr);
    if (const char* t = getenv("G3_TRACE_TID")) { if (atoi(t) == 1) g3_trace_target(); }
    if (const char* d = getenv("G3_DUMP_AFTER")) {
        static int secs; secs = atoi(d);
        g3_spawn([](void*) -> void* { sleep(secs); fprintf(stderr, "[dump] after %d s\n", secs); if (dump_func_trace) dump_func_trace(); _exit(3); return nullptr; }, nullptr, 1u << 20);
    }
    return g3_boot(image);
}
