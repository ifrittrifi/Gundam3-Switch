#!/usr/bin/env bash
# Compile the recompiled game code to AArch64 objects with clang against the devkitA64 sysroot,
# then archive them with devkitA64's ar. gcc cannot be used: the generated code needs __builtin_assume.
# Run inside the devkitpro/devkita64 image (needs apt-get for clang).
# INCREMENTAL=1 reuses objects in <out_dir>/obj whose source (+ flags + headers) hash is unchanged;
# otherwise obj/ is wiped and everything is compiled.
# Usage: build_recomp_aarch64.sh <recomp_archive.tar.xz> <simde_dir> <out_dir>
set -euo pipefail
ARCHIVE="$(readlink -f "$1")"; SIMDE="$(readlink -f "$2")"; OUT="$(readlink -m "$3")"
export DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
GCC="$DEVKITPRO/devkitA64/bin/aarch64-none-elf-g++"
AR="$DEVKITPRO/devkitA64/bin/aarch64-none-elf-ar"
command -v clang++ >/dev/null || { apt-get update -qq && apt-get install -y -qq clang >/dev/null; }
command -v python3 >/dev/null || { apt-get update -qq && apt-get install -y -qq python3 >/dev/null; }

INCREMENTAL="${INCREMENTAL:-0}"
mkdir -p "$OUT/src" "$OUT/obj"
if [ "$INCREMENTAL" != 1 ]; then rm -rf "$OUT/obj"; fi
mkdir -p "$OUT/obj"
tar -C "$OUT/src" -xJf "$ARCHIVE"
python3 "$(dirname "$(readlink -f "$0")")/patch_ppc_context.py" "$OUT/src"

# Use the system include dirs gcc uses (libstdc++, newlib) so clang sees the same headers. gcc's own compiler
# header dirs (.../gcc/aarch64-none-elf/<ver>/include, include-fixed: arm_acle.h, arm_neon.h) are skipped: they
# use gcc builtins and break clang, which has its own.
INC=()
while read -r d; do INC+=(-isystem "$d"); done < <("$GCC" -E -x c++ - -v </dev/null 2>&1 | sed -n '/#include <...> search starts here:/,/End of search list./p' | grep '^ ' | sed 's/^ //' | grep -vE '/gcc/aarch64-none-elf/[0-9.]+/include(-fixed)?$')
SYSROOT="$DEVKITPRO/devkitA64/aarch64-none-elf"
FLAGS=(--target=aarch64-none-elf --sysroot="$SYSROOT" -std=c++20 -O1 -w -mcpu=cortex-a57+crypto -fPIE -ffunction-sections
       -D__SWITCH__ -D_GNU_SOURCE "${INC[@]}" -I"$OUT/src" -I"$SIMDE")
echo "include dirs: ${INC[*]}"

cd "$OUT/src"
# Hash of everything besides the .cpp itself that can change its object: compiler, flags, generated headers.
CTX_HASH=$( { clang++ --version; printf '%s\n' "${FLAGS[@]}"; cat ./*.h; } | sha256sum | cut -d' ' -f1)
export OUT INCREMENTAL CTX_HASH
export FLAGS_STR="${FLAGS[*]}"

compile_one() {
  f="$1"
  h=$( { echo "$CTX_HASH"; cat "$f"; } | sha256sum | cut -d' ' -f1)
  if [ "$INCREMENTAL" = 1 ] && [ -f "../obj/$f.o" ] && [ "$(cat "../obj/$f.sha" 2>/dev/null)" = "$h" ]; then
    echo "reused   $f"; return 0
  fi
  # shellcheck disable=SC2086
  clang++ $FLAGS_STR -c "$f" -o "../obj/$f.o" && echo "$h" > "../obj/$f.sha" && echo "compiled $f"
}
export -f compile_one

# compile one file first so a systematic problem shows up fast
compile_one ppc_recomp.11.cpp | tee "$OUT/compile.log"
ls ppc_recomp.*.cpp ppc_func_mapping.cpp | grep -vx ppc_recomp.11.cpp | xargs -P"$(nproc)" -I{} bash -c 'compile_one {}' | tee -a "$OUT/compile.log"
echo "summary: compiled $(grep -c '^compiled' "$OUT/compile.log") reused $(grep -c '^reused' "$OUT/compile.log") "

rm -f "$OUT/libgundam3_recomp.a"
"$AR" rcs "$OUT/libgundam3_recomp.a" $(ls ppc_recomp.*.cpp ppc_func_mapping.cpp | sed 's#^#../obj/#; s#$#.o#')
ls -l "$OUT/libgundam3_recomp.a"
