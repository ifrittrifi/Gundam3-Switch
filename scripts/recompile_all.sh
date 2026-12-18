#!/usr/bin/env bash
# Reproducible pipeline: default.xex -> recompiled C++ (read-only on the XEX).
# Usage: scripts/recompile_all.sh <default.xex> <work_dir>
# Needs: git, cmake, ninja, clang/clang++, python3, xz. Network only to clone XenonRecomp.
set -euo pipefail
XEX="$(readlink -f "${1:?path to default.xex}")"; WORK="$(readlink -m "${2:?work dir (outside the repo)}")"
REPO="$(cd "$(dirname "$0")/.." && pwd)"
XR_REV="ddd128bcca99fe8bfbb99bea583c972351fa6ace"
XEX_SHA="c5a34f15e444b3e5bb9858e463623c004d246fa3ae1585c0fbc536774d6cb5c3"

[ "$(sha256sum "$XEX" | cut -d' ' -f1)" = "$XEX_SHA" ] || { echo "default.xex SHA-256 mismatch" >&2; exit 1; }
mkdir -p "$WORK/report" "$WORK/out"

# 1. XenonRecomp at the pinned revision + our patch
if [ ! -d "$WORK/XenonRecomp" ]; then
  git clone --recurse-submodules https://github.com/hedge-dev/XenonRecomp "$WORK/XenonRecomp"
  git -C "$WORK/XenonRecomp" checkout "$XR_REV"
  git -C "$WORK/XenonRecomp" submodule update --init --recursive
  git -C "$WORK/XenonRecomp" apply "$REPO/patches/xenonrecomp-gundam3.patch"
fi
XR="$WORK/XenonRecomp"
cmake -S "$XR" -B "$XR/build" -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release >/dev/null
ninja -C "$XR/build" > "$WORK/report/build.log" 2>&1

# 2. Dump the decrypted image, then find jump tables (XenonAnalyse finds 0 here)
"$REPO/scripts/build_xex_dump.sh" "$XR" "$WORK/xex_dump"
"$WORK/xex_dump" "$XEX" "$WORK/image.bin" "$WORK/imports_raw.tsv" | tee "$WORK/report/sections.txt"
python3 -I "$REPO/tools/map_imports.py" "$WORK/imports_raw.tsv" "$WORK/image.bin" --tsv "$WORK/report/import_map.tsv" > "$WORK/report/imports.md"
python3 -I "$REPO/tools/find_jump_tables.py" "$WORK/image.bin" "$WORK/switch_tables.toml" --report "$WORK/report/jumptables.txt"

# 3. Recompile (paths in the TOML are relative to the TOML's folder)
cp "$XEX" "$WORK/default.xex"; cp "$REPO/config/gundam3.toml" "$WORK/gundam3.toml"
( cd "$WORK" && "$XR/build/XenonRecomp/XenonRecomp" gundam3.toml "$XR/XenonUtils/ppc_context.h" | tee report/recomp.log )
echo "ERROR/Unrecognized lines: $(grep -cE '^ERROR|^Unrecognized' "$WORK/report/recomp.log" || true)"

# 4. Syntax-check every generated file (x86 SSE4.1; ARM64 needs a sysroot, e.g. devkitA64)
cd "$WORK/out"
ls ppc_recomp.*.cpp ppc_func_mapping.cpp | xargs -P"$(nproc)" -I{} sh -c \
  "clang++ -std=c++20 -fsyntax-only -msse4.1 -I. -I$XR/XenonUtils -I$XR/thirdparty/simde {} 2> ../report/syn_{}.log || echo FAIL {}"
echo "files with compile errors: $(grep -l 'error' ../report/syn_*.log 2>/dev/null | wc -l)"
