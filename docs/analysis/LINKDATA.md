# LINKDATA archive analysis

## Files and sizes

Extracted under `DW_GUNDAM3_EXTRACTED/Data/`.

| Archive | Size (bytes) | Header count | Table end |
|---|---:|---:|---:|
| `LINKDATA.ANS` | 1,247,979,520 | 1,990 | `0x3E40` |
| `LINKDATA.BNS` | 921,909,248 | 4,071 | `0x7F48` |
| `LINKDATA.CNS` | 1,552,631,808 | 89 | `0x2D8` |

All three files begin with DWORD `0x00001EDE`. The DWORD at offset `0x08` is `0x800` in the observed headers. The table starts at `0x10`, with 8-byte entries.

The table end is calculated as `0x10 + count * 8`. Note that `0x800` lies within the ANS and BNS tables, so it must not be treated as a universal data-start offset.

## Index-table observations

Each 8-byte entry was inspected as two big-endian DWORDs (A and B).

| Archive | A values | B values |
|---|---|---|
| ANS | Strictly increasing across 1,989 adjacent pairs; range `0x8–0x94C54` | In-file values; range `0x14C–0x151D7800`; 967 adjacent increases |
| BNS | Strictly increasing across 4,070 adjacent pairs; range `0x10–0x6CE66` | In-file values; range `0x10–0x10F7378`; 1,308 adjacent increases |
| CNS | Strictly increasing across 88 adjacent pairs; range `0x1–0xB9168` | In-file values; range `0x24–0x6086810`; 24 adjacent increases |

The exact semantic meaning of A and B is **not yet established**. Do not label them ID/offset/size until cross-checks prove it. Repeated B values and non-monotonic B sequences suggest that a simple universal offset/size interpretation is insufficient.

## Confirmed signatures and candidate content

### ANS

A `WAVEfmt` byte signature was observed in an early scan. This supports the presence of audio-related data, but does not prove the entire archive contains only audio.

### CNS

At file offset `0x800`, bytes spell `KSHL0115`. Nearby data includes `SM-Psm`, `vs_3_0`, and compiler-version text `2.0.11164.0`.

This is strong evidence for at least one shader-related structure in CNS. It does not prove that CNS is exclusively a shader archive.

Other CNS regions contain tables, repeated binary patterns, high-entropy blocks, and float-like values. The archive appears to contain mixed resource types; individual formats remain to be classified.

### BNS

No reliable archive-wide classification has been established yet.

## CNS numeric/geometry candidate region

A candidate range was examined from `0x1DA280` to `0x248090`:

- Range length: 450,064 bytes.
- Interpreted experimentally as 28,129 records of 16 bytes.
- Some records decode as four big-endian float32 values.
- Example at `0x1DA280`: `5000.0, 543.8, 4896.3, 1.0`.
- Other records include marker-like patterns and zero-filled records.

This is **not yet confirmed** to be a vertex buffer, mesh, transform array, or model. The range boundary is provisional, based on neighboring referenced offsets, not a proven resource length.

## Repeated 1,660-record payload

Four CNS locations contain an identical 26,560-byte payload (1,660 × 16 bytes):

- `0x18A9A0`
- `0x1B6660`
- `0x1E2340`
- `0x20DF10`

All four payloads have SHA-256:

```
80ef6474dbfdce8b2fb15f046f60e1dfa7d45fc559c670f8d8916fd77d74c70b
```

The 128-byte prefix + payload + 128-byte suffix contexts are also byte-identical at all four locations; context SHA-256:

```
1677bc2692db570be30c214c34844b56fa3085b9da7272cc7694c8f9d1c25ccc
```

The payload's decoded float-like records have the same bounds in each copy:

- X: -3750 to 5010
- Y: -9000 to 1705
- Z: -5010 to 3750

Only the 26,816-byte local contexts are proven identical. Larger surrounding regions differ, so the four parent resources must not be described as identical.

## Pointer search limitation

Searches for the big-endian/little-endian integer representations of `0x1E2340` and `0x20DF10` did not establish reliable references in the CNS index table. Some raw occurrences exist in packed/high-entropy regions, but none has been proven to be a pointer.

## Current conclusions

- The archive headers and entry counts are measurable and repeatable.
- The first table DWORD is strictly increasing in all three archives.
- The second DWORD cannot yet be assigned a single meaning across all entries.
- CNS contains at least one shader-related structure and multiple other binary/numeric structures.
- A 16-byte record interpretation exposes float-like values, but geometry semantics remain unproven.
- Repeated local payloads have been identified exactly; their higher-level resource relationship remains unknown.

## Next work

1. Build a read-only index dumper that records both DWORDs, file bounds, duplicates, and candidate regions.
2. Test candidate offset interpretations against signatures and neighboring entries.
3. Identify BNS/ANS/CNS payload types from format signatures and executable loading code.
4. Validate the 16-byte CNS record candidate against model/animation loaders before writing a converter.
5. Keep all archive extraction non-destructive and record hashes for extracted resources.
