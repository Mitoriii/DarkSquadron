"""The AT-ST's level of the campaign: the prototype's city seen from the
street (prototype01, part 02), held by Rebel troops.

The prototype has the Rebel infantry and its guns in its program, not in its
data. The Trilogy build has their models, textures and records, in the same
formats: this module takes them from the player's own copy of that build.
Nothing here is game data. Called by build_levels.py."""
import os, struct, sys, zlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lvbuild

GROUND_ENTRY = 'prototype01_lvl/02'
GROUND_RECORD = 'prototype01.02'
YAVIN = 'trilogy_vader_02_Yavin_lvl'
HOTH = 'trilogy_02_UberHoth_lvl'

LOADER, LOADERS = 3, 3          # the level's own walker transport, and how many more
SOLDIER, CREW, TURRET, LASER = 142, 87, 80, 68
FLOCK, AREA = 166, 0x60029      # a squad; the box it moves about and fights in, which the soldier it is made of names (+0x158)

# What stands where: x, height of the ground, z, heading in degrees. The heights
# come from the game (DS_TEST_GROUND). The serial numbers follow the order below:
# src/ds_campaign.c counts on them (G_*).
GUNS = [        # the guns that the mission asks for
    (11470, -246.7, 5850, 180),
    (11590, -240.5, 5830, 180),
    (11530, -261.9, 6170, 180),
    (11690, -262.0, 6240, 180),
    (11600, -265.2, 6430, 180),
]
CREWS = [       # soldiers behind a tripod gun
    (11520, -244.3, 5930, 180),
    (11640, -248.3, 6080, 180),
    (11560, -267.5, 6340, 180),
    (11820, -261.9, 6420, 180),
]
SQUADS = [      # soldiers on foot: where a squad starts, how many. Two squads to an area.
    (11485, -242.0, 5700, 5), (11560, -239.0, 5710, 5),         # gate
    (11520, -251.0, 5995, 5), (11610, -247.0, 6045, 5),         # avenue
    (11570, -262.0, 6265, 5), (11660, -269.0, 6335, 5),         # plaza
    (11780, -262.0, 6405, 6), (11520, -262.0, 6205, 6),         # the counter-attack, first wave
    (11600, -256.0, 6135, 6), (11760, -262.7, 6335, 6),         # second
    (11780, -263.4, 6425, 6), (11640, -254.0, 6125, 6),         # third
    (11790, -259.5, 6565, 5), (11800, -255.2, 6645, 5),         # north road
]
AREAS = [       # one for every two squads: centre, half its size
    (11515, -242, 5700, 75, 50, 45),        # gate
    (11570, -250, 6020, 70, 50, 50),        # avenue
    (11610, -265, 6300, 75, 50, 60),        # plaza
    (11610, -263, 6290, 80, 50, 75),        # the counter-attack: the plaza again, three times
    (11610, -263, 6290, 80, 50, 75),
    (11610, -263, 6290, 80, 50, 75),
    (11800, -256, 6590, 30, 50, 70),        # north road
]


class Pack:
    """A level pack of the Trilogy build."""
    def __init__(self, data, name):
        self.rows = lvbuild.read_dir(os.path.join(data, name + '.dir'))[1]
        self.path = os.path.join(data, name + '.dat')

    def __call__(self, entry):
        for n, off, length, attr, depth in self.rows:
            if n == entry:
                with open(self.path, 'rb') as f:
                    f.seek(off)
                    return lvbuild.lv_split(lvbuild.unpack_entry(f.read(length)))
        raise SystemExit('%s has no %s: is this the Trilogy build?' % (os.path.basename(self.path), entry))


def pool_index(path):
    """[(key, offset, size, size again)] of a bData.pool, and its head."""
    with open(path, 'rb') as f:
        head = f.read(12)
        n = struct.unpack_from('<I', head)[0]
        index = f.read(32 * n)
    return head, [(index[32 * i:32 * i + 20],) + struct.unpack_from('<3I', index, 32 * i + 20) for i in range(n)]


def pool_add(proto, trilogy, keys):
    """The prototype's bData.pool with the models `keys` of the other one at its end."""
    head, rows = pool_index(proto)
    have = set(r[0] for r in rows)
    other = {r[0]: r for r in pool_index(trilogy)[1]}
    out = bytearray(open(proto, 'rb').read())
    models = {}
    with open(trilogy, 'rb') as f:
        for key in keys:
            f.seek(other[key][1])
            blob = f.read(other[key][2])
            models[key] = zlib.decompress(blob)
            if key in have:
                continue
            out += bytes(-len(out) % 32)
            rows.append((key, len(out), len(blob), len(blob)))
            out += blob
    if 12 + 32 * len(rows) > min(r[1] for r in rows):
        raise SystemExit('bData.pool: no room for the new models in its directory')
    # the two other words of the head: the largest entry's sizes are read from here when they grow
    struct.pack_into('<I', out, 0, len(rows))
    for i, (key, off, a, b) in enumerate(rows):
        out[12 + 32 * i:44 + 32 * i] = key + struct.pack('<3I', off, a, b)
    return bytes(out), models


def records(dat):
    n_named, absolute = struct.unpack_from('<2I', dat, 0x6C)
    out = {}
    for at in struct.unpack_from('<%dI' % n_named, dat, absolute):
        kind, serial, size = struct.unpack_from('<3I', dat, at)
        out[serial] = bytes(dat[at:at + size])
    return out


def first_of(recs, kind, size=None):
    return next(r for s, r in sorted(recs.items()) if struct.unpack_from('<I', r)[0] == kind and size in (None, len(r)))


def append(dat, new):
    """A `dat` section with the records `new` (their serial numbers already set) added.
    Areas have a list of their own: one that is missing there does not exist for the game."""
    dat = bytearray(dat)
    n_obj, rel = struct.unpack_from('<2I', dat, 4)
    n_named, absolute = struct.unpack_from('<2I', dat, 0x6C)
    objects = [rel + r for r in struct.unpack_from('<%di' % n_obj, dat, rel)]
    named = list(struct.unpack_from('<%dI' % n_named, dat, absolute))
    n_box, rel = struct.unpack_from('<2I', dat, 0x4C)
    boxes = [rel + r for r in struct.unpack_from('<%di' % n_box, dat, rel)]
    dat += bytes(-len(dat) % 4)
    for r in new:
        (boxes if struct.unpack_from('<I', r)[0] == AREA else objects).append(len(dat)); named.append(len(dat))
        dat += r + bytes(-len(r) % 4)
    at = len(dat)
    dat += struct.pack('<%di' % len(objects), *[q - at for q in objects])
    struct.pack_into('<2I', dat, 0x04, len(objects), at)
    at = len(dat)
    dat += struct.pack('<%di' % len(boxes), *[q - at for q in boxes])
    struct.pack_into('<2I', dat, 0x4C, len(boxes), at)
    at = len(dat)
    dat += struct.pack('<%dI' % len(named), *named)
    struct.pack_into('<2I', dat, 0x6C, len(named), at)
    return bytes(dat)


def placed(source, serial, x, y, z, heading=0.0, **words):
    """A copy of a record, somewhere else. words: at offset 0xNN (wNN=), a whole number or a float."""
    r = bytearray(source)
    struct.pack_into('<I', r, 4, serial)
    struct.pack_into('<3f', r, 0x10, x, y, z)
    # a heading of 180 is written as the game's editor does, as 180, h, 180
    struct.pack_into('<3f', r, 0x1C, 0.0, float(heading), 0.0)
    for k, v in words.items():
        struct.pack_into('<f' if isinstance(v, float) else '<I', r, int(k[1:], 16), v)
    return bytes(r)


def ground_level(entry, data, trilogy, texture_pool, log=print):
    """(the level file, the bData.pool to go with it). Without the Trilogy build: the
    prototype's own turbolasers in place of the guns, nobody on foot, and None for the pool."""
    if not trilogy:
        sections = lvbuild.lv_split(entry(GROUND_ENTRY))
        own = records(dict(sections)['dat'])
        serial = max(own) + 1
        new = [placed(own[LOADER], serial + i, 0, 0, 0) for i in range(LOADERS)]
        new += [placed(first_of(own, LASER), serial + LOADERS + i, *g) for i, g in enumerate(GUNS)]
        log('street level: %d records added, no Trilogy build given: turbolasers, no soldiers' % len(new))
        return lvbuild.lv_build([(n, append(b, new) if n == 'dat' else b, 1) if n == 'h16' else (n, None, 'h16') if n == 'streamInfo'
                                 else (n, append(b, new) if n == 'dat' else b) for n, b in sections]), None
    yavin, hoth = Pack(trilogy, 'lvlPack05'), Pack(trilogy, 'lvlPack02')
    y_models, y_level = yavin(YAVIN + '/00'), yavin(YAVIN + '/01')
    h_level = hoth(HOTH + '/01')
    wanted = ['rebelAssault_ai', 'fltRebelAssault_tripodShoot', 'fltRebelAssault_carry', 'fltRebHothTurret', 'fltRebTripodGunShort']
    keys = {}
    for sections in (y_models, h_level):
        for n, b in sections:
            if n.endswith('_dref') and n[:-5] in wanted:
                keys.setdefault(n, bytes(b))
    if len(keys) != len(wanted):
        raise SystemExit('Trilogy: only %s of %s' % (sorted(keys), wanted))
    pool, models = pool_add(os.path.join(data, 'bData.pool'), os.path.join(trilogy, 'bData.pool'), list(keys.values()))

    sections = lvbuild.lv_split(entry(GROUND_ENTRY))
    have = set(k for k, f, b in texture_pool(sections)[1])
    extra = []
    for src in (y_models, h_level):
        for t in texture_pool(src)[1]:
            if t[0] not in have and any(t[0] in m for m in models.values()):
                have.add(t[0]); extra.append(t)
    tpi = bytearray([b for n, b in sections if n.endswith('_tpi')][0])
    tpd = bytearray([b for n, b in sections if n.endswith('_tpd')][0])
    count = struct.unpack_from('<I', tpi, 4)[0]
    tpi = tpi[:8 + 28 * count]
    for key, flags, blob in extra:
        tpd += bytes(-len(tpd) % 128)
        tpi += key + struct.pack('<I', len(tpd) // 32) + flags
        tpd += blob
    struct.pack_into('<I', tpi, 4, count + len(extra))

    yr, hr = records(dict(y_level)['dat']), records(dict(h_level)['dat'])
    dat = dict(sections)['dat']
    serial = struct.unpack_from('<I', dat, 0x6C)[0] + 1
    new = []
    first = serial
    for i in range(LOADERS):
        new.append(placed(records(dat)[LOADER], serial, 0, 0, 0)); serial += 1
    for x, y, z, a in GUNS:
        new.append(placed(first_of(hr, TURRET, 208), serial, x, y, z, a)); serial += 1
    for x, y, z, a in CREWS:
        new.append(placed(first_of(yr, CREW), serial, x, y, z, a)); serial += 1
    flock = next(r for q, r in sorted(yr.items()) if struct.unpack_from('<I', r)[0] == FLOCK and
                 struct.unpack_from('<I', yr.get(struct.unpack_from('<I', r, 0xC4)[0], bytes(4)))[0] == SOLDIER)
    model = first_of(yr, SOLDIER)
    for i in range(len(AREAS)):
        new.append(placed(model, serial + i, 0, 0, 0, w158=serial + len(AREAS) + i, w104=0.7, wE8=180.0, wEC=1000.0))
    for i, (x, y, z, a, b, c) in enumerate(AREAS):
        new.append(placed(first_of(yr, AREA), serial + len(AREAS) + i, x, y, z, 0, w28=float(a), w2C=float(b), w30=float(c)))
    for i, (x, y, z, n) in enumerate(SQUADS):
        new.append(placed(flock, serial + 2 * len(AREAS) + i, x, y, z, 180, wC4=serial + i // 2, wC8=n))
    serial += 2 * len(AREAS) + len(SQUADS)
    log('street level: %d records added (%d to %d), %d textures, %d models' % (len(new), first, serial - 1, len(extra), len(keys)))

    out = []
    for name, blob in sections:
        if name == 'dat':
            blob = append(blob, new)
        elif name.endswith('_tpi'):
            for k, v in keys.items():
                out.append((k, v))
            blob = bytes(tpi)
        elif name.endswith('_tpd'):
            blob = bytes(tpd)
        out.append((name, blob, 1) if name == 'h16' else (name, None, 'h16') if name == 'streamInfo' else (name, blob))
    lods = {}
    for n, b in y_level:
        if n.startswith('blokeLodsRebelAssault'):
            out.append((n, b))
    return lvbuild.lv_build(out), pool
