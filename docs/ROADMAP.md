# Roadmap

Status labels: **Selesai**, **Berlangsung**, **Belum dikerjakan**, **Ditunda**.

| Status | Work item | Notes |
|---|---|---|
| Selesai | Extract Xbox 360 ISO | 34 files extracted; total regular-file data 5,836,934,532 bytes. |
| Selesai | Inspect XEX metadata | Title ID, load address, entry point, imports, and resource metadata recorded. |
| Selesai | Reconstruct executable image | `default_reconstructed.pe` produced for static analysis. |
| Selesai | Initial PowerPC disassembly | Entry-point area and `.text` section can be disassembled with LLVM. |
| Selesai | Initial LINKDATA header/table survey | Counts and table boundaries recorded for ANS, BNS, and CNS. |
| Selesai | Test XenonRecomp on the original XEX | 23,735 functions, 0 errors, syntax-checked on x86. See RECOMP_TEST.md. |
| Selesai | Map XEX imports and runtime dependencies | 241 imports grouped by subsystem with call-site counts. See [IMPORTS.md](analysis/IMPORTS.md). |
| Berlangsung | Identify LINKDATA resource types | Validate candidate structures and determine extraction boundaries. |
| Belum dikerjakan | Build repeatable archive indexer/extractor | Preserve original files; produce manifests and hashes. |
| Belum dikerjakan | Validate model, texture, animation, and audio extraction | Require format-specific evidence and test viewers/converters. |
| Belum dikerjakan | Implement/adapt runtime services | Memory, threading, file I/O, graphics, audio, input, and system APIs. |
| Selesai | Evaluate ARM64/Switch code-generation path | CI (run 50409931663): all generated files compile for AArch64 with clang; `libgundam3_recomp.a` (31.7 MB) built against the devkitA64 sysroot. gcc/devkitA64 cannot compile it (`__builtin_assume`). Never linked or run. |
| Berlangsung | Build and test a minimal NRO | Harness NRO builds in CI (MesaBO2-Switch, Vulkan). Console test pending. See [RENDERER.md](RENDERER.md). |
| Belum dikerjakan | Integrate game code and original resources | Incremental subsystem integration and regression testing. |

## Progress note (2026-12-19)

- XenonRecomp translates the whole XEX with 0 tool errors and 0 unrecognized instructions; output is in `recompiled/`. Details and limits: [RECOMP_TEST.md](analysis/RECOMP_TEST.md).
- CI now builds the harness NRO and compiles the recompiled code for AArch64. **Not yet done:** runtime, linking the game code into an NRO, any execution, any console test.

## Immediate priorities

1. Test the harness NRO (artifact `gundam3-harness-nro`) on the console and send `sdmc:/switch/Gundam3-Switch/Gundam3-Switch.log`.
2. Minimal runtime following [IMPORTS.md](analysis/IMPORTS.md): memory, threads/sync (critical sections are 71% of import calls), CRT, then file system.
3. Trace which game code calls the `Vd*` imports to choose the renderer cut-in point ([RENDERER.md](RENDERER.md)).
4. Continue LINKDATA format work only where it supports extraction and runtime integration.
