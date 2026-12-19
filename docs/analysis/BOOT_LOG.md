# Host boot test (x86-64 Linux, clang -O1)

Built from `runtime/` + the recompiled output. This is a host test only. Nothing has run on a Switch.
Command: `gundam3_host image.bin` (`GUNDAM3_TRACE=1` prints every implemented import).

Progress so far, in order of what blocked the boot:

| Step | Finding | Fix |
|---|---|---|
| 1 | `sub_824183A0` reads `r13+0x100` (current KTHREAD), then `thread+0x14C` (thread id) | fake PCR + KTHREAD in `host_main.cpp` |
| 2 | Game calls `XexLoadImage("xam.xex")` + `XexGetProcedureAddress` (ordinals such as 0xAFF) | module handle in guest memory; ordinal thunks at `0x90000000+` (`guest_register_thunk`) |
| 3 | Game dereferences the module handle | handle is a zeroed 0x100-byte guest block |
| 4 | Now creating events (`NtCreateEvent` x11) and a thread (`ExCreateThread`) | **Next:** events, semaphores, threads, waits (`NtWaitForSingleObjectEx`, ...) |

Implemented so far: critical sections (host recursive mutex keyed by guest address), TLS, virtual/physical memory (bump allocator),
Rtl string helpers, 13 variable-import slots, minimal Xex loading. Everything else is a weak stub that logs once and returns 0.

Not verified: the semantics of the HLE functions come from public documentation of the 360 kernel, not from tests against real hardware.
