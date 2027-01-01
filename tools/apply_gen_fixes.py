#!/usr/bin/env python3
"""Hand edits to the code generated from the prototype's executable.

    apply_gen_fixes.py GEN_DIR

1. Every function listed in gen_renames.json is renamed sub_XXXXXXXX_orig, so
   that the wrapper of the same name in src/ds_fixes.c links in its place.
2. recomp_types.h: indirect calls to addresses outside the executable go to
   the small x86 interpreter of src/ds_interp.c (routines the game loads into
   its heap with its models).
3. recomp_0001.c: one read of the CR3 register (a page-table walk that nothing
   calls) becomes a constant.
4. DirectSound's "voice lists busy" counter (recomp_0129.c, recomp_0130.c): its
   16 additions and subtractions go through ds_sound_busy() of src/ds_fixes.c,
   the walk over its voice lists through ds_sound_walk(); a voice that has
   ended joins the waiting list through ds_sound_join(), and the loop that
   empties that list asks ds_sound_drain() each time round.
   Two host threads doing them at once lost one, and the game froze.
5. The mission selection on the Imperial bridge (recomp_0108.c, recomp_0109.c)
   has seven holograms instead of five, their clips chosen by src/ds_bridge.c.
The script stops if anything it expects is missing: the generated code must
come from the same executable and the same version of the recompiler."""
import json, os, re, sys

# The recompiler writes its files with the line ends of the system it runs on
# (CR LF on Windows): read them either way, write Unix ones.
def read(path):
    with open(path, encoding='utf-8') as f:
        return f.read()

def write(path, text):
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write(text)

def bridge(gen):
    """FElevelSelectImperial: five holograms become seven. The object grows from 0xF8 to
    0x130 bytes: the holograms (+0xE4) run on past its end, their angles move from +0xC4 to
    +0x110."""
    five = '(uint32_t)(5) & 0xFFFFFFFFu;'
    changes = {
        'recomp_0108.c': {'003B9F80': [('PUSH32(esp, 0xF8);', 'PUSH32(esp, 0x130);', 1)]},
        'recomp_0109.c': {
            '003C0320': [(five, five.replace('5', '7'), 1)],
            '003C0360': [('ebp = 5;', 'ebp = 7;', 1)],
            '003C0B40': [(five, five.replace('5', '7'), 1)],
            '003C0B80': [(five, five.replace('5', '7'), 2)],
            '003C1FC0': [('ebx = 5;', 'ebx = 7;', 1)],
            '003C2010': [('MEM32(esi + eax * 4 + 0xC4)', 'MEM32(esi + eax * 4 + 0x110)', 1)],
            '003C39C0': [(five, five.replace('5', '7'), 1), ('ebx = 5;', 'ebx = 7;', 1), ('MEM32(edi + -32)', 'MEM32(edi + 0x2C)', 1)],
            '003C3590': [
                (five, five.replace('5', '7'), 4),
                ('MEM32(esi + 0xBC) = 4;', 'MEM32(esi + 0xBC) = 6;', 1),
                ('ecx = esi + 0xC4;', 'ecx = esi + 0x110;', 1),
                ('MEM32(esi + eax * 4 + 0xC4)', 'MEM32(esi + eax * 4 + 0x110)', 1),
                ('\nloc_003C3728: ;\n', """
loc_003C3728: ;
    {   /* the port's: mission 0x22 + n on hologram n */
        extern uint32_t ds_bridge_video(uint32_t);
        ecx = MEM32(esi + edi * 4 + 0xE4);
        PUSH32(esp, ds_bridge_video(edi));
        PUSH32(esp, edi + 0x22);
        PUSH32(esp, ebx);
        PUSH32(esp, ebx);
        g_ebp = ebp; g_seh_ebp = ebp;
        PUSH32(esp, 0x003C37ACu); RECOMP_ABI_CALL(0x003C3EA0u, sub_003C3EA0);
        goto loc_003C37AC;
    }
""", 1)]}}
    for name, funcs in changes.items():
        path = os.path.join(gen, name)
        text = read(path)
        for fn, edits in funcs.items():
            m = re.search(r'\nvoid sub_%s(?:_orig)?\(void\)\n\{.*?\n\}\n' % fn, text, re.S)
            if not m:
                raise SystemExit('%s: sub_%s not found' % (name, fn))
            body = m.group(0)
            for old, new, count in edits:
                if body.count(old) != count:
                    raise SystemExit('sub_%s: expected %d of "%s", found %d' % (fn, count, old.strip(), body.count(old)))
                body = body.replace(old, new)
            text = text[:m.start()] + body + text[m.end():]
        write(path, text)

def main(gen):
    here = os.path.dirname(os.path.abspath(__file__))
    with open(os.path.join(here, 'gen_renames.json')) as f:
        renames = json.load(f)
    done = 0
    for name, funcs in sorted(renames.items()):
        path = os.path.join(gen, name)
        text = read(path)
        for fn in funcs:
            old = '\nvoid %s(void)\n' % fn
            if text.count(old) != 1:
                raise SystemExit('%s: expected one definition of %s, found %d' % (name, fn, text.count(old)))
            text = text.replace(old, '\nvoid %s_orig(void)\n' % fn)
            done += 1
        write(path, text)

    path = os.path.join(gen, 'recomp_types.h')
    text = read(path)
    decl = 'void recomp_icall_not_code_log(uint32_t va);\n'
    if text.count(decl) != 1:
        raise SystemExit('recomp_types.h: declaration of recomp_icall_not_code_log not found')
    text = text.replace(decl, decl + '/* Dark Squadron: routines loaded into the heap at run time (ds_interp.c). */\nint ds_interp(uint32_t va);\n')
    call = '        recomp_icall_not_code_log(_va); \\\n'
    if text.count(call) != 5:
        raise SystemExit('recomp_types.h: expected 5 indirect-call macros, found %d' % text.count(call))
    text = text.replace(call, '        if (ds_interp(_va)) break; \\\n' + call)
    write(path, text)

    path = os.path.join(gen, 'recomp_0001.c')
    text = read(path)
    old = '    eax = cr3;\n'
    if text.count(old) != 1:
        raise SystemExit('recomp_0001.c: expected one read of cr3, found %d' % text.count(old))
    text = text.replace(old, '    /* CR3 page-table walk; no page tables in the port and no direct caller. */\n    eax = 0;\n')
    write(path, text)

    busy = walks = joins = 0
    for name in ('recomp_0129.c', 'recomp_0130.c'):
        path = os.path.join(gen, name)
        parts = re.split(r'(?m)^(?=void sub_[0-9A-F]{8}\w*\(void\)$)', read(path))
        for i, part in enumerate(parts):
            m = re.match(r'void sub_([0-9A-F]{8})', part)
            if m and 0x49A000 <= int(m.group(1), 16) < 0x4A4000:
                parts[i], n = re.subn(r'MEM32\((\w+) \+ 0x84\) = MEM32\(\1 \+ 0x84\) ([+-]) 1;',
                                      r'ds_sound_busy(&MEM32(\1 + 0x84), \g<2>1);', part)
                busy += n
            if m and m.group(1) == '0049B29B':      # the walk over the three voice lists: bounded, see ds_sound_walk()
                for old, new in (('loc_0049B2B6: ;\n    edi = MEM32(ebx);\n', 'loc_0049B2B6: ;\n    ds_sound_walk_begin(ebx);\n    edi = MEM32(ebx);\n'),
                                 ('loc_0049B2DA: ;\n', 'loc_0049B2DA: ;\n    edi = ds_sound_walk(esi, ebx, edi);\n'),
                                 ('loc_0049B2EC: ;\n', 'loc_0049B2EC: ;\n    if (ds_sound_drain(esi)) goto loc_0049B30F;\n')):
                    if parts[i].count(old) != 1:
                        raise SystemExit('DirectSound: the voice list walk is not as expected')
                    parts[i] = parts[i].replace(old, new)
                walks += 1
            if m and m.group(1) == '0049DF01':      # a voice joins the waiting list: only once, see ds_sound_join()
                parts[i], joins = re.subn(r'(?m)^(    ecx = ecx \+ 0x4A0;\n)', r'    eax = ds_sound_join(ecx, eax);\n\1', parts[i])
        write(path, 'void ds_sound_busy(volatile unsigned int *count, int step);\nvoid ds_sound_walk_begin(unsigned int head);\n'
                    'unsigned int ds_sound_walk(unsigned int ds, unsigned int head, unsigned int node);\n'
                    'int ds_sound_drain(unsigned int ds);\n'
                    'unsigned int ds_sound_join(unsigned int ds, unsigned int voice);\n' + ''.join(parts))
    if busy != 16:
        raise SystemExit('DirectSound: expected 16 changes of the busy counter, found %d' % busy)
    if joins != 1:
        raise SystemExit('DirectSound: the place where a voice joins the waiting list was not found')
    if walks != 1:
        raise SystemExit('DirectSound: the routine that walks the voice lists was not found')
    bridge(gen)
    print('generated code fixed: %d functions renamed, %d counter changes made atomic, recomp_types.h and recomp_0001.c patched' % (done, busy))

if __name__ == '__main__':
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    main(sys.argv[1])
