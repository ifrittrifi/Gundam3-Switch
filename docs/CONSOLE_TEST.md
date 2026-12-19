# Console test (first run on hardware)

Status: built by CI, **never run on a Switch**. Expect problems; the log is how they get found.

## Files on the SD card

```
sdmc:/switch/Gundam3-Switch/
  Gundam3-Switch.nro           (CI artifact gundam3-switch-nro; copy it to /switch/ or this folder)
  game/
    image.bin                  decrypted image of default.xex (make it with tools/xex_dump on a PC, or get the one produced in the chat)
    Data/LINKDATA.ANS|BNS|CNS  the game's own files; keep the original names and folders
    Res/...
  shaders/                     created automatically (pipeline.cache)
  save/                        created automatically (the game's save:/cache: data)
  debug.txt                    optional, KEY=VALUE per line, e.g. GUNDAM3_TRACE_IO=1
```

`default.xex`, `image.bin` and the game files are yours; never commit them (the repo is private for that reason).

## How to run

Launch the NRO through **title override** (hold R while starting a game) so the application gets the full memory budget. The album/applet
mode has a much smaller budget and the 540 MB guest window will probably not fit there.
Exit with `+`. The screen only shows a clear colour; everything else is in the log.

## What to send back

`sdmc:/switch/Gundam3-Switch/Gundam3-Switch.log`. Lines to look at:

| Log line | Meaning |
|---|---|
| `[guest] app memory: total ... MB` | memory budget the process got |
| `[guest] aligned_alloc(540 MB) -> 0x...` | the guest memory block (one contiguous 540 MB window) was allocated; `(nil)` means not enough memory |
| `[boot] entry 0x82419308` | the guest started executing recompiled code |
| `[CRASH] ... (guest address XXXXXXXX)` | a data abort, with the guest address if it was inside the window |
| `frame N ... guest state S` | 1 running, 2 entry returned, 3 title terminated itself, 4 init failed |

Optional `debug.txt` keys: `GUNDAM3_TRACE=1` (every implemented import), `GUNDAM3_TRACE_IO=1` (file reads/closes),
`GUNDAM3_TRACE_WAITS=1` (what threads block on). They make the log large and slow.

## Known limits of this build

- No game rendering: the GPU command processor only parses and counts packets (no Xenos shader translation yet).
- No audio, no real profile/storage services.
- On the PC host test the game already runs into its first resource loads; where it stalls next is unknown on the console.

## History of this test

- Run 1 (Vulkan clear loop OK, colours cycled): the guest failed at its first step. `svcMapPhysicalMemory` returned 0xFA01 (Invalid state:
  homebrew has no SystemResourceSize), so the design was changed to one contiguous block with a compact address layout (see `runtime/guest.cpp`).
