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
| Belum dikerjakan | Map XEX imports and runtime dependencies | Identify required Xbox kernel/XAM services and game-specific dependencies. |
| Berlangsung | Identify LINKDATA resource types | Validate candidate structures and determine extraction boundaries. |
| Belum dikerjakan | Build repeatable archive indexer/extractor | Preserve original files; produce manifests and hashes. |
| Belum dikerjakan | Validate model, texture, animation, and audio extraction | Require format-specific evidence and test viewers/converters. |
| Belum dikerjakan | Implement/adapt runtime services | Memory, threading, file I/O, graphics, audio, input, and system APIs. |
| Belum dikerjakan | Evaluate ARM64/Switch code-generation path | Do not assume XenonRecomp output is directly suitable for Switch. |
| Berlangsung | Build and test a minimal NRO | Harness in `switch/` uses MesaBO2-Switch (Vulkan). Source-checked only; CI build and console test pending. See [RENDERER.md](RENDERER.md). |
| Belum dikerjakan | Integrate game code and original resources | Incremental subsystem integration and regression testing. |

## Progress note (2026-12-19)

- XenonRecomp translates the whole XEX with 0 tool errors and 0 unrecognized instructions; output is in `recompiled/`. Details and limits: [RECOMP_TEST.md](analysis/RECOMP_TEST.md).
- **Not yet done:** ARM64 compile, runtime, any execution. "Evaluate ARM64/Switch code-generation path" is the next step.

## Immediate priorities

1. Run the `build-nro` workflow (render harness with MesaBO2-Switch) and test on the console.
2. Resolve the 234 imports to names and group by subsystem (design the runtime from this).
3. Compile the generated C++ for AArch64 with devkitA64 in CI; record failures.
4. Minimal runtime: guest memory, threads, file I/O, then a boot test harness.
5. Continue LINKDATA format work only where it supports extraction and runtime integration.
