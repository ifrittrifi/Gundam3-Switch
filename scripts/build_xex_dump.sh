#!/usr/bin/env bash
# Build tools/xex_dump.cpp against a built XenonRecomp tree. Usage: build_xex_dump.sh <XenonRecomp dir> <out exe>
set -euo pipefail
XR="${1:?XenonRecomp dir}"; OUT="${2:?output exe}"
clang++ -std=c++20 -O1 "$(dirname "$0")/../tools/xex_dump.cpp" -o "$OUT" \
  -I"$XR/XenonUtils" -I"$XR/thirdparty/fmt/include" -I"$XR/thirdparty/tiny-AES-c" -I"$XR/thirdparty/xxHash" \
  "$XR/build/XenonUtils/libXenonUtils.a" $(find "$XR/build/thirdparty" -name '*.a' | tr '\n' ' ')
