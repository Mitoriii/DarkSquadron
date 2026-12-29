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
The script stops if anything it expects is missing: the generated code must
come from the same executable and the same version of the recompiler."""
import json, os, sys

# The recompiler writes its files with the line ends of the system it runs on
# (CR LF on Windows): read them either way, write Unix ones.
def read(path):
    with open(path, encoding='utf-8') as f:
        return f.read()

def write(path, text):
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write(text)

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
    print('generated code fixed: %d functions renamed, recomp_types.h and recomp_0001.c patched' % done)

if __name__ == '__main__':
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    main(sys.argv[1])
