#!/usr/bin/env python3
"""Apply chunks made by pull_ranges.sh onto a (sparse) copy of the game folder.
Usage: apply_ranges.py <chunks dir> <game dir>"""
import os, sys
src, game = sys.argv[1], sys.argv[2]
for n in sorted(os.listdir(src)):
    rel, off, _len = n[:-4].rsplit("__", 2)
    dst = os.path.join(game, rel.replace("@", "/"))
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    with open(os.path.join(src, n), "rb") as f, open(dst, "r+b" if os.path.exists(dst) else "w+b") as o:
        o.seek(int(off)); o.write(f.read())
    print("applied", n)
