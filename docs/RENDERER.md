# Renderer plan: Vulkan through MesaBO2-Switch

Decision (owner request, 2026-12-19): rendering on Switch uses **[MesaBO2-Switch](https://github.com/ifrittrifi/MesaBO2-Switch)**, a statically linked NVK Vulkan driver (Mesa Horizon SDK, BO2 release 1.1.0, SHA-256 pinned by that repo).

## What exists now (Confirmed)

| Item | State |
|---|---|
| `switch/main.cpp`, `switch/CMakeLists.txt` | Render harness NRO: init Vulkan, clear screen with changing colour, FPS overlay, writes `sdmc:/switch/Gundam3-Switch/Gundam3-Switch.log`, exit with `+`. |
| `.github/workflows/full-build.yml`, `no-cache-build.yml` | Build the harness with devkitA64 and the pinned SDK (shared jobs in `_build.yml`). The harness built successfully in CI; artifact `gundam3-harness-nro`. |
| SDK | Zip assembled from the MesaBO2-Switch repo, SHA-256 matched the pinned value `5c973a38...328a26f`. `libvulkan.a` is present. |
| Source check | `switch/main.cpp` passes `clang++ -fsyntax-only -Wall` against the real SDK Vulkan headers and `mesabo2.h`, with a stubbed `switch.h`. |

**Not done:** the harness has not been run on a console. MesaBO2-Switch itself reports its runtime as "not compiled/tested as a standalone library" in its header, although its README says the SDK ran in Senran-Switch on hardware.

## Constraints that come from MesaBO2 (from its `docs/INTEGRASI.md`)

- Do not link Mesa OpenGL/EGL and NVK in one NRO. This port is Vulkan only.
- `vkEnumerateInstanceLayerProperties` is not exported; skip validation layers.
- Missing on NVK/gm20b as measured in Senran-Switch: `VK_EXT_external_memory_host`, `VK_EXT_fragment_shader_interlock`. The renderer must copy guest data instead of mapping guest memory, and must not rely on interlock for framebuffer blending.
- The shader compiler (NAK) can panic and kill the process. Wrap every pipeline creation with `mesabo2_guard_*` (blacklist file `vk_bad.txt`).
- Pipeline compilation is slow on the Tegra X1 CPU: persist a `VkPipelineCache` on the SD card and compile in background threads.
- `mesabo2_init` creates one graphics+present queue and its own swapchain. The game renderer can use that swapchain (`MesaBO2::Runtime`) or its own (`MesaBO2::Vulkan` + `mesabo2_GetInstanceProcAddr`).
- Licensing: the SDK is derived from BO2 (GPL-3.0) and Mesa (MIT). Check each component's terms before distributing an NRO (see MesaBO2-Switch `NOTICE.md`; this is not legal advice).

## What the renderer still has to do (Hypothesis, not yet analysed)

The XEX imports only `xam.xex` and `xboxkrnl.exe`, but it imports the kernel video driver (`VdInitializeRingBuffer`, `VdGetSystemCommandBuffer`, `VdSwap`, `VdSetGraphicsInterruptCallback`, ... see [IMPORTS.md](analysis/IMPORTS.md)). So the Direct3D library is most likely statically linked inside the game code and writes GPU commands to a ring buffer itself (Strong indication, code not traced yet). Two ways to cut in:

1. **Replace the game's graphics library functions** with a Vulkan implementation (smaller, game specific). Needs the library functions identified in the recompiled code.
2. **Emulate the GPU command stream** (large, general).

Neither has been investigated. The choice depends on the import and code analysis below.

## Next steps

1. Test the harness NRO on the console and read `Gundam3-Switch.log`.
2. Find the code that calls the `Vd*` imports and the graphics library functions around them (strings, call patterns), to pick option 1 or 2.
3. Define a small render backend interface on top of `MesaBo2Context`, with shader guard and pipeline cache from the start.
