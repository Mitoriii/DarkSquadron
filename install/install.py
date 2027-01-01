#!/usr/bin/env python3
"""Build the PC version of the Dark Squadron prototype from your own copy of it.

    python install.py [PROTOTYPE_DIR] [options]

PROTOTYPE_DIR is the folder that holds darksquadron_prototype.xbe and the
`data` folder of the 30 June 2004 prototype. Nothing in it is changed: the
installer adds DarkSquadron.exe, Launch.bat, README.txt and the `campaign`,
`menu`, `music` and `voices` folders next to them (or in --out).

DarkSquadronLauncher.exe (launcher/gui) is the window over this program: it
runs it with --progress and reads what it prints.

What it does, in order (about 20 minutes, most of it compiling):
  1. checks that the executable is the prototype this port was made for;
  2. fetches the xboxrecomp recompiler (one fixed version) and applies
     patches/xboxrecomp-darksquadron.patch to it;
  3. finds a C compiler (MinGW-w64 GCC); on Windows, downloads the one the
     port was tested with, once;
  4. translates the prototype's executable to C with the recompiler, and
     applies the hand corrections of tools/apply_gen_fixes.py;
  5. compiles that code together with src/ (the port's own code);
  6. rebuilds the campaign's space level from the prototype's data;
  7. puts the result next to the prototype.

With --trilogy, the folder of the player's own copy of the "Trilogy" build, it
also makes menu/bridge.pak from it: START then opens the Star Destroyer's
bridge. Without it, START opens a list of the missions. The Rebel soldiers of
the second mission come from it too; without it, that mission has gun turrets only.

No file of the prototype is distributed with this installer, and none of the
code translated from it: both are produced on your machine from your copy.

Needs Python 3.10 or later with the `capstone` package (Install.bat takes care
of both on Windows).
"""
import argparse, hashlib, math, os, shutil, subprocess, sys, threading, time, urllib.request, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, 'tools'))

XBE_SHA256 = '3541693faee94197c5e710bd29d185b56100666d7c2f7172daab25ec6645e269'
XBOXRECOMP_COMMIT = 'e71693bb389e604cefd2f39dc35cc18b1a8ff5c2'      # v0.19.0
XBOXRECOMP_URL = 'https://github.com/sp00nznet/xboxrecomp/archive/%s.zip' % XBOXRECOMP_COMMIT
# The compiler the port was built and tested with is GCC 13 with the MSVCRT
# runtime; this is the same one, built for Windows by the WinLibs project.
GCC_URL = ('https://github.com/brechtsanders/winlibs_mingw/releases/download/13.2.0posix-18.1.5-11.0.1-msvcrt-r8/'
           'winlibs-x86_64-posix-seh-gcc-13.2.0-mingw-w64msvcrt-11.0.1-r8.zip')
T0 = time.time()


def say(text):
    print('[%4d s] %s' % (time.time() - T0, text), flush=True)


def stop(text):
    raise SystemExit('\nSTOPPED: ' + text)


def wrong(which, text):
    """A folder the player gave is not the right one. `which`: prototype or trilogy."""
    if PROGRESS.on:
        print('wrong-input %s %s' % (which, ' '.join(text.split())), flush=True)
    stop(text)


class Progress:
    """--progress: lines a program can follow, besides the text.
         step N               what is being done, one of STEPS
         progress 0.42 text   how far along the whole installation is
       (`progress` and `wrong-input` are the lines RecompLauncher reads.)
       The shares come from the time each part takes. Within a part that says nothing
       until it ends, the number creeps forward on the time the part is expected to take."""
    STEPS = (('check', 1), ('tools', 24), ('translate', 34), ('compile', 38), ('files', 3))

    def __init__(self):
        self.on, self.step, self.base, self.span, self.last, self.lock = False, 0, 0.0, 0.0, 0.0, threading.Lock()

    def start(self, name):
        total = float(sum(w for _, w in self.STEPS))
        i = [n for n, _ in self.STEPS].index(name)
        self.base, self.span = sum(w for _, w in self.STEPS[:i]) / total, self.STEPS[i][1] / total
        if self.on:
            print('step %d' % (i + 1), flush=True)

    def at(self, part, text):
        """`part`: 0 to 1, of the current step."""
        with self.lock:
            self.last = max(self.last, min(0.999, self.base + self.span * min(1.0, part)))
            if self.on:
                print('progress %.4f %s' % (self.last, text), flush=True)

    def during(self, a, b, seconds, text):
        """Context: goes from a towards b of the current step, about `seconds` long."""
        return _Creep(self, a, b, seconds, text)


class _Creep:
    def __init__(self, *a):
        self.p, self.a, self.b, self.seconds, self.text = a
        self.end = threading.Event()

    def __enter__(self):
        self.p.at(self.a, self.text)
        def run():
            t = time.time()
            while not self.end.wait(1.0):
                self.p.at(self.a + (self.b - self.a) * (1 - math.exp(-1.8 * (time.time() - t) / self.seconds)), self.text)
        self.thread = threading.Thread(target=run, daemon=True)
        if self.p.on:
            self.thread.start()

    def __exit__(self, *exc):
        self.end.set()
        if self.p.on:
            self.thread.join()
        if exc[0] is None:
            self.p.at(self.b, self.text)


PROGRESS = Progress()


def download(url, dest, what, a=0.0, b=0.0):
    if os.path.exists(dest) and os.path.getsize(dest) > 0:
        return dest
    say('downloading %s...' % what)
    tmp = dest + '.part'
    req = urllib.request.Request(url, headers={'User-Agent': 'darksquadron-installer'})
    try:
        with urllib.request.urlopen(req, timeout=60) as r, open(tmp, 'wb') as f:
            total = int(r.headers.get('Content-Length') or 0); got = 0; shown = 0
            while True:
                block = r.read(1 << 20)
                if not block:
                    break
                f.write(block); got += len(block)
                if total and b:
                    PROGRESS.at(a + (b - a) * got / total, 'Downloading %s: %d of %d MB' % (what.split(' (')[0], got >> 20, total >> 20))
                if total and got * 10 // total > shown:
                    shown = got * 10 // total
                    say('  %d%% of %d MB' % (shown * 10, total >> 20))
        if total and got != total:
            raise OSError('the connection was cut after %d of %d MB' % (got >> 20, total >> 20))
    except Exception as e:
        stop('could not download %s\n  %s\n  %s\nDownload it yourself and pass it to the installer (see --help).' % (what, url, e))
    os.replace(tmp, dest)
    return dest


def stamp_of(*paths):
    """A fingerprint of some files: what was made from them is made again when it changes."""
    h = hashlib.sha256()
    for p in paths:
        with open(p, 'rb') as f:
            h.update(f.read())
    return h.hexdigest()


def stamped(marker, stamp):
    try:
        with open(marker) as f:
            return f.read().strip() == stamp
    except OSError:
        return False


PATCH = os.path.join(REPO, 'patches', 'xboxrecomp-darksquadron.patch')


def find_prototype(given):
    """(folder, path of the executable)."""
    seen = []
    if given:
        given = given.strip().strip('"').strip()        # a path typed with a backslash before its closing quote
        if os.path.isfile(given):                       # the executable itself was given (or dropped on Install.bat)
            given = os.path.dirname(os.path.abspath(given))
    for d in [given, os.getcwd(), os.path.dirname(REPO), REPO]:
        if not d:
            continue
        d = os.path.abspath(d); seen.append(d)
        for name in ('darksquadron_prototype.xbe', 'default.xbe'):
            xbe = os.path.join(d, name)
            if os.path.isfile(xbe) and os.path.isfile(os.path.join(d, 'data', 'lvlPack00.dat')):
                return d, xbe
        if given:
            break
    wrong('prototype', 'the prototype was not found. Looked for darksquadron_prototype.xbe and a data folder in:\n  ' + '\n  '.join(seen)
         + '\nGive the folder that holds them: install.py "D:\\path\\to\\the prototype"')


def check_xbe(xbe):
    h = hashlib.sha256()
    with open(xbe, 'rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            h.update(block)
    if h.hexdigest() != XBE_SHA256:
        wrong('prototype', '%s is not the executable this port was made for (the 30 June 2004 prototype).\n'
             '  SHA-256 expected %s\n  SHA-256 found    %s' % (xbe, XBE_SHA256, h.hexdigest()))


def get_xboxrecomp(work, zip_given):
    root = os.path.join(work, 'xboxrecomp')
    marker = os.path.join(root, '.darksquadron-patched')
    stamp = stamp_of(PATCH)
    if stamped(marker, stamp):
        say('recompiler: already there and patched')
        return root
    for old in (root, os.path.join(work, 'obj')):       # another version of the patch: start over
        if os.path.exists(old):
            shutil.rmtree(old)
    z = zip_given or download(XBOXRECOMP_URL, os.path.join(work, 'xboxrecomp-%s.zip' % XBOXRECOMP_COMMIT[:8]), 'the xboxrecomp recompiler (5 MB)', 0.0, 0.05)
    say('unpacking the recompiler and applying the patch...')
    tmp = os.path.join(work, 'xboxrecomp.tmp')
    if os.path.exists(tmp):
        shutil.rmtree(tmp)
    with zipfile.ZipFile(z) as f:
        f.extractall(tmp)
    inner = [d for d in os.listdir(tmp) if os.path.isdir(os.path.join(tmp, d))]
    if len(inner) != 1:
        stop('unexpected contents in ' + z)
    os.rename(os.path.join(tmp, inner[0]), root)
    shutil.rmtree(tmp)
    import unidiff
    try:
        n = len(unidiff.apply_patch(PATCH, root))
    except ValueError as e:
        stop('the patch does not apply to this copy of xboxrecomp: %s\nThe installer needs commit %s.' % (e, XBOXRECOMP_COMMIT))
    with open(marker, 'w') as f:
        f.write(stamp + '\n')
    say('recompiler: %d files patched' % n)
    return root


def find_compiler(work, cc, ar, gcc_zip):
    """(cc, ar): the ones given; else on Windows the compiler the port was tested with,
    downloaded once into the work folder (whatever other GCC the PC may have: a newer
    one may refuse the translated code or build something that was never tried);
    else, on Linux, the MinGW-w64 cross compiler of the system."""
    def works(c):
        try:
            p = subprocess.run([c, '-dumpmachine'], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
            return p.returncode == 0 and b'mingw' in p.stdout
        except OSError:
            return False
    if cc:
        if not works(cc):
            stop('%s is not a MinGW-w64 GCC (gcc -dumpmachine should say x86_64-w64-mingw32)' % cc)
        return cc, ar or ('ar' if os.path.basename(cc).startswith('gcc') else cc[:-3] + 'ar')
    local = os.path.join(work, 'mingw64', 'bin')
    # written once the archive is wholly unpacked: an installation stopped halfway starts it again
    unpacked = os.path.join(work, 'mingw64', '.unpacked')
    candidates = [(os.path.join(local, 'gcc.exe'), os.path.join(local, 'ar.exe'))] if os.path.exists(unpacked) else []
    if os.name != 'nt':
        candidates += [('x86_64-w64-mingw32-gcc', 'x86_64-w64-mingw32-ar'), ('gcc', 'ar')]
    for c, a in candidates:
        if works(c):
            p = subprocess.run([c, '-dumpmachine'], stdout=subprocess.PIPE)
            if b'x86_64' in p.stdout:
                return c, a
    if os.name != 'nt' and not gcc_zip:
        stop('no MinGW-w64 GCC found. Install one (Debian/Ubuntu: apt install gcc-mingw-w64-x86-64) or pass --cc.')
    z = gcc_zip or download(GCC_URL, os.path.join(work, 'winlibs-gcc-13.2.0.zip'), 'the GCC compiler (WinLibs build, 216 MB)', 0.05, 0.6)
    say('unpacking the compiler (about 1 GB, a few minutes)...')
    try:
        with zipfile.ZipFile(z) as f:
            names = f.infolist()
            for i, m in enumerate(names):
                f.extract(m, work)
                if i % 100 == 0:
                    PROGRESS.at(0.6 + 0.4 * i / len(names), 'Unpacking the compiler')
    except (OSError, zipfile.BadZipFile) as e:
        stop('could not unpack the compiler into %s\n  %s\nIf the archive is damaged, delete it and start again. '
             'If a path is too long for Windows, move this folder nearer to the root of the disk, or pass --work C:\\ds-build.' % (work, e))
    c = os.path.join(local, 'gcc.exe')
    if not works(c):
        stop('the compiler does not run after unpacking: ' + c)
    with open(unpacked, 'w') as f:
        f.write(GCC_URL + '\n')
    return c, os.path.join(local, 'ar.exe')


def recompile(xroot, xbe, gen, work):
    """The stages of the recompiler; each leaves its results under the xboxrecomp tree."""
    try:
        import capstone  # noqa: F401
    except ImportError:
        stop('the Python package "capstone" is missing: pip install capstone (or use Install.bat)')
    done = os.path.join(gen, '.complete')
    tools = os.path.join(REPO, 'tools')
    stamp = stamp_of(PATCH, os.path.join(tools, 'apply_gen_fixes.py'), os.path.join(tools, 'gen_renames.json'))
    if stamped(done, stamp):
        say('translated code: already there')
        return
    if os.path.exists(gen):
        shutil.rmtree(gen)
    os.makedirs(gen)
    env = dict(os.environ, RECOMP_JT_MAX='1024', PYTHONIOENCODING='utf-8', PYTHONUTF8='1')
    analysis = os.path.join(work, 'prototype_analysis.json')
    stages = ((0.01, 10, 'reading the executable', ['-m', 'tools.xbe_parser', xbe, '--json', analysis, '--quiet']),
              (0.55, 180, 'disassembling it (3 minutes)', ['-m', 'tools.disasm', xbe, '--analysis-json', analysis]),
              (0.60, 20, 'identifying functions', ['-m', 'tools.func_id', xbe]),
              (0.65, 20, 'working out calling conventions', ['-m', 'tools.abi_analysis', xbe]),
              (0.98, 120, 'translating to C (2 minutes)', ['-m', 'tools.recomp', xbe, '--all', '--split', '250', '--gen-dir', gen,
                                                '-o', os.path.join(work, 'recomp-report')]))
    before = 0.0
    for upto, seconds, what, args in stages:
        say(what + '...')
        log = os.path.join(work, 'log-%s.txt' % args[1].split('.')[1])
        with open(log, 'wb') as f, PROGRESS.during(before, upto, seconds, what[0].upper() + what[1:]):
            code = subprocess.run([sys.executable] + args, cwd=xroot, env=env, stdout=f, stderr=subprocess.STDOUT).returncode
        before = upto
        if code:
            tail = open(log, 'rb').read()[-1500:].decode('utf-8', 'replace')
            stop('%s failed (the whole output is in %s):\n%s' % (args[1], log, tail))
    import apply_gen_fixes
    apply_gen_fixes.main(gen)
    with open(done, 'w') as f:
        f.write(stamp + '\n')


def ask(what):
    """Double-clicked without the launcher: the folder is typed, or dropped on the window."""
    try:
        return input(what + '\n> ').strip().strip('"').strip()
    except EOFError:
        return ''


def own_game_folder(proto, xbe, out):
    """The `game` folder, a copy of the prototype's data that the game runs on. Launch.bat
    makes it too if it is missing; made here, --out can be anywhere."""
    game = os.path.join(out, 'game')
    if os.path.isfile(os.path.join(game, 'default.xbe')):
        return
    say('copying the prototype\'s data into the game folder (480 MB)...')
    src, dst = os.path.join(proto, 'data'), os.path.join(game, 'data')
    os.makedirs(dst, exist_ok=True)
    names = [n for n in sorted(os.listdir(src)) if os.path.isfile(os.path.join(src, n))]
    for i, n in enumerate(names):
        PROGRESS.at(0.3 + 0.6 * i / len(names), 'Copying the game data')
        shutil.copyfile(os.path.join(src, n), os.path.join(dst, n))
    jamie = os.path.join(proto, 'last-user-jamie.txt')
    if os.path.isfile(jamie):
        shutil.copyfile(jamie, os.path.join(game, 'last-user-jamie.txt'))
    shutil.copyfile(xbe, os.path.join(game, 'default.xbe'))     # last: Launch.bat looks for it to know the folder is complete


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('prototype', nargs='?', help='folder with darksquadron_prototype.xbe and data')
    ap.add_argument('--trilogy', default=os.environ.get('DS_INSTALL_TRILOGY'), help='folder of your copy of the Trilogy build (bData.pool, gTexPool.cData, lvlPack01...), for the bridge and the soldiers of mission 2; optional')
    ap.add_argument('--progress', action='store_true', help='also print lines for a program to follow (used by the launcher)')
    ap.add_argument('--out', default=os.environ.get('DS_INSTALL_OUT'), help='where to put the game (default: the prototype folder)')
    ap.add_argument('--work', default=os.environ.get('DS_INSTALL_WORK') or os.path.join(REPO, 'build'), help='folder for downloads and intermediate files (default: build, about 3 GB)')
    ap.add_argument('--cc', help='MinGW-w64 gcc to use (default: on Windows the tested one, downloaded; on Linux x86_64-w64-mingw32-gcc)')
    ap.add_argument('--ar', help='its ar')
    ap.add_argument('--jobs', type=int, default=0, help='files compiled at a time (default: one per processor, 8 at most)')
    ap.add_argument('--xboxrecomp-zip', help='the recompiler archive, if you downloaded it yourself: ' + XBOXRECOMP_URL)
    ap.add_argument('--gcc-zip', help='the compiler archive, if you downloaded it yourself: ' + GCC_URL)
    a = ap.parse_args()
    PROGRESS.on = a.progress or os.environ.get('DS_INSTALL_PROGRESS') == '1'
    for stream in (sys.stdout, sys.stderr):
        if PROGRESS.on:                 # read by a program: UTF-8, whatever the console's own code page
            stream.reconfigure(encoding='utf-8', errors='replace')
    a.prototype = a.prototype or os.environ.get('DS_INSTALL_PROTOTYPE')

    if sys.version_info < (3, 10):
        stop('Python 3.10 or later is needed (this is %s)' % sys.version.split()[0])
    if not a.prototype and not PROGRESS.on and sys.stdin and sys.stdin.isatty():
        a.prototype = ask('Folder of the prototype (it holds darksquadron_prototype.xbe and data):')
        a.trilogy = a.trilogy or ask('Folder of the Trilogy build, for the Star Destroyer\'s bridge and the soldiers of mission 2 (optional, Enter to skip):')
    PROGRESS.start('check')
    PROGRESS.at(0, 'Checking your files')
    proto, xbe = find_prototype(a.prototype)
    say('prototype: ' + proto)
    check_xbe(xbe)
    out = os.path.abspath(a.out or proto)
    work = os.path.abspath(a.work)
    os.makedirs(work, exist_ok=True)
    os.makedirs(out, exist_ok=True)
    pak = None
    trilogy = None                      # its data folder, once checked
    if a.trilogy:                       # now, not after 20 minutes: a wrong folder is said at once
        import bridge_from_trilogy
        say('making the bridge from ' + a.trilogy)
        pak = os.path.join(work, 'bridge.pak')
        try:
            trilogy = bridge_from_trilogy.find(a.trilogy.strip().strip('"').strip())
            bridge_from_trilogy.make(trilogy, pak, say)
        except bridge_from_trilogy.NotTrilogy as e:
            wrong('trilogy', str(e))

    PROGRESS.start('tools')
    PROGRESS.at(0, 'Getting the tools')
    xroot = get_xboxrecomp(work, a.xboxrecomp_zip)
    cc, ar = find_compiler(work, a.cc, a.ar, a.gcc_zip)
    say('compiler: ' + cc)

    game = os.path.join(work, 'game')
    src = os.path.join(game, 'src')
    os.makedirs(src, exist_ok=True)
    for name in os.listdir(os.path.join(REPO, 'src')):
        if name.endswith(('.c', '.h')):
            ours, theirs = os.path.join(REPO, 'src', name), os.path.join(src, name)
            if not os.path.exists(theirs) or open(ours, 'rb').read() != open(theirs, 'rb').read():
                shutil.copyfile(ours, theirs)       # a new date: what depends on it is compiled again
    PROGRESS.start('translate')
    recompile(xroot, xbe, os.path.join(src, 'recomp', 'gen'), work)

    PROGRESS.start('compile')
    PROGRESS.at(0, 'Compiling')
    import build
    exe = build.build(xroot, game, os.path.join(work, 'obj'), cc, ar, a.jobs, say,
                      lambda n, of: PROGRESS.at(0.95 * n / of, 'Compiling: %d of %d files' % (n, of)))

    say('rebuilding the campaign\'s levels from the prototype\'s data%s...' % (' and the Trilogy build' if trilogy else ''))
    PROGRESS.start('files')
    PROGRESS.at(0, 'Putting the game in place')
    import build_levels
    build_levels.main(os.path.join(proto, 'data'), os.path.join(out, 'campaign'), trilogy)
    # copyfile, not copy2: the contents are all that matters, and copy2 goes through a
    # Windows call (CopyFile2) that Wine 9 does not have
    try:
        shutil.copyfile(exe, os.path.join(out, 'DarkSquadron.exe'))
    except PermissionError:
        stop('DarkSquadron.exe could not be written in %s. Close the game if it is running, and check that this folder is not read-only.' % out)
    for name in ('Launch.bat', 'README.txt'):
        shutil.copyfile(os.path.join(REPO, 'launcher', name), os.path.join(out, name))
    menu = os.path.join(REPO, 'launcher', 'menu')      # the main menu's logo and music; a background.png or a music.ogg already there stays
    os.makedirs(os.path.join(out, 'menu'), exist_ok=True)
    for name in os.listdir(menu):
        if name == 'music.ogg' and os.path.exists(os.path.join(out, 'menu', name)):
            continue                                  # the player's own choice of music
        shutil.copyfile(os.path.join(menu, name), os.path.join(out, 'menu', name))
    voices = os.path.join(REPO, 'launcher', 'voices')  # the radio voice, one file a line
    os.makedirs(os.path.join(out, 'voices'), exist_ok=True)
    for name in os.listdir(voices):
        shutil.copyfile(os.path.join(voices, name), os.path.join(out, 'voices', name))
    music = os.path.join(REPO, 'launcher', 'music')    # the missions' music, mission-1.ogg to mission-8.ogg: the player's own
    os.makedirs(os.path.join(out, 'music'), exist_ok=True)
    for name in os.listdir(music) if os.path.isdir(music) else []:
        if name.endswith('.ogg'):
            shutil.copyfile(os.path.join(music, name), os.path.join(out, 'music', name))
    if pak:
        shutil.copyfile(pak, os.path.join(out, 'menu', 'bridge.pak'))
    own_game_folder(proto, xbe, out)
    PROGRESS.last = 1.0
    if PROGRESS.on:
        print('progress 1 Done', flush=True)
    say('done. Double-click Launch.bat in ' + out)


if __name__ == '__main__':
    main()
