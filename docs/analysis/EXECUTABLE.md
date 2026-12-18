# Executable analysis

## Input and extraction

- Original executable: `default.xex`
- Extracted file size: **6,991,872 bytes**
- Reconstructed analysis image: `default_reconstructed.pe`
- Reconstructed image size: **11,403,264 bytes**
- Reconstruction tool: `xex2ool v0.6.0`
- Target: Xbox 360 / PowerPC big-endian

### SHA-256

| File | SHA-256 |
|---|---|
| `default.xex` | `c5a34f15e444b3e5bb9858e463623c004d246fa3ae1585c0fbc536774d6cb5c3` |
| `default_reconstructed.pe` | `a034ad2fdee61db98704762236daceecccc5ed664e723e59880099cf376bb92c` |

## XEX metadata

| Field | Value |
|---|---|
| Module flags | `0x00000001` (TITLE) |
| Image flags | `0x00000008` (INVERT_ID_CHECK) |
| System flags | `0x00000600` |
| Data offset | `0x3000` |
| Load address | `0x82000000` |
| Image size | `0x00AE0000` |
| Entry point | `0x82419308` |
| Default stack | `0x40000` |
| Title ID | `4E4D0834` |
| Media ID | `5C2DB686` |
| Version / base version | `0.0.0.3` |
| Encryption | Normal |
| Compression | Basic |
| Resources | 1 |
| Import libraries | `xam.xex` and `xboxkrnl.exe` |

### Imports

- `xam.xex`: version `2.0.20209.0`, 76 imports.
- `xboxkrnl.exe`: version `2.0.20209.0`, 158 imports.

These are import counts, not a count of functions that must all be rewritten manually. Resolve names and group imports by subsystem before designing the runtime layer.

## Reconstructed PE sections

| Section | Virtual size | Virtual address | Characteristics |
|---|---:|---:|---|
| `.rdata` | `0x000DD50C` | `0x82000400` | DATA |
| `.pdata` | `0x00015668` | `0x820DDA00` | DATA |
| `.text` | `0x004E3D0C` | `0x82100000` | TEXT |
| `.data` | `0x00039A00` | `0x825F0000` | DATA |
| `.tls` | `0x00000009` | `0x82A51200` | DATA |
| `.XBMOVIE` | `0x0000000C` | `0x82A51400` | DATA |
| `.idata` | `0x0000043C` | `0x82A60000` | DATA |
| `.XBLD` | `0x00000120` | `0x82A70000` | DATA |
| `.reloc` | `0x00036108` | `0x82A70200` | DATA |

LLVM identifies the reconstructed image as an Xbox PE / PowerPC 64-bit big-endian executable. The PE reconstruction is an analysis representation, not source code and not a Switch executable.

## Disassembly

LLVM 21.1.8 successfully disassembles the `.text` section with:

```sh
llvm-objdump --disassemble \
  --triple=powerpc64-unknown-linux-gnu \
  --section=.text default_reconstructed.pe
```

The entry-point address `0x82419308` is inside the disassembled code. A successful decode of instructions does not by itself identify their high-level purpose. Some encodings appear as unknown to this LLVM build and need separate validation.

## XEX embedded resource

The XEX resource extraction produced:

- Resource ID: `4E4D0834`
- Size: 522,164 bytes
- Header signature: `XDBF`
- Observed entry/type tags include `XACH`, `XCXT`, `XGAA`, `XITB`, and `XPBM`.
- Strings include the game title and achievement/profile-related text.

**Interpretation:** this appears to be Xbox metadata/profile/achievement-related data, not evidence of the main 3D asset archive.

## Static recompilation plan

Candidate project: [hedge-dev/XenonRecomp](https://github.com/hedge-dev/XenonRecomp).

The next test must use the original XEX and preserve a reproducible record of:
- XenonRecomp commit/release and build environment.
- Required configuration and address/function boundaries.
- Number of functions processed and generated.
- Unsupported instructions, unresolved branches, and analysis warnings.
- Output code and any generated metadata.

Do not assume the tool automatically produces an NRO. Its translated code requires a platform runtime and appropriate compiler/backend support. Nintendo Switch ARM64 compatibility is an open engineering task and must be demonstrated experimentally.

## Next executable-analysis tasks

1. Inspect XenonRecomp's documented input/configuration workflow.
2. Test the game XEX without modifying the original.
3. Resolve import ordinals to names and group by subsystem.
4. Map exception/function metadata and code boundaries.
5. Identify calls to file/action/animation loading routines through evidence, not string proximity alone.
