"""Compile and link DarkSquadron.exe, following install/build_recipe.json.

  python build.py XBOXRECOMP_DIR GAME_DIR OUT_DIR [--cc gcc] [--ar ar] [--jobs N]

XBOXRECOMP_DIR  the patched xboxrecomp tree
GAME_DIR        the game project: src/*.c and the generated code in src/recomp/gen
OUT_DIR         object files, libraries and DarkSquadron.exe

The recipe holds the compile flags of each runtime source and the link line
of the CMake build the port was tested with, so the result does not depend on
CMake or Ninja being installed. A file is compiled again only when it, or a
header of the game project, is newer than its object file.
"""
import argparse, glob, json, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor


def run(cmd, cwd=None):
    p = subprocess.run(cmd, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return p.returncode, p.stdout.decode('utf-8', 'replace')


def build(xdir, gdir, out, cc='gcc', ar='ar', jobs=0, say=print, count=lambda done, of: None):
    here = os.path.dirname(os.path.abspath(__file__))
    with open(os.path.join(here, 'build_recipe.json')) as f:
        recipe = json.load(f)
    xdir = os.path.abspath(xdir).replace('\\', '/')
    gdir = os.path.abspath(gdir).replace('\\', '/')
    out = os.path.abspath(out)
    sub = lambda s: s.replace('{X}', xdir).replace('{G}', gdir)

    steps = []          # (source, object, flags)
    for r in recipe['runtime']:
        steps.append((sub(r['src']), os.path.join(out, *r['obj'].split('/')), [sub(f) for f in r['flags']]))
    game_flags = [sub(f) for f in recipe['game_flags']]
    game_objs = []
    generated = sorted(glob.glob(os.path.join(gdir, 'src', 'recomp', 'gen', '*.c')))
    if len(generated) < 100:
        raise SystemExit('no generated code in %s/src/recomp/gen: run the recompiler first' % gdir)
    for src in [sub(s) for s in recipe['game_sources']] + generated:
        obj = os.path.join(out, 'game', os.path.basename(src) + '.obj')
        game_objs.append(obj)
        steps.append((src, obj, game_flags))

    # A file is compiled again when it, or a header of the game project, is
    # newer than its object file. (The runtime's headers only change with the
    # patch, and then the installer starts from an empty OUT_DIR.)
    headers = glob.glob(os.path.join(gdir, 'src', '*.h')) + glob.glob(os.path.join(gdir, 'src', 'recomp', 'gen', '*.h'))
    newest_header = max([os.path.getmtime(h) for h in headers] or [0])
    in_game = os.path.join(out, 'game') + os.sep

    def stale(step):
        src, obj, flags = step
        if not os.path.exists(obj):
            return True
        made = os.path.getmtime(obj)
        return made < os.path.getmtime(src) or (obj.startswith(in_game) and made < newest_header)

    todo = [s for s in steps if stale(s)]
    for src, obj, flags in todo:
        os.makedirs(os.path.dirname(obj), exist_ok=True)
    jobs = jobs or max(1, min(8, os.cpu_count() or 2))
    say('compiling %d of %d files with %d at a time (the big ones take a minute each)...' % (len(todo), len(steps), jobs))
    done = [0]; failed = []

    def one(step):
        src, obj, flags = step
        code, text = run([cc] + flags + ['-o', obj + '.part', '-c', src])
        done[0] += 1
        count(done[0], len(todo))
        if code:
            failed.append((src, text))
            for f in (obj, obj + '.part'):
                if os.path.exists(f):
                    os.remove(f)
            return
        os.replace(obj + '.part', obj)      # only whole object files under that name, even if the installer is stopped
        if done[0] % 20 == 0 or done[0] == len(todo):
            say('  %d of %d' % (done[0], len(todo)))
    with ThreadPoolExecutor(jobs) as pool:
        list(pool.map(one, todo))
    if failed:
        for src, text in failed[:3]:
            say('FAILED: %s\n%s' % (src, text[-2000:]))
        raise SystemExit('%d file(s) did not compile' % len(failed))

    for lib in recipe['libraries']:
        path = os.path.join(out, *lib['lib'].split('/'))
        if os.path.exists(path):
            os.remove(path)
        code, text = run([ar, 'qcs', path] + [os.path.join(out, *o.split('/')) for o in lib['objs']])
        if code:
            raise SystemExit('ar failed for %s:\n%s' % (lib['lib'], text))

    exe = os.path.join(out, 'DarkSquadron.exe')
    rsp = os.path.join(out, 'link.rsp')
    with open(rsp, 'w') as f:           # a response file: the list of objects is long for a Windows command line
        for o in game_objs:
            f.write('"%s"\n' % o.replace('\\', '/'))
    say('linking...')
    # -static: no compiler DLL to carry around next to the exe
    code, text = run([cc, '@' + rsp] + recipe['link'] + ['-static', '-o', exe], cwd=out)
    if code:
        raise SystemExit('link failed:\n' + text[-4000:])
    say('built %s (%.1f MB)' % (exe, os.path.getsize(exe) / 1e6))
    return exe


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('xboxrecomp'); ap.add_argument('game'); ap.add_argument('out')
    ap.add_argument('--cc', default='gcc'); ap.add_argument('--ar', default='ar'); ap.add_argument('--jobs', type=int, default=0)
    a = ap.parse_args()
    build(a.xboxrecomp, a.game, a.out, a.cc, a.ar, a.jobs)
