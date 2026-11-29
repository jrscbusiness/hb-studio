#!/usr/bin/env python3
"""Resolve RVAs (module offsets from a HB Studio crash report) to symbol names using an MSVC linker /MAP file.

Usage: python tools/resolve_map.py HBStudio.map 0x3b4213 0xcb018 ...    (or RVAs, one per line, in a file given with @file)
Prints, for each RVA, the nearest preceding symbol of the map (the function that contains it) and its object file.
Names are MSVC-decorated (e.g. ?renderUiFrame@Engine@app@hb@@...): the part before the first '@' is the function.
"""
import re
import sys


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    path = argv[0]
    rvas = []
    for a in argv[1:]:
        if a.startswith("@"):
            for line in open(a[1:], encoding="utf-8"):
                line = line.split("#")[0].strip()
                rvas += [int(x, 16) for x in line.split()]
        else:
            rvas.append(int(a, 16))
    text = open(path, encoding="utf-8", errors="replace").read().splitlines()
    base = 0x140000000
    for line in text:
        m = re.search(r"Preferred load address is\s+([0-9a-fA-F]+)", line)
        if m:
            base = int(m.group(1), 16)
            break
    syms = []
    # " 0001:00001040       ?name@@YAXXZ               0000000140002040 f   foo.obj"
    pat = re.compile(r"^\s*[0-9a-fA-F]{4}:[0-9a-fA-F]{8}\s+(\S+)\s+([0-9a-fA-F]{8,16})\s+(f\s+i?\s*|\s+)?(\S+)?\s*$")
    for line in text:
        m = pat.match(line)
        if not m:
            continue
        addr = int(m.group(2), 16)
        if addr < base:
            continue
        syms.append((addr - base, m.group(1), (m.group(4) or "").strip()))
    syms.sort()
    print(f"map: {len(syms)} symbols, preferred base 0x{base:x}")
    import bisect
    keys = [s[0] for s in syms]
    for r in rvas:
        i = bisect.bisect_right(keys, r) - 1
        if i < 0:
            print(f"0x{r:x}: (before first symbol)")
            continue
        rva, name, obj = syms[i]
        print(f"0x{r:x}: {name}  +0x{r - rva:x}  [{obj}]")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
