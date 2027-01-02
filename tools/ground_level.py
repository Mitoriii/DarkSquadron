"""The AT-ST's level of the campaign: the prototype's city seen from the
street (prototype01, part 02), held by Rebel troops.

The prototype has the Rebel infantry and its guns in its program, not in its
data. The Trilogy build has their models, textures and records, in the same
formats: this module takes them from the player's own copy of that build.
Nothing here is game data. Called by build_levels.py."""
import math, os, struct, sys, zlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lvbuild

GROUND_ENTRY = 'prototype01_lvl/02'
GROUND_RECORD = 'prototype01.02'
YAVIN = 'trilogy_vader_02_Yavin_lvl'
HOTH = 'trilogy_02_UberHoth_lvl'
KOTHLIS = 'classic_06_Kothlis_lvl'

LOADER, LOADERS = 3, 5          # the level's own walker transport, and how many more
WALKER, WALKERS = 6, 2          # the level's own walkers (6 and 7), and how many more
PATHS = (699, 700)              # the paths they follow: src/ds_campaign.c lays them through the streets
SOLDIER, TROOPER, TURRET, LASER, TIE, XWING = 142, 146, 80, 68, 138, 124
SKY_ENTRY = 'prototype01_lvl/01'        # the city from the air: its TIE Fighters and X-wings
FLOCK, AREA = 166, 0x60029      # a squad; the box it moves about and fights in, which the soldier it is made of names (+0x158)

# What stands where: x, height of the ground, z, heading in degrees. The heights
# come from the game (DS_TEST_GROUND). The serial numbers follow the order below:
# src/ds_campaign.c counts on them (G_*).
GUNS = [        # two on either side of the street's entrance, three that hold the north square
    (11470, -241.6, 5650, 180), (11526, -241.6, 5650, 180), (11748, -242.4, 6862, 180), (11852, -245.3, 6940, 180), (11800, -241.2, 6968, 180),
]
FLAK = [        # the anti-aircraft batteries, all on the north square: the prototype's own turbolaser
    (11780, -243.5, 6865, 180), (11820, -244.2, 6865, 180), (11840, -243.3, 6900, 180),
]
FLAK_MORE = [   # three more of them, numbered after everything else
    (11820, -242.8, 6935, 180), (11780, -239.7, 6935, 180), (11760, -242.4, 6900, 180),
]
SQUADS = [        # soldiers on foot: where a squad starts, how many. Two squads to an area
    (11488, -241.6, 5655, 4), (11510, -241.6, 5640, 4), (11548, -241.3, 5915, 4), (11575, -237.3, 5905, 4), (11572, -253.5, 6068, 4),
    (11588, -254.3, 6100, 4), (11555, -261.9, 6180, 4), (11580, -261.9, 6205, 4), (11600, -271.2, 6340, 4), (11620, -268.8, 6355, 4),
    (11786, -262.9, 6470, 4), (11796, -261.9, 6520, 4), (11816, -255.1, 6660, 4), (11810, -252.4, 6710, 4), (11765, -242.4, 6845, 5),
    (11835, -244.2, 6850, 5), (11760, -242.8, 6895, 5), (11800, -241.2, 6925, 5), (11840, -244.1, 6895, 5), (11780, -240.9, 6920, 5),
]
AREAS = [        # one for every two squads: centre, half its size. Gate, three squares and the streets between them, the north square three times
    (11499, -241.6, 5645, 22, 50, 20), (11562, -241.6, 5919, 23, 50, 22), (11580, -254.3, 6084, 10, 50, 18), (11568, -261.9, 6195, 23, 50, 22),
    (11606, -269.6, 6348, 23, 50, 22), (11791, -261.9, 6495, 9, 50, 30), (11814, -254.4, 6685, 9, 50, 30), (11800, -244.1, 6872, 44, 50, 42),
    (11800, -244.1, 6872, 44, 50, 42), (11800, -244.1, 6872, 44, 50, 42),
]
# The height the prototype gives each house model everywhere. The game itself brings a house down to the
# ground under it (`sub_0002F1B0` in src/ds_fixes.c), so the ground must not be counted here.
HOUSE_Y = {1: -197.145, 2: -220.553, 4: -213.0, 5: -222.276, 6: -224.282}
HOUSES = [        # model, place, heading: what makes the streets narrow
    (1, 11555.6, 5691.4, 69.7), (2, 11563.0, 5739.2, 160.5), (1, 11447.8, 5684.5, 335.5), (1, 11543.7, 5799.4, 124.8),
    (2, 11417.9, 5773.4, 216.4), (2, 11450.3, 5812.0, 218.1), (2, 11471.9, 5845.7, 218.3), (2, 11574.7, 5840.2, 214.7),
    (2, 11629.9, 5856.4, 207.0), (1, 11464.2, 5909.5, 21.5), (4, 11637.2, 5936.4, 348.7), (1, 11584.6, 5994.2, 168.8),
    (1, 11506.1, 5961.5, 170.5), (1, 11642.2, 6022.4, 32.0), (2, 11621.1, 6072.7, 122.7), (2, 11524.8, 6053.0, 127.5),
    (2, 11499.4, 6094.1, 118.5), (2, 11624.9, 6144.9, 344.3), (2, 11624.9, 6196.6, 74.6), (1, 11628.0, 6259.6, 282.8),
    (2, 11521.6, 6250.5, 290.4), (2, 11547.9, 6294.7, 203.8), (2, 11665.2, 6308.7, 51.1), (2, 11548.3, 6382.0, 318.5),
    (1, 11597.5, 6417.7, 220.5), (2, 11723.5, 6371.9, 168.7), (1, 11778.3, 6397.3, 344.3), (1, 11833.0, 6430.8, 191.3),
    (2, 11853.3, 6481.2, 6.6), (1, 11841.2, 6531.0, 98.4), (2, 11755.9, 6485.3, 94.2), (2, 11769.7, 6569.1, 283.6),
    (1, 11858.6, 6635.4, 171.6), (1, 11852.4, 6695.2, 255.9), (2, 11850.0, 6752.0, 354.5), (1, 11873.3, 6803.2, 180.2),
    (1, 11720.0, 6816.1, 176.0), (5, 11509.2, 5724.7, 251.2), (5, 11508.4, 5886.3, 303.5), (5, 11553.4, 6094.0, 220.1),
    (5, 11666.5, 6114.4, 80.8), (5, 11535.8, 6142.4, 338.7), (5, 11659.5, 6426.7, 139.5), (5, 11699.8, 6444.4, 251.1),
    (6, 11879.4, 6853.5, 273.0), (5, 11773.6, 6728.5, 265.9), (5, 11770.7, 6788.4, 268.9), (5, 11522.3, 5695.5, 151.7),
    (5, 11440.3, 5716.3, 247.0), (5, 11505.5, 5759.8, 33.4), (5, 11592.4, 5871.5, 120.8), (5, 11506.4, 5916.7, 206.0),
    (5, 11506.1, 5992.7, 344.8), (5, 11587.6, 6032.5, 304.3), (6, 11519.3, 6169.1, 253.2), (5, 11632.5, 6293.8, 105.7),
    (6, 11548.0, 6332.4, 105.2), (5, 11676.9, 6339.2, 313.6), (5, 11629.3, 6394.8, 221.4), (5, 11726.7, 6452.3, 250.7),
    (5, 11763.8, 6528.6, 6.1), (6, 11844.9, 6565.0, 103.3), (6, 11852.0, 6594.2, 190.9), (6, 11779.7, 6607.8, 196.4),
    (5, 11786.9, 6639.1, 170.1), (5, 11782.3, 6668.8, 257.4), (6, 11776.0, 6698.2, 171.2), (5, 11834.9, 6779.4, 267.1),
    (6, 11770.4, 6758.4, 177.0),
]
TROOPERS = [      # the Imperial infantry: where a squad starts, how many. Each has an area of its own, which the game moves along the street
    (11478, -243.3, 5592, 4), (11524, -241.6, 5592, 4), (11501, -244.1, 5575, 4),
]
TROOPER_AREA = (10, 50, 14)
EWEBS = [         # tripod guns in the street, served by Rebels and facing the way the player comes. The gun is the
                  # E-Web of Trilogy's Kothlis (type 85), its crew the Rebel of Yavin's tripod gun.
    (11481, -245.0, 5792, 180), (11551, -250.6, 6051, 180),     # the height: 1.7 above the ground, the tripod's feet. Against a wall:
    (11780, -240.5, 6846, 180), (11820, -242.5, 6846, 180),     # in the middle of the street one stops the walker
    (11645, -264.9, 6371, 225), (11825, -253.6, 6675, 180),
]
EWEB = 85
CREWS = [         # three Rebels who serve each battery, beside it: the prototype's turbolaser comes with a stormtrooper at its desk
    (11769, -243.5, 6865, 3), (11831, -244.2, 6865, 3), (11851, -243.3, 6900, 3), (11831, -242.8, 6935, 3), (11769, -239.7, 6935, 3), (11749, -242.4, 6900, 3),
]
CREW_AREA = (3, 50, 3)
XWINGS_MORE = 3                 # a Rebel flight that crosses the sky, numbered after everything else
TIES, XWINGS = 6, 4             # the fight above the city: src/ds_campaign.c flies them
WALK, LOT = 4.0, 3.0            # room around a gun or a squad; what a gun takes up itself

# Each house model's outline on the ground, as the renderer draws it: x, z, x, z from its origin.
HOUSE, HOUSE_NAME = 252, b'flttatooinebuilding'
OUTLINE = {1: (-26.4, -26.4, 26.4, 26.4), 2: (-32.1, -24.0, 32.1, 18.5), 3: (-36.5, -39.6, 43.4, 39.6),
           4: (-32.0, -43.2, 31.9, 43.2), 5: (-17.4, -20.1, 21.3, 20.1), 6: (-23.2, -21.9, 23.2, 21.9)}


def house_gap(record, x, z):
    """How far (x, z) is from a house: 0 or less is inside it."""
    hx, hy, hz = struct.unpack_from('<3f', record, 0x10)
    rx, heading = struct.unpack_from('<2f', record, 0x1C)
    if abs(abs(rx) - 180) < 1:
        heading = 180 - heading
    at = record.index(HOUSE_NAME) + len(HOUSE_NAME)
    x0, z0, x1, z1 = OUTLINE[int(record[at:at + 3])]
    c, s = math.cos(math.radians(heading)), math.sin(math.radians(heading))
    u, v = c * (x - hx) - s * (z - hz), s * (x - hx) + c * (z - hz)
    du, dv = max(x0 - u, u - x1), max(z0 - v, v - z1)
    return math.hypot(du, dv) if du > 0 and dv > 0 else max(du, dv)


def check_places(houses, log=print):
    """Nothing that stands in the street may stand in a house."""
    worst = None
    for what, rows, room in (('gun', GUNS, WALK + LOT), ('battery', FLAK + FLAK_MORE, WALK + LOT), ('squad', SQUADS, WALK)):
        for i, row in enumerate(rows):
            gap = min(house_gap(r, row[0], row[2]) for r in houses)
            if gap < room:
                raise SystemExit('street level: %s %d at %g, %g is %.1f from a house, %g wanted' % (what, i, row[0], row[2], gap, room))
            worst = min(worst or gap, gap)
    log('street level: %d houses, the nearest gun, battery or squad is %.1f away from one' % (len(houses), worst))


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


def no_gunner(pool, key):
    """The prototype's turbolaser has a stormtrooper at its desk, and the Rebels hold these: his material is
    made one that draws nothing."""
    n = struct.unpack_from('<I', pool)[0]
    for i in range(n):
        if pool[12 + 32 * i:32 + 32 * i] == key:
            off, size = struct.unpack_from('<2I', pool, 32 + 32 * i)
            model = bytearray(zlib.decompress(pool[off:off + size]))
            at = model.find(b'gfxStormtrooper\0')
            if at < 0:
                raise SystemExit('turbolaser: no gunner in the model')
            how = os.environ.get('DS_GUNNER', '1')
            if how == '1':
                struct.pack_into('<2I', model, at + 0x1C, 0, 0)
            elif how == '2':
                model[at + 0x88:at + 0x9C] = bytes(20)
            elif how == '3':
                struct.pack_into('<I', model, at + 0x10, 0x80000000)
            blob = zlib.compress(bytes(model), 9)
            out = bytearray(pool)
            out += bytes(-len(out) % 32)
            struct.pack_into('<3I', out, 32 + 32 * i, len(out), len(blob), len(blob))
            return bytes(out + blob)
    raise SystemExit('bData.pool: no turbolaser')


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
    sections = lvbuild.lv_split(entry(GROUND_ENTRY))
    dat = dict(sections)['dat']
    own = records(dat)
    sky = records(dict(lvbuild.lv_split(entry(SKY_ENTRY)))['dat'])
    first = struct.unpack_from('<I', dat, 0x6C)[0] + 1

    def street(gun, flak):
        """Everything but the soldiers, numbered from `first`."""
        out = [placed(own[LOADER], 0, 0, 0, 0) for i in range(LOADERS)]
        out += [placed(own[WALKER], 0, 0, 0, 0, w94=PATHS[i % 2]) for i in range(WALKERS)]
        out += [placed(gun, 0, *g) for g in GUNS] + [placed(flak, 0, *g) for g in FLAK]
        out += [placed(first_of(sky, TIE), 0, 11400 + 60 * i, 400, 6600, w5C=1) for i in range(TIES)]
        out += [placed(first_of(sky, XWING), 0, 11400 + 60 * i, 500, 6600, w5C=1) for i in range(XWINGS)]
        for i, r in enumerate(out):
            out[i] = r[:4] + struct.pack('<I', first + i) + r[8:]
        return out

    def houses(serial):
        by = {}
        for r in own.values():
            if struct.unpack_from('<I', r)[0] == HOUSE:
                by.setdefault(int(r[r.index(HOUSE_NAME) + len(HOUSE_NAME):][:3]), r)
        out = [placed(by[m], serial + i, x, HOUSE_Y[m], z, a) for i, (m, x, z, a) in enumerate(HOUSES)]
        check_places([r for r in own.values() if struct.unpack_from('<I', r)[0] == HOUSE] + out, log)
        return out

    if not trilogy:
        new = street(first_of(own, LASER), first_of(own, LASER))
        new += houses(first + len(new))
        log('street level: %d records added, no Trilogy build given: turbolasers, no soldiers' % len(new))
        return lvbuild.lv_build([(n, append(b, new) if n == 'dat' else b, 1) if n == 'h16' else (n, None, 'h16') if n == 'streamInfo'
                                 else (n, append(b, new) if n == 'dat' else b) for n, b in sections]), None
    yavin, hoth = Pack(trilogy, 'lvlPack05'), Pack(trilogy, 'lvlPack02')
    k_models, k_level = hoth(KOTHLIS + '/00'), hoth(KOTHLIS + '/01')
    y_models, y_level = yavin(YAVIN + '/00'), yavin(YAVIN + '/01')
    h_level = hoth(HOTH + '/01')
    wanted = ['rebelAssault_ai', 'fltRebelAssault_tripodShoot', 'fltRebelAssault_carry', 'fltRebHothTurret', 'fltStormTrooper', 'fltStormTrooper_carry', 'fltStormTrooper_tripodgun']
    keys = {}
    for src in (y_models, h_level, k_models):
        for n, b in src:
            if n.endswith('_dref') and n[:-5] in wanted:
                keys.setdefault(n, bytes(b))
    if len(keys) != len(wanted):
        raise SystemExit('Trilogy: only %s of %s' % (sorted(keys), wanted))
    pool, models = pool_add(os.path.join(data, 'bData.pool'), os.path.join(trilogy, 'bData.pool'), list(keys.values()))
    pool = no_gunner(pool, bytes(dict(sections)['fltImpTurboLaser_dref']))

    have = set(k for k, f, b in texture_pool(sections)[1])
    extra = []
    for src in (y_models, h_level, k_models):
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
    new = street(first_of(hr, TURRET, 208), first_of(own, LASER))
    serial = first + len(new)
    flock = next(r for q, r in sorted(yr.items()) if struct.unpack_from('<I', r)[0] == FLOCK and
                 struct.unpack_from('<I', yr.get(struct.unpack_from('<I', r, 0xC4)[0], bytes(4)))[0] == SOLDIER)
    model = first_of(yr, SOLDIER)
    for i in range(len(AREAS)):
        new.append(placed(model, serial + i, 0, 0, 0, w158=serial + len(AREAS) + i, w104=0.7, wE8=180.0, wEC=1000.0))
    for i, (x, y, z, a, b, c) in enumerate(AREAS):
        new.append(placed(first_of(yr, AREA), serial + len(AREAS) + i, x, y, z, 0, w28=float(a), w2C=float(b), w30=float(c)))
    for i, (x, y, z, n) in enumerate(SQUADS):
        new.append(placed(flock, serial + 2 * len(AREAS) + i, x, y, z, 180, wC4=serial + i // 2, wC8=n))
    squads = serial + 2 * len(AREAS)
    serial = squads + len(SQUADS)
    trooper = first_of(records(dict(k_level)['dat']), TROOPER)
    n = len(TROOPERS)
    for i in range(n):
        new.append(placed(trooper, serial + i, 0, 0, 0, w158=serial + n + i, w80=40, w150=0xFFFFFFFF, w168=0, wD4=8.0, wD8=6.5, wDC=10.0, w100=1.0, w104=1.0, wE8=180.0, wEC=1000.0))
    for i, (x, y, z, q) in enumerate(TROOPERS):
        new.append(placed(first_of(yr, AREA), serial + n + i, x, y, z + 20, 0, w28=float(TROOPER_AREA[0]), w2C=float(TROOPER_AREA[1]), w30=float(TROOPER_AREA[2])))
    for i, (x, y, z, q) in enumerate(TROOPERS):
        new.append(placed(flock, serial + 2 * n + i, x, y, z, 0, wC4=serial + i, wC8=q))
    troopers = serial + 2 * n
    serial += 3 * n
    new += houses(serial)
    eweb = first_of(records(dict(k_level)['dat']), EWEB, 248)
    if os.environ.get('DS_EWEB_CREW', '1') == '1':             # the Rebel's model in the stormtrooper's place: the name ends where the next field begins
        old, crew = b'fltstormtrooper_tripodgun\0', b'fltrebelassault_tripodshoot\0'
        at = eweb.find(old)
        if at != 0xC4 or struct.unpack_from('<2I', eweb, 0x4C) != (0xC4, 0xDE):
            raise SystemExit('Trilogy: the E-Web record is not the one expected')
        eweb = bytearray(eweb)
        eweb[at:at + len(crew)] = crew
        struct.pack_into('<I', eweb, 0x50, at + len(crew) - 1)
        eweb = bytes(eweb)
    new += [placed(eweb, first + len(new) + i, *g) for i, g in enumerate(EWEBS)]
    serial, n = first + len(new), len(CREWS)
    for i, (x, y, z, q) in enumerate(CREWS):
        new.append(placed(model, serial + i, 0, 0, 0, w158=serial + n + i, w104=0.7, wE8=180.0, wEC=1000.0))
    for i, (x, y, z, q) in enumerate(CREWS):
        new.append(placed(first_of(yr, AREA), serial + n + i, x, y, z, 0, w28=float(CREW_AREA[0]), w2C=float(CREW_AREA[1]), w30=float(CREW_AREA[2])))
    for i, (x, y, z, q) in enumerate(CREWS):
        new.append(placed(flock, serial + 2 * n + i, x, y, z, 180, wC4=serial + i, wC8=q))
    log('street level: batteries %s' % [first + len(new) + i for i in range(len(FLAK_MORE))])
    new += [placed(first_of(own, LASER), first + len(new) + i, *g) for i, g in enumerate(FLAK_MORE)]
    log('street level: X-wings %s' % [first + len(new) + i for i in range(XWINGS_MORE)])
    new += [placed(first_of(sky, XWING), first + len(new) + i, 11400 + 60 * i, 560, 6700, w5C=1) for i in range(XWINGS_MORE)]
    log('street level: %d records added from %d, squads from %d, infantry from %d, %d textures, %d models' % (len(new), first, squads, troopers, len(extra), len(keys)))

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
    for n, b in k_models:
        if n.startswith('blokeLodsImpStormTrooper'):
            out.append((n, b))
    return lvbuild.lv_build(out), pool
