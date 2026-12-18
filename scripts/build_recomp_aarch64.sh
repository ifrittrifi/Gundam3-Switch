#!/usr/bin/env bash
# Compile the recompiled game code to AArch64 objects with clang against the devkitA64 sysroot,
# then archive them with devkitA64's ar. gcc cannot be used: the generated code needs __builtin_assume.
# Run inside the devkitpro/devkita64 image (needs apt-get for clang).
# Usage: build_recomp_aarch64.sh <recomp_archive.tar.xz> <simde_dir> <out_dir>
set -euo pipefail
ARCHIVE="$(readlink -f "$1")"; SIMDE="$(readlink -f "$2")"; OUT="$(readlink -m "$3")"
export DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
GCC="$DEVKITPRO/devkitA64/bin/aarch64-none-elf-g++"
AR="$DEVKITPRO/devkitA64/bin/aarch64-none-elf-ar"
command -v clang++ >/dev/null || { apt-get update -qq && apt-get install -y -qq clang >/dev/null; }

mkdir -p "$OUT/src" "$OUT/obj"
tar -C "$OUT/src" -xJf "$ARCHIVE"

# Use the exact system include dirs gcc uses, so clang sees the same libstdc++/newlib headers.
INC=()
while read -r d; do INC+=(-isystem "$d"); done < <("$GCC" -E -x c++ - -v </dev/null 2>&1 | sed -n '/#include <...> search starts here:/,/End of search list./p' | grep '^ ' | sed 's/^ //')
SYSROOT="$DEVKITPRO/devkitA64/aarch64-none-elf"
FLAGS=(--target=aarch64-none-elf --sysroot="$SYSROOT" -std=c++20 -O1 -w -mcpu=cortex-a57+crypto -fPIE -ffunction-sections
       -D__SWITCH__ -D_GNU_SOURCE "${INC[@]}" -I"$OUT/src" -I"$SIMDE")
echo "include dirs: ${INC[*]}"

cd "$OUT/src"
ls ppc_recomp.*.cpp ppc_func_mapping.cpp | xargs -P"$(nproc)" -I{} sh -c 'clang++ "$@" -c {} -o ../obj/{}.o' _ "${FLAGS[@]}"
rm -f "$OUT/libgundam3_recomp.a"
"$AR" rcs "$OUT/libgundam3_recomp.a" "$OUT"/obj/*.o
ls -l "$OUT/libgundam3_recomp.a"
