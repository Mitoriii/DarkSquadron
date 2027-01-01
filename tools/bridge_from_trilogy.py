#!/usr/bin/env python3
"""bridge_from_trilogy.py TRILOGY OUT : make menu/bridge.pak, the data of the Imperial
bridge (src/ds_bridge.c), from the player's own copy of the "Trilogy" build.

TRILOGY is the folder that holds bData.pool, gTexPool.cData and the lvlPackNN files, or
the folder above it. Nothing in it is changed.

The bridge reads 25 MB of those files. tools/bridge_blocks.json says which: names, places
and lengths, and the SHA-256 of what has to be found there (no data). The executable only
opens lvlPack00, so the levels the bridge came from are first put together in one pack, in
memory, the way they were when the places were noted (tools/make_bridge.py)."""
import hashlib, json, os, struct, sys, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import lvbuild

PACKS = ('lvlPack01', 'lvlPack05')      # frontend and hangarImperial; the Vader missions
ALSO = {'lvlPack02.dat': 23181888, 'lvlPack02.dir': 7668}      # not for the bridge: the soldiers of Ground Assault (ground_level.py)


class NotTrilogy(ValueError):
    """The folder is not a complete copy of the build. str() is for the player."""


def recipe():
    with open(os.path.join(HERE, 'bridge_blocks.json'), encoding='utf-8') as f:
        return json.load(f)


def find(folder, r=None):
    """The data folder of the build: `folder` itself or its `data`. Looks at names and sizes only."""
    r = r or recipe()
    need = {f['name']: f['size'] for f in r['files'] if not f['name'].startswith('lvlPack00')}
    need.update((p + e, None) for p in PACKS for e in ('.dat', '.dir'))
    need.update(ALSO)
    best = None
    for d in (folder, os.path.join(folder, 'data')):
        missing = [n for n in sorted(need) if not os.path.isfile(os.path.join(d, n))]
        if not missing:
            for n in sorted(need):
                if need[n] and os.path.getsize(os.path.join(d, n)) != need[n]:
                    raise NotTrilogy('%s is not the one of the Trilogy build (another version, or an incomplete copy).' % n)
            return d
        if best is None or len(missing) < len(best):
            best = missing
    raise NotTrilogy('This is not the Trilogy data folder: %s is missing.' % best[0]
                     if len(best) < len(need) - 2 else 'This is not the Trilogy data folder: no bData.pool, gTexPool.cData and lvlPack files in it.')


def merged_pack(data, levels):
    """(lvlPack00.dir, lvlPack00.dat) holding `levels`, in the order of the packs they come from."""
    head, rows, blobs = None, [], {}
    for p in PACKS:
        head, rr = lvbuild.read_dir(os.path.join(data, p + '.dir'))
        with open(os.path.join(data, p + '.dat'), 'rb') as f:
            for n, o, l, a, d in rr:
                if n.split('/')[0][:-4] in levels:
                    rows.append([n, None, None, a, d])
                    if a != 128:
                        f.seek(o); blobs[n] = f.read(l)
    align = lvbuild.ALIGN
    out = bytearray(align)
    for r in rows:
        if r[3] != 128:
            out += bytes(-len(out) % align)
            r[1], r[2] = len(out), len(blobs[r[0]])
            out += blobs[r[0]]
    out += bytes(-len(out) % align)
    table = bytearray()
    for i, r in enumerate(rows):
        span = 0
        if r[3] == 128:                 # a folder: from its first child to the next folder's
            j = i + 1
            while j < len(rows) and rows[j][3] != 128:
                j += 1
            r[1] = rows[i + 1][1]
            r[2] = (rows[j + 1][1] if j < len(rows) else len(out)) - r[1]
            span = (j - i) * 160
        table += struct.pack('<QQqII', r[1], r[2], -1, r[3], span) + r[0].split('/')[-1].encode('latin1').ljust(128, b'\0')
    struct.pack_into('<QQ', out, 0, len(out), len(table))
    text = head + '\r\n' + ''.join('%-64s %d\t%d\t%d\t%d\r\n' % tuple(r) for r in rows)
    return text.encode('latin1'), bytes(out + table)


def make(folder, out, say=print):
    r = recipe()
    data = find(folder, r)
    made = {}
    try:
        made['lvlPack00.dir'], made['lvlPack00.dat'] = merged_pack(data, set(r['levels']))
    except (IndexError, TypeError, struct.error):
        raise NotTrilogy('lvlPack01 and lvlPack05 are not those of the Trilogy build (another version, or damaged files).')
    blob = [b'DSBRIDG1' + struct.pack('<I', len(r['files']))]
    for f in r['files']:
        name, h = f['name'], hashlib.sha256()
        blob.append(name.encode().ljust(64, b'\0') + struct.pack('<QQ', f['size'], len(f['blocks'])))
        whole = made.get(name)
        src = None if whole is not None else open(os.path.join(data, name), 'rb')
        try:
            for a, n in f['blocks']:
                if src:
                    src.seek(a); raw = src.read(n)
                else:
                    raw = whole[a:a + n]
                h.update(raw)
                z = zlib.compress(raw, 9)
                blob += [struct.pack('<QQQ', a, len(raw), len(z)), z]
        finally:
            if src:
                src.close()
        if h.hexdigest() != f['sha256']:
            raise NotTrilogy('%s is not the one of the Trilogy build (another version, or a damaged file).'
                             % (name if src else 'lvlPack01 or lvlPack05'))
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    with open(out + '.part', 'wb') as f:
        f.write(b''.join(blob))
    os.replace(out + '.part', out)
    say('bridge: %.1f MB written to %s' % (os.path.getsize(out) / 1e6, out))


if __name__ == '__main__':
    try:
        make(sys.argv[1], sys.argv[2])
    except NotTrilogy as e:
        raise SystemExit(str(e))
