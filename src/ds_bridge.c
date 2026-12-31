/* The Imperial bridge: where START chooses a mission (an addition).
 *
 * The prototype's executable holds a mission selection on the bridge of a
 * Star Destroyer, Darth Vader at the window and one hologram a mission
 * (FElevelSelectImperial), for data that did not come with it. With that data
 * (the "bridge" folder, or menu\bridge.pak which makes it) the screen shows
 * the eight missions of Operation Sandstorm: this file answers what it asks
 * about a mission (name, medal, craft, locked or not), adds the description,
 * and starts what was chosen the way the rest of the port does: the choice in
 * the environment, and the program again.
 *
 * The bridge's data and the prototype's are two sets that cannot be mixed, so
 * the bridge runs in a process of its own with its own game folder.
 *
 * The prototype has five holograms; tools/apply_gen_fixes.py makes them eight,
 * a full circle at its 45 degrees apart. The missions take the numbers
 * 0x22 to 0x29 there. */
#include <windows.h>
#include <winioctl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "recomp/gen/recomp_types.h"
#include "ds_game.h"
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#define FIRST 0x22
#define N     8
#define PAK   "menu\\bridge.pak"
#define DIR   "bridge"

extern int ds_campaign_info(int i, const char **name, const char **brief, const char **craft, int *medal, float *t);
extern void xbox_FramebufferWindowRestart(const char *contents, const char *label);
extern float ds_voice_say(const char *s);
extern void ds_voice_stop(void);
extern void ds_voice_beat(void);
extern void ds_menu_music_in_game(void);

int ds_bridge_on;                       /* this process is the bridge */

/* What Y shows. Spoken too, by the voice of the radio (tools/voices). The
 * craft is the one the prototype numbers so, for its hologram: it has none of
 * the Interceptor, which borrows the TIE Advanced's. */
static const struct { int craft; const char *what, *text; } brief[N] = {
    { 10, "TIE FIGHTER\nLASER CANNONS",
      "The Rebels hold a desert city, and four sensor balloons watch every approach to it. Blind them, then clear the sky for our Star Destroyer. Let no corvette escape." },
    { 12, "TIE BOMBER\nLASER CANNONS, BOMBS",
      "Five turbolasers east of the city have turned against us. No landing craft will survive them. Bomb the battery, break the fighter cover, and open the landing zone." },
    { 26, "AT-ST\nBLASTER CANNONS",
      "The walkers are on the ground. Lead the column through the streets to the plaza, and hold it against the A-wings until our troops are through." },
    { 14, "TIE INTERCEPTOR\nLASER CANNONS",
      "The Rebels are throwing every fighter they have at us before nightfall. Their aces fly with them. Outlast them, and the desert is ours." },
    { 14, "TIE ADVANCED\nLASER CANNONS",
      "A supply flight waits over the dunes for its escort, under cover of darkness. Destroy it before the escort arrives. What it carries must never reach the Rebels." },
    { 16, "LAMBDA SHUTTLE\nREAR GUN PORT",
      "Rebel fighters have crippled one of our shuttles on its way to the fleet. Man its gun port, and keep it alive until the Star Destroyer has it in its tractor beam." },
    { 16, "LAMBDA SHUTTLE\nSENSOR BUOYS",
      "The Rebel fleet has been found. Take an unescorted shuttle into its fighter lane, lay three sensor buoys, and read the shields of its cruiser. Do not be seen twice." },
    { 14, "TIE ADVANCED\nLASER CANNONS",
      "We know their lane, and we have their shield codes. Break the fighter screen, stop the corvettes, and destroy the cruiser. The Rebellion on this world ends today." },
};

static int current(void) { const char *e = getenv("DS_MISSION"); int i = e && *e ? atoi(e) : 0; return i < 0 || i >= N ? 0 : i; }
static uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

/* ---- the data --------------------------------------------------------------
 * menu\bridge.pak: "DSBRIDG1", the number of files, then for each its name
 * (64 bytes), size and number of blocks (64 bits each), then the blocks:
 * offset, length, packed length (64 bits each) and that much zlib. Only what
 * the screen reads is kept; the rest of a file reads as zeros. */
static int unpack(void)
{
    FILE *f = fopen(PAK, "rb"), *m; char tag[8], name[64], p[128]; uint32_t nf, i; int ok = 1;
    if (!f) return 0;
    if (fread(tag, 1, 8, f) != 8 || memcmp(tag, "DSBRIDG1", 8) || fread(&nf, 4, 1, f) != 1 || nf > 64) { fclose(f); return 0; }
    fprintf(stderr, "[BRIDGE] unpacking %s, once only\n", PAK); fflush(stderr);
    CreateDirectoryA(DIR, NULL); CreateDirectoryA(DIR "\\data", NULL);
    for (i = 0; ok && i < nf; i++) {
        uint64_t h[2], b[3], k; HANDLE o; DWORD got; LARGE_INTEGER li;
        if (fread(name, 1, 64, f) != 64 || fread(h, 8, 2, f) != 2) { ok = 0; break; }
        name[63] = 0;
        if (strchr(name, '\\') || strchr(name, '/') || strstr(name, "..")) { ok = 0; break; }
        snprintf(p, sizeof p, DIR "\\data\\%s", name);
        o = CreateFileA(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        if (o == INVALID_HANDLE_VALUE) { ok = 0; break; }
        DeviceIoControl(o, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &got, NULL);     /* the zeros take no room */
        for (k = 0; ok && k < h[1]; k++) {
            char *in, *out;
            if (fread(b, 8, 3, f) != 3 || b[1] > (64u << 20) || b[2] > (65u << 20)) { ok = 0; break; }
            in = malloc((size_t)b[2] + 1); out = malloc((size_t)b[1] + 1); li.QuadPart = (LONGLONG)b[0];
            ok = in && out && fread(in, 1, (size_t)b[2], f) == b[2] && stbi_zlib_decode_buffer(out, (int)b[1], in, (int)b[2]) == (int)b[1]
                && SetFilePointerEx(o, li, NULL, FILE_BEGIN) && WriteFile(o, out, (DWORD)b[1], &got, NULL) && got == b[1];
            free(in); free(out);
        }
        li.QuadPart = (LONGLONG)h[0];
        if (!SetFilePointerEx(o, li, NULL, FILE_BEGIN) || !SetEndOfFile(o)) ok = 0;
        CloseHandle(o);
    }
    fclose(f);
    if (ok && (m = fopen(DIR "\\ready.txt", "w")) != NULL) {        /* the pak it came from: another one is unpacked again */
        WIN32_FILE_ATTRIBUTE_DATA a; memset(&a, 0, sizeof a); GetFileAttributesExA(PAK, GetFileExInfoStandard, &a);
        fprintf(m, "%lu\n", (unsigned long)a.nFileSizeLow); fclose(m);
    }
    fprintf(stderr, "[BRIDGE] %s\n", ok ? "ready" : "the data could not be unpacked: START lists the missions instead"); fflush(stderr);
    return ok;
}
int ds_bridge_available(void)
{
    static int have = -1;
    if (have < 0) {
        WIN32_FILE_ATTRIBUTE_DATA a; unsigned long was = 0; FILE *m = fopen(DIR "\\ready.txt", "r"); int pak = GetFileAttributesExA(PAK, GetFileExInfoStandard, &a) != 0;
        if (m) { if (fscanf(m, "%lu", &was) != 1) was = 0; fclose(m); }
        have = (m && (!pak || was == a.nFileSizeLow)) || (pak && unpack());
    }
    return have;
}
/* From the main menu (ds_menu.c), before the game reads anything. */
void ds_bridge_boot(void)
{
    extern void xbox_path_init(const char *game_dir, const char *save_dir);
    FILE *f = fopen(DIR "\\startlvl.txt", "w");
    if (f) { fprintf(f, "frontend:6\n"); fclose(f); }
    xbox_path_init(DIR, NULL);
    ds_bridge_on = 1;
    _putenv("DS_CAMPAIGN=0"); _putenv("DS_HIDE_DEBUG_TEXT=1"); _putenv("RECOMP_LOADING_TEXT=Imperial bridge");
    fprintf(stderr, "[BRIDGE] opening on mission %d\n", current() + 1); fflush(stderr);
}

/* ---- what the screen asks about a mission ----------------------------------- */
#define ORIG(a) extern void sub_##a##_orig(void)
ORIG(000CDDE0); ORIG(000CC530); ORIG(000CD030); ORIG(003C9290); ORIG(003C7D30); ORIG(003BFA40); ORIG(003C7F60);
ORIG(003C3590); ORIG(003C1FC0); ORIG(003C2010); ORIG(003B9ED0);
extern void sub_0001AA00(void);         /* gsys malloc: ecx name, edx line, (size, flags) */
extern void sub_003C1130(void);         /* ecx = input: Y pressed */
extern void sub_003C0C20(void);         /* ecx = a fading thing: (to, seconds, delay) */

static uint32_t guest(uint32_t size) { uint32_t a[2] = { size, 0 }; return ds_call(sub_0001AA00, 0x512768, 0xFFFFFFFFu, 2, a); }
static int ours(uint32_t id) { return ds_bridge_on && id >= FIRST && id < FIRST + N; }

uint32_t ds_bridge_video(uint32_t i)    /* the clip of hologram i: one of the prototype's, until the missions have theirs */
{
    static int v = -1;
    if (v < 0) v = getenv("DS_BRIDGE_VIDEO") ? atoi(getenv("DS_BRIDGE_VIDEO")) : 0x13;
    (void)i; return (uint32_t)v;
}
void sub_000CDDE0(void)                 /* (slot, id): is it locked? */
{
    if (ds_bridge_on) { g_eax = 0; g_esp += 12; return; }
    sub_000CDDE0_orig();
}
void sub_000CC530(void)                 /* (slot, id): the medal, 2 to 4 for bronze to gold */
{
    uint32_t id = MEM32(g_esp + 8);
    if (ours(id)) {
        const char *a, *b, *c; int medal = -1; float t;
        ds_campaign_info((int)(id - FIRST), &a, &b, &c, &medal, &t);
        g_eax = medal > 0 ? (uint32_t)medal + 1 : 0; g_esp += 12; return;
    }
    sub_000CC530_orig();
}
void sub_000CD030(void)                 /* (slot, id): the "ace" medal */
{
    if (ours(MEM32(g_esp + 8))) { g_eax = 0; g_esp += 12; return; }
    sub_000CD030_orig();
}
void sub_003C9290(void)                 /* ecx = id: its name, a record of the table of texts (the characters from +0x94) */
{
    static uint32_t rec[N]; uint32_t id = g_ecx, i; const char *a, *b, *c; int medal; float t;
    if (ours(id)) {
        g_ecx = FIRST;                  /* one of the prototype's own, for the font and the size */
        sub_003C9290_orig();
        i = id - FIRST;
        if (!rec[i]) rec[i] = guest(0x94 + 2 * 40);
        if (rec[i] && ds_campaign_info((int)i, &a, &b, &c, &medal, &t)) {
            for (id = 0; id < 0x94; id += 4) MEM32(rec[i] + id) = MEM32(g_eax + id);
            for (id = 0; a[id] && id < 39; id++) MEM16(rec[i] + 0x94 + 2 * id) = (uint8_t)toupper((unsigned char)a[id]);
            MEM16(rec[i] + 0x94 + 2 * id) = 0;
            g_eax = rec[i];
        }
        return;
    }
    sub_003C9290_orig();
}
void sub_003C7D30(void)                 /* (id): the craft on offer, a list that 0x33 ends */
{
    static uint32_t list; uint32_t id = MEM32(g_esp + 4);
    if (ours(id)) {
        if (!list) list = guest(8);
        MEM32(list) = (uint32_t)brief[id - FIRST].craft; MEM32(list + 4) = 0x33;
        g_eax = list; g_esp += 8; return;
    }
    sub_003C7D30_orig();
}
void sub_003C7F60(void)                 /* (id): the list of craft opens; its words are the prototype's for its own missions ("shields") */
{
    uint32_t me = g_ecx, id = MEM32(g_esp + 4);
    sub_003C7F60_orig();
    if (ours(id)) {
        const char *s = brief[id - FIRST].what; int i;
        for (i = 0; s[i]; i++) MEM16(me + 0x298 + 2 * i) = (uint8_t)s[i];
        MEM16(me + 0x298 + 2 * i) = 0;
    }
}
void sub_003BFA40(void)                 /* (id): the narrator's file, none: ours is played by ds_voice.c */
{
    if (ds_bridge_on) { g_eax = 0; g_esp += 8; return; }
    sub_003BFA40_orig();
}

/* ---- the description --------------------------------------------------------- */
#define LINES 6
static uint32_t text[LINES]; static int shown = -1;
static int wrap(const char *s, int wide, char (*ln)[96])
{
    int n;
    for (n = 0; *s; n++) {
        int len = (int)strlen(s), cut = len;
        if (len > wide) for (cut = wide; cut > 1 && s[cut] != ' '; cut--) ;
        if (ln && n < LINES - 1) { memcpy(ln[n], s, cut); ln[n][cut] = 0; }
        s += cut; while (*s == ' ') s++;
    }
    return n;
}
static void show(uint32_t me, int id)   /* -1: none */
{
    static const float top = 0.40f, step = 0.052f;
    char ln[LINES][96]; int i, medal; const char *name, *b, *craft; float t; uint32_t a[3];
    if (id == shown) return;
    if ((id >= 0) != (shown >= 0)) {    /* the hologram steps back behind the words, as it does for the list of craft */
        a[0] = fbits(id >= 0 ? 0.25f : 1.0f); a[1] = fbits(0.3f); a[2] = 0;
        if (MEM32(me + 8)) ds_call(sub_003C0C20, MEM32(me + 8), 0, 3, a);
    }
    shown = id;
    memset(ln, 0, sizeof ln);
    if (id >= 0) {
        int wide = 46, least = wrap(brief[id].text, wide, NULL);
        while (wide > 24 && wrap(brief[id].text, wide - 1, NULL) == least) wide--;      /* lines of about one length */
        wrap(brief[id].text, wide, ln);
        ds_campaign_info(id, &name, &b, &craft, &medal, &t);
        if (medal < 0) snprintf(ln[LINES - 1], sizeof ln[0], "Craft: %s", craft);
        else snprintf(ln[LINES - 1], sizeof ln[0], "Craft: %s     Best time: %d:%02d", craft, (int)t / 60, (int)t % 60);
        ds_voice_say(brief[id].text);
    } else ds_voice_stop();
    for (i = 0; i < LINES; i++) {
        if (!text[i]) { text[i] = ds_line_new(0.5f, top + step * i, 2, 0.62f); }
        if (!text[i]) continue;
        if (ln[i][0]) ds_line_set(text[i], ln[i]);
        MEM8(text[i] + 1) = ln[i][0] != 0;
    }
}

void sub_003C3590(void)                 /* the screen is made */
{
    uint32_t me = g_ecx;
    if (ds_bridge_on) {
        MEM8(0x9B6C14 + 0x5C8 * MEM8(0x9B6B4B)) = (uint8_t)(FIRST + current());   /* "the last mission": where it opens */
        MEM8(g_ecx + 0x58) = 0;
        ds_menu_music_in_game();
    }
    sub_003C3590_orig();
    if (ds_bridge_on) {                 /* the prototype's half circle in front of the windows, for eight; only the one chosen is ever lit */
        const char *e = getenv("DS_BRIDGE_ARC"); float arc = e ? (float)atof(e) : 180.0f; int i;
        for (i = 0; i < N; i++) MEMF(me + 0x110 + 4 * i) = arc * (i / (float)(N - 1) - 0.5f);
        MEM32(me + 0xD8) = MEM32(me + 0x110 + 4 * MEM32(me + 0xB4));
    }
}
void sub_003C1FC0(void)                 /* and unmade */
{
    int i;
    for (i = 0; i < LINES; i++) if (text[i]) { ds_line_free(text[i]); text[i] = 0; }
    shown = -1;
    sub_003C1FC0_orig();
}
void sub_003C2010(void)                 /* the pad, each frame (seconds) */
{
    static int held; uint32_t me = g_ecx, in = MEM32(me + 0x48); int y, was = (int)MEM32(me + 0xB8), busy;
    if (!ds_bridge_on) { sub_003C2010_orig(); return; }
    ds_voice_beat();
    y = in ? (int)(ds_call(sub_003C1130, in, 0, 0, 0) & 0xFF) : 0;
    sub_003C2010_orig();
    busy = MEM8(me + 0x44) || MEM8(me + 0x51) || MEM8(me + 0x52);       /* leaving, or the list of craft */
    if (busy || (int)MEM32(me + 0xB8) != was) show(me, -1);
    else if (y && !held && MEMF(me + 0xC0) >= 1.0f) show(me, shown < 0 ? (int)MEM32(me + 0xB8) : -1);
    held = y;
}
void sub_003B9ED0(void)                 /* the state that owns the screen, each frame: done when the screen has closed */
{
    static int gone; uint32_t st = g_ecx, scr; const char *a, *b, *c; char buf[16]; int medal, id; float t;
    sub_003B9ED0_orig();
    if (!ds_bridge_on || gone) return;
    scr = MEM32(st + 0x10) ? MEM32(st + 0x10) : MEM32(st + 0x14);
    if (scr < 0x10000 || !MEM8(scr + 0x45)) return;
    gone = 1; id = (int)MEM32(scr + 0xB8);
    if (id < 0 || id >= N) id = 0;
    sprintf(buf, "%d", id); SetEnvironmentVariableA("DS_MISSION", buf);
    if (MEM8(scr + 0x46)) {             /* B */
        fprintf(stderr, "[BRIDGE] back to the main menu\n"); fflush(stderr);
        SetEnvironmentVariableA("DS_MENU", "1"); SetEnvironmentVariableA("DS_CAMPAIGN", "1");
        xbox_FramebufferWindowRestart("", "Main menu");
        return;
    }
    ds_campaign_info(id, &a, &b, &c, &medal, &t);
    fprintf(stderr, "[BRIDGE] mission %d, %s\n", id + 1, a); fflush(stderr);
    SetEnvironmentVariableA("DS_MENU", "0"); SetEnvironmentVariableA("DS_CAMPAIGN", "1");
    xbox_FramebufferWindowRestart("", a);       /* ds_campaign_boot() writes the level */
}
