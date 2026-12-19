// Strong overrides of selected guest functions (the generated code exposes them as weak symbols) that log arguments/results.
// Active only when GUNDAM3_HOOKS is set.
#include "guest.h"
#include <cstdio>
#include <cstdlib>
extern "C" void __imp__sub_82157B80(PPCContext&, uint8_t*);

void sub_82157B80(PPCContext& ctx, uint8_t* base) {   // VFS open: (fs, name, flags, ...)
    static const bool on = getenv("GUNDAM3_HOOKS") != nullptr;
    char name[160] = {0};
    if (on && ctx.r4.u32) snprintf(name, sizeof name, "%.150s", (const char*)(gBase + ctx.r4.u32));
    uint32_t fs = ctx.r3.u32, flags = ctx.r5.u32;
    __imp__sub_82157B80(ctx, base);
    if (on) fprintf(stderr, "[hook] vfs_open fs=%08X name='%s' flags=%X -> %d\n", fs, name, flags, (int)ctx.r3.s32);
}

#define HOOK(ADDR, FMT, ...) \
extern "C" void __imp__sub_##ADDR(PPCContext&, uint8_t*); \
void sub_##ADDR(PPCContext& ctx, uint8_t* base) { \
    static const bool on = getenv("GUNDAM3_HOOKS") != nullptr; \
    uint32_t a3 = ctx.r3.u32, a4 = ctx.r4.u32, a5 = ctx.r5.u32, a6 = ctx.r6.u32, a7 = ctx.r7.u32, a8 = ctx.r8.u32; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7; (void)a8; \
    __imp__sub_##ADDR(ctx, base); \
    if (on) { static int n = 0; if (n++ < 40) fprintf(stderr, "[hook] " #ADDR " args=%08X %08X %08X %08X %08X %08X -> %08X\n", a3, a4, a5, a6, a7, a8, ctx.r3.u32); } \
}
HOOK(8240DD60, "")
HOOK(8240DDB8, "")
HOOK(8240DE30, "")
HOOK(8240DEF8, "")
HOOK(82156C60, "")
HOOK(82158128, "")
HOOK(82158360, "")
