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
one. Ground Assault: 1 January 2027, trial 61.

| Mission | Result |
|---|---|
| First Strike | complete in 1:36, 9 enemies, no craft lost, bronze |
| Ground Assault | with its opening scene: 7:01, 36 enemies, one walker lost, silver (trial 62). Before that: 6:23, 39 enemies, no walker lost, silver (trial 61; the medals ask for 390, 500 and 640 s). Two earlier runs took 5:30 and 6:14 and lost one |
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

## Ground Assault (trials 60 and 61)

The second mission takes the AT-ST through the city of the first. Until trial 59 there were
eight missions: it replaces Hammer Fall (TIE Bomber) and Iron Patrol (AT-ST), and
`game\campaign.txt` is read with the old numbers when it was written by an older version.

`tools/ground_level.py` builds its level from the prototype's AT-ST level
(`prototype01_lvl/02`):
five more walker transports beside the level's own, two more walkers, five guns, three anti-aircraft
batteries (the prototype's turbolaser, type 68), six TIE Fighters and four X-wings, twenty squads of Rebels
and three of stormtroopers, and 69 houses. The guns and the soldiers are not in the prototype's data: they are read
from the player's own Trilogy folder (Hoth, Yavin and Kothlis levels) and their models are added to the
prototype's model file, so `campaign` holds a `bData.pool` too. `build_levels.py DATA OUT TRILOGY`
does it; without the third argument
the guns are the prototype's own turbolasers and nobody is on foot.
The soldiers come in squads of four or five: one `Flock` record (type 166) each, which
names the soldier it is made of (+0xC4) and how many (+0xC8). That soldier names the box his squad
fights in (+0x158, record 0x60029). A box must also stand in the level's list of boxes (header
+0x4C); without it the squad stands still, or the level stops at loading.

The prototype's laser bolts go through these soldiers. `foot_tick()` follows each bolt the player
fires (`sub_001EF8B0`) and strikes the soldiers it passes or lands beside; the walker also treads
on those it walks over.

A lost walker comes back where the last objective was met (`walker_start()`): the player manager
keeps the place to start from at +0x68.

The streets. The prototype's are 150 to 200 units wide and a walker is 5 tall. The houses in `HOUSES`
leave a way 22 to 30 wide, the houses wall to wall, along the line `street[]` of `src/ds_campaign.c`, with four small squares.
`check_places()` stops the build when a gun, a battery or a squad would stand in a house or against one.

`HOUSE_Y` is the one height the prototype gives each house model: the game brings a house down to the ground by itself
(`sub_0002F1B0`), so a height that already follows the ground leaves the houses on high ground in the air.

The landings use the prototype's walker transport (type 194, `objLander.cpp`), whose box
comes off, falls and opens by itself in code that no level ever reaches. It is done by hand here
(`landing_tick()`, `drop_boxes()`), because the model is about three times too big for
the walker and the game's own fall gives the box its full size back. `drop[]` lists them: three open
the mission, one lands past the first battery, one on the north square.

The other walkers (type 186) are the prototype's own: they follow a path (record + 0x94, where they begin
on it at +0xAC) and fight by themselves. `street_paths()` lays paths 699 and 700 along the street. Their
model is more than twice the size of the player's, so they are drawn smaller (`sub_000C6FF0`).

The fighters overhead are flown by `air_tick()`; the batteries fire at them, and bring down three TIE
Fighters at most. Their circles follow the player, because only what is low and
straight up the street shows between the houses. The stormtroopers (type 146) keep to three areas that
`infantry_tick()` moves up the street a little ahead of the player. The areas are not in the table of records: a soldier
points to his. A record with +0x150 at 0 leaves its soldier at height 0, and one with no hit points
(+0x80) makes a squad of one.

The boxes (`drop_boxes()`) are moved before every picture (`ds_camera_frame()`). Until trial 61 that was done only while
a cutscene had the camera, so those of the two later landings hung in the air. `DS_TEST_AT="x,z,k"` puts the walker
there after the opening and lets transport k (3 or 4) come 4 s later. Always test the whole mission with its
opening scene (no `DS_CUT=0`): both the houses and the boxes went wrong only after it.

Speed. The added houses cost about a tenth of the frame rate, so `house_hidden()` leaves out every house that stands wholly
behind a single nearer one: from the street, some 600 of 704. `DS_DRAW_HIDDEN=1` draws them all. The fighters above
the city have no shadow (`no_shadow[]`), and the parked transports are not drawn.

A destroyed gun burns the ground: the game draws the squares around it again with a second texture, which came
out as a black square 40 wide. `frame()` switches these marks off (`DS_GROUND_SCORCH=1` brings them back).

### Trial 64

- Sizes. The Rebel soldier (Yavin) is a model about twice the size of the stormtrooper (Kothlis). He is
  drawn at half size in `sub_000C6FF0` (`REBEL_SCALE`, `DS_REBEL_SCALE=<n>` to try another).
- The boxes stay where they fell, open, and are taken away once the player is `BOX_GONE` units from
  them. They used to go down into the sand after 15 seconds.
- The three boxes that open the mission are `LAND_APART` (27) units apart, 15 before.
- The third battery stands in a bay east of the street at z 6481: one house of `HOUSES` was moved 18
  units back for it.
- The batteries' crews. The prototype's turbolaser model has a stormtrooper at its desk (material
  `gfxStormtrooper`). `no_gunner()` writes a copy of the model whose material has no colour, which
  draws nothing, into the campaign's `bData.pool`; `CREWS` puts three Rebels beside each battery.
  Hoth's Rebel radar gun (type 75) was tried in their place: it is a snow bunker, white in the sand.
- E-Web guns: type 85 of Kothlis, model `fltStormTrooper_tripodgun`. Its 248 byte records stand alone
  (`EWEBS`); the 224 byte ones belong to a team that carries the gun (type 86) and show a trooper
  without his tripod. They are Imperial by their record and get 400 hit points. Two stand where the
  infantry lands, two come on the north square with the counter-attack (`G_EWEB`).
- `DS_TYPELOG=<type>` logs the first three objects of a type, `DS_DRAWLOG=<class>` what is drawn for
  a class, and `DS_TEST_PAD` takes 256 A, 512 B, 1024 X, 2048 Y.

### Trial 65

- Opening scene. The player's walker is not drawn before `M.cut_t` 5.85, when its box is on the sand:
  the game stands it on the ground whatever height it is given, and it showed under the falling box.
  Walkers 6 and 7 start their paths at their own boxes (`LAND_APART`), not 15 units from the middle.
- Tripod guns. `EWEBS` is now six guns in the street that face the player: two before the first
  battery, two on the way to the north square, two on the square with the counter-attack. The record
  is still Kothlis's type 85, with the model name changed to Yavin's `fltRebelAssault_tripodShoot`,
  a Rebel behind a tripod gun (`DS_EWEB_CREW=0` at level build keeps the stormtrooper). They are Rebel
  (`ed_ground_assault`), 90 hit points, drawn at `REBEL_SCALE`.
- The game leaves such a gun idle, so the port serves it: `tripod_tick()` fires a Rebel bolt at the
  player's walker every `TRIPOD_EVERY` (2.4) seconds within `TRIPOD_RANGE` (150), loosely aimed, 10
  points a hit; the draw wrapper turns the gun on the walker. A walker that steps on a gun destroys
  it and takes no collision damage from it (`ds_campaign_hit()`).
- The two guns that stood where the infantry lands are gone: they were in the opening scene's picture.
- `infantry_tick()` looks through a stormtrooper's object for the pointer to his area. A word that only
  looked like a pointer crashed the game once at the end of the opening scene: the address is now
  checked first (`ds_guest_readable()` in `main.c`).

### Trial 66

- Order of the phases: the two guns of the gate, reach the north square, the six batteries, hold the
  square. `GUNS` = two Hoth turrets on either side of the street's entrance and three on the square;
  `FLAK` and `FLAK_MORE` = six turbolasers in a ring on the square (the last three are numbered after
  everything else, `G_FLAK2`, so that no other number moves; `tools/ground_level.py` prints it);
  `EWEBS` stand against a wall. A gun in the middle of a street 24 units wide stopped the walker: that
  was the "invisible wall".
- `XWINGS_MORE`: a flight of three X-wings (`G_XWING2`, crafts 10 to 12 of `air_point()`). The fight
  stays above the square once the player is past z 6600. Batteries fire bursts of four.
- Landings 3 and 4 come down on the player's way (z 5915 and 6195) as he passes z 5700 and 5990.
  Walkers 6 and 7 begin their paths on the floor of their boxes. A box takes the height of the real
  ground again while the player is within 160 units: one let go far away stood on the coarse land.
- The player's box stays. The game's camera would be inside it, so the walker is put `WALK_OUT` units
  in front of it as the scene ends, and the box is not shown for the last tenth of a second of the
  scene and the next 75 pictures (`box_away`): a box is drawn where it was one picture earlier.
- Soldiers are not drawn by `sub_000C6FF0` but by `sub_0015E520` (matrix at object + 0xF4 as well):
  the Rebel scale is applied there. `ALLY_SCALE` is 0.31.
- `sub_0027D390` aims the walker's head through the picture's camera: skipped while a scene of the
  port's own plays, or the head ends up facing the camera (`DS_HEAD_CUT=1` = as before).
- The walker's own 600 hit points are kept (`player_hp` 0). It mends itself about 6 points a second,
  which hid every hit: `tripod_tick()` holds that back for `WALKER_SORE` seconds after a hit.
- `sub_00297C60` (`playerActorTargeting.cpp`) is the lock-on of a player on foot, not the walker's: it is
  never called in this mission.
- Targeting computer colours, ABGR at `0x5221E0` (enemy, pink), `0x5221E4` (friend, green),
  `0x5221E8` (objective, yellow). `radar_tick()` takes the mark off a wreck.
