"""Write install/build_recipe.json from a CMake + Ninja build of the port.

The port was developed as an xboxrecomp game project: its template
(templates/new-game/CMakeLists.txt in xboxrecomp) with src/ of this repository
as the sources, the generated code in src/recomp/gen, and the patched
xboxrecomp tree beside it. From such a build:

  ninja -C build -t commands DarkSquadron.exe > commands.txt
  python tools/make_recipe.py commands.txt XBOXRECOMP_DIR GAME_DIR > install/build_recipe.json

The installer needs neither CMake nor Ninja: install/build.py replays this
recipe. Write it again when a source file is added to the runtime or to the
game, or when the compile flags change. XBOXRECOMP_DIR and GAME_DIR are the
two folders as they appear in commands.txt; they become {X} and {G}.
"""
import json, os, shlex, sys


def main(commands, xdir, gdir):
    xdir = os.path.abspath(xdir)
    gdir = os.path.abspath(gdir)

    def portable(arg):
        """An argument with the two source trees named {X} and {G}."""
        for flag in ('-I', ''):
            if arg.startswith(flag) and os.path.isabs(arg[len(flag):]):
                p = os.path.normpath(arg[len(flag):])
                tail = arg[len(flag):]
                # keep the spelling after the tree's root ("mapping/.." stays as written)
                for root, name in ((xdir, '{X}'), (gdir, '{G}')):
                    if p == root or p.startswith(root + os.sep):
                        for spelt in (root, os.path.join(gdir, '..', os.path.basename(root))):
                            if tail.startswith(spelt):
                                return flag + name + tail[len(spelt):]
                        return flag + name + p[len(root):]
        return arg

    def objname(obj):
        """An object's name without the absolute path that CMake folds into it
        when the source lies outside the target's own folder."""
        for root, name in ((xdir, 'X'), (gdir, 'G')):
            obj = obj.replace(root + os.sep, os.sep + name + os.sep)
        return obj

    recipe = {
        'comment': 'The compile and link steps of the CMake build this port was tested with, made portable: '
                   '{X} = the patched xboxrecomp tree, {G} = the game project (src/ with the generated code in '
                   'src/recomp/gen). Written by tools/make_recipe.py from `ninja -t commands`.',
        'game_flags': None, 'game_sources': [], 'runtime': [], 'libraries': [], 'link': [],
    }
    for line in open(commands):
        for part in line.split(' && '):
            args = shlex.split(part)
            if not args or args[0] == ':':
                continue
            tool = os.path.basename(args[0])
            if tool.endswith('gcc') and '-c' in args:
                src = args[args.index('-c') + 1]
                obj = args[args.index('-o') + 1]
                flags = []
                skip = 0
                for a in args[1:]:
                    if skip:
                        skip -= 1
                    elif a in ('-MT', '-MF', '-o', '-c'):
                        skip = 1
                    elif a != '-MD':
                        flags.append(portable(a))
                if obj.startswith('CMakeFiles/DarkSquadron.dir/'):
                    if recipe['game_flags'] is None:
                        recipe['game_flags'] = flags
                    elif recipe['game_flags'] != flags:
                        raise SystemExit('the game sources are not all compiled with the same flags: ' + src)
                    if '/recomp/gen/' not in src.replace('\\', '/'):
                        recipe['game_sources'].append(portable(src))
                else:
                    recipe['runtime'].append({'src': portable(src), 'obj': objname(obj), 'flags': flags})
            elif tool.endswith('ar') and len(args) > 3:
                recipe['libraries'].append({'lib': args[2], 'objs': [objname(o) for o in args[3:]]})
            elif tool.endswith('gcc'):
                skip = 0
                for a in args[1:]:
                    if skip:
                        skip -= 1
                    elif a == '-o':
                        skip = 1
                    elif a.startswith('CMakeFiles/DarkSquadron.dir/') or a.startswith('-Wl,--out-implib'):
                        continue        # the objects are listed by build.py; no import library for an exe
                    else:
                        recipe['link'].append(a)
    json.dump(recipe, sys.stdout, indent=1)
    sys.stdout.write('\n')


if __name__ == '__main__':
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    main(*sys.argv[1:])
