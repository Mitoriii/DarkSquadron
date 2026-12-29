"""Look inside the prototype's level data (read only).

  python leveldump.py list     DATA_DIR                     the entries of lvlPack00
  python leveldump.py sections DATA_DIR ENTRY               the sections of a level file
  python leveldump.py objects  DATA_DIR ENTRY [XBE]         the objects a level creates
  python leveldump.py record   DATA_DIR ENTRY SERIAL        one record, as hex and floats
  python leveldump.py names    DATA_DIR ENTRY [TABLE]       the name tables of a level
  python leveldump.py extract  DATA_DIR ENTRY FILE          the unpacked level file

DATA_DIR is the prototype's `data` folder. ENTRY is a name from `list`, such
as prototype01_lvl/04 (the sunset level). With the prototype's executable as
XBE, `objects` also gives each object's side and hit points: the offsets of
those two fields depend on the type of the object and are in a table of the
executable.
"""
import os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lvbuild

TYPE_TABLE, TYPE_SIZE = 0x669F04, 0x3C      # per type: +0 offset of the team field, +0x1C of the condition block
TEAMS = {0: 'Imperial', 1: 'Rebel', 2: 'neutral'}
FLOCK = 166


def level(data, entry):
    head, rows = lvbuild.read_dir(os.path.join(data, 'lvlPack00.dir'))
    with open(os.path.join(data, 'lvlPack00.dat'), 'rb') as pack:
        for name, off, length, attr, depth in rows:
            if name == entry and attr != 128:
                pack.seek(off)
                return lvbuild.unpack_entry(pack.read(length))
    raise SystemExit('lvlPack00 has no entry ' + entry)


def name_tables(dbg):
    """Eight tables of names: 0 objects (by serial number; entry 0 is
    "<Nothing>"), 1 conditions, 2 events and flags, 4 counters, 6 music,
    7 speech."""
    tables = []
    for i in range(8):
        count, off = struct.unpack_from('<2I', dbg, 8 * i)
        names = []
        if count and off + 4 * count <= len(dbg):
            for k in range(count):
                s = off + struct.unpack_from('<I', dbg, off + 4 * k)[0]
                names.append(dbg[s:dbg.index(b'\0', s)].decode('latin1') if s < len(dbg) else '?')
        tables.append(names)
    return tables


def records(dat):
    """(offset, created at level start?) of every record, by serial number."""
    n_obj, rel = struct.unpack_from('<2I', dat, 4)
    n_named, absolute = struct.unpack_from('<2I', dat, 0x6C)
    created = set(rel + r for r in struct.unpack_from('<%di' % n_obj, dat, rel))
    named = struct.unpack_from('<%dI' % n_named, dat, absolute)
    out = {}
    for p in sorted(created | set(q for q in named if q)):
        if p + 12 <= len(dat):
            out.setdefault(struct.unpack_from('<I', dat, p + 4)[0], (p, p in created))
    return out


class Xbe:
    def __init__(self, path):
        self.d = open(path, 'rb').read()
        base = struct.unpack_from('<I', self.d, 0x104)[0]
        count = struct.unpack_from('<I', self.d, 0x11C)[0]
        table = struct.unpack_from('<I', self.d, 0x120)[0] - base
        self.sections = [struct.unpack_from('<5I', self.d, table + i * 0x38)[1:] for i in range(count)]

    def u16(self, va):
        for start, vsize, raw, rsize in self.sections:
            if start <= va < start + rsize:
                return struct.unpack_from('<H', self.d, raw + va - start)[0]
        return 0


def main(argv):
    if len(argv) < 3:
        raise SystemExit(__doc__)
    what, data = argv[1], argv[2]
    if what == 'list':
        head, rows = lvbuild.read_dir(os.path.join(data, 'lvlPack00.dir'))
        for name, off, length, attr, depth in rows:
            print('%-40s %s' % (name, 'folder' if attr == 128 else '%9d bytes packed' % length))
        return
    if len(argv) < 4:
        raise SystemExit(__doc__)
    lv = level(data, argv[3])
    if what == 'extract':
        with open(argv[4], 'wb') as f:
            f.write(lv)
        print('%d bytes' % len(lv))
        return
    sections = lvbuild.lv_split(lv)
    if what == 'sections':
        for name, body in sections:
            print('%-28s %9d bytes' % (name, len(body)))
        return
    sec = dict(sections)
    tables = name_tables(sec['dbg']) if sec.get('dbg') else [[]] * 8
    if what == 'names':
        for i, names in enumerate(tables):
            if len(argv) > 4 and int(argv[4]) != i:
                continue
            print('--- table %d: %d names' % (i, len(names)))
            for k, n in enumerate(names[:None if len(argv) > 4 else 60]):
                print('  %4d %s' % (k, n))
        return
    dat = sec['dat']
    recs = records(dat)

    def name(serial):
        return tables[0][serial] if 0 <= serial < len(tables[0]) else '?'

    if what == 'record':
        serial = int(argv[4])
        p, made = recs[serial]
        kind, x, size = struct.unpack_from('<H2xII', dat, p)
        print('serial %d "%s": type %d, %d bytes at 0x%X of dat%s' % (serial, name(serial), kind, size, p, '' if made else ' (not created at level start)'))
        for i in range(0, size - size % 4, 4):
            u = struct.unpack_from('<I', dat, p + i)[0]
            f = struct.unpack_from('<f', dat, p + i)[0]
            if i % 32 == 0:
                sys.stdout.write('\n  +%03X ' % i)
            sys.stdout.write(' %10s' % (('%g' % f) if 1e-3 < abs(f) < 1e6 else '%X' % u))
        print()
        return
    if what == 'objects':
        xbe = Xbe(argv[4]) if len(argv) > 4 else None
        print('serial type      x        y        z   wait  %sname' % ('side        hp   ' if xbe else ''))

        def side_hp(p):
            kind, x, size = struct.unpack_from('<H2xII', dat, p)
            team_at = xbe.u16(TYPE_TABLE + kind * TYPE_SIZE)
            block = xbe.u16(TYPE_TABLE + 0x1C + kind * TYPE_SIZE)
            team = struct.unpack_from('<I', dat, p + team_at)[0] if 0 < team_at and team_at + 4 <= size else None
            hp = struct.unpack_from('<i', dat, p + block + 0x10)[0] if 0 < block and block + 0x14 <= size else None
            return TEAMS.get(team, '-'), hp

        for serial in sorted(recs):
            p, made = recs[serial]
            if not made:
                continue
            kind, x, size = struct.unpack_from('<H2xII', dat, p)
            pos = struct.unpack_from('<3f', dat, p + 0x10) if size >= 0x1C else (0, 0, 0)
            extra = ''
            note = ''
            if xbe:
                team, hp = side_hp(p)
                if kind == FLOCK and size >= 0xCC:
                    # a flock: its members are copies of another record
                    source, count = struct.unpack_from('<2I', dat, p + 0xC4)
                    if source in recs:
                        team = side_hp(recs[source][0])[0]
                    note = '  (%d of record %d)' % (count, source)
                extra = '%-8s %5s   ' % (team, hp if hp is not None else '-')
            wait = struct.unpack_from('<I', dat, p + 0x5C)[0] if size >= 0x60 else 0
            print('%5d %4d %8.0f %8.0f %8.0f   %-4s  %s%s' % (serial, kind, pos[0], pos[1], pos[2], 'yes' if wait == 1 else '', extra, name(serial) + note))
        return
    raise SystemExit(__doc__)


if __name__ == '__main__':
    main(sys.argv)
