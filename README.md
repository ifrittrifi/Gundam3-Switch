# Dynasty Warriors: Gundam 3 — Switch Port Research

Reverse-engineering and porting research for **Dynasty Warriors: Gundam 3 (Xbox 360)**, with the long-term goal of a native Nintendo Switch homebrew application (`.nro`).

> **Current status:** initial extraction and executable/archive reconnaissance completed. No native Switch build exists yet.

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

## Current source data

The working extraction is kept outside this repository:

- Extracted game directory: `DW_GUNDAM3_EXTRACTED/`
- Main executable: `default.xex`
- Reconstructed PE for analysis: `default_reconstructed.pe`
- Main data directory: `Data/`

Do not commit the original ISO, extracted multi-gigabyte archives, copyrighted game assets, or generated bulk dumps to this repository. Commit compact reports, scripts, hashes, and reproducible analysis notes instead.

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
