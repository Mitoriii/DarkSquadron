"""Build the campaign's level pack from the prototype's own data.

  python build_levels.py DATA_DIR OUT_DIR

DATA_DIR is the prototype's `data` folder (read only). OUT_DIR receives:

  lvlPack00.dat, lvlPack00.dir   the level pack, with one level replaced
  data.dat.patch                 the bytes of data.dat that go with it

The prototype ships a space battle that it never loads in single player
(level prototype_online03, made for the two-player mode) and an empty space
level for the shuttle (prototype01, part 08). This puts the battle in place of
the empty level, so the single-player game runs it:

  - models and textures of the battle, plus the shuttle's own;
  - the battle's objects, paths and names;
  - the light and "space mode" settings of the shuttle level, with its fog
    pushed out of the way (it is set for an empty level: anything further
    than 1,300 units was drawn as a plain light blue shape);
  - the Rebel ships switched on (they wait for a script the prototype never
    runs), and six spare flights of fighters for the missions to bring on.

Nothing here is new game data: every byte comes from the files in DATA_DIR.
data.dat holds a directory of level sizes; data.dat.patch lists the bytes of
it that change, as lines of "offset original new" in hex. The game executable
applies it to its own copy of data.dat when it starts.
"""
import hashlib, os, struct, sys, zlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lvbuild, ground_level

SPACE_ENTRY = 'prototype01_lvl/08'      # the level file that is replaced
SPACE_RECORD = 'prototype01.08'         # its record in data.dat's directory
WAKE = (7, 11, 41, 57, 26, 35, 13, 14, 15, 17, 39)     # serial numbers of the records switched on
CITY_ENTRY = 'prototype01_lvl/01'       # the city level, whose freighters change model
CITY_RECORD = 'prototype01.01'
SPARE_FLOCKS = [7] * 6                  # copies of record 7 (the A-wing flight), left waiting


FALCON = b'millenniumfalcon_wm\0'       # model names in the freighters' records
CORVETTE = b'blockaderunnergold\0\0'
CORVETTE_RECORD = 35                    # one of the battle's corvettes
CONVOY = (715, 716, 717)                # the freighters that become corvettes
ESCORT = 709                            # the city's first X-wing, copied for the convoy's escort
ESCORTS = 6
DATA = []                               # the data folder, set by main


def add_records(dat, copies):
    """A `dat` section with copies of some of its records added, each
    switched off (its "wait" switch, +0x5C, set). Returns it and the serial
    number of the first copy. See space_level for the two tables."""
    dat = bytearray(dat)
    n_obj, rel = struct.unpack_from('<2I', dat, 4)
    n_named, absolute = struct.unpack_from('<2I', dat, 0x6C)
    objects = [rel + r for r in struct.unpack_from('<%di' % n_obj, dat, rel)]
    named = list(struct.unpack_from('<%dI' % n_named, dat, absolute))
    by_serial = {struct.unpack_from('<I', dat, p + 4)[0]: p for p in objects}
    while len(dat) % 4:
        dat.append(0)
    first = n_named + 1
    for i, source in enumerate(copies):
        p = by_serial[source]
        size = struct.unpack_from('<I', dat, p + 8)[0]
        record = bytearray(dat[p:p + size])
        struct.pack_into('<I', record, 4, first + i)
        struct.pack_into('<I', record, 0x5C, 1)
        objects.append(len(dat))
        named.append(len(dat))
        dat += record
        while len(dat) % 4:
            dat.append(0)
    new_rel = len(dat)
    dat += struct.pack('<%di' % len(objects), *[q - new_rel for q in objects])
    new_abs = len(dat)
    dat += struct.pack('<%dI' % len(named), *named)
    struct.pack_into('<2I', dat, 0x04, len(objects), new_rel)
    struct.pack_into('<2I', dat, 0x6C, len(named), new_abs)
    return dat, first


def texture_pool(sections):
    tpi = [b for n, b in sections if n.endswith('_tpi')][0]
    tpd = [b for n, b in sections if n.endswith('_tpd')][0]
    count = struct.unpack_from('<I', tpi, 4)[0]
    ents = [tpi[8 + 28 * i:36 + 28 * i] for i in range(count)]
    offs = [struct.unpack_from('<I', e, 20)[0] * 32 for e in ents] + [len(tpd)]
    return tpi[:4], [(e[:20], e[24:28], tpd[offs[i]:offs[i + 1]]) for i, e in enumerate(ents)]


def texture_pool_build(magic, textures):
    tpi = bytearray(magic + struct.pack('<I', len(textures)))
    tpd = bytearray()
    for key, flags, blob in textures:
        while len(tpd) % 32:
            tpd.append(0)
        tpi += key + struct.pack('<I', len(tpd) // 32) + flags
        tpd += blob
    return bytes(tpi), bytes(tpd)


def registry_set(reg, group, key, kind, value):
    """A registry section with the 4-byte value of `key` in `group` replaced.
    An entry is a type byte, the length of the name, the name, a zero, then
    the value on the next 4-byte boundary; a group starts with 0xFF."""
    g = reg.index(b'\xff' + bytes([len(group)]) + group.encode() + b'\0')
    k = reg.index(bytes([kind, len(key)]) + key.encode() + b'\0', g)
    at = (k + 2 + len(key) + 1 + 3) & ~3
    return reg[:at] + value + reg[at + 4:]


def space_registry(reg):
    """The shuttle level's settings, for a battle: its fog (light blue, from
    38 to 1,300 units) turned black and pushed beyond anything in the level."""
    reg = registry_set(reg, 'light/fog', 'color', 8, bytes(4))
    reg = registry_set(reg, 'light/fog', 'start', 7, struct.pack('<f', 60000.0))
    return registry_set(reg, 'light/fog', 'end', 7, struct.pack('<f', 120000.0))


def space_level(entry):
    """The level file of the space battle, as the campaign uses it."""
    battle_models = lvbuild.lv_split(entry('prototype_online03_lvl/00'))
    battle = dict(lvbuild.lv_split(entry('prototype_online03_lvl/01')))
    shuttle = lvbuild.lv_split(entry(SPACE_ENTRY))

    magic, textures = texture_pool(battle_models)
    have = set(key for key, flags, blob in textures)
    extra = [t for t in texture_pool(shuttle)[1] if t[0] not in have]
    tpi, tpd = texture_pool_build(magic, textures + extra)

    sections = [(n, b) for n, b in battle_models if n.endswith('_dref')]
    names = set(n for n, b in sections)
    sections += [(n, b) for n, b in shuttle if n.endswith('_dref') and n not in names]
    sections += [('tpool08_tpi', tpi), ('tpool08_tpd', tpd)]

    # The `dat` section has two tables of its records: the objects to create
    # (count at +4, at +8 the offset of a table of offsets relative to that
    # table), and everything that has a name (count at +0x6C, at +0x70 the
    # offset of a table of offsets from the start of `dat`, indexed by serial
    # number - 1). A new object goes at the end of both, with the next free
    # serial number. +0x5C of these records is their "wait" switch.
    dat = bytearray(battle['dat'])
    n_obj, rel = struct.unpack_from('<2I', dat, 4)
    n_named, absolute = struct.unpack_from('<2I', dat, 0x6C)
    objects = [rel + r for r in struct.unpack_from('<%di' % n_obj, dat, rel)]
    named = list(struct.unpack_from('<%dI' % n_named, dat, absolute))
    by_serial = {struct.unpack_from('<I', dat, p + 4)[0]: p for p in objects}
    for serial in WAKE:
        struct.pack_into('<I', dat, by_serial[serial] + 0x5C, 0)
    while len(dat) % 4:
        dat.append(0)
    first = n_named + 1
    for i, source in enumerate(SPARE_FLOCKS):
        p = by_serial[source]
        size = struct.unpack_from('<I', dat, p + 8)[0]
        record = bytearray(dat[p:p + size])
        struct.pack_into('<I', record, 4, first + i)
        struct.pack_into('<I', record, 0x5C, 1)
        objects.append(len(dat))
        named.append(len(dat))
        dat += record
        while len(dat) % 4:
            dat.append(0)
    new_rel = len(dat)
    dat += struct.pack('<%di' % len(objects), *[q - new_rel for q in objects])
    new_abs = len(dat)
    dat += struct.pack('<%dI' % len(named), *named)
    struct.pack_into('<2I', dat, 0x04, len(objects), new_rel)
    struct.pack_into('<2I', dat, 0x6C, len(named), new_abs)

    shuttle_d = dict(shuttle)
    for name in ('dat', 'dbg', 'spl', 'registry', 'veggrp', 'sprgrp'):
        # the registry (light, fog, 'Enable Space Mode') is the shuttle level's
        # own: the two-player level only carries a copy of the city's
        sections.append((name, bytes(dat) if name == 'dat' else space_registry(shuttle_d[name]) if name == 'registry' else battle.get(name, b'')))
    print('space battle: %d objects, %d named records, %d switched on, spare flights %d to %d, %d textures'
          % (len(objects), len(named), len(WAKE), first, first + len(SPARE_FLOCKS) - 1, len(textures) + len(extra)))
    return lvbuild.lv_build(sections)


def city_level(entry):
    """The city level with the Blockade Runner (the Rebel corvette of the
    space battle) in place of the Millennium Falcon that the prototype uses
    for its five freighters. The name of the model is in the record of each
    freighter; the model's key and its textures join those of the level.
    The first three, First Strike's convoy, become the battle's corvettes
    altogether (type 116): with their guns and the glow of their engines."""
    battle = lvbuild.lv_split(entry('prototype_online03_lvl/00'))
    corvette = dict(battle)['BlockadeRunnerGold_dref']
    ships = dict(lvbuild.lv_split(entry('prototype_online03_lvl/01')))['dat']
    n_named, absolute = struct.unpack_from('<2I', ships, 0x6C)
    at = struct.unpack_from('<%dI' % n_named, ships, absolute)[CORVETTE_RECORD - 1]
    kind, serial, size = struct.unpack_from('<3I', ships, at)
    if (kind, serial) != (116, CORVETTE_RECORD):
        raise SystemExit('the space battle has no corvette %d' % CORVETTE_RECORD)
    ship = ships[at:at + size]
    pool = open(os.path.join(DATA[0], 'bData.pool'), 'rb')
    count = struct.unpack('<I', pool.read(4))[0]
    pool.seek(12)
    index = pool.read(32 * count)
    for i in range(count):
        if index[32 * i:32 * i + 20] == corvette[:20]:
            pool.seek(struct.unpack_from('<I', index, 32 * i + 20)[0])
            model = zlib.decompress(pool.read(struct.unpack_from('<I', index, 32 * i + 24)[0]))
            break
    else:
        raise SystemExit('bData.pool has no Blockade Runner')
    sections = lvbuild.lv_split(entry(CITY_ENTRY))
    have = set(key for key, flags, blob in texture_pool(sections)[1])
    extra = [t for t in texture_pool(battle)[1] if t[0] in model and t[0] not in have]
    # the level's own textures stay exactly where they are; the new ones go at the end
    tpi = bytearray([b for n, b in sections if n.endswith('_tpi')][0])
    tpd = bytearray([b for n, b in sections if n.endswith('_tpd')][0])
    count = struct.unpack_from('<I', tpi, 4)[0]
    tpi = tpi[:8 + 28 * count]
    for key, flags, blob in extra:
        while len(tpd) % 128:
            tpd.append(0)
        tpi += key + struct.pack('<I', len(tpd) // 32) + flags
        tpd += blob
    struct.pack_into('<I', tpi, 4, count + len(extra))
    tpi, tpd = bytes(tpi), bytes(tpd)
    out = []
    for name, blob in sections:
        if name == 'dat':
            blob = bytearray(blob)
            n_named, absolute = struct.unpack_from('<2I', blob, 0x6C)
            renamed = 0
            for at in struct.unpack_from('<%dI' % n_named, blob, absolute):
                kind, serial, size = struct.unpack_from('<3I', blob, at)
                i = blob.find(FALCON, at, at + size) if kind == 127 else -1
                if i >= 0:
                    blob[i:i + len(FALCON)] = CORVETTE
                    renamed += 1
                    if serial in CONVOY:            # the place, the path and the pace stay the freighter's
                        new = bytearray(ship)
                        for lo, hi in ((0x04, 0x08), (0x10, 0x34), (0x90, 0xB4), (0xB4, 0xD0)):
                            new[lo:hi] = blob[at + lo:at + hi]
                        blob[at:at + len(new)] = new
            if renamed != 5:
                raise SystemExit('the city level has %d freighters, 5 expected' % renamed)
            blob, first = add_records(blob, [ESCORT] * ESCORTS)
            print('city: X-wings %d to %d added, switched off' % (first, first + ESCORTS - 1))
            blob = bytes(blob)
        elif name.endswith('_tpi'):
            blob = tpi
        elif name.endswith('_tpd'):
            blob = tpd
        # the ground: `h16` is a folder that holds `streamInfo`, the same bytes
        out.append((name, blob, 1) if name == 'h16' else (name, None, 'h16') if name == 'streamInfo' else (name, blob))
        if name == 'MillenniumFalcon_wm_dref':
            out.append(('BlockadeRunnerGold_dref', corvette))
    print('city: freighters use the Blockade Runner, %d textures added' % len(extra))
    return lvbuild.lv_build(out)


def resdir_patch(data_dir, data_dat, records):
    """Lines of "offset original new" for data.dat: the directory records
    (unpacked size, packed size, Adler-32) of the levels in `records`."""
    head, rows = lvbuild.read_dir(data_dir)
    at, length = [(o, l) for n, o, l, a, d in rows if n == 'resDir'][0]
    with open(data_dat, 'rb') as f:
        f.seek(at)
        old = f.read(length)
    lines = ['# data.dat: offset, original bytes, new bytes (hex). Written by tools/build_levels.py.']
    for name, level in records.items():
        i = old.find(name.encode('latin1') + b'\0')
        if i < 0:
            raise SystemExit('no directory record for ' + name)
        new = struct.pack('<3I', len(level), 0x80000000 | len(zlib.compress(level, 9)), zlib.adler32(level) & 0xFFFFFFFF)
        # the whole record, also the bytes that do not change: the player's copy may hold those of another version
        lines.append('%X %s %s' % (at + i + 64, old[i + 64:i + 76].hex(), new.hex()))
    return '\n'.join(lines) + '\n'


def main(data, out, trilogy=None):
    head, rows = lvbuild.read_dir(os.path.join(data, 'lvlPack00.dir'))
    pack = open(os.path.join(data, 'lvlPack00.dat'), 'rb')

    def entry(name):
        for n, off, length, attr, depth in rows:
            if n == name:
                pack.seek(off)
                return lvbuild.unpack_entry(pack.read(length))
        raise SystemExit('lvlPack00 has no entry %s: is this the 30 June 2004 prototype?' % name)

    DATA[:] = [data]
    level = space_level(entry)
    city = city_level(entry)
    os.makedirs(out, exist_ok=True)
    files, sizes = {SPACE_ENTRY: level, CITY_ENTRY: city}, {SPACE_RECORD: level, CITY_RECORD: city}
    street, pool = ground_level.ground_level(entry, data, trilogy, texture_pool)
    files[ground_level.GROUND_ENTRY] = sizes[ground_level.GROUND_RECORD] = street
    if pool:
        with open(os.path.join(out, 'bData.pool'), 'wb') as f:
            f.write(pool)
    lvbuild.rebuild_pack(os.path.join(data, 'lvlPack00.dir'), os.path.join(data, 'lvlPack00.dat'),
                         os.path.join(out, 'lvlPack00.dir'), os.path.join(out, 'lvlPack00.dat'), files)
    patch = resdir_patch(os.path.join(data, 'data.dir'), os.path.join(data, 'data.dat'), sizes)
    with open(os.path.join(out, 'data.dat.patch'), 'w', newline='\n') as f:
        f.write(patch)
    if not pool and os.path.exists(os.path.join(out, 'bData.pool')):       # of an earlier installation
        os.remove(os.path.join(out, 'bData.pool'))
    digest = hashlib.sha256()                       # Launch.bat copies the set again when this changes
    for name in ('lvlPack00.dat', 'lvlPack00.dir', 'data.dat.patch') + (('bData.pool',) if pool else ()):
        with open(os.path.join(out, name), 'rb') as f:
            digest.update(f.read())
    with open(os.path.join(out, 'levels.id'), 'w', newline='\n') as f:
        f.write(digest.hexdigest() + '\n')
    print('written to %s: lvlPack00.dat, lvlPack00.dir, data.dat.patch (%d change(s))' % (out, patch.count('\n') - 1))


if __name__ == '__main__':
    if len(sys.argv) not in (3, 4):
        raise SystemExit(__doc__)
    main(*sys.argv[1:])
