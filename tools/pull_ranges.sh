#!/bin/sh
# Run on the phone (Termux) or any shell next to the real game files.
# Usage: pull_ranges.sh <game dir> <ranges.txt> <out.tar.gz>
# ranges.txt lines: <path relative to game dir> <offset> <length>   (bytes)
SRC="$1"; RANGES="$2"; OUT="$3"
T=$(mktemp -d)
while read -r rel off len; do
  [ -z "$rel" ] && continue
  dd if="$SRC/$rel" of="$T/$(echo "$rel" | tr '/' '@')__${off}__${len}.bin" bs=1M iflag=skip_bytes,count_bytes skip="$off" count="$len" 2>/dev/null
done < "$RANGES"
tar -C "$T" -czf "$OUT" . && ls -lh "$OUT"
rm -rf "$T"
