"""Level pack tools for the Dark Squadron prototype (additions are built into a
copy; the original files are only read).
  pack format : N Adler-32 (LE), one per 32768-byte block of the zlib stream, then the stream
  level file  : u32 data start, then 20-byte section entries (name, offset, size, 0, x)
"""
import struct, zlib, os, sys
ALIGN = 128

def read_dir(path):
    rows = []
    lines = open(path, 'rb').read().decode('latin1').split('\r\n')
    head = lines[0]
    for ln in lines[1:]:
        p = ln.split()
        if len(p) >= 5:
            rows.append([p[0], int(p[1]), int(p[2]), int(p[3]), int(p[4])])
    return head, rows

def unpack_entry(raw):
    # header length = 4 * number of 32768-byte blocks of the stream
    for nb in range(1, 4096):
        if (len(raw) - 4 * nb + 32767) // 32768 == nb:
            break
    return zlib.decompress(raw[4 * nb:])

def pack_entry(data):
    z = zlib.compress(data, 9)
    nb = (len(z) + 32767) // 32768
    hdr = b''.join(struct.pack('<I', zlib.adler32(z[k * 32768:(k + 1) * 32768]) & 0xffffffff) for k in range(nb))
    return hdr + z

def rebuild_pack(src_dir, src_dat, dst_dir, dst_dat, replace):
    """replace: {entry name: new uncompressed bytes}. Layout is rebuilt in the same order."""
    head, rows = read_dir(src_dir)
    src = open(src_dat, 'rb')
    out = bytearray(b'\0' * ALIGN)
    new_rows = []
    for name, off, ln, attr, depth in rows:
        if attr == 128:
            new_rows.append([name, None, None, attr, depth]); continue
        src.seek(off); raw = src.read(ln)
        if name in replace:
            raw = pack_entry(replace[name])
        while len(out) % ALIGN: out.append(0)
        new_rows.append([name, len(out), len(raw), attr, depth])
        out += raw
    while len(out) % ALIGN: out.append(0)
    # folders: offset of the first child, span up to the next folder (or the end)
    for i, r in enumerate(new_rows):
        if r[3] == 128:
            j = i + 1
            while j < len(new_rows) and new_rows[j][3] != 128: j += 1
            first = new_rows[i + 1][1]
            end = new_rows[j][1] if j < len(new_rows) and new_rows[j][1] is not None else None
            if end is None:
                # next row is a folder: its offset is its own first child
                end = new_rows[j + 1][1] if j + 1 < len(new_rows) else len(out)
            r[1] = first; r[2] = end - first
    text = head + '\r\n' + ''.join('%-64s %d\t%d\t%d\t%d\r\n' % (n, o, l, a, d) for n, o, l, a, d in new_rows)
    # binary directory at the end of the .dat: 160-byte entries
    #   u64 offset, u64 length, u64 -1, u32 attrib, u32 bytes of (folder + children) entries, name[128]
    table = bytearray()
    for i, (n, o, l, a, d) in enumerate(new_rows):
        span = 0
        if a == 128:
            j = i + 1
            while j < len(new_rows) and new_rows[j][3] != 128: j += 1
            span = (j - i) * 160
        nm = n.split('/')[-1].encode('latin1')
        table += struct.pack('<QQqII', o, l, -1, a, span) + nm + b'\0' * (128 - len(nm))
    struct.pack_into('<QQ', out, 0, len(out), len(table))
    out += table
    open(dst_dat, 'wb').write(out)
    open(dst_dir, 'wb').write(text.encode('latin1'))
    return new_rows

# ---- level file ----
def lv_sections(d):
    ds = struct.unpack_from('<I', d, 0)[0]
    out = []; p = 4
    while True:
        name_off, off, size, z, nxt = struct.unpack_from('<IIIII', d, p)
        if name_off == 0: break
        e = d.index(b'\0', name_off)
        out.append([d[name_off:e].decode('latin1'), off, size, p])
        p += 20
    return ds, out

def lv_replace(d, new):
    """new: {section name: bytes}. Sections keep their order; offsets are recomputed (aliases kept)."""
    ds, secs = lv_sections(d)
    head = bytearray(d[:ds])
    body = bytearray()
    moved = {}
    for name, off, size, ent in secs:
        blob = new.get(name, d[ds + off:ds + off + size])
        key = (off, size)
        if size > 0 and key in moved and name not in new:
            noff = moved[key]          # two names for the same bytes (h16 / streamInfo)
        else:
            while len(body) % ALIGN: body.append(0)
            noff = len(body); body += blob
            if size > 0: moved[key] = noff
        struct.pack_into('<II', head, ent + 4, noff, len(blob))
    while len(body) % ALIGN: body.append(0)
    return bytes(head) + bytes(body)

def lv_build(sections):
    """sections: list of (name, bytes) or (name, None, alias_name) for a second
    name of an earlier section's bytes. Builds a level file from scratch: u32
    start of data, 20-byte entries {name offset, offset, size, 0, offset of the
    closing entry}, a closing entry {0, 0, 0, 0, start of names}, the names,
    then every section aligned on 128 bytes.
    (name, bytes, n) is a folder that holds the next n sections, given as
    aliases: its fourth field is 128, its fifth its own end, which is also the
    fifth field of what it holds. The ground is one: `h16`, with `streamInfo`."""
    n = len(sections)
    term = 4 + 20 * n
    names_at = term + 20
    names = bytearray(); name_off = []
    for s in sections:
        name_off.append(names_at + len(names)); names += s[0].encode('latin1') + b'\0'
    ds = (names_at + len(names) + 1 + 31) // 32 * 32
    head = bytearray(ds)
    body = bytearray(); where = {}
    inside, folder_end = 0, term
    for i, s in enumerate(sections):
        if len(s) > 2 and s[1] is None:
            off, size = where[s[2]]
        else:
            while len(body) % ALIGN: body.append(0)
            off, size = len(body), len(s[1]); body += s[1]
        where[s[0]] = (off, size)
        kind, end = 0, term
        if inside:
            inside -= 1; end = folder_end
        elif len(s) > 2 and s[1] is not None:
            inside = s[2]; kind = 128; end = folder_end = 4 + 20 * (i + 1 + s[2])
        struct.pack_into('<5I', head, 4 + 20 * i, name_off[i], off, size, kind, end)
    struct.pack_into('<5I', head, term, 0, 0, 0, 0, names_at)
    head[names_at:names_at + len(names)] = names
    struct.pack_into('<I', head, 0, ds)
    while len(body) % ALIGN: body.append(0)
    return bytes(head) + bytes(body)

def lv_split(d):
    """The sections of a level file, in order: [(name, bytes)] (aliases come out as copies)."""
    ds, secs = lv_sections(d)
    return [(name, d[ds + off:ds + off + size]) for name, off, size, ent in secs]

def patch_resdir(data_dat, src_data_dir, records):
    """records: {'prototype01.08': level bytes}. Rewrites, in a copy of data.dat,
    the resource directory records (unpacked size, packed size, Adler-32)."""
    h2, r2 = read_dir(src_data_dir)
    roff, rlen = [(o, l) for n_, o, l, a, d_ in r2 if n_ == 'resDir'][0]
    g = open(data_dat, 'r+b'); g.seek(roff); r = bytearray(g.read(rlen))
    for name, lv in records.items():
        i = r.find(name.encode('latin1') + b'\0')
        if i < 0: raise SystemExit('no resDir record for ' + name)
        packed = len(zlib.compress(lv, 9))
        struct.pack_into('<3I', r, i + 64, len(lv), 0x80000000 | packed, zlib.adler32(lv) & 0xffffffff)
    g.seek(roff); g.write(r); g.close()
