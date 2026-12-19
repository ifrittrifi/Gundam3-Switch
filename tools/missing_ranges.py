#!/usr/bin/env python3
"""List byte ranges the game read (from a GUNDAM3_TRACE_IO log) that are still all zero in the sparse game copy.
Usage: missing_ranges.py <game dir> <run.log> [slack bytes]  -> lines "<rel path> <offset> <length>" (merged), for tools/pull_ranges.sh"""
import re, sys, os, glob
game, log = sys.argv[1], sys.argv[2]
slack = int(sys.argv[3]) if len(sys.argv) > 3 else 65536
files = {os.path.basename(p): os.path.relpath(p, game) for p in glob.glob(game + "/**/*", recursive=True) if os.path.isfile(p)}
reads = {}
for m in re.finditer(r"\[io\] read (\S+) off=(\d+) len=(\d+)", open(log, errors="replace").read()):
    reads.setdefault(m.group(1), set()).add((int(m.group(2)), int(m.group(3))))
out = []
for name, rs in reads.items():
    path = os.path.join(game, files[name])
    miss = []
    with open(path, "rb") as f:
        for off, ln in sorted(rs):
            f.seek(off); d = f.read(ln)
            if ln and not any(d): miss.append((off, off + ln))
    miss.sort(); merged = []
    for a, b in miss:
        if merged and a <= merged[-1][1] + slack: merged[-1][1] = max(merged[-1][1], b)
        else: merged.append([a, b])
    out += [(files[name], a, b - a) for a, b in merged]
for rel, a, l in out: print(rel, a, l)
print("total MB:", round(sum(l for _, _, l in out) / 1e6, 1), file=sys.stderr)
