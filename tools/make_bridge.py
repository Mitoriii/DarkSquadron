#!/usr/bin/env python3
"""make_bridge.py READLOG DATA OUT : pack the data of the Imperial bridge into menu/bridge.pak.

DATA is the data folder of the build the bridge comes from (its levels merged into
lvlPack00), READLOG what RECOMP_READLOG=<file> wrote while every mission, list of craft and
description of the bridge was looked at. Only the blocks that were read are kept. src/ds_bridge.c unpacks it (the format is described there). The result is game data:
it does not belong in the repository."""
import os, re, struct, sys, zlib

log, data, out = sys.argv[1:4]
PAGE, GAP, MOST = 4096, 65536, 8 << 20
WHOLE = 1 << 20                         # smaller files are kept whole
spans = {}
for ln in open(log, encoding='utf-8', errors='replace'):
    off, n, name = ln.rstrip('\n').split(' ', 2)
    m = re.search(r'\\data\\([^\\]+)$', name)
    if m:
        spans.setdefault(m.group(1), set()).add((int(off) // PAGE * PAGE, -(-(int(off) + int(n)) // PAGE) * PAGE))
for name in ('data.dir', 'lvlPack00.dir', 'bootData.dir'):
    spans.setdefault(name, set())
blob, total = b'DSBRIDG1' + struct.pack('<I', len(spans)), 0
for name in sorted(spans):
    path = os.path.join(data, name)
    size = os.path.getsize(path)
    blocks = []
    for a, b in sorted(spans[name]) if size > WHOLE else [(0, size)]:
        b = min(b, size)
        if blocks and a <= blocks[-1][1] + GAP:
            blocks[-1][1] = max(b, blocks[-1][1])
        else:
            blocks.append([a, b])
    blocks = [(x, min(x + MOST, b)) for a, b in blocks for x in range(a, b, MOST)]
    blob += name.encode().ljust(64, b'\0') + struct.pack('<QQ', size, len(blocks))
    with open(path, 'rb') as f:
        for a, b in blocks:
            f.seek(a)
            raw = f.read(b - a)
            z = zlib.compress(raw, 9)
            blob += struct.pack('<QQQ', a, len(raw), len(z)) + z
            total += len(raw)
    print('%-28s %11d bytes, %4d blocks, %9d kept' % (name, size, len(blocks), sum(b - a for a, b in blocks)))
open(out, 'wb').write(blob)
print('%s: %.1f MB (%.1f MB unpacked)' % (out, len(blob) / 1e6, total / 1e6))
