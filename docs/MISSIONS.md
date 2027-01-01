# The missions

Everything about the campaign is in `src/ds_campaign.c`. This page says how a mission is
described there, what the game gives to build one with, and how the missions were tested.

## What the prototype gives

The prototype is a technology demo: four places to fly, craft to fly in, and almost no
rules. What the missions are made of:

| Level (`startlvl.txt`) | What is in it |
|---|---|
| city (no file) | 4 sensor balloons each with 3 guns, 5 turbolasers on the ground (Imperial in the prototype), 6 X-wings, 5 freighters (the Millennium Falcon model), allied TIEs, a Star Destroyer. The level's own script counts the balloons and ends the level after four. |
| `prototype01:2` | the same city on foot, in an AT-ST; A-wings attack |
| `prototype01:4` | a scripted dogfight at sunset: 76 allied TIEs, 37 X-wings, four of them "solo" X-wings that hunt the player |
| `prototype01:5` | a desert at night: 12 X-wings following one closed loop (18 seconds a lap) |
| `prototype01:8` | empty space with a shuttle. The campaign's level pack puts the two-player space battle here: two Star Destroyers, a Rebel cruiser that crosses the map, two corvettes, flights of A-, B-, X- and Y-wings coming down fixed lanes |

Player craft are picked by number (table at `0x5D7128` in the executable): 10 TIE Fighter,
11 TIE Interceptor, 12 TIE Bomber, 14 TIE Advanced, 16 Lambda shuttle, 17 the shuttle's gun
port. The AT-ST comes with its level.

Things that shaped the missions:

- In the prototype, balloons and freighters go down to one hit and the Imperial guns
  destroy them before the player arrives. Missions change hit points and can reserve a
  target for the player (`player_only`).
- Neutral objects (team 3) are not credited to the player by the game's statistics, so
  the balloons are made Rebel.
- The player's craft takes damage through its own function, with no check of sides:
  wingmen hurt it. In a mission, fire from the player's side does nothing.
- Fighters in the space battle follow fixed lanes and only hit what sits on a lane: the
  shuttle's gun port mission puts the shuttle at the end of one.
- The Star Destroyers' guns pick the two corvettes off as they come into range, 70 and
  105 seconds after they set out: left alone, "stop both corvettes" came true by itself
  just inside its two minutes. Fleet Action reserves them for the player, and gives
  three and a half minutes: the fast one cannot be caught from behind, only cut off,
  and it comes past three times in that time.
- The space battle takes its light and its "space mode" from the empty shuttle level,
  whose fog ends at 1,300 units: every ship further away was drawn as a plain light
  blue shape. The level builder turns that fog black and pushes it out of the level.
- The "solo" X-wings at sunset get on the player's tail and can take a whole craft in
  under three seconds: that mission gives the Interceptor more hit points.

## A mission in the table

```c
{ "FURBALL AT DUSK", "Break the Rebel counter-attack", 3, 11, "prototype01:4", "Furball at Dusk",
  ph_furball, 2,      240, 330, 480,  16, 12, 10,  2, ed_furball, 5, 0, 0, 0, 0, 200 },
```

In order: title and one-line brief shown at the start; the sub-level it plays on and the
player's craft (-1 = the level's own); the contents of `startlvl.txt` and the name for
the LOADING notice and the menu; the phases and their number; the times for gold, silver
and bronze in seconds; the kills for gold, silver and bronze; the player's team (2 =
Imperial); changes to the level's objects (`ds_edit`); values written into the level's
records before anything is created (`ds_poke`); when objects come on stage (`ds_stage`);
the hit points of the player's craft (0 = the craft's own).

A phase (`ds_phase_t`) ends in one of six ways:

| Kind | Ends when |
|---|---|
| `K_TYPE` | `need` objects of a type have been destroyed, by anyone |
| `K_TYPE_PLAYER` | the player has destroyed `need` objects of a type |
| `K_GROUP` | the player has destroyed `need` objects among several types |
| `K_SERIALS` | the listed level objects (by serial number) are all destroyed |
| `K_REACH` | the player is within `radius` of a point (x, z) |
| `K_WAIT` | `need` seconds have passed; with a `radius`, only seconds spent inside it count |

`follow` makes the point of a `K_REACH` or `K_WAIT` phase a level object, wherever it goes
(the Rebel cruiser in Safe Passage). `limit` is a time limit: when it runs out the mission
fails with the `late` line. `start`, `progress` (takes the number left) and `done` are the
radio lines. A mission also fails when the player has no craft left; a failed mission
starts again, a completed one leads to the next.

`goal` is the objective as the pause menu lists it ("Destroy the sensor balloons."). A
phase without one belongs to the objective before it. The menu is the game's own, with its bullets; an objective
gets its tick when a phase of the next one begins. The prototype's table of texts has no
objectives for its levels, and its menu showed those of Rogue Squadron's Death Star attack
instead (it still does in free flight). "Abort mission" in that menu goes back
to the main menu, on the list of missions (without the main menu, it starts the mission over).

The medal: gold needs the gold time, the gold kills and no craft lost; silver its time and
kills and one craft lost at most; bronze its time and kills.

To find serial numbers, types and positions in a level, `tools/leveldump.py objects` lists
what a level creates (with the prototype's executable as last argument, also each object's
side and hit points), and `DS_TEST_OBJECTS=<seconds>` logs what is alive while the game
runs.

## Testing without a player

`ds_campaign.c` carries its test tools, switched on by environment variables:

| Variable | Effect |
|---|---|
| `DS_TEST_BOT=mission` | an automatic pilot plays the mission: it flies at what the phase asks for, fires when a shot would land, makes attack runs on big targets, breaks away when hit, walks the AT-ST, mans the gun port. `DS_TEST_BOT_TRIG=7` makes level bombing runs. |
| `DS_TEST_KILL="type,t0,dt,n"` | from `t0` seconds on, destroys an object of that type every `dt` seconds, `n` times, as if the player had |
| `DS_TEST_SERIAL="serial,t"` | destroys one level object at a given time |
| `DS_TEST_DIE="t1,t2"` | destroys the player's craft at those times |
| `DS_TEST_OBJECTS=<s>` | every `s` seconds, a count of live objects by type |
| `DS_KILLLOG`, `DS_HITLOG_PLAYER`, `DS_TEST_BOT_GEO` | logs: what is destroyed and by whom, who hits the player, positions during a chase |
| `RECOMP_GL_NODRAW=1` | nothing is drawn: the game logic runs at or above real time on a machine with no graphics card |

`tools/dev/play.sh TAG MISSION SECONDS [VARIABLE=value…]` plays a mission that way and keeps
the log and a screen capture every five seconds. `tools/dev/pause.sh` opens the pause menu
and presses keys in it.

Results of the last runs (29 December 2026), on the executable the installer builds, with
the launcher's settings, the test pilot and no drawing. A completed mission starts the next
one. Ground Assault: 1 January 2027, trial 60.

| Mission | Result |
|---|---|
| First Strike | complete in 1:36, 9 enemies, no craft lost, bronze |
| Ground Assault | 4:56, 40 enemies, no craft lost, gold. The guns hit harder since: in a later run the walker went down to 268 of its 400 points |
| Furball at Dusk | complete in 4:43, 12 enemies, no craft lost, silver: six X-wings in 2:24, six more in 2:20 with the aces behind (played on the executable `Install.bat` built under Wine). 3:11 and 3:26 for the first six in two other runs, which were cut short in the second phase |
| Night Hunt | the end checked with `DS_TEST_KILL`. On an earlier build the pilot shot down 3 in 5 minutes and failed on the time limit |
| Gunner's Chair | complete in 3:14, 12 enemies, one craft lost, silver; 2:55 and bronze in another run |
| Safe Passage | complete in 2:25, no shuttle lost, bronze; 2:38 with one lost in another run |
| Fleet Action | complete in 5:33, 9 enemies, no craft lost, bronze: the fighters took 2:53, the corvettes 49 seconds, the cruiser 1:52; 6:47 in another run. With 150 seconds for the corvettes the pilot ran out of time in one run of three (it lost a craft, then chased the fast corvette from behind): the limit is 210 now. Left alone, the mission fails when the corvettes' time runs out and starts again |

No freeze, crash or watchdog report in any of these runs: about two hours of play in all,
a quarter of an hour of it with the picture.

The pilot is a poor shot against small targets that turn (about 2 % of its bolts land in
the night level, 6 % at sunset, 27 % on balloons), so its times say that a mission can be
finished, not how hard it is for a person.

## Ground Assault (trial 60)

The second mission takes the AT-ST through the city of the first. Until trial 59 there were
eight missions: it replaces Hammer Fall (TIE Bomber) and Iron Patrol (AT-ST), and
`game\campaign.txt` is read with the old numbers when it was written by an older version.

`tools/ground_level.py` builds its level from the prototype's AT-ST level
(`prototype01_lvl/02`): three more walker transports beside the level's own, five guns, four
manned tripods and fourteen squads on foot (76 soldiers). The four tripods (type 87) do
not show up in the game yet: their records are there, no object comes of them. The guns and the soldiers are not in the prototype: they are read
from the player's own Trilogy folder (Hoth and Yavin levels) and their models are added to the
prototype's model file, so `campaign` holds a `bData.pool` too. `build_levels.py DATA OUT TRILOGY`
does it; without the third argument
the guns are the prototype's own turbolasers and nobody is on foot.
The soldiers come in fourteen squads of five or six: one `Flock` record (type 166) each, which
names the soldier it is made of (+0xC4) and how many (+0xC8). That soldier names the box his squad
fights in (+0x158, record 0x60029). A box must also stand in the level's list of boxes (header
+0x4C); without it the squad stands still, or the level stops at loading.

The prototype's laser bolts go through these soldiers. `foot_tick()` follows each bolt the player
fires (`sub_001EF8B0`) and strikes the soldiers it passes or lands beside; the walker also treads
on those it walks over.

A lost walker comes back where the last objective was met (`walker_start()`): the player manager
keeps the place to start from at +0x68.

The opening uses the prototype's walker transport (type 194, `objLander.cpp`), whose box
comes off, falls and opens by itself in code that no level ever reaches. It is done by hand here
(`landing_tick()`, `landing_box()`), because the model is about three times too big for
the walker and the game's own fall gives the box its full size back.
