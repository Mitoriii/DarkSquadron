/* Star Wars: Dark Squadron - Operation Sandstorm.
 *
 * A campaign built on the prototype's own levels (an addition; DS_CAMPAIGN=1).
 * The prototype's levels have no goals. This file gives each one phases of
 * objectives, radio lines, a way to win and a way to lose, and a results card
 * filled from the statistics the game already keeps. Everything on screen is
 * drawn by the game's own text system, in its own font (see ds_fixes.c).
 *
 * DS_MISSION=<n>        mission to play (0..N-1); otherwise the one that fits
 *                       the level that was loaded
 * DS_CAMPAIGN_LOG=1     log what the mission logic does
 * Test tools (they stand in for a player, through the game's own damage code):
 * DS_TEST_KILL="type,t0,dt,n;..."   from t0 seconds on, every dt seconds,
 *                       destroy one live object of that type, n times, as if
 *                       player 0 had shot it
 * DS_TEST_SERIAL="serial,t;..."     the same for one level object
 * DS_TEST_DIE="t1,t2,..."           destroy the player's craft at those times
 * DS_TEST_OBJECTS=<secs>            list the live objects every so often
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "recomp/gen/recomp_types.h"
#include "ds_game.h"

__declspec(dllimport) int __stdcall SetEnvironmentVariableA(const char *, const char *);
extern void xbox_FramebufferWindowRestart(const char *contents, const char *label);
extern void sub_0011C0F0(void);         /* damage handler: take a hit (hit, bool *out) */
extern void sub_000B16C0(void);         /* WObject: add to a group (group number) */

#define PROFILE 0x9EBB78u               /* playerProfile: +4 = prestige */
#define STATS() MEM32(0x67FA68)         /* player 0's statistics (see ds_fixes.c) */
#define LIVES() ((int)MEM32(0x9BCE00))
#define HUD_OFF 0x9B494Fu               /* a byte: the game's own switch that hides the display */
#define PAUSE_OPEN 0x9ED571u            /* uiGamePause.cpp: a byte, 1 while the pause menu is up */

volatile int ds_cut_active;              /* a cutscene has the picture's camera */

/* ---- live objects ----------------------------------------------------------
 * WObject.cpp: nodes at [0x9A92FC] (8 bytes each, +4 = object number or -1),
 * their generations at [0x9A9300], objects at [0x9A92F0]. An object's id is
 * (generation << 16) | node, kept at object + 4. Team at +0xD0, hit points at
 * +0xD4 (maximum +0xD8), position at +0x88, flags at +0x13C (0x4000 = player
 * 0's craft). The damage handler is embedded in the object at an offset that
 * depends on its class: handler + 4 = the object, handler + 8 = its record in
 * the level's `dat` section (type at +0, serial number at +4). */
typedef struct { uint32_t obj, handler, dat, serial; uint16_t type; } ds_ent_t;
static uint32_t h_cls[128], h_off[128]; static unsigned char h_miss[128]; static int h_n;

void ds_note_handler(uint32_t obj, uint32_t handler)
{
    uint32_t vt = MEM32(obj); int i;
    for (i = 0; i < h_n; i++) if (h_cls[i] == vt) { h_off[i] = handler - obj; return; }
    if (h_n < 128) { h_cls[h_n] = vt; h_off[h_n] = handler - obj; h_miss[h_n] = 0; h_n++; }
}

static uint32_t ds_handler_of(uint32_t obj)
{
    uint32_t vt = MEM32(obj), o; int i, slot = -1;
    for (i = 0; i < h_n; i++) if (h_cls[i] == vt) {
        o = h_off[i];
        if (o) return MEM32(obj + o + 4) == obj ? obj + o : 0;
        if (h_miss[i] >= 4) return 0;
        slot = i; break;
    }
    for (o = 0x40; o < 0x800; o += 4) {
        uint32_t hv = MEM32(obj + o), d = MEM32(obj + o + 8);
        if (MEM32(obj + o + 4) == obj && hv >= 0x500000u && hv < 0x6C0000u && d >= 0x80000000u && d < 0x90000000u) break;
    }
    if (o >= 0x800) o = 0;
    if (slot < 0 && h_n < 128) { slot = h_n++; h_cls[slot] = vt; h_off[slot] = 0; h_miss[slot] = 0; }
    if (slot >= 0) { if (o) h_off[slot] = o; else h_miss[slot]++; }
    return o ? obj + o : 0;
}

uint32_t ds_player_body;        /* the craft player 0 flies, as last seen in the table of live objects */
static int ds_player_bodies;    /* how many objects carried the player's flag at the last look */
/* A corvette (type 116) is three objects under one record: the ship and two
 * gun turrets, which carry this flag. Only the ship counts here; its guns are
 * kept apart, for guns_tick(). */
#define TURRET 0x200000u
#define GUNS 16
static struct { uint32_t obj, handler, serial, id; } guns[GUNS], hulls[GUNS]; static int gun_n, hull_n;
static int ds_objects(ds_ent_t *e, int max, uint32_t *player)
{
    uint32_t nodes = MEM32(0x9A92FC), gens = MEM32(0x9A9300), objs = MEM32(0x9A92F0);
    uint32_t nn = MEM32(0x9A8F58), no = MEM32(0x9A8F54), i; int n = 0;
    gun_n = hull_n = 0;
    if (player) { *player = 0; ds_player_bodies = 0; }
    if (nodes < 0x10000 || gens < 0x10000 || objs < 0x10000 || nn > 0x10000 || no > 0x4000) return 0;
    for (i = 0; i < nn && n < max; i++) {
        uint32_t v = MEM32(nodes + i * 8 + 4), k, obj, h;
        if (v == 0xFFFFFFFFu) continue;
        k = v & 0x3FFF;
        if (k >= no) continue;
        obj = MEM32(objs + k * 4);
        if (obj < 0x10000 || obj >= 0x10000000u) continue;
        if (MEM32(obj + 4) != (((uint32_t)MEM16(gens + i * 2) << 16) | i)) continue;
        if (player && (MEM32(obj + 0x13C) & 0x4000u)) { *player = obj; ds_player_body = obj; ds_player_bodies++; }
        h = ds_handler_of(obj);
        e[n].obj = obj; e[n].handler = h; e[n].dat = h ? MEM32(h + 8) : 0;
        e[n].type = e[n].dat ? MEM16(e[n].dat) : 0xFFFF;
        e[n].serial = e[n].dat ? MEM32(e[n].dat + 4) : 0xFFFFFFFFu;
        if (e[n].type == 116 && (MEM32(obj + 0x13C) & TURRET)) {        /* not a ship, one of its guns */
            if (gun_n < GUNS) { guns[gun_n].obj = obj; guns[gun_n].handler = h; guns[gun_n++].serial = e[n].serial; }
            e[n].handler = e[n].dat = 0; e[n].type = 0xFFFF; e[n].serial = 0xFFFFFFFFu;
        } else if (e[n].type == 116 && hull_n < GUNS) {
            hulls[hull_n].obj = obj; hulls[hull_n].handler = h; hulls[hull_n].id = MEM32(obj + 4); hulls[hull_n++].serial = e[n].serial;
        }
        n++;
    }
    return n;
}

/* A destroyed sensor balloon goes down as an object of its own (vtable
 * 0x552EAC), which used to lie on the ground until its time was up: +0x1AC is
 * set when it touches something, +0x19C is the seconds it has left. It blows
 * up there and then, with the balloon's own explosion. */
extern void sub_002F15E0(void);         /* ecx = an object, edx = an effect's name: play it there */
int ds_balloon_down;                    /* frames during which one may be falling */
void ds_balloon_tick(void)
{
    static ds_ent_t e[3000]; int i, n;
    if (ds_balloon_down <= 0) return;
    ds_balloon_down--;
    n = ds_objects(e, 3000, NULL);
    for (i = 0; i < n; i++) {
        uint32_t o = e[i].obj;
        if (MEM32(o) != 0x552EAC || !MEM8(o + 0x1AC) || MEMF(o + 0x19C) <= 0) continue;
        ds_call(sub_002F15E0, o, 0x562CD0, 0, 0);       /* VFX_bespinbaloonXplo */
        MEMF(o + 0x19C) = 0;                            /* its last update removes it */
        if (getenv("DS_KILLLOG")) { fprintf(stderr, "[KILL] a balloon hits the ground at %.0f %.0f %.0f\n", MEMF(o + 0x88), MEMF(o + 0x8C), MEMF(o + 0x90)); fflush(stderr); }
    }
}

/* The craft player 0 flies, looked up again now and then. */
uint32_t ds_player_craft(void)
{
    static ds_ent_t e[3000]; static int age; uint32_t p;
    if (--age > 0 && ds_player_body > 0x10000 && (MEM32(ds_player_body + 0x13C) & 0x4000u)) return ds_player_body;
    age = 30;
    ds_objects(e, 3000, &p);
    return p;
}

int ds_object_type(uint32_t obj, uint32_t *serial)
{
    uint32_t h = obj > 0x10000 ? ds_handler_of(obj) : 0, d = h ? MEM32(h + 8) : 0;
    if (serial) *serial = d > 0x10000 ? MEM32(d + 4) : 0xFFFFFFFFu;
    return d > 0x10000 ? (int)MEM16(d) : -1;
}

/* A hit through the game's own damage code. attacker = an object id or
 * 0xFFFFFFFF for nobody. Kind 0 is plain damage: it is not counted as one of
 * the player's shots landing. */
static void ds_hit(uint32_t handler, uint32_t attacker, uint32_t team, int kind, int damage)
{
    uint32_t sp = g_esp, hit, a[2]; int i;
    g_esp -= 0x60; hit = g_esp;
    for (i = 0; i < 0x60; i += 4) MEM32(hit + i) = 0;
    MEM32(hit) = 0xFFFFFFFFu; MEM32(hit + 4) = attacker; MEM32(hit + 8) = team;
    MEM32(hit + 0xC) = (uint32_t)kind; MEM32(hit + 0x10) = kind ? 1 : 0;       /* 1, 1 = a laser bolt */
    MEM32(hit + 0x14) = (uint32_t)damage;
    a[0] = hit; a[1] = 0;
    ds_call(sub_0011C0F0, handler, 0, 2, a);
    g_esp = sp;
}

/* ---- missions -------------------------------------------------------------- */
enum { K_TYPE, K_TYPE_PLAYER, K_SERIALS, K_WAIT, K_REACH, K_GROUP };    /* K_GROUP: `need` kills by the player among the types listed in `serials` */
typedef struct {
    int kind;                   /* what ends the phase */
    int type, need;             /* K_TYPE*: object type and how many; K_WAIT: need = seconds */
    const unsigned short *serials; int nserials;       /* K_SERIALS: these level objects */
    float limit;                /* seconds allowed, 0 = no limit */
    const char *start, *progress, *done, *late;        /* radio lines; progress takes the number left */
    float x, z, radius;         /* K_REACH */
    int protect;                /* a type that must not be destroyed during the phase, 0 = none */
    const char *lost;           /* radio line when it is */
    int follow;                 /* K_REACH, K_WAIT: the point is this level object (serial number), wherever it goes; x, z = where to look until it shows up */
    const char *goal;           /* the objective as the pause menu lists it; none = this phase is part of the objective before it */
} ds_phase_t;

/* A change to the records of a level's objects, made as each object is set
 * up: every object of a type, or one serial number (-1 = all). */
struct ds_edit { int type, serial; int team; int hp; int player_only; };     /* player_only: 1 = nothing but player 0's fire hurts it; 2 = others can wear it down, not finish it */

/* A value written into a level record before the level creates anything:
 * one serial number, or every record of a type (serial = -type). */
struct ds_poke { int serial, off, is_float; float f; unsigned u; };
#define PU(serial, off, value) { serial, off, 0, 0.0f, value }
#define PF(serial, off, value) { serial, off, 1, value, 0 }
/* When a level object comes on stage: `delay` seconds into `phase`; phase -1 =
 * never. The level's records each carry a "wait" switch that the game reads
 * every frame (sub_000F26E0); an object listed here waits until its time. */
struct ds_stage { int serial, phase; float delay; };

typedef struct {
    const char *title, *brief;
    int sub;                    /* sub-level it plays on */
    int craft;                  /* player's craft id (table at 0x5D7128), -1 = the level's own */
    const char *level, *label;  /* startlvl.txt contents, name on the LOADING screen */
    const ds_phase_t *ph; int nph;
    float t_gold, t_silver, t_bronze;   /* completion time, seconds */
    int k_gold, k_silver, k_bronze;     /* enemies destroyed by the player */
    int team;                   /* player's team (1 Rebel, 2 Imperial), 0 = the level's own */
    const struct ds_edit *edits; int nedits;    /* changes to the level's objects */
    const struct ds_poke *pokes; int npokes;    /* values written into the level's records */
    const struct ds_stage *stage; int nstage;   /* when objects come on stage */
    int player_hp;              /* hit points of the player's craft, 0 = the craft's own */
    int xwing_pct;              /* what the X-wings' fire does to the player, in percent, 0 = 100 */
} ds_mission_t;

/* where the walker is set down: the player's place at the start of the level */
#define LAND_X 11501.0f
#define LAND_Z 5549.0f
#define LAND_APART 27.0f        /* between the three boxes that open the mission; 15 until trial 63, wing to wing */

#define CONVOY 116                              /* First Strike's corvettes: three freighters (127) until trial 58, tools/build_levels.py */
/* What is said when a fighter goes down, in turn, without the count: a list
 * separated by bars; the last one is kept for when a single one is left. */
#define XWING_DOWN "X-wing destroyed.|Good kill.|That one is finished.|Clean shot. Find the next one.|Another Rebel down.|Target destroyed. Stay on them.|One left. Finish it."
#define FIGHTER_DOWN "Fighter destroyed.|Good kill.|That one is finished.|Clean shot. Find the next one.|Another Rebel down.|Target destroyed. Stay on them.|One left. Finish it."

static const ds_phase_t ph_night_hunt[] = {
    { K_TYPE_PLAYER, 124, 5, 0, 0, 300, "A Rebel supply flight is holding over the dunes, waiting for its escort. Shoot down five X-wings before it arrives.",
      XWING_DOWN, "First flight destroyed. The rest are scattering.",
      "The escort has arrived. Mission failed.", .goal = "Shoot down five X-wings." },
    { K_TYPE_PLAYER, 124, 5, 0, 0, 300, "Run five more down before they leave the sector.",
      XWING_DOWN, "Supply line cut. Return to base, Dark Squadron.",
      "The supply flight has left the sector.", .goal = "Shoot down five more X-wings." },
};
static const ds_phase_t ph_first_strike[] = {
    { K_TYPE_PLAYER, 70, 4, 0, 0, 0, "Dark Squadron, destroy the four sensor balloons over the city. Watch their guns.",
      "Sensor balloon destroyed. %d to go.", "All sensor balloons are down. The city is blind.", .goal = "Destroy the sensor balloons." },
    { K_TYPE_PLAYER, 124, 4, 0, 0, 0, "The Star Destroyer is moving in, and X-wings are rising to meet it. Shoot down four of them.",
      XWING_DOWN, "The Star Destroyer is clear.", .goal = "Shoot down four X-wings." },
    { K_TYPE_PLAYER, CONVOY, 3, 0, 0, 200, "Three Rebel corvettes are lifting off from the city, under X-wing escort. Stop them before they reach orbit.",
      "Corvette destroyed. %d to go.", "No one leaves this city. Well done, Dark Squadron.",
      "The corvettes have reached orbit.", .goal = "Stop the three corvettes." },
};
/* The convoy: three of the level's five freighters (tools/build_levels.py gives
 * them the Blockade Runner's model), kept off the stage until their objective.
 * They follow the level's paths 727, 720 and 721, which convoy_paths() replaces
 * by three climbs out of the city: +0x90 = the path, +0xA8 = where on it they start (0 to 1), +0xC0 = speed.
 *
 * The X-wings: the city's own six (709 to 714) and the convoy's escort (736 to
 * 741, added by tools/build_levels.py). In the prototype the six go round and
 * round a path at 50 units a second and never fire. HUNTER gives them the
 * settings of the four that hunt the player in the sunset level (its records
 * 54, 55, 56 and 92), slower and wider in their turns: a TIE Fighter (79, 118,
 * 158) leaves them behind and turns inside them. */
#define HUNTER(n) PU(n, 0x90, 0), PU(n, 0x94, 0), PF(n, 0xB4, 30.0f), PF(n, 0xB8, 38.0f), \
    PF(n, 0xC0, 116.0f), PF(n, 0xC4, 72.0f), PF(n, 0xC8, 134.0f), PF(n, 0xCC, 50.0f), PF(n, 0xD4, 180.0f), \
    PU(n, 0xE8, 4), PF(n, 0xEC, 0.1f), PF(n, 0xF0, 0.5f), PF(n, 0xF4, 7.0f), PF(n, 0xFC, 35.0f), PF(n, 0x100, 35.0f), PU(n, 0x144, 0x75), PU(n, 0x198, 1)
#define CONVOY_LENGTH 4800.0f
#define ESCORT_FIRST 736
#define ESCORTS 6
/* Parked behind the city, where they only hang in the air: two flights of four TIEs and a walker transport. */
#define CITY_PARKED { 459, -1, 0 }, { 460, -1, 0 }, { 35, -1, 0 }
static const struct ds_stage st_first_strike[] = {
    { 715, 2, 0 }, { 716, 2, 0 }, { 717, 2, 0 }, { 718, -1, 0 }, { 719, -1, 0 },
    { 709, 0, 25 }, { 710, 0, 25 }, { 711, 1, 0 }, { 712, 1, 0 }, { 713, 1, 0 }, { 714, 1, 0 },
    CITY_PARKED,
    { 736, 2, 0 }, { 737, 2, 0 }, { 738, 2, 0 }, { 739, 2, 0 }, { 740, 2, 0 }, { 741, 2, 0 },
};
/* The start: the player's place and those of the formation's leaders, moved out
 * of the city's south side to where the Star Destroyer (702, which comes from
 * 13240 1750 2420 and is over 13260 930 5600 when the first cutscene ends)
 * has just passed overhead, the nose towards the city. */
#define START_AT(n) PF(n, 0x10, 13750.0f), PF(n, 0x14, 170.0f), PF(n, 0x18, 3850.0f), PF(n, 0x20, -27.0f)
static const struct ds_poke pk_first_strike[] = {
    START_AT(1), START_AT(705), START_AT(706), START_AT(707), START_AT(708),
    PF(715, 0xA8, 470.0f / CONVOY_LENGTH), PF(716, 0xA8, 275.0f / CONVOY_LENGTH), PF(717, 0xA8, 40.0f / CONVOY_LENGTH),
    PU(716, 0x90, 720), PU(717, 0x90, 721),
    PF(715, 0xC0, 24.0f), PF(716, 0xC0, 22.0f), PF(717, 0xC0, 23.0f),
    PF(709, 0x10, 10750.0f), PF(709, 0x14, 230.0f), PF(709, 0x18, 7900.0f), PF(710, 0x10, 11950.0f), PF(710, 0x14, 260.0f), PF(710, 0x18, 7700.0f),
    HUNTER(709), HUNTER(710), HUNTER(711), HUNTER(712), HUNTER(713), HUNTER(714),
    HUNTER(736), HUNTER(737), HUNTER(738), HUNTER(739), HUNTER(740), HUNTER(741),
};
/* The city from the street (tools/ground_level.py, where each of these stands).
 * Without the Trilogy build's data there are no soldiers, and the guns are the
 * prototype's own turbolasers. */
#define G_LOADER 707            /* five more walker transports, beside the level's own (3) */
#define G_WALKER 712            /* two more walkers, beside the level's own (6, 7) */
#define G_GUN    714            /* five guns: two on either side of the street's entrance, three on the north square */
#define G_FLAK   719            /* three anti-aircraft batteries, and three more at G_FLAK2: all on the north square */
#define G_FLAK2  874            /* tools/ground_level.py prints it */
#define FLAK_N   6
#define FLAK_AT(s) ((s) >= G_FLAK && (s) < G_FLAK + 3 ? (s) - G_FLAK : (s) >= G_FLAK2 && (s) < G_FLAK2 + 3 ? (s) - G_FLAK2 + 3 : -1)
#define G_TIE    722            /* six TIE Fighters and four X-wings fight above the city: air_tick() */
#define G_XWING  728
#define G_XWING2 877            /* three more: tools/ground_level.py prints it */
#define G_SQUAD  752            /* twenty squads (flocks); the soldiers they are made of, 732, and their areas, 742, come first */
#define G_TROOP_AREA 775        /* the Imperial infantry: three areas, then three squads */
#define G_TROOPERS   778
#define G_EWEB   850            /* four E-Web guns, after the houses: two where the infantry lands, two for the north square */
static const unsigned short guns_gate[] = { G_GUN, G_GUN + 1 }, flak[] = { G_FLAK, G_FLAK + 1, G_FLAK + 2, G_FLAK2, G_FLAK2 + 1, G_FLAK2 + 2 };
/* The street, from the landing ground to the north square: the houses that
 * tools/ground_level.py adds stand on both sides of this line. */
static const float street[][2] = {
    { 11500, 5560 }, { 11500, 5665 }, { 11462, 5745 }, { 11520, 5835 }, { 11562, 5915 }, { 11535, 6010 }, { 11592, 6095 }, { 11566, 6195 },
    { 11606, 6325 }, { 11690, 6410 }, { 11782, 6440 }, { 11800, 6540 }, { 11822, 6620 }, { 11806, 6730 }, { 11800, 6860 }
};
#define STREET ((int)(sizeof street / sizeof street[0]))
static const ds_phase_t ph_ground_assault[] = {
    { K_SERIALS, 0, 0, guns_gate, 2, 0, "Walkers on the ground. Walker one, take the lead. Destroy the two guns that cover the gate.",
      "Gun destroyed. %d to go.", "The gate is open. Advance.", .goal = "Destroy the two guns that cover the gate." },
    { K_REACH, 0, 0, 0, 0, 0, "Push on through the streets to the north square. The infantry is right behind you.", 0, "North square reached.",
      0, 11800.0f, 6850.0f, 45.0f, .goal = "Reach the north square." },
    { K_SERIALS, 0, 0, flak, 6, 0, "Six anti-aircraft batteries hold the square. They are tearing our TIE Fighters apart. Destroy them all.",
      "Battery destroyed. %d to go.", "The batteries are silent. Our fighters own the sky.", .goal = "Destroy the six anti-aircraft batteries to protect the TIE Fighters." },
    { K_WAIT, 0, 75, 0, 0, 0, "They are coming back for the square. Hold it until the column is through.", 0, "The square is ours. The city has fallen. Well done, walker one.",
      0, 11800.0f, 6870.0f, 110.0f, .goal = "Hold the north square." },
};
static const ds_phase_t ph_furball[] = {
    { K_TYPE_PLAYER, 124, 6, 0, 0, 0, "Rebel fighters have the squadron pinned over the desert. Shoot down six X-wings, and keep moving: they shoot back.",
      XWING_DOWN, "They are breaking. Now their aces are coming for you.", .goal = "Shoot down six X-wings." },
    { K_TYPE_PLAYER, 124, 6, 0, 0, 300, "Four Rebel aces are hunting you. Shake them off your tail and shoot down six more X-wings before the squadron breaks.",
      XWING_DOWN, "The sky is ours. Outstanding, Dark Squadron.", "The squadron has broken off. Mission failed.", .goal = "Shoot down six more X-wings." },
};

/* Act II plays on the space battle (prototype01:8, which tools/build_levels.py
 * builds from the prototype's hidden level prototype_online03). Its records:
 * flocks 7 A-wings, 11 X-wings, 41 Y-wings, 57 B-wings, 37 and 2 the TIEs of
 * the two Star Destroyers (12, 13); corvettes 26 and 35, cruiser 52, the
 * freighter 9; 43 the player's start; 89 to 94 = spare flocks on the A-wings'
 * track (+0xC4 = whose record their craft come from, +0xC8 = how many). */
static const unsigned short rebel_fighters[] = { 122, 123, 124, 125 };  /* A-wing, B-wing, X-wing, Y-wing */
static const unsigned short sp_corvette2[] = { 35 };
static const unsigned short sp_corvettes[] = { 26, 35 };
static const unsigned short sp_cruiser[] = { 52 };

static const ds_phase_t ph_gunner[] = {
    { K_GROUP, 0, 4, rebel_fighters, 4, 0, "Engines are dead and Rebel fighters are coming down the lane. Man the gun port and shoot down four of them.",
      FIGHTER_DOWN, "Good shooting. Bombers are forming up behind them.", .goal = "Shoot down four Rebel fighters." },
    { K_TYPE_PLAYER, 125, 3, 0, 0, 150, "Y-wings are lining up on us. Stop three of them before they release.",
      "Bomber destroyed. %d to go.", "The bombers are finished. The Star Destroyer is one minute out.", "The bombers got through to us.", .goal = "Stop three Y-wings." },
    { K_WAIT, 0, 75, 0, 0, 0, "Hold them off until the tractor beam has us.", 0, "Tractor beam locked on. Welcome aboard, gunner.", .goal = "Hold out until help arrives." },
};
/* The shuttle sits at the end of the lane the Rebel flocks come down (the
 * A-wings' spline: x -1655, from z 2476 to z -1600, 24 seconds), looking up
 * it: its guns only swing 22 degrees to each side. */
static const struct ds_stage st_gunner[] = {
    { 7, 0, 0 }, { 89, 0, 12 }, { 11, 0, 25 }, { 90, 0, 45 }, { 91, 0, 70 },
    { 92, 1, 0 }, { 93, 1, 25 },
    { 94, 2, 0 },
    { 26, -1, 0 }, { 35, -1, 0 }, { 41, -1, 0 }, { 57, -1, 0 }, { 13, -1, 0 }, { 14, -1, 0 }, { 15, -1, 0 }, { 17, -1, 0 }, { 39, -1, 0 },
};
static const struct ds_poke pk_gunner[] = {
    PF(43, 0x10, -1655.0f), PF(43, 0x14, 4195.0f), PF(43, 0x18, -2150.0f),
    PU(89, 0xC4, 8), PU(91, 0xC4, 42), PU(92, 0xC4, 42), PU(93, 0xC4, 42), PU(94, 0xC4, 10),
};
static const struct ds_edit ed_space[] = {
    { 122, -1, 0, 30 }, { 123, -1, 0, 40 }, { 124, -1, 0, 40 }, { 125, -1, 0, 50 }, { 116, -1, 0, 250 }, { 127, -1, 0, 200 }, { 114, -1, 0, 1500 },
};

static const ds_phase_t ph_passage[] = {
    { K_WAIT, 0, 6, 0, 0, 0, "The Rebels are feeding fighters down a lane from their cruiser. Lay three sensor buoys in it: hold on each marker while the buoy deploys.", 0,
      "Buoy one is transmitting. Next marker, up the lane.", 0, -1655.0f, -1500.0f, 250.0f, .goal = "Lay three sensor buoys." },
    { K_WAIT, 0, 6, 0, 0, 0, 0, 0, "Buoy two is transmitting. One more.", 0, -1655.0f, -300.0f, 250.0f },
    { K_WAIT, 0, 6, 0, 0, 0, 0, 0, "All three buoys are up. The cruiser is passing on your right.", 0, -1655.0f, 900.0f, 250.0f },
    { K_WAIT, 0, 20, 0, 0, 0, "Get inside sensor range of the cruiser and stay with it while we read its shields. Keep clear of its hull.", 0,
      "We have its shield codes. Run for the Star Destroyer, shuttle.", 0, -970.0f, 400.0f, 700.0f, 0, 0, 52, .goal = "Scan the Rebel cruiser." },
    { K_REACH, 0, 0, 0, 0, 100, 0, 0, "The shuttle is in the tractor beam. The fleet has everything it needs.",
      "The fleet could not wait for you.", -2066.0f, -3400.0f, 300.0f, .goal = "Return to the Star Destroyer." },
};
/* The fighters' lane is the A-wings' spline: x -1650, from z 2476 down to
 * z -1600 at 165 units a second. The cruiser (52) comes down x -970 from
 * z 2320 to z -1740 at 50. The shuttle does 128. */
static const struct ds_stage st_passage[] = {
    { 7, 0, 0 }, { 41, 0, 0 }, { 57, 0, 0 },
    { 89, 0, 8 }, { 90, 0, 20 }, { 91, 1, 0 }, { 92, 2, 0 },
    { 11, 3, 0 }, { 93, 3, 8 }, { 94, 4, 0 },
    { 26, -1, 0 }, { 35, -1, 0 },
};
static const struct ds_poke pk_passage[] = {
    PF(43, 0x10, -2066.0f), PF(43, 0x14, 4250.0f), PF(43, 0x18, -3700.0f),
    PU(89, 0xC4, 8), PU(90, 0xC4, 8), PU(91, 0xC4, 8), PU(92, 0xC4, 8), PU(93, 0xC4, 42), PU(94, 0xC4, 10),
};

static const ds_phase_t ph_fleet[] = {
    { K_GROUP, 0, 6, rebel_fighters, 4, 0, "The Rebel fleet is committed. Dark Squadron, break their fighter screen: six kills.",
      FIGHTER_DOWN, "Their screen is thinning. Two corvettes are making a run at the Star Destroyers.", .goal = "Destroy six Rebel fighters." },
    { K_SERIALS, 0, 0, sp_corvettes, 2, 210, "Stop both corvettes before they reach the line.",
      "Corvette destroyed. %d to go.", "Both corvettes are gone. Their cruiser is alone.", "The corvettes broke through the line.", .goal = "Stop both corvettes." },
    { K_SERIALS, 0, 0, sp_cruiser, 1, 240, "All fighters, attack the Rebel cruiser before it brings its guns to bear. Break off before you hit the hull.", 0,
      "The cruiser is breaking up. The battle is ours, Dark Squadron.", "The cruiser has broken the line.", .goal = "Destroy the Rebel cruiser." },
};
static const struct ds_stage st_fleet[] = {
    { 7, 0, 0 }, { 11, 0, 10 }, { 41, 0, 0 }, { 57, 0, 0 }, { 89, 0, 40 }, { 90, 0, 70 },
    { 26, 1, 0 }, { 35, 1, 0 }, { 91, 1, 20 },
    { 92, 2, 0 }, { 93, 2, 30 }, { 94, 2, 60 },
};
static const struct ds_poke pk_fleet[] = {
    PF(43, 0x10, -2066.0f), PF(43, 0x14, 4250.0f), PF(43, 0x18, -3700.0f),
    PU(89, 0xC4, 10), PU(91, 0xC4, 42), PU(93, 0xC4, 8), PU(94, 0xC4, 10),
};

/* The corvettes (116) fly their run at the Star Destroyers whatever happens,
 * and in the prototype the Star Destroyers' guns pick them off as they come
 * into range (one 70 seconds after it sets out, the other 105): left alone,
 * "stop both corvettes" came true by itself. Here only the player's fire
 * counts. One corvette crawls down the middle; the other does a 70-second
 * lap round the Star Destroyers at 200 units a second and passes the line
 * 30, 100 and 170 seconds after it sets out: the limit leaves three passes
 * at it (with 150 seconds the test pilot, who chases it instead of cutting
 * across, ran out of time in one run of three). */
static const struct ds_edit ed_fleet[] = {
    { 122, -1, 0, 30 }, { 123, -1, 0, 40 }, { 124, -1, 0, 40 }, { 125, -1, 0, 50 }, { 116, -1, 0, 400, 1 }, { 127, -1, 0, 200 }, { 114, -1, 0, 1000 },
};
static const struct ds_edit ed_night[] = {
    { 124, -1, 0, 20 },         /* 200 in the prototype, where nothing asks for them to be shot down */
};
static const struct ds_edit ed_furball[] = {
    { 124, -1, 0, 30 },
    { 124, 54, 0, 60, 1 }, { 124, 55, 0, 60, 1 }, { 124, 56, 0, 60, 1 }, { 124, 92, 0, 60, 1 },   /* nmeX_Wing_Type4Solo001..004, the aces: they hunt the player, and only the player can bring them down */
};
/* The city as Factor 5 left it: balloons and freighters go down to one hit
 * (10 points), X-wings to two, and the Imperial side's own guns and wingmen
 * finish them before the player gets there. In a mission they wait for the
 * player and take a few hits. */
static const struct ds_edit ed_ground_assault[] = {
    { 80, -1, 1, 120, 1 }, { 68, -1, 1, 120, 1 }, { 142, -1, 1, 0 }, { 186, -1, 0, 900 }, { 124, -1, 0, 40, 1 }, { 138, -1, 0, 30000 }, { 85, -1, 1, 90 },
};
static const struct ds_stage st_ground_assault[] = {
    { 3, 0, 0 }, { G_LOADER, 0, 0 }, { G_LOADER + 1, 0, 0 }, { G_LOADER + 2, 0, 0 }, { G_LOADER + 3, 0, 0 }, { G_LOADER + 4, 0, 0 }, { 689, 0, 0 },     /* the landings */
    { 6, -1, 0 }, { 7, -1, 0 }, { G_WALKER, -1, 0 }, { G_WALKER + 1, -1, 0 },       /* the other walkers: drops_tick() */
    { 8, 3, 12 }, { 9, 3, 12 }, { 10, 3, 40 }, { 11, 3, 40 },       /* its A-wings: two pairs for the counter-attack, the others stay away */
    { 12, -1, 0 }, { 13, -1, 0 }, { 14, -1, 0 }, { 15, -1, 0 }, { 16, -1, 0 }, { 17, -1, 0 }, { 18, -1, 0 }, { 19, -1, 0 }, { 20, -1, 0 }, { 21, -1, 0 }, { 22, -1, 0 },
    { G_GUN, 0, 3 }, { G_GUN + 1, 0, 3 }, { G_GUN + 2, 1, 0 }, { G_GUN + 3, 1, 0 }, { G_GUN + 4, 1, 0 },
    { G_FLAK, 0, 0 }, { G_FLAK + 1, 0, 0 }, { G_FLAK + 2, 0, 0 }, { G_FLAK2, 0, 0 }, { G_FLAK2 + 1, 0, 0 }, { G_FLAK2 + 2, 0, 0 },
    { G_TIE + 0, 0, 0 }, { G_TIE + 1, 0, 0 }, { G_TIE + 2, 0, 0 }, { G_TIE + 3, 0, 0 }, { G_TIE + 4, 0, 0 }, { G_TIE + 5, 0, 0 },
    { G_XWING + 0, 0, 0 }, { G_XWING + 1, 0, 0 }, { G_XWING + 2, 0, 0 }, { G_XWING + 3, 0, 0 }, { G_XWING2, 0, 0 }, { G_XWING2 + 1, 0, 0 }, { G_XWING2 + 2, 0, 0 },
    { G_SQUAD + 0, 0, 0.5f }, { G_SQUAD + 1, 0, 0.5f }, { G_SQUAD + 2, 1, 0 }, { G_SQUAD + 3, 1, 0 }, { G_SQUAD + 4, 1, 6 }, { G_SQUAD + 5, 1, 6 }, { G_SQUAD + 6, 1, 12 },
    { G_SQUAD + 7, 1, 12 }, { G_SQUAD + 8, 1, 18 }, { G_SQUAD + 9, 1, 18 }, { G_SQUAD + 10, 1, 24 }, { G_SQUAD + 11, 1, 24 }, { G_SQUAD + 12, 1, 30 }, { G_SQUAD + 13, 1, 30 },
    { G_SQUAD + 14, 1, 36 }, { G_SQUAD + 15, 1, 36 }, { G_SQUAD + 16, 3, 24 }, { G_SQUAD + 17, 3, 24 }, { G_SQUAD + 18, 3, 46 }, { G_SQUAD + 19, 3, 46 },
    { G_TROOPERS, 0, 0.5f }, { G_TROOPERS + 1, 0, 0.5f }, { G_TROOPERS + 2, 0, 1.5f },
};
static const struct ds_poke pk_ground_assault[] = {
    PF(689, 0x10, LAND_X - 60), PF(689, 0x14, 760.0f), PF(689, 0x18, LAND_Z - 1750),
    PF(3, 0x10, LAND_X), PF(3, 0x14, 300.0f), PF(3, 0x18, LAND_Z - 1400),
};
static const struct ds_edit ed_first_strike[] = {
    { 70, -1, 1, 60, 1 },       /* Rebel, not neutral: the game only credits the player with enemies */
    { 124, -1, 0, 30, 2 }, { CONVOY, -1, 0, 400, 1 },
    { 68, 478, 1, 0 },          /* the guns on the balloons are Rebel */
};

static const ds_mission_t missions[] = {
    { "FIRST STRIKE",    "Blind the city and close the sky above it",       0, -1, "",              "First Strike",
      ph_first_strike, 3, 300, 400, 540,  15, 13, 11,  2, ed_first_strike, 4, pk_first_strike, sizeof pk_first_strike / sizeof pk_first_strike[0], st_first_strike, sizeof st_first_strike / sizeof st_first_strike[0], 0, 10 },
    { "GROUND ASSAULT",  "Silence the anti-aircraft guns and take the city",      1, -1, "prototype01:2", "Ground Assault",
      ph_ground_assault, 4,  390, 500, 640,  40, 25, 10,  2, ed_ground_assault, sizeof ed_ground_assault / sizeof ed_ground_assault[0], pk_ground_assault, sizeof pk_ground_assault / sizeof pk_ground_assault[0], st_ground_assault, sizeof st_ground_assault / sizeof st_ground_assault[0], 0 },    /* the walker's own 600 points: with 400 the gauge began two thirds full */
    { "FURBALL AT DUSK", "Break the Rebel counter-attack",                  3, 11, "prototype01:4", "Furball at Dusk",
      ph_furball, 2,      240, 330, 480,  16, 12, 10,  2, ed_furball, 5, 0, 0, 0, 0, 200 },
    { "NIGHT HUNT",      "Cut the Rebel supply line over the dunes",        4, 14, "prototype01:5", "Night Hunt",
      ph_night_hunt, 2,   240, 360, 540,  12, 11, 10,  2, ed_night, 1 },
    { "GUNNER'S CHAIR",  "Hold the stranded shuttle until help arrives",    7, 17, "prototype01:8", "Gunner's Chair",
      ph_gunner, 3,       240, 300, 420,  14, 9, 5,  2, ed_space, 7, pk_gunner, 8, st_gunner, 17, 300 },
    { "SAFE PASSAGE",    "Mark the Rebel fighter lane and read their flagship", 7, 16, "prototype01:8", "Safe Passage",
      ph_passage, 5,      150, 190, 270,  3, 1, 0,  2, ed_space, 7, pk_passage, 9, st_passage, 12, 60 },
    { "FLEET ACTION",    "Break the Rebel line",                            7, 14, "prototype01:8", "Fleet Action",
      ph_fleet, 3,        240, 330, 480,  14, 10, 8,  2, ed_fleet, 7, pk_fleet, 7, st_fleet, 12, 0 },
};
#define N_MISSIONS ((int)(sizeof missions / sizeof missions[0]))

/* ---- state ----------------------------------------------------------------- */
enum { S_OFF, S_WAIT, S_RUN, S_WON, S_LOST };
static struct {
    int on, log, id, state, phase;
    float r_t; int r_kills, r_shots, r_hits, r_lost, r_prestige, r_medal;      /* a won mission's figures, for ds_gameover.c */
    float t_phase, t_card, t_radio, t_over, t_nav;
    unsigned k_any[512], k_player[512];         /* destroyed since the mission began: by anyone, by the player */
    unsigned base_any, base_player;             /* the phase's type, counted when the phase began */
    unsigned char dead[4096];                   /* level objects destroyed, by serial number */
    int last_left, out_of_lives, protect_lost, script_done;
    unsigned base_group;                        /* K_GROUP: the player's kills among the group when the phase began */
    float held, t_prev; int inside;             /* K_WAIT around a point: seconds spent inside its radius */
    float fx, fz, t_follow; int f_seen;         /* where the object a phase follows was last seen */
    unsigned kills;                             /* the player's score: a balloon's own guns, which go down with it, are not counted */
    unsigned char staged[128];                   /* stage entries already on */
    float t_hp;
    float t_next;                               /* the objective is met: when the next one starts */
    int cut, cut_shot, cut_shots, cut_old_hud;  /* a cutscene: 0 none, 1 an objective, 2 the end of the mission; the shot, from 0 */
    float cut_t, cut_prev, cut_total;           /* seconds into the shot; `now` at the last frame; all cutscenes so far */
} M = { -1 };

static unsigned frame_no, end_frame = 0xFFFFFFFFu;     /* game frames; the one where the game last wanted to leave the level */

int ds_campaign_on(void)
{
    if (M.on < 0) {
        const char *c = getenv("DS_CAMPAIGN");          /* "0" = free flight, picked in the menu */
        M.on = c && *c && strcmp(c, "0") ? 1 : 0;
        M.log = getenv("DS_CAMPAIGN_LOG") ? 1 : 0;
        M.id = -1;
    }
    return M.on;
}

#define CLOG(...) do { if (M.log) { fprintf(stderr, "[CAMPAIGN] " __VA_ARGS__); fputc('\n', stderr); fflush(stderr); } } while (0)

static void line(int i, const char *s) { strncpy(ds_line_text[i], s ? s : "", sizeof ds_line_text[i] - 1); ds_line_text[i][sizeof ds_line_text[i] - 1] = 0; }
/* A radio message: one line above "Prestige", or two when it is long, and
 * its voice (ds_voice.c). One that comes while another is being spoken waits
 * its turn; a count of what is left only waits until a newer message comes. */
extern float ds_voice_say(const char *s);
extern void ds_voice_beat(void);
extern void ds_game_music(int mission);
extern void ds_game_music_end(void);
extern void ds_sound_clock(void);
static struct { char s[160]; int count; } said_next[6]; static int said_n; static float said_until;
#define RADIO_WIDTH 46
static void radio_show(const char *s, float now)
{
    size_t n, cut, i; char a[160]; float t;
    n = strlen(s);
    if (n <= RADIO_WIDTH) { line(DS_LINE_RADIO, ""); line(DS_LINE_RADIO2, s); }
    else {
        cut = n / 2;                            /* the space nearest the middle */
        for (i = 0; i < n / 2; i++) {
            if (s[n / 2 + i] == ' ') { cut = n / 2 + i; break; }
            if (s[n / 2 - i] == ' ') { cut = n / 2 - i; break; }
        }
        if (cut >= sizeof a) cut = sizeof a - 1;
        memcpy(a, s, cut); a[cut] = 0;
        line(DS_LINE_RADIO, a); line(DS_LINE_RADIO2, s + cut + (s[cut] == ' '));
    }
    t = ds_voice_say(s);
    M.t_radio = now + (n > RADIO_WIDTH ? 8.0f : 6.0f);
    if (M.t_radio < now + t + 1.0f) M.t_radio = now + t + 1.0f;
    said_until = now + (t > 0 ? t + 0.25f : 3.0f);
    CLOG("radio: %s (%.1f s)", s, t);
}
static void radio_tick(float now)
{
    if (!said_n || now < said_until) return;
    radio_show(said_next[0].s, now);
    memmove(said_next, said_next + 1, --said_n * sizeof said_next[0]);
}
static void radio_put(const char *s, int count, float now)
{
    if (!s || !*s) return;
    if (said_n && said_next[said_n - 1].count) said_n--;
    if (said_n == 6) return;
    snprintf(said_next[said_n].s, sizeof said_next[0].s, "%s", s); said_next[said_n++].count = count;
    radio_tick(now);
}
static void radio(const char *s, float now) { radio_put(s, 0, now); }

/* ---- the record of medals, and the menu ------------------------------------
 * game\campaign.txt keeps the best result of each mission: one line each,
 * "mission medal seconds" (medal 0 none, 1 bronze, 2 silver, 3 gold). The F1
 * menu lists the missions with what was won. */
#define RECORD_FILE "game\\campaign.txt"
static struct { int done, medal; float t; } best[16];
static void record_load(void)
{
    FILE *f = fopen(RECORD_FILE, "r"); char ln[128]; int id, medal, seven = 0; float t;
    memset(best, 0, sizeof best);
    if (!f) return;
    while (fgets(ln, sizeof ln, f)) {
        if (strstr(ln, "seven missions")) seven = 1;
        if (ln[0] == '#' || sscanf(ln, "%d %d %f", &id, &medal, &t) != 3) continue;
        if (!seven && id > 1) id = id < 4 ? 0 : id - 1;     /* until trial 59 there were eight: 2 and 3 have become Ground Assault */
        if (id >= 1 && id <= N_MISSIONS && medal >= 0 && medal <= 3) {
            best[id - 1].done = 1; best[id - 1].medal = medal; best[id - 1].t = t;
        }
    }
    fclose(f);
}
static void record_save(int id, int medal, float t)
{
    FILE *f; int i;
    record_load();
    if (best[id].done && (best[id].medal > medal || (best[id].medal == medal && best[id].t <= t))) return;
    best[id].done = 1; best[id].medal = medal; best[id].t = t;
    f = fopen(RECORD_FILE, "w");
    if (!f) return;
    fprintf(f, "# Operation Sandstorm (seven missions), best results: mission, medal (0 none, 1 bronze, 2 silver, 3 gold), seconds\n");
    for (i = 0; i < N_MISSIONS; i++) if (best[i].done) fprintf(f, "%d %d %.0f\n", i + 1, best[i].medal, best[i].t);
    fclose(f);
}

/* The menu's entries for the missions: label, startlvl.txt contents, and what
 * to set in the environment. Returns how many, and the one being played. */
static const char *const ride[] = { "TIE Fighter", "AT-ST", "TIE Interceptor", "TIE Advanced", "Shuttle gun port", "Lambda shuttle", "TIE Advanced" };
/* For the main menu: a mission's name, one-line brief, craft, best medal
 * (-1 = not completed) and best time. Returns 0 past the last. */
int ds_campaign_info(int i, const char **name, const char **brief, const char **craft, int *medal, float *t)
{
    static int loaded;
    if (!loaded) { loaded = 1; record_load(); }
    if (i < 0 || i >= N_MISSIONS) return 0;
    *name = missions[i].label; *brief = missions[i].brief; *craft = i < (int)(sizeof ride / sizeof ride[0]) ? ride[i] : "";
    *medal = best[i].done ? best[i].medal : -1; *t = best[i].t;
    return 1;
}
/* What medal 1 to 3 takes; lost = -1: any number of craft. */
int ds_campaign_goal(int i, int medal, float *t, int *kills, int *lost)
{
    const ds_mission_t *m;
    if (i < 0 || i >= N_MISSIONS) return 0;
    m = &missions[i];
    *t = medal == 3 ? m->t_gold : medal == 2 ? m->t_silver : m->t_bronze;
    *kills = medal == 3 ? m->k_gold : medal == 2 ? m->k_silver : m->k_bronze;
    *lost = medal == 3 ? 0 : medal == 2 ? 1 : -1;
    return 1;
}
int ds_campaign_menu(const char **labels, const char **contents, const char **envs, int max, int *current)
{
    static char lab[16][64], env[16][40];
    static const char *const medal[] = { "done", "BRONZE", "SILVER", "GOLD" };
    const char *e = getenv("DS_MISSION"); int i;
    record_load();
    for (i = 0; i < N_MISSIONS && i < max && i < 16; i++) {
        snprintf(lab[i], sizeof lab[i], "%-15s  %-16s  %s", missions[i].label, i < (int)(sizeof ride / sizeof ride[0]) ? ride[i] : "", best[i].done ? medal[best[i].medal] : "");
        snprintf(env[i], sizeof env[i], "DS_CAMPAIGN=1;DS_MISSION=%d", i);
        labels[i] = lab[i]; contents[i] = missions[i].level; envs[i] = env[i];
    }
    if (current) *current = e && *e && atoi(e) >= 0 && atoi(e) < i ? atoi(e) : 0;
    return i;
}

/* Before the game starts: the campaign decides what loads. The mission asked
 * for (DS_MISSION, as the menu and the end of a mission set it), or else the
 * first one not completed yet; its level goes into startlvl.txt, whatever an
 * earlier session left there. */
void ds_campaign_boot(void)
{
    static char var[32], text[96];
    const char *e = getenv("DS_MISSION"); int id = -1, i; FILE *f;
    if (!ds_campaign_on()) return;
    if (e && *e) id = atoi(e);
    else {
        record_load();
        for (i = 0; i < N_MISSIONS && best[i].done; i++) ;
        id = i < N_MISSIONS ? i : 0;
    }
    if (id < 0 || id >= N_MISSIONS) id = 0;
    sprintf(var, "DS_MISSION=%d", id); _putenv(var);
    if (!getenv("RECOMP_LOADING_TEXT")) { snprintf(text, sizeof text, "RECOMP_LOADING_TEXT=%s", missions[id].label); _putenv(text); }
    if (missions[id].level[0]) {
        f = fopen("game\\startlvl.txt", "w");
        if (f) { fprintf(f, "%s\n", missions[id].level); fclose(f); }
    } else remove("game\\startlvl.txt");
    fprintf(stderr, "[CAMPAIGN] starting on mission %d, %s\n", id + 1, missions[id].title); fflush(stderr);
}

/* Back to the main menu (ds_menu.c), on the list of missions when one was
 * being played. Returns 0 when the game was started without the menu. */
static int ds_goto_menu(const char *why)
{
    char buf[16];
    if (!getenv("DS_MENU")) return 0;
    sprintf(buf, "%d", M.id < 0 ? 0 : M.id);
    SetEnvironmentVariableA("DS_MISSION", buf);
    SetEnvironmentVariableA("DS_MENU", ds_campaign_on() ? "2" : "1");
    fprintf(stderr, "[CAMPAIGN] %s: back to the main menu\n", why); fflush(stderr);
    xbox_FramebufferWindowRestart("", "Main menu");
    return 1;
}

static void ds_goto_mission(int id, const char *why)
{
    char buf[16]; const ds_mission_t *m = &missions[id];
    sprintf(buf, "%d", id);
    SetEnvironmentVariableA("DS_MISSION", buf);
    fprintf(stderr, "[CAMPAIGN] %s: starting mission %d, %s\n", why, id + 1, m->title); fflush(stderr);
    xbox_FramebufferWindowRestart(m->level, m->label);
}

int ds_pause_open(void) { return MEM8(PAUSE_OPEN) != 0; }
static void frame(void);
static void on_kill(uint32_t obj, uint32_t type, uint32_t serial, uint32_t team, int by_player);

/* From the level loader. The first load picks the mission and the craft; a
 * later one is the game moving on by itself, which the campaign replaces. */
void ds_campaign_level(int sublevel, int load_number)
{
    const char *e; int i, id = -1;
    static const int by_sub[8] = { 0, 1, -1, 2, 3, -1, -1, 4 };    /* the mission a level starts when none is asked for */
    if (ds_campaign_on() || getenv("DS_TEST_KILL") || getenv("DS_TEST_SERIAL") || getenv("DS_TEST_DIE") || getenv("DS_TEST_OBJECTS") || getenv("DS_TEST_PROBE") || getenv("DS_TEST_SCAN") || getenv("DS_TEST_BOT") || getenv("DS_TEST_PRESS")) ds_frame_hook = frame;
    if (!ds_campaign_on()) { extern int ds_bridge_on; if (!ds_bridge_on) ds_game_music(0); return; }
    ds_kill_hook = on_kill;
    if (load_number > 1) {
        if (M.id >= 0) ds_goto_mission(M.state == S_WON || (M.state == S_RUN && !M.out_of_lives) ? (M.id + 1) % N_MISSIONS : M.id, "the game loads another level");
        return;
    }
    e = getenv("DS_MISSION");
    if (e && *e) { i = atoi(e); if (i >= 0 && i < N_MISSIONS && missions[i].sub == sublevel) id = i; }
    if (id < 0 && sublevel >= 0 && sublevel < 8) id = by_sub[sublevel];
    M.id = id;
    M.state = id >= 0 ? S_WAIT : S_OFF;
    ds_game_music(id + 1);
    if (id >= 0 && !(getenv("DS_CUT") && atoi(getenv("DS_CUT")) != 1)) { ds_cut_active = 1; MEM8(HUD_OFF) = 1; }     /* it opens on a cutscene */
    said_n = 0; said_until = 0;
    if (id >= 0) {
        fprintf(stderr, "[CAMPAIGN] mission %d, %s, on sub-level %d\n", id + 1, missions[id].title, sublevel); fflush(stderr);
        ds_team_override = missions[id].team;
        if (missions[id].craft >= 0 && !getenv("DS_CRAFT") && MEM32(0x9EB8B4) != 0x33) {
            fprintf(stderr, "[CAMPAIGN] craft id %u replaced by %d\n", MEM32(0x9EB8B4), missions[id].craft);
            MEM32(0x9EB8B4) = (uint32_t)missions[id].craft;
        }
    }
}

/* ---- the level's records ---------------------------------------------------
 * l3d.cpp: [0x9BF420] = the level's `dat` section once loaded: +4 = number of
 * records, +8 = table of pointers to them. A record: type at +0, serial
 * number at +4, position at +0x10, heading in degrees at +0x20 (float). The
 * block whose offset is at 0x669F20 (per type) starts with the "wait" switch:
 * while it is not 0 the game does not create the object (sub_000F26E0, asked
 * every frame for every record not created yet); hit points at +0x10. */
static uint32_t rec_table(uint32_t *n)
{
    uint32_t D = MEM32(0x9BF420), tab;
    *n = 0;
    if (D < 0x10000) return 0;
    tab = MEM32(D + 8);
    if (tab < 0x10000 || MEM32(D + 4) > 8192) return 0;
    *n = MEM32(D + 4);
    return tab;
}

static uint32_t rec_wait(uint32_t rec)
{
    uint32_t t = MEM16(rec), o = MEM16(0x669F20 + t * 0x3C);
    if (!o) o = MEM16(0x669F1E + t * 0x3C);
    if (!o) o = MEM16(0x669F1C + t * 0x3C);
    return o ? rec + o : 0;
}

/* Every record with that serial number (or of that type: serial = -type). */
static int rec_each(int serial, void (*fn)(uint32_t rec, const void *arg), const void *arg)
{
    uint32_t n, tab = rec_table(&n), i; int hits = 0;
    for (i = 0; i < n; i++) {
        uint32_t r = MEM32(tab + 4 * i);
        if (r < 0x10000) continue;
        if (serial >= 0 ? MEM32(r + 4) != (uint32_t)serial : MEM16(r) != (uint32_t)-serial) continue;
        fn(r, arg); hits++;
    }
    return hits;
}

static void rec_poke(uint32_t rec, const void *arg)
{
    const struct ds_poke *k = (const struct ds_poke *)arg;
    if (k->is_float) MEMF(rec + (uint32_t)k->off) = k->f; else MEM32(rec + (uint32_t)k->off) = k->u;
}
static void rec_set_wait(uint32_t rec, const void *arg)
{
    uint32_t w = rec_wait(rec);
    if (w) MEM32(w) = *(const uint32_t *)arg;
}

static void convoy_paths(void), street_paths(void);
float ds_ground_under(float x, float z);
/* From the wrapper of sub_000F2850, which has just listed the level's records
 * and created nothing yet. */
void ds_campaign_world(void)
{
    const ds_mission_t *m; int i; uint32_t n; static const uint32_t one = 1, zero = 0;
    if (getenv("DS_RECORDS")) {
        uint32_t tab = rec_table(&n), k;
        for (k = 0; k < n; k++) {
            uint32_t r = MEM32(tab + 4 * k), w = r > 0x10000 ? rec_wait(r) : 0;
            if (r > 0x10000) fprintf(stderr, "[RECORD] %u: type %u serial %u at %.0f %.0f %.0f wait %d\n", k, MEM16(r), MEM32(r + 4), MEMF(r + 0x10), MEMF(r + 0x14), MEMF(r + 0x18), w ? (int)MEM32(w) : -1);
        }
        fflush(stderr);
    }
    if (M.on == 1 && M.id >= 0) {
        m = &missions[M.id];
        memset(M.staged, 0, sizeof M.staged);
        for (i = 0; i < m->npokes; i++)
            if (!rec_each(m->pokes[i].serial, rec_poke, &m->pokes[i])) fprintf(stderr, "[CAMPAIGN] no level record %d to change\n", m->pokes[i].serial);
        for (i = 0; i < m->nstage && i < (int)sizeof M.staged; i++) {
            const struct ds_stage *g = &m->stage[i];
            int now_ = g->phase == 0 && g->delay <= 0;
            if (!rec_each(g->serial, rec_set_wait, now_ ? &zero : &one)) fprintf(stderr, "[CAMPAIGN] no level record %d to stage\n", g->serial);
            M.staged[i] = (unsigned char)now_;
        }
        CLOG("level records: %d changed, %d staged", m->npokes, m->nstage);
        if (M.id == 0) convoy_paths(); else if (M.id == 1) street_paths();
    }
    {   /* DS_POKE="serial:hexoffset:f|u:value;..." : more changes, for experiments */
        const char *e = getenv("DS_POKE"); char buf[512], *t;
        if (e) {
            strncpy(buf, e, 511); buf[511] = 0;
            for (t = strtok(buf, ";"); t; t = strtok(0, ";")) {
                struct ds_poke k; char kind = 'u'; double v = 0; unsigned off = 0;
                if (sscanf(t, "%d:%x:%c:%lf", &k.serial, &off, &kind, &v) != 4) continue;
                k.off = (int)off; k.is_float = kind == 'f'; k.f = (float)v; k.u = (unsigned)v;
                fprintf(stderr, "[CAMPAIGN] DS_POKE record %d +0x%X = %g (%d records)\n", k.serial, off, v, rec_each(k.serial, rec_poke, &k));
            }
        }
    }
    fflush(stderr);
}

#define LANDING_ON (M.id == 1 && M.phase == 0 && M.cut == 1)
/* Objects whose time has come. */
static void stage_tick(const ds_mission_t *m, float now)
{
    static const uint32_t zero = 0; static int wave; int i;
    if (M.id != 1 || M.phase != 3) wave = 0;            /* Ground Assault: the counter-attack comes in three waves */
    else if (wave == 0 && now - M.t_phase > 24) { wave = 1; radio("Second wave, coming in from the side streets.", now); }
    else if (wave == 1 && now - M.t_phase > 46) { wave = 2; radio("Last wave. Hold on, walker one, the column is close.", now); }
    for (i = 0; i < m->nstage && i < (int)sizeof M.staged; i++) {
        const struct ds_stage *g = &m->stage[i];
        if (M.staged[i] || g->phase < 0) continue;
        if (LANDING_ON) { if (g->delay > 0) continue; }        /* nobody fires on the transports */
        if (M.phase < g->phase || (M.phase == g->phase && now - M.t_phase < g->delay)) continue;
        M.staged[i] = 1;
        rec_each(g->serial, rec_set_wait, &zero);
        CLOG("level object %d comes on at %.1f s (phase %d)", g->serial, now, M.phase + 1);
    }
}

/* Team numbers as the level records hold them: 0 = team 2 (Imperial),
 * 1 = team 1 (Rebel), 2 = team 3 (neutral); the offset of the field is in the
 * game's table of object types (0x669F04, 0x3C bytes a type); hit points are
 * at +0x10 of the block whose offset is at 0x669F20. */
void ds_campaign_record(uint32_t dat)
{
    const ds_mission_t *m; int i; uint32_t type, serial, off;
    if (M.on != 1 || M.id < 0) return;
    m = &missions[M.id];
    type = MEM16(dat); serial = MEM32(dat + 4);
    for (i = 0; i < m->nedits; i++) {
        const struct ds_edit *e = &m->edits[i];
        if ((uint32_t)e->type != type || (e->serial >= 0 && (uint32_t)e->serial != serial)) continue;
        if (e->team && (off = MEM16(0x669F04 + type * 0x3C)) != 0) {
            static const unsigned char to_record[4] = { 0, 1, 0, 2 };
            MEM32(dat + off) = to_record[e->team & 3];
        }
        if (e->hp && (off = MEM16(0x669F20 + type * 0x3C)) != 0) MEM32(dat + off + 0x10) = (uint32_t)e->hp;
    }
}

/* First Strike: a hit on a corvette's gun counts on its hull, or the guns would
 * soak up part of the player's fire. Returns the handler of the damage to use. */
static int guns_free;
uint32_t ds_campaign_hull(uint32_t c)
{
    uint32_t obj = MEM32(c + 4), dat = MEM32(c + 8), s; int i;
    if (M.on != 1 || M.id != 0 || guns_free || obj < 0x10000 || dat < 0x10000 || MEM16(dat) != 116 || !(MEM32(obj + 0x13C) & TURRET)) return c;
    s = MEM32(dat + 4);
    for (i = 0; i < hull_n; i++)
        if (hulls[i].serial == s && MEM32(hulls[i].obj + 4) == hulls[i].id && (int)MEM32(hulls[i].obj + 0xD4) > 0) return hulls[i].handler;
    return c;
}
static int guns_free;                           /* the hit being made is guns_tick()'s */
int ds_campaign_hit(uint32_t obj, uint32_t dat, uint32_t hit)
{
    extern void sub_000C5EB0(void);             /* object from its id */
    const ds_mission_t *m; int i; uint32_t type, serial, at;
    if (M.on != 1 || M.id < 0 || dat < 0x10000 || guns_free) return 1;
    m = &missions[M.id];
    if (!m->nedits) return 1;
    type = MEM16(dat); serial = MEM32(dat + 4);
    if (M.id == 1 && obj > 0x10000 && (MEM32(obj + 0x13C) & 0x4000u) && MEM32(hit + 0xC) == 6 && MEM32(hit + 4) != 0xFFFFFFFFu) {
        at = ds_call(sub_000C5EB0, MEM32(hit + 4), 0, 0, 0);    /* the walker does not hurt itself on a tripod gun: it treads on it, see tripod_tick() */
        if (at > 0x10000 && MEM32(at) == 0x548EA4u) return 0;
    }
    for (i = 0; i < m->nedits; i++) {
        const struct ds_edit *e = &m->edits[i];
        if (!e->player_only || (uint32_t)e->type != type || (e->serial >= 0 && (uint32_t)e->serial != serial)) continue;
        if (MEM32(hit + 4) == 0xFFFFFFFFu) return 0;
        at = ds_call(sub_000C5EB0, MEM32(hit + 4), 0, 0, 0);
        if (at > 0x10000 && (MEM32(at + 0x13C) & 0x4000u)) return 1;
        return e->player_only == 2 && obj > 0x10000 && (int)MEM32(obj + 0xD4) > 2 * (int)MEM32(hit + 0x14);
    }
    return 1;
}

int ds_campaign_script_goto(int sublevel)
{
    if (!ds_campaign_on() || M.id < 0 || M.state == S_OFF) return 0;
    M.script_done = 1;          /* the mission decides when the level ends */
    end_frame = frame_no;
    CLOG("the level's own script wanted sub-level %d: ignored", sublevel);
    return 1;
}

int ds_campaign_keep_running(void)
{
    return ds_campaign_on() && M.id >= 0 && M.state != S_OFF && end_frame == frame_no;
}

int ds_campaign_level_end(int success)
{
    if (!success && MEM8(PAUSE_OPEN) && ds_goto_menu("mission aborted")) return 1;      /* "Abort mission", confirmed in the pause menu */
    if (!ds_campaign_on() || M.id < 0 || M.state == S_OFF) return 0;
    if (!success && MEM8(PAUSE_OPEN)) {         /* the same without a main menu: the mission starts over */
        ds_goto_mission(M.state == S_WON ? (M.id + 1) % N_MISSIONS : M.id, "mission aborted");
        return 1;
    }
    end_frame = frame_no;
    if (!success) M.out_of_lives = 1;   /* the only failure the prototype knows: no craft left */
    else M.script_done = 1;
    CLOG("the game wanted to end the level (success %d): the mission decides", success);
    return 1;
}

void ds_campaign_player_destroyed(int lives_before)
{
    if (!ds_campaign_on() || M.state != S_RUN) return;
    CLOG("player destroyed with %d lives in reserve", lives_before);
    if (lives_before <= 0) M.out_of_lives = 1;
}

static void on_kill(uint32_t obj, uint32_t type, uint32_t serial, uint32_t team, int by_player)
{
    if (M.state != S_RUN && M.state != S_WAIT) return;
    if (type == 116 && (MEM32(obj + 0x13C) & TURRET)) return;
    if (type < 512) { M.k_any[type]++; if (by_player) M.k_player[type]++; }
    if (serial < 4096) M.dead[serial] = 1;
    if (by_player && !(type == 68 && serial == 478)) { M.kills++; MEM32(PROFILE + 4) = MEM32(PROFILE + 4) + 100; }
    if (M.state == S_RUN && M.id >= 0 && M.phase < missions[M.id].nph) {
        const ds_phase_t *p = &missions[M.id].ph[M.phase];
        if (p->protect && (int)type == p->protect) M.protect_lost = 1;
    }
    (void)obj; (void)team;
}

/* ---- test tools ------------------------------------------------------------ */
static void probe_tick(float now, uint32_t player);
static void scan_tick(float now, uint32_t player);
static void probe_bolts(float now, ds_ent_t *e, int n, uint32_t player);
static void bot_tick(float now, ds_ent_t *e, int n, uint32_t player);
static void press_tick(float now, uint32_t player);
static struct { int type, n; float t0, dt; int done; } tk[16]; static int ntk;
static struct { unsigned serial; float t; int done; } ts[32]; static int nts;
static float tdie[16]; static int ntdie, tdie_done;
static float tobj;

static void test_setup(void)
{
    const char *e; char buf[256], *p;
    if ((e = getenv("DS_TEST_KILL")) != 0) {
        strncpy(buf, e, 255); buf[255] = 0;
        for (p = strtok(buf, ";"); p && ntk < 16; p = strtok(0, ";"))
            if (sscanf(p, "%d,%f,%f,%d", &tk[ntk].type, &tk[ntk].t0, &tk[ntk].dt, &tk[ntk].n) == 4) ntk++;
    }
    if ((e = getenv("DS_TEST_SERIAL")) != 0) {
        strncpy(buf, e, 255); buf[255] = 0;
        for (p = strtok(buf, ";"); p && nts < 32; p = strtok(0, ";"))
            if (sscanf(p, "%u,%f", &ts[nts].serial, &ts[nts].t) == 2) nts++;
    }
    if ((e = getenv("DS_TEST_DIE")) != 0) {
        strncpy(buf, e, 255); buf[255] = 0;
        for (p = strtok(buf, ","); p && ntdie < 16; p = strtok(0, ",")) tdie[ntdie++] = (float)atof(p);
    }
    if ((e = getenv("DS_TEST_OBJECTS")) != 0) tobj = (float)atof(e);
}

/* Shoot a live object down the way the player would: a laser hit from player
 * 0's craft, as strong as it takes. Objects the game holds invulnerable (flag
 * 2: flock templates, scripted craft) are passed over, like those that shrug
 * the hit off. Returns the object, or 0 when nothing of the kind could be
 * destroyed. want_serial < 0 = any object of that type. */
static uint32_t test_destroy(ds_ent_t *e, int n, uint32_t player, int type, int want_serial, int *tried)
{
    extern unsigned ds_kill_count;
    int i; *tried = 0;
    for (i = 0; i < n; i++) {
        unsigned before = ds_kill_count; uint32_t o = e[i].obj;
        if (!e[i].handler || o == player) continue;
        if (want_serial >= 0 ? e[i].serial != (uint32_t)want_serial : e[i].type != type) continue;
        if ((int)MEM32(o + 0xD4) <= 0 || (MEM32(o + 0x13C) & 0x400002u)) continue;
        ++*tried;
        ds_hit(e[i].handler, player ? MEM32(player + 4) : 0xFFFFFFFFu, player ? MEM32(player + 0xD0) : 2, 1, 1000000);
        if (ds_kill_count != before || (int)MEM32(o + 0xD4) <= 0) return o;
    }
    return 0;
}

extern void xbox_PadOverride(int on, unsigned digital, const unsigned char *analog, int lx, int ly, int rx, int ry);
static void test_tick(float now)
{
    if (getenv("DS_TEST_CAM")) ds_cut_active = 1;
    {   /* A burn mark re-draws whole squares of the ground with a second texture, and comes out as a black square here: left out. */
        static int on = -1; if (on < 0) on = getenv("DS_GROUND_SCORCH") != NULL;
        if (!on) MEM8(0x9A8E9C) = 0;
    }
    static ds_ent_t e[3000]; static float next_list; static int setup;
    uint32_t player = 0, o; int n = -1, i, k, tried;
    if (!setup) { setup = 1; test_setup(); }
    if (getenv("DS_TEST_PROBE")) { if (n < 0) n = ds_objects(e, 3000, &player); probe_tick(now, player); probe_bolts(now, e, n, player); }
    if (getenv("DS_TEST_SCAN")) { if (n < 0) n = ds_objects(e, 3000, &player); scan_tick(now, player); }
    if (M.cut && getenv("DS_TEST_BOT")) { static const unsigned char none[8]; xbox_PadOverride(1, 0, none, 0, 0, 0, 0); }
    if (getenv("DS_TEST_PRESS")) { if (n < 0) n = ds_objects(e, 3000, &player); press_tick(now, player); }
    if (getenv("DS_TEST_BOT") && !M.cut) { if (n < 0) n = ds_objects(e, 3000, &player); bot_tick(now, e, n, player); }
    if (getenv("DS_AILOG")) {
        static float nxt; int j; uint32_t pid;
        if (now >= nxt) {
            nxt = now + 3; if (n < 0) n = ds_objects(e, 3000, &player);
            pid = player ? MEM32(player + 4) : 0;
            for (i = 0; i < n; i++) if (e[i].type == 124 || e[i].type == 138) {
                uint32_t o = e[i].obj, q; if (e[i].type == 138 && e[i].serial != 72) continue;
                fprintf(stderr, "[AI] t %.1f type %u serial %u y %.0f:", now, e[i].type, e[i].serial, MEMF(o + 0x8C));
                for (q = 0x90; q < 0x700; q += 4) {
                    uint32_t v = MEM32(o + q);
                    if (MEMF(o + q) == MEMF(e[i].dat + 0xC0) && MEMF(o + q + 4) == MEMF(e[i].dat + 0xC4)) fprintf(stderr, " speeds +%X state %d flags %X;", q, MEM8(o + q - 0x14 + 0xB4), MEM32(o + q - 0x14 + 4));
                    if (v == pid) fprintf(stderr, " PLAYER +%X;", q);
                    else for (j = 0; j < n; j++) if (j != i && MEM32(e[j].obj + 4) == v) { fprintf(stderr, " %u/%u +%X;", e[j].type, e[j].serial, q); break; }
                }
                fprintf(stderr, "\n");
            }
        }
    }
    if (tobj > 0 && now >= next_list) {
        unsigned cnt[512] = {0}, inv[512] = {0}, nh = 0;
        next_list = now + tobj;
        n = ds_objects(e, 3000, &player);
        for (i = 0; i < n; i++) {
            if (e[i].handler) nh++;
            if (e[i].type < 512) { cnt[e[i].type]++; if (MEM32(e[i].obj + 0x13C) & 2) inv[e[i].type]++; }
        }
        fprintf(stderr, "[OBJECTS] t %.1f: %d live objects, %u with a damage handler, player %08X hp %d/%d; type:count(invulnerable)", now, n, nh, player,
                player ? (int)MEM32(player + 0xD4) : 0, player ? (int)MEM32(player + 0xD8) : 0);
        for (i = 0; i < 512; i++) if (cnt[i]) fprintf(stderr, " %d:%u(%u)", i, cnt[i], inv[i]);
        fprintf(stderr, "\n");
        if (getenv("DS_TEST_LIST")) {       /* DS_TEST_LIST=<type>: where each one is */
            int want = atoi(getenv("DS_TEST_LIST")), q;
            for (q = 0; q < n; q++) if ((int)e[q].type == want) fprintf(stderr, "\n[LIST] %d at %.0f %.0f %.0f hp %d flags %X team %u id %X", e[q].serial, MEMF(e[q].obj + 0x88), MEMF(e[q].obj + 0x8C), MEMF(e[q].obj + 0x90), (int)MEM32(e[q].obj + 0xD4), MEM32(e[q].obj + 0x13C), MEM32(e[q].obj + 0xD0), MEM32(e[q].obj + 4));
            fprintf(stderr, "\n");
        }
        if (player) fprintf(stderr, "[OBJECTS] player object: vtable %08X id %08X team %u flags %08X pos %.0f %.0f %.0f handler %08X | player accessor %08X pos %.0f %.0f %.0f\n", MEM32(player), MEM32(player + 4),
                MEM32(player + 0xD0), MEM32(player + 0x13C), MEMF(player + 0x88), MEMF(player + 0x8C), MEMF(player + 0x90), ds_handler_of(player),
                ds_player0, ds_player0 ? MEMF(ds_player0 + 0x260) : 0, ds_player0 ? MEMF(ds_player0 + 0x264) : 0, ds_player0 ? MEMF(ds_player0 + 0x268) : 0);
        {   /* DS_TEST_WATCH="type,type": where those objects are */
            static int wt[8], nw = -1; int k;
            if (nw < 0) { const char *w = getenv("DS_TEST_WATCH"); nw = 0; while (w && *w && nw < 8) { wt[nw++] = atoi(w); w = strchr(w, ','); if (w) w++; } }
            for (i = 0; i < n; i++) for (k = 0; k < nw; k++) if (e[i].type == wt[k])
                fprintf(stderr, "[WATCH] t %.1f type %u serial %u object %08X team %u hp %d/%d flags %08X pos %.0f %.0f %.0f\n", now, e[i].type, e[i].serial, e[i].obj, MEM32(e[i].obj + 0xD0),
                        (int)MEM32(e[i].obj + 0xD4), (int)MEM32(e[i].obj + 0xD8), MEM32(e[i].obj + 0x13C), MEMF(e[i].obj + 0x88), MEMF(e[i].obj + 0x8C), MEMF(e[i].obj + 0x90));
        }
        {   /* the player itself: state and lives */
            uint32_t pm = MEM32(0x9EB95C), P = pm > 0x10000 ? MEM32(pm + 0x18) : 0;
            if (P > 0x10000) fprintf(stderr, "[OBJECTS] player %08X: state %d of %d, lives in reserve %d, craft body at +0x%X\n", P, (int)MEM32(P + 0x2C8), (int)MEM32(P + 0x2CC), LIVES(), player ? player - P : 0);
        }
        for (i = 0; i < n; i++) if (!e[i].handler || e[i].type == 0xFFFF)
            fprintf(stderr, "[OBJECTS] no handler: object %08X vtable %08X id %08X team %u hp %d flags %08X pos %.0f %.0f %.0f\n", e[i].obj, MEM32(e[i].obj), MEM32(e[i].obj + 4),
                    MEM32(e[i].obj + 0xD0), (int)MEM32(e[i].obj + 0xD4), MEM32(e[i].obj + 0x13C), MEMF(e[i].obj + 0x88), MEMF(e[i].obj + 0x8C), MEMF(e[i].obj + 0x90));
        fflush(stderr);
    }
    for (k = 0; k < ntk; k++) {
        if (tk[k].done >= tk[k].n || now < tk[k].t0 + tk[k].dt * tk[k].done) continue;
        if (n < 0) n = ds_objects(e, 3000, &player);
        tk[k].done++;
        o = test_destroy(e, n, player, tk[k].type, -1, &tried);
        fprintf(stderr, "[TEST] t %.1f: type %d: %s (object %08X, %d tried)\n", now, tk[k].type, o ? "one destroyed as player 0" : "NOTHING could be destroyed", o, tried); fflush(stderr);
        n = -1;
    }
    for (k = 0; k < nts; k++) {
        if (ts[k].done || now < ts[k].t) continue;
        if (n < 0) n = ds_objects(e, 3000, &player);
        ts[k].done = 1;
        o = test_destroy(e, n, player, 0, (int)ts[k].serial, &tried);
        fprintf(stderr, "[TEST] t %.1f: serial %u: %s (object %08X, %d tried)\n", now, ts[k].serial, o ? "destroyed as player 0" : "NOT destroyed", o, tried); fflush(stderr);
        n = -1;
    }
    if (tdie_done < ntdie && now >= tdie[tdie_done]) {
        if (n < 0) n = ds_objects(e, 3000, &player);
        tdie_done++;
        {
            /* The player is one object (player manager + 0x18; its craft's
             * body, the object flagged 0x4000, is a part of it). Its state
             * is at +0x2C8, 2 = destroyed, and the class's own "destroyed"
             * method (sub_0024E150, or the walker's sub_00278CF0) is what
             * the game calls when the craft runs out of hit points. */
            uint32_t pm = MEM32(0x9EB95C), P = pm > 0x10000 ? MEM32(pm + 0x18) : 0, vt, slot, fn = 0;
            if (P > 0x10000 && MEM32(P + 0x2C8) != 2) {
                vt = MEM32(P);
                for (slot = 0x200; slot < 0x480 && !fn; slot += 4)
                    if (MEM32(vt + slot) == 0x24E150u || MEM32(vt + slot) == 0x278CF0u) fn = MEM32(vt + slot);
                fprintf(stderr, "[TEST] t %.1f: destroying the player's craft (%d hit points, %d lives in reserve, state %d, method %08X)\n", now,
                        player ? (int)MEM32(player + 0xD4) : -1, LIVES(), (int)MEM32(P + 0x2C8), fn); fflush(stderr);
                if (fn) ds_call(recomp_lookup(fn), P, 0, 0, 0); else if (player) MEM32(player + 0xD4) = 1;        /* the walker: the next hit is the last */
            } else { fprintf(stderr, "[TEST] t %.1f: the player is not there or is already destroyed (%08X, state %d)\n", now, P, P > 0x10000 ? (int)MEM32(P + 0x2C8) : -1); fflush(stderr); }
        }
    }
}

/* ---- a test pilot ----------------------------------------------------------
 * DS_TEST_PROBE=1: stick right from 5 to 8 s, stick up from 10 to 12 s, A
 * held from 3 to 4 s, with the craft's matrix logged twice a second: how the
 * controls and the orientation relate. */
extern void xbox_PadOverride(int on, unsigned digital, const unsigned char *analog, int lx, int ly, int rx, int ry);

static void probe_bolts(float now, ds_ent_t *e, int n, uint32_t player)
{
    static float next; int i;
    if (now < 3 || now > 4.6f || now < next) return;
    next = now + 0.1f;
    for (i = 0; i < n; i++) if (!e[i].handler && e[i].obj != player && MEMF(e[i].obj + 0x88) != 0)
        fprintf(stderr, "[BOLT] t %.2f id %08X vtable %08X pos %.1f %.1f %.1f\n", now, MEM32(e[i].obj + 4), MEM32(e[i].obj), MEMF(e[i].obj + 0x88), MEMF(e[i].obj + 0x8C), MEMF(e[i].obj + 0x90));
    if (player) fprintf(stderr, "[BOLT] t %.2f player pos %.1f %.1f %.1f\n", now, MEMF(player + 0x88), MEMF(player + 0x8C), MEMF(player + 0x90));
}

/* DS_TEST_SCAN=1: which floats of the player and of its craft move with the
 * stick (right from 4 s, up from 6.5 s), to find where a craft keeps its aim. */
static void scan_tick(float now, uint32_t player)
{
    static float snap[2][0x600]; static int step; unsigned char an[8] = {0}; int lx = 0, ly = 0, r, k;
    uint32_t pm = MEM32(0x9EB95C), P = pm > 0x10000 ? MEM32(pm + 0x18) : 0, base[2];
    base[0] = P; base[1] = player;
    if (now >= 4.0f && now < 5.5f) lx = 24000;
    if (now >= 6.5f && now < 8.0f) ly = 24000;
    xbox_PadOverride(1, 0, an, lx, ly, 0, 0);
    if (!P || !player) return;
    if ((step == 0 && now >= 3.9f) || (step == 1 && now >= 5.4f) || (step == 2 && now >= 6.4f) || (step == 3 && now >= 7.9f) || (step == 4 && now >= 10.0f)) {
        static const char *const what[5] = { "", "stick right 1.5 s", "released 1 s", "stick up 1.5 s", "released 2 s" };
        for (r = 0; r < 2; r++) for (k = 0; k < 0x600; k++) {
            float v = MEMF(base[r] + 4 * (uint32_t)k), o = snap[r][k];
            if (step && v != o && fabsf(v) < 1e6f && fabsf(o) < 1e6f && (fabsf(v) > 1e-4f || fabsf(o) > 1e-4f))
                fprintf(stderr, "[SCAN] %s: %s+0x%X %.4f -> %.4f\n", what[step], r ? "craft" : "player", 4 * k, o, v);
            snap[r][k] = v;
        }
        fprintf(stderr, "[SCAN] step %d at %.1f s, player %08X craft %08X (craft - player = 0x%X)\n", step, now, P, player, player - P); fflush(stderr);
        step++;
    }
}

static void probe_tick(float now, uint32_t player)
{
    static float next; unsigned char an[8] = {0}; int lx = 0, ly = 0, k;
    if (now >= 3 && now < 4) an[0] = 255;
    if (now >= 5 && now < 8) lx = 24000;
    if (now >= 10 && now < 12) ly = 24000;
    xbox_PadOverride(1, 0, an, lx, ly, 0, 0);
    if (player && now >= next) {
        uint32_t st = STATS();
        next = now + 0.5f;
        fprintf(stderr, "[PROBE] t %.1f lx %d ly %d shots %u |", now, lx, ly, MEM32(st + 4) + MEM32(st + 8));
        for (k = 0x58; k < 0x98; k += 4) fprintf(stderr, "%s%.2f", (k & 15) == 8 ? "  " : " ", MEMF(player + k));
        fprintf(stderr, "\n"); fflush(stderr);
    }
}

/* DS_TEST_BOT="124,s54,..." (object types, or serial numbers after an s), or
 * DS_TEST_BOT=mission (whatever the current phase of the mission asks for):
 * a pilot that flies the player's craft at the nearest such object and fires
 * when it is in the sights, through the pad like a player. It leads a moving
 * target, pulls up before the ground and breaks off before ramming; it does
 * not dodge. A way to see what the player's weapons and the enemy's really
 * do, and how long a mission takes, not a way to play well.
 * The craft's body (the object flagged 0x4000) carries its axes: left at
 * +0x64, up at +0x70, forward at +0x7C, position at +0x88. Stick right turns
 * right, stick up (positive) pushes the nose down, A fires. */
extern volatile int ds_pad_direct;       /* ds_fixes.c */
extern uint32_t ds_atst;               /* the AT-ST the player walks, 0 = none (ds_fixes.c) */
static float street_at(float d, float *x, float *z), street_near(float x, float z);
static int bot_types[16], bot_nt, bot_serials[32], bot_ns, bot_mission, bot_setup;
static float bot_speed = 900.0f;        /* a laser bolt, units a second (DS_TEST_BOT_BOLT) */
static float bot_dead = 9000.0f;        /* stick dead zone to clear (DS_TEST_BOT_DEAD) */
static float bot_bomb_h = 150.0f, bot_bomb_d = 450.0f;   /* DS_TEST_BOT_BOMB="height,distance": a bombing run's height over the target and where the release starts */
static float bot_heading, bot_yaw_max = 0.5f, bot_pitch_max = 0.3f;     /* gun port: where the craft points (radians), how far its guns swing */
static void phase_targets(int *types, int *nt, int *serials, int *ns, float *px, float *pz, int *reach, int *idle);

float ds_ground_under(float x, float z)
{
    extern void sub_0002EC20(void);     /* terrain height: ecx = where to put it, stack: x, z */
    uint32_t sp = g_esp, slot, a[2]; float h;
    g_esp -= 16; slot = g_esp; MEMF(slot) = -100000.0f;
    memcpy(&a[0], &x, 4); memcpy(&a[1], &z, 4);
    ds_call(sub_0002EC20, slot, 0, 2, a);
    h = MEMF(slot);
    g_esp = sp;
    return h;
}

/* The shuttle's gun port (craft 17): the craft stays where it is and the
 * stick swings the guns, which swing back when it is let go. The aim is in
 * the craft's object: yaw at +0x214 (radians, negative = to the right), pitch
 * at +0x210 (positive = down, the stick pushed up).
 * DS_TEST_BOT_CALIB=1 holds the stick at set levels and logs the aim. */
static void turret_tick(float now, ds_ent_t *e, int n, uint32_t player, const int *types, int nt, const int *serials, int ns, int idle)
{
    static struct { uint32_t obj; float q[3], v[3], t; } tr[64];
    static float ix, iy, t_log, t_last, t_pick; static int fired, calib = -1; static uint32_t target;
    float yaw = MEMF(player + 0x214), pit = MEMF(player + 0x210), p[3], bs = 1e30f, ty = 0, tp = 0, bd = 0, dt, ex, ey, ux, uy;
    int best = -1, cand = 0, inreach = 0, i, k, lx = 0, ly = 0; unsigned char an[8] = {0};
    if (calib < 0) calib = getenv("DS_TEST_BOT_CALIB") != 0;
    dt = now - t_last; t_last = now;
    if (calib) {
        static const struct { float t0, t1; int lx, ly; } seq[] = {
            { 3, 6, 12000, 0 }, { 8, 11, 20000, 0 }, { 13, 17, 32767, 0 }, { 19, 23, -32767, 0 }, { 25, 28, 0, 20000 }, { 30, 34, 0, 32767 }, { 36, 40, 0, -32767 }, { 42, 46, 32767, 32767 } };
        for (i = 0; i < (int)(sizeof seq / sizeof seq[0]); i++) if (now >= seq[i].t0 && now < seq[i].t1) { lx = seq[i].lx; ly = seq[i].ly; }
        xbox_PadOverride(1, 0, an, lx, ly, 0, 0);
        if (now >= t_log) { t_log = now + 0.25f; fprintf(stderr, "[TURRET] t %.2f stick %d %d yaw %.4f pitch %.4f\n", now, lx, ly, yaw, pit); fflush(stderr); }
        return;
    }
    for (k = 0; k < 3; k++) p[k] = MEMF(player + 0x88 + 4 * k);
    for (i = 0; i < n && !idle; i++) {
        int want = 0, s = -1; uint32_t o = e[i].obj; float w[3], d[3], dd = 0, lead, a1, a2, score;
        if (!e[i].handler || o == player || (int)MEM32(o + 0xD4) <= 0 || (MEM32(o + 0x13C) & 0x400000u)) continue;
        for (k = 0; k < nt && !want; k++) want = e[i].type == types[k];
        for (k = 0; k < ns && !want; k++) want = e[i].serial == (uint32_t)serials[k];
        if (!want) continue;
        cand++;
        for (k = 0; k < 64; k++) { if (tr[k].obj == o) { s = k; break; } if (s < 0 && (tr[k].obj == 0 || now - tr[k].t > 2)) s = k; }
        for (k = 0; k < 3; k++) w[k] = MEMF(o + 0x88 + 4 * k);
        if (s >= 0) {
            if (tr[s].obj == o && dt > 0 && now - tr[s].t < 0.5f) for (k = 0; k < 3; k++) tr[s].v[k] = tr[s].v[k] * 0.8f + 0.2f * (w[k] - tr[s].q[k]) / (now - tr[s].t);
            else if (tr[s].obj != o) tr[s].v[0] = tr[s].v[1] = tr[s].v[2] = 0;
            tr[s].obj = o; tr[s].t = now; for (k = 0; k < 3; k++) tr[s].q[k] = w[k];
        }
        for (k = 0; k < 3; k++) dd += (w[k] - p[k]) * (w[k] - p[k]);
        dd = sqrtf(dd); lead = dd / bot_speed; if (lead > 1.5f) lead = 1.5f;
        if (s >= 0) for (k = 0; k < 3; k++) w[k] += tr[s].v[k] * lead;
        for (k = 0; k < 3; k++) d[k] = w[k] - p[k];
        a1 = atan2f(d[0], d[2]) - bot_heading; while (a1 > 3.14159f) a1 -= 6.28318f; while (a1 < -3.14159f) a1 += 6.28318f;
        a2 = -atan2f(d[1], sqrtf(d[0] * d[0] + d[2] * d[2]));
        if (fabsf(a1) > bot_yaw_max || fabsf(a2) > bot_pitch_max || dd > 1600) continue;     /* the guns do not reach it */
        inreach++;
        score = dd * (1.0f + 2.0f * fabsf(a1 - yaw) + 2.0f * fabsf(a2 - pit)) * (o == target ? 0.6f : 1.0f);
        if (score < bs) { bs = score; best = i; bd = dd; ty = a1; tp = a2; }
    }
    if (best >= 0 && now >= t_pick) { target = e[best].obj; t_pick = now + 2; }
    if (best < 0) { ix = iy = 0; ex = ey = 0; }
    else {
        ex = ty - yaw; ey = tp - pit;
        ix += ex * dt * 2.0f; iy += ey * dt * 2.0f;
        if (ix > 1) ix = 1; if (ix < -1) ix = -1; if (iy > 1) iy = 1; if (iy < -1) iy = -1;
        ux = ex * 3.0f + ix; uy = ey * 3.0f + iy;
        lx = fabsf(ux) < 0.002f ? 0 : (int)((ux < 0 ? 1.0f : -1.0f) * (bot_dead + fabsf(ux) * 46000.0f));
        ly = fabsf(uy) < 0.002f ? 0 : (int)((uy < 0 ? -1.0f : 1.0f) * (bot_dead + fabsf(uy) * 46000.0f));
        if (fabsf(ex) < 0.02f && fabsf(ey) < 0.02f) { an[0] = 255; fired++; }
    }
    if (lx > 32767) lx = 32767; if (lx < -32767) lx = -32767; if (ly > 32767) ly = 32767; if (ly < -32767) ly = -32767;
    xbox_PadOverride(1, 0, an, lx, ly, 0, 0);
    if (now >= t_log) {
        uint32_t st = STATS();
        t_log = now + 2;
        fprintf(stderr, "[BOT] t %.1f: turret, %d wanted, %d in reach, target type %d serial %d at %.0f, wants %.1f %.1f deg, guns at %.1f %.1f, stick %d %d%s | hp %d, lives %d, shots %u hits %u kills %u, frames firing %d\n", now, cand, inreach,
                best >= 0 ? e[best].type : -1, best >= 0 ? (int)e[best].serial : -1, bd, ty * 57.3f, tp * 57.3f, yaw * 57.3f, pit * 57.3f, lx, ly, an[0] ? " FIRE" : "",
                (int)MEM32(player + 0xD4), LIVES(), MEM32(st + 4) + MEM32(st + 8), MEM32(st + 0x10), MEM32(st + 0x18), fired);
        fflush(stderr);
    }
}

/* DS_TEST_PRESS="6:rt,8.5:white+left:0.5": at game time 6 the right trigger for
 * 1 s, at 8.5 white and the left stick to the left for half a second. The log
 * gets what the craft does ([PRESS] lines, five a second). For a gamepad's
 * layout: the presses go through it, as from a real pad. */
static void press_tick(float now, uint32_t player)
{
    static const char *const an_name[8] = { "a", "b", "x", "y", "black", "white", "lt", "rt" };
    static const char *const dg_name[8] = { "du", "dd", "dl", "dr", "start", "back", "l3", "r3" };
    static float t_log, pp[3], t_pp, spd; const char *s = getenv("DS_TEST_PRESS"); char held[64] = "";
    unsigned char an[8] = {0}; unsigned dg = 0; int lx = 0, ly = 0, rx = 0, ry = 0, i, k;
    while (s && *s) {
        float at = 0, len = 1; char w[64] = "", *q, *t;
        sscanf(s, "%f:%63[^:,]:%f", &at, w, &len);
        if (now >= at && now < at + len) {
            strcpy(held, w);
            for (q = w; q; q = t) {
                if ((t = strchr(q, '+')) != 0) *t++ = 0;
                for (i = 0; i < 8; i++) { if (!strcmp(q, an_name[i])) an[i] = 255; if (!strcmp(q, dg_name[i])) dg |= 1u << i; }
                if (!strcmp(q, "left")) lx = -32767; if (!strcmp(q, "right")) lx = 32767; if (!strcmp(q, "up")) ly = 32767; if (!strcmp(q, "down")) ly = -32767;
                if (!strcmp(q, "rleft")) rx = -32767; if (!strcmp(q, "rright")) rx = 32767; if (!strcmp(q, "rup")) ry = 32767; if (!strcmp(q, "rdown")) ry = -32767;
            }
        }
        s = strchr(s, ','); if (s) s++;
    }
    if (getenv("DS_TEST_LEVEL")) for (i = 0; i < 8; i++) if (an[i]) an[i] = (unsigned char)atoi(getenv("DS_TEST_LEVEL"));   /* how far the buttons are held, of 255 */
    xbox_PadOverride(1, dg, an, lx, ly, rx, ry);
    {   /* DS_TEST_CFG="hexoffset=value,...": the craft's settings, shown once, changed on trial */
        static int shown; uint32_t pm = MEM32(0x9EB95C), P = pm > 0x10000 ? MEM32(pm + 0x18) : 0, c = P > 0x10000 ? MEM32(P + 0x5BC) : 0; const char *v = getenv("DS_TEST_CFG");
        if (v && c > 0x10000) {
            if (!shown) { shown = 1; fprintf(stderr, "[CFG] craft %08X vtable %08X settings %08X vtable %08X boost %g", P, MEM32(P), c, MEM32(c), MEMF(P + 0x420)); for (i = 0x10; i < 0x120; i += 4) fprintf(stderr, " %X:%g", i, MEMF(c + i)); fprintf(stderr, "\n"); }
            while (v && *v) { unsigned o; float f; if (sscanf(v, "%x=%f", &o, &f) == 2) MEMF(c + o) = f; v = strchr(v, ','); if (v) v++; }
        }
    }
    if (now >= t_log && player) {
        uint32_t pm = MEM32(0x9EB95C), pc = pm > 0x10000 ? MEM32(pm + 0x18) : 0; float p[3], d = 0, Ly = MEMF(player + 0x68), Uy = MEMF(player + 0x74), st = STATS() ? 1 : 0;
        for (k = 0; k < 3; k++) { p[k] = MEMF(player + 0x88 + 4 * k); d += (p[k] - pp[k]) * (p[k] - pp[k]); pp[k] = p[k]; }
        if (now > t_pp) spd = sqrtf(d) / (now - t_pp);
        t_pp = now; t_log = now + 0.2f;
        fprintf(stderr, "[PRESS] t %.1f %-14s roll %4.0f nose %.2f heading %4.0f speed %3.0f height %.0f shots %u view %u wanted %.0f scale %.2f\n", now, held, atan2f(Ly, Uy) * 57.3f, MEMF(player + 0x80),
                atan2f(MEMF(player + 0x7C), MEMF(player + 0x84)) * 57.3f, spd, p[1], st ? MEM32(STATS() + 4) + MEM32(STATS() + 8) : 0, MEM8(0x9ECC35), pc ? MEMF(pc + 0x41C) : 0, pc ? MEMF(pc + 0x420) : 0);
        fflush(stderr);
    }
}

static void bot_tick(float now, ds_ent_t *e, int n, uint32_t player)
{
    /* per-object velocity, from one frame to the next */
    static struct { uint32_t obj; float q[3], v[3], t; } tr[64];
    static uint32_t target, skip; static float t_pick, t_extend, t_log, t_idle, t_last, pp[3], bv[3], spd, t_skip, t_cone, t_since, t_break; static int fired, away, trig = -1, hp_prev, brk = 1;
    int types[16], nt = 0, serials[32], ns = 0, reach = 0, idle = 0, i, k, best = -1, cone = 0, cand = 0, big = 0;
    float px = 0, pz = 0, p[3], L[3], U[3], F[3], q[3], d[3], dist = 0, bs = 1e30f, xl, yu, zf, ax = 0, ay = 0, h, dt;
    unsigned char an[8] = {0}; int lx = 0, ly = 0;
    uint32_t pm = MEM32(0x9EB95C), P = pm > 0x10000 ? MEM32(pm + 0x18) : 0;
    ds_pad_direct = 0;
    if (!bot_setup) {
        const char *s = getenv("DS_TEST_BOT"), *b = getenv("DS_TEST_BOT_BOLT");
        bot_setup = 1;
        if (b) bot_speed = (float)atof(b);
        if ((b = getenv("DS_TEST_BOT_DEAD")) != 0) bot_dead = (float)atof(b);
        if ((b = getenv("DS_TEST_BOT_BOMB")) != 0) sscanf(b, "%f,%f", &bot_bomb_h, &bot_bomb_d);
        if (s && !strcmp(s, "mission")) bot_mission = 1;
        else while (s && *s) {
            if (*s == 's') { if (bot_ns < 32) bot_serials[bot_ns++] = atoi(s + 1); }
            else if (bot_nt < 16) bot_types[bot_nt++] = atoi(s);
            s = strchr(s, ','); if (s) s++;
        }
    }
    dt = now - t_last; t_last = now;
    if (!player || P < 0x10000 || MEM32(P + 0x2C8) == 2) { xbox_PadOverride(1, 0, an, 0, 0, 0, 0); return; }
    if (bot_mission) phase_targets(types, &nt, serials, &ns, &px, &pz, &reach, &idle);
    else { nt = bot_nt; ns = bot_ns; memcpy(types, bot_types, sizeof types); memcpy(serials, bot_serials, sizeof serials); }
    if (MEM32(0x9EB8B4) == 17) {
        if (!nt && !ns) { types[0] = 122; types[1] = 123; types[2] = 124; types[3] = 125; nt = 4; }    /* nothing asked for: any fighter */
        turret_tick(now, e, n, player, types, nt, serials, ns, 0);
        return;
    }
    if (ds_atst && reach && M.id == 1 && M.phase == 3 && fabsf(MEMF(player + 0x88) - px) < 45 && fabsf(MEMF(player + 0x90) - pz) < 45) reach = 0;   /* holding the plaza: fight */
    if (ds_atst && !reach && !ns) { types[0] = 142; types[1] = 80; types[2] = 87; nt = 3; idle = 0; }        /* whoever is in the street */
    for (k = 0; k < 3; k++) { p[k] = MEMF(player + 0x88 + 4 * k); L[k] = MEMF(player + 0x64 + 4 * k); U[k] = MEMF(player + 0x70 + 4 * k); F[k] = MEMF(player + 0x7C + 4 * k); }
    h = p[1] - ds_ground_under(p[0], p[2]);
    if (dt > 0 && dt < 0.5f) {
        spd = spd * 0.9f + 0.1f * sqrtf((p[0] - pp[0]) * (p[0] - pp[0]) + (p[1] - pp[1]) * (p[1] - pp[1]) + (p[2] - pp[2]) * (p[2] - pp[2])) / dt;
        for (k = 0; k < 3; k++) bv[k] = bv[k] * 0.95f + 0.05f * (p[k] - pp[k]) / dt;
    }
    for (k = 0; k < 3; k++) pp[k] = p[k];
    if (trig < 0) trig = getenv("DS_TEST_BOT_TRIG") ? atoi(getenv("DS_TEST_BOT_TRIG")) : 0;     /* 1: hold the left trigger, 2: the right one, 3: brake when close */
    if (trig == 1) an[6] = 255;
    if (trig == 2) an[7] = 255;
    if (reach) {
        q[0] = px; q[2] = pz; q[1] = p[1]; best = -2;
        dist = sqrtf((q[0] - p[0]) * (q[0] - p[0]) + (q[2] - p[2]) * (q[2] - p[2]));
        for (k = 0; k < 3; k++) d[k] = q[k] - p[k];
        xl = d[0] * L[0] + d[2] * L[2]; zf = d[0] * F[0] + d[2] * F[2];
        ax = atan2f(xl, zf);
    } else for (i = 0; i < n; i++) {
        int want = 0, s = -1; uint32_t o = e[i].obj; float a1, a2, dd, lead, score, w[3];
        if (!e[i].handler || o == player || (int)MEM32(o + 0xD4) <= 0 || (MEM32(o + 0x13C) & 0x400000u)) continue;
        for (k = 0; k < nt && !want; k++) want = e[i].type == types[k];
        for (k = 0; k < ns && !want; k++) want = e[i].serial == (uint32_t)serials[k];
        if (!want && M.id == 1 && e[i].serial >= G_GUN && e[i].serial < G_FLAK) {       /* a gun in its way: nobody walks past one */
            float gx = MEMF(o + 0x88) - p[0], gz = MEMF(o + 0x90) - p[2]; want = gx * gx + gz * gz < 130 * 130;
        }
        if (!want) continue;
        cand++;
        for (k = 0; k < 64; k++) { if (tr[k].obj == o) { s = k; break; } if (s < 0 && (tr[k].obj == 0 || now - tr[k].t > 2)) s = k; }
        for (k = 0; k < 3; k++) w[k] = MEMF(o + 0x88 + 4 * k);
        if (s >= 0) {
            if (tr[s].obj == o && dt > 0 && now - tr[s].t < 0.5f) for (k = 0; k < 3; k++) tr[s].v[k] = tr[s].v[k] * 0.8f + 0.2f * (w[k] - tr[s].q[k]) / (now - tr[s].t);
            else if (tr[s].obj != o) tr[s].v[0] = tr[s].v[1] = tr[s].v[2] = 0;
            tr[s].obj = o; tr[s].t = now; for (k = 0; k < 3; k++) tr[s].q[k] = w[k];
        }
        dd = 0; for (k = 0; k < 3; k++) dd += (w[k] - p[k]) * (w[k] - p[k]);
        dd = sqrtf(dd); lead = dd / bot_speed; if (lead > 1.5f) lead = 1.5f;
        if (s >= 0) for (k = 0; k < 3; k++) w[k] += tr[s].v[k] * lead;
        for (k = 0; k < 3; k++) d[k] = w[k] - p[k];
        xl = d[0] * L[0] + d[1] * L[1] + d[2] * L[2]; yu = d[0] * U[0] + d[1] * U[1] + d[2] * U[2]; zf = d[0] * F[0] + d[1] * F[1] + d[2] * F[2];
        yu += 0.8f;             /* the guns sit under the nose */
        a1 = atan2f(xl, zf); a2 = atan2f(yu, sqrtf(xl * xl + zf * zf));
        /* fire when the bolt would pass within a fighter's size of it: they are wide and flat; a bolt dies after about 1100 units */
        if (zf > 0 && fabsf(xl) < 5.0f + dd * 0.004f && fabsf(yu) < 2.0f + dd * 0.004f && dd < 1100) cone = 1;
        if ((e[i].type == 68 || e[i].type == 70) && zf > 0 && fabsf(xl) < 7.0f && fabsf(yu) < 7.0f && dd < 1100) cone = 1;      /* a gun turret, a balloon */
        if ((e[i].type == 52 || e[i].type == 114 || e[i].type == 116) && fabsf(a1) < 0.07f && fabsf(a2) < 0.07f && dd < 1500) cone = 1;   /* a hull is hard to miss */
        score = dd * (1.0f + 2.0f * fabsf(a1) + 5.0f * fabsf(a2)) * (o == target ? 0.3f : 1.0f);    /* stay with the one it is after */
        if (dd < 200 && o != target && !ds_atst) score += 800;      /* too close to turn onto */
        if (o == skip && now < t_skip) score += 20000;  /* the one it could not get: someone else first */
        if (score < bs) { bs = score; best = i; dist = dd; ax = a1; ay = a2; }
    }
    if (best == -1 || idle) {           /* nothing to do: a wide circle, level */
        lx = 9000; ly = h < 120 ? -20000 : F[1] > 0.05f ? 6000 : F[1] < -0.05f ? -6000 : 0;
        xbox_PadOverride(1, 0, an, lx, ly, 0, 0);
        if (now >= t_idle) { t_idle = now + 5; fprintf(stderr, "[BOT] t %.1f: nothing to aim at, circling at height %.0f, hp %d\n", now, h, (int)MEM32(player + 0xD4)); fflush(stderr); }
        return;
    }
    if (best >= 0 && now >= t_pick) { if (target != e[best].obj) t_since = now; target = e[best].obj; t_pick = now + 6; }
    if (cone) t_cone = now;
    /* a turning fight that goes nowhere: after 14 s on one fighter with no
     * shot to take for 9 s, leave it and go for another */
    if (best >= 0 && e[best].obj == target && now > t_since + 14 && now > t_cone + 9 && dist < 450 && !ds_atst) {
        skip = target; t_skip = now + 25; t_pick = 0; t_since = now; t_extend = now;
    }
    if (ds_atst) {
        /* the walker: the left stick turns it, the right trigger walks on. Walk up
         * to a hundred units, stop there, and shoot: the nearest gun or soldier. */
        int rx, ry; float c = ax; static float rp;
        if (best >= 0) {
            uint32_t o = e[best].obj; float tx = MEMF(o + 0x88) - p[0], ty = MEMF(o + 0x8C) + 2 - p[1] - 6, tz = MEMF(o + 0x90) - p[2];
            dist = sqrtf(tx * tx + tz * tz);
            c = atan2f(tx * L[0] + tz * L[2], tx * F[0] + tz * F[2]);
            ay = atan2f(ty, dist) - asinf(F[1]);
        }
        if (M.id == 1) {        /* through the streets: along their middle while the target is round a corner */
            static uint32_t foe; static float seen; uint32_t o = best >= 0 ? e[best].obj : 0; float wx, wz, tx, tz, goal, here = street_near(p[0], p[2]);
            if (o != foe || now < seen) { foe = o; seen = now; }
            goal = o ? street_near(MEMF(o + 0x88), MEMF(o + 0x90)) : street_near(px, pz);
            if (fabsf(goal - here) > (o ? now - seen > 7 && e[best].type == 142 ? 20 : 75 : 40)) {
                street_at(here + (goal > here ? 26 : -26), &wx, &wz);
                tx = wx - p[0]; tz = wz - p[2]; c = atan2f(tx * L[0] + tz * L[2], tx * F[0] + tz * F[2]); ay = -asinf(F[1]); dist = 500; reach = 1;
            }
        }
        rx = fabsf(c) < 0.02f ? 0 : (int)((c < 0 ? 1.0f : -1.0f) * (15000.0f + fabsf(c) * 40000.0f)); if (rx > 32767) rx = 32767; if (rx < -32767) rx = -32767;
        ry = fabsf(ay) < 0.02f ? 0 : (int)((ay > 0 ? 1.0f : -1.0f) * (15000.0f + fabsf(ay) * 30000.0f)); if (ry > 32767) ry = 32767; if (ry < -32767) ry = -32767;
        lx = rx; ly = ry; rx = ry = 0; ly = 0;
        {   /* up and down: the reticle (craft + 0xB74, -1 to 1) stays where the stick leaves it; it is swept over the target */
            uint32_t craft = MEM32(0x9EB95C) > 0x10000 ? MEM32(MEM32(0x9EB95C) + 0x18) : 0;
            if (craft > 0x10000 && !reach) MEMF(craft + 0xB74) = (best >= 0 && e[best].type == 142 ? 0.95f : 0.35f) * sinf(now * 1.7f);
        }
        {   /* it only turns on the move; no luck from here for ten seconds: a wall may be in the way, go closer */
            static uint32_t at; static float since; uint32_t o = best >= 0 ? e[best].obj : 0;
            if (o != at || dist > 110 || now < since) { at = o; since = now; }
            an[7] = fabsf(c) > 0.6f || (fabsf(c) > (M.id == 1 ? 0.04f : 0.15f) && !reach) ? 120 : dist > (reach ? 12 : now - since > 10 ? 35 : 110) ? 255 : 0;
        }
        an[0] = !reach && fabsf(c) < 0.15f && dist < 350 ? 255 : 0;
        if (now >= rp) { rp = now + 2; fprintf(stderr, "[BOT] t %.1f: walker at %.0f %.0f, target %u at %.0f, off by %.0f %.0f deg, stick %d %d / %d %d, hp %d, lives %d\n", now, p[0], p[2], best >= 0 ? e[best].serial : 0, dist, c * 57.3f, ay * 57.3f, lx, ly, an[7], an[0], (int)MEM32(player + 0xD4), (int)MEM32(P + 0x2C8)); fflush(stderr); }
        xbox_PadOverride(1, 0, an, lx, ly, rx, ry);
        return;
    }
    /* the stick has a wide dead zone, and not the same one for every craft:
     * start beyond it and push further for as long as the error does not
     * shrink; full from 20 degrees off */
    {
        static float ex, ey, pax, pay;
        if (dt > 0 && dt < 0.5f) {
            ex += (fabsf(ax) > 0.01f && fabsf(ax) >= fabsf(pax) - 0.0003f ? 30000.0f : -20000.0f) * dt;
            ey += (fabsf(ay) > 0.01f && fabsf(ay) >= fabsf(pay) - 0.0003f ? 30000.0f : -20000.0f) * dt;
        }
        if (ex < 0) ex = 0; if (ex > 14000) ex = 14000; if (ey < 0) ey = 0; if (ey > 14000) ey = 14000;
        pax = ax; pay = ay;
        lx = fabsf(ax) < 0.004f ? 0 : (int)((ax < 0 ? 1.0f : -1.0f) * (bot_dead + ex + fabsf(ax) * 70000.0f));
        ly = fabsf(ay) < 0.004f ? 0 : (int)((ay < 0 ? 1.0f : -1.0f) * (bot_dead + ey + fabsf(ay) * 70000.0f));
    }
    if (reach) ly = 0;
    else {
        /* in the middle of them and nothing ahead: fly out level for a few
         * seconds, then come back at them */
        big = e[best].type == 52 || e[best].type == 114 || e[best].type == 116 || e[best].type == 68 || e[best].type == 70;
        if (big) {              /* a capital ship, a gun on the ground, a balloon: fire on the way in, break off before hitting it, come round again */
            if (now >= t_extend + 10 && dist < (e[best].type == 68 || e[best].type == 70 ? 200 : 480)) { t_extend = now; away = ax < 0 ? -1 : 1; }
            if (now < t_extend + 7) {
                lx = now < t_extend + 2.5f ? away * 32767 : 0;
                ly = F[1] > 0.05f ? 9000 : F[1] < -0.05f ? -9000 : 0;
                cone = 0;
            }
        } else {
            if (now >= t_extend + 12 && dist < 350 && (fabsf(ax) > 0.9f || fabsf(ay) > 0.3f)) t_extend = now;
            if (now < t_extend + 5) { lx = 0; ly = F[1] > 0.05f ? 9000 : F[1] < -0.05f ? -9000 : 0; }
        }
        if (trig == 5) {        /* DS_TEST_BOT_TRIG=5: one shot at a time at a big target, to time the bolt */
            static int state; static float t0, d0, v0; static unsigned h0, s0; uint32_t st2 = STATS();
            unsigned hits = MEM32(st2 + 0x10), shots = MEM32(st2 + 4) + MEM32(st2 + 8);
            if (state == 0 && cone && dist > 500 && dist < 1500) { state = 1; t0 = now; d0 = dist; v0 = spd; h0 = hits; s0 = shots; }
            else if (state == 1) { cone = now < t0 + 0.05f; if (hits > h0) { fprintf(stderr, "[RANGE] fired at %.0f units (own speed %.0f), %u shots, first hit %.3f s later: %.0f units a second over the ground\n", d0, v0, shots - s0, now - t0, d0 / (now - t0)); fflush(stderr); state = 2; } else if (now > t0 + 4) { fprintf(stderr, "[RANGE] fired at %.0f units, %u shots, no hit in 4 s\n", d0, shots - s0); fflush(stderr); state = 2; } }
            else if (state == 2) { cone = 0; if (now > t0 + 5) state = 0; }
            else cone = 0;
        }
        if (cone) { an[0] = 255; fired++; }
        if (trig == 6) {        /* DS_TEST_BOT_TRIG=6: the secondary weapon instead, pressed twice a second */
            an[0] = 0;
            if (cone && fmodf(now, 0.5f) < 0.25f) an[1] = 255;
        }
        if (trig == 7 && best >= 0 && (e[best].type == 68 || e[best].type == 70)) {
            /* DS_TEST_BOT_TRIG=7: a level bombing run: over the target at a set height, the secondary weapon released on the way in */
            float tx = MEMF(e[best].obj + 0x88) - p[0], ty = MEMF(e[best].obj + 0x8C), tz = MEMF(e[best].obj + 0x90) - p[2];
            float hd = sqrtf(tx * tx + tz * tz), a = atan2f(tx * L[0] + tz * L[2], tx * F[0] + tz * F[2]), want, err;
            static float t_run;
            want = (ty + bot_bomb_h - p[1]) / 300.0f; if (want > 0.3f) want = 0.3f; if (want < -0.3f) want = -0.3f;
            err = want - F[1];
            lx = fabsf(a) < 0.004f ? 0 : (int)((a < 0 ? 1.0f : -1.0f) * (bot_dead + 6000.0f + fabsf(a) * 70000.0f));
            ly = fabsf(err) < 0.01f ? 0 : (int)((err > 0 ? -1.0f : 1.0f) * (bot_dead + 4000.0f + fabsf(err) * 60000.0f));
            an[0] = 0; an[6] = an[7] = 0;
            if (hd < 150 && now >= t_run + 14) t_run = now;             /* over it: fly on for a while before turning back */
            if (now < t_run + 9) { lx = 0; }
            else if (hd < bot_bomb_d && fabsf(a) < 0.25f && fmodf(now, 0.4f) < 0.2f) an[1] = 255;
        }
        if (trig != 4 && !big && now >= t_extend + 5) {          /* the triggers: brake behind a fighter, so the guns converge on it; hurry when it is far */
            if (dist < 220 && fabsf(ax) < 0.6f) an[6] = 255;
            else if (dist > 380) an[7] = 255;
        }
        {   /* hit: break away hard for a moment, as anyone would */
            int hp = (int)MEM32(player + 0xD4);
            if (hp < hp_prev && hp > 0 && now > t_break + 4 && trig != 7) { t_break = now; brk = -brk; }
            hp_prev = hp;
            if (now < t_break + 2.2f) { lx = brk * 32767; ly = -14000; an[6] = 0; an[7] = 255; }
        }
        if (h < 70 || (h < 160 && F[1] < -0.25f)) ly = -32767;                 /* the ground */
    }
    if (lx > 32767) lx = 32767; if (lx < -32767) lx = -32767; if (ly > 32767) ly = 32767; if (ly < -32767) ly = -32767;
    {   /* DS_TEST_BOT_VIEW=<t>: a click of the right stick at game time t (the cockpit view) */
        static float view = -1; if (view < 0) { const char *v = getenv("DS_TEST_BOT_VIEW"); view = v ? (float)atof(v) : 0; }
        xbox_PadOverride(1, view > 0 && now >= view && now < view + 0.3f ? 0x80 : 0, an, lx, ly, 0, 0);
    }
    if (now >= t_log) {
        uint32_t st = STATS();
        t_log = now + 2;
        fprintf(stderr, "[BOT] t %.1f: %s%d serial %d at %.0f, off by %.0f %.0f deg, %d in all, height %.0f, speed %.0f, nose %.2f, stick %d %d%s%s | hp %d, lives %d, shots %u hits %u kills %u, frames firing %d\n", now,
                reach ? "nav point " : "type ", reach ? 0 : e[best].type, reach ? 0 : (int)e[best].serial, dist, ax * 57.3f, ay * 57.3f, cand, h, spd, F[1], lx, ly, an[0] ? " FIRE" : "",
                now < t_break + 2.2f ? " (breaking)" : now < t_extend + (big ? 7 : 5) ? " (flying out)" : "", (int)MEM32(player + 0xD4), LIVES(), MEM32(st + 4) + MEM32(st + 8), MEM32(st + 0x10), MEM32(st + 0x18), fired);
        if (getenv("DS_TEST_BOT_GEO")) {     /* where everything is, to see what a chase looks like from outside */
            static uint32_t tv_obj; static float tq[3], tt; float w[3] = {0}, v[3] = {0};
            if (best >= 0) {
                for (k = 0; k < 3; k++) w[k] = MEMF(e[best].obj + 0x88 + 4 * k);
                if (tv_obj == e[best].obj && now > tt) for (k = 0; k < 3; k++) v[k] = (w[k] - tq[k]) / (now - tt);
                tv_obj = e[best].obj; tt = now; for (k = 0; k < 3; k++) tq[k] = w[k];
            }
            fprintf(stderr, "[GEO] t %.1f: body %08X (%d flagged) at %.0f %.0f %.0f, forward %.2f %.2f %.2f, up %.2f %.2f %.2f, going %.0f %.0f %.0f | target %08X at %.0f %.0f %.0f going %.0f %.0f %.0f, hp %d, flags %08X | triggers %d %d\n",
                    now, player, ds_player_bodies, p[0], p[1], p[2], F[0], F[1], F[2], U[0], U[1], U[2], bv[0], bv[1], bv[2],
                    best >= 0 ? e[best].obj : 0, w[0], w[1], w[2], v[0], v[1], v[2], best >= 0 ? (int)MEM32(e[best].obj + 0xD4) : 0, best >= 0 ? MEM32(e[best].obj + 0x13C) : 0, an[6], an[7]);
        }
        fflush(stderr);
    }
}

/* The player's craft takes its hits through a function of its own, which
 * does not look at teams: wingmen and Imperial guns hurt it like anything
 * else. In a mission, fire from the player's own side does nothing. */
int ds_campaign_player_dmg(uint32_t attacker, int kind, int dmg)
{
    uint32_t serial = 0;
    const ds_mission_t *m = M.on == 1 && M.id >= 0 && M.id < N_MISSIONS ? &missions[M.id] : 0;
    if (m && (M.cut || M.t_next > 0)) return 0;                 /* a cutscene, or the moment before it */
    if (!m || attacker < 0x10000) return dmg;
    if (m->team && (int)MEM32(attacker + 0xD0) == m->team && (kind == 1 || kind == 2 || kind == 3)) return 0;
    if (M.id == 0 && kind != 1 && dmg > 1) dmg = (dmg + 1) / 2;          /* First Strike forgives: walls, blasts and wrecks hurt half as much */
    if (M.id == 1) {        /* Ground Assault: a walker cannot dodge, and dozens of guns see it */
        int t = ds_object_type(attacker, &serial), pct = t == 80 ? 60 : t == 68 ? 50 : t == 142 ? 200 : t == 122 ? 30 : t == 124 ? 10 : 60;
        dmg = (dmg * pct + 50) / 100; return dmg < 1 ? 1 : dmg;
    }
    if (m->xwing_pct && kind == 1 && ds_object_type(attacker, &serial) == 124) { dmg = dmg * (M.id == 0 && serial >= ESCORT_FIRST && serial < ESCORT_FIRST + ESCORTS ? 25 : m->xwing_pct) / 100; if (dmg < 1) dmg = 1; }
    return dmg;
}

/* ---- the mission itself ---------------------------------------------------- */
/* The point a phase is about: fixed, or a level object that moves. */
static void phase_point(const ds_phase_t *p, float *x, float *z)
{
    if (p->follow && M.f_seen) { *x = M.fx; *z = M.fz; }
    else { *x = p->x; *z = p->z; }
}
static void follow_tick(const ds_phase_t *p, float now)
{
    static ds_ent_t e[3000]; int i, n;
    if (!p->follow || now < M.t_follow) return;
    M.t_follow = now + 0.25f;
    n = ds_objects(e, 3000, 0);
    for (i = 0; i < n; i++)
        if ((int)e[i].serial == p->follow && e[i].type != 166) { M.fx = MEMF(e[i].obj + 0x88); M.fz = MEMF(e[i].obj + 0x90); M.f_seen = 1; return; }
}

static int phase_left(const ds_phase_t *p, float now)
{
    int i, left = 0;
    switch (p->kind) {
    case K_TYPE:        left = p->need - (int)M.k_any[p->type]; break;
    case K_TYPE_PLAYER: left = p->need - (int)(M.k_player[p->type] - M.base_player); break;
    case K_SERIALS:     for (i = 0; i < p->nserials; i++) if (!M.dead[p->serials[i]]) left++; break;
    case K_GROUP: {
        unsigned k = 0;
        for (i = 0; i < p->nserials; i++) k += M.k_player[p->serials[i] & 511];
        left = p->need - (int)(k - M.base_group);
        break; }
    case K_WAIT:        left = (int)ceilf(p->need - (p->radius > 0 ? M.held : now - M.t_phase)); break;
    case K_REACH: {
        float dx, dz, cx, cz;
        if (!ds_player0) return 1;
        phase_point(p, &cx, &cz);
        dx = cx - MEMF(ds_player0 + 0x260); dz = cz - MEMF(ds_player0 + 0x268);
        left = (dx * dx + dz * dz) > p->radius * p->radius;
        break; }
    }
    return left > 0 ? left : 0;
}

/* What the test pilot should go for in the current phase. */
static void phase_targets(int *types, int *nt, int *serials, int *ns, float *px, float *pz, int *reach, int *idle)
{
    const ds_phase_t *p; int i;
    *nt = *ns = *reach = 0; *idle = 1;
    if (M.id < 0 || M.state != S_RUN) return;
    p = &missions[M.id].ph[M.phase];
    switch (p->kind) {
    case K_TYPE: case K_TYPE_PLAYER: types[(*nt)++] = p->type; *idle = 0; break;
    case K_SERIALS: for (i = 0; i < p->nserials && i < 32; i++) if (!M.dead[p->serials[i]]) serials[(*ns)++] = p->serials[i]; *idle = 0; break;
    case K_GROUP: for (i = 0; i < p->nserials && i < 16; i++) types[(*nt)++] = p->serials[i]; *idle = 0; break;
    case K_REACH: phase_point(p, px, pz); *reach = 1; *idle = 0; break;
    case K_WAIT: if (p->radius > 0) { phase_point(p, px, pz); if (p->follow) *px -= 0.8f * p->radius; *reach = 1; *idle = 0; } break;   /* beside a ship, not into it */
    default: break;
    }
}

/* The game's radar (ui/uiGameRadar.cpp). Its object for player 0 is at
 * [0x9EC454]. The orange cone points at the nearest object of class
 * ai_MissionObjectiveIndicator of the level, or at a place given to it
 * (sub_002C8420: the place at +0xF44 and +0xF10, the switch at +0xF50). The
 * campaign gives it the place of its own objective: the point to reach, or
 * the nearest thing left to destroy. */
/* The targeting computer (ui/uiGameTargetingComputer.cpp): the game switches
 * it on when the player enters the cockpit view (0x9ECC35) and allocates its
 * picture (MEM32(MEM32(0x9ECBB0) + 0x580)), and frees it on leaving.
 * DS_TGTLOG=1 follows its state and the memory blocks around the picture. */
static void tgt_test(float now)
{
    {   static uint32_t last = 0xFFFFFFFFu; static int lg = -1; uint32_t cur;
        if (lg < 0) lg = getenv("DS_TGTLOG") != NULL;
        cur = MEM32(0x9ECC30) | ((uint32_t)MEM8(0x9ECC35) << 8) | ((uint32_t)MEM8(0x9ECBAE) << 16) | (MEM32(0x9ECBB0) && MEM32(MEM32(0x9ECBB0) + 0x580) ? 0x1000000u : 0);
        if (cur & 0x1000000u) { uint32_t b = MEM32(MEM32(0x9ECBB0) + 0x580), k, h = 0; for (k = 0; k < 0x80; k += 4) h = h * 33u + MEM32(b - 0x80 + k); cur ^= h;
            if (lg && cur != last) { fprintf(stderr, "[TGT] header:"); for (k = 0; k < 0x80; k += 4) fprintf(stderr, " %08X", MEM32(b - 0x80 + k)); fprintf(stderr, "\n");
                { uint32_t q = 0x8386C000u; for (q = b - 0x80 - 0x20000; q < b + 0x140000; q += 0x1000) if (MEM32(q + 4) >= 0x512000u && MEM32(q + 4) < 0x664000u && MEM32(q) < 0x4000 && MEM32(q + 0x34) && MEM32(q + 0x34) < 0x1000000u)
                    fprintf(stderr, "[TGT]   block %08X size %06X end %08X line %u %.40s\n", q, MEM32(q + 0x34), q + 0x80 + MEM32(q + 0x34), MEM32(q), (const char *)(uintptr_t)XBOX_PTR(MEM32(q + 4)) + 50); } } }
        if (lg && cur != last) { uint32_t b = MEM32(0x9ECBB0) ? MEM32(MEM32(0x9ECBB0) + 0x580) : 0; last = cur;
            fprintf(stderr, "[TGT] t %.1f mode %u active %u binoculars %u buffer %08X size %08X\n", now, MEM32(0x9ECC30), MEM8(0x9ECC35), MEM8(0x9ECBAE), b, b ? MEM32(b - 0x4C) : 0); fflush(stderr); }
    }
    {   /* DS_TGT_MODE=<n>: while the computer is active, its mode (0x9ECC30) is n (DSDBG) */
        static int md = -2; static unsigned k;
        if (md == -2) { const char *d = getenv("DS_TGT_MODE"); md = d ? atoi(d) : -1; }
        if (md >= 0 && MEM8(0x9ECC35)) MEM32(0x9ECC30) = (uint32_t)md;
        if (getenv("DS_TGTLOG") && k % 200 == 0) { static ds_ent_t e[3000]; uint32_t pl = 0; int n = ds_objects(e, 3000, &pl), i, c[9] = {0}, fl = 0;
            for (i = 0; i < n; i++) if (MEM8(e[i].obj + 0x135) & 2) fprintf(stderr, "%s%u:%u", i ? " " : "", e[i].type, MEM8(e[i].obj + 0x138));
            fprintf(stderr, " = the marked objects (type:value)\n");
            for (i = 0; i < n; i++) if (MEM8(e[i].obj + 0x135) & 2) { fl++; c[MEM8(e[i].obj + 0x138) & 7]++; }
            fprintf(stderr, "[TGT] objects %d, with a targeting value %d: values 0..7 = %d %d %d %d %d %d %d %d, stencil value now %u\n", n, fl, c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], MEM32(0x6F76F4) ? MEM8(MEM32(0x6F76F4) + 1) : 99); }
        if (getenv("DS_TGTLOG") && k++ % 40 == 0) { int i; fprintf(stderr, "[TGT] bytes 2C:"); for (i = 0x2C; i < 0x44; i++) fprintf(stderr, " %02X", MEM8(0x9ECC00 + i)); fprintf(stderr, " | BAC %02X %02X %02X gate %02X\n", MEM8(0x9ECBAC), MEM8(0x9ECBAD), MEM8(0x9ECBAE), MEM32(0x6F76F4) ? MEM8(MEM32(0x6F76F4)) : 0xEE); }
    }
    {   /* DS_TEST_TGT_DAMAGE=<t>: damages the header of the computer's picture the way a player's crash showed it (DSDBG) */
        static float td = -2; uint32_t b = MEM32(0x9ECBB0) ? MEM32(MEM32(0x9ECBB0) + 0x580) : 0;
        if (td == -2) { const char *d = getenv("DS_TEST_TGT_DAMAGE"); td = d ? (float)atof(d) : -1; }
        if (td >= 0 && now >= td && b) { MEM32(b - 0x4C) = 0xFFFFFFFFu; MEM32(b - 0x48) = 0xFFFFFFFFu; td = -1; fprintf(stderr, "[TGT] header damaged for the test\n"); }
    }
}

/* The targeting computer's mark of an object: value v (a stencil bit) in
 * +0x138, "has one" in bit 2 of +0x135. sub_000C7C00(this, v) is the game's
 * setter. The computer paints bit 1 red, 2 green, 4 blue. The prototype
 * marks some craft and buildings, nearly all with 2, and leaves others out:
 * the campaign marks by side, with the radar's colours. DS_TGT_MARKS=0: as
 * the prototype has them. */
extern void sub_000C7C00(void);
static int tgt_mark(uint32_t o, uint32_t v)
{
    static int on = -1; uint32_t a[1], model = MEM32(o + 0xC4);
    if (on < 0) { const char *e = getenv("DS_TGT_MARKS"); on = e ? atoi(e) != 0 : 1; }
    if (!on || !model || model > 0xFFFFu) return 0;      /* a model's number, not an address */
    if ((MEM8(o + 0x135) & 2) ? MEM8(o + 0x138) == v : v == 0) return 0;
    a[0] = v; ds_call(sub_000C7C00, o, 0, 1, a);
    return 1;
}

#define RADAR_GROUND 700.0f
static void radar_tick(float now)
{
    static float t_next; static ds_ent_t e[3000]; static int groups = -1;
    int types[16], nt, serials[32], ns, reach, idle, n, i, j, found = 0;
    float px = 0, py = 0, pz = 0, best = 0; uint32_t pl = 0, R = MEM32(0x9EC454), team; static int added[3];
    {   /* how far the radar sees (0x683024, 8000 units in the prototype): on foot everything is within a few
         * hundred units, and all the dots sat in one heap in the middle of the disc, under the objective's cone */
        static float range = -1; if (range < 0) { const char *q = getenv("DS_RADAR_RANGE"); range = q ? (float)atof(q) : 0; }
        MEMF(0x683024) = range > 0 ? range : M.id == 1 ? RADAR_GROUND : 8000.0f;
    }
    if (now >= t_next - 1.0f && now < t_next) return;
    t_next = now + 0.2f;
    if (R < 0x10000 || R >= 0x10000000u) return;
    if (groups < 0) { const char *v = getenv("DS_RADAR_GROUPS"); groups = v ? atoi(v) : 7; }
    n = ds_objects(e, 3000, &pl);
    if (!pl) return;
    phase_targets(types, &nt, serials, &ns, &px, &pz, &reach, &idle);
    if (reach) { py = MEMF(pl + 0x8C); found = 1; }
    else for (i = 0; i < n; i++) {
        int hit = 0; float dx, dy, dz, d;
        if (e[i].obj == pl || !e[i].handler) continue;
        for (j = 0; j < nt && !hit; j++) hit = e[i].type == types[j];
        for (j = 0; j < ns && !hit; j++) hit = (int)e[i].serial == serials[j];
        if (!hit) continue;
        dx = MEMF(e[i].obj + 0x88) - MEMF(pl + 0x88); dy = MEMF(e[i].obj + 0x8C) - MEMF(pl + 0x8C); dz = MEMF(e[i].obj + 0x90) - MEMF(pl + 0x90);
        d = dx * dx + dy * dy + dz * dz;
        if (!found || d < best) { found = 1; best = d; px = MEMF(e[i].obj + 0x88); pz = MEMF(e[i].obj + 0x90); }
    }
    {   /* DS_RADAR_TEST="dx,dz": the objective is that far from the player along the world's axes (DSDBG) */
        const char *v = getenv("DS_RADAR_TEST"); float dx, dz;
        if (v && sscanf(v, "%f,%f", &dx, &dz) == 2) { px = MEMF(pl + 0x88) + dx; pz = MEMF(pl + 0x90) + dz; found = 1; }
    }
    if (found) {    /* the game hides the cone when the place is closer than about 500 units: keep it at 650, its widest */
        float dx = px - MEMF(pl + 0x88), dz = pz - MEMF(pl + 0x90), d = sqrtf(dx * dx + dz * dz);
        if (d > 1.0f && d < 650.0f) { px = MEMF(pl + 0x88) + dx * 650.0f / d; pz = MEMF(pl + 0x90) + dz * 650.0f / d; }
    }
    py = MEMF(R + 0xA2C);            /* at the height of the radar's own centre (+0xA28): the cone stays in the plane of the disc */
    if (found) {
        MEMF(R + 0xF44) = px; MEMF(R + 0xF48) = py; MEMF(R + 0xF4C) = pz;
        MEMF(R + 0xF10) = px; MEMF(R + 0xF14) = py; MEMF(R + 0xF18) = pz;
        MEM8(R + 0xF50) = 1;
    } else MEM8(R + 0xF50) = 0;
    if (getenv("DS_RADARLOG")) { fprintf(stderr, "[RADAR] t %.1f objective %d at %.0f %.0f %.0f, player %.0f %.0f %.0f, objects %d\n", now, found, px, py, pz, MEMF(pl + 0x88), MEMF(pl + 0x8C), MEMF(pl + 0x90), n);
        fprintf(stderr, "[RADAR] centre %.0f %.0f %.0f\n", MEMF(R + 0xA28), MEMF(R + 0xA2C), MEMF(R + 0xA30));
        fprintf(stderr, "[RADAR] state E88 %d F34 %g F38 %g F3C %g F50 %u F60 %u\n", (int)MEM32(R + 0xE88), MEMF(R + 0xF34), MEMF(R + 0xF38), MEMF(R + 0xF3C), MEM8(R + 0xF50), MEM8(R + 0xF60)); fflush(stderr); }
    if (!groups) return;
    /* The dots: the radar shows the objects of three of the game's groups
     * within 8000 units, 0x2B green, 0x2C red, 0x2D blue. The levels'
     * own objects are in them already; what is in none gets one here. Craft of the player's side go into the
     * green one, the other side's into the red one, what the phase asks to
     * destroy into the blue one (sub_000B16C0, the game's own "add to
     * group"; the game takes a destroyed object out by itself). */
    team = missions[M.id].team ? (uint32_t)missions[M.id].team : MEM32(pl + 0xD0);
    for (i = 0; i < n; i++) {
        uint32_t o = e[i].obj, t, g = 0, a[1]; int hit = 0;
        if (o != pl && (!e[i].handler || (MEM32(o + 0x13C) & 0x400000u))) tgt_mark(o, 0);       /* a wreck is nobody's: the prototype leaves its green on it */
        if (o == pl || !e[i].handler || (MEM32(o + 0x13C) & 0x400000u)) continue;
        for (j = 0; j < nt && !hit; j++) hit = e[i].type == types[j];
        for (j = 0; j < ns && !hit; j++) hit = (int)e[i].serial == serials[j];
        t = MEM32(o + 0xD0);
        if (hit && (groups & 4)) g = 0x2D; else if (t == team) g = (groups & 1) ? 0x2B : 0; else if (t == 1 || t == 2 || hit) g = (groups & 2) ? 0x2C : 0;
        tgt_mark(o, hit ? 4 : t == team ? 2 : (t == 1 || t == 2) ? 1 : 0);
        if (!g || (MEM32(o + 0x54) & 0x3800u)) continue;
        a[0] = g;
        ds_call(sub_000B16C0, o, 0, 1, a);
        added[g - 0x2B]++;
    }
    {   static int said; if (!said && now > 8 && getenv("DS_RADARLOG")) { said = 1;
            for (i = 0; i < n; i++) if (MEM32(e[i].obj + 0x54) & 0x3800u) fprintf(stderr, "[RADAR] dot: type %d serial %u team %u groups %X at %.0f %.0f %.0f from the player, flags %08X\n", (int)e[i].type, e[i].serial, MEM32(e[i].obj + 0xD0),
                (MEM32(e[i].obj + 0x54) >> 11) & 7, MEMF(e[i].obj + 0x88) - MEMF(pl + 0x88), MEMF(e[i].obj + 0x8C) - MEMF(pl + 0x8C), MEMF(e[i].obj + 0x90) - MEMF(pl + 0x90), MEM32(e[i].obj + 0x13C)); } }
    if (getenv("DS_RADARLOG")) { fprintf(stderr, "[RADAR] groups: added %d green, %d red, %d blue; the radar holds %u first, then %u %u %u %u\n", added[0], added[1], added[2],
        MEM32(R + 0x9EC), MEM32(R + 0x9F0), MEM32(R + 0x9F4), MEM32(R + 0x9F8), MEM32(R + 0x9FC)); fflush(stderr); }
}

static void phase_begin(int k, float now)
{
    const ds_phase_t *p = &missions[M.id].ph[k];
    M.phase = k; M.t_phase = now; M.last_left = -1; M.protect_lost = 0; M.held = 0; M.inside = 0; M.f_seen = 0; M.t_follow = 0;
    follow_tick(p, now);
    M.base_any = p->type < 512 ? M.k_any[p->type] : 0;
    M.base_player = p->type < 512 ? M.k_player[p->type] : 0;
    M.base_group = 0;
    if (p->kind == K_GROUP) { int i; for (i = 0; i < p->nserials; i++) M.base_group += M.k_player[p->serials[i] & 511]; }
    CLOG("phase %d of %d begins at %.1f s", k + 1, missions[M.id].nph, now);
    radio(p->start, now);
    M.last_left = phase_left(p, now);
}

/* ---- cutscenes ---------------------------------------------------------------
 * Shots of the level as it runs, on what the objective that begins is about,
 * and on the player's craft when the mission is won. The prototype has none
 * for its missions: only the cameras of a trailer, in the level this campaign
 * calls Furball at Dusk (ds_cam1 to ds_cam7: slow moves around a craft, and
 * fixed cameras it flies past). The same two kinds of shots are used here.
 *
 * The picture's camera is moved (ds_cut_camera, called from ds_fixes.c); the
 * game's own stays behind the craft. Meanwhile the display is hidden, the pad
 * is dead, the player's craft waits where it was and cannot be hurt, and the
 * mission's clocks stand still. START skips it. DS_CUT=0: none; DS_CUT=<n>: from phase n on. */
extern volatile int ds_cut_skip;                /* ds_fixes.c: START was pressed */
static struct { uint32_t obj, serial; int type, fixed; float at[3], f[3], r, base, side, eye[3], off[3]; } C;    /* off: what is looked at, from the subject */
static uint32_t cut_used[8]; static int cut_nused;
static float hold_pos[3]; static int held_on;

static float cut_size(int type)                 /* about half as long as the thing is */
{
    switch (type) {
    case 70: return 210; case 68: return 24; case 116: case 127: return 95; case 114: return 420; case -1: return MEM32(0x9EB8B4) == 16 || MEM32(0x9EB8B4) == 17 ? 34 : MEM32(0x9EB8B4) > 18 ? 9 : 14; default: return 14;
    }
}
static void cut_aim(uint32_t obj, int type, uint32_t pl)
{
    int k; float dx, dz;
    C.obj = obj; C.type = type; C.fixed = 0; C.r = cut_size(type); C.off[0] = C.off[1] = C.off[2] = 0;
    for (k = 0; k < 3; k++) { C.at[k] = MEMF(obj + 0x88 + 4 * k); C.f[k] = MEMF(obj + 0x7C + 4 * k); }
    if (type == 70 || type == 68 || type == 114) {             /* it does not move: seen from the player's side */
        dx = MEMF(pl + 0x88) - C.at[0]; dz = MEMF(pl + 0x90) - C.at[2];
        C.base = atan2f(dx, dz) + 0.35f * C.side;
    } else if (type == CONVOY && M.id == 0) {                                   /* the convoy, leaving: from behind, on the sun's side */
        C.base = atan2f(C.f[0], C.f[2]) + 3.14159f + (C.side > 0 ? -0.15f : 1.05f); C.r = 120;
    } else if (type == 124 && M.id == 0 && M.cut == 1) {        /* flight_tick()'s pairs, both craft of each, on the sun's side */
        C.base = atan2f(C.f[0], C.f[2]) + (C.side > 0 ? 0.5f : 1.35f); C.r = C.side > 0 ? 24 : 18;
        C.off[0] = C.side > 0 ? -17 : -12; C.off[1] = -3; C.off[2] = 7;
    } else C.base = atan2f(C.f[0], C.f[2]) + 0.6f * C.side;     /* from ahead, to one side */
}
/* In the cockpit view, and always in the gun port, the walls would go where the
 * camera goes: the cockpit (class PLAYERcockpit, at player craft + 0x6EC) is
 * an object like the others, and without a model it is not drawn. */
static void cut_cockpit(int hide)
{
    static uint32_t walls, model; uint32_t pm = MEM32(0x9EB95C), P = pm > 0x10000 ? MEM32(pm + 0x1C) : 0, c = P > 0x10000 ? MEM32(P + 0x6EC) : 0;
    if (hide && !walls && c > 0x10000 && MEM32(c) >= 0x500000u && MEM32(c) < 0x6C0000u && MEM32(c + 0xC4)) { walls = c; model = MEM32(c + 0xC4); MEM32(c + 0xC4) = 0; }
    if (!hide && walls) { if (walls == c) MEM32(walls + 0xC4) = model; walls = 0; }
}
/* The next shot's subject. Returns 0 while there is none. */
static int cut_pick(void)
{
    static ds_ent_t e[3000]; uint32_t pl = 0; int n = ds_objects(e, 3000, &pl), i, j, best = -1;
    int types[16], nt = 0, serials[32], ns = 0, reach = 0, idle = 1; float px = 0, pz = 0, bd = 0;
    if (!pl) return 0;
    C.side = M.cut_shot & 1 ? -1.0f : 1.0f;
    if (M.id == 1 && M.phase == 0 && M.cut == 1) { C.obj = 0; C.type = -2; C.fixed = 0; return 1; }
    if (M.cut == 2) {
        cut_aim(pl, -1, pl);
        if (M.cut_shot & 1) {                   /* a fixed camera ahead, which the craft flies past */
            int k; C.fixed = 1;
            for (k = 0; k < 3; k++) C.eye[k] = C.at[k] + 330 * C.f[k];
            C.eye[0] += 26 * C.f[2]; C.eye[2] -= 26 * C.f[0]; C.eye[1] += 9;
        }
        return 1;
    }
    phase_targets(types, &nt, serials, &ns, &px, &pz, &reach, &idle);
    if (!M.cut_shot && (missions[M.id].ph[M.phase].kind == K_REACH || missions[M.id].ph[M.phase].kind == K_WAIT)) { cut_aim(pl, -1, pl); return 1; }
    if (reach) {                                /* a place */
        float g = ds_ground_under(px, pz);
        const ds_phase_t *p = &missions[M.id].ph[M.phase];
        if (g <= -5000) {                       /* a point in space shows nothing: the ship it is about, or the nearest Rebel fighters */
            int want = p->follow ? p->follow : p->kind == K_REACH ? 12 : 0, near_ = -1;
            for (i = 0; i < n; i++) {
                float dx = MEMF(e[i].obj + 0x88) - MEMF(pl + 0x88), dz = MEMF(e[i].obj + 0x90) - MEMF(pl + 0x90), d = dx * dx + dz * dz;
                if (want && (int)e[i].serial == want) { cut_aim(e[i].obj, 114, pl); if (want == 12) C.r = 800; return 1; }
                if (e[i].type >= 122 && e[i].type <= 125 && e[i].handler && (near_ < 0 || d < bd)) { near_ = i; bd = d; }
            }
            if (near_ < 0) return 0;
            cut_aim(e[near_].obj, e[near_].type, pl);
            return 1;
        }
        C.obj = 0; C.type = 0; C.fixed = 0; C.r = 70; C.off[0] = C.off[1] = C.off[2] = 0; C.at[0] = px; C.at[2] = pz; C.at[1] = g > -5000 ? g + 12 : MEMF(pl + 0x8C);
        C.base = atan2f(MEMF(pl + 0x88) - px, MEMF(pl + 0x90) - pz) + 0.4f * C.side;
        if (g > -5000) C.at[1] += 18;
        return 1;
    }
    for (i = 0; i < n; i++) {
        int hit = 0; float dx, dy, dz, d; uint32_t o = e[i].obj;
        if (o == pl || !e[i].handler || (int)MEM32(o + 0xD4) <= 0 || (MEM32(o + 0x13C) & 0x400000u)) continue;
        for (j = 0; j < nt && !hit; j++) hit = e[i].type == types[j];
        for (j = 0; j < ns && !hit; j++) hit = (int)e[i].serial == serials[j];
        for (j = 0; j < cut_nused && hit; j++) if (cut_used[j] == o) hit = 0;
        if (!hit) continue;
        dx = MEMF(o + 0x88) - MEMF(pl + 0x88); dy = MEMF(o + 0x8C) - MEMF(pl + 0x8C); dz = MEMF(o + 0x90) - MEMF(pl + 0x90);
        d = dx * dx + dy * dy + dz * dz;
        if (M.id == 0 && M.phase == 1 && e[i].type == 124 && (int)e[i].serial != 711) continue;     /* flight_tick()'s leader, the other
                                                   pair above, the Star Destroyer behind. It comes on stage a frame or two after the
                                                   cutscene begins: waited for, whoever else is flying (709 and 710, over the city) */
        if (M.id == 0 && e[i].type == CONVOY) d = -(float)(e[i].serial);         /* the convoy: its last ship first, still among the roofs */
        if (best < 0 || d < bd) { best = i; bd = d; }
    }
    if (best < 0) return 0;
    if (cut_nused < 8) cut_used[cut_nused++] = e[best].obj;
    C.serial = e[best].serial;
    cut_aim(e[best].obj, e[best].type, pl);
    if (M.id == 0 && C.type == CONVOY && !M.cut_shot) {         /* the whole convoy: the middle of it */
        float q[3] = {0}; int k, m = 0;
        for (i = 0; i < n; i++) if (e[i].type == CONVOY && e[i].handler && (int)MEM32(e[i].obj + 0xD4) > 0 && !(MEM32(e[i].obj + 0x13C) & 0x400000u)) { for (k = 0; k < 3; k++) q[k] += MEMF(e[i].obj + 0x88 + 4 * k); m++; }
        for (k = 0; k < 3 && m; k++) C.off[k] = q[k] / m - C.at[k];
        if (m > 1) { C.r = 235; C.off[0] -= 62; C.off[1] -= 34; C.off[2] -= 36; }      /* the nearest one is on the right */
    }
    return 1;
}
#define LANDING (M.id == 1 && M.phase == 0 && M.cut == 1)        /* Ground Assault opens on shots of its own: landing_tick() */
#define SHOT_TIME (LANDING ? (M.cut_shot ? 13.0f : 7.0f) : M.cut == 2 ? 4.2f : 3.6f)
static int cut_ready;                           /* the shot has its subject */
static void cut_begin(int kind, float now)
{
    static int on = -1; const ds_phase_t *p = &missions[M.id].ph[M.phase];
    if (on < 0) { const char *e = getenv("DS_CUT"); on = e ? atoi(e) : 1; }
    if (!on || (kind == 1 && (!p->goal || M.phase + 1 < on))) return;
    M.cut = kind; M.cut_shot = 0; M.cut_t = 0; M.cut_prev = now; cut_ready = 0; cut_nused = 0; held_on = 0;
    M.cut_shots = 2;
    if (M.id == 0 && (kind == 2 || M.phase == 1)) M.cut_shot = 1;       /* First Strike: the second shot alone */
    if (kind == 2 && (MEM32(0x9EB8B4) == 17 || MEM32(0x9EB8B4) > 18)) M.cut_shots = 1;      /* the gun port, the walker: they do not fly past */
    ds_cut_skip = 0;
    M.cut_old_hud = MEM8(HUD_OFF); MEM8(HUD_OFF) = 1;
    ds_cut_active = 1;
    cut_cockpit(1);
    if (cut_pick()) { cut_ready = 1; CLOG("shot 1: type %d at %.0f %.0f %.0f", C.type, C.at[0], C.at[1], C.at[2]); }     /* from this very frame on */
    line(DS_LINE_CLOCK, "");
    CLOG("cutscene %d begins at %.1f s, %d shot(s)", kind, now, M.cut_shots - M.cut_shot);
}
static void cut_end(float now)
{
    CLOG("cutscene %d ends at %.1f s%s", M.cut, now, ds_cut_skip ? " (skipped)" : "");
    MEM8(HUD_OFF) = (uint8_t)M.cut_old_hud;
    M.cut = 0; cut_ready = 0; ds_cut_active = 0;
    cut_cockpit(0);
}
/* One frame of it. Returns 0 when it is over. */
static int cut_tick(float now)
{
    float dt = now - M.cut_prev; uint32_t pl = ds_player_craft(); int k;
    if (dt < 0 || dt > 0.5f) dt = 0;
    M.cut_prev = now; M.cut_t += dt; M.cut_total += dt; M.t_phase += dt;
    if (pl && M.cut == 1) {                     /* the craft waits */
        if (!held_on) { held_on = 1; for (k = 0; k < 3; k++) hold_pos[k] = MEMF(pl + 0x88 + 4 * k); }
        if (M.log && getenv("DS_CUTLOG")) fprintf(stderr, "[CUT] t %.2f craft moved %.2f %.2f %.2f\n", now, MEMF(pl + 0x88) - hold_pos[0], MEMF(pl + 0x8C) - hold_pos[1], MEMF(pl + 0x90) - hold_pos[2]);
        for (k = 0; k < 3; k++) MEMF(pl + 0x88 + 4 * k) = hold_pos[k];
    }
    if (ds_cut_skip) {
        static int frames;      /* Ground Assault keeps the walker out of the picture: the camera takes half a second to follow it back up */
        if (M.id == 1 && M.cut == 1 && M.phase == 0 && held_on && ++frames < (M.cut_shot ? 45 : 2)) return 1;
        frames = 0; cut_end(now); return 0;
    }
    if (!cut_ready) {
        if (cut_pick()) { cut_ready = 1; M.cut_t = 0; CLOG("shot %d: type %d at %.0f %.0f %.0f", M.cut_shot + 1, C.type, C.at[0], C.at[1], C.at[2]); }
        else if (M.cut_t > 1.0f) { cut_end(now); return 0; }
        return 1;
    }
    if (M.cut_t >= SHOT_TIME) {
        if (++M.cut_shot >= M.cut_shots) { cut_end(now); return 0; }
        if (cut_pick()) { M.cut_t = 0; CLOG("shot %d: type %d at %.0f %.0f %.0f", M.cut_shot + 1, C.type, C.at[0], C.at[1], C.at[2]); }
        else { cut_end(now); return 0; }        /* nothing else to show */
    }
    return 1;
}
/* Where the picture's camera is and what it looks at. 0 = the game's own. */
static void landing_camera(float *eye, float *at), drop_boxes(void);
void ds_camera_frame(void) { drop_boxes(); }    /* before every picture, cutscene or not */
int ds_cut_camera(float *eye, float *at)
{
    float a, d, h, u, g; int k;
    {   /* DS_TEST_CAM="x,y,z,ax,ay,az", or "sNNN,dx,dy,dz": looking at level object NNN from there */
        static const char *c; static int asked; float v[6]; int s;
        if (!asked) { asked = 1; c = getenv("DS_TEST_CAM"); }
        if (c && strchr(c, ';')) {              /* several, apart from ';': a second and a half each */
            static unsigned n; const char *q = strchr(c, ';');
            if (++n % 90 == 0) c = q + 1;
        }
        if (c && sscanf(c, "s%d,%f,%f,%f", &s, v, v + 1, v + 2) == 4) {
            static ds_ent_t e[3000]; int i, n = ds_objects(e, 3000, 0);
            for (i = 0; i < n; i++) if ((int)e[i].serial == s || MEM32(e[i].obj) == (uint32_t)s) { for (k = 0; k < 3; k++) { at[k] = MEMF(e[i].obj + 0x88 + 4 * k); eye[k] = at[k] + v[k]; } return 1; }
        } else if (c && sscanf(c, "%f,%f,%f,%f,%f,%f", v, v + 1, v + 2, v + 3, v + 4, v + 5) == 6) { memcpy(eye, v, 12); memcpy(at, v + 3, 12); return 1; }
    }
    if (M.state == S_WAIT) {                    /* the mission has not begun: the sky, not the player's craft */
        uint32_t pl = ds_player_craft();
        for (k = 0; k < 3; k++) eye[k] = at[k] = pl ? MEMF(pl + 0x88 + 4 * k) : 0;
        eye[1] += 3000; at[1] += 3400; at[2] += 1000;
        return 1;
    }
    if (!M.cut || !cut_ready) return 0;
    if (LANDING) { landing_camera(eye, at); return 1; }
    if (C.obj && MEM32(C.obj) >= 0x500000u && MEM32(C.obj) < 0x6C0000u) {      /* still there: follow it */
        float q[3], j = 0;
        for (k = 0; k < 3; k++) { q[k] = MEMF(C.obj + 0x88 + 4 * k); j += fabsf(q[k] - C.at[k]); }
        if (j < 120) memcpy(C.at, q, sizeof q); else C.obj = 0;
    }
    u = M.cut_t / SHOT_TIME; if (u > 1) u = 1;
    for (k = 0; k < 3; k++) at[k] = C.at[k] + C.off[k];
    if (C.fixed) memcpy(eye, C.eye, sizeof C.eye);
    else {
        d = C.r * (C.type == 114 ? 1.9f : C.r > 60 ? 2.6f : 2.7f) * (1.15f - 0.25f * u);
        h = d * (C.obj == 0 && C.type == 0 ? (M.id == 1 ? 0.62f /* over the roofs */ : 0.16f) : M.id == 0 && C.type == CONVOY ? (C.side > 0 ? 0.20f : -0.05f) : C.side > 0 ? 0.28f : 0.10f);
        a = C.base + C.side * (0.45f * u - 0.1f);
        eye[0] = at[0] + sinf(a) * d; eye[1] = at[1] + h; eye[2] = at[2] + cosf(a) * d;
    }
    g = ds_ground_under(eye[0], eye[2]) + (C.r > 60 ? 30 : 10);
    if (eye[1] < g) eye[1] = g;
    return 1;
}

/* ---- Ground Assault's landing -----------------------------------------------
 * The prototype's walker transport (type 194, objLander.cpp) carries a box of
 * its own (class OBJimperialLanderBox, its id at +0x358 of the transport):
 * sub_001AFAC0 lets it go, it falls, hits the ground in a cloud of dust, and
 * its model has an animation that opens it (sub_001AF130). The level never
 * calls any of this. First shot: four transports leave the Star Destroyer.
 * Second: the first one sets its box down on the player's walker, leaves, and
 * the box opens. */
#define WALK_OUT 25.0f
#define L_SCALE 0.36f            /* of the transport beside the walker: the model is far too big for it */
static struct { int ready; float y, d[3]; } L;
/* Who sets down which walker, where and when. The first three open the
 * mission, side by side; the two others come while it goes on. walker 0 = the player's. */
static struct drop { int loader, walker; float x, z, after; int path; float from; int on, let, landed, out; float t, ground; uint32_t box; } drop[5] = {
    { 3, 0, LAND_X, LAND_Z, 0 },
    { G_LOADER, 6, LAND_X - LAND_APART, LAND_Z + 4, 0.7f, 699, 0.0f },
    { G_LOADER + 1, 7, LAND_X + LAND_APART, LAND_Z + 4, 1.3f, 700, 0.0f },
    { G_LOADER + 3, G_WALKER, 11562, 5915, 0, 699, 0.262f },      /* two more on the player's way, where the street is wide */
    { G_LOADER + 4, G_WALKER + 1, 11566, 6195, 0, 700, 0.47f },
};
static float smooth(float u) { u = u < 0 ? 0 : u > 1 ? 1 : u; return u * u * (3 - 2 * u); }
static float landing_height(float t)            /* a transport above its place on the ground */
{
    /* the game holds it about this high above the ground */
    return t < 4.2f ? 34 + 70 * (1 - smooth(t / 4.2f)) : t < 5.0f ? 34 : 34 + 9 * (t - 5.0f) * (t - 5.0f);
}
static void landing_lead(float t, float *p)     /* the first transport under the Star Destroyer, first shot */
{
    p[0] = L.d[0]; p[1] = L.d[1] - 330 - 14 * t; p[2] = L.d[2] + 60 + 30 * t;
}
/* The narrow streets hide most of the city, and the game drew it all the same:
 * every house in front of the camera, whatever stands before it. Here a house
 * that lies whole behind the solid part of one other house is left out. The
 * solid parts are boxes that fit inside each model (measured on its triangles);
 * the shadow of a box is convex, so a house is hidden when the eight corners of
 * its own box are. DS_DRAW_HIDDEN=1 draws everything. */
static const struct house_model { float x0, y0, z0, x1, y1, z1, sx, sz, sy; } house_model[7] = {      /* the model's extent; its solid box: half width, half depth, top */
    { 0 }, { -26.4f, -39.4f, -26.4f, 26.4f, 40.0f, 26.4f, 21.9f, 21.9f, 14.5f }, { -32.1f, -16.1f, -24.0f, 32.1f, 16.1f, 24.0f, 26.7f, 13.9f, 8.8f }, { 0 },
    { -34.6f, -22.5f, -43.2f, 34.6f, 22.5f, 43.2f, 23.7f, 34.0f, 10.0f }, { -21.4f, -14.2f, -20.1f, 21.4f, 14.2f, 20.1f, 10.1f, 17.5f, 0.7f }, { -23.2f, -12.2f, -21.9f, 23.2f, 13.0f, 21.9f, 8.8f, 15.9f, 2.5f },
};
#define HOUSES 2048                             /* a power of two, well above the 732 */
static struct house { uint32_t obj, vt; int model; unsigned frame; int hidden; } house[HOUSES];
static unsigned short house_list[HOUSES]; static int house_n;
extern float ds_eye[3]; extern unsigned ds_eye_frame;
static struct house *house_of(uint32_t o)
{
    unsigned h = (o >> 4) * 2654435761u >> 21;
    while (house[h].obj && house[h].obj != o) h = (h + 1) & (HOUSES - 1);
    return &house[h];
}
static void house_find(const ds_ent_t *e, int n)        /* the houses among the live objects, and which model each is */
{
    static const char name[] = "flttatooinebuilding"; uint32_t recs, tab = rec_table(&recs), i, k; static uint32_t by[8192]; int j;
    if (!tab) return;
    memset(house, 0, sizeof house); memset(by, 0, sizeof by); house_n = 0;
    for (i = 0; i < recs; i++) { uint32_t r = MEM32(tab + 4 * i); if (r > 0x10000 && MEM16(r) == 252 && MEM32(r + 4) < 8192) by[MEM32(r + 4)] = r; }
    for (j = 0; j < n && house_n < HOUSES / 2; j++) {
        uint32_t r = e[j].type == 252 && e[j].serial < 8192 ? by[e[j].serial] : 0; struct house *h; int m = 0;
        if (!r) continue;
        for (k = 0x40; k < 0x300 && !m; k++) { for (i = 0; i < sizeof name - 1 && MEM8(r + k + i) == (uint8_t)name[i]; i++) ; if (i == sizeof name - 1) m = (MEM8(r + k + i) - '0') * 100 + (MEM8(r + k + i + 1) - '0') * 10 + MEM8(r + k + i + 2) - '0'; }
        if (m < 1 || m > 6 || house_model[m].sx == 0) continue;
        h = house_of(e[j].obj); if (h->obj) continue;
        h->obj = e[j].obj; h->vt = MEM32(h->obj); h->model = m; house_list[house_n++] = (unsigned short)(h - house);
    }
    CLOG("%d houses can hide one another", house_n);
}
static void house_local(const struct house *h, const float *p, float *q)
{
    uint32_t m = h->obj + 0xF4; float d[3]; int j;
    d[0] = p[0] - MEMF(m + 12); d[1] = p[1] - MEMF(h->obj + 0x110); d[2] = p[2] - MEMF(m + 44);
    for (j = 0; j < 3; j++) q[j] = MEMF(m + 4 * j) * d[0] + MEMF(m + 16 + 4 * j) * d[1] + MEMF(m + 32 + 4 * j) * d[2];
}
static int house_hidden(struct house *h)
{
    static unsigned short near_[64]; static int near_n; static unsigned near_frame; const struct house_model *a = &house_model[h->model]; float c[8][3], d; int i, j, k;
    if (h->frame == ds_eye_frame) return h->hidden;
    h->frame = ds_eye_frame; h->hidden = 0;
    if (near_frame != ds_eye_frame) {           /* what may hide something: the houses around the camera */
        near_frame = ds_eye_frame; near_n = 0;
        for (i = 0; i < house_n && near_n < 64; i++) {
            struct house *b = &house[house_list[i]]; float x = MEMF(b->obj + 0x100) - ds_eye[0], z = MEMF(b->obj + 0x120) - ds_eye[2];
            if (x * x + z * z < 220 * 220) near_[near_n++] = house_list[i];
        }
    }
    for (i = 0; i < 8; i++) {
        float p[3] = { i & 1 ? a->x1 + 4 : a->x0 - 4, i & 2 ? a->y1 + 10 : a->y0, i & 4 ? a->z1 + 4 : a->z0 - 4 }; uint32_t m = h->obj + 0xF4;     /* with some room to spare */
        for (k = 0; k < 3; k++) c[i][k] = (k == 1 ? MEMF(h->obj + 0x110) : MEMF(m + 16 * k + 12)) + MEMF(m + 16 * k) * p[0] + MEMF(m + 16 * k + 4) * p[1] + MEMF(m + 16 * k + 8) * p[2];
    }
    d = hypotf(MEMF(h->obj + 0x100) - ds_eye[0], MEMF(h->obj + 0x120) - ds_eye[2]);
    if (d < 70) return 0;                       /* the walls around the player stop the walker when they are drawn */
    for (j = 0; j < near_n; j++) {
        struct house *b = &house[near_[j]]; const struct house_model *s = &house_model[b->model]; float e[3];
        if (b == h || b->vt != MEM32(b->obj)) continue;
        if (hypotf(MEMF(b->obj + 0x100) - ds_eye[0], MEMF(b->obj + 0x120) - ds_eye[2]) > d) continue;
        house_local(b, ds_eye, e);
        for (i = 0; i < 8; i++) {               /* from the eye to each corner: through the box? */
            float q[3], lo = 0, hi = 1, x0[3], x1[3];
            x0[0] = -s->sx + 1; x1[0] = s->sx - 1; x0[1] = -60; x1[1] = s->sy;       /* down to the ground: arcades count as walls */ x0[2] = -s->sz + 1; x1[2] = s->sz - 1;
            house_local(b, c[7 - i], q);        /* the top corners first */
            for (k = 0; k < 3; k++) {
                float v = q[k] - e[k], t0, t1;
                if (fabsf(v) < 1e-4f) { if (e[k] < x0[k] || e[k] > x1[k]) hi = -1; continue; }
                t0 = (x0[k] - e[k]) / v; t1 = (x1[k] - e[k]) / v; if (t0 > t1) { float w = t0; t0 = t1; t1 = w; }
                if (t0 > lo) lo = t0; if (t1 < hi) hi = t1;
            }
            if (lo >= hi) break;
        }
        if (i == 8) return h->hidden = 1;
    }
    return 0;
}
/* sub_000C6FF0(ecx = an object, its model, the pass) draws an object with the
 * matrix at +0xF4. The walkers that are not the player's (class at 0x55208C)
 * are another, far larger model: they are drawn as large as the player's. */
#define ALLY(o) (MEM32(o) == 0x55208C)
#define ALLY_SCALE 0.31f
#define BOX_LIFT 3.4f
#define BOX_GONE 260.0f         /* an empty box is taken away when the player is this far from it */
/* The Rebel soldiers (class at 0x55601C, from Trilogy's Yavin) are a model about twice the size of the stormtroopers (Kothlis). */
#define REBEL(o) (MEM32(o) == 0x548EA4)          /* the tripod gun and the Rebel who serves it; the soldiers on foot: sub_0015E520 below */
#define REBEL_SCALE 0.5f
/* The tripod guns of the street (class at 0x548EA4, serials G_EWEB...): the game leaves them idle, so the port serves them. */
#define TRIPOD_GUN 0x548EA4u
#define TRIPOD_RANGE 150.0f     /* they open fire when the player's walker is this near */
#define TRIPOD_EVERY 2.4f       /* seconds between two bolts of one gun */
static float rebel_scale(void) { static float v; if (v == 0) { const char *e = getenv("DS_REBEL_SCALE"); v = e ? (float)atof(e) : REBEL_SCALE; if (v <= 0) v = REBEL_SCALE; } return v; }
extern void sub_000C6FF0_orig(void);
/* sub_0015E520(ecx = a soldier, the pass) is the soldiers' own draw: it does not go through sub_000C6FF0, so the
 * scale written there in trial 64 never reached them. Same matrix at +0xF4. */
extern void sub_0015E520_orig(void);
void sub_0015E520(void)
{
    uint32_t o = g_ecx; float keep[9], sc; int k, j;
    if (M.id != 1 || o < 0x10000 || MEM32(o) != 0x55601C) { sub_0015E520_orig(); return; }
    sc = rebel_scale();
    for (k = 0; k < 3; k++) for (j = 0; j < 3; j++) { uint32_t a = o + 0xF4 + 16 * k + 4 * j; keep[3 * k + j] = MEMF(a); MEMF(a) *= sc; }
    sub_0015E520_orig();
    for (k = 0; k < 3; k++) for (j = 0; j < 3; j++) MEMF(o + 0xF4 + 16 * k + 4 * j) = keep[3 * k + j];
}
#define AIR (6 + 4 + 3)          /* and a flight of three X-wings, G_XWING2 */
#define NO_SHADOW (AIR + 5)
static uint32_t no_shadow[NO_SHADOW];            /* the fighters, then the five transports while they are out of sight */
void sub_000C6FF0(void)
{
    uint32_t o = g_ecx; float keep[9]; int k, j;
    if (M.id == 1 && o == ds_player_body && M.cut == 1 && M.phase == 0 && M.cut_shot) {      /* in its box: on the floor of it, not under it */
        float y = MEMF(o + 0x110);
        if (M.cut_t < 5.85f) { g_esp += 12; return; }            /* not there before its box has come down over it: the game stands it on the sand whatever it is told */
        MEMF(o + 0x110) = y + BOX_LIFT; sub_000C6FF0_orig(); MEMF(o + 0x110) = y; return;
    }
    if (getenv("DS_DRAWCOUNT") && o > 0x10000) {         /* DS_DRAWCOUNT=1: which classes and models are drawn, now and then */
        static uint32_t cl[64], md[64]; static unsigned cn[64], n; uint32_t v = MEM32(o), m = MEM32(g_esp + 4); int q;
        for (q = 0; q < 64 && cn[q] && !(cl[q] == v && md[q] == m); q++) ;
        if (q < 64) { cl[q] = v; md[q] = m; cn[q]++; }
        if (++n % 60000 == 0) for (q = 0; q < 64 && cn[q]; q++) fprintf(stderr, "[DRAWCOUNT] class %08X model %08X: %u\n", cl[q], md[q], cn[q]);
    }
    {   static int asked; static uint32_t vt; static int left = 60;             /* DS_DRAWLOG=class: what is drawn for the objects of it */
        if (!asked) { const char *q = getenv("DS_DRAWLOG"); asked = 1; if (q) vt = strtoul(q, 0, 16); }
        if (vt && o > 0x10000 && MEM32(o) == vt && left > 0) { left--; CLOG("draw %08X model %08X pass %08X, then %08X %08X", o, MEM32(g_esp + 4), MEM32(g_esp + 8), MEM32(g_esp + 12), MEM32(g_esp + 16)); }
    }
    if (M.id == 1)                              /* each shadow is a picture of its own: none for the fighters, far above the roofs; nothing at all for a transport that is away */
        for (k = 0; k < NO_SHADOW; k++) if (no_shadow[k] == o && (k >= AIR || !MEM32(g_esp + 4))) { g_esp += 12; return; }
    if (M.id == 1 && house_n && o > 0x10000) {
        static int all = -1; struct house *h = house_of(o);
        if (all < 0) all = getenv("DS_DRAW_HIDDEN") != NULL;
        if (h->obj && h->vt == MEM32(o)) {
            if (!all && house_hidden(h)) { g_esp += 12; return; }
            sub_000C6FF0_orig();
            return;
        }
    }
    if (M.id != 1 || o < 0x10000 || !(ALLY(o) || REBEL(o))) { sub_000C6FF0_orig(); return; }
    {   float sc = ALLY(o) ? ALLY_SCALE : rebel_scale();
        for (k = 0; k < 3; k++) for (j = 0; j < 3; j++) { uint32_t a = o + 0xF4 + 16 * k + 4 * j; keep[3 * k + j] = MEMF(a); MEMF(a) *= sc; }
        if (MEM32(o) == TRIPOD_GUN && ds_player_body > 0x10000 && !M.cut) {     /* the gun is turned on the player's walker: see tripod_tick() */
            float x = MEMF(ds_player_body + 0x88) - MEMF(o + 0x100), z = MEMF(ds_player_body + 0x90) - MEMF(o + 0x120), l = sqrtf(x * x + z * z);
            if (l > 1 && l < TRIPOD_RANGE * 2) {                /* the axes are the columns: right, up, and forward, along which the barrel lies */
                x *= sc / l; z *= sc / l;
                MEMF(o + 0xF4) = z; MEMF(o + 0x104) = 0; MEMF(o + 0x114) = -x;
                MEMF(o + 0xF8) = 0; MEMF(o + 0x108) = sc; MEMF(o + 0x118) = 0;
                MEMF(o + 0xFC) = x; MEMF(o + 0x10C) = 0; MEMF(o + 0x11C) = z;
            }
        } }
    sub_000C6FF0_orig();
    for (k = 0; k < 3; k++) for (j = 0; j < 3; j++) MEMF(o + 0xF4 + 16 * k + 4 * j) = keep[3 * k + j];
}
static int box_away;             /* pictures left in which the player's box is not shown: the game's camera is coming out of it */
static void drop_boxes(void)                    /* called after the game has moved them: its own code gives them their full size back */
{
    extern void sub_000B2710(void), sub_002F15B0(void), sub_001AE900(void), sub_001AF130(void); uint32_t b; int i, j, k; float g;
    if (M.id != 1) return;
    for (i = 0; i < 5; i++) {
        struct drop *d = &drop[i];
        if (!d->box || !d->let || !d->on) continue;
        b = ds_call(sub_000B2710, d->box, 0, 0, 0);
        if (b < 0x10000 || MEM32(b) != 0x57E234) continue;
        if (!i && ((!LANDING && !drop[0].out) || (LANDING && M.cut_shot && M.cut_t > 12.9f) || box_away > 0)) {   /* a box is drawn where it was in the last picture: gone a moment before the scene ends, back once the camera is out */
            if (box_away > 0) box_away--; MEMF(b + 0x8C) = 9000; MEM32(b + 0xA8) |= 0x40; continue; }
        for (k = 0; k < 3; k++) for (j = 0; j < 3; j++) MEMF(b + 0x64 + 12 * k + 4 * j) = j == k ? L_SCALE : 0;
        MEM32(b + 0xA8) |= 0x40;                /* it has moved: its parts follow */
        g = d->ground + 4.4f * L_SCALE; MEMF(b + 0x88) = d->x; MEMF(b + 0x90) = d->z - 3;
        {   float f = d->t - 4.4f, y = d->ground + 34 - 29 * L_SCALE - 16 * f * f; MEMF(b + 0x8C) = y > g ? y : g;     /* it stays where it fell, open, until the player is far from it */
            if (y <= g && !d->landed) { d->landed = 1; ds_call(sub_002F15B0, b, 0x57E774, 0, 0); ds_call(sub_001AE900, b + 0x184, 0, 0, 0); } }
        {   uint32_t a[2]; float v = smooth((d->t - 6.6f) / 1.8f);
            a[0] = 0; memcpy(&a[1], &v, 4);
            ds_call(sub_001AF130, b + 0x184, 0, 2, a); }
        if (d->t > 24 && ds_player_body > 0x10000 && !M.cut) {
            float x = MEMF(ds_player_body + 0x88) - d->x, z = MEMF(ds_player_body + 0x90) - d->z;
            if (x * x + z * z > BOX_GONE * BOX_GONE) { d->on = 0; MEMF(b + 0x8C) = 9000; }
        }
    }
}
static void landing_camera(float *eye, float *at)
{
    float t = M.cut_t, g;
    if (!M.cut_shot) {
        landing_lead(t, at);
        eye[0] = at[0] + 170 - 10 * t; eye[1] = at[1] - 80; eye[2] = at[2] + 330 - 12 * t;
        at[1] += 45;
    } else {
        float u = smooth((t - 4.6f) / 1.6f), w = smooth((t - 7.2f) / 4.6f); g = drop[0].ground;       /* down with the boxes, then in on the open doors */
        at[0] = LAND_X; at[1] = g + (landing_height(t < 4.4f ? t : 4.4f) - 4) * (1 - u) + 7 * u; at[2] = LAND_Z - 6;
        eye[0] = LAND_X + 36 - 30 * w; eye[1] = g + 10 - 3 * w; eye[2] = LAND_Z + 78 - 34 * w;
    }
    g = ds_ground_under(eye[0], eye[2]) + 2; if (eye[1] < g) eye[1] = g;
}
static void rec_path_from(uint32_t rec, const void *arg) { MEM32(rec + 0x94) = (uint32_t)((const struct drop *)arg)->path; MEMF(rec + 0xAC) = ((const struct drop *)arg)->from; }
static void landing_tick(float now)
{
    extern void sub_000B2710(void), sub_002F15E0(void); static const uint32_t zero = 0;
    static const float slot[4][3] = { { 0, 0, 0 }, { 95, 22, -70 }, { -95, 26, -90 }, { 10, 55, -190 } };
    static ds_ent_t e[3000]; static float last; static int was, phase; uint32_t pl = 0; int i, j, k, n, on = LANDING && cut_ready; float dt = now - last;
    if (M.id != 1) return;
    last = now; if (dt < 0 || dt > 0.5f) dt = 0;
    n = ds_objects(e, 3000, &pl);
    if (M.phase != phase) { phase = M.phase; }
    if (on && !L.ready && pl) { L.ready = 1; L.d[0] = 13240; L.d[1] = 1749; L.d[2] = 2454; L.y = MEMF(pl + 0x8C); }
    for (i = 0; i < n; i++) if (e[i].type == 52 && on && e[i].serial == 689) for (j = 0; j < 3; j++) L.d[j] = MEMF(e[i].obj + 0x88 + 4 * j);
    {   /* DS_TEST_AT="x,z,k": once the opening is over the walker stands there, and transport k comes 4 s later */
        static float at[3], t0; static int st = -1; extern uint32_t ds_atst; uint32_t w = ds_atst;
        if (st < 0) { const char *q = getenv("DS_TEST_AT"); at[2] = -1; st = q && sscanf(q, "%f,%f,%f", at, at + 1, at + 2) >= 2 ? 1 : 0; }
        if (st == 1 && pl && w && !M.cut && M.state == S_RUN && now - M.t_phase > 2) {
            static const unsigned f[3][2] = { { 0x8C0, 0x8E0 }, { 0x760, 0x768 }, { 0x848, 0x850 } };
            for (i = 0; i < 3; i++) { MEMF(w + f[i][0]) = at[0]; MEMF(w + f[i][1]) = at[1]; }
            st = 2; t0 = now;
        }
        if (st == 2 && now - t0 > 4) { st = 3; if (at[2] >= 3) { drop[(int)at[2]].on = 1; drop[(int)at[2]].t = 0; } }
    }
    /* the two that come later: one ahead of the player past the first battery, one to hold the north square */
    if (pl && !M.cut) {
        if (!drop[3].on && !drop[3].out && M.phase == 1 && MEMF(pl + 0x90) > 5700) { drop[3].on = 1; drop[3].t = 0; radio("Look up, walker one. Another walker is landing ahead of you.", now); }
        if (!drop[4].on && !drop[4].out && M.phase == 1 && MEMF(pl + 0x90) > 5990) { drop[4].on = 1; drop[4].t = 0; radio("Reinforcements. A fresh walker is landing ahead.", now); }
    }
    for (k = 0; k < 5; k++) {
        struct drop *d = &drop[k]; uint32_t o = 0, box; float p[3], sc = L_SCALE; int away = 0;
        for (i = 0; i < n && !o; i++) if (e[i].type == 194 && (int)e[i].serial == d->loader) o = e[i].obj;
        if (k < 3) {                            /* the opening: on the cutscene's clock; cut short, everything is where it would have been */
            if (on && M.cut_shot) { d->on = 1; d->t = M.cut_t - d->after; if (d->t < 0) d->t = 0; }
            else if (!on && !M.cut && M.phase == 0 && !d->out && M.state == S_RUN) { d->on = 1; d->let = 1; d->landed = 1; d->t = 12; if (!k) d->out = 1; }
            else if (!on && d->on) d->t += dt;
        } else if (d->on) d->t += dt;
        if (!d->let || (pl && fabsf(MEMF(pl + 0x88) - d->x) + fabsf(MEMF(pl + 0x90) - d->z) < 160)) { d->ground = ds_ground_under(d->x, d->z);      /* also after it fell: a box let go far from the player stood on the coarse land, above the real one */ if (!k && M.cut_shot) L.y = d->ground + 0.1f; }      /* the land is there in full only once the camera is near */
        if (!o) continue;
        box = MEM32(o + 0x358);
        if (box != 0xFFFFFFFFu) { d->box = box; box = ds_call(sub_000B2710, box, 0, 0, 0); if (box > 0x10000) MEM32(box + 0xD4) = 30000; }
        MEM32(o + 0xD4) = 30000;
        if (on && !M.cut_shot && k < 4) {
            sc = 1; landing_lead(M.cut_t, p); for (j = 0; j < 3; j++) p[j] += slot[k][j]; p[1] += 2 * sinf(1.3f * M.cut_t + 1.9f * k);
        } else if (d->on && d->t < 14) {
            p[0] = d->x; p[1] = d->ground + landing_height(d->t); p[2] = d->z + (d->t > 5.0f ? -5 * (d->t - 5.0f) * (d->t - 5.0f) : 0);
        } else { p[0] = LAND_X; p[1] = 9000; p[2] = LAND_Z - 9000; away = 1; }      /* gone */
        no_shadow[AIR + k] = away ? o : 0;
        for (j = 0; j < 3; j++) { MEMF(o + 0x88 + 4 * j) = p[j]; MEMF(o + 0x64 + 4 * j) = (j == 0) * sc; MEMF(o + 0x70 + 4 * j) = (j == 1) * sc; MEMF(o + 0x7C + 4 * j) = (j == 2) * sc; }
        if (d->on && (d->t >= 4.4f || d->let) && MEM32(o + 0x358) != 0xFFFFFFFFu) {     /* sub_001AFAC0 without its physics, which give the box its full size back */
            d->let = 1; MEM32(o + 0x358) = 0xFFFFFFFFu; MEMF(o + 0x364) = MEMF(0x512E4C);
            if (box > 0x10000 && d->t < 12) ds_call(sub_002F15E0, box, 0x57E444, 0, 0);
            CLOG("transport %d lets its box go, ground %.1f (now %.1f)", d->loader, d->ground, ds_ground_under(d->x, d->z));
        }
        if (d->walker && d->on && d->t >= 7.4f && !d->out) {
            d->out = 1;
            rec_each(d->walker, rec_path_from, d); rec_each(d->walker, rec_set_wait, &zero);
            CLOG("walker %d steps out", d->walker);
        }
    }
    {   /* The player's box stays, like the others. The game's camera, back behind the walker, would be inside it:
         * when the scene ends the walker stands WALK_OUT units in front of the door. */
        static int moved; extern uint32_t ds_atst; uint32_t w = ds_atst;
        if (M.state != S_RUN || M.phase != 0) moved = 0;
        else if (!moved && !on && !M.cut && pl && w && drop[0].ground > -1000 && MEMF(pl + 0x90) < LAND_Z + WALK_OUT - 4) {
            static const unsigned f[3][2] = { { 0x8C0, 0x8E0 }, { 0x760, 0x768 }, { 0x848, 0x850 } };
            for (i = 0; i < 3; i++) { MEMF(w + f[i][0]) = LAND_X; MEMF(w + f[i][1]) = LAND_Z + WALK_OUT; }
            moved = 1; box_away = 75; CLOG("the player's walker stands in front of its box");
        }
    }
    was = on; if (on && getenv("DS_DROPLOG")) { static int c; if (c++ % 40 == 0) fprintf(stderr, "[DROP] t %.1f player %.1f %.1f %.1f hold %.1f ground %.1f\n", M.cut_t, MEMF(pl + 0x88), MEMF(pl + 0x8C), MEMF(pl + 0x90), hold_pos[1], drop[0].ground); }
    if (on && held_on) { hold_pos[0] = LAND_X; hold_pos[2] = LAND_Z - 1; }       /* the game had it a little further back at that moment */
    if (on && held_on) hold_pos[1] = L.y - (M.cut_shot && M.cut_t <= 5.4f && !ds_cut_skip ? 60 : 0);     /* under the sand until the box hides it; on the spot, for the camera's sake */
}

/* ---- the sky over the streets ---------------------------------------------
 * Six TIE Fighters and four X-wings chase each other above the houses, for
 * the eye: they are flown from here, round and round, and hurt nobody on the
 * ground. While the anti-aircraft batteries stand they fire at the TIE
 * Fighters, and bring one down now and then, three at most. */
static uint32_t air_def[3], air_arg[3][6];      /* a bolt like the last one of: 0 = the player's walker, 1 = a Rebel gun */
static float air_mid[2] = { 11500, 5680 };      /* they fight above the street, this far ahead of the player: the houses hide what is anywhere else */
static float street_at(float d, float *x, float *z), street_near(float x, float z);
static void air_point(int k, float t, float *p)
{
    /* crafts 0 to 3: TIE behind X-wing 6 to 9, on the same line; 4 and 5: a pair that flies up the street, over the player's head */
    static const float R[5][2] = { { 110, 105 }, { 145, 95 }, { 95, 130 }, { 125, 150 }, { 75, 430 } }, H[5] = { 74, 84, 96, 88, 66 }, W[5] = { 0.78f, -0.70f, 0.72f, -0.62f, -0.26f };
    int q = k < 4 ? k : k < 6 ? 4 : k - 6; float a;
    if (k >= 10) {      /* the flight: a wide turn above the fight, in a vee */
        float w = k == 11 ? 1.06f : k == 12 ? 0.94f : 1;
        a = 0.21f * t - (k == 10 ? 0 : 0.07f);
        p[0] = air_mid[0] + 250 * w * cosf(a); p[2] = air_mid[1] + 300 * w * sinf(a);
        p[1] = -250 + 128 + 10 * sinf(0.4f * t) + (k - 10) * 3;
        return;
    }
    if (k >= 6) t += 55.0f / (fabsf(W[q]) * 0.5f * (R[q][0] + R[q][1]));
    a = W[q] * t + 1.7f * q;
    p[0] = air_mid[0] + R[q][0] * cosf(a) + (q == 4 ? R[4][0] + (k == 5 ? 17 : 0) : 22 * sinf(1.1f * t + q));
    p[2] = air_mid[1] + R[q][1] * sinf(a) + (q == 4 ? (k == 5 ? -16 : 0) : 20 * cosf(0.9f * t + 2 * q));
    p[1] = -250 + H[q] + (q == 4 ? 5 : 14) * sinf(0.7f * t + 1.3f * q) + (k == 5 ? 5 : 0);
}
static void air_shot(uint32_t owner, const float *p, const float *dir, int kind)
{
    extern void sub_001EF8B0_orig(void); uint32_t sp = g_esp, m, a[6]; float r[3], l; int i;
    if (!air_def[kind]) return;
    l = sqrtf(dir[0] * dir[0] + dir[2] * dir[2]); if (l < 0.01f) return;
    r[0] = dir[2] / l; r[1] = 0; r[2] = -dir[0] / l;
    g_esp -= 0x40; m = g_esp;
    for (i = 0; i < 3; i++) { MEMF(m + 4 * i) = r[i]; MEMF(m + 0x18 + 4 * i) = dir[i]; MEMF(m + 0x24 + 4 * i) = p[i]; }
    MEMF(m + 0xC) = dir[1] * r[2] - dir[2] * r[1]; MEMF(m + 0x10) = dir[2] * r[0] - dir[0] * r[2]; MEMF(m + 0x14) = dir[0] * r[1] - dir[1] * r[0];
    memcpy(a, air_arg[kind], sizeof a); a[0] = owner;
    ds_call(sub_001EF8B0_orig, air_def[kind], m, 6, a);
    g_esp = sp;
}
/* A Rebel tripod gun fires at the player's walker when it is near: a bolt of the Rebel guns' every TRIPOD_EVERY
 * seconds, three at a time, not too well aimed (the mission is to stay easy). The walker mends itself by six
 * points a second: not for WALKER_SORE seconds after a hit, so that the gauge shows what it took. */
#define WALKER_SORE 6.0f
static void tripod_tick(float now, ds_ent_t *e, int n, uint32_t pl)
{
    static float next[8]; static int turn, burst[8]; int i, j;
    {   static int hp; static float hurt; static uint32_t who; int h = pl ? (int)MEM32(pl + 0xD4) : 0;
        if (pl && pl == who && M.id == 1) {
            if (h < hp) hurt = now;
            else if (h > hp && now - hurt < WALKER_SORE && now >= hurt) { h = hp; MEM32(pl + 0xD4) = (uint32_t)h; }
        }
        who = pl; hp = h;
    }
    if (M.id != 1 || M.cut || !pl || M.state != S_RUN) return;
    for (i = 0; i < n; i++) {
        uint32_t o = e[i].obj; int k = (int)e[i].serial - G_EWEB; float p[3], d[3], l = 0;
        if (e[i].type != 85 || k < 0 || k >= 8 || MEM32(o) != TRIPOD_GUN || (int)MEM32(o + 0xD4) <= 0 || (MEM32(o + 0x13C) & 0x400000u)) continue;
        for (j = 0; j < 3; j++) { p[j] = MEMF(o + 0x88 + 4 * j); d[j] = MEMF(pl + 0x88 + 4 * j) - p[j]; }
        p[1] += 1.6f; d[1] += 5.0f - 1.6f;
        if (d[0] * d[0] + d[2] * d[2] < 81 && e[i].handler) {   /* under the walker's feet: it never stops the walker */
            ds_hit(e[i].handler, MEM32(pl + 4), 2, 0, 1000);
            continue;
        }
        if (d[0] * d[0] + d[2] * d[2] > TRIPOD_RANGE * TRIPOD_RANGE) continue;
        if (next[k] == 0 || next[k] > now + 10) next[k] = now + 1.0f + 0.4f * k;
        if (now < next[k]) continue;
        next[k] = now + (++burst[k] % 3 ? 0.16f : TRIPOD_EVERY); turn++;          /* three bolts, then a pause */
        for (j = 0; j < 3; j++) { d[j] += (float)((turn * 7 + j * 5) % 11 - 5) * 0.7f; l += d[j] * d[j]; }
        l = sqrtf(l); for (j = 0; j < 3; j++) { d[j] /= l; p[j] += 2.5f * d[j]; }
        if (getenv("DS_KILLLOG")) fprintf(stderr, "[TRIPOD] gun %d fires from %.0f %.0f %.0f (bolt %08X)\n", k, p[0], p[1], p[2], air_def[1]);
        air_shot(MEM32(o + 4), p, d, 1);
    }
}
static void air_tick(float now)
{
    static ds_ent_t e[3000]; static float t, prev, next_loss, shot[AIR], fl[FLAK_N], next_x; static int lost, lostx; uint32_t ob[AIR] = {0}, hd[AIR] = {0}, fk[FLAK_N] = {0}, hf[FLAK_N] = {0}, pl = 0; int i, k, j, n; float dt = now - prev;
    if (M.id != 1 || M.state == S_WAIT) { lost = lostx = 0; next_loss = 0; prev = now; return; }
    prev = now; if (dt < 0 || dt > 0.5f) dt = 0;
    t += dt;
    n = ds_objects(e, 3000, &pl);
    if (pl) {
        float x, z, w = dt * 0.5f; street_at(street_near(MEMF(pl + 0x88), MEMF(pl + 0x90)) + 260, &x, &z);
        if (z < MEMF(pl + 0x90) + 220) z = MEMF(pl + 0x90) + 220; if (w > 1) w = 1;
        if (MEMF(pl + 0x90) > 6600) { x = 11800; z = 6900; }       /* above the batteries of the north square */
        if (fabsf(x - air_mid[0]) + fabsf(z - air_mid[1]) > 400) w = 1;
        air_mid[0] += w * (x - air_mid[0]); air_mid[1] += w * (z - air_mid[1]);
    }
    tripod_tick(now, e, n, pl);
    for (i = 0; i < n; i++) {
        uint32_t o = e[i].obj; int s = (int)e[i].serial, live = (int)MEM32(o + 0xD4) > 0 && !(MEM32(o + 0x13C) & 0x400000u);
        if (!live || !e[i].handler) continue;
        if (FLAK_AT(s) >= 0) { fk[FLAK_AT(s)] = o; hf[FLAK_AT(s)] = e[i].handler; continue; }
        k = s >= G_XWING2 && s < G_XWING2 + 3 ? s - G_XWING2 + 10 : s - G_TIE; if (k < 0 || k >= AIR || (k >= 10 && s < G_XWING2) || (e[i].type != 138 && e[i].type != 124)) continue;
        ob[k] = o; hd[k] = e[i].handler;
    }
    if (!house_n) house_find(e, n);
    for (k = 0; k < AIR; k++) no_shadow[k] = ob[k];
    for (k = 0; k < AIR; k++) if (ob[k]) {
        float p[3], a[3], b[3], f[3], r[3], u[3], l, bank; uint32_t o = ob[k];
        air_point(k, t, p); air_point(k, t + 0.12f, a); air_point(k, t + 0.5f, b);
        for (j = 0, l = 0; j < 3; j++) { f[j] = a[j] - p[j]; l += f[j] * f[j]; }
        l = sqrtf(l); if (l < 0.01f) continue; for (j = 0; j < 3; j++) f[j] /= l;
        l = sqrtf(f[0] * f[0] + f[2] * f[2]); r[0] = f[2] / l; r[1] = 0; r[2] = -f[0] / l;     /* left, as the game counts */
        bank = ((b[0] - p[0]) * r[0] + (b[2] - p[2]) * r[2]) * 0.10f; if (bank > 1.1f) bank = 1.1f; if (bank < -1.1f) bank = -1.1f;
        u[0] = f[1] * r[2] - f[2] * r[1]; u[1] = f[2] * r[0] - f[0] * r[2]; u[2] = f[0] * r[1] - f[1] * r[0];
        for (j = 0; j < 3; j++) { float x = r[j], y = u[j]; r[j] = x * cosf(bank) - y * sinf(bank); u[j] = y * cosf(bank) + x * sinf(bank); }
        for (j = 0; j < 3; j++) { MEMF(o + 0x88 + 4 * j) = p[j]; MEMF(o + 0x64 + 4 * j) = r[j]; MEMF(o + 0x70 + 4 * j) = u[j]; MEMF(o + 0x7C + 4 * j) = f[j]; }
        if (k < 4 && ob[k + 6] && now > shot[k]) {          /* short bursts at the X-wing ahead */
            static int burst[AIR]; shot[k] = now + (++burst[k] % 4 ? 0.14f : 1.7f + 0.3f * k);
            for (j = 0; j < 3; j++) a[j] = p[j] + 6 * f[j];
            if (!M.cut) air_shot(MEM32(o + 4), a, f, 0);
        }
    }
    if (M.cut || M.phase > 2) return;
    for (k = 0; k < FLAK_N; k++) if (fk[k] && now > fl[k]) {
        static int turn; int q = (++turn + k) % 6, c; float p[3], a[3], d[3], l = 0, lead;
        fl[k] = now + (turn % 4 ? 0.16f : 1.1f);          /* bursts of four: they are seen to fire */
        for (c = 0; c < 6 && !ob[q]; c++) q = (q + 1) % 6;
        if (!ob[q]) break;
        for (j = 0; j < 3; j++) p[j] = MEMF(fk[k] + 0x88 + 4 * j);
        p[1] += 9; air_point(q, t, a); lead = sqrtf((a[0] - p[0]) * (a[0] - p[0]) + (a[2] - p[2]) * (a[2] - p[2])) / 600.0f; air_point(q, t + lead, a);
        for (j = 0; j < 3; j++) { d[j] = a[j] - p[j] + (float)((turn * 7 + j * 5) % 11 - 5) * 1.5f; l += d[j] * d[j]; }
        l = sqrtf(l); for (j = 0; j < 3; j++) { d[j] /= l; p[j] += 9 * d[j]; }
        air_shot(MEM32(fk[k] + 4), p, d, 1);
    }
    if (next_loss == 0) next_loss = now + 30;
    for (k = 0; k < FLAK_N && !fk[k]; k++) ;
    if (k < FLAK_N && now > next_loss && lost < 3) {
        static const int order[3] = { 4, 2, 5 }; int q = order[lost];
        next_loss = now + 38; lost++;
        if (hd[q]) { ds_hit(hd[q], MEM32(fk[k] + 4), MEM32(fk[k] + 0xD0), 1, 100000); 
            if (lost == 1) radio("We lost a TIE Fighter. Those batteries are still firing.", now);
            else if (lost == 2) radio("Another TIE Fighter is down. Hurry, walker one.", now);
            else radio("They got a third one. Silence those batteries.", now);
            return;
        }
    }
    if (next_x == 0 || now < next_x - 100) next_x = now + 48;
    if (now > next_x && lostx < 1 && hd[7] && ob[1]) { next_x = now + 60; lostx++; ds_hit(hd[7], MEM32(ob[1] + 4), MEM32(ob[1] + 0xD0), 1, 100000); }
}

/* The Imperial infantry: three squads of stormtroopers. Each keeps to an area
 * (type 0x60029, its middle at +0x10), and the areas go up the street with the
 * player, a little ahead: the soldiers follow, and fight on the way. */
static float street_done;                       /* how far along the street the player is */
static float street_at(float d, float *x, float *z)
{
    float a = 0, l = 0; int i;
    for (i = 1; i < STREET; i++) {
        float ux = street[i][0] - street[i - 1][0], uz = street[i][1] - street[i - 1][1], u; a = sqrtf(ux * ux + uz * uz);
        if (d <= l + a || i == STREET - 1) { u = (d - l) / a; u = u < 0 ? 0 : u > 1 ? 1 : u; *x = street[i - 1][0] + u * ux; *z = street[i - 1][1] + u * uz; break; }
        l += a;
    }
    return l + a;
}
static float street_near(float x, float z)      /* how far along the street the nearest point to here is */
{
    float l = 0, best = 1e30f, at = 0; int i;
    for (i = 1; i < STREET; i++) {
        float ux = street[i][0] - street[i - 1][0], uz = street[i][1] - street[i - 1][1], a = sqrtf(ux * ux + uz * uz), u = ((x - street[i - 1][0]) * ux + (z - street[i - 1][1]) * uz) / (a * a), dx, dz;
        u = u < 0 ? 0 : u > 1 ? 1 : u; dx = x - street[i - 1][0] - u * ux; dz = z - street[i - 1][1] - u * uz;
        if (dx * dx + dz * dz < best) { best = dx * dx + dz * dz; at = l + u * a; }
        l += a;
    }
    return at;
}
static void rec_move(uint32_t rec, const void *arg) { int k; for (k = 0; k < 3; k++) MEMF(rec + 0x10 + 4 * k) = ((const float *)arg)[k]; }
static void infantry_tick(float now)
{
    static float next; static uint32_t area[3]; uint32_t pl; float p[3], d; int i;
    if (M.id != 1 || M.cut || M.state != S_RUN) { if (M.state == S_WAIT) { street_done = 0; memset(area, 0, sizeof area); } return; }
    if (now < next && next - now < 1) return;
    next = now + 0.5f;
    pl = ds_player_craft(); if (pl < 0x10000) return;
    d = street_near(MEMF(pl + 0x88), MEMF(pl + 0x90));
    if (d > street_done) street_done = d;       /* they never go back */
    if (!area[0] || !area[1] || !area[2]) {     /* the areas are not in the table of records: a soldier points to his */
        static ds_ent_t e[3000]; int n = ds_objects(e, 3000, 0), k, w;
        for (k = 0; k < n; k++) if (e[k].type == 146)
            for (w = 0x400; w < 0x600; w += 4) {
                uint32_t r = MEM32(e[k].obj + w);
                extern int ds_guest_readable(uint32_t a);       /* a word that only looks like a pointer crashed the game once (trial 65) */
                if (r >= 0x80000000u && r < 0x88000000u && !(r & 3) && ds_guest_readable(r + 4) && MEM32(r) == 0x60029 && MEM32(r + 4) - G_TROOP_AREA < 3) { area[MEM32(r + 4) - G_TROOP_AREA] = r; break; }
            }
    }
    for (i = 0; i < 3; i++) if (area[i]) {
        static const float ahead[3] = { 44, 26, 6 };
        street_at(street_done + ahead[i] + 20, &p[0], &p[2]); p[1] = ds_ground_under(p[0], p[2]);
        rec_move(area[i], p);
    }
}

/* One of a list of lines (see XWING_DOWN): the last for the last target, the
 * others in turn; every third kill or so goes without a word. */
static void progress_pick(const char *list, int left, char *b, size_t size)
{
    static int turn; const char *q = list, *e; int n = 1, i, want;
    for (e = list; *e; e++) n += *e == '|';
    b[0] = 0;
    if (left == 1) want = n - 1;
    else { if (++turn % 3 == 0) return; want = (turn - turn / 3 - 1) % (n - 1); }
    for (i = 0; i < want; i++) q = strchr(q, '|') + 1;
    e = strchr(q, '|');
    snprintf(b, size, "%.*s", e ? (int)(e - q) : (int)strlen(q), q);
}

/* ---- First Strike's convoy ---------------------------------------------------
 * Path 727 of the city: a record listed at [level + 0x20] (count at +0x1C).
 * +0x2C = 1 closed; +0xB4 = control points shared by the closed loop (unused
 * here); +0xB8 = length up to each of its 7 knots; +0xD4 = where its numbers are in
 * the `spl` section (loaded at [0x6C9A20]): 9 control points of a uniform cubic B-spline (x, y, z, from the
 * record's own position at +0x10), then
 * for each of the 6 segments 15 Chebyshev coefficients that turn the length
 * along the segment (-1 to 1) into its parameter (0 to 1). */
#define PATH_POINTS 40
static uint32_t path_find(uint32_t serial, int points)          /* the record, if it has room for that many control points */
{
    uint32_t D = MEM32(0x9BF420), list, n, i, rec = 0; int k;
    if (D < 0x10000) return 0;
    list = MEM32(D + 0x20); n = MEM32(D + 0x1C);
    for (i = 0; i < n && n < 64 && list > 0x10000; i++) if (MEM32(list + 4 * i) > 0x10000 && MEM32(MEM32(list + 4 * i) + 4) == serial) rec = MEM32(list + 4 * i);
    if (getenv("DS_PATHLOG")) for (i = 0; i < n && n < 64; i++) { uint32_t q = MEM32(list + 4 * i); int z; if (q < 0x10000) continue;
        fprintf(stderr, "[PATHS] %u at %08X:", MEM32(q + 4), q); for (z = 0; z < 0xE0; z += 4) fprintf(stderr, " %X", MEM32(q + z)); fprintf(stderr, "\n"); }
    if (!rec) {
        fprintf(stderr, "[CAMPAIGN] no path %u: level %08X list %08X count %u |", serial, D, list, n);
        for (i = 0; i < 12; i++) fprintf(stderr, " %08X", MEM32(D + 4 * i));
        if (list > 0x10000) { fprintf(stderr, " |"); for (i = 0; i < 24; i++) fprintf(stderr, " %08X", MEM32(list + 4 * i)); }
        fprintf(stderr, "\n"); return 0;
    }
    k = (int)MEM32(rec + 0x1C);
    if (k < points || k > 64) { CLOG("path %u: %d control points, %d wanted", serial, k, points); return 0; }
    CLOG("path %u at %08X: %d control points, numbers at %08X + %X", serial, rec, k, MEM32(0x6C9A20), MEM32(rec + 0xB8 + 4 * (k - 2)));
    return MEM32(0x6C9A20) < 0x10000 || MEM32(rec + 0xB8 + 4 * (k - 2)) > 0x100000 ? 0 : rec;
}
/* A record with N control points of its own. One that had more is cut down:
 * its numbers' place comes after its own count of knots, N - 2. */
static void path_write(uint32_t rec, double P[][3], int N)
{
    int k = (int)MEM32(rec + 0x1C), i, j, seg; uint32_t num = MEM32(rec + 0xB8 + 4 * (k - 2)); double S[PATH_POINTS], T[257];
    MEM32(rec + 0x1C) = N; MEM32(rec + 0x3C) = 0xB8 + 4 * (N - 1); MEM32(rec + 0xB8 + 4 * (N - 2)) = num;
    num += MEM32(0x6C9A20);
    S[0] = 0;
    for (k = 0; k < N; k++) for (j = 0; j < 3; j++) MEMF(num + 4 * (3 * k + j)) = (float)(P[k][j] - MEMF(rec + 0x10 + 4 * j));
    for (seg = 0; seg < N - 3; seg++) {
        double q[3] = {0}, c;
        for (i = 0; i <= 256; i++) {
            double u = i / 256.0, b0 = (1 - u) * (1 - u) * (1 - u) / 6, b1 = (3 * u * u * u - 6 * u * u + 4) / 6, b2 = (-3 * u * u * u + 3 * u * u + 3 * u + 1) / 6, b3 = u * u * u / 6, w[3];
            for (j = 0; j < 3; j++) w[j] = b0 * P[seg][j] + b1 * P[seg + 1][j] + b2 * P[seg + 2][j] + b3 * P[seg + 3][j];
            T[i] = i ? T[i - 1] + sqrt((w[0] - q[0]) * (w[0] - q[0]) + (w[1] - q[1]) * (w[1] - q[1]) + (w[2] - q[2]) * (w[2] - q[2])) : 0;
            memcpy(q, w, sizeof q);
        }
        S[seg + 1] = S[seg] + T[256];
        for (j = 0; j < 15; j++) {
            for (c = 0, k = 0; k < 15; k++) {
                double a = 3.14159265358979 * (k + 0.5) / 15, len = (cos(a) + 1) / 2 * T[256]; int m = 0;
                while (m < 255 && T[m + 1] < len) m++;
                c += (m + (len - T[m]) / (T[m + 1] - T[m])) / 256 * cos(j * a);
            }
            MEMF(num + 4 * (3 * N + 15 * seg + j)) = (float)(c * 2 / 15);
        }
    }
    for (k = 0; k < N - 2; k++) MEMF(rec + 0xB8 + 4 * k) = (float)S[k];
    MEM32(rec + 0x2C) = 0;
    CLOG("path %u: %.0f units, from %.0f %.0f %.0f to %.0f %.0f %.0f", MEM32(rec + 4), S[N - 3], P[1][0], P[1][1], P[1][2], P[N - 2][0], P[N - 2][1], P[N - 2][2]);
}
static void convoy_path(uint32_t serial, double x0, double z0, double turn, double climb, double wide)
{
    uint32_t rec = path_find(serial, 9); double P[9][3]; int k;
    const double dx = -sin(0.5236 + turn), dz = cos(0.5236 + turn), h = CONVOY_LENGTH / 6 / sqrt(1 + climb * climb);
    if (!rec || getenv("DS_NO_CONVOY_PATH")) return;
    for (k = 0; k < 9; k++) {
        double d = h * (k - 1), bend = wide * sin(d / (6 * h) * 3.14159);        /* a wide curve to one side */
        P[k][0] = x0 + dx * d + dz * bend; P[k][2] = z0 + dz * d - dx * bend;
        P[k][1] = 0;
    }
    {   /* from just above the roofs */
        double g = ds_ground_under((float)x0, (float)z0);
        if (g < -1000) g = 0;
        for (k = 0; k < 9; k++) P[k][1] = g + 95 + climb * h * (k - 1);
    }
    path_write(rec, P, 9);
}
/* One way out for each corvette, so that they do not climb like beads on a
 * string: 727 is their own path, 720 and 721 serve nothing in this mission. */
static void convoy_paths(void)
{
    convoy_path(727, 11560, 6500, 0, 0.27, 260);
    convoy_path(720, 11560 + 0.866 * 115, 6500 + 0.5 * 115, -0.16, 0.31, 120);
    convoy_path(721, 11560 - 0.866 * 135, 6500 - 0.5 * 135, 0.13, 0.24, 330);
}

/* The second objective's cutscene: four X-wings (711 to 714) in two pairs,
 * climbing towards the city well above the ground. Left to the game they
 * begin by diving into the valley. They are let go when the cutscene ends. */
static void flight_tick(float now)
{
    static const float slot[4][3] = { { 0, 0, 0 }, { 29, -6, -25 }, { -120, 34, -70 }, { -151, 26, -96 } };     /* right, up, ahead */
    static ds_ent_t e[3000]; static float t, prev; uint32_t pl = 0; int i, n, k, j; const float f[3] = { 0.267f, 0.105f, -0.958f }, r[3] = { -0.963f, 0, -0.268f };
    float u[3];
    if (M.id != 0 || M.phase != 1 || M.cut != 1) { t = 3.6f; prev = now; return; }     /* already on their way: nearer the Star Destroyer, out of its shadow */
    if (now > prev && now - prev < 0.5f) t += now - prev;
    prev = now;
    u[0] = f[1] * r[2] - f[2] * r[1]; u[1] = f[2] * r[0] - f[0] * r[2]; u[2] = f[0] * r[1] - f[1] * r[0];
    n = ds_objects(e, 3000, &pl);
    for (i = 0; i < n; i++) {
        uint32_t o = e[i].obj;
        k = (int)e[i].serial - 711;
        if (k < 0 || k > 3 || e[i].type != 124 || (int)MEM32(o + 0xD4) <= 0) continue;
        for (j = 0; j < 3; j++) {
            static const float from[3] = { 11050, 230, 8500 };
            MEMF(o + 0x88 + 4 * j) = from[j] + f[j] * (95 * t + slot[k][2]) + r[j] * slot[k][0] + (j == 1 ? slot[k][1] + 2 * sinf(1.1f * t + 1.7f * k) : 0);
            MEMF(o + 0x64 + 4 * j) = r[j]; MEMF(o + 0x70 + 4 * j) = u[j]; MEMF(o + 0x7C + 4 * j) = f[j];
        }
    }
}

/* Ground Assault: the Rebel soldiers come from another build, and this one's
 * laser bolts go through them. Each bolt of the player's is followed here
 * along its way: it strikes a soldier it passes within two or three units of,
 * or, where it meets the ground, whoever stands nearby. The walker also treads
 * on those it walks over.
 * sub_001EF8B0(edx = where from: axes left, up, forward, then position;
 * owner's id, ...) lets a bolt off. */
#define FOOT_BOLTS 24
#define FOOT_REACH 240.0f
static struct { float p[3], f[3], gone; } foot[FOOT_BOLTS]; static int foot_i;
extern void sub_001EF8B0_orig(void);
void sub_001EF8B0(void)
{
    if (M.id == 1 && g_ecx > 0x10000) {         /* what a bolt of this sort is made of: for air_shot() */
        uint32_t id = MEM32(g_esp + 4); int who = ds_player_body > 0x10000 && id == MEM32(ds_player_body + 4) ? 0 : 1, i, t = -1;
        static ds_ent_t e[3000]; extern void sub_000B2710(void); uint32_t own = ds_call(sub_000B2710, id, 0, 0, 0);
        if (own > 0x10000 && ALLY(own) && g_edx > 0x10000) for (i = 0; i < 3; i++) MEMF(g_edx + 0x24 + 4 * i) = MEMF(own + 0x88 + 4 * i) + (MEMF(g_edx + 0x24 + 4 * i) - MEMF(own + 0x88 + 4 * i)) * ALLY_SCALE;      /* from its guns, drawn smaller */
        if (!air_def[who] || getenv("DS_BOLTLOG")) {
            int n = ds_objects(e, 3000, 0);
            for (i = 0; i < n; i++) if (MEM32(e[i].obj + 4) == id) t = e[i].type;
            if (getenv("DS_BOLTLOG")) { fprintf(stderr, "[BOLT] owner type %d, sort %08X:", t, g_ecx); for (i = 0; i < 7; i++) fprintf(stderr, " %08X", MEM32(g_ecx + 4 * i)); fprintf(stderr, " args"); for (i = 0; i < 6; i++) fprintf(stderr, " %08X", MEM32(g_esp + 4 + 4 * i)); fprintf(stderr, "\n"); }
            if (!air_def[who] && (who == 0 || t == 80 || t == 68)) { air_def[who] = g_ecx; for (i = 0; i < 6; i++) air_arg[who][i] = MEM32(g_esp + 4 + 4 * i); }
        }
    }
    if (M.id == 1 && ds_player_body > 0x10000 && MEM32(g_esp + 4) == MEM32(ds_player_body + 4) && g_edx > 0x10000) {
        int k;
        for (k = 0; k < 3; k++) { foot[foot_i].f[k] = MEMF(g_edx + 0x18 + 4 * k); foot[foot_i].p[k] = MEMF(g_edx + 0x24 + 4 * k); }
        foot[foot_i].gone = 0.01f;
        foot_i = (foot_i + 1) % FOOT_BOLTS;
    }
    sub_001EF8B0_orig();
}

/* Ground Assault: the game puts a new walker where the first one started, at
 * the gate. Here it starts where the last objective was met. The player
 * manager (0x9EB95C) keeps that place at +0x68. */
static void street_paths(void)
{
    /* The other walkers' way, a little to either side of the middle of the street. */
    static const float side[2] = { -6, 6 }; int w, k, i;
    for (w = 0; w < 2; w++) {
        const int N = 23; uint32_t rec = path_find(699 + w, N); double P[23][3], len = 0, d, a;
        if (!rec) continue;
        for (i = 1; i < STREET; i++) len += hypot(street[i][0] - street[i - 1][0], street[i][1] - street[i - 1][1]);
        for (k = 0; k < N; k++) {
            d = len * (k - 1) / (N - 3); if (d < 0) d = 0;
            for (i = 1; i < STREET - 1 && d > (a = hypot(street[i][0] - street[i - 1][0], street[i][1] - street[i - 1][1])); i++) d -= a;
            a = hypot(street[i][0] - street[i - 1][0], street[i][1] - street[i - 1][1]);
            {   double ux = (street[i][0] - street[i - 1][0]) / a, uz = (street[i][1] - street[i - 1][1]) / a, off = k < 2 ? (side[w] < 0 ? -LAND_APART : LAND_APART) : side[w];     /* out of its box */
                P[k][0] = street[i - 1][0] + ux * d + uz * off; P[k][2] = street[i - 1][1] + uz * d - ux * off; }
            if (k < 2) { P[k][0] = LAND_X + (side[w] < 0 ? -LAND_APART : LAND_APART); P[k][2] = LAND_Z + 4 - 3 + (k ? 16 : -2); }       /* from the floor of the box, out of its door */
            P[k][1] = ds_ground_under((float)P[k][0], (float)P[k][2]); if (P[k][1] < -1000) P[k][1] = -245;
        }
        path_write(rec, P, N);
    }
}
static void walker_start(void)
{
    static const float at[4][2] = { { 0, 0 }, { 11462, 5735 }, { 11802, 6790 }, { 11802, 6790 } };
    static int done; uint32_t pm = MEM32(0x9EB95C); float x, z, y;
    if (M.id != 1 || M.phase < 1 || M.phase > 3) { done = 0; return; }
    if (done == M.phase || pm < 0x10000) return;
    done = M.phase;
    x = MEMF(pm + 0x68); y = MEMF(pm + 0x6C); z = MEMF(pm + 0x70);
    if (x < 11000 || x > 12300 || z < 5000 || z > 7300) { CLOG("no start at +0x68: %.0f %.0f %.0f", x, y, z); return; }
    MEMF(pm + 0x6C) = y + ds_ground_under(at[M.phase][0], at[M.phase][1]) - ds_ground_under(x, z);
    MEMF(pm + 0x68) = at[M.phase][0]; MEMF(pm + 0x70) = at[M.phase][1];
    CLOG("a lost walker would come back at %.0f %.0f %.0f (was %.0f %.0f %.0f)", MEMF(pm + 0x68), MEMF(pm + 0x6C), MEMF(pm + 0x70), x, y, z);
}

static void foot_tick(float now)
{
    static ds_ent_t e[3000]; static float last; uint32_t pl = 0; float dt = now - last; int i, k, n, any = 0;
    if (M.id != 1) return;
    if (dt < 0 || dt > 0.5f) { last = now; return; }
    if (dt < 0.03f) return;
    last = now;
    n = ds_objects(e, 3000, &pl);
    if (!pl || M.cut) return;
    {   static int said; const char *q = said ? 0 : getenv("DS_TYPELOG");        /* DS_TYPELOG=type: the first three objects of it */
        if (q && now > 6) { int c = 0, t = atoi(q); said = 1;
            for (i = 0; i < n; i++) if ((int)e[i].type == t && c++ < 3) { uint32_t o = e[i].obj;
                CLOG("type %d serial %u object %08X class %08X at %.1f %.1f %.1f, ground %.1f, flags %08X, groups %08X", t, e[i].serial, o, MEM32(o), MEMF(o + 0x88), MEMF(o + 0x8C), MEMF(o + 0x90),
                     ds_ground_under(MEMF(o + 0x88), MEMF(o + 0x90)), MEM32(o + 0x13C), MEM32(o + 0x50)); } } }
    for (i = 0; i < n; i++) any += e[i].type == 142 && e[i].handler != 0;
    if (!any) { for (k = 0; k < FOOT_BOLTS; k++) foot[k].gone = 0; return; }
    for (k = 0; k < FOOT_BOLTS; k++) if (foot[k].gone > 0) {
        float a = foot[k].gone, b = a + 900.0f * dt, t, q[3], burst = 0; int hit = 0;
        for (t = a; t < b && !hit; t += 3) {
            int c;
            for (c = 0; c < 3; c++) q[c] = foot[k].p[c] + foot[k].f[c] * t;
            if (q[1] <= ds_ground_under(q[0], q[2]) + 0.3f) burst = 7;
            for (i = 0; i < n; i++) if (e[i].type == 142 && e[i].handler && (int)MEM32(e[i].obj + 0xD4) > 0 && !(MEM32(e[i].obj + 0x13C) & 0x400000u)) {
                float x = MEMF(e[i].obj + 0x88) - q[0], y = q[1] - MEMF(e[i].obj + 0x8C), z = MEMF(e[i].obj + 0x90) - q[2], r = burst > 0 ? burst : 2.5f;
                if (x * x + z * z > r * r || y < -4 || y > 5) continue;
                ds_hit(e[i].handler, MEM32(pl + 4), MEM32(pl + 0xD0), 1, 100);
                hit = 1;
                if (burst <= 0) break;
            }
            if (burst > 0) hit = 1;
        }
        foot[k].gone = hit || b > FOOT_REACH ? 0 : b;
    }
    for (i = 0; i < n; i++) if (e[i].type == 142 && e[i].handler && (int)MEM32(e[i].obj + 0xD4) > 0 && !(MEM32(e[i].obj + 0x13C) & 0x400000u)) {
        float x = MEMF(e[i].obj + 0x88) - MEMF(pl + 0x88), z = MEMF(e[i].obj + 0x90) - MEMF(pl + 0x90);
        if (x * x + z * z < 3.0f * 3.0f) ds_hit(e[i].handler, MEM32(pl + 4), MEM32(pl + 0xD0), 6, 100);
    }
}

/* A corvette shot down took one of its two turrets along and left the other
 * hanging in the air, still there to be hit. It goes the same way now. */
static void guns_tick(float now)
{
    static ds_ent_t e[3000]; static float next; int i, k, n;
    if (now < next && next - now < 1) return;
    next = now + 0.25f;
    n = ds_objects(e, 3000, 0);
    for (k = 0; k < gun_n; k++) {
        uint32_t o = guns[k].obj, h = guns[k].handler, s = guns[k].serial;
        for (i = 0; i < n; i++) if (e[i].type == 116 && e[i].serial == s && (int)MEM32(e[i].obj + 0xD4) > 0 && !(MEM32(e[i].obj + 0x13C) & 0x400000u)) break;
        if (i < n || h < 0x10000 || (int)MEM32(o + 0xD4) <= 0) continue;
        guns_free = 1; ds_hit(h, 0xFFFFFFFFu, 0, 0, 100000); guns_free = 0;
        CLOG("corvette %u is gone, its turret goes too: %d hit points left", s, (int)MEM32(o + 0xD4));
        break;                                  /* the list has changed */
    }
}

/* The escort flies beside the corvettes, two X-wings to each, until the
 * player comes near or shoots at them, or their corvette is gone; the first
 * pair goes to meet the player soon after the start. Until then their place is
 * written over whatever the game's pilot wants (it is told to hunt). */
static struct { int freed[ESCORTS], hp[ESCORTS], told, high; float since; } W;
static void escort_tick(float now)
{
    static ds_ent_t e[3000]; uint32_t pl = 0, ship[3] = {0}; int i, n, k, j, any = 0;
    if (M.id != 0 || M.phase != 2) { memset(&W, 0, sizeof W); return; }
    for (i = 0; i < ESCORTS; i++) any |= !W.freed[i];
    if (!any) return;
    if (!W.since) W.since = now;
    if (M.cut) W.since += now > M.t_prev && now - M.t_prev < 0.5f ? now - M.t_prev : 0;
    n = ds_objects(e, 3000, &pl);
    for (i = 0; i < n; i++) if (e[i].serial >= 715 && e[i].serial <= 717 && (int)MEM32(e[i].obj + 0xD4) > 0) ship[e[i].serial - 715] = e[i].obj;
    for (i = 0; i < n; i++) {
        uint32_t o = e[i].obj, c; float d = 0, side, back, up;
        k = (int)e[i].serial - ESCORT_FIRST;
        if (k < 0 || k >= ESCORTS || W.freed[k] || e[i].type != 124) continue;
        c = ship[k / 2];
        if (!W.hp[k]) W.hp[k] = (int)MEM32(o + 0xD4);
        if (pl && c) for (j = 0; j < 3; j++) d += (MEMF(pl + 0x88 + 4 * j) - MEMF(c + 0x88 + 4 * j)) * (MEMF(pl + 0x88 + 4 * j) - MEMF(c + 0x88 + 4 * j));
        if (!M.cut && (!c || (int)MEM32(o + 0xD4) < W.hp[k] || (int)MEM32(c + 0xD4) < (int)MEM32(c + 0xD8) || (pl && d < 650.0f * 650.0f) || (k < 2 && now - W.since > 7))) {
            W.freed[k] = W.freed[k ^ 1] = 1;
            CLOG("escort %d and its wingman break off at %.1f s, %.0f from the player", k, now, sqrtf(d));
            if (!W.told) { W.told = 1; radio("The escort is breaking formation. The corvettes are exposed.", now); }
            continue;
        }
        if (!c) continue;
        side = k & 1 ? -62.0f : 62.0f; back = k & 1 ? -18.0f : 12.0f; up = 16.0f + 3 * sinf(now * 0.9f + k);
        for (j = 0; j < 3; j++) {
            MEMF(o + 0x88 + 4 * j) = MEMF(c + 0x88 + 4 * j) + side * MEMF(c + 0x64 + 4 * j) + up * MEMF(c + 0x70 + 4 * j) + back * MEMF(c + 0x7C + 4 * j);
            MEMF(o + 0x64 + 4 * j) = MEMF(c + 0x64 + 4 * j); MEMF(o + 0x70 + 4 * j) = MEMF(c + 0x70 + 4 * j); MEMF(o + 0x7C + 4 * j) = MEMF(c + 0x7C + 4 * j);
        }
    }
}

/* Left to themselves the X-wings go for whatever Imperial thing is nearest,
 * down in the valley, and told to hunt the player they are too much for a first
 * mission. In First Strike they are flown from here: round and round above
 * the city, which they never leave, each after the wingman (type 138) nearest to
 * it. The object holds the id of what it fires at (+0x3A0) and of what it flies
 * at (+0x1CC): a wingman, never the player. The game does the firing.
 * The escort, once it has broken formation, does the same round its corvettes
 * instead of the city, and turns on the player when he is near them: one X-wing
 * at a time, for a pass of a few seconds, then a rest. */
#define CITY_X 11350.0f
#define CITY_Z 7250.0f
#define CITY_R 1050.0f
#define PATROL_SPEED 78.0f
#define PATROL_TURN  0.62f                      /* radians a second */
#define GUARD_R 1000.0f                         /* the player this near a corvette is attacked */
#define PASS_TIME 6.0f
#define PASS_REST 4.0f
#define PASS_SPEED 104.0f
#define PASS_TURN 0.85f
static struct { int serial, passes; float until, rest; } guard;
static struct wing { uint32_t o; int serial; float p[3], yaw, pitch, bank, away, goal[2]; } wings[16];
static void patrol_tick(float now)
{
    static ds_ent_t e[3000]; static float prev, said; uint32_t pl = 0, foe[24], bal[8], ship[3] = {0}, near = 0; int i, j, k, n, nf = 0, nb = 0, pick = 0; float dt = now - prev, gd = 1e30f;
    if (M.id != 0 || getenv("DS_NO_HUNT")) return;
    prev = now;
    if (dt <= 0 || dt > 0.5f) return;
    if (M.cut) return;
    n = ds_objects(e, 3000, &pl);
    for (i = 0; i < n; i++) {
        uint32_t o = e[i].obj;
        if (o == pl || !e[i].handler || (int)MEM32(o + 0xD4) <= 0 || (MEM32(o + 0x13C) & 0x400000u)) continue;
        if (e[i].type == 138 && nf < 24) foe[nf++] = o;
        if (e[i].type == 70 && nb < 8) bal[nb++] = o;
        if (e[i].serial >= 715 && e[i].serial <= 717) ship[e[i].serial - 715] = o;
    }
    if (M.phase != 2) memset(&guard, 0, sizeof guard);
    else if (pl) {                              /* whose turn it is to go for the player */
        for (j = 0; j < 3; j++) if (ship[j]) {
            float d = 0; for (k = 0; k < 3; k++) d += (MEMF(pl + 0x88 + 4 * k) - MEMF(ship[j] + 0x88 + 4 * k)) * (MEMF(pl + 0x88 + 4 * k) - MEMF(ship[j] + 0x88 + 4 * k));
            if (d < GUARD_R * GUARD_R) near = 1;
        }
        if (guard.serial && (now > guard.until || !near)) { guard.serial = 0; guard.rest = now + PASS_REST; }
        if (!guard.serial && near && now >= guard.rest) for (i = 0; i < n; i++) {
            uint32_t o = e[i].obj; float d; k = (int)e[i].serial - ESCORT_FIRST;
            if (k < 0 || k >= ESCORTS || !W.freed[k] || e[i].type != 124 || !e[i].handler || (int)MEM32(o + 0xD4) <= 0) continue;
            d = fabsf(MEMF(o + 0x88) - MEMF(pl + 0x88)) + fabsf(MEMF(o + 0x90) - MEMF(pl + 0x90)); if (d < 250) d += 600;
            if (d < gd) { gd = d; pick = (int)e[i].serial; }
        }
        if (pick) { guard.serial = pick; guard.until = now + PASS_TIME; guard.passes++; CLOG("escort %d attacks, pass %d, %.0f away, %.1f s", pick - ESCORT_FIRST, guard.passes, gd, now); }
    }
    for (i = 0; i < n; i++) {
        uint32_t o = e[i].obj, best = 0, c = 0; int att; float cx = CITY_X, cz = CITY_Z, cr = CITY_R; struct wing *w = 0; float gx, gz, gy, dx, dz, d, bd = 1e30f, want, turn, ground, f[3], r[3], u[3], cb, sb;
        k = (int)e[i].serial - ESCORT_FIRST;
        if (e[i].type != 124 || !e[i].handler || (int)MEM32(o + 0xD4) <= 0 || (MEM32(o + 0x13C) & 0x400000u) || (k >= 0 && k < ESCORTS && !W.freed[k])) continue;
        att = guard.serial && guard.serial == (int)e[i].serial;
        if (k >= 0 && k < ESCORTS) for (j = 0; j < 3 && !c; j++) c = ship[(k / 2 + j) % 3];
        if (c) { cx = MEMF(c + 0x88); cz = MEMF(c + 0x90); cr = 800; }
        for (j = 0; j < 16 && !w; j++) if (wings[j].o == o && wings[j].serial == (int)e[i].serial) w = &wings[j];
        if (!w) {
            for (j = 0; j < 16 && !w; j++) if (!wings[j].o || wings[j].serial == (int)e[i].serial) w = &wings[j];
            if (!w) continue;
            memset(w, 0, sizeof *w); w->o = o; w->serial = (int)e[i].serial;
            w->p[0] = 1e9f;
        }
        for (d = 0, j = 0; j < 3; j++) d += fabsf(MEMF(o + 0x88 + 4 * j) - w->p[j]);
        if (d > 150) {                          /* new here, or moved by somebody else: from where it is */
            for (j = 0; j < 3; j++) w->p[j] = MEMF(o + 0x88 + 4 * j);
            w->yaw = atan2f(MEMF(o + 0x7C), MEMF(o + 0x84)); w->pitch = asinf(fmaxf(-0.5f, fminf(0.5f, MEMF(o + 0x80)))); w->bank = 0;
        }
        for (j = 0; j < nf; j++) {              /* the nearest wingman; each X-wing leans to another of them */
            dx = MEMF(foe[j] + 0x88) - w->p[0]; dz = MEMF(foe[j] + 0x90) - w->p[2]; d = sqrtf(dx * dx + dz * dz) + 260.0f * ((j + e[i].serial) % 3);
            if (d < bd) { bd = d; best = foe[j]; }
        }
        if (att) { best = pl; w->away = 0; cr = 1500; }
        MEM32(o + 0x1CC) = MEM32(o + 0x3A0) = best ? MEM32(best + 4) : 0;
        if (w->away > 0) w->away -= dt;
        gx = w->goal[0]; gz = w->goal[1]; gy = c ? MEMF(c + 0x8C) + 30.0f + 25.0f * (k % 3) : 215.0f + 28.0f * (e[i].serial % 5);
        if (best && w->away <= 0) {
            gx = MEMF(best + 0x88); gz = MEMF(best + 0x90); gy = MEMF(best + 0x8C);
            dx = gx - w->p[0]; dz = gz - w->p[2]; d = sqrtf(dx * dx + dz * dz);
            if (d < 170) {                      /* past it: away over the city, then round again */
                float a = w->yaw + 0.7f * (e[i].serial & 1 ? 1 : -1);
                w->away = 5.0f + e[i].serial % 4; w->goal[0] = w->p[0] + 700 * sinf(a); w->goal[1] = w->p[2] + 700 * cosf(a);
                gx = w->goal[0]; gz = w->goal[1];
                if (att) guard.until = 0;
            }
        } else if (!best && w->away <= 0) {
            float a = 2.399963f * (e[i].serial + (int)(now / 6));
            w->away = 6; gx = w->goal[0] = cx + (cr - 350) * sinf(a); gz = w->goal[1] = cz + (cr - 350) * cosf(a);
        }
        dx = gx - cx; dz = gz - cz; d = sqrtf(dx * dx + dz * dz);       /* the edge of the city, or of the convoy's guard */
        if (d > cr - 250) { gx = cx + dx * (cr - 250) / d; gz = cz + dz * (cr - 250) / d; }
        dx = w->p[0] - cx; dz = w->p[2] - cz; d = sqrtf(dx * dx + dz * dz);
        if (d > cr - 120) { gx = cx; gz = cz; }
        want = atan2f(gx - w->p[0], gz - w->p[2]) - w->yaw;
        while (want > 3.14159f) want -= 6.28319f;
        while (want < -3.14159f) want += 6.28319f;
        turn = fmaxf(-1.0f, fminf(1.0f, want * 1.6f));
        for (j = 0; j < nb; j++) {              /* round the balloons */
            float ahead, side; dx = MEMF(bal[j] + 0x88) - w->p[0]; dz = MEMF(bal[j] + 0x90) - w->p[2];
            ahead = dx * sinf(w->yaw) + dz * cosf(w->yaw); side = dx * cosf(w->yaw) - dz * sinf(w->yaw);
            if (ahead > -60 && ahead < 420 && fabsf(side) < 190) turn = side > 0 ? -1.0f : 1.0f;
        }
        w->bank += (turn * 0.95f - w->bank) * fminf(1.0f, 2.2f * dt);
        w->yaw += w->bank / 0.95f * (att ? PASS_TURN : PATROL_TURN) * dt;
        ground = ds_ground_under(w->p[0], w->p[2]); if (ground < 0) ground = 0;
        gy = fmaxf(ground + 165, c ? gy : fminf(ground + 330, gy));
        want = fmaxf(-0.30f, fminf(0.35f, (gy - w->p[1]) / 260.0f));
        w->pitch += (want - w->pitch) * fminf(1.0f, 1.3f * dt);
        f[0] = sinf(w->yaw) * cosf(w->pitch); f[1] = sinf(w->pitch); f[2] = cosf(w->yaw) * cosf(w->pitch);
        r[0] = cosf(w->yaw); r[1] = 0; r[2] = -sinf(w->yaw);
        u[0] = f[1] * r[2] - f[2] * r[1]; u[1] = f[2] * r[0] - f[0] * r[2]; u[2] = f[0] * r[1] - f[1] * r[0];
        cb = cosf(w->bank); sb = sinf(w->bank);
        for (j = 0; j < 3; j++) {
            w->p[j] += f[j] * (att ? PASS_SPEED : PATROL_SPEED) * dt;
            MEMF(o + 0x88 + 4 * j) = w->p[j]; MEMF(o + 0x7C + 4 * j) = f[j];
            MEMF(o + 0x64 + 4 * j) = r[j] * cb - u[j] * sb; MEMF(o + 0x70 + 4 * j) = u[j] * cb + r[j] * sb;
        }
        if (getenv("DS_AILOG") && now > said + 2) CLOG("patrol %u: %.0f %.0f %.0f, %.0f from the centre, wingman at %.0f", e[i].serial, w->p[0], w->p[1], w->p[2], sqrtf((w->p[0] - CITY_X) * (w->p[0] - CITY_X) + (w->p[2] - CITY_Z) * (w->p[2] - CITY_Z)), bd);
    }
    if (now > said + 2 || said > now) said = now;
}

/* The combat area. The prototype has it all, never switched on in its data: a box
 * round the level (the player manager's +0x410C to +0x4138, an inner and an
 * outer one) and a cutscene of the craft turning back when it is crossed
 * (craftTurnback). First Strike gives it a box: the city, the start south
 * of it, and the corvettes' climb to the north. The inner box's top is
 * a soft ceiling: the craft levels out there. DS_ZONE="x0,z0,x1,z1,top". */
static void zone_tick(float now)
{
    static float b[5] = { 7300, 2300, 15700, 11900, 2300 }, quiet; static int read; uint32_t pm = MEM32(0x9EB95C), pl = ds_player_craft(); int k; float x, y, z;
    if (M.id != 0 || pm < 0x10000) return;
    if (!read) { const char *e = getenv("DS_ZONE"); read = 1; if (e) sscanf(e, "%f,%f,%f,%f,%f", b, b + 1, b + 2, b + 3, b + 4); }
    for (k = 0; k < 2; k++) {
        float m = k ? 0 : 300; uint32_t a = pm + (k ? 0x4124 : 0x410C);
        MEMF(a) = b[0] + m; MEMF(a + 4) = -5000 + m; MEMF(a + 8) = b[1] + m;
        MEMF(a + 12) = b[2] - m; MEMF(a + 16) = b[4] - m; MEMF(a + 20) = b[3] - m;
    }
    if (!pl || M.cut) return;
    x = MEMF(pl + 0x88); y = MEMF(pl + 0x8C); z = MEMF(pl + 0x90);
    if (quiet > now + 60) quiet = 0;
    if ((x < b[0] || x > b[2] || z < b[1] || z > b[3]) && now >= quiet) {
        quiet = now + 12; CLOG("leaving the combat area at %.0f %.0f %.0f, %.1f s", x, y, z, now);
        radio("You are leaving the combat area. Get back in the fight.", now);
    }
}

/* The convoy is lost as soon as one corvette is this high. The seconds the
 * first of them still needs, by its path; below 0 = out of reach; 1e9 = none. */
static float orbit(void) { static float o; if (!o) { const char *e = getenv("DS_ORBIT"); o = e ? (float)atof(e) : 1150.0f; } return o; }
#define ORBIT orbit()
static float convoy_left(void)
{
    static const float up[3] = { 24 * 0.2607f, 22 * 0.2961f, 23 * 0.2334f };     /* speed x climb, as in pk_first_strike and convoy_paths() */
    static ds_ent_t e[3000]; int i, n = ds_objects(e, 3000, 0); float t = 1e9f;
    for (i = 0; i < n; i++) if (e[i].type == CONVOY && e[i].serial >= 715 && e[i].serial <= 717 && (int)MEM32(e[i].obj + 0xD4) > 0 && !(MEM32(e[i].obj + 0x13C) & 0x400000u))
        t = fminf(t, (ORBIT - MEMF(e[i].obj + 0x8C)) / up[e[i].serial - 715]);
    return t;
}

/* X-wings can fly into the ground: a phase that asks for more of them than
 * are left, with none still to come, would never end. */
static int none_left(const ds_mission_t *m, const ds_phase_t *p, float now)
{
    static ds_ent_t e[3000]; static float next, since; int i, n;
    if (M.id != 0 || p->kind != K_TYPE_PLAYER || p->type != 124) return 0;
    if (now < next && next - now < 2) return 0;
    next = now + 1;
    n = ds_objects(e, 3000, 0);
    for (i = 0; i < n; i++) if ((int)e[i].type == p->type && (int)MEM32(e[i].obj + 0xD4) > 0 && !(MEM32(e[i].obj + 0x13C) & 0x400000u)) { since = now; return 0; }
    if (since > now || since < M.t_phase) since = M.t_phase > now ? now : M.t_phase;
    (void)m;
    return now - since > 4;
}

static void clear_card(void) { int i; for (i = DS_LINE_TITLE; i <= DS_LINE_MEDAL; i++) line(i, ""); }

extern void ds_gameover_open(int mission);
extern void ds_victory_open(int mission, float t, int kills, int shots, int hits, int lost, int prestige, int medal);
static void results(int won, const char *why, float now)
{
    const ds_mission_t *m = &missions[M.id];
    uint32_t st = STATS(); char b[64]; int row = 0, medal = 0;
    unsigned shots = MEM32(st + 4) + MEM32(st + 8), hits = MEM32(st + 0x10), kills = M.kills, lost = MEM32(st + 0x24);
    float t = MEMF(st + 0x28) - M.cut_total;
    static const char *const medals[4] = { "NO MEDAL", "BRONZE MEDAL", "SILVER MEDAL", "GOLD MEDAL" };
    static const unsigned char tint[4][3] = { {255, 255, 255}, {214, 140, 82}, {208, 214, 224}, {255, 208, 64} };
    clear_card(); M.t_card = 0;
    line(DS_LINE_CLOCK, "");
    if (!won) goto end;                         /* the Game Over screen says it all */
    line(DS_LINE_TITLE, won ? "MISSION COMPLETE" : "MISSION FAILED");
    line(DS_LINE_SUB, won ? m->title : why);
#define ROW(label, ...) do { line(DS_LINE_LABEL + row, label); sprintf(b, __VA_ARGS__); line(DS_LINE_VALUE + row, b); row++; } while (0)
    ROW("Completion Time", "%d:%02d", (int)t / 60, (int)t % 60);
    ROW("Enemies Destroyed", "%u", kills);
    if (shots) ROW("Accuracy", "%u%%", hits >= shots ? 100u : hits * 100u / shots); else ROW("Accuracy", "-");
    ROW("Lives Lost", "%u", lost);
    ROW("Prestige", "%d", (int)MEM32(PROFILE + 4));
#undef ROW
    if (won) {
        if (t <= m->t_gold && (int)kills >= m->k_gold && lost == 0) medal = 3;
        else if (t <= m->t_silver && (int)kills >= m->k_silver && lost <= 1) medal = 2;
        else if (t <= m->t_bronze && (int)kills >= m->k_bronze) medal = 1;
        line(DS_LINE_MEDAL, medals[medal]);
        ds_line_colour(DS_LINE_MEDAL, tint[medal][0], tint[medal][1], tint[medal][2]);
    }
    if (won) {                                  /* the figures have a screen of their own, which follows: ds_gameover.c */
        record_save(M.id, medal, t);
        clear_card();
        M.r_t = t; M.r_kills = (int)kills; M.r_shots = (int)shots; M.r_hits = (int)hits; M.r_lost = (int)lost;
        M.r_prestige = (int)MEM32(PROFILE + 4); M.r_medal = medal;
    }
end:
    M.state = won ? S_WON : S_LOST;
    M.t_over = now + 2.5f;
    fprintf(stderr, "[CAMPAIGN] %s: %s%s%s | time %d:%02d, enemies %u, shots %u, hits %u, lives lost %u, prestige %d%s%s\n", m->title, won ? "MISSION COMPLETE" : "MISSION FAILED",
            won ? "" : ", ", won ? "" : why, (int)t / 60, (int)t % 60, kills, shots, hits, lost, (int)MEM32(PROFILE + 4), won ? ", " : "", won ? medals[medal] : "");
    fflush(stderr);
}

static void frame(void)
{
    const ds_mission_t *m; const ds_phase_t *p; uint32_t st = STATS(); float now; int left;
    frame_no++;
    if (st < 0x10000) return;
    now = MEMF(st + 0x28);
    test_tick(now);
    if (M.id < 0 || M.state == S_OFF) return;
    m = &missions[M.id];
    ds_voice_beat();
    ds_sound_clock();
    radio_tick(now);
    if (M.t_radio > 0 && now >= M.t_radio) { line(DS_LINE_RADIO, ""); line(DS_LINE_RADIO2, ""); M.t_radio = 0; }
    if (M.t_card > 0 && now >= M.t_card) { clear_card(); M.t_card = 0; }
    switch (M.state) {
    case S_WAIT:
        if (!ds_player_craft() && now < 1.0f) return;
        line(DS_LINE_TITLE, m->title); line(DS_LINE_SUB, m->brief);
        M.t_card = now + 7.0f;
        M.state = S_RUN; M.t_next = 0; M.cut = 0; M.cut_total = 0;
        phase_begin(0, now);
        if (ds_cut_active) { ds_cut_active = 0; MEM8(HUD_OFF) = 0; }
        cut_begin(1, now);
        return;
    case S_WON:
    case S_LOST:
        if (now < M.t_over + (M.state == S_WON ? 12.0f : 6.0f) && (said_n || now < said_until)) return;     /* the last words first */
        if (now >= M.t_over) {
            M.t_over = now + 3600.0f;           /* once */
            ds_game_music_end();
            if (M.state == S_LOST) ds_gameover_open(M.id);      /* then the mission again */
            else ds_victory_open(M.id, M.r_t, M.r_kills, M.r_shots, M.r_hits, M.r_lost, M.r_prestige, M.r_medal);       /* then the next one */
        }
        return;
    case S_RUN:
        break;
    default:
        return;
    }
    p = &m->ph[M.phase];
    stage_tick(m, now);
    zone_tick(now);
    guns_tick(now);
    /* Ground Assault, first shot of the opening scene: the Star Destroyer is seen from below, its hangar is open
     * and the model has no inside. Since the far side of a surface is left out (trial 63, for First Strike's
     * balloons) the sky showed through the hull: for that shot the renderer draws that side too, in shadow. */
    { extern int g_nvgl_inside; g_nvgl_inside = M.id == 1 && M.cut && !M.cut_shot; }
    foot_tick(now);
    walker_start();
    patrol_tick(now);
    flight_tick(now);
    landing_tick(now);
    air_tick(now);
    infantry_tick(now);
    escort_tick(now);
    radar_tick(now);
    tgt_test(now);
    if (M.cut) {
        int end = M.cut == 2;
        if (!cut_tick(now) && end) results(1, "", now);
        M.t_prev = now;
        return;
    }
    if (M.t_next > 0) {                         /* an objective has just been met: a moment to see it */
        if (now < M.t_next) return;
        M.t_next = 0;
        if (M.phase + 1 < m->nph) { phase_begin(M.phase + 1, now); cut_begin(1, now); }
        else { cut_begin(2, now); if (!M.cut) results(1, "", now); }
        return;
    }
    if (m->player_hp > 0 && now >= M.t_hp) {    /* the craft's own hit points replaced, once per craft */
        static ds_ent_t e[3000]; uint32_t pl = 0;
        M.t_hp = now + 0.5f;
        ds_objects(e, 3000, &pl);
        if (pl && (int)MEM32(pl + 0xD8) != m->player_hp) {
            CLOG("player craft: %d hit points instead of %d", m->player_hp, (int)MEM32(pl + 0xD8));
            MEM32(pl + 0xD8) = (uint32_t)m->player_hp; MEM32(pl + 0xD4) = (uint32_t)m->player_hp;
            if (getenv("DS_HPLOG")) { fprintf(stderr, "[HPADDR] %p object %08X\n", (void *)XBOX_PTR(pl + 0xD4), pl); fflush(stderr); }
        }
    }
    if (M.out_of_lives) { results(0, "All craft lost", now); return; }
    if (M.protect_lost) { radio(p->lost, now); results(0, p->lost ? p->lost : "Objective lost", now); return; }
    follow_tick(p, now);
    if (p->kind == K_WAIT && p->radius > 0 && ds_player0) {
        float cx, cz, dx, dz;
        phase_point(p, &cx, &cz);
        dx = cx - MEMF(ds_player0 + 0x260); dz = cz - MEMF(ds_player0 + 0x268);
        M.inside = dx * dx + dz * dz <= p->radius * p->radius;
        if (M.inside && now > M.t_prev && now - M.t_prev < 0.5f) M.held += now - M.t_prev;
    }
    M.t_prev = now;
    left = phase_left(p, now);
    if (left > 0 && none_left(m, p, now)) { CLOG("none left to shoot down"); left = 0; }
    if (p->limit > 0) {
        float rem = p->limit - (now - M.t_phase); char b[32];
        if (M.id == 0 && p->type == CONVOY) {      /* what counts is how high they are */
            float c = convoy_left(); if (c < 1e8f) rem = c;
            if (rem < 30 && rem > 0 && !W.high) { W.high = 1; radio("They are almost out of reach. Bring them down now.", now); }
            if (rem < 0 && left > 0) CLOG("a corvette has reached %.0f", ORBIT);
        }
        if (rem <= 0 && left > 0) { said_n = 0; radio(p->late, now); results(0, p->late ? p->late : "Out of time", now); return; }
        sprintf(b, "%d:%02d", (int)rem / 60, (int)rem % 60);
        line(DS_LINE_CLOCK, M.id == 0 ? "" : b);        /* First Strike: the radio warns, no clock */
    } else if (p->kind == K_WAIT && (p->radius <= 0 || M.inside)) {
        char b[32]; int rem = left;
        sprintf(b, "%d:%02d", rem / 60, rem % 60);
        line(DS_LINE_CLOCK, b);
    } else if ((p->kind == K_REACH || p->kind == K_WAIT) && ds_player0) {
        if (now >= M.t_nav) {                   /* a bearing to the point, refreshed twice a second */
            static float px, pz; float x = MEMF(ds_player0 + 0x260), z = MEMF(ds_player0 + 0x268);
            float cx, cz, dx, dz, d, fx = x - px, fz = z - pz, fl = sqrtf(fx * fx + fz * fz);
            char b[48]; const char *dir = "";
            phase_point(p, &cx, &cz);
            dx = cx - x; dz = cz - z; d = sqrtf(dx * dx + dz * dz);
            static float hx, hz;                /* last heading that came from real movement */
            if (fl > 0.05f) { hx = fx / fl; hz = fz / fl; }
            if (hx != 0 || hz != 0) {
                float ahead = (dx * hx + dz * hz) / (d > 1 ? d : 1), side = (dx * hz - dz * hx) / (d > 1 ? d : 1);
                dir = ahead > 0.85f ? "AHEAD" : ahead < -0.5f ? "BEHIND" : side > 0 ? "LEFT" : "RIGHT";
            }
            sprintf(b, "%s %d M %s", p->follow ? "TARGET" : "NAV POINT", (int)d, dir);
            line(DS_LINE_CLOCK, b);
            px = x; pz = z; M.t_nav = now + 0.5f;
        }
    } else line(DS_LINE_CLOCK, "");
    if (left != M.last_left && left > 0 && p->progress && (p->kind == K_TYPE || p->kind == K_TYPE_PLAYER || p->kind == K_SERIALS || p->kind == K_GROUP)) {
        char b[160];
        if (strchr(p->progress, '|')) progress_pick(p->progress, left, b, sizeof b);
        else snprintf(b, sizeof b, p->progress, left);
        if (b[0]) radio_put(b, 1, now);
    }
    M.last_left = left;
    if (left > 0) return;
    CLOG("phase %d done at %.1f s", M.phase + 1, now);
    said_n = 0;                                 /* what was still waiting to be said is about this phase */
    MEM32(PROFILE + 4) = MEM32(PROFILE + 4) + 500;
    line(DS_LINE_CLOCK, "");
    if (M.phase + 1 < m->nph) {
        radio(p->done, now);
        if (m->ph[M.phase + 1].goal) M.t_next = now + 2.2f;
        else phase_begin(M.phase + 1, now);
    } else {
        radio(p->done, now);
        MEM32(PROFILE + 4) = MEM32(PROFILE + 4) + 1000;
        M.t_next = now + 2.2f;
    }
}


/* ---- the pause menu's objectives -------------------------------------------
 * uiGamePause.cpp lists a level's objectives above PAUSED: up to 15 lines,
 * each with a bullet, or with a tick and another colour once it is met
 * (bit masks at 0x9ED7FC, met, and 0x9ED800, not shown; sub_002EBFA0 sets
 * them for the level scripts). sub_002EC030(level id) builds the lines each
 * time the menu opens, from the game's table of texts: the keys
 * "PauseMenu/Objectives/<id>/<n>", n from 1 until a key is missing. The
 * prototype's levels have no entry there, so the menu falls back on "l01",
 * Rogue Squadron's Death Star attack: "Destroy all Deflection Towers."
 *
 * In a mission the lines are the mission's own. The game's builder runs as it
 * is, with its layout, its font and its bullets; the two things it asks for
 * are answered here: whether line n exists (the key lookup, sub_000BE380) and
 * what it says (the text handed to the line, sub_0006DAA0). */
extern void sub_002EC030_orig(void);    /* builds the lines (stack: level id; ret 4) */
extern void sub_000BE380_orig(void);    /* textData.cpp: ecx = key, returns its index, negative when there is none */
extern void sub_0006DAA0_orig(void);    /* tText: set the text (stack: UTF-16 string; ret 4) */
#define OBJ_MET     0x9ED7FCu
#define OBJ_HIDDEN  0x9ED800u
#define TEXT_BUFFER 0x6F7D78u           /* where the game itself converts a line's text, 0x200 characters */

static int obj_build, obj_line, obj_n;  /* inside the builder; the line whose key was just found (from 1); how many there are */
static const char *obj_text[15];

void sub_002EC030(void)
{
    if (ds_campaign_on() && M.id >= 0 && M.state != S_OFF) {
        const ds_mission_t *m = &missions[M.id]; int i, current = 0; uint32_t met;
        obj_n = 0;
        for (i = 0; i < m->nph; i++) {
            if (m->ph[i].goal && obj_n < 15) obj_text[obj_n++] = m->ph[i].goal;
            if (i == M.phase) current = obj_n - 1;      /* the objective the phase under way belongs to */
        }
        if (M.state == S_WON) met = (1u << obj_n) - 1;
        else if (M.state == S_WAIT || current < 0) met = 0;
        else met = (1u << current) - 1;
        ds_lines_hide();                /* the radio line and the clock would lie across the menu */
        MEM32(OBJ_HIDDEN) = 0;
        MEM32(OBJ_MET) = met;
        CLOG("pause menu: %d objectives, %d met", obj_n, M.state == S_WON ? obj_n : M.state == S_WAIT ? 0 : current);
        obj_build = 1; obj_line = 0;
        sub_002EC030_orig();
        obj_build = 0; obj_line = 0;
        return;
    }
    sub_002EC030_orig();
}

void sub_000BE380(void)
{
    static const char prefix[] = "PauseMenu/Objectives/", stand_in[] = "PauseMenu/Objectives/l01/1";
    if (obj_build) {
        uint32_t key = g_ecx; int i, n = 0, last = -1;
        for (i = 0; prefix[i] && MEM8(key + i) == (uint8_t)prefix[i]; i++) ;
        if (!prefix[i]) {
            for (; i < 120 && MEM8(key + i); i++) if (MEM8(key + i) == '/') last = i;
            if (last > 0) for (i = last + 1; MEM8(key + i) >= '0' && MEM8(key + i) <= '9'; i++) n = n * 10 + (MEM8(key + i) - '0');
            obj_line = 0;
            if (n < 1 || n > obj_n) { g_eax = 0xFFFFFFFFu; g_esp += 4; return; }      /* no such line: the list ends here */
            /* A line the table does have, for its font and its settings; the text is replaced below. */
            for (i = 0; stand_in[i]; i++) MEM8(key + i) = (uint8_t)stand_in[i];
            MEM8(key + i) = 0;
            sub_000BE380_orig();
            if ((int32_t)g_eax >= 0) obj_line = n;
            return;
        }
    }
    sub_000BE380_orig();
}

void sub_0006DAA0(void)
{
    if (obj_build && obj_line >= 1 && obj_line <= obj_n) {
        const char *s = obj_text[obj_line - 1]; int i;
        for (i = 0; s[i] && i < 0x1FF; i++) MEM16(TEXT_BUFFER + 2 * i) = (uint8_t)s[i];
        MEM16(TEXT_BUFFER + 2 * i) = 0;
        MEM32(g_esp + 4) = TEXT_BUFFER;
        obj_line = 0;                   /* once: the builder sets other texts after the lines */
    }
    sub_0006DAA0_orig();
}
