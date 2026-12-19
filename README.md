# Dynasty Warriors: Gundam 3 — Switch Port Research

Reverse-engineering and porting research for **Dynasty Warriors: Gundam 3 (Xbox 360)**, with the long-term goal of a native Nintendo Switch homebrew application (`.nro`).

> **Current status:** the XEX is statically recompiled to C++ (23,735 functions, 0 tool errors, syntax-checked on x86). Nothing has run yet: there is no runtime and no Switch/ARM64 build. See [RECOMP_TEST.md](docs/analysis/RECOMP_TEST.md).

## Folder layout on the Switch SD card

```
sdmc:/switch/Gundam3-Switch/
    Gundam3-Switch.nro        (build artifact)
    Gundam3-Switch.log        (written by the app)
    game/                     (your own game files: default.xex, Data/, ...)
    shaders/                  (shaders; pipeline.cache = driver-compiled shader cache, created at run time)
```

The game files are never stored in this repository. What goes in `shaders/` (precompiled SPIR-V or other format) is not decided yet.

## Project goals

- Preserve the original game's code paths, gameplay rules, character behavior, and motion data wherever technically possible.
- Evaluate Xbox 360 static recompilation before considering manual reimplementation of game logic.
- Identify and extract original assets and data from the game's LINKDATA archives.
- Build the platform/runtime layer required to run the translated game on Nintendo Switch.

## Repository layout

| Path | Purpose |
|---|---|
| `README.md` | Project overview and current status |
| `docs/ROADMAP.md` | Ordered work plan and status |
| `docs/analysis/EXECUTABLE.md` | XEX/PE metadata and code-analysis findings |
| `docs/analysis/LINKDATA.md` | LINKDATA archive format observations |
| `docs/analysis/ASSET_REFERENCES.md` | Action, sound, and resource references found in the executable |
| `docs/analysis/RECOMP_TEST.md` | XenonRecomp results, findings, and limits |
| `scripts/recompile_all.sh` | Reproducible pipeline: XEX to C++ (+ syntax check) |
| `tools/` | `xex_dump.cpp` (image + imports dump), `find_jump_tables.py`, `map_imports.py` |
| `patches/xenonrecomp-gundam3.patch` | Patch for XenonRecomp `ddd128bc` (instructions, switch tables) |
| `config/` | `gundam3.toml` and generated `switch_tables.toml` |
| `docs/analysis/IMPORTS.md` | 241 XEX imports mapped to runtime subsystems |
| `docs/RENDERER.md` | Vulkan renderer plan with MesaBO2-Switch |
| `.github/workflows/` | `full-build.yml` (everything from scratch, manual), `no-cache-build.yml` (incremental: only changed sources recompiled, on push and manual), `_build.yml` (shared jobs) |
| `switch/` | Render harness NRO (Vulkan via MesaBO2-Switch); option `GUNDAM3_BUILD_RECOMP` builds the recompiled code as a library |
| `recompiled/ppc_recomp_output.tar.xz` | Generated C++ (about 93 MB unpacked; 4.6 MB packed) |
| `reports/` | Tool logs and jump table report |

## Current source data

The working extraction is kept outside this repository:

- Extracted game directory: `DW_GUNDAM3_EXTRACTED/`
- Main executable: `default.xex`
- Reconstructed PE for analysis: `default_reconstructed.pe`
- Main data directory: `Data/`

Do not commit the original ISO, `default.xex`, extracted multi-gigabyte archives, or game assets. The recompiled C++ is derived from the game's code, so **this repository must stay private**. It is committed as one compressed archive, and can be regenerated with `scripts/recompile_all.sh`.

## Important technical direction

The Xbox 360 executable is PowerPC big-endian. A static-recompilation experiment using [XenonRecomp](https://github.com/hedge-dev/XenonRecomp) is a candidate path for translating executable code into C++.

Static recompilation is **not** a one-step XEX-to-NRO conversion. The translated code still needs a compatible runtime and replacements/adaptations for Xbox 360 kernel, XAM, graphics, audio, input, memory, and other platform services. ARM64/Switch suitability must be tested; it is not assumed.

The LINKDATA archives must be understood in parallel to identify the original resources expected by the game. Full archive identification is not a prerequisite for the first executable recompilation test.

## Evidence policy

Findings are labelled as one of:

- **Confirmed:** directly supported by file metadata, byte-level measurements, or repeatable tests.
- **Strong indication:** supported by multiple observations but not yet proven.
- **Hypothesis:** a candidate interpretation requiring validation.

Do not describe a byte pattern as a model, vertex buffer, animation, or shader solely from appearance. Record offsets, sizes, endianness, test method, and limitations.

## Analysis documents

- [Roadmap](docs/ROADMAP.md)
- [Executable analysis](docs/analysis/EXECUTABLE.md)
- [LINKDATA analysis](docs/analysis/LINKDATA.md)
- [Executable asset references](docs/analysis/ASSET_REFERENCES.md)

## Console test

See [docs/CONSOLE_TEST.md](docs/CONSOLE_TEST.md). CI artifact: `gundam3-switch-nro` (workflow `no-cache-build` or `full-build`). Not yet run on hardware.
