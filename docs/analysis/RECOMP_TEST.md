# XenonRecomp baseline test (2026-12-19)

## Setup (Confirmed)

- Input: original `default.xex`, SHA-256 `c5a34f15...b6cb5c3` (matches EXECUTABLE.md); not modified.
- Tool: hedge-dev/XenonRecomp `ddd128bcca99fe8bfbb99bea583c972351fa6ace`, built with clang 18.1.3 (Release, Ninja). Build succeeded (34/34 targets).
- Config: [`xenonrecomp_baseline.toml`](xenonrecomp_baseline.toml) — minimal, with no optimisation flags and no register save/restore addresses.
- Commands: `XenonAnalyse default.xex switch_tables.toml`, then `XenonRecomp gundam3.toml ppc_context.h`.

## Results (Confirmed, from tool output)

| Item | Result |
|---|---|
| XenonAnalyse jump tables detected | **0** (absolute, computed, and offset sections all empty) |
| XenonRecomp exit code | 0 (completed; "Recompiling functions... 100%") |
| Function entries in `ppc_func_mapping.cpp` | 23,965 |
| Generated output | 97 files, about 90 MB of C++ |
| `ERROR` lines | 8: `__restgprlr_14`, `__savegprlr_14`, `__restfpr_14`, `__savefpr_14`, `__restvmx_14`, `__savevmx_14`, `__restvmx_64`, `__savevmx_64` addresses unspecified |
| "Unrecognized instruction" lines | 8,723 |
| "RC bit enabled but no comparison" warnings | 36 (all seen are `vcmpgtuh.`) |

Most frequent unrecognized mnemonics:

| Mnemonic | Count |
|---|---:|
| `vslh` | 2420 |
| `vsrah` | 1024 |
| `vsubshs` | 928 |
| `bdzf` | 852 |
| `vspltish` | 609 |
| `sthu` | 410 |
| `stfsu` | 382 |
| `lfsu` | 325 |
| `vmaxsh` | 265 |
| `lhzu` | 264 |
| `eqv` | 176 |
| `vpkswss128` | 121 |
| `addme` | 102 |
| `vminsh` | 92 |
| `addc` | 73 |

## Interpretation

- **Strong indication:** the 0 jump tables is a detection limit, not proof the game has none. XenonAnalyse matches fixed instruction patterns tuned for another game (its README says other games may need changed detection logic). Not yet verified by counting `mtctr`/`bctr` sites.
- **Confirmed:** the output is not usable as is. The save/restore helper addresses must be found and set, otherwise prologue/epilogue code is not translated correctly.
- **Hypothesis:** the many unrecognized `sthu`/`lhzu`/`lfsu`/`stfsu` and VMX128 (`vslh`, `vsrah`, ...) lines may come from decoding data as code or from tool gaps; the reason is not yet established.
- Not tested: compiling the generated C++ for any target, ARM64 suitability, and any runtime behaviour. Nothing here has run on a Switch.

## Next steps

1. Locate the `__savegprlr_*`, `__restgprlr_*`, `__savefpr_*`, `__restfpr_*`, `__savevmx_*`, `__restvmx_*` helpers and set them in the TOML.
2. Count `mtctr`+`bctr` sites and extend jump-table detection for this compiler's patterns.
3. Check whether the unrecognized addresses fall in real code or in data inside `.text`.
4. Resolve the 234 imports to names and group by subsystem.
