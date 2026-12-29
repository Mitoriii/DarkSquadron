#!/usr/bin/env python3
"""sym.py NM_FILE FILE

Puts the names of the game's functions back into addresses.

FILE is either a log.txt holding a report of the freeze watchdog (lines
starting with [WATCHDOG], addresses written exe+0x1234), or a gdb stack dump
of the game under Wine. NM_FILE is the output of

    x86_64-w64-mingw32-nm DarkSquadron.exe | grep -i " t "

for the very build that wrote FILE (a stripped copy of the same build has the
same addresses). The recompiled functions are named after their address in
the Xbox executable (sub_XXXXXXXX), so a chain reads as the game's own.
"""
import bisect, re, sys

syms = []
for line in open(sys.argv[1]):
    p = line.split()
    if len(p) == 3:
        syms.append((int(p[0], 16), p[2]))
syms.sort()
lo, hi = syms[0][0], syms[-1][0] + 0x100000
base = lo & ~0xFFFF                     # the image base nm's addresses include


def lookup(a, raw):
    if lo <= a < hi:
        i = bisect.bisect_right(syms, (a, '~')) - 1
        return '%s+0x%x' % (syms[i][1], a - syms[i][0])
    return raw


def absolute(m):
    return lookup(int(m.group(0), 16), m.group(0))


def relative(m):
    return lookup(base + int(m.group(1), 16), m.group(0))


for line in open(sys.argv[2], errors='replace'):
    line = line.rstrip()
    if line.startswith('[WATCHDOG]'):
        m = re.match(r'(\[WATCHDOG\]\s+thread \d+:)(.*)', line)
        if m:
            head, chain = m.group(1), m.group(2)
            print(head)
            for word in chain.split():
                print('      ' + re.sub(r'^exe\+0x([0-9A-Fa-f]+)$', relative, word))
        else:
            print(line)
    elif line.startswith('Thread ') or line.startswith('#'):
        print(re.sub(r'0x[0-9a-f]{9,16}', absolute, line)[:200])
