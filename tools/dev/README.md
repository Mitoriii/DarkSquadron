# Test rig

The missions were built and tested without a person at the controls: the game
runs under Wine on a virtual screen, a test pilot inside the game flies the
mission, and scripts collect the log, captures and, when the game stops moving,
the call chain of every thread. These are the scripts. They are for Linux.

Needs: Wine 9 or later, Xvfb, ImageMagick (`import`); for `stall.sh` the MinGW
binutils, for `hpwatch.sh` gdb. A PC without a graphics card will do:
Mesa's software OpenGL draws the game at a few frames a second, and
`RECOMP_GL_NODRAW=1` skips the drawing when only the game logic matters.

```
export DS_GAME=/path/to/the/installed/game      # DarkSquadron.exe, Launch.bat, campaign/
(cd "$DS_GAME" && wine cmd /c Launch.bat)       # once: it prepares the game folder
tools/dev/play.sh run1 1 180 DS_TEST_BOT=mission RECOMP_GL_NODRAW=1
grep '^\[CAMPAIGN\]' /tmp/ds-out/run1.log
```

| Script | What it does |
| --- | --- |
| `rig.sh` | Settings shared by the others: where the game is, the launcher's settings, how to stop the game by process id. |
| `play.sh TAG MISSION SECS [NAME=value ...]` | Plays a mission, follows the game through its restarts, captures every 5 seconds. |
| `stall.sh TAG MISSION SECS [...]` | The same with the test pilot and the freeze watchdog on a short fuse; prints the watchdog's report, if there is one, with the names of the functions. |
| `sym.py NM_FILE FILE` | Puts the names of the functions back into a watchdog report (any `log.txt`, also one sent by a player, given the `nm` listing of the same build) or into a gdb dump. |
| `hpwatch.sh TAG MISSION SECS [...]` | Reports every write to the hit points of the player's craft, by code address. |
| `menu.sh TAG [WAIT] [KEY ...]` | Starts the campaign as the launcher does, opens the F1 menu, presses keys, captures each step. |
| `pause.sh TAG MISSION WAIT [KEY ...] [NAME=value ...]` | Plays a mission (0 = free flight), opens the game's pause menu with START, presses keys, captures each step. |
| `title.sh TAG [KEY ...] [NAME=value ...]` | Starts on the main menu, presses keys, captures each step. |
| `key.c` | The small Windows program `menu.sh` and `pause.sh` use to press a key in the game's window. |

One run at a time: two games in one Wine prefix share its drive cache, the
campaign writes its level choice into the game folder, and a script that ends
stops every game started from that folder (a second run started too early
loses its game in mid-flight: its log just stops, which looks like a freeze and
is not one). `play.sh`, `menu.sh`, `title.sh` and `pause.sh` refuse to start while another test runs.

## Switches read by the game

All are environment variables; `play.sh` passes on any `NAME=value` given
after its three arguments.

| Variable | Effect |
| --- | --- |
| `DS_CAMPAIGN_LOG=1` | `[CAMPAIGN]` lines: mission start, each phase, radio lines, result. Launch.bat sets it. |
| `DS_TEST_BOT=mission` | The test pilot flies the current phase: it shoots what the phase asks for, flies to its points, mans the gun port. `DS_TEST_BOT=124,s54` makes it hunt a type or a serial number instead. |
| `DS_TEST_BOT_VIEW=<t>` | The test pilot clicks the right stick at game time t (cockpit view). |
| `DS_TEST_BOT_GEO=1` | `[GEO]` lines every 2 seconds: the pilot's position, heading and speed and its target's. |
| `DS_TEST_KILL="type,first,every,count;..."` | Destroys `count` objects of a type, the first at `first` seconds, then one every `every` seconds: passes a phase the pilot is too slow for. |
| `DS_TEST_SERIAL="serial,time;..."` | Destroys one level object at a time. |
| `DS_TEST_DIE="t1,t2"` | Destroys the player's craft at these times (tests the lives and the failure screen). |
| `DS_TEST_OBJECTS=<seconds>` | Every so many seconds, how many objects of each type are alive. |
| `DS_TEST_WATCH=<types>` | `[WATCH]` lines with the position and hit points of every object of these types. |
| `DS_KILLLOG=1`, `DS_HITLOG=<n>` | Every destruction; the first n hits. |
| `DS_HITLOG_PLAYER=1` | `[HITPLAYER]` lines: who hit the player, with what, for how much. |
| `DS_HPLOG=1` | The address of the player's hit points (for `hpwatch.sh`). |
| `DS_STATLOG=1` | The game's own statistics (shots, hits, kills, lives, time). |
| `DS_WATCHDOG_SECS=<n>` | The freeze watchdog reports after n seconds without a frame (4 unless set, 20 while the level loads; 0 turns it off): `[WATCHDOG]` lines, one per thread, with its call chain. |
| `DS_TEST_PRESS="t:buttons:secs,..."` | Scripted presses at game times, for example `6:rt,8.5:white+left:0.5` (names in `press_tick`, ds_campaign.c). They go through the gamepad layout. `[PRESS]` lines tell what the craft does. |
| `DS_TEST_LEVEL=<n>` | How far those scripted buttons and triggers are held, of 255. |
| `DS_TEST_CFG="hex=value,..."` | Prints the craft's settings (`[CFG]`) and overwrites some, by offset (`docs/PORT_NOTES.md`, "Speed and roll"). |
| `DS_PAD_LAYOUT=0` | The prototype's own button layout. |
| `DS_CRAFT_FEEL=0` | The prototype's own speeds and roll. |
| `DS_SOUND_HOLD=<us>` | Keeps the sound engine's voice lists that much longer and counts the threads that had to wait for them. Needs `DS_SOUND=1`. |
| `DS_SOUND_RACE=<us>` | Brings back the lost counter change that froze the sound engine, to test the safety net (`docs/PORT_NOTES.md`, "The freeze"). Needs `DS_SOUND=1`. |
| `DS_RADARLOG=1` | `[RADAR]` lines: the objective given to the radar, the player's place, the radar's state; `[RADARDRAW]` lines from the radar's draw. |
| `DS_RADAR_TEST="dx,dz"` | The radar's objective is that far from the player along the world's axes. |
| `DS_RADAR_GROUPS=<bits>` | Which radar groups the campaign fills: 1 green, 2 red, 4 blue (7 unless set). |
| `DS_TGTLOG=1` | `[TGT]` lines: the targeting computer's state, the header of its picture and the blocks around it. |
| `DS_TEST_TGT_DAMAGE=<t>` | Damages the header of the targeting computer's picture at game time t (tests the guard in the game's free). |
| `DS_TGT_MARKS=0`, `DS_TGT_BRIGHT=0`, `DS_TGT_MODE=<n>` | Targeting computer: no marks from the port; the prototype's dark colours; force its mode. |
| `DS_MENU=1` | The main menu first (2: on the list of missions; 0: no menu, only the saved options). Launch.bat sets 1. |
| `DS_HIDE_HUD=1` | The game's own "no HUD" switch, and none of the missions' lines: clean pictures. |
| `RECOMP_GL_STENCIL=0` | No stencil buffer (the targeting computer's screen is grey again). |
| `RECOMP_GL_SURFDUMP=<w>x<h>` | Writes every 40th use of a surface of that size, sampled as a texture, to `surf_NNN_WxH.bgra`. |
| `DS_TAIL=<s>` | pause.sh: seconds before the last capture (20). |
| `RECOMP_GL_LINES=0`, `RECOMP_LINES=0` | Drop the lines and points again (GL renderer, software renderer). |
| `DS_WATCHDOG_TEST=<n>` | One such report n seconds after the start, whatever the game is doing. |
| `DS_TEST_FREEZE=<n>` | Freezes the game for good at its n-th frame, to see the watchdog work. |
| `DS_CRAFT=<id>` | Flies another craft (10 TIE, 11 Interceptor, 12 Bomber, 14 Advanced, 16 shuttle, 17 gun port, 26 AT-ST; 0 X-wing, 6 Falcon...). |
| `DS_TEAM=<n>` | Puts the player on a side (1 Rebel, 2 Imperial). |
| `RECOMP_GL_NODRAW=1` | Nothing is drawn. |
| `RECOMP_GL_STATS=1`, `RECOMP_KSTATS=1` | Frame rate and batch counts; time spent in each kernel call. |

How fast a test runs here is not how fast the game runs on a PC with a
graphics card: under 30 frames a second the game slows down, as it did on the
console. Without drawing, the city and the space battle run at about real time.

## Reading a freeze report

When no frame has come for 4 seconds the game writes into its log where each
of its threads is, innermost function first:

```
[WATCHDOG] the game has drawn no frame for 4 s (last frame 5231). Level 8. Mask lock: thread 604, depth 1. ...
[WATCHDOG]  thread 36: exe+0x1BBA555 exe+0x1BBB24D ... kernel32.dll+0x293D1 ntdll.dll+0x5598B
```

`sym.py` turns the `exe+0x...` offsets into names, given the symbols of the
same build (`nm` on the exe the installer made; a stripped copy has the same
offsets). Functions of the game are named after their address in the Xbox
executable, so the chain of the first thread listed (the game's main thread)
reads as the game's own call chain; `nv2a_ack_thread` is the graphics
processor, `kernel_timer_thread` delivers the interrupts, `mcpx_apu_frame_thread`
is the sound chip. A long level load can trigger a report too: the log then
says `frames are coming again`.
