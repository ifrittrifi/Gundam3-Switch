# Host boot test (x86-64 Linux, clang -O1)

Built from `runtime/` + the recompiled output. This is a host test only. Nothing has run on a Switch.
Command: `gundam3_host image.bin` (`GUNDAM3_TRACE=1` prints every implemented import).

Progress so far, in order of what blocked the boot:

| Step | Finding | Fix |
|---|---|---|
| 1 | `sub_824183A0` reads `r13+0x100` (current KTHREAD), then `thread+0x14C` (thread id) | fake PCR + KTHREAD in `host_main.cpp` |
| 2 | Game calls `XexLoadImage("xam.xex")` + `XexGetProcedureAddress` (ordinals such as 0xAFF) | module handle in guest memory; ordinal thunks at `0x90000000+` (`guest_register_thunk`) |
| 3 | Game dereferences the module handle | handle is a zeroed 0x100-byte guest block |
| 4 | Creates events and threads | `kernel_sync.cpp`: events, semaphores, waits, host threads, spin locks |
| 5 | `sub_821095D0` stores to `0x7FC80714` = Xenos CP write-pointer register (GPU MMIO at `0x7FC80000`) | `gpu_cp.cpp`: `Vd*` imports, PM4 command-processor thread (fences, waits, interrupts, swap), 60 Hz vsync callback |
| 6 | Boot passes D3D/GPU init, XAM user/network init and starts opening files | `kernel_file.cpp`: `game:` maps to the `game` folder (`GUNDAM3_GAME_DIR`), case-insensitive |
| 7 | **Current stop:** `game:\Data\LINKDATA.ANS` is requested and retried forever | needs the real game files (not available in the dev workspace) |

Implemented so far: critical sections (host recursive mutex keyed by guest address), TLS, virtual/physical memory (bump allocator),
Rtl string helpers, 13 variable-import slots, minimal Xex loading. Everything else is a weak stub that logs once and returns 0.

Not verified: the semantics of the HLE functions come from public documentation of the 360 kernel, not from tests against real hardware.

## What this means

The recompiled game runs on the host through CRT start-up, thread creation, GPU initialisation and into the first asset read.
The first asset it wants is `Data\LINKDATA.ANS`. Without the game's `Data` folder the boot cannot go further, so everything after this point
(menus, 3D rendering, audio, gameplay) is untested. Still missing for gameplay: Xenos shader translation + draw execution on Vulkan
(the PM4 processor currently only counts draws), XMA audio, real XAM user/profile/storage services, the timers, and the Switch-side
runtime (the recompiled library currently builds, but is not yet linked into the NRO).
