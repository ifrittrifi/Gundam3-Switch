# XenonRecomp test and results (2026-12-19)

Everything here is reproducible with `scripts/recompile_all.sh default.xex <workdir>`.
A fresh run produced output byte-identical to `recompiled/ppc_recomp_output.tar.xz`.

## Setup (Confirmed)

- Input: original `default.xex` (SHA-256 `c5a34f15...b6cb5c3`), never modified, not stored in this repo.
- Tool: hedge-dev/XenonRecomp `ddd128bcca99fe8bfbb99bea583c972351fa6ace` + `patches/xenonrecomp-gundam3.patch`, clang 18.1.3.
- Config: `config/gundam3.toml` (minimal; no optimisation flags) and `config/switch_tables.toml` (generated).

## Progress, step by step (Confirmed, from tool output)

| Run | Change | Unrecognized instr. | ERROR lines | Out-of-function branches |
|---|---|---:|---:|---:|
| 1 | Stock XenonRecomp, no helper addresses | 8,723 | 8 | not counted |
| 2 | Added 8 save/restore helper addresses | 8,723 | 0 | not counted |
| 3 | Patched 51 missing PPC/VMX instruction cases | 0 | 0 | not counted |
| 4 | Jump tables via `tools/find_jump_tables.py` | 0 | 329 (cases outside function) | – |
| 5 | Analyzer follows switch targets + skips table data in `.text` | 0 | 0 | 241 |
| 6 | Extend functions for branches into a following function | 0 | 0 | **0** |

Final result: **23,735 function bodies, 97 generated files (about 93 MB of C++), 0 tool errors, 0 unrecognized instructions.** All generated .cpp files pass `clang++ -fsyntax-only` (x86, SSE4.1).

## What was found

1. **Helper addresses** (found by instruction pattern, each preceded by `blr`): `savegprlr_14` 0x82474920, `restgprlr_14` 0x82474970, `savefpr_14` 0x82475250, `restfpr_14` 0x8247529C, `savevmx_14` 0x82476280, `restvmx_14` 0x82476518, `savevmx_64` 0x82476314, `restvmx_64` 0x824765AC.
2. **"Unrecognized instructions" were mostly real instructions the tool lacks** (`lhzu`, `sthu`, `lfsu`, `stfsu`, `eqv`, `addc`, `addme`, `subfze`, `bdzf`, many VMX integer ops). They were added in the patch.
3. **XenonAnalyse finds 0 jump tables because this compiler emits different orders and inserts `nop`s.** `tools/find_jump_tables.py` resolves the dispatch by walking back from each `mtctr; bctr` and reading entries from the image: 112 tables (99 absolute, 9 byte-offset, 4 short-offset).
4. **99 tables are stored inside `.text`** right after `bctr`; they were previously decoded as code. The patch passes their range (`data_start/data_end`) so they are skipped, and the function analyzer follows the case targets.
5. **A `bdzf` chain is a real switch idiom here** (CTR decremented per case), not data. The 852 `bdzf` instructions that remain are code.

## Limits and open items

- **Not tested at runtime.** Nothing has been compiled into an executable, linked, or run. There is no runtime (kernel/XAM, memory, GPU, audio, input).
- **ARM64 / Switch not tested.** This workspace has no AArch64 sysroot. Needs a devkitA64 build (CI).
- **213 `mtctr; bctr` sites are not tables in `config/switch_tables.toml`.** From a sample categorisation these are mostly indirect calls through loaded pointers (175) and indexed pointer tables without a range check (39); the recompiler handles these as indirect calls. Not exhaustively verified.
- **Semantics of new instructions are from the PowerPC definitions, not from running the game.** Higher-risk ones: `vpkswss/vpkswus/vpkshss/vpkuhus` operand order (derived from the full-vector-reversal convention), `vcfpuxws128`, `vsel128`, and `bdzf/bdnzt` (copy XenonRecomp's "assume `eq`" shortcut).
- Optimisation options (`skip_lr`, `*_as_local`, ...) are off, so the output is large and slow. Enable only after a working runtime exists.
- `setjmp/longjmp` addresses are not configured; not checked whether the game uses them.

## Next steps

1. (Done) Imports mapped: [IMPORTS.md](IMPORTS.md).
2. (Done in CI) AArch64: `recomp-arm64-check` compiles every file with clang (0 failures); `recomp-aarch64-lib` builds `libgundam3_recomp.a` (31.7 MB) with clang against the devkitA64 sysroot via `scripts/build_recomp_aarch64.sh`. devkitA64's gcc cannot compile the code (`__builtin_assume` missing), and the first clang attempt failed until gcc's own `arm_acle.h` header dir was excluded. Compiled only; never linked or run.
3. Write the minimal runtime (guest memory, threads, file I/O) and a boot test harness.
