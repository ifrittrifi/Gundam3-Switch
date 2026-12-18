# Roadmap

Status labels: **Selesai**, **Berlangsung**, **Belum dikerjakan**, **Ditunda**.

| Status | Work item | Notes |
|---|---|---|
| Selesai | Extract Xbox 360 ISO | 34 files extracted; total regular-file data 5,836,934,532 bytes. |
| Selesai | Inspect XEX metadata | Title ID, load address, entry point, imports, and resource metadata recorded. |
| Selesai | Reconstruct executable image | `default_reconstructed.pe` produced for static analysis. |
| Selesai | Initial PowerPC disassembly | Entry-point area and `.text` section can be disassembled with LLVM. |
| Selesai | Initial LINKDATA header/table survey | Counts and table boundaries recorded for ANS, BNS, and CNS. |
| Berlangsung | Test XenonRecomp on the original XEX | Establish supported input workflow, function coverage, and generated output. |
| Berlangsung | Map XEX imports and runtime dependencies | Identify required Xbox kernel/XAM services and game-specific dependencies. |
| Berlangsung | Identify LINKDATA resource types | Validate candidate structures and determine extraction boundaries. |
| Belum dikerjakan | Build repeatable archive indexer/extractor | Preserve original files; produce manifests and hashes. |
| Belum dikerjakan | Validate model, texture, animation, and audio extraction | Require format-specific evidence and test viewers/converters. |
| Belum dikerjakan | Implement/adapt runtime services | Memory, threading, file I/O, graphics, audio, input, and system APIs. |
| Belum dikerjakan | Evaluate ARM64/Switch code-generation path | Do not assume XenonRecomp output is directly suitable for Switch. |
| Belum dikerjakan | Build and test a minimal NRO | First milestone is a bootable test harness, not the complete game. |
| Belum dikerjakan | Integrate game code and original resources | Incremental subsystem integration and regression testing. |

## Progress note (2026-12-19)

- Added `scripts/xenonrecomp_test.sh`: reproducible, read-only workflow pinned to XenonRecomp `ddd128bc` (SHA-256 check of the reconstructed PE, build, XenonAnalyse step).
- Baseline XenonRecomp run done on the original XEX: see [RECOMP_TEST.md](analysis/RECOMP_TEST.md) (23,965 function entries, 0 jump tables detected, 8 unspecified helper addresses, 8,723 unrecognized-instruction lines). Output is not yet usable; "Test XenonRecomp" stays **Berlangsung**.
- Hypothesis (unverified): XenonRecomp supports ARM64 VMX via SIMDe per its README; actual Switch suitability still needs a build test.

## Immediate priorities

1. Run a controlled XenonRecomp test against the original `default.xex`.
2. Save the exact tool revision, configuration, command, logs, generated function count, and failures.
3. Map imported Xbox APIs before implementing runtime replacements.
4. Continue LINKDATA format work only in ways that support extraction and runtime integration; do not block the executable experiment on complete archive classification.
