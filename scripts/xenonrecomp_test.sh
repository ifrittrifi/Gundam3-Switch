#!/usr/bin/env bash
# Controlled XenonRecomp test against the original default.xex (read-only input).
# Usage: scripts/xenonrecomp_test.sh <default_reconstructed.pe> <work_dir>
# Records tool revision, commands, logs, and function counts under <work_dir>/report/.
set -euo pipefail

PE="${1:?path to default_reconstructed.pe}"
WORK="${2:?work directory (outside this repo)}"
XR_REV="ddd128bcca99fe8bfbb99bea583c972351fa6ace"   # hedge-dev/XenonRecomp tested revision
EXPECTED_SHA="a034ad2fdee61db98704762236daceecccc5ed664e723e59880099cf376bb92c"

mkdir -p "$WORK/report"
LOG="$WORK/report/run.log"

actual=$(sha256sum "$PE" | cut -d' ' -f1)
[ "$actual" = "$EXPECTED_SHA" ] || { echo "SHA-256 mismatch: $actual" >&2; exit 1; }

if [ ! -d "$WORK/XenonRecomp" ]; then
  git clone --recurse-submodules https://github.com/hedge-dev/XenonRecomp "$WORK/XenonRecomp"
fi
git -C "$WORK/XenonRecomp" checkout "$XR_REV"
git -C "$WORK/XenonRecomp" submodule update --init --recursive

cmake -S "$WORK/XenonRecomp" -B "$WORK/build" -G Ninja \
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release
ninja -C "$WORK/build" 2>&1 | tee "$WORK/report/build.log"

# Step 1: function boundaries + jump tables -> TOML
"$WORK/build/XenonAnalyse/XenonAnalyse" "$PE" "$WORK/switch_tables.toml" 2>&1 | tee "$WORK/report/analyse.log"

echo "Next: write gundam3.toml (file_path, out_directory_path, switch_table_file_path) and run XenonRecomp." | tee -a "$LOG"
echo "Record: function count, unsupported instructions, unresolved branches in $WORK/report/."
