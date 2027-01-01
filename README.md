<p align="center">
  <img src=".github/dark-squadron-logo.png" alt="Star Wars: Dark Squadron" width="800">
</p>

# Dark Squadron on PC

A PC port of the *Star Wars: Dark Squadron* Xbox prototype of 30 June 2004 (Factor 5),
made by static recompilation, with a campaign of seven missions built from what the
prototype contains: **Operation Sandstorm**.

This repository holds the port's own code, its tools and an installer. It holds **no file
of the prototype and none of the code translated from it**: the installer produces both on
your machine, from your own copy of the prototype.

## What you need

- Your own copy of the prototype: `darksquadron_prototype.xbe` and its `data` folder
  (SHA-256 of the executable: `3541693f…6645e269`; the installer checks it).
- Optional: your own copy of the "Trilogy" build (`bData.pool`, `gTexPool.cData`,
  `lvlPack00` to `lvlPack13`...). With it, START opens the bridge of a Star Destroyer,
  with Darth Vader and one hologram for each mission. Without it, START opens a list.
  The soldiers and the guns of Ground Assault come from it too; without it, the prototype's
  own turbolasers hold the streets.
- Windows 10 or 11, 64-bit, with a graphics card that does OpenGL 2.1 (a software renderer
  is there as a reference, far too slow to play).
- About 4 GB of free disk space for the build, and an Internet connection the first time.

## Installing

**Windows, with the launcher.** Unpack the archive of the latest
[release](https://github.com/Mitoriii/DarkSquadron/releases), which holds `DarkSquadronLauncher.exe`,
into a folder of its own and start that program. It asks for the prototype's folder, for the
Trilogy build's if you have it, and for where to put the game; it checks them, installs, and
has a PLAY button. A folder can also be dropped on its window. Windows may warn about an
unknown publisher, as the program is not signed: More info, then Run anyway.

The launcher is built from `launcher/gui` (`launcher/gui/build.sh`, on Linux with MinGW-w64).
It is not in the repository itself, like any executable.
To publish a version, push its number as a tag (`git tag 0.54.0 && git push origin 0.54.0`):
[a workflow](.github/workflows/release.yml) builds the launcher and puts the archive in the
[releases](https://github.com/Mitoriii/DarkSquadron/releases).

**Windows, without it.** Download this repository (Code > Download ZIP), unpack it, then
double-click `Install.bat`, which asks for the folders, or drag the prototype's folder onto
it, or run:

```
Install.bat "D:\path\to\the folder with darksquadron_prototype.xbe and data" --trilogy "D:\path\to\Trilogy"
```

It downloads what it needs into a `build` folder next to it (Python through
[uv](https://github.com/astral-sh/uv), the [xboxrecomp](https://github.com/sp00nznet/xboxrecomp)
recompiler at one fixed version, and GCC 13 from [WinLibs](https://winlibs.com/)), translates
the prototype's executable to C, compiles it with the port's code, rebuilds the campaign's
space level from the prototype's data, and puts `DarkSquadron.exe`, `Launch.bat`,
`README.txt` and the `campaign`, `menu`, `music`, `voices` and `game` folders next to the
prototype, or in the folder given with `--out`. Count 20 minutes. The prototype's own files
are not modified. With the Trilogy build, it also makes `menu/bridge.pak` from your copy.

**Linux** (the result is a Windows executable, which also runs under Wine):

```
sudo apt install gcc-mingw-w64-x86-64 python3-capstone
./install.sh "/path/to/the prototype"
```

Then double-click `Launch.bat` in the prototype's folder. [launcher/README.txt](launcher/README.txt)
describes the missions, the keys and the gamepad.

## Operation Sandstorm

Seven missions flown for the Empire, with radio lines, time limits, a result screen and
bronze, silver and gold medals. The text is drawn by the game itself, in its own font.

| # | Mission | Craft | Level |
|---|---------|-------|-------|
| 1 | First Strike | TIE Fighter | the city and its sensor balloons |
| 2 | Ground Assault | AT-ST | the streets of the city |
| 3 | Furball at Dusk | TIE Interceptor | the dogfight at sunset |
| 4 | Night Hunt | TIE Advanced | the desert at night |
| 5 | Gunner's Chair | shuttle gun port | the space battle |
| 6 | Safe Passage | Lambda shuttle | the space battle |
| 7 | Fleet Action | TIE Advanced | the space battle |

The space battle is the prototype's own two-player level (`prototype_online03`), which the
single-player game never loads. `tools/build_levels.py` puts it in place of the empty
level of the shuttle, using only data from the prototype. The missions are defined in one
table in [src/ds_campaign.c](src/ds_campaign.c); [docs/MISSIONS.md](docs/MISSIONS.md) says
how to change one or add one. The prototype's levels can still be flown as they are
("free flight" in the F1 menu).

## What is in this repository

| Path | What |
|------|------|
| `Install.bat`, `install.sh`, `install/` | the installer: `install.py` runs the steps, `build.py` compiles and links following `build_recipe.json`, `unidiff.py` applies the patch |
| `patches/xboxrecomp-darksquadron.patch` | changes to xboxrecomp v0.19.0 (commit `e71693bb`): an OpenGL renderer for the NV2A push buffer, gamepad and keyboard input, sound, file and timing fixes, the in-game menu |
| `src/` | the port's own code: `main.c` (start-up), `ds_fixes.c` (corrections and additions, as wrappers around functions of the game), `ds_interp.c` (a small x86 interpreter for routines the game loads with its models), `ds_campaign.c` (missions, medals, menu entries, and an automatic test pilot) |
| `tools/` | `apply_gen_fixes.py` and `gen_renames.json` (hand corrections to the translated code), `build_levels.py` and `lvbuild.py` (level packs), and tools to read the prototype's data |
| `tools/dev/` | the test rig used during development (Linux, Wine, Xvfb): scripts that play a mission with the test pilot, capture the screen, catch a freeze |
| `launcher/` | `Launch.bat`, `README.txt`, music, voices: what is put next to the game |
| `launcher/gui/` | `DarkSquadronLauncher.exe`, the window over the installer |
| `docs/` | how the port works, what was found in the prototype, the missions |
| `LICENSE`, `LICENSES/` | the GPL 3 for the port's code; the MIT and LGPL 2.1 texts for what comes from xboxrecomp and xemu |

## How it works, briefly

xboxrecomp translates the 7 MB Xbox executable into about 120 MB of C (34,837 functions),
which is compiled with a runtime that stands in for the console: kernel calls, the NV2A
graphics chip, the sound chip, the USB gamepad. The prototype then runs as a native Windows
program, at its own 60 frames a second. Where the port changes what the game does, it wraps
one of the game's functions: the translated function is renamed `…_orig` and a function of
the same name in `src/ds_fixes.c` takes its place. [docs/PORT_NOTES.md](docs/PORT_NOTES.md)
has the details.

## State of testing

- The missions were played by an automatic pilot (`DS_TEST_BOT`), under Wine, on the
  executable the installer builds: each mission reaches its result screen and leads to the
  next ([docs/MISSIONS.md](docs/MISSIONS.md) has the runs). They have not been tuned by
  people playing them yet: time limits and hit points are first settings.
- A freeze that hit about one mission in ten was traced to a list of the game that two
  threads edited at once, and corrected. If the game does stop drawing, it writes where
  each of its threads is into `log.txt` ([docs/PORT_NOTES.md](docs/PORT_NOTES.md)).
- Earlier builds of the executable were played on a Windows PC with the OpenGL renderer.
- The installer was run from an empty folder on Linux. `Install.bat` was run under Wine,
  with the Windows tools it fetches (uv, Python for Windows, the WinLibs compiler) and a
  prototype folder with spaces in its name: the translated code is the same as on Linux,
  line ends aside, the campaign's level pack is identical byte for byte, and the game it
  built was played from `Launch.bat` (a mission with its result screen and the start of the next, then a whole mission by the test pilot). One fault that only
  shows on Windows was found and corrected that way: the recompiler writes Windows line
  ends there, which the hand corrections did not expect. `Install.bat` has not been run
  on a real Windows PC yet, and its first lines, which download uv with `curl` and
  `tar`, could not be tried under Wine.
- The launcher was run under Wine: a whole installation from its window, stopped and
  resumed, then PLAY. The bridge it made from the Trilogy build is the file the port was
  tested with, byte for byte. It has not been run on a real Windows PC yet.
- Known problems are listed at the end of [launcher/README.txt](launcher/README.txt).

## Licences and credits

- The port's own code in this repository is under the GPL, version 3 (see `LICENSE`).
- [xboxrecomp](https://github.com/sp00nznet/xboxrecomp) is by sp00nz and contributors,
  under the MIT licence, with parts taken from [xemu](https://github.com/xemu-project/xemu)
  under the LGPL 2.1 or later. The installer downloads it; three things here come from it
  and keep its licences, whose texts are in `LICENSES/`:
  - `src/main.c` and `src/recomp_manual.c` started from its project template (MIT);
  - `patches/xboxrecomp-darksquadron.patch` quotes the lines it changes. They are MIT,
    except those of `src/apu/apu_vp.c`, which xboxrecomp took from xemu (LGPL 2.1 or
    later, (c) 2012 espes, 2018-2019 Jannik Vogel, 2019-2025 Matt Borgerson); the changes
    to that file are offered under the same licence.
- The launcher uses [Dear ImGui](https://github.com/ocornut/imgui) by Omar Cornut (MIT, text in
  `LICENSES/`), `stb_image.h`, and the Rajdhani typeface by the Indian Type Foundry (SIL Open
  Font License, text in `launcher/gui/fonts/`). Its idea comes from the launcher of
  [Red Two](https://github.com/gminustwo/red_two).
- *Star Wars: Dark Squadron* was a Factor 5 project for LucasArts. This is a fan
  preservation project, not affiliated with or endorsed by Lucasfilm, Disney or Factor 5.
  Star Wars and its names are trademarks of their owners. The prototype was dumped and
  recovered by donhonk, MrPinball64 and Dink, and documented on Hidden Palace.
