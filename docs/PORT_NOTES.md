# Notes on the port

What was done to make the 30 June 2004 prototype run on a PC, and what was learned about
the game on the way. Addresses are those of the prototype's executable.

## The approach

[xboxrecomp](https://github.com/sp00nznet/xboxrecomp) (v0.19.0) translates the Xbox
executable to C, function by function, and supplies a runtime that plays the console:
kernel, NV2A graphics chip, sound chip, USB. The Xbox's memory is mapped at its own
addresses, so a guest address is a host address.

The steps, as `install/install.py` runs them:

```
python -m tools.xbe_parser  game.xbe --json analysis.json
python -m tools.disasm      game.xbe --analysis-json analysis.json     # 3 min
python -m tools.func_id     game.xbe
python -m tools.abi_analysis game.xbe
RECOMP_JT_MAX=1024 python -m tools.recomp game.xbe --all --split 250 --gen-dir gen
python tools/apply_gen_fixes.py gen
```

The result is the same from one run to the next, and from Linux to Windows apart from
the line ends: 143 files, 34,837 functions. (On Windows the recompiler writes CR LF;
`apply_gen_fixes.py` reads either and writes LF.)

The installer compiles with one compiler, GCC 13 with the MSVCRT runtime: the Debian
cross compiler on Linux, the same version built by WinLibs on Windows, downloaded once
whatever other GCC the PC may have. `install/build_recipe.json` holds the compile and link
commands of the CMake build the port was tested with, so neither CMake nor Ninja is needed.
On Linux a newer cross compiler may be the one installed: every file of the build was
checked with GCC 13 against what GCC 14 turns into errors (calls without a declaration,
integer and pointer mix-ups), syntax only. The port was never built with GCC 14 itself.
The repository's `.gitattributes` switches off every conversion of line ends: the patch
must match the recompiler's sources byte for byte.

### Wrapping a function of the game

`tools/gen_renames.json` lists 57 functions. `apply_gen_fixes.py` renames each to
`sub_XXXXXXXX_orig` in the generated code, and `src/ds_fixes.c` defines a function with
the original name, which does its work and calls the original (or not). In a wrapper the
arguments are on the guest stack at `MEM32(g_esp + 4…)`, `this` is in `g_ecx`, the result
goes in `g_eax`, and `MEM32(g_esp)` is the caller's return address. `ds_call(fn, ecx, edx,
nargs, args)` calls a function of the game from host code.

### What the patch adds to xboxrecomp

- **A renderer on the graphics card** (`src/kernel/nv2a_gl.inc`, `RECOMP_GL=1`): OpenGL
  2.1 with GLSL 1.20 shaders generated from the NV2A register combiners. Vertices are still
  transformed on the CPU (vertex programs are interpreted). Surfaces are framebuffer
  objects, one per guest address, read back when the game flips or samples a surface.
  A layer (`cg_*`) sends the driver only the state that changed: the city draws 12,000
  batches a frame and went from 10 to 60 frames a second on a real card with it.
- The software rasteriser was kept as a reference (`RECOMP_GL` unset).
- **Speed**: `NV097_NO_OPERATION` with value 8 ("DXT1 noise enable"), sent hundreds of
  times a frame, was treated as a software interrupt that stopped the GPU executor each
  time; it is ignored. The game's time step is measured rather than assumed, and the flip
  is paced to 60 a second (`RECOMP_FLIP_PACING=1`).
- Fixes to surface clears with a channel mask, packed vertex formats, 1:5:5:5 surfaces,
  dot-product texture modes, guard-band clipping, asynchronous file writes, an emulated
  interrupt mask, A8L8 textures (the HUD's digits).
- **Input**: keyboard, XInput gamepads, and DirectInput gamepads (DualShock 4, DualSense)
  through the Windows joystick interface. `xbox_PadOverride()` lets host code drive the
  pad (the test pilot).
- **The in-game menu** (F1): a list drawn over the picture; picking an entry writes a
  line into a file the game reads at start, sets environment variables, and starts the
  program again on that level, in the same window.
- `RECOMP_JT_MAX` for the recompiler (longer jump tables), and a fix to the lifter.

### What `src/` adds

- `ds_interp.c`: the game loads small x86 routines with its models (animation poses) and
  calls them in its heap. They are not in the executable, so they are not translated: a
  small interpreter runs them.
- `ds_fixes.c`: thread-local storage read from the TEB instead of libgcc's emulation (the
  guest registers are thread-local, and this alone was a third of the frame time); a host
  lock around the game's display-list callbacks (the game masks interrupts to protect
  them, which means nothing here); the list of visibility tests kept sound (see "The
  freeze" below); asserts logged and ignored (`DS_ASSERT_CONTINUE=1`);
  sand on the ground of the AT-ST level; buildings lowered onto the ground and made solid
  for the walker; lines of text in the game's own font; the hooks the missions use.
- `ds_campaign.c`: the missions (see [MISSIONS.md](MISSIONS.md)).

## The prototype's data

- `X.dir` is a text table (name, offset, length, attribute; 128 = folder). Each entry of
  `X.dat` is one Adler-32 per 32,768-byte block of a zlib stream, then the stream. zlib at
  level 9 gives back the original bytes, so a pack can be rebuilt identically
  (`tools/lvbuild.py`).
- `data.dat` starts with a directory of resources (`resDir`: 76-byte records of name,
  unpacked size, `0x80000000 |` packed size, Adler-32 of the unpacked data). A changed
  level must have its record corrected or the game fails with an allocation of a negative
  size.
- A level file: `u32` start of data, then 20-byte section entries. Sections:
  `<Object>_dref` (models, as keys into `bData.pool`), `tpoolNN_tpi/_tpd` (textures),
  `dat` (objects), `dbg` (names), `spl` (splines), `registry` (light, fog, sky, space mode).
- The `dat` section: count at +4 and, at +8, a table of offsets relative to that table =
  the objects to create; count at +0x6C and, at +0x70, a table of offsets from the start of
  `dat`, indexed by serial number - 1 = everything that has a name.
- A record: type (u16) at +0, serial number +4, size +8, name +0xC, position +0x10,
  rotation in degrees +0x1C, scale +0x28. Per type, the executable has a table of field
  offsets (0x3C bytes per type from `0x669F04`): the team field (0 = Imperial, 1 = Rebel,
  2 = neutral) and a block starting with the "wait" switch (non-zero = not created yet;
  the game asks every frame through `sub_000F26E0`) and holding the hit points at +0x10.
- Types met: 47 and 138 TIEs, 52 Star Destroyer, 68 turbolaser, 70 balloon, 114 Rebel
  cruiser, 116 corvette, 122 A-wing, 123 B-wing, 124 X-wing, 125 Y-wing, 127 freighter,
  166 a flock (members come from another record, +0xC4, count at +0xC8, spline at +0x90), 0x60029 a box (centre, half sizes at
  +0x28), listed apart from the objects, at +0x4C of the header.
- The `registry` section is a tree of named values: a group starts with `0xFF`, an entry
  is a type byte, the length of its name, the name, a zero, and the value on the next
  4-byte boundary (type 7 a float, 8 a colour, 3 an integer). The empty shuttle level
  fogs everything between 38 and 1,300 units into light blue (`light/fog`): harmless in
  an empty level, but it drew every distant ship of the battle as a plain blue shape, so
  `tools/build_levels.py` turns that fog black and pushes it out to 60,000 units.
- Hidden levels: `prototype_online01..03` (two-player levels; 03 is the space battle used
  by the campaign), `bridge` (the Star Destroyer's bridge on foot: loads), `hangar` and
  `frontend` (do not load), `testTony`.

## The game at run time

- Live objects: tables at `0x9A92F0` (objects), `0x9A92FC` (nodes) and `0x9A9300`
  (generations). An object: team at +0xD0, hit points +0xD4 (maximum +0xD8), shields +0xDC,
  position +0x88, axes left +0x64, up +0x70, forward +0x7C, flags +0x13C (0x4000 = the
  player's craft, 0x400000 = already counted as destroyed, bit 2 = invulnerable).
- Damage: `sub_0011C0F0(this = handler, hit, …)` then `sub_0010A2E0`, which refuses
  friendly fire. A hit: attacker's id at +4, kind at +0xC (1 laser, 3 missile, 4 bomb,
  6 collision), damage at +0x14. The player's craft is different: it takes hits through
  `sub_0024D2C0`, which does not look at teams.
- Destruction: `sub_0024BD20(this = 0x67FA68, object, record, attacker)` is called for
  everything that is destroyed.
- Statistics per player at `MEM32(0x67FA68 + 4 * player)`: shots +4 and +8, hits +0x10,
  enemies destroyed by the player +0x18, lives lost +0x24, time played +0x28 (float).
  Lives at `0x9BCE00`; the player's craft number at `0x9EB8B4`, written before the level
  loads.
- End of level: `sub_000D4A10(level, success, stay)` then `sub_00014740`. The city's script
  calls it after four balloons; a mission swallows the call and decides itself.
- Text: the game's text object is 0x6C bytes (`sub_0006D870` constructor, `sub_0006DD00`
  position, `sub_0006EDD0` string, `sub_0006DF40` colour). The "Prestige" line of the HUD is
  created, refreshed and destroyed by three functions (`sub_002B0ED0`, `sub_002B0D10`,
  `sub_002B0FE0`); the missions' lines live and die with it.
- Pause menu (`uiGamePause.cpp`): set up each time it opens (`sub_002EE710`), byte
  `0x9ED571` = 1 while it is up. Its objectives are up to 15 lines of text (objects at
  `0x9ED704`) built by `sub_002EC030(level id)` from the table of texts (`textData.cpp`:
  `sub_000BE380` finds a key, `sub_000BE400` returns its record, text in UTF-16 at +0x94),
  keys `PauseMenu/Objectives/<id>/<n>`. `sub_002EC340` picks the id: the level's name if the
  table has it, else one of Rogue Squadron's (`l01` to `l10`, `b01`, `b02`, `b05`) by level
  number, `l01` for the prototype's levels. Bit masks: `0x9ED7FC` objective met (a tick
  instead of the bullet, another colour), `0x9ED800` objective hidden; the level scripts
  set them through `sub_002EBFA0(objective, state)`. In a mission the builder runs
  unchanged and `ds_campaign.c` answers its lookups with the mission's own lines.
  "Abort mission" calls the end of level with success 0 while the menu is up.
  START sets byte `0x9ED572`, the game slows to a stop over a few frames, and the picture
  it stops on stays behind the menu (a texture, handle at `0x9ED820`): the port's own
  lines of text are hidden from the moment START is pressed, so that they are not in it.
- Flying: left trigger brakes, right trigger boosts (TIE Advanced: 79, 141 and 197 units a
  second). The player's bolts travel about 1,000 units a second and die after 1,100 units.

## The freeze

For a long time the game froze about once in ten missions, picture still, sound playing.
A dump of the frozen game's threads showed it: two of them going round a list for ever,
one holding the lock that stands for the interrupt mask.

The list (`gx_FrameBufferVisibility`, head at `0x6F76EC`, next at +0xC) holds the pending
"can this point be seen" tests of lens flares and engine glows. `sub_000546A0` links a
test in when its pending byte (+6) is zero. The frame's walker `sub_000548D0` and the
"vis" callback `sub_000547B0`, which D3D calls from its interrupt when the GPU has the
answers, clear that byte and then unlink the test (`sub_00054620`). On the console nothing
runs between the two steps. Here the threads really run side by side: a test asked for
again in that gap was linked twice, and a list with a node linked twice closes on itself.

`src/ds_fixes.c` wraps the three functions: a test still listed is unlinked before it is
linked again, the walker and the callback leave a test alone if it became pending again
after they decided to drop it, the callback runs as a whole under the lock, and a list
that does close on itself is emptied instead of walked. The log says so each time
(`[DS] visibility test ... asked for again while still listed`): each such line is a
freeze that did not happen.

Twice afterwards the log of a test run simply stopped a few seconds into the space
battle, every thread silent and no report from the watchdog described below. Neither was
the game's doing: each run had been started while the one before it was ending, and that
one's clean-up stopped every game it could find. The time stamps of the two logs, equal
to a few hundredths of a second, gave it away. The scripts in `tools/dev` now refuse to
start while another test is running.

### The freeze watchdog

A frozen game leaves nothing to work from, and no debugger shows the call chain of a
recompiled program under Wine (gdb stops at the first frame). So the game reports its own
freezes. `src/main.c` starts a thread that watches the frame counter; after 4 seconds
without a frame (`DS_WATCHDOG_SECS`) it stops each thread in turn, reads its call chain
and writes it to the log as `exe+0x...` offsets, with the state of what froze the game
before: who holds the mask lock, how many visibility tests are listed, how many callback
blocks are free, the pushbuffer's PUT and GET. `tools/dev/sym.py` puts the names back
from an `nm` listing of the same build. Translated functions call each other as plain C
functions, so the main thread's chain is the game's own call chain. A player's `log.txt`
is enough to see where a freeze happened.

The chain is read from the exe's unwind data by the watchdog itself (`wd_up`), not with
`RtlVirtualUnwind`: Wine 9's follows a jump at the stopped address to see whether it leads
to a return, and never comes back from a loop, which the game's main loop is. Every read
of a stopped thread's stack is checked against the stack's bounds first, and the report
is written straight to the log's handle, so that a thread stopped inside a print cannot
hold it back.

### The freeze with the sound still playing

Reported on trials 31 and 39, both times on a real PC. The game's sound library stops a
voice in `sub_003FEAD0` and asks DirectSound for its status until it is no longer playing,
with no limit. DirectSound's interrupt routine clears that state when the hardware reports
the voice idle, but ignores the report while its "lists busy" counter (object + 0x84) is
not zero. The counter goes up and down with plain additions: safe on the console's one
processor, not here, where DirectSound's deferred routine and the game's threads run on
different cores. One lost change leaves the counter at 1 for good, and the next stop waits
for ever while the game's main thread waits for the sound library's lock.

The two threads were also inside the lists at the same time, and a list tied in a knot
keeps the interrupt thread going round for ever: the graphics processor's interrupts are no
longer served and the picture stops too. This was seen once with the old arithmetic
brought back on purpose, never reported.

`apply_gen_fixes.py` sends the 16 changes to `ds_sound_busy()` (`src/ds_fixes.c`), which
gives the lists to one thread at a time between the "+1" and the "-1", the interrupt routine
included (waits are cut short at 100 ms). `DS_SOUND_HOLD=200` keeps them 200 microseconds
longer and counts the collisions: 117 in one attempt at mission 1, all of them orderly. A safety net in the
status call (`sub_00494C62`) puts a counter left behind right after half a second and gives
up on a voice after two; both write `[DS] sound:` lines. `DS_SOUND_RACE=30` brings the old
arithmetic back with 30 microseconds between read and write: the freeze (now caught by the
net) comes within seconds. The recompiler's own answer, `RECOMP_DISPATCH_GATE=1`, stops this
game from starting.

## Known problems

- Sound could cut out after a long walk in the AT-ST level. Probably the timer fault described
  under "Sounds that stop", fixed in trial 45; not proven for that level.
- Shots and flying craft pass through buildings.
- The radar draws noise around its rim.
- From the air, the far ground of the night desert fades to black.
- Under heavy CPU load the game trips its own asserts: it relies on the console's thread
  priorities.

## Cockpit view

The game draws solid models in two passes: the first into a 640x470 buffer
(textures and lighting), the second into the picture with that buffer as
texture 0 and the haze as two colours worked out per vertex (extinction
multiplies, in-scatter adds). Three defects showed in the cockpit view, all
corrected in the GL renderer (`nv2a_gl.inc`), none in the software renderer:

- Rows of pixels missing: the second pass tests LEQUAL against the depth the
  first pass wrote, with another vertex program, and loses by a few bits near
  the eye. A polygon offset on those batches (`RECOMP_GL_PASS2_BIAS`, 0 = off).
- One flat colour, the haze: the cockpit is drawn at the origin with a view of
  its own, but the haze is worked out from the eye's place in the world
  (c[101]), so over kilometres. For such batches the eye is taken at the
  origin (`RECOMP_GL_COCKPIT_EYE=0` = off).
- Black once the haze is gone: the second pass looks the first one up at
  coordinates worked out with the view of the world. For such batches the
  buffer is read at the pixel being drawn.

In space there is no haze and the prototype's cockpit shows as it is; that is
why the defect only showed in the atmosphere levels. `RECOMP_GL_COCKPIT_SHOW`,
`_SHOW2`, `_SHOW3`, `RECOMP_GL_COCKPIT_UV` and `RECOMP_GL_PASS2_SHOW` are
diagnostics.

## Radar

The radar is `ui/uiGameRadar.cpp`. The object of player i is `MEM32(0x9EC454 + 4*i)` (R below).

- `sub_002CC8A0` draws it. It needs the HUD alphas (`0x9EC1C0 * 0x9EC1C8`), `MEM8(0x9EC1D3 + i) == 0`
  (this byte is 1 in cockpit view) and `MEM8(R + 0xF75)`. In cockpit view `sub_002C59E0` draws the
  radar on a dashboard screen instead (`sub_002CCB50`), when the craft's cockpit object has displays
  (`MEM8(cockpit + 0x279)`). On the TIEs that is the lower left screen. The grey panel in the middle
  is the targeting computer (see below).
- Dots: `sub_002C7F80` gathers, within 8000 units, the objects of the groups listed at `0x5DC0A0`:
  0x2D blue, 0x2B green, 0x2C red. Group bits are at object+0x50 (`sub_000B15A0` tests,
  `sub_000B16C0` adds, `sub_000B18F0` removes). `sub_002CB850` draws each dot as a LINE of two
  vertices (the stem) and a POINT.
- **The port's renderers dropped every line and point**: four places asked for three vertices at
  least (`raster_batch`, the inline array, the immediate mode, and the index count of the GL path).
  They now draw lines and points (GL: `GL_LINES`, `GL_POINTS` with a size of 3 pixels at least;
  software: thin quads). The craft icon of the shield circle and the missile icon are lines too.
  `RECOMP_GL_LINES=0` and `RECOMP_LINES=0` drop them again.
- Cone: it points at the nearest object of class 0x2D, or at a place given through `R + 0xF44`
  (vec3), `R + 0xF10` (vec3) and `MEM8(R + 0xF50) = 1`. `radar_tick()` in `ds_campaign.c` writes
  there, five times a second, the place to reach or the nearest target of the phase, at the height
  of the radar's own reference (`R + 0xA2C`). The game widens the cone as the place gets close and
  hides it under about 500 units; the port keeps the place at 650 units at least so that the nav
  points to reach stay shown. `radar_tick()` also puts objects that are in no radar group
  into one (`DS_RADAR_GROUPS`, bit 1 green, 2 red, 4 blue; 0 = none).
- Trial 64: the stem of a dot is as long as the object is above or below the player (`R + 0x5F4`, one
  float for each of the 127 dots). On the small disc stem and dot read as a cone, so the wrapper of
  `sub_002CB850` clears them before the draw. `DS_RADAR_STEMS=1` keeps them.
- Trial 65: the cones were something else. The dots are a batch of points, and the renderer read the
  primitive `GL_POINTS`, whose number is 0, as "not set" and drew the batch as triangles
  (`nvgl_pend_flush_do()` in `nv2a_gl.inc`). With that put right each dot is a small square. The range
  of the radar is the float at `0x683024` (8000 units): on foot the whole street was a heap at the
  centre, so `radar_tick()` sets 700 in Ground Assault (`RADAR_GROUND`, `DS_RADAR_RANGE=<n>`).
  `DS_RADARLOG=1` also lists the dots the game draws (`[RADARDOTS]`).
- Diagnostics: `DS_RADARLOG=1`, `DS_RADAR_TEST="dx,dz"` (the objective is that far from the player),
  `RECOMP_GL_PRIMLOG`, `RECOMP_PRIMLOG=<n>`, `RECOMP_GL_LINE_SOLID`.
- Checked under Wine only. Open: with the software renderer the cone leaves faint copies beside it.

## Main menu

`src/ds_menu.c`. The prototype has no front end that works, so this one is the port's own and runs
before the game: `main.c` calls `ds_menu_boot()`, which opens the window and waits for a choice.
- `fb_present.c` offers two hooks: `xbox_fb_premenu` runs on the window's thread before its first
  picture (and before Direct3D takes the window, so plain GDI can draw in it), and
  `xbox_fb_premenu_msg` sees the window's messages meanwhile.
- It must come before `xbox_OhciInit()`. The pad is plugged in when the USB model starts; when the
  game only began after the menu it had missed that, and had no controls at all.
- The choice is passed on in environment variables (`DS_CAMPAIGN`, `DS_MISSION`, `RECOMP_GL`) and
  `game\startlvl.txt`. A program started again for the next mission has `DS_MENU=0`: no menu.
  `DS_MENU=1` shows it, `DS_MENU=2` shows it on the list of missions ("Abort mission").
- Text: the game's font, read from the player's `bootData.data` (entry "font": 8 bytes, then zlib).
  Unpacked: `0xCE`, 0x109 records of 16 bytes, big-endian: page, x0, y0, x1, y1 (16 bits), height
  above the baseline, ABC widths (8 bits), character code; `0x1200`, the glyphs, 1024 x 256, 8 bits a
  pixel, swizzled.
- Pictures and music: the `menu` folder next to the program (`background.png`, `logo.png`,
  `scene1.png` to `scene8.png`, `music.ogg`), each optional. A `LOOPSTART=<samples>` tag in
  `music.ogg` makes the music go on from there instead of from its beginning. The installer
  leaves a `music.ogg` that is already there alone. The repository has the logo and the music,
  both made for this port. It has no background and no scenes: a plain dark wall is drawn instead, and
  you can add your own. PNG and Ogg Vorbis are read with stb_image and stb_vorbis (public domain).
- Film (trial 55): `menu\video.mjpeg`, if there is one, plays in a loop in the place of the scenes.
  It is JPEG pictures one after the other, 24 a second (`FILM_FPS`), without sound, read with
  stb_image: no video library. The opening is 820 x 660; ours is 656 x 528, about 24 MB. It is cut from clips
  of the game and is in `launcher/menu`; the installer puts it in place. `tools/make_menu_video.py` holds the list of shots
  and makes a loop whose last shot melts into the first; then
  `ffmpeg -i loop.mkv -c:v mjpeg -q:v 4 -pix_fmt yuvj420p -f mjpeg video.mjpeg`.
- `tools/dev/title.sh` walks through it; `DS_HIDE_HUD=1` hides the game's display, for pictures.

The selected entry swings between yellow and red (`PULSE_T`, 1.5 s) and its emblem
turns about its upright axis (`SPIN_T`, 1.18 s a turn); `entry()` draws the drop
shadow (`DROP`, `DROP_A`).

## Gamepad layout and outside camera

What the prototype does with its buttons in flight, tried one by one (`DS_TEST_PRESS`):
A lasers, B secondary weapon, triggers brake and boost, black + stick a roll on the spot, all
the way round (about 63 degrees a second), right stick click cockpit view on and off, X cockpit
view while held, right stick a look around in the cockpit; outside, up
and down choose the near or the far camera (now on the D-pad). Y, white, the D-pad and the left
stick click do nothing.

`pad_layout` (`src/ds_fixes.c`, called by `usb_gamepad.c` on every report) lays them out as in
Rogue Leader. `DS_PAD_LAYOUT=0`: the prototype's own.

The outside camera is the port's: `sub_0003B380` hands the picture's camera its matrix (from
`camera.cpp`, return address `0x21B273`), and the wrapper turns that copy around the craft with
the right stick. The game's own camera is not touched, so letting go comes back behind the craft.

## The AT-ST's controls

The prototype walks with the left stick, to where it points as seen by the camera, aims with the
right one and fires with A or the right trigger. `pad_walker` (`src/ds_fixes.c`) lays the pad out as
in Rebel Strike: triggers walk, the stick aims. Rebel Strike's `main.dol` has no code for the player's
walkers (it is loaded from elsewhere), so its layout comes from a published guide of the game; there
the left trigger holds the head level. Here it walks backward and the shoulder buttons do that.

- Backward: the game's code takes a negative speed (`sub_0027CDA0`), only nothing asks for one. The
  stick's length (craft + `0x7A4`, `+0x20`) is made negative after `sub_0022FE80`, and the walking
  animation is stepped the other way in `sub_00145840`. The walker stops before it changes way.
- Aiming: the view turns for as long as the reticle (craft + `0xB70`, -1 to 1) is off centre
  (`sub_0027A890`), and nothing brought it back. `walker_aim` ties it to the stick, up to `AIM_SIDE`
  (0.7: 65 degrees a second; 0.5: 28).
- The head and the legs: the head turned right round on legs that stood still. Past `LEGS_FOLLOW` (40
  degrees) from the legs (body + `0x7C`; the head is at + `0x8BC`) `pad_walker` pushes the walking stick, which
  turns the legs under the head, and `walk_spot` keeps the walker in its place and slows the turn down.
- Cockpit (trial 64): the prototype has the cockpit view on the right stick's click (on, off) and the
  cockpit with its targeting computer on X while held. `pad_walker` gives the first to Square / X and
  the second to Triangle / Y, as in the fighters.
- W A S D and the test pilot keep the prototype's sticks. Leaving the cockpit view turns the walker
  back to where the outside camera was looking, as in the prototype.

## Speed and roll

A craft's settings (`playerConfig.cpp`, read by `sub_00231600`) hang at craft + `0x5BC`, the craft
being `MEM32(MEM32(0x9EB95C) + 0x18)`: `+0x10` lowest, `+0x14` top, `+0x18` cruise speed, `+0x20`
to `+0x30` accelerations, `+0x4C` roll speed, multiplied by `+0x60`, `+0x64`, `+0x68` agilities.
Wanted speed at craft + `0x41C`, its scale at `+0x420` (1.8 for the shuttle, wings down), both
handled in `sub_00255510`; real speed at `MEM32(craft + 0x28) + 0xA0`.

`craft_feel` (`src/ds_fixes.c`) changes them, `DS_CRAFT_FEEL=0` leaves them alone:

- byte `+0x34` makes a craft come back to cruise after a boost. It was off: one pull and the top
  speed stayed for good, so that the trigger seemed dead from then on.
- return to cruise at 50 units a second each second or faster (the shuttle's own 15 took six seconds).
- with a shoulder button held, a full roll takes about a second and a half (it took 5.7; 3 up to trial 49).
- the TIEs (craft 10 to 14), trial 50: turn rate `+0x38` times 1.55 (40 to 62), pitch rate `+0x40` times
  1.35, 48 at least, time to full bank `+0x58` and to full turn `+0x5C` 0.8 s instead of 1.5. Measured
  in a full turn: 90 degrees a second instead of 58. Rebel Strike's program holds the prototype's numbers
  for the TIE Fighter and the TIE Advanced (turn 40, pitch 45 and 30, roll 35 and 30, bank 65 and 60).
- shuttle: the brake trigger folds the wings up, and in the prototype the craft then flies at top
  speed (`sub_00261E80`) with both triggers dead, for good. The trigger is kept from the game:
  `shuttle_wings` folds them up while it is held and puts them down on release, through the wing
  object at craft + `0x6F0` (class `WINGbase`; methods `+0x0C` down, `+0x10` up, `+0x1C` is down,
  `+0x20` is up), and the usual speed rules (`sub_00255510`) apply throughout. Measured: 128, 53
  with the brake, 128 again in under two seconds.

The speeds themselves are Rebel Strike's. Its shared data (`staticGame/globalRegistry` in `data.dat`)
holds named settings for four vehicles, sections `pl<name>`, read by this same code. The
snowspeeder's and the speeder bike's speeds and accelerations there are the constants built into
the prototype; the land speeder was tuned later (27, 84, 165 against 27, 54, 81). The TIEs and the
shuttle are not among the four: in Rebel Strike too their values are built into the program.
Read from that program (`main.dol`, one constructor per craft), they are the prototype's too: TIE Fighter
79 / 118.5 / 158, TIE Advanced 79 / 138 / 197, shuttle 53 / 71 / 118.5 (slowest, cruise, top), with the same
acceleration and turn rates. No player settings were found there for the TIE Interceptor and the TIE Bomber,
which therefore keep the prototype's own values.
Lowest, cruise and top speed, units a second: TIE 79, 118, 158; Interceptor 79, 147, 276; Bomber
and Advanced 79, 138, 197; shuttle 53, 71, 118 (times 1.8 with its wings down).

DualShock 4 triggers: the joystick interface has two axes for them, U and V, and which is whose is
not the same everywhere. Read the wrong way round, a trigger held down counted as 40 of 255.
`xinput_device.c` takes the axis that moved and writes one line per trigger in the log.

## Targeting computer

`ui/uiGameTargetingComputer.cpp`, object `0x9ECBA4`, per player state at `0x9ECC30 + i*0x110`
(+0 mode, +5 active). The game switches it on when the player enters the cockpit view and off on
leaving (`sub_0024CEB0` / `sub_0024CF50` through the craft's virtual table, `sub_002E2180`).
`sub_002E2F50` then allocates one picture for its render targets (`MEM32(MEM32(0x9ECBB0) + 0x580)`,
0x11BC00 bytes in the contiguous pool, line 0x486) and frees it when no player uses the computer.
Models: `CockpitTargetComputer`, `CockpitBinoculars`.

What it shows: the silhouettes of the marked objects that are behind the screen, seen through it.
- Every object has a mark (`+0x138`, valid when bit 2 of `+0x135` is set; the game sets it with
  `sub_000C7C00(object, value)`). While the scene is drawn, the object's pixels write that value to
  the stencil buffer. Once a frame `sub_002E3C60` calls `sub_0004D180` ("stencilGrab",
  cgx/gx_Rastport.cpp): one full-screen rectangle per stencil bit, in the colours at `0x5221E0`
  (bit 0 red, bit 1 green, bit 2 blue), copied to the computer's texture. `sub_002E4070` draws the
  screen with that texture, at the screen's own position in the picture.
- The renderer had no stencil buffer, so the rectangles covered everything and the screen was plain
  grey. `nv2a_gl.inc` now has one (`RECOMP_GL_STENCIL=0` turns it off). The software renderer has none.
- Port choices, not the prototype's: in level 1 the prototype only sets green marks, and none on the
  balloons and the X-wings. During a mission `tgt_mark` (ds_campaign.c) gives allies green, enemies
  red and the current objective blue (`DS_TGT_MARKS=0`: off). The colours are at full alpha, with a
  lighter blue, because the prototype's came out nearly black (`DS_TGT_BRIGHT=0`: its own values).
- The green of Rogue Leader's screen is not in the prototype: `setup()` says "TODO: Initializing
  palette data!", and the model `CockpitTargetComputer` (staticGame) has three textures, its frame,
  a bump map and the tube at its back. The port clears the picture to green before the marks are
  added (`sub_0004A5A0` called from the stencil grab); the shade was measured on pictures of the game.
  The marks replace the green instead of being added to it (`sub_00022270`, return `0x4D2CA`).
- X held (Triangle in the port's layout) shows the cockpit with the large screen, the model
  `CockpitBinoculars`, on craft that have it (seen on the Lambda shuttle). The TIEs do not.

Crash when the picture is freed (player's log, trial 35):
- The renderer kept the freed picture as a surface to be written back to memory. When a new surface
  or texture overlapped it, the old picture went over whatever the game had put there, block headers
  included (0x80 bytes in front of a block, gsys/gsysMalloc.cpp: +0x34 size, bit 4 of +0x39 "fill
  with 0xDD on free"). Without a stencil that picture was all 0xFF: hence the size of 0xFFFFFFFF.
  Reproduced by entering and leaving the cockpit view fourteen times with the stencil off.
- `sub_0001AAA0` (the game's free) is wrapped and tells the renderer about every block of 8 KB or
  more (`xbox_GpuForgetRange`); surfaces in freed memory are dropped, not written back.
- A header whose size cannot be true is still logged (`[DS] heap: ...`), and that block is not freed.
  `DS_TEST_TGT_DAMAGE=<t>` writes such damage.
- `DS_TGTLOG=1` logs the computer's state, the header and the neighbouring blocks.

## Sounds that stop (trial 45)

New sounds (lasers, explosions) went silent while loops already playing (engines) went on.
- The synthesizer's 5 ms tick (`sub_003F0740`, thread `sub_003F07F0`) is woken by the XDK's
  `timeSetEvent` thread (`sub_00406DAC`), which sleeps on a one-shot kernel timer and arms it again
  at every wake.
- `kernel_set_timer` (`src/kernel/kernel_bridge.c`) entered the timer in its table, then reset the
  timer's event. A timer due at once could fire between the two: the reset wiped its signal, the
  thread slept for ever and no new sound was started. It is now reset first, under the timer lock.
- Measured in mission 1: the tick stopped at about 925 in every run before; past 8,000 and still
  counting after. `DS_SNDLOG=1` logs the count, and `[DS] sound clock stopped at N` is always logged
  if it stops for more than 2 seconds.

## Radio voices (trial 45)

- `src/ds_voice.c` plays `voices\<slug>.ogg` on its own thread; the slug is made from the text. A
  missing file leaves the text alone and logs `[VOICE] no ...`. The voice pauses with the game.
- `src/ds_campaign.c` queues the lines, so that they do not cut each other. A newer "N to go"
  replaces one that is still waiting.
- `tools/voices/lines.py` lists the lines, `make.py` speaks them, `radio.sh` applies the filter. After
  a change to a line in ds_campaign.c, run them again. The voice is `bm_george` of Kokoro-82M
  (Apache 2.0 weights): a synthetic voice, not a recording or a copy of an actor.

## The city's freighters (trial 45)

- The five freighters are type 127, `OBJmilleniumFalcon` (records 715 to 719 of `prototype01_lvl/01`,
  "Falcon001" to "Falcon005"). The program has a class `OBJrebelTransport`, but none of the 121
  models of `bData.pool` is a transport, and no level uses the class.
- A record names its model in text (at +0x210 for this type). `city_level` in
  `tools/build_levels.py` writes `blockaderunnergold` there and adds the model's key and four
  textures, taken from the space battle, to the level. The class is unchanged.
- Trial 46, `src/ds_campaign.c`: three of the five (715 to 717) fly, as a convoy, and come on with
  their objective. `pk_first_strike` sets where they start on their path (+0xA8) and their speed
  (+0xC0, 18 instead of 50); 400 hit points instead of 60.
- Trial 58: the three of the convoy are no longer freighters. `city_level` writes the space battle's
  corvette record (type 116, record 35 of `prototype_online03_lvl/01`) over 715 to 717 and keeps their
  serial, place, path and movement; both types share their layout up to +0xF4. The class brings the
  engine glow and the guns.
- A corvette is three objects with one serial: the ship (flag 0x80000 at +0x13C, it moves on the path) and
  two turrets (flag 0x200000, 400 hit points each). The game takes one turret away with the ship and
  leaves the other hanging. `ds_objects()` keeps the turrets apart, so that only ships are counted and
  aimed at; `guns_tick()` destroys the one left over; `ds_campaign_hull()` sends hits on a turret to the
  hull (First Strike only: Fleet Action keeps the prototype's behaviour there).
- Trial 58: `CITY_PARKED` keeps three records of the city off the stage in missions 1 and 2: 459 and 460,
  two parked flights of four TIEs, and 35, "ImperialATSTLoader001".
- The section table of a level is a tree: an entry whose 4th field is 128 is a folder, and its 5th
  field is where its own table ends. `h16` is such a folder and holds `streamInfo`, the ground.
  Trial 45 wrote it as a plain section, and the city lost its ground. `lv_build` in
  `tools/lvbuild.py` takes `(name, bytes, n)` for a folder of n sections. The level's own textures
  stay where they are, the new ones go to the end of the pool.

## First Strike's convoy and X-wings (trial 47)

- A path (type 6 record) is listed at [level + 0x20], count at +0x1C; it is a uniform cubic B-spline.
  +0x2C closed or not, +0xB8 the length up to each knot, +0xD4 where its numbers are in the `spl`
  section, which is loaded at [0x6C9A20]: the control points (from the record's own position, +0x10),
  then 15 Chebyshev coefficients a segment that turn a length into the curve's parameter.
  `convoy_path()` in `src/ds_campaign.c` rewrites path 727 this way when First Strike loads.
- `tools/build_levels.py` adds six copies of X-wing 709 to the city (736 to 741), switched off;
  First Strike switches them on. `escort_tick()` keeps them beside the corvettes until they break off.
- An X-wing's settings are in its record: +0xB4 turn rate, +0xB8 the same in a chase, +0xC0 speed,
  +0xC4 least, +0xC8 most, +0xCC change of speed, +0x198 = 1 and +0x144 = 0x75 for one that hunts.
- An AI craft keeps the id of what it flies at in +0x1CC and of what it fires at in +0x3A0. The city's
  X-wings chose the wingmen's reference point (type 47, near the ground) and the ground turbolasers.
  `hunters_tick()` gives two of them the player (three with the convoy) and the others a wingman.
- `player_only` = 2 in an edit: others can wear the object down, only the player finishes it.
- `none_left()`: X-wings can hit the ground; the phase ends when there are not enough of them left.

- Trial 48: three paths, one for each corvette (`convoy_paths()`): 727, and 720 and 721, which nothing
  uses in this mission (+0x90 of a freighter's record = its path). A longer path is cut down to nine
  control points; its numbers' offset is read after its own count of knots (+0xB8 + 4 * (points - 2)).
  Writing a place into a freighter does nothing: the game works it out from the path every frame.
- Trial 48: `hunters_tick()` gives the player one X-wing (two with the convoy) for a few seconds of close
  pursuit, then leaves the player alone (trial 50: one at all times, 5 s, then 14 s); `ds_rolling()` (a roll held 0.45 s) shakes them off.
  `flight_tick()` flies 711 to 714 in two pairs during their cutscene; let alone they dive into the valley.

## The Imperial bridge (trial 49)

- The executable holds the mission selections of the finished trilogy game: `FElevelSelectTrilogy`
  (vtable 0x603148) and `FElevelSelectImperial` (0x603170), the bridge with Darth Vader, which the
  sub-level `frontend:6` opens. Their data is not in the prototype. It comes from another build,
  whose pools cannot be mixed with the prototype's (same names, other objects): the bridge has a
  game folder of its own, `bridge`, and runs in a process of its own. `src/ds_bridge.c`.
- `menu\bridge.pak` (`tools/make_bridge.py`) keeps the 25 MB of those files that the screen reads,
  found with `RECOMP_READLOG=<file>`. The first START writes them back at their places in sparse
  files. It is game data: not in this repository. Without it, START lists the missions.
  The installer makes it from the player's own Trilogy folder (`tools/bridge_from_trilogy.py`): the
  places and SHA-256 of what to keep are in `tools/bridge_blocks.json`, the result is the same file.
- Object of `FElevelSelectImperial`: +0x08 the hologram shown, +0x0C title, +0x1C list of craft, +0x44
  closing, +0x45 closed, +0x46 closed with B, +0x48 input, +0x52 the list of craft is up, +0xB4 and
  +0xB8 hologram shown and chosen, +0xBC the last, +0xC0 progress of a turn, +0xC4 their angles, +0xD8
  the angle now, +0xE4 the holograms. Five of them; `bridge()` in `tools/apply_gen_fixes.py` makes
  them seven, and moves the angles to +0x110.
- It asks for a mission by id: name `sub_003C9290`, medal `sub_000CC530`, locked `sub_000CDDE0`, craft
  `sub_003C7D30`, narrator `sub_003BFA40`. Ids 0x22 to 0x28 are the seven missions here.
- Films: `d:\data\RSFrontendVideos.vid`, by number (`ds_bridge_video`; `DS_BRIDGE_VIDEO=<n>` tries
  another: 1, 5, 0x10 and 0x13 are the ones the prototype's Imperial missions use).
- Levels laid out with 2x antialiasing (the front end, the hangar) had half their picture never
  cleared: SET_CLEAR_RECT is in pixels, the surface in samples (`nvgl_clear`).

- DirectSound (all levels): its raised interrupt level (`sub_004922EC`, `sub_0049230E`) and its deferred
  routine (`sub_0049B98E`) now share the lock of the "lists busy" counter (`snd_take`, trial 40). With
  `DS_SOUND_HOLD=200`, six starts of First Strike: 1,000 to 2,000 collisions each, none too long, no freeze.
- Trial 57: that freeze came back once in a test all the same: the deferred routine going round a voice list
  (`sub_0049B29B`) for ever, the lock in hand. What damages the list is not known. `ds_sound_walk()` now counts
  the walk, makes the list again from its backward links and logs `[DS] sound: list ... had no end`.
  `DS_TEST_SOUND_KNOT=<n>` ties such a knot at the n-th walk that meets a voice.
- Trial 60: the same freeze, in the loop that empties the waiting list (+0x4A0), seen when dozens
  of guns fire at once: a voice was freed while it waited there, and the next one took its place.
  The voice's destructor now waits for the deferred routine, as an interrupt made it do on the Xbox. `ds_sound_join()` takes a voice off that list before it joins it again
  (`DS_TEST_SOUND_TWICE=<n>`: the n-th joins twice), `ds_sound_drain()` bounds the loop and says in
  the log what it found.

- Trial 50: `START_AT` in `pk_first_strike` moves the player's start (record 1, type 10) and its wingmen's
  leaders (705 to 708): place at +0x10, heading in degrees at +0x20 (0 = towards +z). The Star Destroyer is
  record 702; it needs 30 seconds from its start to its station at 12800 776 8845.

## Music (trial 47)

- `src/ds_voice.c`, `tune_*`: one thread mixes `music\mission-<n>.ogg` and `music\pause.ogg`. The
  menu is open while the byte at 0x9ED571 is not 0. `DS_MUSIC_VOLUME` (0.62), `DS_MUSICLOG=1`.
- `launcher/music` holds `mission-1.ogg` and `pause.ogg`, made for this port with a music generator.
  A `mission-2.ogg` to `mission-8.ogg` put there is installed too.
- Trial 51: nothing hunts the player in First Strike. `hunters_tick()` is gone; `patrol_tick()` flies the
  X-wings itself (place and matrix written every frame, 78 units a second, 36 degrees a second at most)
  within 1050 units of the city's centre, each towards a wingman (type 138), whose id it writes in +0x3A0.
  The game still does the firing.
- Trial 51: the convoy is lost when a corvette passes y 1150 (`convoy_left()`, `DS_ORBIT=y` to try another).

Trial 64: `stb_vorbis` opens a file whose only stream is Vorbis sound. `mission-2.ogg` also held a
Theora stream (the cover picture of the MP3 it was made from) and was left out without a word, so
Ground Assault had no music. The file is now sound alone (`ffmpeg -vn -c:a copy`), and `tune_open`
writes a `[MUSIC]` line when a file is there but cannot be opened.

## Combat area, Game Over and victory (trials 51, 53 and 54)

- The player manager ([0x9EB95C]) holds two boxes: inner, least +0x410C and most +0x4118; outer, +0x4124
  and +0x4130 (x, y, z). `sub_002A8F60` sets them; the levels leave them at 99999. Crossing the outer one
  sideways plays the prototype's cutscene of the craft turning back (`craftTurnback`, `sub_002AA040`), and
  the inner one's top is a soft ceiling. `zone_tick()` fills them; `DS_ZONE="x0,z0,x1,z1,top"`.
- `frontend_lvl/01`, the menus of an earlier game, still loads and runs from the prototype's own data
  (`frontend:1` in startlvl.txt). `sub_003A5F80` changes its state (ecx = the front end, (state, how));
  state 0x2B is "game over": title, song `mus_game_over`, then 0x2A, the figures of a mission.
  `src/ds_gameover.c` starts it in a process of its own (`DS_GAMEOVER=1`), sends its first change of state
  to 0x2B. Since trial 54 it stays there: two more texts, "Retry mission" and "Abort mission", are added to
  the page, the pad's reports are kept from the game (`ds_gameover_pad`) and only move the choice.
- Music of the two screens: the program posts `mus_game_over` and `mus_mission_complete`, songs that
  play samples streamed from `.vsmp` files, but the start of the streaming, 0x37E740, has no caller, and
  what is behind it plays in fits when it is started by hand. `ds_gameover.c` decodes the samples itself: a
  sample is a run of `MARF` blocks (size at +4), from +0x34 Vorbis packets, each after a 16-bit
  length * 16. The two header packets are in the sound group in memory (`1DIV`, `DAEH`), whose table of
  samples is at [0x9FB570 + 32 * group] (0x20 bytes each: id at +0, headers at +0x1C). `sub_0036AA50(id)`
  gives file, place and size. Game Over is sample 0x136, victory 0x68 once, then 0x66 for ever.
- Trial 53: state 0x28 is "mission successful": title, music, then 0x2A too, which waits for A. A won
  mission opens it (`DS_GAMEOVER=2`, its figures in `DS_RESULT="time kills shots hits lost prestige
  medal"`). The texts of the page are records of 0x6C at [[fe+4]+0x48], counted at [fe+0x10]+0x55:
  mission, heading, labels, figures, next medal's figures, its heading, medal, points, upgrades, score.
  `sub_003B2AE0` is let run, then `sub_0006EDD0` replaces them. Data +0x3678 is the medal: 1 none, 2 to
  4 bronze to gold. Characters 1, 2 and 3 in a text are its colours.

## Balloons and escort (trial 54)

- A dead balloon (type 70) is replaced by an object with vtable 0x552EAC, its cloth and what hangs from it.
  +0x1AC is set when it touches something, +0x19C is the time it has left. `ds_balloon_tick()` plays
  `VFX_bespinbaloonXplo` on it at that moment (`sub_002F15E0`: ecx object, edx effect name) and ends its time.
- First Strike's escort (serials 736 to 741) circles the corvettes once freed (`patrol_tick`). While the player
  is within `GUARD_R` of one, `guard` gives one X-wing at a time a pass of `PASS_TIME` seconds at him, then
  `PASS_REST` seconds of rest. Its hits count 25 %, the other X-wings' 10 %.

## Cost of a batch, and starts that hang (trial 56)

- A player's log: 8,000 batches a frame in First Strike, up to 18,700 while a balloon explodes, 58 ms a
  frame, 40 of them preparing batches. Nine out of ten were then merged with the one before.
- `nv2a_state_gen` (nv2a_pb_exec.c) counts every change to what a batch is drawn with: a register that gets
  another value (`reg_is_state`), a constant, a program word, an immediate attribute, a clear. The same count
  as for the batch before, and no GL state call since (`s_cg_touch`): `nvgl_draw_program` skips the set-up
  (`s_same`). `RECOMP_GL_SAME=0` turns that off, `=2` checks it against the full set-up (none may be wrong).
  `nvgl_fetch_column` reads one vertex array at a time.
- `RECOMP_GL_SHADER_CACHE=<file>`: vertex programs (GLSL text) and program keys of earlier runs, built when the
  context comes up. main.c names it after the level: `shaders\<level>.bin`. It holds code translated from
  the game: never in this repository.
- Every level and screen is a new process. Once, after a win, the new one hung for good in the creation of its
  GL context (the same log comes out with `RECOMP_GL_TEST_HANG=1`). `ds_graphics_first()` in main.c waits for
  the process before it (`DS_PARENT_PID`) and makes a context first, before any other thread runs. The
  watchdog starts the process again when no first frame comes: 6 s inside the driver, else 10, then 20; twice
  at the most (`DS_START_TRY`, test with `DS_TEST_START_HANG=1`).
- Trial 59, one window for the player (`fb_present.c` in the patch, `xbox_FramebufferStartAgain`): between two
  processes a third one, the cover, holds the place. It is the same program run with `RECOMP_COVER=<old
  process>`: `WinMain` turns to `xbox_FramebufferCover()` first, so it loads no game and never touches the
  graphics driver. It opens over the old window, the old process ends, the new one opens its window behind
  the cover and lets it go after its first picture. Named events: `up`, `go`, `quit` (closed by the player while
  loading: the new process ends too). `RECOMP_NO_COVER=1` turns it off; `DS_TEST_START_HANG=2` makes the
  start after a level change hang, behind the cover. Loading is black; `DS_LOADING_NOTICE=1` brings the text back.
- The program has a "Select Game" screen for saved games, from Rebel Strike's front end (texts
  `FrntEnd_selectGame_*`, code around 0x3B1990 to 0x3B2603, up to 15 games in `gameSettings`). Nothing leads to it
  here, and `memCardHandler.cpp` is a dummy ("Memcard not supported").
- `DS_PROF=<from>,<for>`: samples the busiest thread (`DS_PROF_THREAD=<n>` another one) and logs where it was.

## Cutscenes (trial 46)

- The prototype has no mission cutscene. It has cameras for its trailer: `ds_cam1` to `ds_cam7` and
  `dsmoviecamera` in `prototype01_lvl/04`, slow moves round a craft and fixed cameras it flies past.
  The program also keeps cutscene commands of the engine, with a note "TODO: skipping all cutscenes".
  The shots here are new and follow the trailer cameras' style.
- `src/ds_campaign.c`, `cut_*`: 2.2 s after an objective is met, two shots of 3.6 s show the next
  one; two of 4.2 s close the mission before the results (First Strike, trial 51: the second alone for
  the X-wings and for the end; trial 57: the X-wings' shot is of 711's pair, which comes on stage a frame
  or two after the cutscene begins and is waited for). A phase without a `goal` has none.
- `src/ds_fixes.c`: the hook on `sub_0003B380` gives the picture's camera its place (`ds_cut_camera`);
  `pad_layout` deadens the pad, and START skips. The HUD flag is `0x9B494F`.
- Meanwhile the player's craft is held in place and cannot be hit, and the mission clocks leave the
  time out (`M.cut_total`). The cockpit's model (player craft + 0x6EC, then + 0xC4) is taken off.
- `DS_CUT=0` turns them off, `DS_CUT=n` keeps those from phase n on, `DS_CUTLOG=1` logs the shots.

## Ground, light and walker fixes (trial 62)

- House heights (`sub_0002F1B0`): the ground's height under each house is remembered by place. The land is
  coarse or missing far from the camera, and Ground Assault's opening scene starts some 13,000 units away: what
  was remembered then left houses in the air. The height is asked for again every 30 frames until it was taken
  from less than 250 units, or 0.8 times the last distance.
- Black specks on sunlit walls: each house's light is a small cube map (64 x 64) that the game draws itself, one
  quad a face, from 0.53 to 64.53. The NV2A cuts positions to 1/16 of a pixel, OpenGL does not: the first row and
  the first column stayed black on every face. Both vertex shaders now move positions 0.04 of a pixel back
  (`NVGL_SNAP`). The shader cache holds GLSL text, so its magic number changed: old files are written again.
- Black hatching on walls right in front of the camera: Ground Assault draws a wall three times into the picture
  (light, relief, stone), each pass with its own vertex program and "less or equal". The last bit of the depth
  differs between them. The relief (stages 0x00461) is now drawn 4 depth steps nearer, the stone (0x00421, 0x00061)
  8 (`nvgl_wall_pass`; `RECOMP_GL_PASS2_BIAS`). Not in passes into the lighting buffer: First Strike's ground comes
  after those at the same depth, and black tiles appeared in the desert.
- First Strike's balloons (trial 63): the cloth has an inside and an outside in the same place, and the renderer drew
  both. It now drops the side the game asks to drop (registers 0x0308, 0x039C, 0x03A0; `cg_Cull`), with the winding
  reversed, as the picture is upside down for OpenGL. Not on the CPU path, which does not turn the odd triangles of a
  strip. `RECOMP_GL_CULL=0` draws both sides again.
  Trial 65: the Star Destroyer's hangar is open and the model has no inside, so the sky showed through
  the hull in the opening scene of Ground Assault. While `g_nvgl_inside` is set (the port sets it for
  the first shot of that scene only, as the pass shows seams on models seen close; `RECOMP_GL_CULL=2` everywhere) the side of a solid surface that the game throws away
  is drawn in a second pass, dark and a little further away: the opening is in shadow. A marker
  written into the game's command stream around the ship's draw was tried first: model draws are
  deferred, so it brackets nothing.
- The walker's head (`sub_0027D390`): the guns are aimed through the picture's camera, and the head follows the
  guns. In a cutscene the head turned with the cutscene's camera; the function now gets the last camera of the game
  itself. `walk_spot()` brings the legs under the head at the same time.
- The walker's cockpit view: craft + 0x980 is 0x0B there and 3 outside. 0x9ECC35 is for the fighters only and stays
  0 in the walker: the stick's sideways part was thrown away (`walker_cockpit()`, `COCKPIT_TURN`).
- Tests: `DS_TEST_PAD="from,to,lx,ly,rx,ry,left,right,buttons;..."` plays a gamepad (seconds, -1 to 1; button 128 is
  the cockpit view), `DS_PADLOG=1` writes the head's and the legs' directions.
