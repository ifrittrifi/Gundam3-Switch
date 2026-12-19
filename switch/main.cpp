// Gundam3-Switch render harness: proves the Vulkan path (MesaBO2 static NVK) boots on the console.
// It is NOT the game. No recompiled code is linked yet. Not yet tested on hardware.
// Exit with the + button. Game files go in sdmc:/switch/Gundam3-Switch/game, shaders in .../shaders. Folder: sdmc:/switch/Gundam3-Switch  Log: sdmc:/switch/Gundam3-Switch/Gundam3-Switch.log
#include <switch.h>
#include <sys/stat.h>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <mesabo2/mesabo2.h>

static const char* kDir = "sdmc:/switch/Gundam3-Switch";
static const char* kLogPath = "sdmc:/switch/Gundam3-Switch/Gundam3-Switch.log";
// Game files (default.xex, Data/, ...) live in the "game" folder next to the NRO.
static const char* kGameDir = "sdmc:/switch/Gundam3-Switch/game";
// Shaders live in the "shaders" folder next to the NRO.
static const char* kShaderDir = "sdmc:/switch/Gundam3-Switch/shaders";
// The Vulkan pipeline cache (driver-compiled shader code, created at run time) is kept in the shaders folder.
static const char* kCachePath = "sdmc:/switch/Gundam3-Switch/shaders/pipeline.cache";
static FILE* gLog = nullptr;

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
    gLog = fopen(kLogPath, "w");
    logf("Gundam3-Switch render harness 0.1");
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
        if (gLog) fclose(gLog);
        return 1;
    }
    logf("GPU: %s, %ux%u, %u images", ctx.gpu_name, ctx.extent.width, ctx.extent.height, ctx.image_count);

    VkPipelineCache cache = mesabo2_pipeline_cache_load(&ctx, kCachePath);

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
        if (++frames % 600 == 0) logf("frame %u, fps %u", frames, mesabo2_fps());
    }

    logf("exiting after %u frames", frames);
    mesabo2_pipeline_cache_save(&ctx, cache, kCachePath);
    mesabo2_shutdown(&ctx);
    if (gLog) fclose(gLog);
    return 0;
}
