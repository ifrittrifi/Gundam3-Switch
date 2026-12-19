// Gundam3-Switch: Vulkan harness (MesaBO2 static NVK) + the recompiled-game runtime (experimental, never run on hardware yet).
// The Vulkan loop only clears the screen; the guest (Xbox 360 game) runs in its own thread and reports to the log.
// Needs sdmc:/switch/Gundam3-Switch/game/image.bin (decrypted image made on a PC with tools/xex_dump) and the game's Data folder next to it.
// Exit with the + button. Game files go in sdmc:/switch/Gundam3-Switch/game, shaders in .../shaders. Folder: sdmc:/switch/Gundam3-Switch  Log: sdmc:/switch/Gundam3-Switch/Gundam3-Switch.log
#include <switch.h>
#include <sys/stat.h>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <mesabo2/mesabo2.h>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <pthread.h>
#include "guest.h"
#include "platform.h"

int g3_boot(const char* imagePath);
void gpu_stats(uint64_t* draws, uint64_t* swaps, uint64_t* packets);
uint64_t guest_mapped_bytes();
static std::atomic<int> gGuestState{0};   // 0 not started, 1 running, 2 boot returned, 3 title terminated, 4 init failed
void g3_on_terminate() { fprintf(stderr, "[boot] XamLoaderTerminateTitle called\n"); gGuestState = 3; }

static const char* kDir = "sdmc:/switch/Gundam3-Switch";
static const char* kLogPath = "sdmc:/switch/Gundam3-Switch/Gundam3-Switch.log";
// Game files (default.xex, Data/, ...) live in the "game" folder next to the NRO.
static const char* kGameDir = "sdmc:/switch/Gundam3-Switch/game";
// Shaders live in the "shaders" folder next to the NRO.
static const char* kShaderDir = "sdmc:/switch/Gundam3-Switch/shaders";
// The Vulkan pipeline cache (driver-compiled shader code, created at run time) is kept in the shaders folder.
static const char* kCachePath = "sdmc:/switch/Gundam3-Switch/shaders/pipeline.cache";
static FILE* gLog = nullptr;

// Crash handler: libnx calls this on a data abort etc.; it writes what faulted to the log (guest address if inside the guest window).
int main();
extern "C" void __libnx_exception_handler(ThreadExceptionDump* ex) {
    // One crash at a time (several threads can fault together): serialise, and print each crash as one block.
    static std::atomic_flag busy = ATOMIC_FLAG_INIT;
    while (busy.test_and_set(std::memory_order_acquire)) svcSleepThread(1000000);
    const uint64_t far = ex->far.x, base = (uint64_t)&main;
    char b[1536]; int n = 0;
    n += snprintf(b + n, sizeof b - n, "\n[CRASH] name=%s guest-tid=%u thread=%p error_desc=%u pc=%llX far=%llX", g3_thread_name(), g3_current_guest_tid(), (void*)threadGetSelf(), ex->error_desc, (unsigned long long)ex->pc.x, (unsigned long long)far);
    if (gBase && far >= (uint64_t)gBase && far < (uint64_t)gBase + 0x100000000ull) n += snprintf(b + n, sizeof b - n, " (guest address %08X)", (uint32_t)(far - (uint64_t)gBase));
    n += snprintf(b + n, sizeof b - n, "\n  main=%llX  pc=main%+lld  lr=main%+lld  sp=%llX  fp=%llX\n  frames (offset from main):", (unsigned long long)base, (long long)(ex->pc.x - base), (long long)(ex->lr.x - base), (unsigned long long)ex->sp.x, (unsigned long long)ex->fp.x);
    uint64_t fp = ex->fp.x;
    for (int d = 0; d < 14 && fp && !(fp & 7); d++) {
        MemoryInfo mi; u32 pi; if (R_FAILED(svcQueryMemory(&mi, &pi, fp)) || !(mi.perm & 1)) break;
        const uint64_t* fr = (const uint64_t*)fp;
        n += snprintf(b + n, sizeof b - n, " %+lld", (long long)(fr[1] - base));
        if (fr[0] <= fp) break; fp = fr[0];
    }
    n += snprintf(b + n, sizeof b - n, "\n  x0=%llX x1=%llX x2=%llX x3=%llX x19=%llX x20=%llX\n", (unsigned long long)ex->cpu_gprs[0].x, (unsigned long long)ex->cpu_gprs[1].x, (unsigned long long)ex->cpu_gprs[2].x, (unsigned long long)ex->cpu_gprs[3].x, (unsigned long long)ex->cpu_gprs[19].x, (unsigned long long)ex->cpu_gprs[20].x);
    fputs(b, stderr);
    g3_ring_dump();
    dump_recent_imports();
    fflush(stderr);
    busy.clear(std::memory_order_release);
}

static void* guest_thread(void*) {
    gGuestState = 1;
    const int rc = g3_boot("sdmc:/switch/Gundam3-Switch/game/image.bin");
    fprintf(stderr, "[guest] g3_boot returned %d\n", rc);
    if (gGuestState == 1) gGuestState = rc ? 4 : 2;
    return nullptr;
}

// debug.txt next to the NRO: KEY=VALUE lines become environment variables (GUNDAM3_TRACE=1, GUNDAM3_TRACE_IO=1, ...).
static void load_debug_settings() {
    FILE* f = fopen("sdmc:/switch/Gundam3-Switch/debug.txt", "r");
    if (!f) { fprintf(stderr, "[debug.txt] not found (sdmc:/switch/Gundam3-Switch/debug.txt)\n"); return; }
    char line[256];
    while (fgets(line, sizeof line, f)) {
        char* eq = strchr(line, '='); if (!eq) continue;
        *eq = 0; char* v = eq + 1; v[strcspn(v, "\r\n")] = 0;
        setenv(line, v, 1); fprintf(stderr, "[debug.txt] %s=%s\n", line, v);
    }
    fclose(f);
}

static bool exists(const char* path) {
    struct stat st;
    return stat(path, &st) == 0;
}

static void logf(const char* fmt, ...) {
    if (!gLog) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(gLog, fmt, ap);
    va_end(ap);
    fputc('\n', gLog);
    fflush(gLog);  // flush every line so a crash still leaves the last message
}

int main() {
    mkdir("sdmc:/switch", 0777);
    mkdir(kDir, 0777);
    gLog = freopen(kLogPath, "w", stderr);   // runtime messages (fprintf(stderr, ...)) and logf() share one log file
    setvbuf(stderr, nullptr, _IONBF, 0);
    logf("Gundam3-Switch 0.2 (harness + experimental runtime)");
    setenv("GUNDAM3_GAME_DIR", kGameDir, 1);
    setenv("GUNDAM3_SAVE_DIR", "sdmc:/switch/Gundam3-Switch/save", 1);
    load_debug_settings();
    logf("  image.bin:   %s", exists("sdmc:/switch/Gundam3-Switch/game/image.bin") ? "found" : "NOT found");
    mkdir(kGameDir, 0777);
    logf("game folder %s: %s", kGameDir, exists(kGameDir) ? "present" : "missing");
    logf("  default.xex: %s", exists("sdmc:/switch/Gundam3-Switch/game/default.xex") ? "found" : "NOT found");
    logf("  Data/:       %s", exists("sdmc:/switch/Gundam3-Switch/game/Data") ? "found" : "NOT found");
    mkdir(kShaderDir, 0777);
    logf("shaders folder %s: %s", kShaderDir, exists(kShaderDir) ? "present" : "missing");

    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);

    mesabo2_prepare();
    mesabo2_guard_init(kDir);

    MesaBo2Config cfg{};
    cfg.app_name = "Gundam3 Switch";
    cfg.vsync = 1;
    cfg.fps_counter = 1;
    MesaBo2Context ctx{};
    const int rc = mesabo2_init(&cfg, &ctx);
    if (rc != 0) {
        logf("mesabo2_init failed at step %d", rc);
        return 1;
    }
    logf("GPU: %s, %ux%u, %u images", ctx.gpu_name, ctx.extent.width, ctx.extent.height, ctx.image_count);

    VkPipelineCache cache = mesabo2_pipeline_cache_load(&ctx, kCachePath);

    if (exists("sdmc:/switch/Gundam3-Switch/game/image.bin")) {
        pthread_t th; pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 16u << 20);
        if (pthread_create(&th, &at, guest_thread, nullptr) == 0) { pthread_detach(th); logf("guest thread started"); }
        else logf("could not start the guest thread");
    } else logf("guest not started: game/image.bin missing");

    float t = 0.f;
    unsigned frames = 0;
    while (appletMainLoop()) {
        padUpdate(&pad);
        if (padGetButtonsDown(&pad) & HidNpadButton_Plus) break;

        MesaBo2Frame f;
        const int r = mesabo2_begin_frame(&ctx, &f);
        if (r < 0) { logf("begin_frame error %d", r); break; }
        if (r > 0) continue;  // swapchain recreated, skip this frame

        t += 0.016f;
        mesabo2_clear(&ctx, &f, 0.1f + 0.1f * std::sin(t), 0.1f, 0.2f + 0.1f * std::sin(t * 0.7f), 1.f);
        if (mesabo2_end_frame(&ctx, &f) < 0) { logf("end_frame error"); break; }
        if (++frames % 600 == 0) {
            uint64_t d = 0, sw = 0, pk = 0; gpu_stats(&d, &sw, &pk);
            logf("frame %u, fps %u | guest state %d, mapped %llu MB, gpu packets %llu draws %llu swaps %llu", frames, mesabo2_fps(), gGuestState.load(),
                 (unsigned long long)(guest_mapped_bytes() >> 20), (unsigned long long)pk, (unsigned long long)d, (unsigned long long)sw);
        }
    }

    logf("exiting after %u frames", frames);
    mesabo2_pipeline_cache_save(&ctx, cache, kCachePath);
    mesabo2_shutdown(&ctx);
    return 0;
}
